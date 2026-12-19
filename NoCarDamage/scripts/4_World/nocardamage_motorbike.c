#ifndef DAYZ_1_29
modded class MotorbikeScript
{
	protected float m_NCD_BikeAutoFlipTimer = 0;
	protected bool m_NCD_BikeRegistered = false;
	protected bool m_NCD_BikeWaterProtection = false;
	protected bool m_NCD_BikeWaterUpdate = false;
	protected int m_NCD_BikeCrewCrashProtectionMask = 0;
	protected int m_NCD_BikeLastContactMS = -3001;
	protected bool m_NCD_BikeWasFallen = false;
	static const int NCD_BIKE_CRASH_CONTEXT_MS = 3000;

	void MotorbikeScript()
	{
		RegisterNetSyncVariableBool("m_NCD_BikeWaterProtection");
		RegisterNetSyncVariableInt("m_NCD_BikeCrewCrashProtectionMask");
	}

	override void EEInit()
	{
		super.EEInit();
		if (g_Game && g_Game.IsServer())
		{
			NCD_SetBikeWaterProtection(!NCD_IsEntityProtectionBypassed(this) && NCD_Eff_Vehicle_DisableWater(GetType()) == 1);
			NCD_UpdateBikeCrewCrashProtection();
		}
	}

	protected void NCD_SetBikeWaterProtection(bool enabled)
	{
		if (m_NCD_BikeWaterProtection == enabled)
			return;
		m_NCD_BikeWaterProtection = enabled;
		SetSynchDirty();
	}

	bool NCD_IsBikeOccupantCrashProtected(int posIdx)
	{
		if (posIdx < 0 || posIdx >= CrewSize() || posIdx >= 31)
			return false;
		if (!g_Game || !g_Game.IsServer())
			return (m_NCD_BikeCrewCrashProtectionMask & (1 << posIdx)) != 0;

		return NCD_EvaluateBikeCrewCrashProtection(CrewMember(posIdx));
	}

	protected bool NCD_EvaluateBikeCrewCrashProtection(Human crew)
	{
		if (!crew || NCD_IsEntityProtectionBypassed(this) || NCD_IsEntityProtectionBypassed(crew))
			return false;
		string vt = GetType();
		if (NCD_Eff_Vehicle_BlockCrewCrashDamage(vt) == 1)
			return true;
		PlayerBase player = PlayerBase.Cast(crew);
		return NCD_IsHumanPlayer(player) && (NCD_Eff_Player_NoDmgInVehicle(vt) == 1 || NCD_Eff_Player_BlockAllInVehicle(vt) == 1);
	}

	bool NCD_IsBikePlayerCrashProtected(PlayerBase player)
	{
		if (!player)
			return false;
		HumanCommandVehicle command = player.GetCommand_Vehicle();
		if (!command || command.GetTransport() != this)
			return false;
		if (g_Game && g_Game.IsServer())
			return NCD_EvaluateBikeCrewCrashProtection(player);
		return NCD_IsBikeOccupantCrashProtected(command.GetVehicleSeat());
	}

	protected void NCD_RecordBikeCollision()
	{
		if (g_Game && g_Game.IsServer())
			m_NCD_BikeLastContactMS = g_Game.GetTime();
	}

	bool NCD_HasRecentBikeCollision()
	{
		if (!g_Game || !g_Game.IsServer())
			return false;
		int age = g_Game.GetTime() - m_NCD_BikeLastContactMS;
		if (age >= 0 && age <= NCD_BIKE_CRASH_CONTEXT_MS)
			return true;
		if (IsFallen() && !m_NCD_BikeWasFallen)
			return true;
		return false;
	}

	override void OnContact(string zoneName, vector localPos, IEntity other, Contact data)
	{
		float impact = 0;
		if (g_Game && g_Game.IsServer())
		{
			float momentumDelta = GetMomentum() - m_MomentumPrevTick;
			if (vector.Dot(m_VelocityPrevTick.Normalized(), GetVelocity(this).Normalized()) < 0)
				momentumDelta = m_MomentumPrevTick;
			impact = Math.AbsFloat(momentumDelta * m_VehicleContactDamageCoef);
		}
		if (impact >= GameConstants.MOTORBIKES_CONTACT_DMG_MIN)
			NCD_RecordBikeCollision();
		super.OnContact(zoneName, localPos, other, data);
	}

	protected bool NCD_HasProtectedBikeCrew()
	{
		for (int seat = 0; seat < CrewSize(); seat++)
		{
			if (NCD_IsBikeOccupantCrashProtected(seat))
				return true;
		}
		return false;
	}

	protected void NCD_UpdateBikeCrewCrashProtection()
	{
		int mask = 0;
		for (int seat = 0; seat < CrewSize() && seat < 31; seat++)
		{
			if (NCD_IsBikeOccupantCrashProtected(seat))
				mask = mask | (1 << seat);
		}
		if (m_NCD_BikeCrewCrashProtectionMask == mask)
			return;
		m_NCD_BikeCrewCrashProtectionMask = mask;
		SetSynchDirty();
	}

	override bool CrewCanEject(int posIdx)
	{
		if (NCD_IsBikeOccupantCrashProtected(posIdx))
			return false;
		return super.CrewCanEject(posIdx);
	}

	override bool CrewShouldEject(int posIdx)
	{
		if (NCD_IsBikeOccupantCrashProtected(posIdx))
			return false;
		return super.CrewShouldEject(posIdx);
	}

	override bool IsAnyCrewPresent(TIntArray positionIndices)
	{
		if (m_NCD_BikeWaterUpdate)
		{
			if (positionIndices)
				positionIndices.Clear();
			return false;
		}
		return super.IsAnyCrewPresent(positionIndices);
	}

	override void EEDelete(EntityAI parent)
	{
		if (g_Game && g_Game.IsServer())
		{
			NoCarDamageAPI.RemoveBypass(this);
			NCD_UnregisterTransport(this);
		}
		super.EEDelete(parent);
	}

	override bool EEOnDamageCalculated(TotalDamageResult damageResult, int damageType, EntityAI source, int component, string dmgZone, string ammo, vector modelPos, float speedCoef)
	{
		if (NCD_IsEntityProtectionBypassed(this))
			return super.EEOnDamageCalculated(damageResult, damageType, source, component, dmgZone, ammo, modelPos, speedCoef);

		string vt = GetType();

		if (damageType == DamageType.CUSTOM && ammo != "" && dmgZone == "Engine")
		{
			if (NCD_Eff_Vehicle_DisableRedlineDamage(vt) == 1 && EngineIsOn() && EngineGetRPM() >= EngineGetRPMRedline())
			{
				string am = ammo;
				am.ToLower();
				if (am.IndexOf("enviro") != -1)
					return false;
			}
		}

		if (NCD_Eff_Vehicle_BlockContaminated(vt) == 1 && NCD_IsToxicAmmo(ammo))
			return false;

		if (damageType == DamageType.FIRE_ARM && NCD_Eff_Vehicle_BlockBullets(vt) == 1)
		{
			if (NCD_Eff_Vehicle_AllowGlassDamage(vt) == 1 && NCD_IsGlassZone(dmgZone))
				return super.EEOnDamageCalculated(damageResult, damageType, source, component, dmgZone, ammo, modelPos, speedCoef);
			return false;
		}

		if (damageType == DamageType.EXPLOSION && NCD_Eff_Vehicle_BlockExplosions(vt) == 1) return false;
		if (damageType == DamageType.CLOSE_COMBAT && NCD_Eff_Vehicle_BlockMelee(vt) == 1) return false;

		return super.EEOnDamageCalculated(damageResult, damageType, source, component, dmgZone, ammo, modelPos, speedCoef);
	}

	override protected void CheckContactCache()
	{
		if (m_ContactCache.Count() == 0)
			return;
		string vt = GetType();
		bool protectVehicle = NCD_IsCrashProtectionActive(this, vt);
		bool protectCrew = NCD_HasProtectedBikeCrew();
		if (!protectVehicle && !protectCrew)
		{
			super.CheckContactCache();
			return;
		}

		for (int i = 0; i < m_ContactCache.Count(); i++)
		{
			string zoneName = m_ContactCache.GetKey(i);
			array<ref VehicleContactData> data = m_ContactCache[zoneName];
			if (!data || data.Count() == 0 || !data[0])
				continue;
			float dmg = Math.AbsInt(data[0].m_Impulse * m_VehicleContactDamageCoef);
			if (dmg < GameConstants.MOTORBIKES_CONTACT_DMG_MIN)
				continue;

			NCD_RecordBikeCollision();
			if (dmg >= GameConstants.MOTORBIKES_CONTACT_DMG_THRESHOLD_MID)
			{
				float crewDmg = Math.AbsInt((data[0].m_Impulse / dBodyGetMass(this)) * 500 * m_CrewContactDamageCoef);
#ifdef DIAG_DEVELOPER
				CrashDebugData.m_CrashDataPoint = new CrashDebugData();
				CrashDebugData.m_CrashDataPoint.m_VehicleType = GetDisplayName();
				CrashDebugData.m_CrashDataPoint.m_Zone = zoneName;
				CrashDebugData.m_CrashDataPoint.m_Time = g_Game.GetTime();
#endif
				DamageCrew(crewDmg);
				SynchCrashHeavySound(true);
			}
			else
			{
				SynchCrashLightSound(true);
			}

			if (!protectCrew && dmg >= GameConstants.MOTORBIKES_CONTACT_DMG_THRESHOLD_SMALL)
				FallOver();

			if (!protectVehicle)
			{
				int pddfFlags = 0;
				if (dmg < GameConstants.MOTORBIKES_CONTACT_DMG_THRESHOLD_SMALL)
					pddfFlags = ProcessDirectDamageFlags.NO_TRANSFER;
				ProcessDirectDamage(DamageType.CUSTOM, null, zoneName, "EnviroDmg", "0 0 0", dmg, pddfFlags);
			}
		}
		UpdateHeadlightState();
		UpdateLights();
		m_ContactCache.Clear();
	}

	override protected void SynchCrashLightSound(bool play)
	{
		if (play && NCD_IsCrashProtectionActive(this, GetType()) && NCD_Eff_Vehicle_EnableCrashSounds(GetType()) == 0)
			return;
		super.SynchCrashLightSound(play);
	}

	override protected void SynchCrashHeavySound(bool play)
	{
		if (play && NCD_IsCrashProtectionActive(this, GetType()) && NCD_Eff_Vehicle_EnableCrashSounds(GetType()) == 0)
			return;
		super.SynchCrashHeavySound(play);
	}

	override protected void DamageCrew(float dmg)
	{
		if (!NCD_HasProtectedBikeCrew())
		{
			super.DamageCrew(dmg);
			return;
		}

		for (int seat = 0; seat < CrewSize(); seat++)
		{
			Human crew = CrewMember(seat);
			if (!crew || NCD_IsBikeOccupantCrashProtected(seat))
				continue;
			if (dmg > GameConstants.MOTORBIKES_CONTACT_DMG_KILLCREW)
			{
#ifdef DIAG_DEVELOPER
				if (CrashDebugData.m_CrashDataPoint)
				{
					CrashDebugData.m_CrashDataPoint.m_CrewDamageBase = dmg;
					CrashDebugData.m_CrashDataPoint.m_DMGHealth = -100;
				}
#endif
				crew.SetHealth(0.0);
			}
			else
			{
				float shockTemp = Math.InverseLerp(GameConstants.MOTORBIKES_CONTACT_DMG_THRESHOLD_SMALL, GameConstants.MOTORBIKES_CONTACT_DMG_KILLCREW, dmg);
				shockTemp = Math.Clamp(shockTemp, 0, 1);
				float shock = Math.Lerp(50, 150, shockTemp);
				float hp = Math.Lerp(2, 100, shockTemp);
#ifdef DIAG_DEVELOPER
				if (CrashDebugData.m_CrashDataPoint)
				{
					CrashDebugData.m_CrashDataPoint.m_CrewDamageBase = dmg;
					CrashDebugData.m_CrashDataPoint.m_ShockTemp = shockTemp;
					CrashDebugData.m_CrashDataPoint.m_DMGHealth = hp;
					CrashDebugData.m_CrashDataPoint.m_DMGShock = shock;
				}
#endif
				crew.AddHealth("", "Shock", -shock);
				crew.AddHealth("", "Health", -hp);
			}
		}
	}

	override void OnUpdate(float dt)
	{
		bool isServer = g_Game && g_Game.IsServer();
		if (isServer)
		{
			bool fallen = IsFallen();
			if (fallen && !m_NCD_BikeWasFallen)
				NCD_RecordBikeCollision();
			m_NCD_BikeWasFallen = fallen;
		}
		bool bypass;
		string vt;
		if (isServer)
		{
			if (!m_NCD_BikeRegistered)
			{
				NCD_RegisterTransport(this);
				m_NCD_BikeRegistered = true;
			}
			NCD_UpdatePreCrashSpeedCache(this);
			NCD_UpdateBikeCrewCrashProtection();

			bypass = NCD_IsEntityProtectionBypassed(this);
			vt = GetType();
			NCD_SetBikeWaterProtection(!bypass && NCD_Eff_Vehicle_DisableWater(vt) == 1);
			if (m_NCD_BikeWaterProtection)
				m_DrownTime = -dt;
		}

		m_NCD_BikeWaterUpdate = m_NCD_BikeWaterProtection;
		super.OnUpdate(dt);
		m_NCD_BikeWaterUpdate = false;

		if (!isServer)
			return;

		if (bypass || NCD_Eff_Vehicle_AutoFlip(vt) != 1 || NCD_AutoFlipButtonEnabled() != 0)
		{
			m_NCD_BikeAutoFlipTimer = 0;
			return;
		}
		m_NCD_BikeAutoFlipTimer += dt;
		if (m_NCD_BikeAutoFlipTimer < 5.0)
			return;
		m_NCD_BikeAutoFlipTimer = 0;

		if (Math.AbsFloat(GetSpeedometer()) >= 1.0 || !CanPickUp())
			return;
		for (int seat = 0; seat < CrewSize(); seat++)
		{
			if (CrewMember(seat))
				return;
		}
		PickUp();
	}
};

modded class UnconsciousnessMdfr
{
	override bool ActivateCondition(PlayerBase player)
	{
		if (player && player.NCD_ShouldSuppressBikeCrashUnconsciousness())
			return false;
		return super.ActivateCondition(player);
	}

	override void ActivateRequest(EActivationType trigger)
	{
		if (m_Player && !IsActive() && m_Player.NCD_ShouldSuppressBikeCrashUnconsciousness())
		{
			m_ShouldBeActive = false;
			m_Player.NCD_LogBikeCrashUnconsciousnessBlocked("request");
			return;
		}
		super.ActivateRequest(trigger);
	}

	override void Activate()
	{
		if (m_Player && !IsActive() && m_Player.NCD_ShouldSuppressBikeCrashUnconsciousness())
		{
			m_ShouldBeActive = false;
			m_Player.NCD_LogBikeCrashUnconsciousnessBlocked("queued activation");
			return;
		}
		super.Activate();
	}
};
#endif
