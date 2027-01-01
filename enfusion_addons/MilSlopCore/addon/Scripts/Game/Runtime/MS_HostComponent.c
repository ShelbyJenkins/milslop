// Engine-facing driver for the deterministic host coordinator. Concrete world
// assemblies subclass this component and supply their policy and catalogs.

enum MS_ERetirementScope
{
	NONE,
	WARMUP,
	MATCH
}

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Drives one authoritative Mil Slop playlist inside the loaded world.")]
class MS_HostComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_HostComponent : SCR_BaseGameModeComponent
{
	protected static const int MS_HOST_TICK_MS = 50;
	protected static const int MS_LOBBY_RETRY_MS = 1000;
	protected static const int MS_LOBBY_RETRY_MAX_MS = 30000;
	protected static const int MS_SERVICES_TIMEOUT_MS = 60000;
	[RplProp()] protected ResourceName m_rStartMessageLayout;
	[RplProp()] protected string m_sStartLocation;
	[RplProp()] protected string m_sStartLocationDetails;
	[RplProp(onRplName: "ScheduleStartMessage")] protected int m_iStartMessageSequence;
	[RplProp(onRplName: "ScheduleStartMessage")] protected bool m_bStartMessageActive;
	protected ref MS_ScreenText m_StartMessage;
	protected ref MS_ScreenText m_StartLocation;
	protected int m_iShownStartMessageSequence;
	protected int m_iStartMessageBeganAtMs;
	protected bool m_bStoryPlaying;
	protected MS_TransitionSplashComponent m_Splash;

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	// The coordinator remains authority-only. This tracks the last logged
	// phase and failure so a blocked teardown is logged without tick spam. The coordinator
	// starts in LOBBY, so the first real transition is the first line.
	protected MS_EHostPhase m_eLastLoggedPhase = MS_EHostPhase.LOBBY;
	protected MS_EHostFailure m_eLastLoggedFailure;
	protected bool m_bRunning;
	protected WorldTimestamp m_NextLobbyRetryAt;
	protected int m_iLobbyRetryIntervalMs = MS_LOBBY_RETRY_MS;
	protected int m_iLobbyRetryPlayerCount = -1;
	protected ref MS_HostCoordinator m_Coordinator;
	protected ref MS_ServerHealthLogger m_HealthLogger;
	protected string m_sWorldId;
	protected int m_iServicesStartedAt;
	// Null in every ordinary process; see MS_PlayerTransitionValidator.
	protected ref MS_PlayerTransitionValidator m_TransitionValidator;

	// Index zero represents abstentions. Admin-only rows have no vote count.
	[RplProp()] ref array<string> m_aMatchChoices = {};
	[RplProp()] ref array<string> m_aMatchLabels = {};
	[RplProp()] ref array<int> m_aVoteCounts = {};
	[RplProp()] string m_sAdminChoice;
	[RplProp()] int m_iBallotGeneration;
	[RplProp()] int m_iBallotRevision;
	protected int m_iBallotPlayers;
	protected int m_iVotingChoices;

	protected void UpdateBallot()
	{
		int generation;
		if (m_Coordinator.CanChooseNextMatch()) generation = m_Coordinator.GetGeneration();
		if (generation == m_iBallotGeneration && (!generation || m_iBallotPlayers == m_Coordinator.GetPlayerCount()))
			return;

		m_iBallotGeneration = generation;
		m_iBallotPlayers = m_Coordinator.GetPlayerCount();
		m_aMatchChoices.Clear();
		m_aMatchLabels.Clear();
		if (generation)
		{
			m_aMatchChoices.Insert("");
			m_aMatchLabels.Insert("Random match");
			m_iVotingChoices = m_Coordinator.GetMatchChoices(m_aMatchChoices, m_aMatchLabels);
		}
		PublishVotes();
	}

	protected void PublishVotes()
	{
		m_sAdminChoice = "";
		if (m_iBallotGeneration)
		{
			m_sAdminChoice = m_Coordinator.GetQueuedEntry();
			m_Coordinator.GetVotes().Tally(m_iBallotPlayers, m_aMatchChoices, m_iVotingChoices, m_aVoteCounts);
		}
		else m_aVoteCounts.Clear();
		m_iBallotRevision++;
		Replication.BumpMe();
	}

	bool SubmitMatchChoice(notnull SCR_PlayerController caller, int generation, MS_EMatchAction action, string entryId)
	{
		if (!m_bRunning || m_bIsProxy || !m_Coordinator || !m_Coordinator.CanChooseNextMatch()
			|| generation != m_iBallotGeneration)
			return false;

		int index = m_aMatchChoices.Find(entryId);
		if (index < 0) return false;
		int playerId = caller.GetPlayerId();
		if (playerId <= 0 || GetGame().GetPlayerManager().GetPlayerController(playerId) != caller)
			return false;

		if (action == MS_EMatchAction.VOTE)
		{
			if (index >= m_iVotingChoices) return false;
			m_Coordinator.GetVotes().Set(playerId, entryId);
		}
		else
		{
			if (!SCR_Global.IsAdmin(playerId) || (action != MS_EMatchAction.QUEUE && action != MS_EMatchAction.END_ROUND))
				return false;
			m_Coordinator.RequestNextMatch(entryId, action == MS_EMatchAction.END_ROUND);
		}
		PublishVotes();
		return true;
	}

	// Remote controllers acknowledge through their owned RPC. Later joins
	// receive the current world state without extending the original wait.
	[RplProp()]
	protected ref array<RplId> m_aRetiringIds = {};
	[RplProp()]
	protected int m_iRetiringGeneration;
	[RplProp()]
	protected MS_ERetirementScope m_eRetirementScope;
	[RplProp(onRplName: "OnRetirementReplicated")]
	protected int m_iRetirementRevision;
	protected int m_iLocalAckRevision = -1;
	protected ref map<int, SCR_PlayerController> m_mPendingRetirement;

	protected void ClearRetirement()
	{
		m_mPendingRetirement = null;
		if (m_eRetirementScope == MS_ERetirementScope.NONE) return;
		m_eRetirementScope = MS_ERetirementScope.NONE;
		m_aRetiringIds.Clear();
		m_iRetirementRevision++;
		Replication.BumpMe();
	}

	void CaptureRetirementPeers()
	{
		ClearRetirement();
		PlayerManager players = GetGame().GetPlayerManager();
		if (!players) return;
		m_mPendingRetirement = new map<int, SCR_PlayerController>();
		array<int> playerIds = {};
		players.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			SCR_PlayerController controller = SCR_PlayerController.Cast(players.GetPlayerController(playerId));
			if (controller && controller != GetGame().GetPlayerController())
				m_mPendingRetirement.Set(playerId, controller);
		}
	}

	protected void BeginRetirement(MS_ERetirementScope scope, int generation, set<RplId> ids)
	{
		m_eRetirementScope = scope;
		m_iRetiringGeneration = generation;
		m_aRetiringIds.Clear();
		foreach (RplId id : ids)
			m_aRetiringIds.Insert(id);
		m_iRetirementRevision++;
		Replication.BumpMe();
	}

	bool PollRetirement(MS_ERetirementScope scope, int generation, set<RplId> ids, bool deadlineReached = false)
	{
		PlayerManager players = GetGame().GetPlayerManager();
		if (!players)
		{
			if (!deadlineReached) return false;
			PrintFormat("MS_MATCH_CLEANUP event=peer_timeout generation=%1", generation, level: LogLevel.WARNING);
			ClearRetirement();
			return true;
		}
		if (m_eRetirementScope != scope || m_iRetiringGeneration != generation)
		{
			if (scope == MS_ERetirementScope.MATCH || !m_mPendingRetirement) CaptureRetirementPeers();
			BeginRetirement(scope, generation, ids);
		}
		foreach (int playerId, SCR_PlayerController controller : m_mPendingRetirement)
		{
			if (!controller || !players.IsPlayerConnected(playerId) || players.GetPlayerController(playerId) != controller)
				continue;
			if (!deadlineReached) return false;
			PrintFormat("MS_MATCH_CLEANUP event=peer_timeout generation=%1", generation, level: LogLevel.WARNING);
			break;
		}
		if (scope == MS_ERetirementScope.WARMUP && !PrepareLocalWarmupRetirement()) return false;
		ClearRetirement();
		return true;
	}

	void AcknowledgeRetirement(SCR_PlayerController controller, int generation, int revision)
	{
		if (m_bIsProxy || !controller || m_eRetirementScope == MS_ERetirementScope.NONE
			|| generation != m_iRetiringGeneration || revision != m_iRetirementRevision)
			return;
		int playerId = controller.GetPlayerId();
		SCR_PlayerController pending;
		if (!m_mPendingRetirement.Find(playerId, pending) || pending != controller
			|| GetGame().GetPlayerManager().GetPlayerController(playerId) != controller)
			return;
		m_mPendingRetirement.Remove(playerId);
		PrintFormat("%1 event=peer_verified generation=%2 playerId=%3 revision=%4", GetRetirementLogTag(), generation, playerId, revision, level: LogLevel.DEBUG);
	}

	protected string GetRetirementLogTag()
	{
		if (m_eRetirementScope == MS_ERetirementScope.MATCH) return "MS_MATCH_CLEANUP";
		return "MS_WARMUP_CLEANUP";
	}

	// World assemblies can additionally verify removal of nonreplicated
	// authored originals and local preparation effects before acknowledging.
	protected bool PrepareLocalWarmupRetirement()
	{
		return true;
	}

	protected void OnRetirementReplicated()
	{
		if (!m_bIsProxy || !m_bRunning || !GetGame())
			return;
		GetGame().GetCallqueue().Remove(PollLocalRetirement);
		PollLocalRetirement();
	}

	protected void PollLocalRetirement()
	{
		if (!m_bRunning || !m_bIsProxy || m_eRetirementScope == MS_ERetirementScope.NONE
			|| m_iLocalAckRevision == m_iRetirementRevision)
			return;
		bool ready = m_eRetirementScope == MS_ERetirementScope.MATCH || PrepareLocalWarmupRetirement();
		foreach (RplId id : m_aRetiringIds)
		{
			if (Replication.FindItem(id))
			{
				ready = false;
				break;
			}
		}
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (ready && controller && controller.GetPlayerId() > 0)
		{
			m_iLocalAckRevision = m_iRetirementRevision;
			PrintFormat("%1 event=local_verified generation=%2 revision=%3 remaining=0 observed=%4",
				GetRetirementLogTag(), m_iRetiringGeneration, m_iRetirementRevision, m_aRetiringIds.Count(), level: LogLevel.DEBUG);
			controller.MS_ReportRetirement(m_iRetiringGeneration, m_iRetirementRevision);
			return;
		}
		GetGame().GetCallqueue().CallLater(PollLocalRetirement, 100, false);
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		RplComponent replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_bIsProxy = replication && replication.IsProxy();
		// Authority-only: the aid reports host state, which is not replicated.
		if (!m_bIsProxy)
			m_TransitionValidator =
				MS_PlayerTransitionValidator.CreateIfRequested();
	}

	protected void ApplyPhysicsRate()
	{
		if (m_bRunning) PhysicsWorld.SetUpdateRate(m_Owner, 90);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		m_bRunning = true;
		// Enfusion resets the world rate during startup on both peers.
		GetGame().GetCallqueue().CallLater(ApplyPhysicsRate, 500, false);
		OnRetirementReplicated();
		if (!System.IsConsoleApp())
		{
			m_Splash = MS_TransitionSplashComponent.Cast(GetOwner().FindComponent(MS_TransitionSplashComponent));
			m_StartMessage = new MS_ScreenText(MS_TransitionLoadingAnim.Z_ORDER + 1);
			m_StartLocation = new MS_ScreenText(MS_TransitionLoadingAnim.Z_ORDER + 2);
			m_iShownStartMessageSequence = 0;
			ScheduleStartMessage();
		}
		if (m_bIsProxy)
			return;
		// Static script state can survive a world transition in the same
		// process. Start every concrete host from the native defaults until its
		// newly compiled world policy is accepted below.
		MS_GarbageSystemConfiguration.Clear();
		MS_MatchupCompiler.ReleaseHostCatalog();

		string worldId;
		MS_HostPolicy policy;
		MS_Playlist playlist;
		MS_ArenaCatalog arenas;
		string rejectionReason;
		if (!BuildHostConfiguration(
			worldId,
			policy,
			playlist,
			arenas,
			rejectionReason))
		{
			RejectHostConfiguration(rejectionReason);
			return;
		}
		if (!MS_GarbageSystemConfiguration.Configure(
			policy.m_Garbage,
			rejectionReason))
		{
			RejectHostConfiguration(rejectionReason);
			return;
		}

		m_Coordinator = new MS_HostCoordinator();
#ifdef WORKBENCH
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		if (request && !request.IsPreview()) m_Coordinator.SetSingleMatch();
#endif
		m_Coordinator.SetWarmupLifecycle(new MS_WarmupService(policy.m_iWarmupSeconds));
		m_Coordinator.SetMatchLifecycleService(
			new MS_MatchOwnershipService(m_Owner)
		);
		if (!m_Coordinator.Configure(
			worldId,
			policy,
			playlist,
			arenas,
			rejectionReason))
		{
			RejectHostConfiguration(rejectionReason);
			return;
		}
		if (MS_SpawnBenchmark.IsEnabled()) MS_SpawnBenchmark.ConfigurePlaylist(playlist);
		m_sWorldId = worldId;
		if (!RestoreHostState(rejectionReason))
		{
			RejectHostConfiguration(rejectionReason);
			return;
		}
		m_iServicesStartedAt = System.GetTickCount();
		if (policy.m_bHealthLoggingEnabled)
			m_HealthLogger = new MS_ServerHealthLogger(this, policy.m_iHealthLogIntervalSeconds);
		AwaitServices();
	}

	// Sibling services finish starting after this component does. The host
	// accepts its configuration only once each reports ready, so a service that
	// rejects its own configuration closes the server instead of stalling
	// every match.
	protected void AwaitServices()
	{
		if (!m_bRunning || !m_Coordinator)
			return;
		string pending;
		string failure;
		if (!PollServicesReady(pending, failure))
		{
			if (failure.IsEmpty() && System.GetTickCount(m_iServicesStartedAt) < MS_SERVICES_TIMEOUT_MS)
			{
				GetGame().GetCallqueue().CallLater(AwaitServices, MS_HOST_TICK_MS, false);
				return;
			}
			if (failure.IsEmpty())
				failure = "startup services did not become ready: " + pending;
			RejectHostConfiguration(failure);
			return;
		}
		StartAcceptedHost();
	}

	// Assemblies report here on the services they start beside the host.
	// Return false with pending set while one is starting, or with failure set
	// once one can never become ready.
	protected bool PollServicesReady(out string pending, out string failure)
	{
		pending = "";
		failure = "";
		return true;
	}

	protected void StartAcceptedHost()
	{
		PrintFormat("MS_HOST event=configuration_accepted worldId=%1", m_sWorldId);
		string rejectionReason;
		// After configuration succeeds, the repeating tick retries match
		// selection from LOBBY. A rejected first selection must still schedule it.
		BaseWorld world = GetGame().GetWorld();
		if (!world)
		{
			PrintFormat(
				"MS_HOST event=start_failed reason=synchronized_time_unavailable",
				level: LogLevel.ERROR
			);
		}
		else if (!IsHeldForValidation(world.GetTimestamp()) && !IsWaitingForScenario())
		{
			WorldTimestamp now = world.GetTimestamp();
			int playerCount = GetConnectedPlayerCount();
			if (!m_Coordinator.Start(
				now,
				playerCount,
				rejectionReason))
			{
				PrintFormat(
					"MS_HOST event=start_failed reason=%1",
					rejectionReason,
					level: LogLevel.ERROR
				);
			}
			m_NextLobbyRetryAt = now.PlusMilliseconds(MS_LOBBY_RETRY_MS);
		}

		PublishSnapshot();
		GetGame().GetCallqueue().CallLater(
			TickHost,
			MS_HOST_TICK_MS,
			true
		);
		PrintFormat("MS_HOST event=started worldId=%1", m_sWorldId);
	}

	override void OnPlayerConnected(int playerId)
	{
		super.OnPlayerConnected(playerId);
		LogValidationConnectionEvent("connected", playerId);
	}

	override void OnPlayerDisconnected(
		int playerId,
		KickCauseCode cause,
		int timeout)
	{
		if (m_mPendingRetirement) m_mPendingRetirement.Remove(playerId);
		if (m_Coordinator && m_iBallotGeneration)
		{
			m_Coordinator.GetVotes().Set(playerId, "");
			PublishVotes();
		}
		LogValidationConnectionEvent("disconnected", playerId);
		super.OnPlayerDisconnected(playerId, cause, timeout);
	}

	override void OnGameEnd()
	{
#ifdef WORKBENCH
		if (GetOwner()) MS_WorkbenchPlayRequest.ClearForWorld(GetOwner().GetWorld());
#endif
		StopHost();
		super.OnGameEnd();
	}

	// The repeating tick outlives the component unless it is cancelled here as
	// well; OnGameEnd does not run when the composition is torn down directly.
	override void OnDelete(IEntity owner)
	{
#ifdef WORKBENCH
		if (owner) MS_WorkbenchPlayRequest.ClearForWorld(owner.GetWorld());
#endif
		StopHost();
		super.OnDelete(owner);
	}

	protected void StopHost()
	{
		m_bRunning = false;
		if (m_HealthLogger) m_HealthLogger.Stop();
		m_HealthLogger = null;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(UpdateStartMessage);
			GetGame().GetCallqueue().Remove(AwaitServices);
			GetGame().GetCallqueue().Remove(TickHost);
			GetGame().GetCallqueue().Remove(PollLocalRetirement);
		}
		m_StartMessage = null;
		m_StartLocation = null;
		if (m_Coordinator)
			m_Coordinator.Shutdown();
		m_Coordinator = null;
		m_Owner = null;
		MS_GarbageSystemConfiguration.Clear();
		MS_MatchupCompiler.ReleaseHostCatalog();
	}

	// Configuration rejection is terminal for this loaded host. Assemblies
	// forward the original reason to their modes, including failures after a
	// mode has already received its part of the compiled configuration.
	protected void RejectHostConfiguration(string reason)
	{
		if (reason.IsEmpty())
			reason = "host configuration was rejected without a reason";
		m_bRunning = false;
		m_Coordinator = null;
		MS_GarbageSystemConfiguration.Clear();
		MS_MatchupCompiler.ReleaseHostCatalog();
		PrintFormat("MS_HOST event=configuration_failed reason=%1", reason, level: LogLevel.ERROR);
		OnHostConfigurationFailed(reason);
		// Invalid authored configuration must fail the loaded session instead
		// of leaving a server accepting players into a host that cannot start.
		GetGame().RequestClose();
	}

	// A running host that can no longer rotate matches closes the server
	// instead of keeping players in a world where nothing starts.
	protected void StopServer(string reason)
	{
		m_bRunning = false;
		PrintFormat("MS_HOST event=server_stopped reason=%1", reason, level: LogLevel.ERROR);
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (state) state.FailHost(reason);
		GetGame().RequestClose();
	}

	protected void OnHostConfigurationFailed(string reason)
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (state) state.FailHost(reason);
	}

	protected bool BuildHostConfiguration(
		out string worldId,
		out MS_HostPolicy policy,
		out MS_Playlist playlist,
		out MS_ArenaCatalog arenas,
		out string rejectionReason)
	{
		worldId = "";
		policy = null;
		playlist = null;
		arenas = null;
		rejectionReason = "world assembly did not provide host configuration";
		return false;
	}

	protected void TickHost()
	{
		if (!m_bRunning || m_bIsProxy || !m_Coordinator)
			return;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return;
		WorldTimestamp now = world.GetTimestamp();

		int playerCount = GetConnectedPlayerCount();
		if (IsHeldForValidation(now) || IsWaitingForScenario())
		{
			PublishSnapshot();
			return;
		}
		if (m_Coordinator.GetPhase() == MS_EHostPhase.LOBBY)
		{
			// A retry that cannot select an entry returns to lobby on the next
			// tick. Backing off keeps an unsatisfiable playlist from flapping
			// the replicated phase, and the log, once per second forever. A
			// changed player count can make the playlist selectable again, so
			// it retries immediately at the base interval.
			if (playerCount != m_iLobbyRetryPlayerCount)
			{
				m_iLobbyRetryIntervalMs = MS_LOBBY_RETRY_MS;
				m_NextLobbyRetryAt = now;
			}
			if (now.GreaterEqual(m_NextLobbyRetryAt))
			{
				string rejectionReason;
				if (!m_Coordinator.Start(now, playerCount, rejectionReason))
				{
					PrintFormat(
						"MS_HOST event=lobby_retry_rejected reason=%1",
						rejectionReason,
						level: LogLevel.WARNING
					);
				}
				m_iLobbyRetryPlayerCount = playerCount;
				m_NextLobbyRetryAt = now.PlusMilliseconds(m_iLobbyRetryIntervalMs);
				m_iLobbyRetryIntervalMs = Math.Min(
					m_iLobbyRetryIntervalMs * 2,
					MS_LOBBY_RETRY_MAX_MS
				);
			}
		}
		else
		{
			m_Coordinator.Tick(now, playerCount);
			if (m_Coordinator.GetPhase() != MS_EHostPhase.LOBBY
				&& m_Coordinator.GetPhase() != MS_EHostPhase.SELECTING)
			{
				m_iLobbyRetryIntervalMs = MS_LOBBY_RETRY_MS;
				m_iLobbyRetryPlayerCount = -1;
			}
		}
		PublishSnapshot();
#ifdef WORKBENCH
		if (m_Coordinator.IsSingleMatchFinished())
		{
			m_bRunning = false;
			MS_HostSnapshot snapshot = m_Coordinator.BuildSnapshot();
			PrintFormat("MS_PLAY event=finished failure=%1 reason=%2", snapshot.m_eLastFailure, snapshot.m_sLastFailureReason);
			WorldEditor editor = Workbench.GetModule(WorldEditor);
			if (editor) editor.SwitchToEditMode();
		}
#endif
	}

	protected int GetConnectedPlayerCount()
	{
		if (!GetGame())
			return 0;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return 0;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		return playerIds.Count();
	}

	protected bool IsHeldForValidation(WorldTimestamp now)
	{
		return m_TransitionValidator
			&& m_TransitionValidator.ShouldHoldPhase(m_Coordinator, now);
	}

	protected bool RestoreHostState(out string rejectionReason)
	{
		rejectionReason = "";
		return true;
	}

	protected int GetHealthReloadEpoch() { return 1; }

	void WriteHealthLine(string metrics)
	{
		if (!m_bRunning || m_bIsProxy || !m_Coordinator) return;
		MS_HostSnapshot snapshot = m_Coordinator.BuildSnapshot(false);
		float nowMs = GetOwner().GetWorld().GetWorldTime();
		int phaseAgeSeconds = Math.Floor(Math.Max(0, nowMs - snapshot.m_iPhaseEnteredAtMs) * 0.001);
		string context = string.Format(" owned=%1 players=%2 match=%3:%4 phase=%5:%6s reload=%7:%8s",
			m_Coordinator.GetOwnedEntityCount(), GetConnectedPlayerCount(), snapshot.m_iMatchSequence,
			snapshot.m_sPlaylistEntryId, typename.EnumToString(MS_EHostPhase, snapshot.m_ePhase),
			phaseAgeSeconds, GetHealthReloadEpoch(), Math.Floor(nowMs * 0.001));
		Print(metrics + context);
	}

	protected bool IsWaitingForScenario()
	{
		return false;
	}

	protected void LogValidationConnectionEvent(
		string eventName,
		int playerId)
	{
		if (!m_TransitionValidator)
			return;

		m_TransitionValidator.LogConnectionEvent(
			eventName,
			playerId,
			GetConnectedPlayerCount(),
			m_Coordinator
		);
	}

	protected void ScheduleStartMessage()
	{
		if (!m_StartMessage) return;
		StopStartMessage();
		if (m_bStartMessageActive)
			GetGame().GetCallqueue().CallLater(UpdateStartMessage, MS_HOST_TICK_MS, true);
	}

	protected void StopStartMessage()
	{
		GetGame().GetCallqueue().Remove(UpdateStartMessage);
		HideStartMessage();
	}

	protected void HideStartMessage()
	{
		m_StartMessage.Hide();
		m_StartLocation.Hide();
	}

	protected void UpdateStartMessage()
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (!m_bRunning || !m_bStartMessageActive || (state && state.HasHostFailed()))
		{
			StopStartMessage();
			return;
		}
		if (!state || !GetGame().GetWorkspace()) return;
		if (state.GetMatchSequence() != m_iStartMessageSequence)
		{
			HideStartMessage();
			return;
		}

		int phase = state.GetMatchPhase();
		float revealAge = -1;
		bool handoff = m_Splash && m_Splash.GetMatchRevealAge(m_iStartMessageSequence, revealAge);
		bool onArt = handoff && m_Splash.IsShowingMatchArt();
		bool combat = phase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING || phase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE
			|| (phase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING && onArt && state.IsWarmupRetiring());
		PlayerController player = GetGame().GetPlayerController();
		bool loading = ArmaReforgerLoadingAnim.IsOpen() || (m_Splash && m_Splash.IsLoading());
		if (!combat || (player && state.IsWaitingForNextMatch(player.GetPlayerId())) || (!onArt && loading))
		{
			HideStartMessage();
			return;
		}
		if (m_iShownStartMessageSequence != m_iStartMessageSequence)
		{
			m_iShownStartMessageSequence = m_iStartMessageSequence;
			m_iStartMessageBeganAtMs = System.GetTickCount();
			m_bStoryPlaying = false;
		}
		float elapsed = System.GetTickCount(m_iStartMessageBeganAtMs) * 0.001;
		m_bStoryPlaying = handoff && (onArt || m_bStoryPlaying) && m_StartMessage.GetLayoutDuration(m_rStartMessageLayout) > 0
			&& m_StartMessage.ShowLayout(m_rStartMessageLayout, elapsed, !onArt, revealAge);
		bool locationVisible = !m_sStartLocationDetails.IsEmpty() && m_StartLocation.GetLayoutDuration(MS_ScreenText.LOCATION_LAYOUT) > 0
			&& m_StartLocation.ShowLocation(m_sStartLocation, m_sStartLocationDetails, elapsed, !onArt, revealAge);
		if (!m_bStoryPlaying && !locationVisible) StopStartMessage();
	}

	protected void CaptureStartLocation()
	{
		m_sStartLocation = "";
		m_sStartLocationDetails = "";
		vector centre;
		if (!m_Coordinator.GetCurrentLoadingScreenLocation(m_sStartLocation, centre)) return;
		int easting, northing;
		SCR_MapEntity.GetGridPos(centre, easting, northing);
		m_sStartLocationDetails = string.Format("%1 %2", easting.ToString(3), northing.ToString(3));

		ChimeraWorld world = ChimeraWorld.CastFrom(GetOwner().GetWorld());
		if (!world) return;
		TimeAndWeatherManagerEntity clock = world.GetTimeAndWeatherManager();
		if (!clock) return;
		int hour, minute, second;
		clock.GetHoursMinutesSeconds(hour, minute, second);
		m_sStartLocationDetails += string.Format("\n%1:%2  %3", hour.ToString(2), minute.ToString(2),
			SCR_FormatHelper.FormatDate(clock.GetYear(), clock.GetMonth(), clock.GetDay()));
	}

	// The perf-rotation harness parses the phase log.
	protected void PublishSnapshot()
	{
		if (!m_Coordinator) return;
		UpdateBallot();
		MS_HostSnapshot snapshot = m_Coordinator.BuildSnapshot(false);
		if (m_Coordinator.IsTeardownBlocked())
		{
			StopServer("teardown_blocked:" + snapshot.m_sLastFailureReason);
			return;
		}
		if (snapshot.m_ePhase == m_eLastLoggedPhase && snapshot.m_eLastFailure == m_eLastLoggedFailure) return;
		m_bStartMessageActive = snapshot.m_ePhase == MS_EHostPhase.STARTING || snapshot.m_ePhase == MS_EHostPhase.LIVE;
		if (m_bStartMessageActive && snapshot.m_iMatchSequence != m_iStartMessageSequence)
		{
			m_rStartMessageLayout = m_Coordinator.GetCurrentStartMessageLayout();
			CaptureStartLocation();
			m_iStartMessageSequence = snapshot.m_iMatchSequence;
			ScheduleStartMessage();
		}
		Replication.BumpMe();
		m_eLastLoggedPhase = snapshot.m_ePhase;
		m_eLastLoggedFailure = snapshot.m_eLastFailure;
		PrintFormat(
			"MS_HOST event=phase phase=%1 sequence=%2 generation=%3 entry=%4 arena=%5 mode=%6 ruleset=%7 failure=%8 reason=%9",
			typename.EnumToString(MS_EHostPhase, snapshot.m_ePhase),
			snapshot.m_iMatchSequence,
			snapshot.m_iGeneration,
			snapshot.m_sPlaylistEntryId,
			snapshot.m_sArenaId,
			snapshot.m_sModeId,
			snapshot.m_sRulesetId,
			typename.EnumToString(MS_EHostFailure, snapshot.m_eLastFailure),
			snapshot.m_sLastFailureReason
		);
	}
}
