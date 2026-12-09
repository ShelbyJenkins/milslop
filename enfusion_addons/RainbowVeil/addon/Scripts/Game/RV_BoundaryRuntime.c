// Shared dependency resolution for boundary consumers.
class RV_BoundaryRuntime
{
	// Acquires one coherent logical-boundary handle for a rule pass. Geometry
	// remains owned by RV_PlayZoneComponent while this facade binds the canonical
	// Outer Bounds value from its authoritative configuration host.
	static bool AcquireBoundaryQuery(IEntity context, out RV_BoundaryQuery query)
	{
		RV_PlayZoneComponent provider = ResolvePlayZone(context);
		return AcquireBoundaryQueryForProvider(context, provider, query);
	}

	// Cached-provider form for rules that already resolved their play zone.
	static bool AcquireBoundaryQueryForProvider(IEntity context, RV_PlayZoneComponent provider, out RV_BoundaryQuery query)
	{
		query = null;
		if (!provider)
			return false;

		RV_ZoneQuery zoneQuery;
		if (!provider.AcquireQuery(zoneQuery))
			return false;

		RV_ZoneConfigurationComponent configuration = ResolveConfiguration(context, provider);
		if (!configuration)
			return false;

		float outerBounds = configuration.GetOuterBounds();
		if (outerBounds <= 0)
			return false;

		query = new RV_BoundaryQuery(zoneQuery, outerBounds, configuration.GetOuterWallMinimum());
		return query.IsValid();
	}

	static RV_PlayZoneComponent ResolvePlayZone(IEntity context)
	{
		if (context)
		{
			RV_PlayZoneComponent local = RV_PlayZoneComponent.Cast(context.FindComponent(RV_PlayZoneComponent));
			if (local)
				return local;
			RV_RuntimeEntity runtime = RV_RuntimeEntity.Cast(context);
			if (runtime && runtime.GetPlayZone())
				return runtime.GetPlayZone();
		}

		if (!GetGame())
			return null;

		IEntity gameMode = GetGame().GetGameMode();
		if (!gameMode || gameMode == context)
			return null;

		return RV_PlayZoneComponent.Cast(gameMode.FindComponent(RV_PlayZoneComponent));
	}

	static RV_ZoneConfigurationComponent ResolveConfiguration(IEntity context, RV_PlayZoneComponent provider = null)
	{
		if (!provider)
			provider = ResolvePlayZone(context);
		if (!provider)
			return null;

		IEntity configurationHost = provider.GetConfigurationHost();
		if (!configurationHost)
			return null;

		return RV_ZoneConfigurationComponent.Cast(configurationHost.FindComponent(RV_ZoneConfigurationComponent));
	}

	// Where every live player is. A player in a vehicle is sampled at the
	// vehicle, because the character is parented into the compartment and its
	// origin is not where the vehicle is.
	static void GetLivePlayerPositions(notnull array<vector> outPositions)
	{
		outPositions.Clear();
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			ChimeraCharacter character = ChimeraCharacter.Cast(playerManager.GetPlayerControlledEntity(playerId));
			if (!character || character.IsDeleted())
				continue;

			CharacterControllerComponent controller = character.GetCharacterController();
			if (controller && controller.GetLifeState() == ECharacterLifeState.DEAD)
				continue;

			IEntity sampled = CompartmentAccessComponent.GetVehicleIn(character);
			if (!sampled)
				sampled = character;

			outPositions.Insert(sampled.GetOrigin());
		}
	}
}
