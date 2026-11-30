// Base-world play has no spawn arenas for VoroDeploy to initialize.
modded class VDEP_SpawnServiceComponent
{
	override void OnGameModeStart()
	{
		if (!MS_WorldRootEntity.IsBaseWorldOnlyRequested())
			super.OnGameModeStart();
	}

	// A deferred head blocks every character behind it in that team's FIFO.
	bool IsWaitingForFirstPlacementAttempt(int handle)
	{
		VDEP_SpawnRequestRecord record = FindRequest(handle);
		VDEP_SpawnRequestRecord head = GetPlayerQueueHead(FindPlayerQueueForRecord(record));
		return head && head.m_eState == VDEP_ESpawnRequestState.QUEUED;
	}
}

enum MS_EVoroSpawnKind
{
	HUMAN = 0,
	BOT = 1
}

class MS_VoroSpawnContext : VDEP_SpawnScenarioContext
{
	MS_EVoroSpawnKind m_eKind;
	int m_iPlayerId;
	IEntity m_SubjectEntity;
	int m_iPopulationTeam;
	string m_sSaltLineTeamKey;
	string m_sBotKey;
	bool m_bWarmup;
	bool m_bRoundStart;
	MS_EPlayerEntry m_ePlayerEntry;
	bool m_bInitialPlacement;
	bool m_bConsumeRefillCredit;
	SCR_BasePlayerLoadout m_PlayerLoadout;
}

class MS_VoroParticipantProvider : VDEP_SpawnParticipantProvider
{
	MS_VoroSpawnAdapterComponent m_Owner;

	void MS_VoroParticipantProvider(MS_VoroSpawnAdapterComponent owner)
	{
		m_Owner = owner;
	}

	override VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		if (!m_Owner)
		{
			snapshot = null;
			return VDEP_ESpawnParticipantOutcome.FATAL;
		}
		return m_Owner.CollectParticipants(request, effectiveArea, snapshot);
	}
}

class MS_VoroMaterializer : VDEP_SpawnMaterializer
{
	MS_VoroSpawnAdapterComponent m_Owner;

	void MS_VoroMaterializer(MS_VoroSpawnAdapterComponent owner)
	{
		m_Owner = owner;
	}

	override VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		if (!m_Owner)
		{
			committedEntity = null;
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}
		return m_Owner.Materialize(request, result, committedEntity);
	}

	override bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		if (!request)
			return false;
		MS_DeploymentValidationComponent validation = MS_DeploymentValidationComponent.Cast(GetGame().GetGameMode().FindComponent(MS_DeploymentValidationComponent));
		MS_VoroSpawnContext context = MS_VoroSpawnContext.Cast(request.m_Context);
		return context && context.m_eKind == MS_EVoroSpawnKind.HUMAN
			&& !context.m_bWarmup
			// The respawn validation mode schedules an intentionally irreversible
			// test kill during materialization, so it cannot join a transaction
			// whose earlier members may be rolled back.
			&& (!validation || !validation.ExercisesRespawn());
	}

	override bool Rollback(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		IEntity committedEntity)
	{
		return m_Owner
			&& m_Owner.RollbackMaterialization(
				request,
				result,
				committedEntity
			);
	}
}

class MS_VoroRequestObserver : VDEP_SpawnRequestObserver
{
	MS_VoroSpawnAdapterComponent m_Owner;

	void MS_VoroRequestObserver(MS_VoroSpawnAdapterComponent owner)
	{
		m_Owner = owner;
	}

	override void OnSpawnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (m_Owner)
			m_Owner.OnRequestStateChanged(requestHandle, request, state, result);
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Mil Slop adapter for VoroDeploy participant snapshots, human/bot materialization, and terminal request state.")]
class MS_VoroSpawnAdapterComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_VoroSpawnAdapterComponent : SCR_BaseGameModeComponent
{
	protected static const int MS_ROUND_START_HUMAN_BATCH_WAIT_MS = 0;
	// The standing capsule has a 0.375 m radius. Fresh warm-up bodies cleared
	// every tested approach at 1.028 m, including VoroDeploy's 1 mm slack.
	protected static const float WARMUP_ACTOR_RADIUS = 0.375;
	protected static const float WARMUP_SEPARATION_TOLERANCE = 0.279;

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	protected bool m_bRunning;
	protected bool m_bReady;
	protected bool m_bConfigurationRejected;
	protected string m_sPendingDependencies;
	protected string m_sActiveArenaKey;
	protected string m_sActiveCombatArenaId;
	protected int m_iActiveMatchSequence;
	protected bool m_bActiveWarmupScope;
	protected VDEP_SpawnServiceComponent m_SpawnService;
	protected MS_DeploymentStateComponent m_DeploymentState;
	protected MS_BotSpawnProviderComponent m_BotPopulation;
	void SetBotProvider(MS_BotSpawnProviderComponent provider) { m_BotPopulation = provider; }
	protected MS_SpawnLogic m_SpawnLogic;
	protected MS_GeoDeploymentComponent m_GeoDeployment;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected RV_PlayZoneComponent m_PlayZone;
	protected ref MS_VoroParticipantProvider m_ParticipantProvider;
	protected ref MS_VoroMaterializer m_Materializer;
	protected ref MS_VoroRequestObserver m_Observer;
	protected ref MS_VoroRainbowVeilArenaAuthoringSource
		m_ArenaAuthoringSource;
	protected ref map<int, ref MS_HumanSpawnTransaction> m_mHumanSpawns =
		new map<int, ref MS_HumanSpawnTransaction>();
	protected ref map<string, int> m_mBotHandles = new map<string, int>();
	protected static const int MS_ORDINARY_SPAWN_MAX_RETRIES = 3;
	protected static const int MS_ORDINARY_SPAWN_RETRY_MS = 250;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		RplComponent replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_bIsProxy = replication && replication.IsProxy();
		if (m_bIsProxy)
			return;

		m_SpawnService = VDEP_SpawnServiceComponent.Cast(
			owner.FindComponent(VDEP_SpawnServiceComponent)
		);
		m_ArenaAuthoringSource =
			new MS_VoroRainbowVeilArenaAuthoringSource();
		if (!m_SpawnService
			|| !m_SpawnService.ConfigureArenaAuthoringSource(
				m_ArenaAuthoringSource))
		{
			m_bConfigurationRejected = true;
			Print(
				"MS_SPAWN_COORDINATION event=config_rejected reason=rainbowveil_authoring_bridge",
				LogLevel.ERROR
			);
		}
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (m_bIsProxy || MS_WorldRootEntity.IsBaseWorldOnlyRequested())
			return;

		m_bRunning = true;
		m_ParticipantProvider = new MS_VoroParticipantProvider(this);
		m_Materializer = new MS_VoroMaterializer(this);
		m_Observer = new MS_VoroRequestObserver(this);
		TryInitialize();
	}

	override void OnGameEnd()
	{
		if (!m_bIsProxy)
		{
			m_bRunning = false;
			if (GetGame())
				GetGame().GetCallqueue().Remove(TryInitialize);
			CloseActiveScope();
		}
		super.OnGameEnd();
	}

	bool IsReady()
	{
		return IsHumanReady();
	}

	bool IsConfigurationRejected()
	{
		return m_bConfigurationRejected;
	}

	string GetPendingDependencies()
	{
		return m_sPendingDependencies;
	}

	bool IsHumanReady()
	{
		return !m_bIsProxy && m_bRunning && m_bReady
			&& m_SpawnService && m_SpawnService.IsReady();
	}

	bool IsBotRoutingReady(string arenaKey, int matchSequence)
	{
		return IsHumanReady()
			&& !m_bActiveWarmupScope
			&& !arenaKey.IsEmpty()
			&& arenaKey == m_sActiveArenaKey
			&& matchSequence > 0
			&& matchSequence == m_iActiveMatchSequence;
	}

	// The spawn scope uses an entry ID; retain the owning geometric arena
	// explicitly for bot availability rather than inferring it from a key.
	bool IsBotRoutingReadyForArena(string arenaId, int matchSequence)
	{
		if (arenaId.IsEmpty())
			return false;
		return IsHumanReady()
			&& !m_bActiveWarmupScope
			&& matchSequence > 0
			&& matchSequence == m_iActiveMatchSequence
			&& m_sActiveCombatArenaId == arenaId;
	}

	bool BeginWarmupScope(
		int matchSequence,
		out VDEP_ESpawnFailure failure)
	{
		// The key follows the area this match selected, so two warm-up areas
		// never share one spawn arena.
		string warmupArenaKey = ResolveWarmupArenaKey();
		if (warmupArenaKey.IsEmpty())
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		return BeginScope(
			warmupArenaKey,
			matchSequence,
			true,
			failure
		);
	}

	protected string ResolveWarmupArenaKey()
	{
		ResolveServices();
		if (!m_GeoDeployment)
			return "";
		return m_GeoDeployment.GetActiveWarmupArenaKey();
	}

	bool BeginCombatScope(
		string arenaKey,
		string arenaId,
		int matchSequence,
		out VDEP_ESpawnFailure failure)
	{
		if (arenaId.IsEmpty())
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}
		if (!BeginScope(arenaKey, matchSequence, false, failure))
			return false;
		m_sActiveCombatArenaId = arenaId;
		return true;
	}

	protected bool BeginScope(
		string arenaKey,
		int matchSequence,
		bool warmup,
		out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		if (!IsHumanReady())
		{
			failure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			return false;
		}
		if (arenaKey.IsEmpty() || matchSequence <= 0)
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		if (m_sActiveArenaKey == arenaKey
			&& m_iActiveMatchSequence == matchSequence)
		{
			if (m_bActiveWarmupScope == warmup)
				return true;
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		string previousArenaKey = m_sActiveArenaKey;
		int previousMatchSequence = m_iActiveMatchSequence;
		if (!m_SpawnService.OpenSession(arenaKey, matchSequence, failure))
			return false;
		if (!previousArenaKey.IsEmpty() && previousMatchSequence > 0)
		{
			m_SpawnService.CloseSession(
				previousArenaKey,
				previousMatchSequence
			);
		}

		ClearScopeTracking();
		m_sActiveArenaKey = arenaKey;
		m_sActiveCombatArenaId = "";
		m_iActiveMatchSequence = matchSequence;
		m_bActiveWarmupScope = warmup;
		return true;
	}

	void CloseActiveScope()
	{
		if (m_SpawnService && !m_sActiveArenaKey.IsEmpty()
			&& m_iActiveMatchSequence > 0)
		{
			m_SpawnService.CloseSession(
				m_sActiveArenaKey,
				m_iActiveMatchSequence
			);
		}
		m_sActiveArenaKey = "";
		m_sActiveCombatArenaId = "";
		m_iActiveMatchSequence = 0;
		m_bActiveWarmupScope = false;
		ClearScopeTracking();
	}

	protected void ClearScopeTracking()
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(RetryFailedHuman);
			GetGame().GetCallqueue().Remove(ReevaluateTransitionPossessionWave);
		}
		array<int> playerIds = {};
		foreach (int playerId, MS_HumanSpawnTransaction spawn : m_mHumanSpawns)
			playerIds.Insert(playerId);
		foreach (int pendingPlayerId : playerIds)
			CancelHumanInternal(pendingPlayerId, false);
		m_mHumanSpawns.Clear();
		m_mBotHandles.Clear();
	}

	protected MS_HumanSpawnTransaction FindHumanSpawn(int playerId)
	{
		MS_HumanSpawnTransaction spawn;
		m_mHumanSpawns.Find(playerId, spawn);
		return spawn;
	}

	protected bool IsCurrentHumanSpawn(MS_HumanSpawnTransaction spawn)
	{
		return spawn && spawn.m_eState != MS_EHumanSpawnState.CANCELLED
			&& spawn.m_iMatchSequence == m_iActiveMatchSequence
			&& spawn.m_sArenaKey == m_sActiveArenaKey
			&& FindHumanSpawn(spawn.m_iPlayerId) == spawn;
	}

	protected bool EnqueueHumanRequest(
		VDEP_SpawnRequest request,
		MS_VoroSpawnContext context,
		out VDEP_ESpawnFailure failure)
	{
		MS_HumanSpawnTransaction previous = FindHumanSpawn(context.m_iPlayerId);
		MS_HumanSpawnTransaction spawn = new MS_HumanSpawnTransaction(
			context.m_iPlayerId, request.m_iSessionId, request.m_sArenaKey, context
		);
		if (IsCurrentHumanSpawn(previous))
		{
			spawn.m_bTransitionFailureRetried = previous.m_bTransitionFailureRetried;
			if (previous.m_eState == MS_EHumanSpawnState.RETRY_WAITING
				|| previous.m_eState == MS_EHumanSpawnState.RETRY_READY
				|| previous.m_eState == MS_EHumanSpawnState.FAILED)
			{
				spawn.m_iFailureRetryCount = previous.m_iFailureRetryCount;
			}
		}

		// Enqueue notifies QUEUED synchronously. Publish identity first; the
		// worker runs later, after Enqueue has returned its request handle.
		m_mHumanSpawns.Set(context.m_iPlayerId, spawn);
		if (MS_SpawnBenchmark.IsEnabled())
			spawn.m_iBenchmarkQueuedTick = System.GetTickCount();
		int handle;
		if (!m_SpawnService.Enqueue(request, handle, failure))
		{
			if (FindHumanSpawn(context.m_iPlayerId) == spawn)
			{
				if (previous)
					m_mHumanSpawns.Set(context.m_iPlayerId, previous);
				else
					m_mHumanSpawns.Remove(context.m_iPlayerId);
			}
			return false;
		}
		spawn.m_iRequestHandle = handle;
		MS_SpawnBenchmark.LogTransaction("queued", spawn);
		return true;
	}

	static VDEP_SpawnActorProfile CreateWarmupActorProfile()
	{
		return VDEP_SpawnActorProfile.Create(WARMUP_ACTOR_RADIUS, 2,
			0.75 - WARMUP_ACTOR_RADIUS, WARMUP_SEPARATION_TOLERANCE, false);
	}

	bool SubmitWarmupSpawn(int playerId)
	{
		if (!IsHumanReady() || !m_bActiveWarmupScope
			|| m_iActiveMatchSequence <= 0 || playerId <= 0
			|| !m_SpawnLogic || !m_SaltLine
			|| !m_SaltLine.IsPlayerTeamDisplayMetadataReady(playerId))
		{
			return false;
		}
		MS_HumanSpawnTransaction current = FindHumanSpawn(playerId);
		if (IsCurrentHumanSpawn(current) && current.IsPending())
			return true;
		if (IsHumanPlacementRetryBlocked(playerId))
			return false;

		MS_WarmupLoadoutComponent warmupLoadout =
			MS_WarmupLoadoutComponent.GetInstance();
		if (warmupLoadout && warmupLoadout.IsEnabled()
			&& warmupLoadout.GetWarmupCharacterPrefab(playerId).IsEmpty())
		{
			// A host-required per-player prefab is a submission prerequisite.
			// Do not resolve or materialize a body that would have to be replaced.
			return false;
		}
		SCR_BasePlayerLoadout playerLoadout;
		if (!m_SpawnLogic.ResolveVoroPlayerLoadout(
			playerId,
			playerLoadout))
			return false;

		MS_VoroSpawnContext context = new MS_VoroSpawnContext();
		context.m_eKind = MS_EVoroSpawnKind.HUMAN;
		context.m_iPlayerId = playerId;
		context.m_bWarmup = true;
		context.m_PlayerLoadout = playerLoadout;

		VDEP_SpawnRequest request = BuildTeamlessRequest(
			"MilSlop.WarmupHuman",
			playerId.ToString(),
			CreateWarmupActorProfile(),
			context
		);
		VDEP_ESpawnFailure failure;
		if (!EnqueueHumanRequest(request, context, failure))
		{
			PrintFormat(
				"MS_SPAWN_COORDINATION event=warmup_submit_failed playerId=%1 sequence=%2 failure=%3",
				playerId,
				m_iActiveMatchSequence,
				typename.EnumToString(VDEP_ESpawnFailure, failure),
				level: LogLevel.ERROR
			);
			return false;
		}

		return true;
	}

	VDEP_ESpawnAreaAvailability GetTeamSurfaceAvailability(string teamKey)
	{
		if (!IsHumanReady() || m_bActiveWarmupScope)
			return VDEP_ESpawnAreaAvailability.UNKNOWN;
		VDEP_SpawnRequest request = BuildRequest("MilSlop.Availability", teamKey, teamKey,
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false), new MS_VoroSpawnContext());
		return m_SpawnService.GetSurfaceAreaAvailability(request);
	}

	bool SubmitHumanSpawn(int playerId, MS_EPlayerEntry entry)
	{
		if (!m_DeploymentState || !m_DeploymentState.CanSpawnPlayer(playerId, entry)) return false;
		if (!IsHumanReady() || m_bActiveWarmupScope
			|| m_iActiveMatchSequence <= 0
			|| playerId <= 0 || !m_SpawnLogic || !m_SaltLine
			|| !m_SaltLine.IsPlayerTeamDisplayMetadataReady(playerId))
		{
			return false;
		}
		MS_HumanSpawnTransaction current = FindHumanSpawn(playerId);
		if (IsCurrentHumanSpawn(current) && current.IsPending())
			return true;
		if (IsHumanPlacementRetryBlocked(playerId))
			return false;

		string team = m_SaltLine.GetAssignedTeam(playerId);
		if (team.IsEmpty())
			return false;
		FactionKey factionKey = GetFactionKeyForTeam(team);
		if (factionKey.IsEmpty())
			return false;
		SCR_BasePlayerLoadout playerLoadout;
		if (!m_SpawnLogic.ResolveVoroPlayerLoadout(
			playerId,
			playerLoadout))
			return false;

		MS_VoroSpawnContext context = new MS_VoroSpawnContext();
		context.m_eKind = MS_EVoroSpawnKind.HUMAN;
		context.m_iPlayerId = playerId;
		context.m_sSaltLineTeamKey = team;
		context.m_ePlayerEntry = entry;
		context.m_bRoundStart = entry == MS_EPlayerEntry.ROUND_START;
		context.m_bInitialPlacement = context.m_bRoundStart;
		context.m_PlayerLoadout = playerLoadout;

		VDEP_SpawnRequest request = BuildRequest(
			"MilSlop.Human",
			playerId.ToString(),
			team,
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
			context
		);
		VDEP_ESpawnFailure failure;
		if (!EnqueueHumanRequest(request, context, failure))
		{
			PrintFormat(
				"MS_SPAWN_COORDINATION event=human_submit_failed playerId=%1 sequence=%2 failure=%3",
				playerId,
				m_iActiveMatchSequence,
				typename.EnumToString(VDEP_ESpawnFailure, failure),
				level: LogLevel.ERROR
			);
			return false;
		}

		return true;
	}

	VDEP_ESpawnAreaAvailability GetRespawnAreaAvailability(string teamKey, bool aiControlled)
	{
		if (!IsReady() || m_bActiveWarmupScope || m_iActiveMatchSequence <= 0) return VDEP_ESpawnAreaAvailability.UNKNOWN;
		MS_VoroSpawnContext context = new MS_VoroSpawnContext();
		context.m_eKind = MS_EVoroSpawnKind.HUMAN;
		if (aiControlled) context.m_eKind = MS_EVoroSpawnKind.BOT;
		return m_SpawnService.GetSpawnAreaAvailability(BuildRequest("MilSlop.Availability", teamKey, teamKey,
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false), context));
	}

	bool SubmitBotPlacement(
		int populationTeam,
		string botKey,
		bool replacement,
		bool consumeRefillCredit)
	{
		if (!IsBotRoutingReady(m_sActiveArenaKey, m_iActiveMatchSequence)
			|| !m_BotPopulation
			|| !m_BotPopulation.IsActiveForGeneration(
				m_iActiveMatchSequence
			)
			|| botKey.IsEmpty())
		{
			return false;
		}

		string saltLineTeam =
			m_BotPopulation.GetSaltLineTeamKeyForVoro(populationTeam);
		FactionKey factionKey =
			m_BotPopulation.GetFactionKeyForVoro(populationTeam);
		if (saltLineTeam.IsEmpty()
			|| factionKey.IsEmpty())
		{
			return false;
		}

		MS_VoroSpawnContext context = new MS_VoroSpawnContext();
		context.m_eKind = MS_EVoroSpawnKind.BOT;
		context.m_iPopulationTeam = populationTeam;
		context.m_sSaltLineTeamKey = saltLineTeam;
		context.m_sBotKey = botKey;
		context.m_bInitialPlacement = !replacement;
		context.m_bRoundStart = context.m_bInitialPlacement;
		context.m_bConsumeRefillCredit = consumeRefillCredit;

		VDEP_SpawnRequest request = BuildRequest(
			"MilSlop.Bot",
			botKey,
			saltLineTeam,
			// The shared ground-validator configuration decides whether navmesh is a
			// hard requirement. Forcing it per bot makes every candidate exhaust
			// on worlds where the active character cannot provide a nearby
			// navmesh projection, turning the retry queue into a frame-time loop.
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
			context
		);

		int handle;
		int existingHandle;
		if (m_mBotHandles.Contains(botKey))
			existingHandle = m_mBotHandles.Get(botKey);
		VDEP_ESpawnFailure failure;
		if (!EnqueueOrReplace(
			request,
			existingHandle,
			handle,
			failure))
		{
			PrintFormat(
				"MS_SPAWN_COORDINATION event=bot_submit_failed botKey=%1 sequence=%2 failure=%3",
				botKey,
				m_iActiveMatchSequence,
				typename.EnumToString(VDEP_ESpawnFailure, failure),
				level: LogLevel.ERROR
			);
			return false;
		}

		m_mBotHandles.Set(botKey, handle);
		return true;
	}

	bool IsWaitingForInitialBotPlacement(string botKey)
	{
		int handle;
		return m_mBotHandles.Find(botKey, handle) && m_SpawnService && m_SpawnService.IsWaitingForFirstPlacementAttempt(handle);
	}

	bool HasPendingBot(string botKey)
	{
		if (!m_mBotHandles.Contains(botKey))
			return false;
		int handle = m_mBotHandles.Get(botKey);
		if (m_SpawnService && m_SpawnService.IsRequestPending(handle))
			return true;
		m_mBotHandles.Remove(botKey);
		return false;
	}

	void CancelBot(string botKey)
	{
		if (!m_mBotHandles.Contains(botKey))
			return;
		int handle = m_mBotHandles.Get(botKey);
		m_mBotHandles.Remove(botKey);
		if (m_SpawnService)
			m_SpawnService.CancelRequest(handle);
	}

	void CancelObsoleteBotRequests(array<string> desiredBotKeys)
	{
		array<string> obsolete = {};
		foreach (string botKey, int handle : m_mBotHandles)
		{
			if (!desiredBotKeys || !desiredBotKeys.Contains(botKey))
				obsolete.Insert(botKey);
		}
		foreach (string obsoleteBotKey : obsolete)
			CancelBot(obsoleteBotKey);
	}

	void CancelHuman(int playerId)
	{
		CancelHumanInternal(playerId, true);
	}

	protected void CancelHumanInternal(int playerId, bool releaseTransitionWave)
	{
		MS_HumanSpawnTransaction spawn = FindHumanSpawn(playerId);
		if (spawn)
		{
			// Cancellation and entity deletion can re-enter this component.
			// Detach first and clean only the captured transaction's body.
			m_mHumanSpawns.Remove(playerId);
			bool hadPendingBody = spawn.HasPendingBody();
			spawn.Cancel();
			if (m_SpawnService && spawn.m_iRequestHandle > 0)
				m_SpawnService.CancelRequest(spawn.m_iRequestHandle);
			if (hadPendingBody)
				DeleteUnpossessedHumanBody(spawn, spawn.m_Entity, spawn.m_Result);
		}
		if (releaseTransitionWave)
			TryReleaseTransitionPossessionWave();
	}

	protected void DeleteUnpossessedHumanBody(
		MS_HumanSpawnTransaction spawn,
		IEntity entity,
		VDEP_SpawnResult result)
	{
		if (!spawn) return;
		if (entity && !entity.IsDeleted())
		{
			int controllingPlayerId;
			if (GetGame() && GetGame().GetPlayerManager())
				controllingPlayerId = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(entity);
			if (controllingPlayerId == spawn.m_iPlayerId) return;
			if (m_SpawnService) m_SpawnService.ReleaseCommittedAnchor(spawn.m_iRequestHandle, entity);
			if (!controllingPlayerId) RplComponent.DeleteRplEntity(entity, false);
		}
		if (m_SpawnLogic)
		{
			m_SpawnLogic.OnVoroPlayerMaterializationRolledBack(
				spawn.m_iPlayerId, result, !spawn.m_Context.m_bWarmup
			);
		}
	}

	// A transition creates every replacement at its final VoroDeploy transform
	// before any player is handed a body. Existing committed players only count as
	// ready for a late join into an already completed transition.
	protected void TryReleaseTransitionPossessionWave()
	{
		if (!IsHumanReady() || !GetGame())
			return;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		array<ref MS_HumanSpawnTransaction> readySpawns = {};
		foreach (int playerId : playerIds)
		{
			if (playerId <= 0 || !playerManager.GetPlayerController(playerId))
				continue;
			if (!m_SaltLine || !m_SaltLine.IsPlayerTeamDisplayMetadataReady(playerId))
				continue;
			MS_HumanSpawnTransaction spawn = FindHumanSpawn(playerId);
			IEntity controlledEntity = playerManager.GetPlayerControlledEntity(playerId);
			if (IsCurrentHumanSpawn(spawn) && controlledEntity && !controlledEntity.IsDeleted()
				&& spawn.IsCommittedFor(m_iActiveMatchSequence, controlledEntity))
			{
				continue;
			}
			if (!IsCurrentHumanSpawn(spawn))
				return;
			if (spawn.m_eState == MS_EHumanSpawnState.FAILED)
			{
				if (spawn.IsTransition() && BeginTransitionFailureRetry(spawn))
					return;
				continue;
			}
			if (spawn.HasPendingBody() && (!spawn.m_Entity || spawn.m_Entity.IsDeleted()))
			{
				RejectPendingHumanPossession(spawn, "placement_body_lost");
				return;
			}
			if (!spawn.IsTransition())
				return;
			// A batch can roll materialized bodies back until the service commits
			// every member. Do not hand off an earlier member mid-transaction.
			if (spawn.m_eState == MS_EHumanSpawnState.READY_FOR_POSSESSION)
				readySpawns.Insert(spawn);
			else if (spawn.m_eState != MS_EHumanSpawnState.POSSESSION_REQUESTED)
				return;
		}
		if (readySpawns.IsEmpty())
			return;

		foreach (MS_HumanSpawnTransaction readySpawn : readySpawns)
			RequestPendingHumanPossession(readySpawn);
	}

	// A retry holds the wave until the replacement is ready.
	protected bool BeginTransitionFailureRetry(MS_HumanSpawnTransaction spawn)
	{
		if (!IsCurrentHumanSpawn(spawn) || !spawn.IsTransition()
			|| spawn.m_eState != MS_EHumanSpawnState.FAILED)
			return false;
		bool aliveInFailedBody = IsHumanBodyControlled(spawn);
		if (spawn.m_bTransitionFailureRetried || aliveInFailedBody)
		{
			PrintFormat(
				"MS_SPAWN_COORDINATION event=transition_failed_player_excluded playerId=%1 sequence=%2 reason=%3 aliveInFailedBody=%4 recoversAtNextRoundStart=1",
				spawn.m_iPlayerId, spawn.m_iMatchSequence, spawn.m_sFailureReason,
				aliveInFailedBody, level: LogLevel.ERROR
			);
			spawn.m_bTransitionFailureRetried = true;
			return false;
		}
		spawn.m_bTransitionFailureRetried = true;
		PrintFormat(
			"MS_SPAWN_COORDINATION event=transition_failed_player_retry playerId=%1 sequence=%2 reason=%3 remainingRetries=0",
			spawn.m_iPlayerId, spawn.m_iMatchSequence, spawn.m_sFailureReason,
			level: LogLevel.ERROR
		);
		spawn.WaitForRetry();
		GetGame().GetCallqueue().CallLater(RetryFailedHuman, 0, false, spawn);
		return true;
	}

	protected bool IsHumanBodyControlled(MS_HumanSpawnTransaction spawn)
	{
		return spawn && spawn.m_Entity && !spawn.m_Entity.IsDeleted()
			&& GetGame() && GetGame().GetPlayerManager()
			&& GetGame().GetPlayerManager().GetPlayerControlledEntity(spawn.m_iPlayerId)
				== spawn.m_Entity;
	}

	protected void RetryFailedHuman(MS_HumanSpawnTransaction spawn)
	{
		if (!IsHumanReady() || !m_SpawnLogic || !IsCurrentHumanSpawn(spawn)
			|| spawn.m_eState != MS_EHumanSpawnState.RETRY_WAITING)
		{
			return;
		}
		spawn.m_eState = MS_EHumanSpawnState.RETRY_READY;
		m_SpawnLogic.RetryFailedVoroSpawn(spawn.m_iPlayerId, spawn.m_iMatchSequence);
	}

	protected void QueueHumanFailureRecovery(MS_HumanSpawnTransaction spawn)
	{
		if (!IsCurrentHumanSpawn(spawn) || spawn.m_eState != MS_EHumanSpawnState.FAILED)
			return;
		if (spawn.IsTransition())
		{
			GetGame().GetCallqueue().CallLater(
				ReevaluateTransitionPossessionWave, 0, false,
				spawn.m_sArenaKey, spawn.m_iMatchSequence
			);
			return;
		}
		if (spawn.m_iFailureRetryCount >= MS_ORDINARY_SPAWN_MAX_RETRIES
			|| IsHumanBodyControlled(spawn))
		{
			PrintFormat(
				"MS_SPAWN_COORDINATION event=human_retry_stopped playerId=%1 sequence=%2 attempts=%3 reason=%4",
				spawn.m_iPlayerId, spawn.m_iMatchSequence,
				spawn.m_iFailureRetryCount, spawn.m_sFailureReason, level: LogLevel.ERROR
			);
			return;
		}
		spawn.m_iFailureRetryCount++;
		int delay = MS_ORDINARY_SPAWN_RETRY_MS * spawn.m_iFailureRetryCount;
		PrintFormat(
			"MS_SPAWN_COORDINATION event=human_retry_scheduled playerId=%1 sequence=%2 attempt=%3 delayMs=%4 reason=%5",
			spawn.m_iPlayerId, spawn.m_iMatchSequence, spawn.m_iFailureRetryCount,
			delay, spawn.m_sFailureReason, level: LogLevel.WARNING
		);
		spawn.WaitForRetry();
		GetGame().GetCallqueue().CallLater(RetryFailedHuman, delay, false, spawn);
	}

	protected void ReevaluateTransitionPossessionWave(string arenaKey, int matchSequence)
	{
		if (arenaKey == m_sActiveArenaKey && matchSequence == m_iActiveMatchSequence)
			TryReleaseTransitionPossessionWave();
	}

	bool IsHumanPlacementRetryBlocked(int playerId)
	{
		MS_HumanSpawnTransaction spawn = FindHumanSpawn(playerId);
		return IsCurrentHumanSpawn(spawn) && spawn.m_eState == MS_EHumanSpawnState.FAILED
			&& (spawn.IsTransition() || spawn.m_iFailureRetryCount >= MS_ORDINARY_SPAWN_MAX_RETRIES
				|| IsHumanBodyControlled(spawn));
	}

	protected bool RequestPendingHumanPossession(MS_HumanSpawnTransaction spawn, bool recheck = false)
	{
		if (!IsCurrentHumanSpawn(spawn))
			return false;
		if (spawn.m_eState == MS_EHumanSpawnState.POSSESSION_REQUESTED
			|| spawn.m_eState == MS_EHumanSpawnState.COMMITTED)
		{
			return true;
		}
		if (spawn.m_eState != MS_EHumanSpawnState.READY_FOR_POSSESSION)
			return false;
		IEntity entity = spawn.m_Entity;
		VDEP_SpawnResult result = spawn.m_Result;
		if (!entity || entity.IsDeleted() || !result)
			return RejectPendingHumanPossession(spawn, "placement_body_lost");
		if (!m_DeploymentState || !m_DeploymentState.CanSpawnPlayer(spawn.m_iPlayerId, spawn.m_Context.m_ePlayerEntry))
		{
			CancelHumanInternal(spawn.m_iPlayerId, false);
			return false;
		}
		if (spawn.m_fPossessionDeadlineMs == 0)
		{
			PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(spawn.m_iPlayerId);
			if (controller)
				spawn.m_PossessRequest = SCR_PossessSpawnRequestComponent.Cast(controller.FindComponent(SCR_PossessSpawnRequestComponent));
			spawn.m_Placement = this;
			spawn.m_fPossessionDeadlineMs = GetGame().GetWorld().GetWorldTime() + 3 * SCR_SpawnPreload.MAX_DURATION_MS;
		}
		else if (!recheck) return true;
		if (!spawn.m_PossessRequest) return RejectPendingHumanPossession(spawn, "possession_request_unavailable");
		if (spawn.PossessionTimedOut()) return RejectPendingHumanPossession(spawn, "possession_timeout");
		if (result.m_Surface && !result.m_Surface.IsAvailable())
			return RejectPendingHumanPossession(spawn, "spawn_surface_lost_before_possession");
		if (!spawn.m_PossessRequest.MS_CanRequestPossession() || (result.m_Surface && !result.m_Surface.IsReadyForPossession(entity)))
		{
			GetGame().GetCallqueue().CallLater(RequestPendingHumanPossession, 100, false, spawn, true);
			return true;
		}
		spawn.m_eState = MS_EHumanSpawnState.POSSESSION_REQUESTED;
		if (MS_SpawnBenchmark.IsEnabled())
		{
			spawn.m_iBenchmarkPossessionTick = System.GetTickCount();
			MS_SpawnBenchmark.LogTransaction("possession_requested", spawn,
				spawn.m_iBenchmarkPossessionTick - spawn.m_iBenchmarkQueuedTick);
		}
		if (m_SpawnLogic && m_SpawnLogic.RequestVoroPlayerPossession(spawn))
		{
			return true;
		}
		// Native dispatch can synchronously complete or replace this transaction.
		if (!IsCurrentHumanSpawn(spawn)
			|| spawn.m_eState != MS_EHumanSpawnState.POSSESSION_REQUESTED)
		{
			return spawn.m_eState == MS_EHumanSpawnState.COMMITTED;
		}
		return RejectPendingHumanPossession(spawn, "possession_request_rejected");
	}

	bool RejectPendingHumanPossession(MS_HumanSpawnTransaction spawn, string reason)
	{
		if (!IsCurrentHumanSpawn(spawn) || !spawn.HasPendingBody() || IsHumanBodyControlled(spawn))
			return false;
		if (!spawn.m_sFailureReason.IsEmpty()) reason = spawn.m_sFailureReason;
		else if (!spawn.m_Entity || spawn.m_Entity.IsDeleted()) reason = "placement_body_lost";
		PrintFormat("MS_RESPAWN event=possession_blocked arena=%1 sequence=%2 playerId=%3 reason=%4",
			spawn.m_sArenaKey, spawn.m_iMatchSequence, spawn.m_iPlayerId, reason, level: LogLevel.WARNING);
		IEntity entity = spawn.m_Entity;
		VDEP_SpawnResult result = spawn.m_Result;
		spawn.Fail(entity, reason);
		DeleteUnpossessedHumanBody(spawn, entity, result);
		QueueHumanFailureRecovery(spawn);
		return false;
	}

	bool IsHumanPlacementPending(int playerId)
	{
		MS_HumanSpawnTransaction spawn = FindHumanSpawn(playerId);
		return IsCurrentHumanSpawn(spawn) && spawn.IsPending();
	}

	bool AreCurrentHumansCommitted(int matchSequence, out int blockingPlayerId = 0)
	{
		blockingPlayerId = 0;
		if (!IsHumanReady() || matchSequence != m_iActiveMatchSequence
			|| !GetGame())
		{
			return false;
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;
		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			if (playerId <= 0 || !playerManager.GetPlayerController(playerId))
				continue;
			if (!m_SaltLine
				|| !m_SaltLine.IsPlayerTeamDisplayMetadataReady(playerId))
			{
				continue;
			}
			// A terminally failed player has been excluded from the transition
			// wave (see BeginTransitionFailureRetry) and must not hold the round
			// phases; they recover at the next round's placement reset.
			MS_HumanSpawnTransaction spawn = FindHumanSpawn(playerId);
			bool current = IsCurrentHumanSpawn(spawn);
			if (current && spawn.m_eState == MS_EHumanSpawnState.FAILED
				&& spawn.IsTransition() && spawn.m_bTransitionFailureRetried)
			{
				continue;
			}
			IEntity entity = playerManager.GetPlayerControlledEntity(playerId);
			if (!entity || entity.IsDeleted()
				|| !current || !spawn.IsCommittedFor(matchSequence, entity))
			{
				blockingPlayerId = playerId;
				return false;
			}
		}
		return true;
	}

	bool ValidatePlacementBeforePossession(MS_HumanSpawnTransaction spawn)
	{
		if (!IsCurrentHumanSpawn(spawn)) return false;
		if (spawn.PossessionTimedOut())
		{
			spawn.m_sFailureReason = "possession_timeout";
			return false;
		}

		IEntity entity = spawn.m_Entity;
		if (!MS_DisconnectStandIns.IsAlive(entity) || GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(entity))
		{
			spawn.m_sFailureReason = "placement_body_unavailable";
			return false;
		}
		VDEP_SpawnResult result = spawn.m_Result;
		vector expectedPosition = result.m_vPosition;
		bool surfaceAvailable = !result.m_Surface || result.m_Surface.TryGetCurrentPosition(
			result.m_vSurfaceLocalPosition, expectedPosition);
		vector actualPosition = entity.GetOrigin();
		bool valid = surfaceAvailable && vector.DistanceXZ(actualPosition, expectedPosition) <= 0.25
			&& Math.AbsFloat(actualPosition[1] - expectedPosition[1]) <= 1;
		if (!valid)
		{
			PrintFormat("MS_RESPAWN checkpoint=created_transform_preserved result=%1 playerId=%2 entity=%3 expected=%4 actual=%5",
				valid, spawn.m_iPlayerId, entity, expectedPosition, actualPosition, level: LogLevel.ERROR);
			spawn.m_sFailureReason = "created_transform_changed_before_possession";
			if (!surfaceAvailable)
				spawn.m_sFailureReason = "spawn_surface_lost_before_possession";
		}
		return valid;
	}

	bool OnPlayerPossessed(int playerId, IEntity entity)
	{
		MS_HumanSpawnTransaction spawn = FindHumanSpawn(playerId);
		if (playerId <= 0 || !entity || entity.IsDeleted() || !IsCurrentHumanSpawn(spawn)
			|| spawn.m_Entity != entity)
		{
			return false;
		}
		// Both entity-changed and spawned callbacks can report the same body.
		if (spawn.m_eState == MS_EHumanSpawnState.COMMITTED
			|| spawn.m_eState == MS_EHumanSpawnState.FAILED)
		{
			return true;
		}
		if (spawn.m_eState != MS_EHumanSpawnState.POSSESSION_REQUESTED)
			return false;

		VDEP_SpawnSurface surface = spawn.m_Result.m_Surface;
		if (surface && surface.IsAvailable())
			surface.OnPossessed(entity);
		if (MS_SpawnBenchmark.IsEnabled())
			MS_SpawnBenchmark.LogTransaction("server_possessed", spawn,
				System.GetTickCount() - spawn.m_iBenchmarkPossessionTick);
		spawn.Commit();
		if (m_DeploymentState)
		{
			m_DeploymentState.ConfigurePlayerForCurrentPhase(
				playerId, entity, "voro_character_possessed"
			);
		}
		if (IsCurrentHumanSpawn(spawn) && m_SpawnLogic)
			m_SpawnLogic.OnVoroPlayerPossessed(playerId, entity, spawn.m_iMatchSequence,
				spawn.m_Context && spawn.m_Context.m_bWarmup);
		return true;
	}

	void BeginRoundStartPlacements(int matchSequence)
	{
		if (matchSequence != m_iActiveMatchSequence)
			return;
		array<int> playerIds = {};
		foreach (int playerId, MS_HumanSpawnTransaction spawn : m_mHumanSpawns)
			playerIds.Insert(playerId);
		foreach (int pendingPlayerId : playerIds)
			CancelHumanInternal(pendingPlayerId, false);
	}

	string GetHumanPlacementBlockReason(int playerId)
	{
		MS_HumanSpawnTransaction spawn = FindHumanSpawn(playerId);
		if (!IsCurrentHumanSpawn(spawn))
			return "human_placement_pending";
		if (spawn.m_eState == MS_EHumanSpawnState.FAILED)
			return spawn.m_sFailureReason;
		if (spawn.m_PossessRequest && spawn.m_PossessRequest.IsPreloading()) return "possession_preload_pending";
		return typename.EnumToString(MS_EHumanSpawnState, spawn.m_eState);
	}

	VDEP_ESpawnParticipantOutcome CollectParticipants(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = null;
		if (!request || request.m_iSessionId != m_iActiveMatchSequence
			|| request.m_sArenaKey != m_sActiveArenaKey
			|| !m_SaltLine || !GetGame())
		{
			return VDEP_ESpawnParticipantOutcome.CANCELLED;
		}
		if (m_DeploymentState)
		{
			request.m_sPhaseLabel = typename.EnumToString(
				MS_EMatchPhase,
				m_DeploymentState.GetMatchPhase()
			);
		}

		snapshot = new VDEP_SpawnParticipantSnapshot();
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return VDEP_ESpawnParticipantOutcome.RETRY;
		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		float participantRadius = 0.5;
		float participantTolerance = 0.25;
		if (m_bActiveWarmupScope)
		{
			participantRadius = WARMUP_ACTOR_RADIUS;
			participantTolerance = WARMUP_SEPARATION_TOLERANCE;
		}
		foreach (int playerId : playerIds)
		{
			IEntity entity = playerManager.GetPlayerControlledEntity(playerId);
			if (!IsLivingCharacter(entity))
				continue;
			// Uncommitted round-start humans still occupy warm-up or previous-round
			// positions. They have no current-round spawn and must not repel actors
			// that are being placed sequentially now.
			MS_VoroSpawnContext requestContext =
				MS_VoroSpawnContext.Cast(request.m_Context);
			MS_HumanSpawnTransaction humanSpawn = FindHumanSpawn(playerId);
			if (requestContext && requestContext.m_bInitialPlacement
				&& (!IsCurrentHumanSpawn(humanSpawn)
					|| !humanSpawn.IsCommittedFor(request.m_iSessionId, entity)))
			{
				continue;
			}
			string team = m_SaltLine.GetAssignedTeam(playerId);
			string participantTeamKey = team;
			VDEP_SpawnParticipant participant = new VDEP_SpawnParticipant(
				entity,
				entity.GetOrigin(),
				participantRadius,
				participantTolerance,
				participantTeamKey
			);
			AppendParticipantForRequest(request, participant, team, snapshot);
		}

		if (!m_bActiveWarmupScope && m_BotPopulation
			&& m_BotPopulation.IsActiveForGeneration(
				m_iActiveMatchSequence
			))
			m_BotPopulation.AppendVoroParticipants(request, snapshot);
		return VDEP_ESpawnParticipantOutcome.READY;
	}

	VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!request || !result
			|| request.m_iSessionId != m_iActiveMatchSequence
			|| request.m_sArenaKey != m_sActiveArenaKey)
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}

		MS_VoroSpawnContext context =
			MS_VoroSpawnContext.Cast(request.m_Context);
		if (!context)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		VDEP_ESpawnMaterializeOutcome outcome;
		if (context.m_eKind == MS_EVoroSpawnKind.HUMAN)
		{
			if (!m_DeploymentState || !m_DeploymentState.CanSpawnPlayer(context.m_iPlayerId, context.m_ePlayerEntry))
				return VDEP_ESpawnMaterializeOutcome.CANCELLED;
			MS_HumanSpawnTransaction spawn = FindHumanSpawn(context.m_iPlayerId);
			if (!IsCurrentHumanSpawn(spawn) || !spawn.MatchesRequest(request, context)
				|| spawn.m_eState != MS_EHumanSpawnState.QUEUED)
			{
				return VDEP_ESpawnMaterializeOutcome.CANCELLED;
			}
			if (context.m_bWarmup)
			{
				outcome = m_SpawnLogic.MaterializeVoroWarmupPlacement(
					context.m_iPlayerId,
					request.m_iSessionId,
					context.m_PlayerLoadout,
					result,
					committedEntity
				);
			}
			else
			{
				outcome = m_SpawnLogic.MaterializeVoroHumanPlacement(
					context.m_iPlayerId,
					request.m_iSessionId,
					context.m_sSaltLineTeamKey,
					context.m_bRoundStart,
					context.m_PlayerLoadout,
					result,
					committedEntity
				);
			}
			if (outcome == VDEP_ESpawnMaterializeOutcome.COMMITTED)
			{
				context.m_SubjectEntity = committedEntity;
				request.m_SubjectEntity = committedEntity;
				if (!IsCurrentHumanSpawn(spawn))
				{
					DeleteUnpossessedHumanBody(spawn, committedEntity, result);
					committedEntity = null;
					return VDEP_ESpawnMaterializeOutcome.CANCELLED;
				}
				spawn.Materialized(committedEntity, result);
				if (MS_SpawnBenchmark.IsEnabled())
					MS_SpawnBenchmark.LogTransaction("materialized", spawn,
						System.GetTickCount() - spawn.m_iBenchmarkQueuedTick);
			}
			return outcome;
		}

		if (!m_BotPopulation
			|| !m_BotPopulation.IsActiveForGeneration(
				request.m_iSessionId
			))
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}

		outcome = m_BotPopulation.MaterializeVoroBot(
			context.m_iPopulationTeam,
			context.m_sBotKey,
			request.m_iSessionId,
			context.m_bInitialPlacement,
			context.m_bConsumeRefillCredit,
			result,
			committedEntity
		);
		return outcome;
	}

	bool RollbackMaterialization(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		IEntity committedEntity)
	{
		MS_VoroSpawnContext context;
		if (request)
			context = MS_VoroSpawnContext.Cast(request.m_Context);
		if (!context || context.m_eKind != MS_EVoroSpawnKind.HUMAN)
			return false;
		MS_HumanSpawnTransaction spawn = FindHumanSpawn(context.m_iPlayerId);
		if (!committedEntity || committedEntity.IsDeleted()
			|| !IsCurrentHumanSpawn(spawn) || !spawn.MatchesRequest(request, context)
			|| !spawn.HasPendingBody() || spawn.m_Entity != committedEntity)
		{
			return false;
		}
		// VoroDeploy rolls back before terminal commitment. Refuse to undo an
		// engine handoff if that invariant is ever violated.
		if (spawn.m_eState == MS_EHumanSpawnState.POSSESSION_REQUESTED || IsHumanBodyControlled(spawn))
			return false;
		spawn.Rollback();
		context.m_SubjectEntity = null;
		request.m_SubjectEntity = null;
		DeleteUnpossessedHumanBody(spawn, committedEntity, result);
		return true;
	}

	void OnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (!request)
			return;
		MS_VoroSpawnContext context =
			MS_VoroSpawnContext.Cast(request.m_Context);
		if (!context)
			return;
		bool terminal = state == VDEP_ESpawnRequestState.COMMITTED
			|| state == VDEP_ESpawnRequestState.CANCELLED
			|| state == VDEP_ESpawnRequestState.FAILED;
		if (!terminal)
			return;

		if (context.m_eKind == MS_EVoroSpawnKind.HUMAN)
		{
			MS_HumanSpawnTransaction spawn = FindHumanSpawn(context.m_iPlayerId);
			if (!IsCurrentHumanSpawn(spawn) || !spawn.MatchesRequest(request, context)
				|| spawn.m_iRequestHandle != requestHandle)
			{
				return;
			}
			if (state == VDEP_ESpawnRequestState.COMMITTED)
			{
				if (!spawn.ReadyForPossession())
					return;
				if (spawn.IsTransition())
					TryReleaseTransitionPossessionWave();
				else
					RequestPendingHumanPossession(spawn);
			}
			else if (state == VDEP_ESpawnRequestState.FAILED)
			{
				if (spawn.m_eState == MS_EHumanSpawnState.FAILED
					|| spawn.m_eState == MS_EHumanSpawnState.RETRY_WAITING
					|| spawn.m_eState == MS_EHumanSpawnState.RETRY_READY
					|| spawn.m_eState == MS_EHumanSpawnState.COMMITTED)
				{
					return;
				}
				string failureName = "unknown";
				string failureDetail;
				if (result)
				{
					failureName = typename.EnumToString(VDEP_ESpawnFailure, result.m_eFailure);
					failureDetail = result.m_sDetail;
				}
				IEntity pendingEntity = spawn.m_Entity;
				VDEP_SpawnResult pendingResult = spawn.m_Result;
				spawn.Fail(context.m_SubjectEntity,
					string.Format("player_%1_%2", context.m_iPlayerId, failureName));
				DeleteUnpossessedHumanBody(spawn, pendingEntity, pendingResult);
				PrintFormat(
					"MS_SPAWN_COORDINATION event=human_terminal_failure playerId=%1 sequence=%2 failure=%3 detail=%4",
					context.m_iPlayerId, request.m_iSessionId, failureName, failureDetail,
					level: LogLevel.ERROR
				);
				QueueHumanFailureRecovery(spawn);
			}
			else
			{
				IEntity cancelledEntity = spawn.m_Entity;
				CancelHumanInternal(context.m_iPlayerId, false);
				if (m_SpawnLogic)
					m_SpawnLogic.OnVoroHumanPlacementCancelled(context.m_iPlayerId, cancelledEntity);
			}
			return;
		}

		if (m_mBotHandles.Contains(context.m_sBotKey)
			&& m_mBotHandles.Get(context.m_sBotKey) == requestHandle)
		{
			m_mBotHandles.Remove(context.m_sBotKey);
		}
		if (m_BotPopulation)
		{
			m_BotPopulation.OnVoroBotRequestTerminal(
				context.m_iPopulationTeam,
				context.m_sBotKey,
				request.m_sTeamKey,
				request.m_iSessionId,
				state,
				result
			);
		}
	}

	protected VDEP_SpawnRequest BuildRequest(
		string requestNamespace,
		string actorKey,
		string teamKey,
		VDEP_SpawnActorProfile actorProfile,
		MS_VoroSpawnContext context)
	{
		if (m_DeploymentState && m_DeploymentState.UsesIndividualSpawns())
			return ApplyRandomSpawnFilter(BuildTeamlessRequest(requestNamespace, actorKey, actorProfile, context), teamKey);
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
			string.Format("%1:%2", requestNamespace, actorKey),
			m_sActiveArenaKey,
			m_iActiveMatchSequence,
			teamKey,
			actorProfile,
			m_ParticipantProvider,
			m_Materializer,
			m_Observer
		);
		return ApplyRandomSpawnFilter(ConfigureRequest(request, context), teamKey);
	}

	// A Random In Arena team's spawn filter, Free for All's included.
	protected VDEP_SpawnRequest ApplyRandomSpawnFilter(VDEP_SpawnRequest request, string teamKey)
	{
		MS_CompiledMatchupTeamAuthoring team;
		if (request && m_ArenaAuthoringSource)
			team = m_ArenaAuthoringSource.FindRandomTeam(m_sActiveArenaKey, teamKey);
		if (team)
		{
			request.m_fOverallMinimumForest = team.m_fRandomSpawnMinimumForest;
			request.m_fOverallMinimumCity = team.m_fRandomSpawnMinimumCity;
		}
		return request;
	}

	protected VDEP_SpawnRequest BuildTeamlessRequest(
		string requestNamespace,
		string actorKey,
		VDEP_SpawnActorProfile actorProfile,
		MS_VoroSpawnContext context)
	{
		VDEP_SpawnRequest request = VDEP_SpawnRequest.CreateTeamless(
			string.Format("%1:%2", requestNamespace, actorKey),
			m_sActiveArenaKey,
			m_iActiveMatchSequence,
			actorProfile,
			m_ParticipantProvider,
			m_Materializer,
			m_Observer
		);
		return ConfigureRequest(request, context);
	}

	protected VDEP_SpawnRequest ConfigureRequest(
		VDEP_SpawnRequest request,
		MS_VoroSpawnContext context)
	{
		if (m_DeploymentState)
		{
			request.m_sPhaseLabel = typename.EnumToString(
				MS_EMatchPhase,
				m_DeploymentState.GetMatchPhase()
			);
		}
		// Human and AI characters share the same team/teamless FIFO scheduler.
		request.m_bPlayerSpawnRequest = context != null;
		// Bots take only spawn zones that allow them and never batch with
		// humans; the zone flag is meaningless unless the request says who
		// will possess the body.
		request.m_bAIControlled = context != null
			&& context.m_eKind == MS_EVoroSpawnKind.BOT;
		if (context && context.m_bRoundStart)
			request.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		if (context && !context.m_bWarmup && !request.IsTeamless())
		{
			request.m_bAllowBatching = true;
			request.m_sBatchCompatibilityKey = "MS_CHARACTER_RESPAWN";
			if (context.m_eKind == MS_EVoroSpawnKind.HUMAN
				&& context.m_bRoundStart)
			{
				// The mode submits its complete connected-human wave before the
				// service worker runs. Preserve formation batching for peers already
				// queued, but do not spend the arena's generic collection window
				// waiting for requests that this bounded wave has already enumerated.
				request.m_iMaximumEligibleQueueTimeOverrideMs =
					MS_ROUND_START_HUMAN_BATCH_WAIT_MS;
			}
			else if (context.m_eKind == MS_EVoroSpawnKind.HUMAN
				&& m_DeploymentState)
			{
				// Ordinary live-match respawn latency is mode policy: the batch
				// peer-collection window comes from the mode configuration, never
				// from the arena library default.
				request.m_iMaximumEligibleQueueTimeOverrideMs =
					m_DeploymentState.GetRespawnBatchWindowMs();
			}
		}
		else
		{
			request.m_bAllowBatching = false;
			request.m_sBatchCompatibilityKey = "";
		}
		if (context && context.m_bWarmup)
			request.m_ePacing = VDEP_ESpawnPacing.FRAME_BUDGETED;
		else if (context && context.m_bInitialPlacement)
			request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		request.m_Context = context;
		return request;
	}

	protected bool EnqueueOrReplace(
		VDEP_SpawnRequest request,
		int existingHandle,
		out int requestHandle,
		out VDEP_ESpawnFailure failure)
	{
		requestHandle = 0;
		if (existingHandle > 0
			&& m_SpawnService.IsRequestPending(existingHandle))
		{
			requestHandle = existingHandle;
			return m_SpawnService.ReplacePending(
				existingHandle,
				request,
				failure
			);
		}
		return m_SpawnService.Enqueue(request, requestHandle, failure);
	}

	protected void TryInitialize()
	{
		if (!m_bRunning || m_bIsProxy || m_bReady
			|| m_bConfigurationRejected)
			return;
		ResolveServices();
		// Warm-up uses its own spawn arena while the combat boundary is unavailable.
		bool humanDependenciesReady = m_DeploymentState && m_DeploymentState.IsReady()
			&& m_SpawnService && m_SpawnService.IsReady()
			&& m_DeploymentState && m_SpawnLogic && m_GeoDeployment
			&& m_SaltLine && m_SaltLine.IsServerAuthoritative()
			&& m_PlayZone;
		if (!humanDependenciesReady)
		{
			m_sPendingDependencies = string.Format("deploymentState=%1 spawnService=%2 spawnLogic=%3 geoDeployment=%4 saltLine=%5 playZone=%6",
				m_DeploymentState && m_DeploymentState.IsReady(), m_SpawnService && m_SpawnService.IsReady(), m_SpawnLogic != null,
				m_GeoDeployment != null, m_SaltLine && m_SaltLine.IsServerAuthoritative(), m_PlayZone != null);
			GetGame().GetCallqueue().CallLater(TryInitialize, 100, false);
			return;
		}

		// The selected warm-up contract is checked by host preparation on
		// every match, after the entry has supplied its area and team mapping.
		m_bReady = true;
	}

	protected void ResolveServices()
	{
		if (!m_Owner)
			return;
		if (!m_SpawnService)
			m_SpawnService = VDEP_SpawnServiceComponent.Cast(
				m_Owner.FindComponent(VDEP_SpawnServiceComponent));
		if (!m_DeploymentState)
			m_DeploymentState = MS_DeploymentStateComponent.Cast(
				m_Owner.FindComponent(MS_DeploymentStateComponent));
		if (m_DeploymentState) m_BotPopulation = m_DeploymentState.GetBotProvider();
		if (!m_GeoDeployment)
			m_GeoDeployment = MS_GeoDeploymentComponent.Cast(
				m_Owner.FindComponent(MS_GeoDeploymentComponent));
		if (!m_PlayZone)
			m_PlayZone = RV_PlayZoneComponent.Cast(
				m_Owner.FindComponent(RV_PlayZoneComponent));
		if (!m_SaltLine)
			m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		if (!m_SpawnLogic)
		{
			SCR_RespawnSystemComponent respawnSystem =
				SCR_RespawnSystemComponent.GetInstance();
			if (respawnSystem)
				m_SpawnLogic = MS_SpawnLogic.Cast(respawnSystem.GetSpawnLogic());
		}
	}

	bool ValidateWarmupAreaContract(out string failureReason)
	{
		failureReason = "";
		if (!m_SpawnService || !m_GeoDeployment)
		{
			failureReason = "required_service_missing";
			return false;
		}

		string warmupArenaKey = m_GeoDeployment.GetActiveWarmupArenaKey();
		if (warmupArenaKey.IsEmpty())
		{
			failureReason = "warmup_area_unresolved";
			return false;
		}

		PolylineShapeEntity voroTarget;
		if (!m_SpawnService.TryGetArenaOverallPolylineTargetEntity(
			warmupArenaKey,
			voroTarget))
		{
			failureReason = "voro_warmup_polygon_override_missing";
			return false;
		}
		if (!m_SpawnService.HasArenaAffiliationBinding(
			warmupArenaKey,
			VDEP_ESpawnAffiliation.TEAMLESS))
		{
			failureReason = "voro_teamless_warmup_zone_missing";
			return false;
		}

		MS_WarmUpAreaDefEntity geoTarget =
			m_GeoDeployment.GetWarmupArea();
		if (!geoTarget || geoTarget != voroTarget)
		{
			failureReason = string.Format(
				"geoTarget=%1 voroTarget=%2",
				geoTarget,
				voroTarget
			);
			return false;
		}

		return true;
	}

	protected void AppendParticipantForRequest(
		VDEP_SpawnRequest request,
		VDEP_SpawnParticipant participant,
		string participantTeam,
		VDEP_SpawnParticipantSnapshot snapshot)
	{
		if (request && request.IsTeamless())
			snapshot.m_aEnemies.Insert(participant);
		else if (participantTeam.IsEmpty())
			snapshot.m_aOccupants.Insert(participant);
		else if (participantTeam == request.m_sTeamKey)
			snapshot.m_aFriendlies.Insert(participant);
		else
			snapshot.m_aEnemies.Insert(participant);
	}

	protected bool IsLivingCharacter(IEntity entity)
	{
		if (!entity || entity.IsDeleted())
			return false;
		SCR_CharacterControllerComponent controller =
			SCR_CharacterControllerComponent.Cast(
				entity.FindComponent(SCR_CharacterControllerComponent)
			);
		return !controller
			|| controller.GetLifeState() != ECharacterLifeState.DEAD;
	}

	protected FactionKey GetFactionKeyForTeam(string team)
	{
		return team;
	}
}
