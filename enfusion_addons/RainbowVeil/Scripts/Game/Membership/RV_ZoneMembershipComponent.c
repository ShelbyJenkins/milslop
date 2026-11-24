// Local runtime service for shared Rainbow Veil boundary observation.
//
// The service owns subject resolution, one immutable boundary query per lane
// pass, and demand-driven scheduling. Rules receive complete value records
// and continue to own configuration and native effects.

// A disconnect stays in complete passes until every registration present when
// it was observed has received it (or has unregistered). Faster consumers may
// see the record again while a slower consumer is still waiting for its turn.
class RV_ZoneMembershipDisconnectDelivery
{
	ref array<ref RV_ZoneMembershipRegistration> PendingConsumers = {};

	bool HasPendingConsumers()
	{
		foreach (RV_ZoneMembershipRegistration registration : PendingConsumers)
			if (registration && registration.Active && registration.Consumer)
				return true;
		return false;
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Membership", description: "Shares demand-driven local, server-player, and server-vehicle boundary observations without replication")]
class RV_ZoneMembershipComponentClass : ScriptComponentClass
{
}

class RV_ZoneMembershipComponent : ScriptComponent
{
	protected static const int RV_MEMBERSHIP_VEHICLE_DISCOVERY_INTERVAL_MS = 1000;
	protected static const float RV_MEMBERSHIP_QUERY_HORIZONTAL_PADDING = 1000;
	protected static const float RV_MEMBERSHIP_QUERY_VERTICAL_PADDING = 10000;
	protected static bool s_bVehicleRegistryWarned;

	protected IEntity m_Owner;
	protected RV_PlayZoneComponent m_PlayZone;
	protected bool m_bStarted;
	protected bool m_bProviderReady;
	protected bool m_bMissingProviderWarned;
	protected int m_iSnapshotSerial;
	protected RV_EPlayZoneStatus m_eProviderStatus = RV_EPlayZoneStatus.UNINITIALIZED;

	protected ref RV_ZoneMembershipSchedule m_LocalSchedule;
	protected ref RV_ZoneMembershipSchedule m_ServerPlayerSchedule;
	protected ref RV_ZoneMembershipSchedule m_ServerVehicleSchedule;
	// Players seen since their last disconnect; one missing from a pass is reported disconnected.
	protected ref map<int, bool> m_mKnownPlayers = new map<int, bool>();
	protected ref map<int, ref RV_ZoneMembershipDisconnectDelivery> m_mPlayerDisconnects =
		new map<int, ref RV_ZoneMembershipDisconnectDelivery>();
	protected ref map<IEntity, bool> m_mKnownVehicles = new map<IEntity, bool>();
	protected ref RV_EditableSubjectRoster m_VehicleRoster = new RV_EditableSubjectRoster();

	protected float m_fNextVehicleCensusTimeMs;
	protected bool m_bLocalSeedCacheValid;
	protected float m_fLocalSeedCacheTimeMs = -1;
	protected ref RV_LocalBoundaryObservation m_LocalSeedCache;
	protected bool m_bPlayerSeedCacheValid;
	protected float m_fPlayerSeedCacheTimeMs = -1;
	protected ref RV_PlayerBoundaryPass m_PlayerSeedCache;
	protected bool m_bVehicleSeedCacheValid;
	protected float m_fVehicleSeedCacheTimeMs = -1;
	protected ref RV_VehicleBoundaryPass m_VehicleSeedCache;
	protected bool m_bBuildingLocalObservation;
	protected bool m_bBuildingPlayerPass;
	protected bool m_bBuildingVehiclePass;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		m_LocalSchedule = new RV_ZoneMembershipSchedule();
		m_ServerPlayerSchedule = new RV_ZoneMembershipSchedule();
		m_ServerVehicleSchedule = new RV_ZoneMembershipSchedule();
	}

	// RV_RuntimeComponent performs an explicit two-pass startup so this service
	// is ready before any rule registers its first consumer.
	void StartMembershipRuntime()
	{
		if (m_bStarted || !m_Owner || !GetGame())
			return;

		m_bStarted = true;
		TryBindPlayZone();
	}

	static RV_ZoneMembershipComponent Resolve(IEntity context)
	{
		if (context)
		{
			RV_ZoneMembershipComponent local = RV_ZoneMembershipComponent.Cast(context.FindComponent(RV_ZoneMembershipComponent));
			if (local)
				return local;
		}

		RV_RuntimeComponent runtime = RV_RuntimeComponent.Find();
		if (runtime)
			return runtime.GetMembershipComponent();
		return null;
	}

	bool RegisterLocalConsumer(RV_RuntimeRuleComponent consumer, int intervalMs)
	{
		float nowMs = GetNowMs();
		RV_ZoneMembershipRegistration registration = AddRegistration(m_LocalSchedule, consumer, intervalMs, nowMs);
		if (!registration)
			return false;

		// Provider refresh can synchronously restart a rule while its seed is
		// still being built. Leave it due for the completed pass, not a nested
		// subject resolution. Registration during dispatch uses the seed cache.
		if (!m_bBuildingLocalObservation)
		{
			RV_LocalBoundaryObservation observation = GetLocalSeedObservation(nowMs);
			DispatchLocal(registration, observation);
			m_LocalSchedule.MarkDispatched(registration, nowMs);
		}
		ScheduleLanes();
		return true;
	}

	bool RegisterServerPlayerConsumer(RV_RuntimeRuleComponent consumer, int intervalMs)
	{
		float nowMs = GetNowMs();
		RV_ZoneMembershipRegistration registration = AddRegistration(m_ServerPlayerSchedule, consumer, intervalMs, nowMs);
		if (!registration)
			return false;

		if (!m_bBuildingPlayerPass)
		{
			RV_PlayerBoundaryPass pass = GetPlayerSeedPass(nowMs);
			DispatchServerPlayer(registration, pass);
			m_ServerPlayerSchedule.MarkDispatched(registration, nowMs);
		}
		ScheduleLanes();
		return true;
	}

	bool RegisterServerVehicleConsumer(RV_RuntimeRuleComponent consumer, int intervalMs)
	{
		float nowMs = GetNowMs();
		RV_ZoneMembershipRegistration registration = AddRegistration(m_ServerVehicleSchedule, consumer, intervalMs, nowMs);
		if (!registration)
			return false;

		if (!m_bBuildingVehiclePass)
		{
			RV_VehicleBoundaryPass pass = GetVehicleSeedPass(nowMs);
			DispatchServerVehicle(registration, pass);
			m_ServerVehicleSchedule.MarkDispatched(registration, nowMs);
		}
		ScheduleLanes();
		return true;
	}

	protected RV_ZoneMembershipRegistration AddRegistration(RV_ZoneMembershipSchedule schedule, RV_RuntimeRuleComponent consumer,
		int intervalMs, float nowMs)
	{
		if (!consumer || !m_bStarted)
			return null;

		UnregisterConsumer(consumer);
		return schedule.Add(consumer, intervalMs, nowMs);
	}

	void UnregisterConsumer(RV_RuntimeRuleComponent consumer)
	{
		if (!consumer)
			return;

		m_LocalSchedule.Remove(consumer);
		m_ServerPlayerSchedule.Remove(consumer);
		m_ServerVehicleSchedule.Remove(consumer);
		PrunePlayerDisconnects();
		ScheduleLanes();
	}

	int GetLocalConsumerCount() { return m_LocalSchedule.Count(); }
	int GetServerPlayerConsumerCount() { return m_ServerPlayerSchedule.Count(); }

	protected void TryBindPlayZone()
	{
		if (!m_bStarted || !m_Owner || !GetGame())
			return;

		RV_PlayZoneComponent provider = RV_BoundaryRuntime.ResolvePlayZone(m_Owner);
		bool providerChanged = provider != m_PlayZone;
		if (providerChanged)
		{
			UnsubscribeFromPlayZone();
			m_PlayZone = provider;
			m_bLocalSeedCacheValid = false;
			m_bPlayerSeedCacheValid = false;
			m_bVehicleSeedCacheValid = false;
			SubscribeToPlayZone();
		}

		if (!m_PlayZone)
		{
			if (!m_bMissingProviderWarned)
			{
				m_bMissingProviderWarned = true;
				Print("RV_MEMBERSHIP event=bind_waiting reason=missing_play_zone", LogLevel.WARNING);
			}
			if (providerChanged || m_bProviderReady || m_eProviderStatus != RV_EPlayZoneStatus.UNINITIALIZED)
			{
				m_eProviderStatus = RV_EPlayZoneStatus.UNINITIALIZED;
				m_bProviderReady = false;
				InvalidateObservations();
			}
			GetGame().GetCallqueue().Remove(TryBindPlayZone);
			GetGame().GetCallqueue().CallLater(TryBindPlayZone, 250, false);
			return;
		}

		RV_ZoneShape snapshot;
		RV_EPlayZoneStatus status;
		m_PlayZone.GetSnapshotState(snapshot, m_iSnapshotSerial, status);
		bool ready = status == RV_EPlayZoneStatus.READY && snapshot && snapshot.IsValid();
		if (providerChanged || ready != m_bProviderReady || status != m_eProviderStatus)
		{
			m_bProviderReady = ready;
			m_eProviderStatus = status;
			if (ready)
				ForceAllLanesDue();
			else
				InvalidateObservations();
		}
		ScheduleLanes();
	}

	protected void SubscribeToPlayZone()
	{
		if (m_PlayZone)
			m_PlayZone.GetOnSnapshotChanged().Insert(OnPlayZoneSnapshotChanged);
	}

	protected void UnsubscribeFromPlayZone()
	{
		if (m_PlayZone)
			m_PlayZone.GetOnSnapshotChanged().Remove(OnPlayZoneSnapshotChanged);
	}

	protected void OnPlayZoneSnapshotChanged(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int snapshotSerial,
		RV_EPlayZoneStatus status)
	{
		if (!m_bStarted || provider != m_PlayZone)
			return;

		m_iSnapshotSerial = snapshotSerial;
		m_eProviderStatus = status;
		m_bProviderReady = status == RV_EPlayZoneStatus.READY && snapshot && snapshot.IsValid();
		m_bPlayerSeedCacheValid = false;
		m_bVehicleSeedCacheValid = false;
		m_bLocalSeedCacheValid = false;

		// A moving wall keeps each rule's configured sampling cadence. Forcing
		// lanes due here would turn every rule into a 20 Hz consumer.
		if (m_bProviderReady && RV_VeilMotionComponent.IsMotionPublication(provider))
			return;

		// The unavailable notification is sent first so rules restore their
		// owned native resources before they reload configuration.
		InvalidateObservations();
		if (m_bProviderReady)
			ForceAllLanesDue();
		ScheduleLanes();
	}

	protected void InvalidateObservations()
	{
		RV_LocalBoundaryObservation localObservation = new RV_LocalBoundaryObservation();
		localObservation.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE, m_iSnapshotSerial);
		array<ref RV_ZoneMembershipRegistration> localRegistrations = {};
		m_LocalSchedule.CopyRegistrations(localRegistrations);
		foreach (RV_ZoneMembershipRegistration registration : localRegistrations)
			DispatchLocal(registration, localObservation);

		RV_PlayerBoundaryPass playerPass = new RV_PlayerBoundaryPass();
		playerPass.Configure(m_iSnapshotSerial, RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE);
		array<ref RV_ZoneMembershipRegistration> playerRegistrations = {};
		m_ServerPlayerSchedule.CopyRegistrations(playerRegistrations);
		foreach (RV_ZoneMembershipRegistration playerRegistration : playerRegistrations)
			DispatchServerPlayer(playerRegistration, playerPass);

		RV_VehicleBoundaryPass vehiclePass = new RV_VehicleBoundaryPass();
		vehiclePass.Configure(m_iSnapshotSerial, RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE);
		array<ref RV_ZoneMembershipRegistration> vehicleRegistrations = {};
		m_ServerVehicleSchedule.CopyRegistrations(vehicleRegistrations);
		foreach (RV_ZoneMembershipRegistration vehicleRegistration : vehicleRegistrations)
			DispatchServerVehicle(vehicleRegistration, vehiclePass);
	}

	protected void ForceAllLanesDue()
	{
		float nowMs = GetNowMs();
		m_LocalSchedule.MarkAllDue(nowMs);
		m_ServerPlayerSchedule.MarkAllDue(nowMs);
		m_ServerVehicleSchedule.MarkAllDue(nowMs);
	}

	protected float GetNowMs()
	{
		if (!GetGame() || !GetGame().GetWorld())
			return 0;
		return GetGame().GetWorld().GetWorldTime();
	}

	protected bool AcquireBoundaryQuery(out RV_BoundaryQuery query)
	{
		query = null;
		// Unavailable mutable sources recover when queried, not necessarily by
		// pushing an event. Refresh the public provider tuple before trusting an
		// unavailable cache; it still keeps retained authority queries hidden.
		if (!m_bProviderReady || !m_PlayZone)
			TryBindPlayZone();
		if (!m_bProviderReady || !m_PlayZone)
			return false;

		if (!RV_BoundaryRuntime.AcquireBoundaryQueryForProvider(m_Owner, m_PlayZone, query))
			return false;

		RV_ZoneMembershipMetrics.IncrementBoundaryQueryAcquisitions();
		return true;
	}

	protected RV_LocalBoundaryObservation BuildLocalObservation(float nowMs)
	{
		RV_LocalBoundaryObservation observation = new RV_LocalBoundaryObservation();
		RV_ZoneMembershipMetrics.IncrementLocalSubjectResolutions();
		PlayerController playerController = GetGame().GetPlayerController();
		if (!playerController)
		{
			observation.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_NO_CONTROLLER, m_iSnapshotSerial);
			return observation;
		}

		IEntity effectiveEntity = ResolveCharacterSubject(observation, -1, playerController.GetControlledEntity());
		if (!effectiveEntity)
			return observation;

		RV_BoundaryQuery query;
		bool queryReady = AcquireBoundaryQuery(query);
		RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
		if (queryReady)
			RV_ZoneMembershipMetrics.IncrementPlayerSamples();
		SampleSubject(observation, effectiveEntity, query, queryReady, sample);
		return observation;
	}

	// The character half of the local and server-player lanes. Returns the
	// entity to sample, or null after configuring the record as unavailable.
	protected IEntity ResolveCharacterSubject(notnull RV_ZoneMembershipObservation observation, int playerId, IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (!character || character.IsDeleted())
		{
			observation.ConfigureIdentity(playerId, null, null, ECharacterLifeState.DEAD, false);
			observation.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_NO_CHARACTER, m_iSnapshotSerial);
			return null;
		}

		CharacterControllerComponent controller = character.GetCharacterController();
		ECharacterLifeState lifeState;
		bool hasLifeState = controller != null;
		if (hasLifeState)
			lifeState = controller.GetLifeState();
		IEntity effectiveEntity = CompartmentAccessComponent.GetVehicleIn(character);
		if (!effectiveEntity)
			effectiveEntity = character;
		observation.ConfigureIdentity(playerId, character, effectiveEntity, lifeState, hasLifeState);
		if (controller && lifeState == ECharacterLifeState.DEAD)
		{
			observation.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_CHARACTER_DEAD, m_iSnapshotSerial);
			return null;
		}
		return effectiveEntity;
	}

	protected void SampleSubject(notnull RV_ZoneMembershipObservation observation, IEntity entity, RV_BoundaryQuery query,
		bool queryReady, notnull RV_BoundaryPositionSample sample)
	{
		if (queryReady && query.SamplePositionInto(entity.GetOrigin(), sample))
			observation.ConfigureReady(sample, query.GetSnapshotSerial());
		else
			observation.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE, m_iSnapshotSerial);
	}

	protected RV_LocalBoundaryObservation GetLocalSeedObservation(float nowMs)
	{
		if (m_bLocalSeedCacheValid && m_fLocalSeedCacheTimeMs == nowMs)
			return m_LocalSeedCache;

		m_bBuildingLocalObservation = true;
		m_LocalSeedCache = BuildLocalObservation(nowMs);
		m_bBuildingLocalObservation = false;
		m_fLocalSeedCacheTimeMs = nowMs;
		m_bLocalSeedCacheValid = true;
		return m_LocalSeedCache;
	}

	protected RV_PlayerBoundaryPass GetPlayerSeedPass(float nowMs)
	{
		if (m_bPlayerSeedCacheValid && m_fPlayerSeedCacheTimeMs == nowMs)
			return m_PlayerSeedCache;

		m_bBuildingPlayerPass = true;
		m_PlayerSeedCache = BuildPlayerPass(nowMs);
		m_bBuildingPlayerPass = false;
		m_fPlayerSeedCacheTimeMs = nowMs;
		m_bPlayerSeedCacheValid = true;
		return m_PlayerSeedCache;
	}

	protected RV_PlayerBoundaryPass BuildPlayerPass(float nowMs)
	{
		RV_PlayerBoundaryPass pass = new RV_PlayerBoundaryPass();
		PlayerManager playerManager;
		if (GetGame())
			playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
		{
			pass.Configure(m_iSnapshotSerial, RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE);
			return pass;
		}

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		RV_ZoneMembershipMetrics.IncrementPlayerEnumerations();
		RV_BoundaryQuery query;
		bool queryReady = AcquireBoundaryQuery(query);
		int passSerial = m_iSnapshotSerial;
		RV_EZoneMembershipStatus passStatus = RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE;
		if (queryReady)
		{
			passSerial = query.GetSnapshotSerial();
			passStatus = RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY;
		}
		pass.Configure(passSerial, passStatus);
		RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
		map<int, bool> observedPlayers = new map<int, bool>();
		foreach (int playerId : playerIds)
		{
			// A connected subject supersedes any pending record for its old
			// connection. Never append DISCONNECTED after a READY record for it.
			m_mPlayerDisconnects.Remove(playerId);
			observedPlayers.Set(playerId, true);
			m_mKnownPlayers.Set(playerId, true);
			RV_PlayerBoundaryObservation observation = BuildPlayerObservation(playerManager, playerId, query, queryReady, sample);
			pass.AddObservation(observation);
		}

		array<int> disconnectedIds = {};
		foreach (int previousPlayerId, bool known : m_mKnownPlayers)
		{
			if (!observedPlayers.Contains(previousPlayerId))
				disconnectedIds.Insert(previousPlayerId);
		}
		foreach (int disconnectedId : disconnectedIds)
		{
			RV_ZoneMembershipDisconnectDelivery delivery = new RV_ZoneMembershipDisconnectDelivery();
			m_ServerPlayerSchedule.CopyRegistrations(delivery.PendingConsumers);
			m_mPlayerDisconnects.Set(disconnectedId, delivery);
			m_mKnownPlayers.Remove(disconnectedId);
		}

		PrunePlayerDisconnects();
		foreach (int disconnectedId, RV_ZoneMembershipDisconnectDelivery delivery : m_mPlayerDisconnects)
		{
			RV_PlayerBoundaryObservation disconnected = new RV_PlayerBoundaryObservation();
			disconnected.ConfigureIdentity(disconnectedId, null, null, ECharacterLifeState.DEAD, false);
			disconnected.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_DISCONNECTED, passSerial);
			pass.AddObservation(disconnected);
		}
		return pass;
	}

	protected void PrunePlayerDisconnects()
	{
		array<int> completedIds = {};
		foreach (int playerId, RV_ZoneMembershipDisconnectDelivery delivery : m_mPlayerDisconnects)
		{
			if (!delivery || !delivery.HasPendingConsumers())
				completedIds.Insert(playerId);
		}
		foreach (int completedId : completedIds)
			m_mPlayerDisconnects.Remove(completedId);
	}

	protected RV_PlayerBoundaryObservation BuildPlayerObservation(PlayerManager playerManager, int playerId, RV_BoundaryQuery query,
		bool queryReady, notnull RV_BoundaryPositionSample sample)
	{
		RV_PlayerBoundaryObservation observation = new RV_PlayerBoundaryObservation();
		IEntity effectiveEntity = ResolveCharacterSubject(observation, playerId, playerManager.GetPlayerControlledEntity(playerId));
		if (!effectiveEntity)
			return observation;

		if (queryReady)
			RV_ZoneMembershipMetrics.IncrementPlayerSamples();
		SampleSubject(observation, effectiveEntity, query, queryReady, sample);
		return observation;
	}

	protected RV_VehicleBoundaryPass GetVehicleSeedPass(float nowMs)
	{
		if (m_bVehicleSeedCacheValid && m_fVehicleSeedCacheTimeMs == nowMs)
			return m_VehicleSeedCache;

		m_bBuildingVehiclePass = true;
		m_VehicleSeedCache = BuildVehiclePass(nowMs);
		m_bBuildingVehiclePass = false;
		m_fVehicleSeedCacheTimeMs = nowMs;
		m_bVehicleSeedCacheValid = true;
		return m_VehicleSeedCache;
	}

	protected RV_VehicleBoundaryPass BuildVehiclePass(float nowMs)
	{
		RV_VehicleBoundaryPass pass = new RV_VehicleBoundaryPass();
		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();
		DiscoverVehiclesIfDue(world, nowMs);

		RV_BoundaryQuery query;
		bool queryReady = AcquireBoundaryQuery(query);
		int passSerial = m_iSnapshotSerial;
		RV_EZoneMembershipStatus passStatus = RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE;
		if (queryReady)
		{
			passSerial = query.GetSnapshotSerial();
			passStatus = RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY;
		}
		pass.Configure(passSerial, passStatus);
		RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
		bool deleted;
		foreach (IEntity vehicle, bool ignored : m_mKnownVehicles)
		{
			RV_VehicleBoundaryObservation observation = BuildVehicleObservation(vehicle, query, queryReady, sample);
			pass.AddObservation(observation);
			if (!vehicle || vehicle.IsDeleted())
				deleted = true;
		}
		// A deleted vehicle's key reads back as null; remove by index.
		if (deleted)
		{
			for (int index = m_mKnownVehicles.Count() - 1; index >= 0; index--)
			{
				IEntity known = m_mKnownVehicles.GetKey(index);
				if (!known || known.IsDeleted()) m_mKnownVehicles.RemoveElement(index);
			}
		}
		return pass;
	}

	protected void DiscoverVehiclesIfDue(BaseWorld world, float nowMs)
	{
		if (!world)
		{
			m_fNextVehicleCensusTimeMs = nowMs + 250;
			return;
		}
		if (nowMs < m_fNextVehicleCensusTimeMs)
			return;

		m_fNextVehicleCensusTimeMs = nowMs + RV_MEMBERSHIP_VEHICLE_DISCOVERY_INTERVAL_MS;
		DiscoverVehicles(world);
	}

	protected RV_VehicleBoundaryObservation BuildVehicleObservation(IEntity vehicle, RV_BoundaryQuery query, bool queryReady,
		notnull RV_BoundaryPositionSample sample)
	{
		RV_VehicleBoundaryObservation observation = new RV_VehicleBoundaryObservation();
		observation.ConfigureIdentity(-1, null, vehicle, ECharacterLifeState.ALIVE, false);
		if (!vehicle || vehicle.IsDeleted())
			observation.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_DISCONNECTED, m_iSnapshotSerial);
		else
			SampleSubject(observation, vehicle, query, queryReady, sample);
		return observation;
	}

	// Every vehicle deriving from the vanilla Vehicle_Base prefab carries an
	// editable-entity component. Seed once, then follow registration events.
	// Without the registry the world census finds every drivable root.
	protected void DiscoverVehicles(BaseWorld world)
	{
		if (!world || m_VehicleRoster.IsBound())
			return;

		RV_ZoneMembershipMetrics.IncrementVehicleWorldCensuses();
		if (m_VehicleRoster.Bind())
		{
			foreach (IEntity subject, bool vehicle : m_VehicleRoster.GetSubjects())
			{
				if (vehicle) CollectVehicleDiscoveryCandidate(subject);
			}
			m_VehicleRoster.GetOnChanged().Insert(OnVehicleRosterChanged);
			return;
		}

		if (!s_bVehicleRegistryWarned)
			Print("RV_MEMBERSHIP event=vehicle_registry_unavailable reason=no_editable_entity_core fallback=world_census", LogLevel.WARNING);
		s_bVehicleRegistryWarned = true;
		vector boundsMinimum;
		vector boundsMaximum;
		world.GetBoundBox(boundsMinimum, boundsMaximum);
		vector padding = Vector(RV_MEMBERSHIP_QUERY_HORIZONTAL_PADDING, RV_MEMBERSHIP_QUERY_VERTICAL_PADDING,
			RV_MEMBERSHIP_QUERY_HORIZONTAL_PADDING);
		boundsMinimum = boundsMinimum - padding;
		boundsMaximum = boundsMaximum + padding;
		world.QueryEntitiesByAABB(boundsMinimum, boundsMaximum, CollectVehicleDiscoveryCandidate, null,
			EQueryEntitiesFlags.DYNAMIC | EQueryEntitiesFlags.WITH_OBJECT);
	}

	protected void OnVehicleRosterChanged(IEntity subject, bool vehicle, bool registered)
	{
		if (registered && vehicle) CollectVehicleDiscoveryCandidate(subject);
	}

	protected bool CollectVehicleDiscoveryCandidate(IEntity entity)
	{
		IEntity vehicle = ResolveDrivableVehicleRoot(entity);
		if (!vehicle || m_mKnownVehicles.Contains(vehicle))
			return true;

		m_mKnownVehicles.Set(vehicle, true);
		RV_ZoneMembershipMetrics.IncrementVehicleRootsDiscovered();
		return true;
	}

	protected IEntity ResolveDrivableVehicleRoot(IEntity entity)
	{
		IEntity candidate = entity;
		while (candidate)
		{
			if (IsDrivableVehicle(candidate))
				return candidate;
			candidate = candidate.GetParent();
		}
		return null;
	}

	protected bool IsDrivableVehicle(IEntity entity)
	{
		if (!entity || entity.IsDeleted())
			return false;

		return BaseVehicleControllerComponent.Cast(entity.FindComponent(BaseVehicleControllerComponent)) != null;
	}

	protected void DispatchLocal(RV_ZoneMembershipRegistration registration, RV_LocalBoundaryObservation observation)
	{
		if (!registration || !registration.Active || !registration.Consumer)
			return;
		if (m_LocalSchedule.Find(registration.Consumer) != registration)
			return;

		RV_ZoneMembershipMetrics.IncrementCallbacksDispatched();
		registration.Consumer.OnLocalBoundaryObservation(observation);
	}

	protected void DispatchServerPlayer(RV_ZoneMembershipRegistration registration, RV_PlayerBoundaryPass pass)
	{
		if (!registration || !registration.Active || !registration.Consumer)
			return;
		if (m_ServerPlayerSchedule.Find(registration.Consumer) != registration)
			return;

		// Acknowledge before invoking user code, which may unregister/re-register
		// this consumer. Receipt belongs to this exact registration instance.
		for (int index = 0; pass && index < pass.GetCount(); index++)
		{
			RV_PlayerBoundaryObservation observation = pass.Get(index);
			if (!observation || observation.GetStatus() != RV_EZoneMembershipStatus.RV_MEMBERSHIP_DISCONNECTED)
				continue;
			RV_ZoneMembershipDisconnectDelivery delivery = m_mPlayerDisconnects.Get(observation.GetPlayerId());
			if (delivery)
				delivery.PendingConsumers.RemoveItem(registration);
		}

		RV_ZoneMembershipMetrics.IncrementCallbacksDispatched();
		registration.Consumer.OnServerPlayerBoundaryPass(pass);
		PrunePlayerDisconnects();
	}

	protected void DispatchServerVehicle(RV_ZoneMembershipRegistration registration, RV_VehicleBoundaryPass pass)
	{
		if (!registration || !registration.Active || !registration.Consumer)
			return;
		if (m_ServerVehicleSchedule.Find(registration.Consumer) != registration)
			return;

		RV_ZoneMembershipMetrics.IncrementCallbacksDispatched();
		registration.Consumer.OnServerVehicleBoundaryPass(pass);
	}

	// One call serves every lane at its nearest deadline, the vehicle census included.
	protected void ScheduleLanes()
	{
		if (!m_bStarted || !GetGame())
			return;

		GetGame().GetCallqueue().Remove(ProcessLanes);
		if (m_LocalSchedule.Count() == 0 && m_ServerPlayerSchedule.Count() == 0 && m_ServerVehicleSchedule.Count() == 0)
			return;

		float deadline = Math.Min(m_LocalSchedule.GetNearestDeadline(), m_ServerPlayerSchedule.GetNearestDeadline());
		if (m_ServerVehicleSchedule.Count() > 0)
			deadline = Math.Min(deadline, Math.Min(m_ServerVehicleSchedule.GetNearestDeadline(), m_fNextVehicleCensusTimeMs));
		GetGame().GetCallqueue().CallLater(ProcessLanes, Math.Ceil(Math.Max(deadline - GetNowMs(), 0)), false);
	}

	protected void ProcessLanes()
	{
		if (!m_bStarted)
			return;

		float nowMs = GetNowMs();
		if (m_LocalSchedule.HasDue(nowMs))
		{
			RV_LocalBoundaryObservation observation = GetLocalSeedObservation(nowMs);
			array<ref RV_ZoneMembershipRegistration> localRegistrations = {};
			m_LocalSchedule.CopyRegistrations(localRegistrations);
			foreach (RV_ZoneMembershipRegistration localRegistration : localRegistrations)
			{
				if (!RV_ZoneMembershipSchedule.IsDue(nowMs, localRegistration.NextDueMs))
					continue;
				DispatchLocal(localRegistration, observation);
				m_LocalSchedule.MarkDispatched(localRegistration, nowMs);
			}
			m_bLocalSeedCacheValid = false;
		}

		if (m_ServerPlayerSchedule.HasDue(nowMs))
		{
			RV_PlayerBoundaryPass playerPass = GetPlayerSeedPass(nowMs);
			array<ref RV_ZoneMembershipRegistration> playerRegistrations = {};
			m_ServerPlayerSchedule.CopyRegistrations(playerRegistrations);
			foreach (RV_ZoneMembershipRegistration playerRegistration : playerRegistrations)
			{
				if (!RV_ZoneMembershipSchedule.IsDue(nowMs, playerRegistration.NextDueMs))
					continue;
				DispatchServerPlayer(playerRegistration, playerPass);
				m_ServerPlayerSchedule.MarkDispatched(playerRegistration, nowMs);
			}
			m_bPlayerSeedCacheValid = false;
		}

		if (m_ServerVehicleSchedule.HasDue(nowMs))
		{
			RV_VehicleBoundaryPass vehiclePass = GetVehicleSeedPass(nowMs);
			array<ref RV_ZoneMembershipRegistration> vehicleRegistrations = {};
			m_ServerVehicleSchedule.CopyRegistrations(vehicleRegistrations);
			foreach (RV_ZoneMembershipRegistration vehicleRegistration : vehicleRegistrations)
			{
				if (!RV_ZoneMembershipSchedule.IsDue(nowMs, vehicleRegistration.NextDueMs))
					continue;
				DispatchServerVehicle(vehicleRegistration, vehiclePass);
				m_ServerVehicleSchedule.MarkDispatched(vehicleRegistration, nowMs);
			}
			m_bVehicleSeedCacheValid = false;
		}
		else if (m_ServerVehicleSchedule.Count() > 0)
		{
			BaseWorld world;
			if (GetGame())
				world = GetGame().GetWorld();
			DiscoverVehiclesIfDue(world, nowMs);
		}
		ScheduleLanes();
	}

	override void OnDelete(IEntity owner)
	{
		RV_ZoneMembershipMetrics.PrintSummary("membership_component_deleted");
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TryBindPlayZone);
			GetGame().GetCallqueue().Remove(ProcessLanes);
		}

		UnsubscribeFromPlayZone();
		if (m_LocalSchedule)
			m_LocalSchedule.RemoveAll();
		if (m_ServerPlayerSchedule)
			m_ServerPlayerSchedule.RemoveAll();
		if (m_ServerVehicleSchedule)
			m_ServerVehicleSchedule.RemoveAll();
		m_mKnownPlayers.Clear();
		m_mPlayerDisconnects.Clear();
		m_mKnownVehicles.Clear();
		m_VehicleRoster.GetOnChanged().Remove(OnVehicleRosterChanged);
		m_VehicleRoster.Unbind();
		m_PlayZone = null;
		m_Owner = null;
		m_bStarted = false;
		super.OnDelete(owner);
	}
}
