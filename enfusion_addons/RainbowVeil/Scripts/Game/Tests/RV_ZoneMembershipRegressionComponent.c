// Focused integration regressions for membership delivery, not native effects.
// Run only in RV_ZoneMembershipRegression. The test clock and local subject are
// controlled; registrations, dispatch, player batches, provider refresh and the
// bleed consumer's cleanup use the production implementations.

class RV_MembershipRegressionServiceComponentClass : RV_ZoneMembershipComponentClass
{
}

class RV_MembershipRegressionServiceComponent : RV_ZoneMembershipComponent
{
	float NowMs;
	int LocalBuilds;
	int PlayerBuilds;
	int VehicleBuilds;
	bool UseRealQuery;

	void ResetForTest(bool useRealQuery = false)
	{
		UnsubscribeFromPlayZone();
		m_LocalSchedule.RemoveAll();
		m_ServerPlayerSchedule.RemoveAll();
		m_ServerVehicleSchedule.RemoveAll();
		m_mKnownPlayers.Clear();
		m_mPlayerDisconnects.Clear();
		m_mKnownVehicles.Clear();
		m_bLocalSeedCacheValid = false;
		m_bPlayerSeedCacheValid = false;
		m_bVehicleSeedCacheValid = false;
		m_bBuildingLocalObservation = false;
		m_bBuildingPlayerPass = false;
		m_bBuildingVehiclePass = false;
		m_PlayZone = null;
		m_bProviderReady = false;
		m_eProviderStatus = RV_EPlayZoneStatus.UNINITIALIZED;
		m_iSnapshotSerial = 0;
		NowMs = 0;
		LocalBuilds = 0;
		PlayerBuilds = 0;
		VehicleBuilds = 0;
		m_fNextVehicleCensusTimeMs = 0;
		UseRealQuery = useRealQuery;
		m_bStarted = !useRealQuery;
		if (useRealQuery)
			StartMembershipRuntime();
	}

	void SeedPreviouslyConnectedPlayer(int playerId)
	{
		m_mKnownPlayers.Set(playerId, true);
	}

	void ProcessLocalAt(float nowMs)
	{
		NowMs = nowMs;
		ProcessLanes();
	}

	void ProcessPlayersAt(float nowMs)
	{
		NowMs = nowMs;
		ProcessLanes();
	}

	void ProcessVehiclesAt(float nowMs)
	{
		NowMs = nowMs;
		ProcessLanes();
	}

	int GetPendingDisconnectCount() { return m_mPlayerDisconnects.Count(); }

	override protected float GetNowMs()
	{
		return NowMs;
	}

	// Tests drive deadlines explicitly, without adding callbacks to the world.
	override protected void ScheduleLanes() {}

	override protected RV_LocalBoundaryObservation BuildLocalObservation(float nowMs)
	{
		LocalBuilds++;
		RV_LocalBoundaryObservation observation = new RV_LocalBoundaryObservation();
		observation.ConfigureUnavailable(
			RV_EZoneMembershipStatus.RV_MEMBERSHIP_NO_CONTROLLER, 1);
		return observation;
	}

	override protected RV_PlayerBoundaryPass BuildPlayerPass(float nowMs)
	{
		PlayerBuilds++;
		return super.BuildPlayerPass(nowMs);
	}

	override protected RV_VehicleBoundaryPass BuildVehiclePass(float nowMs)
	{
		VehicleBuilds++;
		return super.BuildVehiclePass(nowMs);
	}

	// Vehicle registration tests need pass delivery, not a world-wide census.
	override protected void DiscoverVehicles(BaseWorld world) {}

	override protected bool AcquireBoundaryQuery(out RV_BoundaryQuery query)
	{
		if (UseRealQuery)
			return super.AcquireBoundaryQuery(query);

		RV_ZoneCircle source = new RV_ZoneCircle();
		source.Configure(vector.Zero, 25);
		RV_ZoneQuery zoneQuery = new RV_ZoneQuery(source.CreateSnapshot(), 1);
		query = new RV_BoundaryQuery(zoneQuery, 40);
		return query.IsValid();
	}
}

class RV_MembershipRegressionConsumerComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_MembershipRegressionConsumerComponent : RV_RuntimeRuleComponent
{
	int LocalCallbacks;
	int PlayerCallbacks;
	int VehicleCallbacks;
	bool ReceivedDisconnected;
	ref RV_LocalBoundaryObservation LastLocal;
	ref RV_PlayerBoundaryPass LastPlayerPass;
	ref RV_VehicleBoundaryPass LastVehiclePass;
	RV_PlayZoneComponent WatchedProvider;
	RV_MembershipRegressionServiceComponent Membership;
	RV_RuntimeRuleComponent RegisterOnNextLocalCallback;
	RV_RuntimeRuleComponent RegisterOnNextPlayerCallback;
	RV_RuntimeRuleComponent RegisterOnNextVehicleCallback;
	RV_RuntimeRuleComponent UnregisterOnNextLocalCallback;

	void ResetProbe()
	{
		LocalCallbacks = 0;
		PlayerCallbacks = 0;
		VehicleCallbacks = 0;
		ReceivedDisconnected = false;
		LastLocal = null;
		LastPlayerPass = null;
		LastVehiclePass = null;
		if (WatchedProvider)
			WatchedProvider.GetOnSnapshotChanged().Remove(OnProviderChanged);
		WatchedProvider = null;
		Membership = null;
		RegisterOnNextLocalCallback = null;
		RegisterOnNextPlayerCallback = null;
		RegisterOnNextVehicleCallback = null;
		UnregisterOnNextLocalCallback = null;
	}

	override void OnLocalBoundaryObservation(RV_LocalBoundaryObservation observation)
	{
		LocalCallbacks++;
		LastLocal = observation;
		RV_RuntimeRuleComponent pendingRegistration = RegisterOnNextLocalCallback;
		RegisterOnNextLocalCallback = null;
		if (pendingRegistration)
			Membership.RegisterLocalConsumer(pendingRegistration, 100);
		RV_RuntimeRuleComponent pendingRemoval = UnregisterOnNextLocalCallback;
		UnregisterOnNextLocalCallback = null;
		if (pendingRemoval)
			Membership.UnregisterConsumer(pendingRemoval);
	}

	override void OnServerPlayerBoundaryPass(RV_PlayerBoundaryPass pass)
	{
		PlayerCallbacks++;
		LastPlayerPass = pass;
		for (int index = 0; pass && index < pass.GetCount(); index++)
		{
			if (pass.Get(index).GetStatus()
				== RV_EZoneMembershipStatus.RV_MEMBERSHIP_DISCONNECTED)
				ReceivedDisconnected = true;
		}
		RV_RuntimeRuleComponent pendingRegistration = RegisterOnNextPlayerCallback;
		RegisterOnNextPlayerCallback = null;
		if (pendingRegistration)
			Membership.RegisterServerPlayerConsumer(pendingRegistration, 100);
	}

	override void OnServerVehicleBoundaryPass(RV_VehicleBoundaryPass pass)
	{
		VehicleCallbacks++;
		LastVehiclePass = pass;
		RV_RuntimeRuleComponent pendingRegistration = RegisterOnNextVehicleCallback;
		RegisterOnNextVehicleCallback = null;
		if (pendingRegistration)
			Membership.RegisterServerVehicleConsumer(pendingRegistration, 100);
	}

	void RestartOnProviderChanges(RV_PlayZoneComponent provider)
	{
		WatchedProvider = provider;
		WatchedProvider.GetOnSnapshotChanged().Insert(OnProviderChanged);
	}

	protected void OnProviderChanged(RV_PlayZoneComponent provider,
		RV_ZoneShape snapshot, int serial, RV_EPlayZoneStatus status)
	{
		// Reproduce the production rules' synchronous configuration restart.
		Membership.RegisterServerPlayerConsumer(this, 100);
	}
}

class RV_MembershipRegressionSlowConsumerComponentClass : RV_MembershipRegressionConsumerComponentClass
{
}

class RV_MembershipRegressionSlowConsumerComponent : RV_MembershipRegressionConsumerComponent
{
}

class RV_MembershipRegressionBleedComponentClass : RV_RuleBleedComponentClass
{
}

class RV_MembershipRegressionBleedComponent : RV_RuleBleedComponent
{
	// Only the test runner starts this probe. Suppressing the startup hook keeps
	// a live native-effect rule from registering after the synchronous assertions.
	override void OnGameModeStart() {}

	void TrackPlayerForTest(int playerId)
	{
		m_bRunning = true;
		m_bMembershipRegistered = true;
		// A null character isolates state cleanup from native damage resources.
		m_mPlayerStates.Set(playerId, new RV_RuleBleedPlayerState(null));
	}

	bool HasTrackedPlayer(int playerId)
	{
		return m_mPlayerStates.Contains(playerId);
	}

	void ResetForTest()
	{
		ClearAllPlayerStates("regression_fixture_cleanup");
		m_bMembershipRegistered = false;
		m_bRunning = false;
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Validation", description: "Runs only the focused membership delivery regressions.")]
class RV_ZoneMembershipRegressionComponentClass : ScriptComponentClass
{
}

class RV_ZoneMembershipRegressionComponent : ScriptComponent
{
	protected ref RV_ZoneMembershipTestState m_State;
	protected RV_MembershipRegressionServiceComponent m_Service;
	protected RV_MembershipRegressionConsumerComponent m_Fast;
	protected RV_MembershipRegressionSlowConsumerComponent m_Slow;
	protected RV_MembershipRegressionBleedComponent m_Bleed;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_State = new RV_ZoneMembershipTestState();
		m_Service = RV_MembershipRegressionServiceComponent.Cast(
			owner.FindComponent(RV_MembershipRegressionServiceComponent));
		m_Fast = RV_MembershipRegressionConsumerComponent.Cast(
			owner.FindComponent(RV_MembershipRegressionConsumerComponent));
		m_Slow = RV_MembershipRegressionSlowConsumerComponent.Cast(
			owner.FindComponent(RV_MembershipRegressionSlowConsumerComponent));
		m_Bleed = RV_MembershipRegressionBleedComponent.Cast(
			owner.FindComponent(RV_MembershipRegressionBleedComponent));
		if (!m_Service || !m_Fast || !m_Slow || !m_Bleed || m_Fast == m_Slow)
		{
			m_State.Check(false, "regression_fixture_components_available");
			PrintResult();
			return;
		}

		TestSharedSeedAndCadence();
		TestUnregistrationDuringDispatch();
		TestRegistrationDuringDispatch();
		TestServerRegistrationDuringDispatch();
		TestDisconnectDelivery();
		TestDisconnectUnregistration();
		TestBleedMissingPlayerCleanup();
		TestProviderRecovery(owner);
		TestProviderRecoveryRestartsConsumer(owner);
		ResetProbes();
		PrintResult();
	}

	protected void ResetProbes()
	{
		m_Service.ResetForTest();
		m_Fast.ResetProbe();
		m_Slow.ResetProbe();
		m_Bleed.ResetForTest();
	}

	protected void TestSharedSeedAndCadence()
	{
		ResetProbes();
		m_Service.RegisterLocalConsumer(m_Fast, 50);
		m_Service.RegisterLocalConsumer(m_Slow, 100);
		m_State.Check(m_Service.LocalBuilds == 1 && m_Fast.LastLocal == m_Slow.LastLocal,
			"service_registration_shares_one_seed");
		m_Service.ProcessLocalAt(50);
		m_State.Check(m_Fast.LocalCallbacks == 2 && m_Slow.LocalCallbacks == 1,
			"service_dispatches_only_50ms_consumer");
		m_Service.ProcessLocalAt(100);
		m_State.Check(m_Service.LocalBuilds == 3
			&& m_Fast.LocalCallbacks == 3 && m_Slow.LocalCallbacks == 2
			&& m_Fast.LastLocal == m_Slow.LastLocal,
			"service_shared_due_pass_samples_once");
		m_Service.ProcessLocalAt(500);
		m_Service.ProcessLocalAt(500);
		m_State.Check(m_Fast.LocalCallbacks == 4 && m_Slow.LocalCallbacks == 3,
			"service_delayed_frame_does_not_catch_up");
		m_Service.UnregisterConsumer(m_Fast);
		m_Service.UnregisterConsumer(m_Slow);
		m_Service.UnregisterConsumer(m_Slow);
		m_Service.ProcessLocalAt(1000);
		m_State.Check(m_Service.GetLocalConsumerCount() == 0 && m_Service.LocalBuilds == 4,
			"service_empty_lane_stops_and_unregister_is_idempotent");
	}

	protected void TestRegistrationDuringDispatch()
	{
		ResetProbes();
		m_Service.RegisterLocalConsumer(m_Fast, 100);
		m_Fast.Membership = m_Service;
		m_Fast.RegisterOnNextLocalCallback = m_Slow;
		m_Service.ProcessLocalAt(100);
		m_State.Check(m_Slow.LocalCallbacks == 1,
			"registration_during_dispatch_seeds_new_consumer_once");
		m_State.Check(m_Service.LocalBuilds == 2,
			"registration_during_dispatch_does_not_resample_subject");
		m_State.Check(m_Fast.LastLocal == m_Slow.LastLocal,
			"registration_during_dispatch_receives_inflight_observation");
	}

	protected void TestUnregistrationDuringDispatch()
	{
		ResetProbes();
		m_Service.RegisterLocalConsumer(m_Fast, 100);
		m_Service.RegisterLocalConsumer(m_Slow, 100);
		m_Fast.Membership = m_Service;
		m_Fast.UnregisterOnNextLocalCallback = m_Slow;
		m_Service.ProcessLocalAt(100);
		m_State.Check(m_Fast.LocalCallbacks == 2 && m_Slow.LocalCallbacks == 1
			&& m_Service.GetLocalConsumerCount() == 1,
			"unregister_during_dispatch_suppresses_removed_consumer");
	}

	protected void TestServerRegistrationDuringDispatch()
	{
		ResetProbes();
		m_Service.RegisterServerPlayerConsumer(m_Fast, 100);
		m_Fast.Membership = m_Service;
		m_Fast.RegisterOnNextPlayerCallback = m_Slow;
		m_Service.ProcessPlayersAt(100);
		m_State.Check(m_Slow.PlayerCallbacks == 1 && m_Service.PlayerBuilds == 2,
			"player_registration_during_dispatch_does_not_rebuild_batch");
		m_State.Check(m_Fast.LastPlayerPass == m_Slow.LastPlayerPass,
			"player_registration_during_dispatch_receives_inflight_pass");

		ResetProbes();
		m_Service.RegisterServerVehicleConsumer(m_Fast, 100);
		m_Fast.Membership = m_Service;
		m_Fast.RegisterOnNextVehicleCallback = m_Slow;
		m_Service.ProcessVehiclesAt(100);
		m_State.Check(m_Slow.VehicleCallbacks == 1 && m_Service.VehicleBuilds == 2,
			"vehicle_registration_during_dispatch_does_not_rebuild_batch");
		m_State.Check(m_Fast.LastVehiclePass == m_Slow.LastVehiclePass,
			"vehicle_registration_during_dispatch_receives_inflight_pass");
	}

	protected void TestDisconnectDelivery()
	{
		ResetProbes();
		PlayerManager playerManager = GetGame().GetPlayerManager();
		m_State.Check(playerManager != null, "disconnect_fixture_player_manager_available");
		if (!playerManager)
			return;
		array<int> connected = {};
		playerManager.GetPlayers(connected);
		int departedId = 170017;
		m_State.Check(connected.Find(departedId) == -1,
			"disconnect_fixture_id_is_not_connected");
		m_Service.RegisterServerPlayerConsumer(m_Fast, 100);
		m_Service.RegisterServerPlayerConsumer(m_Slow, 250);
		m_Service.RegisterServerPlayerConsumer(m_Bleed, 250);
		m_Service.SeedPreviouslyConnectedPlayer(departedId);
		m_Bleed.TrackPlayerForTest(departedId);
		m_Service.ProcessPlayersAt(100);
		m_State.Check(m_Fast.ReceivedDisconnected,
			"fast_consumer_receives_disconnected_record");
		m_Service.ProcessPlayersAt(250);
		m_State.Check(m_Slow.ReceivedDisconnected,
			"slow_consumer_also_receives_disconnected_record");
		m_State.Check(!m_Bleed.HasTrackedPlayer(departedId),
			"bleed_cleans_disconnected_player_with_faster_peer");
		m_State.Check(m_Fast.PlayerCallbacks == 3 && m_Slow.PlayerCallbacks == 2,
			"disconnect_retention_does_not_add_callbacks_between_deadlines");
		m_Fast.ReceivedDisconnected = false;
		m_Service.ProcessPlayersAt(350);
		m_State.Check(!m_Fast.ReceivedDisconnected && m_Service.GetPendingDisconnectCount() == 0,
			"disconnect_is_retired_after_all_consumers_receive_it");
	}

	protected void TestDisconnectUnregistration()
	{
		ResetProbes();
		m_Service.RegisterServerPlayerConsumer(m_Fast, 100);
		m_Service.RegisterServerPlayerConsumer(m_Slow, 250);
		m_Service.SeedPreviouslyConnectedPlayer(170017);
		m_Service.ProcessPlayersAt(100);
		m_State.Check(m_Service.GetPendingDisconnectCount() == 1,
			"disconnect_waits_for_slow_consumer");
		m_Service.UnregisterConsumer(m_Slow);
		m_Fast.ReceivedDisconnected = false;
		m_Service.ProcessPlayersAt(200);
		m_State.Check(!m_Fast.ReceivedDisconnected && m_Service.GetPendingDisconnectCount() == 0,
			"unregistering_slow_consumer_retires_pending_disconnect");
	}

	protected void TestBleedMissingPlayerCleanup()
	{
		ResetProbes();
		m_Bleed.TrackPlayerForTest(170017);
		RV_PlayerBoundaryPass emptyPass = new RV_PlayerBoundaryPass();
		emptyPass.Configure(1, RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY);
		m_Bleed.OnServerPlayerBoundaryPass(emptyPass);
		m_State.Check(!m_Bleed.HasTrackedPlayer(170017),
			"bleed_reconciles_absent_player_without_disconnect_record");
	}

	protected void TestProviderRecovery(IEntity owner)
	{
		ResetProbes();
		RV_PlayZoneComponent provider = RV_PlayZoneComponent.Cast(
			owner.FindComponent(RV_PlayZoneComponent));
		m_State.Check(provider != null, "recovery_fixture_provider_available");
		if (!provider)
			return;
		RV_ZoneCircle source = new RV_ZoneCircle();
		source.Configure(vector.Zero, 0);
		provider.SetZoneShape(source);
		m_Service.ResetForTest(true);
		m_Service.RegisterServerPlayerConsumer(m_Fast, 100);
		m_State.Check(m_Fast.LastPlayerPass && !m_Fast.LastPlayerPass.IsAvailable(),
			"unavailable_provider_delivers_unavailable_pass");
		// Mutating a dynamic source does not push an event. A provider query must
		// refresh it, exactly as after a transient source/streaming dependency.
		source.Configure(vector.Zero, 25);
		m_Service.ProcessPlayersAt(100);
		m_State.Check(m_Fast.LastPlayerPass && m_Fast.LastPlayerPass.IsAvailable(),
			"membership_recovers_provider_without_another_query_consumer");
		RV_BoundaryQuery directQuery;
		m_State.Check(RV_BoundaryRuntime.AcquireBoundaryQueryForProvider(owner, provider, directQuery),
			"same_provider_is_recoverable_through_direct_query");
		m_Service.ProcessPlayersAt(200);
		m_State.Check(m_Fast.LastPlayerPass && m_Fast.LastPlayerPass.IsAvailable(),
			"membership_recovers_after_external_query_refreshes_provider");

		m_State.Check(provider.SetRuntimeAvailable(false) && provider.BeginRetainedQueryScope(),
			"recovery_fixture_opens_retained_authority_scope");
		m_Service.ProcessPlayersAt(300);
		m_State.Check(m_Fast.LastPlayerPass && !m_Fast.LastPlayerPass.IsAvailable(),
			"recovery_refresh_does_not_expose_retained_authority_query");
		m_State.Check(provider.EndRetainedQueryScope() && provider.SetRuntimeAvailable(true),
			"recovery_fixture_restores_public_availability");
		m_Service.ProcessPlayersAt(400);
		m_State.Check(m_Fast.LastPlayerPass && m_Fast.LastPlayerPass.IsAvailable(),
			"membership_resumes_after_public_availability_is_restored");
	}

	protected void TestProviderRecoveryRestartsConsumer(IEntity owner)
	{
		ResetProbes();
		RV_PlayZoneComponent provider = RV_PlayZoneComponent.Cast(
			owner.FindComponent(RV_PlayZoneComponent));
		RV_ZoneCircle source = new RV_ZoneCircle();
		source.Configure(vector.Zero, 0);
		provider.SetZoneShape(source);
		m_Service.ResetForTest(true);
		m_Service.RegisterServerPlayerConsumer(m_Fast, 100);
		m_Fast.Membership = m_Service;
		m_Fast.RestartOnProviderChanges(provider);
		source.Configure(vector.Zero, 25);
		m_Service.ProcessPlayersAt(100);
		m_State.Check(m_Fast.LastPlayerPass && m_Fast.LastPlayerPass.IsAvailable(),
			"provider_refresh_restart_receives_completed_ready_pass");
		m_State.Check(m_Service.PlayerBuilds == 2 && m_Service.GetServerPlayerConsumerCount() == 1,
			"provider_refresh_restart_does_not_build_nested_player_pass");
	}

	protected void PrintResult()
	{
		LogLevel resultLevel = LogLevel.NORMAL;
		if (m_State.Failed > 0)
			resultLevel = LogLevel.ERROR;
		PrintFormat("RV_MEMBERSHIP_REGRESSION event=complete passed=%1 failed=%2",
			m_State.Passed, m_State.Failed, level: resultLevel);
	}
}
