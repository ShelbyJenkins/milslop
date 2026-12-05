// Shared bindings between Mil Slop Core and the configured scenario services.

class MS_ScenarioArenaBinding : MS_ArenaBinding
{
	protected string m_sWorldId;
	protected string m_sArenaId;
	protected RV_PlayZoneSelectionComponent m_Selection;
	protected RV_PlayZoneComponent m_PlayZone;
	protected string m_sActiveArenaId;
	protected ref MS_ArenaContentDefinition m_Content;
	protected ref MS_ArenaContentBuild m_ContentBuild;
	protected ref map<int, ref MS_ArenaContentDefinition> m_WarmupContent;
	protected ref MS_ArenaContentBuild m_WarmupBuild;
	protected ref MS_MatchContext m_ActivatingContext;
	protected bool m_bEnvironmentApplied;
	protected MS_MatchupEntity m_ActiveMatchup;
	protected ref MS_RiverCurrentOverrides m_RiverCurrents = new MS_RiverCurrentOverrides();
	protected ref MS_ScenarioMatchEnvironment m_MatchEnvironment =
		new MS_ScenarioMatchEnvironment();

	void MS_ScenarioArenaBinding(string worldId, string arenaId, MS_ArenaContentDefinition content = null,
		map<int, ref MS_ArenaContentDefinition> warmupContent = null)
	{
		m_sWorldId = worldId;
		m_sArenaId = arenaId;
		m_Content = content;
		m_WarmupContent = warmupContent;
		if (!m_Content)
			m_Content = new MS_ArenaContentDefinition();
	}

	override bool Activate(
		MS_MatchContext context,
		out string failureReason)
	{
		failureReason = "";
		if (!context
			|| context.m_sWorldId != m_sWorldId
			|| context.m_sArenaId != m_sArenaId)
		{
			failureReason = "scenario binding received a mismatched match context";
			return false;
		}
		if (!ResolveRuntime(failureReason))
			return false;
		IEntity featureOwner = RV_RuntimeComponent.ResolveFeatureOwner(GetGame().GetGameMode());
		RV_BoundaryCurtainComponent curtain;
		if (featureOwner) curtain = RV_BoundaryCurtainComponent.Cast(featureOwner.FindComponent(RV_BoundaryCurtainComponent));
		if (!curtain) { failureReason = "scenario boundary service unavailable"; return false; }
		// Select and validate the arena without building walls that warm-up would immediately remove.
		if (!m_PlayZone.SetRuntimeAvailable(false))
		{
			failureReason = "could not suspend the arena during warmup preparation";
			return false;
		}
		curtain.SetMatchSpawnParent(context.m_ArenaLayer);

		if (!m_Selection.SelectZoneById(context.m_sArenaId)
			|| m_PlayZone.GetActiveZoneId() != context.m_sArenaId)
		{
			failureReason = "RainbowVeil rejected arena ID "
				+ context.m_sArenaId;
			return false;
		}
		// The matchup this match plays is the RainbowVeil override host when
		// it carries a Settings child or legacy direct settings components.
		// Every RV consumer reads only its authored changes over the arena's
		// settings; a matchup without either clears any earlier override.
		MS_CompiledMatchupAuthoring matchup;
		if (!ResolveCompiledMatchup(context, matchup, failureReason))
			return false;
		MS_ArenaContentDefinition warmup;
		if (!m_WarmupContent || !m_WarmupContent.Find(matchup.m_iWarmupAreaId, warmup))
		{
			failureReason = "scenario warmup content was not compiled for area " + matchup.m_iWarmupAreaId.ToString();
			return false;
		}
		string overrideKey = "";
		IEntity overrideHost;
		if (RV_SettingsComponent.HasAny(matchup.m_Matchup))
		{
			overrideKey = matchup.m_sMatchupId;
			overrideHost = matchup.m_Matchup;
		}
		if (!m_Selection.SelectOverride(overrideKey, overrideHost))
		{
			if (overrideKey.IsEmpty())
			{
				failureReason =
					"RainbowVeil rejected clearing the settings override for "
					+ context.m_sPlaylistEntryId;
			}
			else
			{
				failureReason = "RainbowVeil rejected settings override "
					+ overrideKey;
			}
			return false;
		}

		if (!m_PlayZone.BeginRetainedQueryScope())
		{
			failureReason = "selected scenario arena did not become ready";
			return false;
		}
		RV_ZoneQuery query;
		bool acquired = m_PlayZone.AcquireQuery(query);
		m_PlayZone.EndRetainedQueryScope();
		if (!acquired) { failureReason = "selected arena has no ready query"; return false; }
		RV_ZoneShape shape = query.GetShape();
		if (!shape) { failureReason = "selected arena has no ready shape"; return false; }
		vector centre = shape.GetCentre();
		centre[1] = GetGame().GetWorld().GetSurfaceY(centre[0], centre[2]);
		if (context.m_MatchRoot) context.m_MatchRoot.SetOrigin(centre);
		if (context.m_ArenaLayer) context.m_ArenaLayer.SetOrigin(centre);
		if (context.m_ActorsLayer) context.m_ActorsLayer.SetOrigin(centre);

		m_sActiveArenaId = context.m_sArenaId;
		m_ActivatingContext = context;
		m_ActiveMatchup = matchup.m_Matchup;
		SetLoadoutTeams(matchup.m_aTeams);
		context.m_GameplayEnvironment = new MS_ScenarioGameplayEnvironment();
		m_bEnvironmentApplied = false;
		bool buildWarmup = true;
#ifdef WORKBENCH
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		if (request && !request.IsPreview()) buildWarmup = request.IncludesWarmup();
#endif
		if (buildWarmup)
		{
			m_WarmupBuild = new MS_ArenaContentBuild(warmup, context, true);
			PrintFormat("MS_WARMUP_BUILD event=started generation=%1 areaId=%2 placements=%3",
				context.m_iGeneration, matchup.m_iWarmupAreaId, warmup.m_aPlacements.Count(), level: LogLevel.DEBUG);
		}
		string overrideLabel = overrideKey;
		if (overrideLabel.IsEmpty())
			overrideLabel = "none";
		PrintFormat(
			"MS_SCENARIO event=arena_activated arenaId=%1 generation=%2 snapshot=%3 override=%4",
			m_sActiveArenaId,
			context.m_iGeneration,
			m_PlayZone.GetSnapshotSerial(),
			overrideLabel,
			level: LogLevel.DEBUG
		);
		return true;
	}

	override MS_EOperationStatus PollActivation(out string failureReason)
	{
		if (!m_ActivatingContext)
		{
			failureReason = "scenario arena content build was not started";
			return MS_EOperationStatus.FAILED;
		}
		MS_EOperationStatus status = MS_EOperationStatus.SUCCEEDED;
		if (m_WarmupBuild) status = m_WarmupBuild.Poll(failureReason);
		if (status != MS_EOperationStatus.SUCCEEDED)
			return status;
		if (!m_bEnvironmentApplied && m_ActivatingContext)
		{
			// Warmup sees the selected environment; arena props are built later.
			string reason;
			if (!m_RiverCurrents.Apply(m_ActiveMatchup, reason))
				PrintFormat("MS_RIVER event=apply_skipped generation=%1 reason=%2", m_ActivatingContext.m_iGeneration, reason, level: LogLevel.WARNING);
			m_MatchEnvironment.ApplyForMatch(m_ActivatingContext, reason);
			MS_ScenarioSeaComponent sea = MS_ScenarioSeaComponent.Resolve(reason);
			if (!sea || !sea.Apply(m_ActivatingContext, reason))
				PrintFormat("MS_SEA event=apply_skipped generation=%1 reason=%2", m_ActivatingContext.m_iGeneration, reason, level: LogLevel.WARNING);
			MS_ScenarioWeatherComponent weather = MS_ScenarioWeatherComponent.Resolve(reason);
			if (!weather || !weather.Apply(m_ActivatingContext, reason))
				PrintFormat("MS_WEATHER event=apply_skipped generation=%1 reason=%2", m_ActivatingContext.m_iGeneration, reason, level: LogLevel.WARNING);
			m_bEnvironmentApplied = true;
		}
		return status;
	}

	override MS_EOperationStatus BeginCombatConstruction(out string failureReason)
	{
		if (!m_ActivatingContext || !m_ActivatingContext.m_WarmupEntities
			|| m_ActivatingContext.m_WarmupEntities.IsOpen()
			|| !m_ActivatingContext.m_WarmupEntities.IsDisposalComplete())
		{
			failureReason = "combat construction requires completed warmup disposal";
			return MS_EOperationStatus.FAILED;
		}
		if (!m_ContentBuild)
		{
			m_ContentBuild = new MS_ArenaContentBuild(m_Content, m_ActivatingContext);
			PrintFormat("MS_ARENA_BUILD event=started generation=%1 placements=%2 warmupRemaining=%3",
				m_ActivatingContext.m_iGeneration, m_Content.m_aPlacements.Count(), m_ActivatingContext.m_WarmupEntities.CountRemaining(), level: LogLevel.DEBUG);
		}
		return PollCombatConstruction(failureReason);
	}

	override MS_EOperationStatus PollCombatConstruction(out string failureReason)
	{
		if (!m_ContentBuild)
		{
			failureReason = "combat construction was not started";
			return MS_EOperationStatus.FAILED;
		}
		MS_EOperationStatus status = m_ContentBuild.Poll(failureReason);
		if (status != MS_EOperationStatus.SUCCEEDED) return status;
		if (!m_PlayZone || !m_PlayZone.IsReady())
		{
			failureReason = "RainbowVeil rejected combat construction";
			return MS_EOperationStatus.FAILED;
		}
		IEntity features = RV_RuntimeComponent.ResolveFeatureOwner(GetGame().GetGameMode());
		RV_BoundaryCurtainComponent curtain;
		if (features) curtain = RV_BoundaryCurtainComponent.Cast(features.FindComponent(RV_BoundaryCurtainComponent));
		if (!curtain)
		{
			failureReason = "scenario boundary service unavailable";
			return MS_EOperationStatus.FAILED;
		}
		if (!curtain.IsPresentationReady(m_sActiveArenaId, m_PlayZone.GetActiveOverrideKey(), false))
			return MS_EOperationStatus.PENDING;
		return MS_EOperationStatus.SUCCEEDED;
	}

	override bool Deactivate(out string failureReason)
	{
		CancelContentBuild();
		failureReason = "";
		if (!m_PlayZone)
		{
			m_sActiveArenaId = "";
			return true;
		}
		if (m_Selection)
			m_Selection.SelectOverride("", null);
		if (!m_PlayZone.SetRuntimeAvailable(false))
		{
			failureReason = "scenario play-zone provider rejected deactivation";
			return false;
		}

		PrintFormat(
			"MS_SCENARIO event=arena_deactivated arenaId=%1",
			m_sActiveArenaId,
			level: LogLevel.DEBUG
		);
		m_sActiveArenaId = "";
		return true;
	}

	override void ForceDeactivate()
	{
		CancelContentBuild();
		if (m_Selection)
			m_Selection.SelectOverride("", null);
		if (m_PlayZone)
			m_PlayZone.SetRuntimeAvailable(false);
		m_sActiveArenaId = "";
	}

	protected void SetLoadoutTeams(array<ref MS_CompiledMatchupTeamAuthoring> teams)
	{
		MS_OPZOIdentityAdapterComponent identity = MS_OPZOIdentityAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
		if (identity)
			identity.SetMatchupTeams(teams);
	}

	protected void CancelContentBuild()
	{
		m_RiverCurrents.Reset();
		m_ActiveMatchup = null;
		SetLoadoutTeams(null);
		IEntity featureOwner = RV_RuntimeComponent.ResolveFeatureOwner(GetGame().GetGameMode());
		RV_BoundaryCurtainComponent curtain;
		if (featureOwner) curtain = RV_BoundaryCurtainComponent.Cast(featureOwner.FindComponent(RV_BoundaryCurtainComponent));
		if (curtain) curtain.StopSpawning();
		string seaFailure;
		MS_ScenarioSeaComponent sea = MS_ScenarioSeaComponent.Resolve(seaFailure);
		if (sea)
			sea.Stop(m_ActivatingContext);
		MS_ScenarioWeatherComponent weather = MS_ScenarioWeatherComponent.Resolve(seaFailure);
		if (weather)
			weather.Stop(m_ActivatingContext);
		if (m_ContentBuild)
			m_ContentBuild.Cancel();
		m_ContentBuild = null;
		if (m_WarmupBuild)
			m_WarmupBuild.Cancel();
		m_WarmupBuild = null;
		m_ActivatingContext = null;
	}

	// The compiled matchup this match plays, found by the effective matchup
	// ID the playlist entry carries. A missing matchup fails closed: the
	// playlist was compiled from these same entities moments ago.
	protected bool ResolveCompiledMatchup(
		MS_MatchContext context,
		out MS_CompiledMatchupAuthoring matchup,
		out string failureReason)
	{
		matchup = null;
		failureReason = "";
		MS_CompiledArenaAuthoring arena;
		if (!MS_MatchupCompiler.FindArenaById(
			GetGame().GetWorld(),
			context.m_sArenaId,
			arena,
			failureReason
		))
		{
			return false;
		}
		MS_CompiledMatchupAuthoring candidate =
			arena.FindCompiledMatchupById(context.m_sPlaylistEntryId);
		if (!candidate || !candidate.m_Matchup)
		{
			failureReason = string.Format(
				"authored matchup not found for %1:%2",
				context.m_sArenaId,
				context.m_sPlaylistEntryId
			);
			return false;
		}

		matchup = candidate;
		return true;
	}

	protected bool ResolveRuntime(out string failureReason)
	{
		failureReason = "";
		if (m_Selection && m_PlayZone)
			return true;
		if (!GetGame() || !GetGame().GetGameMode())
		{
			failureReason = "scenario game mode is unavailable";
			return false;
		}

		IEntity gameMode = GetGame().GetGameMode();
		m_Selection = RV_PlayZoneSelectionComponent.Cast(
			gameMode.FindComponent(RV_PlayZoneSelectionComponent)
		);
		m_PlayZone = RV_PlayZoneComponent.Cast(
			gameMode.FindComponent(RV_PlayZoneComponent)
		);
		if (!m_Selection || !m_PlayZone)
		{
			failureReason =
				"scenario scenario is missing its RainbowVeil selection runtime";
			return false;
		}
		return true;
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Scenario", description: "Supplies the scenario playlist, arena bindings, and curated modes to Mil Slop Core.")]
class MS_ScenarioHostComponentClass : MS_HostComponentClass
{
}

class MS_ScenarioHostComponent : MS_HostComponent
{
	protected static const string RELOAD_STATE_KEY = "MS_ScenarioRotation";
	protected static const int ABSENT_PEER_GRACE_MS = 180000;
	[RplProp(onRplName: "PollReloadReadiness")]
	protected int m_iScenarioEpoch = 1;
	protected int m_iReadyEpochConfirmed;
	protected WorldTimestamp m_ReloadStartedAt;
	protected WorldTimestamp m_OriginalsRetirementDeadline;
	protected int m_iOriginalsRetirementTimeoutMs;
	protected WorldTimestamp m_ReloadNextWaitLog;
	protected bool m_bScenarioReloadRequested;
	protected ref MS_RotationState m_ReloadState;

	[RplProp(onRplName: "MS_OnRetiredArenaContent")]
	protected ref array<string> m_aRetiredContentArenaIds = {};
	[RplProp(onRplName: "MS_OnRetiredArenaContent")]
	protected ref array<int> m_aRetiredContentWarmupIds = {};
	// Held until the services the deferred checks read are ready.
	protected ref MS_ScenarioCompiledAuthoring m_StartupCompiled;

	protected static bool AcceptStartupValidation(MS_StartupContext startup, out string rejectionReason)
	{
		rejectionReason = "";
		if (!startup.HasFailed())
			return true;
		foreach (string error : startup.m_aErrors)
			Print("MS_STARTUP_VALIDATION error=" + error, LogLevel.ERROR);
		rejectionReason = string.Format("startup validation found %1 errors; first: %2",
			startup.m_aErrors.Count(), startup.m_aErrors[0]);
		return false;
	}

	override protected bool PollServicesReady(out string pending, out string failure)
	{
		pending = "";
		failure = "";
		IEntity gameMode = GetOwner();
		MS_VoroSpawnAdapterComponent spawns = MS_VoroSpawnAdapterComponent.Cast(gameMode.FindComponent(MS_VoroSpawnAdapterComponent));
		VDEP_SpawnServiceComponent service = VDEP_SpawnServiceComponent.Cast(gameMode.FindComponent(VDEP_SpawnServiceComponent));
		SL_FactionIntegrationComponent factions = SL_FactionIntegrationComponent.Cast(gameMode.FindComponent(SL_FactionIntegrationComponent));
		MS_OPZOIdentityAdapterComponent identity = MS_OPZOIdentityAdapterComponent.Cast(gameMode.FindComponent(MS_OPZOIdentityAdapterComponent));
		if (spawns.IsConfigurationRejected())
			failure = "VoroDeploy rejected the Mil Slop spawn authoring source";
		else if (!service.GetInitializationFailure().IsEmpty())
			failure = "VoroDeploy could not start: " + service.GetInitializationFailure();
		// The adapter itself becomes ready only once the host selects a zone.
		else if (!service.IsReady())
			pending = "VoroDeploy spawn service";
		else if (!factions.IsConfigurationReady())
			pending = "Salt Line faction integration";
		else if (identity && !identity.IsInitialized())
			pending = "OnePointZeroOne identity adapter " + identity.GetHostConfigurationFailure();
		if (!failure.IsEmpty() || !pending.IsEmpty())
			return false;

		MS_StartupContext startup = new MS_StartupContext(GetGame().GetWorld(), gameMode,
			GetGame().GetFactionManager(), GetGame().GetLoadoutManager(), m_StartupCompiled);
		MS_StartupValidator.ValidateSpawnArenas(startup, service);
		m_StartupCompiled = null;
		return AcceptStartupValidation(startup, failure);
	}

	override void OnGameModeStart()
	{
		if (!m_bIsProxy)
		{
			string saved;
			bool restore = true;
#ifdef WORKBENCH
			restore = MS_WorkbenchPlayRequest.Get() == null;
#endif
			if (restore && GameSessionStorage.s_Data.Find(RELOAD_STATE_KEY, saved))
			{
				GameSessionStorage.s_Data.Remove(RELOAD_STATE_KEY);
				m_ReloadState = new MS_RotationState();
				m_ReloadState.ExpandFromRAW(saved);
				m_iScenarioEpoch = m_ReloadState.m_iEpoch;
			}
			m_ReloadStartedAt = GetGame().GetWorld().GetTimestamp();
			Replication.BumpMe();
		}
		super.OnGameModeStart();
		MS_OnRetiredArenaContent();
		PollReloadReadiness();
	}

	override protected bool RestoreHostState(out string rejectionReason)
	{
		rejectionReason = "";
		if (!m_ReloadState)
			return true;
		if (m_ReloadState.m_iEpoch < 2 || m_ReloadState.m_iMatchSequence < 1
			|| m_ReloadState.m_iGeneration < 1 || m_ReloadState.m_iCompletedMatches < 1)
		{
			rejectionReason = "invalid saved scenario rotation";
			return false;
		}
		m_Coordinator.RestoreRotation(m_ReloadState);
		PrintFormat("MS_SCENARIO_RELOAD event=restored epoch=%1 sequence=%2 completed=%3 recent=%4 cycleTurns=%5 expectedPeers=%6",
			m_iScenarioEpoch, m_ReloadState.m_iMatchSequence, m_ReloadState.m_iCompletedMatches,
			m_ReloadState.m_aRecentEntries.Count(), m_ReloadState.m_aCycleTurns.Count(), m_ReloadState.m_aExpectedPeers.Count());
		return true;
	}

	override protected int GetHealthReloadEpoch() { return m_iScenarioEpoch; }

	// Use the server's replicated epoch, so a joining client need not have
	// witnessed earlier worlds. The owned controller routes the acknowledgement.
	protected void PollReloadReadiness()
	{
		if (!m_bIsProxy || !m_bRunning || !GetGame())
			return;
		GetGame().GetCallqueue().Remove(PollReloadReadiness);
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		RplComponent replication;
		if (controller) replication = RplComponent.Cast(controller.FindComponent(RplComponent));
		if (!controller || controller.GetPlayerId() <= 0 || !replication || !replication.IsOwner() || !replication.Id().IsValid())
		{
			GetGame().GetCallqueue().CallLater(PollReloadReadiness, 100, false);
			return;
		}
		// Retry until the authority confirms this controller and epoch. Keep
		// checking after confirmation so a replacement controller registers too.
		GetGame().GetCallqueue().CallLater(PollReloadReadiness, 1000, false);
		if (controller.MS_GetScenarioReadyEpoch() == m_iScenarioEpoch)
		{
			if (m_iReadyEpochConfirmed != m_iScenarioEpoch)
				PrintFormat("MS_SCENARIO_RELOAD event=client_ready epoch=%1", m_iScenarioEpoch, level: LogLevel.DEBUG);
			m_iReadyEpochConfirmed = m_iScenarioEpoch;
			return;
		}
		// Connection/player numbers change on restart, including without the
		// backend. This token identifies a returning peer, not a player account.
		string token;
		if (!GameSessionStorage.s_Data.Find("MS_ScenarioPeer", token) || !UUID.IsUUID(token))
		{
			token = UUID.GenV4();
			GameSessionStorage.s_Data.Set("MS_ScenarioPeer", token);
		}
		controller.MS_ReportScenarioReady(m_iScenarioEpoch, token);
	}

	void AcknowledgeScenarioReady(SCR_PlayerController controller, int epoch, string token)
	{
		if (m_bIsProxy || !controller || epoch != m_iScenarioEpoch || !UUID.IsUUID(token))
			return;
		PlayerManager players = GetGame().GetPlayerManager();
		int playerId = controller.GetPlayerId();
		if (!players.IsPlayerConnected(playerId) || players.GetPlayerController(playerId) != controller)
			return;
		bool changed = controller.MS_GetScenarioReadyEpoch() != epoch;
		controller.MS_ConfirmScenarioReady(epoch, token);
		if (changed)
			PrintFormat("MS_SCENARIO_RELOAD event=peer_ready epoch=%1 playerId=%2", epoch, playerId, level: LogLevel.DEBUG);
	}

	protected bool AreReloadPeersReady()
	{
		PlayerManager players = GetGame().GetPlayerManager();
		array<int> ids = {};
		players.GetPlayers(ids);
		array<string> present = {};
		bool ready = true;
		foreach (int id : ids)
		{
			SCR_PlayerController controller = SCR_PlayerController.Cast(players.GetPlayerController(id));
			if (controller && controller == GetGame().GetPlayerController()) continue;
			if (!controller || controller.MS_GetScenarioReadyEpoch() != m_iScenarioEpoch)
				ready = false;
			else
				present.Insert(controller.MS_GetScenarioPeerToken());
		}
		WorldTimestamp now = GetGame().GetWorld().GetTimestamp();
		int absent;
		foreach (string peer : m_ReloadState.m_aExpectedPeers)
		{
			if (!present.Contains(peer)) absent++;
		}
		if (absent > 0 && now.Less(m_ReloadStartedAt.PlusMilliseconds(ABSENT_PEER_GRACE_MS)))
			ready = false;
		if (!ready && now.GreaterEqual(m_ReloadNextWaitLog))
		{
			PrintFormat("MS_SCENARIO_RELOAD event=waiting epoch=%1 connected=%2 absent=%3", m_iScenarioEpoch, ids.Count(), absent, level: LogLevel.DEBUG);
			m_ReloadNextWaitLog = now.PlusMilliseconds(30000);
		}
		WorldTimestamp zero;
		if (ready && absent > 0 && !m_OriginalsRetirementDeadline.Greater(zero))
			PrintFormat("MS_SCENARIO_RELOAD event=absent_peers_expired epoch=%1 count=%2", m_iScenarioEpoch, absent, level: LogLevel.WARNING);
		return ready;
	}

	override protected bool IsWaitingForScenario()
	{
#ifdef WORKBENCH
		if (MS_WorkbenchPlayRequest.Get()) return false;
#endif
		if (m_bScenarioReloadRequested)
			return true;
		WorldTimestamp now = GetGame().GetWorld().GetTimestamp();
		if (m_ReloadState)
		{
			WorldTimestamp zero;
			if (!AreReloadPeersReady())
			{
				m_OriginalsRetirementDeadline = zero;
				return true;
			}
			if (!m_OriginalsRetirementDeadline.Greater(zero))
				m_OriginalsRetirementDeadline = now.PlusMilliseconds(m_iOriginalsRetirementTimeoutMs);
			string failure;
			if (!MS_ScenarioContentOriginals.Retire(GetGame().GetWorld(), m_aRetiredContentArenaIds, m_aRetiredContentWarmupIds, failure))
			{
				if (now.GreaterEqual(m_OriginalsRetirementDeadline))
					StopServer("scenario reload originals retirement timed out: " + failure);
				return true;
			}
			m_ReloadState = null;
			Replication.BumpMe();
			PrintFormat("MS_SCENARIO_RELOAD event=originals_retired epoch=%1 waitMs=%2", m_iScenarioEpoch, now.DiffMilliseconds(m_ReloadStartedAt), level: LogLevel.DEBUG);
		}
		if (!m_Coordinator || m_Coordinator.GetReloadReason().IsEmpty())
			return false;
		if (GameStateTransitions.IsTransitionRequestedOrInProgress())
			return true;
		MS_RotationState state = m_Coordinator.SaveRotation();
		if (!state) return false;
		state.m_iEpoch = m_iScenarioEpoch + 1;
		array<int> ids = {};
		GetGame().GetPlayerManager().GetPlayers(ids);
		foreach (int id : ids)
		{
			SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(id));
			if (controller && controller == GetGame().GetPlayerController()) continue;
			if (!controller || controller.MS_GetScenarioReadyEpoch() != m_iScenarioEpoch)
			{
				if (now.GreaterEqual(m_ReloadNextWaitLog))
				{
					PrintFormat("MS_SCENARIO_RELOAD event=waiting_before_request playerId=%1", id, level: LogLevel.DEBUG);
					m_ReloadNextWaitLog = now.PlusMilliseconds(30000);
				}
				return true;
			}
			state.m_aExpectedPeers.Insert(controller.MS_GetScenarioPeerToken());
		}
		state.Pack();
		GameSessionStorage.s_Data.Set(RELOAD_STATE_KEY, state.AsString());
		PrintFormat("MS_SCENARIO_RELOAD event=request epoch=%1 policy=%2 sequence=%3 completed=%4 players=%5",
			m_iScenarioEpoch, m_Coordinator.GetReloadReason(), state.m_iMatchSequence, state.m_iCompletedMatches, ids.Count());
		m_bScenarioReloadRequested = GameStateTransitions.RequestScenarioRestart();
		if (!m_bScenarioReloadRequested)
		{
			GameSessionStorage.s_Data.Remove(RELOAD_STATE_KEY);
			m_Coordinator.CancelReload();
			Print("MS_SCENARIO_RELOAD event=request_rejected continuing_rotation=1", LogLevel.WARNING);
		}
		return m_bScenarioReloadRequested;
	}

	override protected void StopHost()
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(PollReloadReadiness);
		super.StopHost();
	}

	protected void MS_OnRetiredArenaContent()
	{
		if (!m_bIsProxy || !GetGame() || !GetGame().GetWorld())
			return;
		// A nonreplicated original has no authority deletion to receive. Only
		// retire the managed areas listed by the authority, including unused arenas.
		array<IEntity> authored = {};
		MS_AuthoringSemanticRegistry.Collect(GetGame().GetWorld(), authored);
		foreach (IEntity entity : authored)
		{
			MS_ArenaEntity arena = MS_ArenaEntity.Cast(entity);
			if (arena && m_aRetiredContentArenaIds.Contains(arena.GetZoneId()))
				arena.MS_RemoveContentOriginals(true);
		}
		array<MS_WarmUpAreaDefEntity> warmupAreas = {};
		MS_WarmUpAreaDefEntity.CollectRegisteredAreas(GetGame().GetWorld(), warmupAreas);
		foreach (MS_WarmUpAreaDefEntity area : warmupAreas)
		{
			if (m_aRetiredContentWarmupIds.Contains(area.GetWarmupAreaId()))
				area.RemoveContentOriginals(true);
		}
	}

	override protected bool PrepareLocalWarmupRetirement()
	{
		if (!GetGame() || !GetGame().GetWorld())
			return false;
		MS_OnRetiredArenaContent();
		array<MS_WarmUpAreaDefEntity> areas = {};
		MS_WarmUpAreaDefEntity.CollectRegisteredAreas(GetGame().GetWorld(), areas);
		foreach (MS_WarmUpAreaDefEntity area : areas)
		{
			MS_ArenaAutoContentComponent settings = area.GetAutoContentSettings();
			if (settings && settings.IsEnabled()
				&& (!m_aRetiredContentWarmupIds.Contains(area.GetWarmupAreaId()) || !area.AreContentOriginalsRemoved()))
				return false;
		}
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (!state || !state.IsWarmupRetiring())
			return false;
		MS_GeoDeploymentComponent geo = MS_GeoDeploymentComponent.Cast(m_Owner.FindComponent(MS_GeoDeploymentComponent));
		if (geo)
			geo.ClearWarmupPresentation();
		return true;
	}



	override protected bool BuildHostConfiguration(
		out string worldId,
		out MS_HostPolicy policy,
		out MS_Playlist playlist,
		out MS_ArenaCatalog arenas,
		out string rejectionReason)
	{
		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();
		MS_ScenarioCompiledAuthoring compiled;
		if (!MS_ScenarioAssemblyCompiler.Compile(
			world,
			compiled,
			rejectionReason))
			return false;
		if (!MS_ScenarioAssemblyCompiler.ConfigureModes(compiled, rejectionReason)
			|| !MS_ScenarioSeaComponent.Configure(compiled, rejectionReason)
			|| !MS_ScenarioWeatherComponent.ValidateConfiguration(compiled, rejectionReason))
			return false;
		VDEP_SpawnGeometryComponent geometry = VDEP_SpawnGeometryComponent.Cast(
			GetGame().GetGameMode().FindComponent(VDEP_SpawnGeometryComponent));
		if (!MS_SpawnFilterCoverage.Validate(world, compiled.m_Matchups, geometry, rejectionReason))
			return false;
		RV_PlayZoneComponent playZone = RV_PlayZoneComponent.Cast(
			GetGame().GetGameMode().FindComponent(RV_PlayZoneComponent));
		array<ref RV_CompiledZoneAuthoring> requestedZones = {};
		if (compiled.m_Matchups)
		{
			foreach (MS_CompiledArenaAuthoring arena :
				compiled.m_Matchups.m_aArenas)
				requestedZones.Insert(arena.m_RainbowVeilZone);
		}
		if (!playZone || !playZone.ConfigureAuthoredZones(requestedZones))
		{
			rejectionReason = "scenario could not configure requested RainbowVeil zones";
			return false;
		}
		MS_StartupContext startup = new MS_StartupContext(world, GetGame().GetGameMode(),
			GetGame().GetFactionManager(), GetGame().GetLoadoutManager(), compiled);
		startup.m_bServer = true;
		MS_StartupValidator.Validate(startup);
		if (!AcceptStartupValidation(startup, rejectionReason))
			return false;
		MS_MatchupCompiler.KeepHostCatalog(world, compiled.m_Matchups);
		m_StartupCompiled = compiled;
		worldId = compiled.m_sWorldId;
		policy = compiled.m_Policy;
		playlist = compiled.m_Playlist;
		arenas = compiled.m_Arenas;
		if (m_ReloadState && m_ReloadState.m_sWorldId != worldId)
		{
			m_ReloadState = null;
			m_iScenarioEpoch = 1;
		}
		// During a reload clients must register their new worlds before the
		// authority deletes originals, or their new proxies can miss deletion.
		if (m_ReloadState)
		{
			m_iOriginalsRetirementTimeoutMs = policy.m_iTeardownTimeoutMs;
			return true;
		}
		// Accept the playable definitions first, then retire every managed area,
		// including arenas excluded by Solo or disabled matchups.
		if (!MS_ScenarioContentOriginals.Retire(world, m_aRetiredContentArenaIds,
			m_aRetiredContentWarmupIds, rejectionReason))
			return false;
		Replication.BumpMe();
		return true;
	}
}
