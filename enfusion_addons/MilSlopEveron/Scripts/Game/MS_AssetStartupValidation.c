modded class MS_StartupContext
{
	override protected void ValidateAssetComponents(string owner, IEntitySource source)
	{
		super.ValidateAssetComponents(owner, source);
		if (SCR_BaseContainerTools.FindComponentSource(source, ACS_CessnaFireComponent))
			ValidateCessnaFire(owner, source);

		BaseContainer deck = SCR_BaseContainerTools.FindComponentSource(source, CBM_FlightDeckComponent);
		bool carry, hold;
		if (deck)
		{
			deck.Get("m_bCarryVehicles", carry);
			deck.Get("m_bHoldCargo", hold);
			if ((carry || hold) && !HasShipSystems(true))
				Fail(owner + ": flight deck requires FuelConsumptionSystem and FireDamageSystem in the world");
		}

		BaseContainer playback = SCR_BaseContainerTools.FindComponentSource(source, CBM_ShipPlaybackComponent);
		bool exact;
		if (playback && playback.Get("m_bExact", exact) && exact)
		{
			if (!SCR_BaseContainerTools.FindComponentSource(source, RplComponent) || !SCR_BaseContainerTools.FindComponentSource(source, NwkMovementComponent))
				Fail(owner + ": ship playback requires RplComponent and NwkMovementComponent");
			if (!HasShipSystems(false))
				Fail(owner + ": ship playback requires FireDamageSystem in the world");
		}

		BaseContainer reserve = SCR_BaseContainerTools.FindComponentSource(source, CBM_ReserveBuoyancyComponent);
		float share;
		if (reserve && reserve.Get("m_fWaterMotion", share) && share > 0)
		{
			CBM_WaterMotion motion = new CBM_WaterMotion();
			string problem = motion.ReadSettings(SCR_BaseContainerTools.FindComponentSource(source, BuoyancyComponent));
			if (!problem.IsEmpty()) Fail(owner + ": reserve buoyancy " + problem);
		}
	}

	protected bool HasShipSystems(bool flightDeck)
	{
#ifdef WORKBENCH
		if (m_World && m_World.IsEditMode())
		{
			// The Edit world does not instantiate the gameplay systems.
			ResourceName config;
			MissionHeader header;
			if (GetGame()) header = GetGame().GetMissionHeader();
			if (header) config = header.GetWorldSystemsConfig();
			if (config.IsEmpty())
			{
				BaseContainer module = GameProject.GetModuleConfig("SystemModuleSettings");
				if (module) module.Get("DefaultConfig", config);
			}
			if (config.IsEmpty()) return false;
			Resource resource = BaseContainerTools.LoadContainer(config);
			if (!resource || !resource.IsValid()) return false;
			BaseContainer settings = resource.GetResource().ToBaseContainer();
			if (!settings) return false;
			BaseContainerList systems = settings.GetObjectArray("Systems");
			if (!systems) return false;
			bool fire, fuel;
			for (int i = 0; i < systems.Count(); i++)
			{
				BaseContainer system = systems.Get(i);
				if (!system) continue;
				typename type = system.GetClassName().ToType();
				if (!type) continue;
				bool enabled;
				if (system.GetVarIndex("Enabled") >= 0 && system.Get("Enabled", enabled) && !enabled) continue;
				if (type.IsInherited(FireDamageSystem)) fire = true;
				if (type.IsInherited(FuelConsumptionSystem)) fuel = true;
				if (fire && (!flightDeck || fuel)) return true;
			}
			return false;
		}
#endif
		if (flightDeck) return CBM_FlightDeckComponent.HasWorldSystems(ChimeraWorld.CastFrom(m_World));
		return CBM_ShipPlaybackComponent.HasWorldSystem(ChimeraWorld.CastFrom(m_World));
	}

	protected void ValidateCessnaFire(string owner, IEntitySource source)
	{
		BaseContainer damage = SCR_BaseContainerTools.FindComponentSource(source, SCR_DamageManagerComponent);
		BaseContainerList zones;
		if (damage) zones = damage.GetObjectArray("Additional hit zones");
		bool hull, engine;
		if (zones)
		{
			for (int index = 0; index < zones.Count(); index++)
			{
				BaseContainer zone = zones.Get(index);
				if (!zone) continue;
				if (zone.GetName() == "Engine_01") engine = true;
				bool primary;
				typename type = zone.GetClassName().ToType();
				if (zone.Get("HZDefault", primary) && primary && type && type.IsInherited(SCR_FlammableHitZone)) hull = true;
			}
		}
		if (!hull || !engine || !SCR_BaseContainerTools.FindComponentSource(source, C172_EngineController))
			Fail(owner + ": Cessna fire requires a flammable default hit zone, Engine_01 and C172_EngineController");
	}
}
