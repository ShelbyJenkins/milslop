class VDEP_SpawnRequestRecord
{
	ref VDEP_SpawnRequest m_Request;
	VDEP_ESpawnRequestState m_eState = VDEP_ESpawnRequestState.QUEUED;
	float m_fSubmittedAtMs;
	float m_fAttemptAfterMs;
	float m_fBatchEligibleAtMs;
	int m_iOrder;
	int m_iPlacementFailureStreak;
	int m_iInconclusiveAreaAttempts;
	int m_iSearchBindingRevision = -1;
	int m_iAutomaticPadCursor;
	float m_fMaterializerRetrySinceMs = -1;
	bool m_bOverallFallbackPending;
	ref VDEP_SpawnAttemptBudget m_AttemptBudget;

	void ResetSearchProgress()
	{
		m_iInconclusiveAreaAttempts = 0;
		m_bOverallFallbackPending = false;
	}

	// Four inconclusive primary searches permit the explicitly configured
	// alternate route. They never become a false spatial-capacity verdict.
	bool ShouldTryOverallFallback(VDEP_SpawnResult primaryResult)
	{
		if (primaryResult.m_eFailure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED)
			m_iInconclusiveAreaAttempts = Math.Min(m_iInconclusiveAreaAttempts + 1, 4);
		else
			m_iInconclusiveAreaAttempts = 0;
		return primaryResult.m_eFailure == VDEP_ESpawnFailure.CAPACITY_EXHAUSTED
			|| m_iInconclusiveAreaAttempts >= 4;
	}
}

class VDEP_SpawnRetryPolicy
{
	static int DelayMs(int failureStreak, int baseDelay, int maximumDelay)
	{
		int delay = Math.Min(baseDelay, maximumDelay);
		for (int index = 1; index < failureStreak && delay < maximumDelay; index++)
			delay = Math.Min(delay * 2, maximumDelay);
		return delay;
	}
}

// Character scheduling is deliberately separate from generic work.
// One instance represents one named team, or the single shared teamless queue,
// within an arena session. Records remain in service-owned submission order.
class VDEP_SpawnPlayerQueue
{
	VDEP_ESpawnAffiliation m_eAffiliation =
		VDEP_ESpawnAffiliation.NAMED_TEAM;
	string m_sTeamKey;
	ref array<ref VDEP_SpawnRequestRecord> m_aRecords = {};

	bool Matches(VDEP_SpawnRequest request)
	{
		if (!request || !request.m_bPlayerSpawnRequest
			|| request.m_eAffiliation != m_eAffiliation)
		{
			return false;
		}
		if (m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS)
			return true;
		return request.m_sTeamKey == m_sTeamKey;
	}
}

class VDEP_SpawnSession
{
	string m_sArenaKey;
	int m_iSessionId;
	ref VDEP_SpawnArenaConfig m_ArenaConfig;
	bool m_bActive;
	string m_sLastFairnessKey;
	ref array<ref VDEP_SpawnPlayerQueue> m_aPlayerQueues = {};
	ref array<ref VDEP_SurfaceAvailabilityProbe> m_aSurfaceAvailabilityProbes = {};
	int m_iPlayerQueueCursor;
	float m_fOperationalCooldownUntilMs;
	float m_fOperationalCooldownSinceMs;
	int m_iOperationalFailureStreak;
	// Progress of the pass that tests each region's spawn spots once.
	bool m_bSpotPassPending;
	int m_iSpotPassBinding;
	int m_iSpotPassRegion;
}

class VDEP_SpawnBatchMemberPlan
{
	ref VDEP_SpawnRequestRecord m_Record;
	ref VDEP_SpawnParticipantSnapshot m_Participants;
	ref VDEP_EffectiveSpawnAreaQuery m_AreaQuery;
	ref VDEP_SpawnResult m_Result;
	IEntity m_CommittedEntity;
}

class VDEP_SpawnBatchPlan
{
	int m_iBatchId;
	ref array<ref VDEP_SpawnBatchMemberPlan> m_aMembers = {};
	string m_sPadKey;
	string m_sRegionKey;
	vector m_vDestinationAnchor;
	vector m_vFacingDirection = Vector(0, 0, 1);
}

class VDEP_SpawnBatchPlanningFailure
{
	ref VDEP_SpawnRequestRecord m_Record;
	VDEP_ESpawnFailure m_eFailure = VDEP_ESpawnFailure.NONE;
	VDEP_ESpawnParticipantOutcome m_eParticipantOutcome =
		VDEP_ESpawnParticipantOutcome.READY;
	string m_sDetail;
	bool m_bParticipantFailure;

	static VDEP_SpawnBatchPlanningFailure ForBudget(
		VDEP_SpawnRequestRecord record)
	{
		VDEP_SpawnBatchPlanningFailure planningFailure =
			new VDEP_SpawnBatchPlanningFailure();
		planningFailure.m_Record = record;
		planningFailure.m_eFailure = VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED;
		planningFailure.m_sDetail = "batch_planning_budget_exhausted";
		return planningFailure;
	}

	static VDEP_SpawnBatchPlanningFailure ForRoute(
		VDEP_SpawnRequestRecord record,
		VDEP_ESpawnFailure failure,
		string detail)
	{
		VDEP_SpawnBatchPlanningFailure planningFailure =
			new VDEP_SpawnBatchPlanningFailure();
		planningFailure.m_Record = record;
		planningFailure.m_eFailure = failure;
		planningFailure.m_sDetail = detail;
		return planningFailure;
	}

	static VDEP_SpawnBatchPlanningFailure ForParticipant(
		VDEP_SpawnRequestRecord record,
		VDEP_ESpawnParticipantOutcome outcome,
		string detail)
	{
		VDEP_SpawnBatchPlanningFailure planningFailure =
			new VDEP_SpawnBatchPlanningFailure();
		planningFailure.m_Record = record;
		planningFailure.m_bParticipantFailure = true;
		planningFailure.m_eParticipantOutcome = outcome;
		planningFailure.m_eFailure =
			VDEP_ESpawnFailure.PARTICIPANT_PROVIDER_FAILED;
		if (outcome == VDEP_ESpawnParticipantOutcome.CANCELLED)
			planningFailure.m_eFailure = VDEP_ESpawnFailure.CANCELLED;
		planningFailure.m_sDetail = detail;
		return planningFailure;
	}
}

class VDEP_SpawnTeamCooldown
{
	string m_sArenaKey;
	int m_iSessionId;
	string m_sFairnessKey;
	float m_fUntilMs;
	float m_fDeferredSinceMs;
	float m_fLastDiagnosticMs;
	int m_iFailureStreak;
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy", description: "Authoritative spawn service with round-robin character queues, generic fairness scheduling, frame pacing, and capacity backoff.")]
class VDEP_SpawnServiceComponentClass : SCR_BaseGameModeComponentClass
{
}

class VDEP_SpawnServiceComponent : SCR_BaseGameModeComponent
{
	// Fixed heuristic: leave the rest of a busy spawn frame to the engine.
	protected static const float FRAME_PACED_YIELD_AFTER_MS = 8;
	protected static const float MATERIALIZER_RETRY_LIMIT_MS = 60000;
	// Main-thread time a frame gives to testing regions' spawn spots.
	protected static const int SPAWN_SPOT_PASS_BUDGET_MS = 4;

	[Attribute("", UIWidgets.Object, "Arena configurations keyed by the consuming scenario's stable arena identity.", category: "VoroDeploy/Service")]
	protected ref array<ref VDEP_SpawnArenaConfig> m_aArenaConfigs;

	[Attribute("100", UIWidgets.EditBox, "Minimum interval between authoritative attempts in milliseconds.", "50 5000 10", category: "VoroDeploy/Service")]
	protected int m_iMinimumAttemptIntervalMs;

	[Attribute("500", UIWidgets.EditBox, "Whole-team cooldown after temporary spatial-capacity exhaustion.", "100 10000 100", category: "VoroDeploy/Service")]
	protected int m_iCapacityCooldownMs;

	[Attribute("2000", UIWidgets.EditBox, "Minimum session cooldown after an exhaustive NO_VALID_POSITION solver pass.", "100 30000 100", category: "VoroDeploy/Service")]
	protected int m_iNoValidPositionCooldownMs;

	[Attribute("30000", UIWidgets.EditBox, "Maximum session NO_VALID_POSITION cooldown after exponential backoff.", "1000 120000 1000", category: "VoroDeploy/Service")]
	protected int m_iNoValidPositionCooldownMaxMs;

	[Attribute("5000", UIWidgets.EditBox, "Interval between repeated capacity diagnostics for one session and fairness group.", "1000 60000 1000", category: "VoroDeploy/Service")]
	protected int m_iCapacityDiagnosticIntervalMs;

	[Attribute("500", UIWidgets.EditBox, "Retry delay after a participant provider or materializer reports a temporary condition.", "100 30000 100", category: "VoroDeploy/Service")]
	protected int m_iTransientRetryDelayMs;

	[Attribute("2000", UIWidgets.EditBox, "Retry delay while a runtime-provided play area is temporarily unavailable.", "1000 30000 100", category: "VoroDeploy/Service")]
	protected int m_iOperationalRetryDelayMs;

	[Attribute("24", UIWidgets.EditBox, "Maximum exact-position resolution attempts spent planning one batch in a single worker pass. Formation rotations and pad candidates beyond this budget defer the batch to a later pass instead of spiking one frame.", "4 256 1", category: "VoroDeploy/Service")]
	protected int m_iBatchPlanningResolutionBudget;

	[Attribute("1", UIWidgets.EditBox, "Maximum actors created by one atomic frame-paced transaction. One avoids multi-character creation spikes. Raise only after measuring the target server; this is a count, not a wall-clock guarantee.", "1 32 1", category: "VoroDeploy/Service")]
	protected int m_iMaximumFramePacedBatchSize;

	protected IEntity m_Owner;
	protected bool m_bAuthority;
	protected bool m_bRunning;
	protected bool m_bReady;
	protected string m_sInitializationFailure;
	protected bool m_bWorkerScheduled;
	protected bool m_bSpawnSpotPassScheduled;
	protected bool m_bProcessing;
	protected float m_fWorkerDueAtMs;
	protected int m_iInitializationAttempts;
	protected int m_iNextRequestId;
	protected int m_iNextOrder;
	protected int m_iNextBatchId;
	protected int m_iSessionCursor;
	protected float m_fLastAttemptAtMs = -100000;
	protected float m_fNextFramePacedAttemptAtMs;
	protected int m_iWorkerDeferredThroughFrame = -1;
	protected VDEP_SpawnGeometryComponent m_Geometry;
	protected ref VDEP_SpawnArenaAuthoringSource m_ArenaAuthoringSource;
	protected ref VDEP_TeamSpawnAreaRouter m_TeamSpawnAreaRouter;
	protected ref array<ref VDEP_SpawnSession> m_aSessions = {};
	protected ref array<ref VDEP_SpawnRequestRecord> m_aRequests = {};
	protected ref array<ref VDEP_SpawnAnchor> m_aAnchors = {};
	protected ref array<ref VDEP_SpawnTeamCooldown> m_aCooldowns = {};
	protected ref VDEP_SpawnRequestRecord m_PendingFramePacedMaterialization;
	protected ref VDEP_SpawnResult m_PendingFramePacedResult;
	// Shared across every prefix, pad, and rotation attempt of one ProcessBatch
	// pass; reset there. Bounds worst-case planning cost on arenas with many
	// pads, where per-request budgets alone do not cap the combined scan.
	protected int m_iBatchPlanningResolutionsRemaining;

	// Opt-in frame telemetry for live spawn performance validation. Enabled with
	// -vdepSpawnPerf so production servers do not pay for a permanent frame event.
	protected bool m_bPerformanceTelemetry;
	protected float m_fPerformanceWindowStartedAtMs;
	protected int m_iPerformanceFrameCount;
	protected float m_fPerformanceFrameTotalMs;
	protected float m_fPerformanceFrameMaximumMs;
	protected int m_iPerformanceFramesOverBudget;
	protected int m_iPerformanceFramesOver33Ms;
	protected int m_iPerformanceFramesOver50Ms;
	protected int m_iPerformanceFramesOver100Ms;
	protected int m_iPerformanceWorkerCount;
	protected float m_fPerformanceWorkerTotalMs;
	protected float m_fPerformanceWorkerMaximumMs;
	protected int m_iPerformanceMaterializationJobCount;
	protected float m_fPerformanceMaterializationJobTotalMs;
	protected float m_fPerformanceMaterializationJobMaximumMs;
	protected string m_sPerformanceArena;
	protected string m_sPerformancePhase;
	protected int m_iPerformanceMatchSequence;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		RplComponent replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_bAuthority = !replication || !replication.IsProxy();
		m_bPerformanceTelemetry = m_bAuthority
			&& System.IsCLIParam("vdepSpawnPerf");
		if (m_bPerformanceTelemetry)
		{
			SetEventMask(owner, EntityEvent.FRAME);
			ResetPerformanceWindow();
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (m_bPerformanceTelemetry)
			ClearEventMask(owner, EntityEvent.FRAME);
		m_bPerformanceTelemetry = false;
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bPerformanceTelemetry)
			return;

		float frameTimeMs = Math.Max(timeSlice, 0) * 1000;
		m_iPerformanceFrameCount++;
		m_fPerformanceFrameTotalMs += frameTimeMs;
		m_fPerformanceFrameMaximumMs = Math.Max(
			m_fPerformanceFrameMaximumMs,
			frameTimeMs
		);
		if (frameTimeMs > 16.667)
			m_iPerformanceFramesOverBudget++;
		if (frameTimeMs > 33.333)
			m_iPerformanceFramesOver33Ms++;
		if (frameTimeMs > 50)
			m_iPerformanceFramesOver50Ms++;
		if (frameTimeMs > 100)
			m_iPerformanceFramesOver100Ms++;

		if (System.GetTickCount() - m_fPerformanceWindowStartedAtMs >= 1000)
			LogPerformanceWindow("interval");
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!m_bAuthority)
			return;

		m_bRunning = true;
		TryInitialize();
	}

	override void OnGameEnd()
	{
		if (m_bAuthority)
		{
			if (m_bPerformanceTelemetry)
				LogPerformanceWindow("game_end");
			m_bRunning = false;
			m_bReady = false;
			m_bWorkerScheduled = false;
			m_bSpawnSpotPassScheduled = false;
			m_fWorkerDueAtMs = 0;
			m_iWorkerDeferredThroughFrame = -1;
			if (GetGame())
			{
				GetGame().GetCallqueue().Remove(TryInitialize);
				GetGame().GetCallqueue().Remove(ProcessOne);
				GetGame().GetCallqueue().Remove(ProcessSpawnSpotPass);
				GetGame().GetCallqueue().Remove(
					ProcessPendingFramePacedMaterialization
				);
			}
			m_PendingFramePacedMaterialization = null;
			m_PendingFramePacedResult = null;
			CancelAll(VDEP_ESpawnFailure.CANCELLED, "game_end");
			m_aSessions.Clear();
			m_aAnchors.Clear();
			m_aCooldowns.Clear();
		}
		super.OnGameEnd();
	}

	bool IsReady()
	{
		return m_bAuthority && m_bRunning && m_bReady
			&& m_Geometry && m_Geometry.IsStructuredServiceReady()
			&& m_TeamSpawnAreaRouter
			&& m_TeamSpawnAreaRouter.IsCompiled();
	}

	bool IsRequestWaitingForCapacity(int requestHandle)
	{
		VDEP_SpawnRequestRecord record = FindRequest(requestHandle);
		if (!record)
			return false;
		VDEP_SpawnRequest request = record.m_Request;
		VDEP_SpawnTeamCooldown cooldown = FindCooldown(request.m_sArenaKey,
			request.m_iSessionId, GetCooldownKey(request));
		return cooldown && cooldown.m_fDeferredSinceMs > 0;
	}

	// Explicit all-or-nothing placement uses the same admission, validation and
	// rollback as the queue, but cancels leftovers instead of retrying later.
	bool TrySpawnPlacementBatchNow(array<ref VDEP_SpawnRequest> requests, out string reason)
	{
		reason = "invalid_or_unavailable_batch";
		if (!IsReady() || m_bProcessing || m_PendingFramePacedMaterialization
			|| !requests || requests.IsEmpty() || requests.Count() > 128)
			return false;
		m_bProcessing = true;
		array<ref VDEP_SpawnRequestRecord> records = {};
		foreach (VDEP_SpawnRequest request : requests)
		{
			int handle;
			VDEP_ESpawnFailure failure;
			if (!request || !request.IsValid() || !request.m_PlacementProvider || !request.m_Materializer.SupportsBatchRollback(request)
				|| !Enqueue(request, handle, failure))
				break;
			records.Insert(FindRequest(handle));
		}
		bool committed;
		if (records.Count() == requests.Count())
		{
			PruneAnchors();
			VDEP_SpawnBatchPlan plan;
			VDEP_SpawnBatchPlanningFailure planningFailure;
			TryBuildPlacementPlan(records, plan, planningFailure);
			int found;
			if (plan)
				found = plan.m_aMembers.Count();
			reason = string.Format("batch_does_not_fit_found_%1_requested_%2", found, requests.Count());
			if (planningFailure)
				reason = planningFailure.m_sDetail;
			if (found == requests.Count())
			{
				MaterializeBatchPlan(plan, GetTimeMs());
				committed = true;
				foreach (VDEP_SpawnRequestRecord member : records)
					committed &= member.m_eState == VDEP_ESpawnRequestState.COMMITTED;
				reason = "batch_materialization_failed";
			}
		}
		m_bProcessing = false;
		if (committed)
		{
			reason = "";
			return true;
		}
		foreach (VDEP_SpawnRequestRecord pending : records)
			CancelRequest(pending.m_Request.m_iRequestId);
		return false;
	}

#ifdef WORKBENCH
	// Compile private copies for an editor dry run; do not open runtime sessions.
	VDEP_TeamSpawnAreaRouter CompilePlacementValidationRouter(VDEP_SpawnArenaAuthoringSource source, out string reason)
	{
		reason = "placement validation requires Edit mode";
		if (GetGame().InPlayMode()) return null;
		array<ref VDEP_SpawnArenaConfig> configs = {};
		if (m_aArenaConfigs)
		{
			foreach (VDEP_SpawnArenaConfig configured : m_aArenaConfigs)
			{
				Resource holder = BaseContainerTools.CreateContainerFromInstance(configured);
				VDEP_SpawnArenaConfig copy;
				if (holder && holder.IsValid())
					copy = VDEP_SpawnArenaConfig.Cast(BaseContainerTools.CreateInstanceFromContainer(holder.GetResource().ToBaseContainer()));
				if (!copy)
				{
					reason = "could not copy authored spawn arena settings";
					return null;
				}
				configs.Insert(copy);
			}
		}
		int arenaCount, bindingCount;
		if (!VDEP_TeamSpawnWorldAuthoring.Apply(GetOwner().GetWorld(), configs, source, arenaCount, bindingCount, reason))
			return null;
		VDEP_TeamSpawnAreaRouter router = new VDEP_TeamSpawnAreaRouter();
		reason = "spawn arena configuration rejected; see VDEP_TEAM_SPAWN_AREA";
		if (!router.Compile(configs)) return null;
		reason = "";
		return router;
	}
#endif

	bool BuildPlacementValidationQuery(VDEP_SpawnRequest request, VDEP_PlayArea overallArea,
		VDEP_TeamSpawnAreaRouter router, out VDEP_SpawnPlacementQuery query, out string reason)
	{
		query = null;
		reason = "invalid placement validation request";
		if (!router) router = m_TeamSpawnAreaRouter;
		if (!router || !request || !request.IsValid()) return false;
		VDEP_SpawnArenaConfig arena = router.FindArena(request.m_sArenaKey);
		if (!arena)
		{
			reason = "missing spawn arena " + request.m_sArenaKey;
			return false;
		}
		if (arena.m_OverallAreaOverride) overallArea = arena.m_OverallAreaOverride;
		query = new VDEP_SpawnPlacementQuery();
		query.m_Request = request;
		query.m_Geometry = VDEP_SpawnGeometryComponent.Cast(GetOwner().FindComponent(VDEP_SpawnGeometryComponent));
		query.m_Participants = new VDEP_SpawnParticipantSnapshot();
		VDEP_ESpawnFailure failure;
		bool acquired;
		reason = "";
		if (request.UsesExactPadConstraint())
		{
			array<ref VDEP_EffectiveSpawnPadQuery> pads;
			acquired = router.AcquireEligiblePads(arena, request.m_eAffiliation, request.m_sTeamKey, request.m_eTiming,
				request.m_sRequiredPadKey, overallArea, request.m_ActorProfile, pads, failure, request.m_bAIControlled, reason);
			if (acquired) query.m_Area = pads[0].m_AreaQuery;
		}
		else
			acquired = router.AcquireForAffiliationAtTiming(arena, request.m_eAffiliation, request.m_sTeamKey,
				request.m_eTiming, overallArea, request.m_ActorProfile, query.m_Area, failure, request.m_bAIControlled, false);
		if (!query.m_Geometry || !acquired)
		{
			if (reason.IsEmpty()) reason = "spawn area unavailable: " + typename.EnumToString(VDEP_ESpawnFailure, failure);
			return false;
		}
		reason = "";
		return true;
	}

	bool ValidateExactPad(string arenaKey, string team, string padKey, VDEP_SpawnActorProfile profile,
		VDEP_PlayArea overall, out string reason, VDEP_TeamSpawnAreaRouter router = null)
	{
		if (!router) router = m_TeamSpawnAreaRouter;
		VDEP_SpawnArenaConfig arena;
		if (router) arena = router.FindArena(arenaKey);
		if (!arena)
		{
			reason = "missing spawn arena " + arenaKey;
			return false;
		}
		if (arena.m_OverallAreaOverride) overall = arena.m_OverallAreaOverride;
		array<ref VDEP_EffectiveSpawnPadQuery> pads;
		VDEP_ESpawnFailure failure;
		if (router.AcquireEligiblePads(arena, VDEP_ESpawnAffiliation.NAMED_TEAM, team, VDEP_ESpawnTiming.STANDARD,
			padKey, overall, profile, pads, failure, false, reason))
			return true;
		if (reason.IsEmpty()) reason = typename.EnumToString(VDEP_ESpawnFailure, failure);
		return false;
	}

	// Route availability, independent of temporary occupancy and physical placement.
	// Uses the same session, controller filters and boundary clearance as dequeue.
	bool HasSpawnArea(VDEP_SpawnRequest request)
	{
		return GetSpawnAreaAvailability(request) == VDEP_ESpawnAreaAvailability.USABLE;
	}

	VDEP_ESpawnAreaAvailability GetSpawnAreaAvailability(VDEP_SpawnRequest request)
	{
		if (!IsReady() || !request || !request.IsValid()) return VDEP_ESpawnAreaAvailability.UNKNOWN;
		VDEP_SpawnSession scope = FindSession(request.m_sArenaKey, request.m_iSessionId);
		if (!scope || !scope.m_bActive) return VDEP_ESpawnAreaAvailability.UNKNOWN;
		VDEP_PlayArea overall = GetSessionOverallArea(scope);
		array<ref VDEP_EffectiveSpawnPadQuery> pads;
		VDEP_ESpawnFailure padFailure;
		if (m_TeamSpawnAreaRouter.AcquireEligiblePads(scope.m_ArenaConfig,
			request.m_eAffiliation, request.m_sTeamKey, request.m_eTiming,
			request.m_sRequiredPadKey, overall, request.m_ActorProfile, pads, padFailure, request.m_bAIControlled))
			return VDEP_ESpawnAreaAvailability.USABLE;
		if (request.UsesExactPadConstraint())
		{
			if (padFailure == VDEP_ESpawnFailure.REQUIRED_PAD_INVALID && scope.m_ArenaConfig)
			{
				VDEP_SpawnPadBinding pad = scope.m_ArenaConfig.FindPad(request.m_sRequiredPadKey);
				if (pad && pad.Allows(request.m_eAffiliation, request.m_sTeamKey)) return VDEP_ESpawnAreaAvailability.UNUSABLE;
			}
			return VDEP_ESpawnAreaAvailability.UNKNOWN;
		}
		VDEP_EffectiveSpawnAreaQuery query;
		VDEP_ESpawnFailure failure;
		if (!m_TeamSpawnAreaRouter.AcquireForAffiliationAtTiming(scope.m_ArenaConfig,
			request.m_eAffiliation, request.m_sTeamKey, request.m_eTiming,
			overall, request.m_ActorProfile, query, failure, request.m_bAIControlled, false))
		{
			if (padFailure == VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE
				&& (failure == VDEP_ESpawnFailure.NO_PLAYABLE_INTERIOR || failure == VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING))
				return VDEP_ESpawnAreaAvailability.UNUSABLE;
			return VDEP_ESpawnAreaAvailability.UNKNOWN;
		}
		// Bound regions already passed the router's intersection witness check.
		if (query.m_bTeamSpawnAreaApplied) return VDEP_ESpawnAreaAvailability.USABLE;
		vector interior;
		if (query.m_Area.FindNearestInterior(query.m_Area.GetCentre(),
			request.m_ActorProfile.GetBoundaryClearance(), interior)) return VDEP_ESpawnAreaAvailability.USABLE;
		if (padFailure == VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE) return VDEP_ESpawnAreaAvailability.UNUSABLE;
		return VDEP_ESpawnAreaAvailability.UNKNOWN;
	}

	// Ship objectives ask about usable deck geometry, independently of a full
	// queue or bodies occupying it. Normal spawning still enforces occupancy.
	VDEP_ESpawnAreaAvailability GetSurfaceAreaAvailability(VDEP_SpawnRequest request)
	{
		if (!IsReady() || m_bProcessing || !request || !request.IsValid())
			return VDEP_ESpawnAreaAvailability.UNKNOWN;
		VDEP_SpawnSession scope = FindSession(request.m_sArenaKey, request.m_iSessionId);
		if (!scope || !scope.m_bActive) return VDEP_ESpawnAreaAvailability.UNKNOWN;
		VDEP_EffectiveSpawnAreaQuery query;
		VDEP_ESpawnFailure failure;
		if (!m_TeamSpawnAreaRouter.AcquireForAffiliationAtTiming(scope.m_ArenaConfig,
			request.m_eAffiliation, request.m_sTeamKey, request.m_eTiming,
			GetSessionOverallArea(scope), request.m_ActorProfile, query, failure,
			request.m_bAIControlled, false))
		{
			if (failure == VDEP_ESpawnFailure.NO_PLAYABLE_INTERIOR) return VDEP_ESpawnAreaAvailability.UNUSABLE;
			return VDEP_ESpawnAreaAvailability.UNKNOWN;
		}
		VDEP_SurfaceAvailabilityProbe probe;
		foreach (VDEP_SurfaceAvailabilityProbe existing : scope.m_aSurfaceAvailabilityProbes)
			if (existing.Matches(request)) { probe = existing; break; }
		if (!probe)
		{
			probe = new VDEP_SurfaceAvailabilityProbe(request);
			scope.m_aSurfaceAvailabilityProbes.Insert(probe);
		}
		int frame = GetCurrentFrameNumber();
		if (probe.m_iLastFrame == frame) return probe.m_eLastState;
		probe.m_iLastFrame = frame;
		probe.m_eLastState = m_Geometry.GetSurfaceAreaAvailability(probe, query);
		return probe.m_eLastState;
	}

	// Lets scenario adapters validate that their semantic footprint and the
	// VoroDeploy-owned world-polygon override name the same authored entity.
	bool TryGetArenaOverallPolylineTargetName(
		string arenaKey,
		out string targetEntityName)
	{
		targetEntityName = "";
		if (!m_TeamSpawnAreaRouter || !m_TeamSpawnAreaRouter.IsCompiled())
			return false;

		VDEP_SpawnArenaConfig arena =
			m_TeamSpawnAreaRouter.FindArena(arenaKey);
		VDEP_PlayArea overallAreaOverride = null;
		if (arena)
			overallAreaOverride = arena.m_OverallAreaOverride;

		VDEP_PlayAreaPolylineEntity polygon = VDEP_PlayAreaPolylineEntity.Cast(
			overallAreaOverride
		);
		if (!polygon)
			return false;

		targetEntityName = polygon.GetTargetEntityName();
		return !targetEntityName.IsEmpty();
	}

	// Reference-based counterpart used by typed scenario hierarchies. This does
	// not resolve or compare entity names.
	bool TryGetArenaOverallPolylineTargetEntity(
		string arenaKey,
		out PolylineShapeEntity targetEntity)
	{
		targetEntity = null;
		if (!m_TeamSpawnAreaRouter || !m_TeamSpawnAreaRouter.IsCompiled())
			return false;

		VDEP_SpawnArenaConfig arena =
			m_TeamSpawnAreaRouter.FindArena(arenaKey);
		VDEP_PlayArea overallAreaOverride;
		if (arena)
			overallAreaOverride = arena.m_OverallAreaOverride;
		VDEP_PlayAreaPolylineEntity polygon = VDEP_PlayAreaPolylineEntity.Cast(
			overallAreaOverride
		);
		if (!polygon)
			return false;
		targetEntity = polygon.GetConfiguredTargetEntity();
		return targetEntity != null;
	}

	bool HasArena(string arenaKey)
	{
		return m_TeamSpawnAreaRouter && m_TeamSpawnAreaRouter.IsCompiled()
			&& m_TeamSpawnAreaRouter.FindArena(arenaKey);
	}

	// A captured replacement ship carries fresh pad entities with the same compiled
	// keys and access policy. Rebind only between sessions so queued work cannot move ships.
	bool RebindPadSources(string arenaKey, array<ref VDEP_SpawnPadBinding> bindings)
	{
		if (!m_bAuthority || !IsReady() || !bindings) return false;
		foreach (VDEP_SpawnSession session : m_aSessions)
			if (session.m_bActive && session.m_sArenaKey == arenaKey) return false;
		VDEP_SpawnArenaConfig arena = m_TeamSpawnAreaRouter.FindArena(arenaKey);
		if (!arena)
		{
			// Original arena props can retire before spawn-service discovery.
			arena = new VDEP_SpawnArenaConfig();
			arena.m_sArenaKey = arenaKey;
			arena.m_fOverallBoundaryBuffer = 3;
			arena.m_aPads = bindings;
			if (!m_TeamSpawnAreaRouter.RegisterPadArena(arena)) return false;
			m_aArenaConfigs.Insert(arena);
			return true;
		}
		if (!arena.m_aPads || arena.m_aPads.Count() != bindings.Count()) return false;
		array<string> keys = {};
		foreach (VDEP_SpawnPadBinding binding : bindings)
		{
			if (!binding || !binding.m_SourceEntity || keys.Contains(binding.m_sPadKey)
				|| !arena.FindPad(binding.m_sPadKey)) return false;
			keys.Insert(binding.m_sPadKey);
		}
		foreach (VDEP_SpawnPadBinding binding : bindings)
		{
			VDEP_SpawnPadBinding compiled = arena.FindPad(binding.m_sPadKey);
			compiled.m_SourceEntity = binding.m_SourceEntity;
			compiled.m_vSourceOffset = binding.m_vSourceOffset;
			compiled.m_iPadRevision++;
		}
		return true;
	}

	// Why initialization stopped for good, or empty while it can still succeed.
	string GetInitializationFailure()
	{
		return m_sInitializationFailure;
	}

	bool HasArenaAffiliationBinding(
		string arenaKey,
		VDEP_ESpawnAffiliation affiliation,
		string teamKey = "")
	{
		if (!m_TeamSpawnAreaRouter || !m_TeamSpawnAreaRouter.IsCompiled())
			return false;
		VDEP_SpawnArenaConfig arena =
			m_TeamSpawnAreaRouter.FindArena(arenaKey);
		return arena
			&& arena.FindBindingForAffiliation(affiliation, teamKey) != null;
	}

	bool OpenSession(
		string arenaKey,
		int sessionId,
		out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		if (!m_bAuthority)
		{
			failure = VDEP_ESpawnFailure.NOT_AUTHORITY;
			return false;
		}
		if (!IsReady())
		{
			failure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			return false;
		}
		if (arenaKey.IsEmpty() || sessionId <= 0)
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		VDEP_SpawnSession existing = FindSession(arenaKey, sessionId);
		if (existing && existing.m_bActive)
			return true;

		VDEP_SpawnArenaConfig arena =
			m_TeamSpawnAreaRouter.FindArena(arenaKey);
		if (!arena)
		{
			failure = VDEP_ESpawnFailure.SESSION_INACTIVE;
			PrintFormat(
				"VDEP_SPAWN event=session_open_failed arena=%1 session=%2 reason=arena_config_missing",
				arenaKey,
				sessionId,
				level: LogLevel.ERROR
			);
			return false;
		}

		VDEP_SpawnSession scope = new VDEP_SpawnSession();
		scope.m_sArenaKey = arenaKey;
		scope.m_iSessionId = sessionId;
		scope.m_ArenaConfig = arena;
		scope.m_bActive = true;
		m_aSessions.Insert(scope);
		PrintFormat(
			"VDEP_SPAWN event=session_opened arena=%1 session=%2 arenaRevision=%3 policy=%4",
			arenaKey,
			sessionId,
			arena.m_iRevision,
			typename.EnumToString(VDEP_ETeamSpawnAreaPolicy, arena.m_ePolicy),
			level: LogLevel.DEBUG
		);
		StartSpawnSpotPass(scope);
		return true;
	}

	// Tests every region's spawn spots once a session, a few milliseconds a
	// frame beside the spawn worker: VDEP_SpawnGeometryComponent.SampleSpawnSpots.
	// A search that arrives before its region is finished samples it live.
	protected void StartSpawnSpotPass(VDEP_SpawnSession scope)
	{
		array<ref VDEP_TeamSpawnAreaBinding> bindings =
			scope.m_ArenaConfig.m_aTeamBindings;
		if (!bindings)
			return;
		foreach (VDEP_TeamSpawnAreaBinding binding : bindings)
		{
			if (!binding || !binding.m_aRegions)
				continue;
			foreach (VDEP_TeamSpawnRegionBinding region : binding.m_aRegions)
			{
				if (!region)
					continue;
				region.m_aSpawnSpots = null;
				region.m_iSpawnSpotSamples = 0;
				region.m_bSpawnSpotsReady = false;
				scope.m_bSpotPassPending = true;
			}
		}
		if (scope.m_bSpotPassPending && !m_bSpawnSpotPassScheduled)
		{
			m_bSpawnSpotPassScheduled = true;
			GetGame().GetCallqueue().CallLater(ProcessSpawnSpotPass, 1, false);
		}
	}

	protected void ProcessSpawnSpotPass()
	{
		m_bSpawnSpotPassScheduled = false;
		if (!m_bRunning || !m_Geometry)
			return;
		int deadlineTick = System.GetTickCount() + SPAWN_SPOT_PASS_BUDGET_MS;
		foreach (VDEP_SpawnSession scope : m_aSessions)
		{
			if (!scope.m_bSpotPassPending || AdvanceSpawnSpotPass(scope, deadlineTick))
				continue;
			m_bSpawnSpotPassScheduled = true;
			GetGame().GetCallqueue().CallLater(ProcessSpawnSpotPass, 1, false);
			return;
		}
	}

	// Returns whether every region of the session is finished.
	protected bool AdvanceSpawnSpotPass(VDEP_SpawnSession scope, int deadlineTick)
	{
		array<ref VDEP_TeamSpawnAreaBinding> bindings =
			scope.m_ArenaConfig.m_aTeamBindings;
		while (bindings && scope.m_iSpotPassBinding < bindings.Count())
		{
			VDEP_TeamSpawnAreaBinding binding = bindings[scope.m_iSpotPassBinding];
			if (!binding || !binding.m_aRegions
				|| scope.m_iSpotPassRegion >= binding.m_aRegions.Count())
			{
				scope.m_iSpotPassBinding++;
				scope.m_iSpotPassRegion = 0;
				continue;
			}
			VDEP_TeamSpawnRegionBinding region =
				binding.m_aRegions[scope.m_iSpotPassRegion];
			if (region)
			{
				if (!m_Geometry.SampleSpawnSpots(region, deadlineTick))
					return false;
				if (region.m_bSpawnSpotsReady)
					LogRegionSpawnSpots(scope, binding, region);
			}
			scope.m_iSpotPassRegion++;
		}
		scope.m_bSpotPassPending = false;
		return true;
	}

	// One line a region: a region nobody can stand in would otherwise fail
	// every search without a word.
	protected void LogRegionSpawnSpots(
		VDEP_SpawnSession scope,
		VDEP_TeamSpawnAreaBinding binding,
		VDEP_TeamSpawnRegionBinding region)
	{
		LogLevel level = LogLevel.DEBUG;
		if (region.m_aSpawnSpots.IsEmpty())
			level = LogLevel.WARNING;
		PrintFormat(
			"VDEP_SPAWN event=region_spots arena=%1 session=%2 team=%3 region=%4 spots=%5 tried=%6",
			scope.m_sArenaKey,
			scope.m_iSessionId,
			binding.m_sTeamKey,
			region.m_sRegionKey,
			region.m_aSpawnSpots.Count(),
			region.m_iSpawnSpotSamples,
			level: level
		);
	}

	void CloseSession(string arenaKey, int sessionId)
	{
		VDEP_SpawnSession scope = FindSession(arenaKey, sessionId);
		if (scope)
			scope.m_bActive = false;
		CancelSessionRequests(arenaKey, sessionId);
		RemoveSessionAnchors(arenaKey, sessionId);
		RemoveSessionCooldowns(arenaKey, sessionId);
		if (scope)
			m_aSessions.RemoveItem(scope);

		// The cancellations above can leave worker callbacks armed for work
		// that no longer exists. A stray tick after close interleaves with the
		// next session's pacing and desynchronizes deterministic test runs
		// sharing this service, so quiesce the scheduler state here.
		VDEP_SpawnRequestRecord staged = m_PendingFramePacedMaterialization;
		if (staged && staged.m_Request
			&& staged.m_Request.m_sArenaKey == arenaKey
			&& staged.m_Request.m_iSessionId == sessionId)
		{
			if (GetGame())
			{
				GetGame().GetCallqueue().Remove(
					ProcessPendingFramePacedMaterialization
				);
			}
			ClearPendingFramePacedMaterialization();
		}
		if (m_aRequests.IsEmpty())
		{
			if (m_bWorkerScheduled && GetGame())
				GetGame().GetCallqueue().Remove(ProcessOne);
			m_bWorkerScheduled = false;
			m_fWorkerDueAtMs = 0;
		}
		else if (!m_PendingFramePacedMaterialization)
		{
			Wake();
		}

		PrintFormat(
			"VDEP_SPAWN event=session_closed arena=%1 session=%2",
			arenaKey,
			sessionId,
			level: LogLevel.DEBUG
		);
	}

	bool Enqueue(
		VDEP_SpawnRequest request,
		out int requestHandle,
		out VDEP_ESpawnFailure failure)
	{
		requestHandle = 0;
		failure = VDEP_ESpawnFailure.NONE;
		if (!m_bAuthority)
		{
			failure = VDEP_ESpawnFailure.NOT_AUTHORITY;
			return false;
		}
		if (!IsReady())
		{
			failure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			return false;
		}
		if (!request || !request.IsValid())
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}
		VDEP_SpawnRequest submitted = request.CreateSubmissionCopy();
		if (!submitted || !submitted.IsValid())
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		VDEP_SpawnSession scope = FindSession(
			submitted.m_sArenaKey,
			submitted.m_iSessionId
		);
		if (!scope || !scope.m_bActive)
		{
			failure = VDEP_ESpawnFailure.SESSION_INACTIVE;
			return false;
		}

		VDEP_SpawnRequestRecord duplicate = FindPendingByIdentity(
			submitted
		);
		if (duplicate)
		{
			failure = VDEP_ESpawnFailure.DUPLICATE_REQUEST;
			return false;
		}

		m_iNextRequestId++;
		if (m_iNextRequestId <= 0)
			m_iNextRequestId = 1;
		m_iNextOrder++;
		if (m_iNextOrder <= 0)
			m_iNextOrder = 1;
		submitted.m_iRequestId = m_iNextRequestId;

		VDEP_SpawnRequestRecord record = new VDEP_SpawnRequestRecord();
		record.m_Request = submitted;
		record.m_fSubmittedAtMs = GetTimeMs();
		record.m_fBatchEligibleAtMs = record.m_fSubmittedAtMs;
		VDEP_SpawnBatchPolicy batchPolicy = GetBatchPolicy(scope, submitted);
		if (batchPolicy && batchPolicy.m_bEnabled
			&& submitted.IsBatchCandidate())
		{
			record.m_fBatchEligibleAtMs +=
				Math.Max(batchPolicy.m_iRespawnDelayMs, 0);
		}
		record.m_fAttemptAfterMs = record.m_fBatchEligibleAtMs;
		record.m_iOrder = m_iNextOrder;
		m_aRequests.Insert(record);
		AddToPlayerQueue(scope, record);
		requestHandle = submitted.m_iRequestId;
		Notify(record, VDEP_ESpawnRequestState.QUEUED, null);
		Wake();
		return true;
	}

	// Explicitly replaces the payload of one pending request without changing
	// its handle, queue order, submission time, or service-owned attempt count.
	// If frame-paced materialization is already staged, its selected position is
	// discarded and the replacement is solved again.
	bool ReplacePending(
		int requestHandle,
		VDEP_SpawnRequest request,
		out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		if (!m_bAuthority)
		{
			failure = VDEP_ESpawnFailure.NOT_AUTHORITY;
			return false;
		}
		if (!IsReady())
		{
			failure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			return false;
		}
		// A worker pass is on the stack, so this call came from a provider or
		// materializer callback. Swapping a record's payload mid-attempt would
		// leave the worker holding the old request; refuse loudly instead.
		if (m_bProcessing)
		{
			failure = VDEP_ESpawnFailure.REENTRANT_MUTATION;
			PrintFormat(
				"VDEP_SPAWN event=replace_rejected reason=reentrant_mutation handle=%1",
				requestHandle,
				level: LogLevel.ERROR
			);
			return false;
		}

		VDEP_SpawnRequestRecord record = FindRequest(requestHandle);
		if (!record || !record.m_Request)
		{
			failure = VDEP_ESpawnFailure.REQUEST_NOT_FOUND;
			return false;
		}
		if (!request || !request.IsValid())
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		VDEP_SpawnRequest replacement = request.CreateSubmissionCopy();
		if (!replacement || !replacement.IsValid())
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}
		if (!replacement.HasSameIdentity(record.m_Request))
		{
			failure = VDEP_ESpawnFailure.REQUEST_IDENTITY_MISMATCH;
			return false;
		}
		// Player FIFO is based on the service-owned queue identity. Allowing a
		// replacement to change that identity would let an existing handle jump
		// between team queues, or stop blocking its original queue.
		if (replacement.m_bPlayerSpawnRequest
			!= record.m_Request.m_bPlayerSpawnRequest
			|| (replacement.m_bPlayerSpawnRequest
				&& !RequestsSharePlayerQueue(
					replacement,
					record.m_Request)))
		{
			failure = VDEP_ESpawnFailure.REQUEST_IDENTITY_MISMATCH;
			return false;
		}

		VDEP_SpawnSession scope = FindSession(
			replacement.m_sArenaKey,
			replacement.m_iSessionId
		);
		if (!scope || !scope.m_bActive)
		{
			failure = VDEP_ESpawnFailure.SESSION_INACTIVE;
			return false;
		}

		replacement.m_iRequestId = record.m_Request.m_iRequestId;
		replacement.m_iSelectionAttempt =
			record.m_Request.m_iSelectionAttempt;
		replacement.m_iStripSampleCursor = record.m_Request.m_iStripSampleCursor;
		record.m_Request = replacement;
		record.m_iPlacementFailureStreak = 0;
		record.m_iAutomaticPadCursor = 0;
		record.ResetSearchProgress();
		record.m_AttemptBudget = null;
		record.m_fBatchEligibleAtMs = record.m_fSubmittedAtMs;
		VDEP_SpawnBatchPolicy replacementBatchPolicy =
			GetBatchPolicy(scope, replacement);
		if (replacementBatchPolicy && replacementBatchPolicy.m_bEnabled
			&& replacement.IsBatchCandidate())
		{
			record.m_fBatchEligibleAtMs += Math.Max(
				replacementBatchPolicy.m_iRespawnDelayMs,
				0
			);
		}
		record.m_fAttemptAfterMs = Math.Max(
			record.m_fAttemptAfterMs,
			record.m_fBatchEligibleAtMs
		);
		if (record == m_PendingFramePacedMaterialization)
		{
			if (GetGame())
			{
				GetGame().GetCallqueue().Remove(
					ProcessPendingFramePacedMaterialization
				);
			}
			ClearPendingFramePacedMaterialization();
			record.m_eState = VDEP_ESpawnRequestState.QUEUED;
			record.m_fAttemptAfterMs = GetTimeMs();
		}
		Wake();
		return true;
	}

	void CancelRequest(int requestHandle)
	{
		VDEP_SpawnRequestRecord record = FindRequest(requestHandle);
		if (record)
			Finish(record, VDEP_ESpawnRequestState.CANCELLED,
				VDEP_SpawnResult.CreateFailure(
					record.m_Request,
					VDEP_ESpawnFailure.CANCELLED,
					"explicit_cancel"
				));
	}

	protected void CancelSessionRequests(string arenaKey, int sessionId)
	{
		// Finish notifies synchronously. An observer may cancel another request,
		// so iterate stable references and let Finish skip already removed work.
		array<ref VDEP_SpawnRequestRecord> requests = {};
		foreach (VDEP_SpawnRequestRecord pending : m_aRequests)
			requests.Insert(pending);
		for (int index = requests.Count() - 1; index >= 0; index--)
		{
			VDEP_SpawnRequestRecord record = requests[index];
			if (!record || !record.m_Request
				|| record.m_Request.m_sArenaKey != arenaKey
				|| record.m_Request.m_iSessionId != sessionId)
			{
				continue;
			}
			Finish(record, VDEP_ESpawnRequestState.CANCELLED,
				VDEP_SpawnResult.CreateFailure(
					record.m_Request,
					VDEP_ESpawnFailure.SESSION_INACTIVE,
					"session_closed"
				));
		}
	}

	bool IsRequestPending(int requestHandle)
	{
		return FindRequest(requestHandle) != null;
	}

	// A deferred player spawn may fail after VoroDeploy has committed but before
	// the engine assigns the entity. Release only the anchor created by that exact
	// request/entity pair; a stale generation must never remove another actor's
	// separation claim. Absence is success so cleanup remains idempotent.
	bool ReleaseCommittedAnchor(int requestHandle, IEntity expectedEntity)
	{
		if (!m_bAuthority || requestHandle <= 0 || !expectedEntity)
			return false;

		for (int index = m_aAnchors.Count() - 1; index >= 0; index--)
		{
			VDEP_SpawnAnchor anchor = m_aAnchors[index];
			if (!anchor || anchor.m_iRequestId != requestHandle)
				continue;
			if (!anchor.MatchesIdentity(requestHandle, expectedEntity))
			{
				PrintFormat(
					"VDEP_SPAWN event=anchor_release_rejected requestId=%1 expectedEntity=%2 actualEntity=%3 reason=identity_mismatch",
					requestHandle,
					expectedEntity,
					anchor.m_Entity,
					level: LogLevel.ERROR
				);
				return false;
			}

			m_aAnchors.Remove(index);
			PrintFormat(
				"VDEP_SPAWN event=anchor_released requestId=%1 entity=%2",
				requestHandle,
				expectedEntity,
				level: LogLevel.DEBUG
			);
			return true;
		}

		return true;
	}

	protected void Wake()
	{
		ScheduleWorker(0, HasPendingFramePacedRequest());
	}

	// Optional scenario bridge installed before service initialization.
	// With no bridge, VoroDeploy discovers its own arena configuration
	// components and has no dependency on another play-area addon.
	bool ConfigureArenaAuthoringSource(
		VDEP_SpawnArenaAuthoringSource authoringSource)
	{
		if (m_bReady)
			return false;

		m_ArenaAuthoringSource = authoringSource;
		return true;
	}

	// Each filtered team region must hold a valid spawn that passes its
	// filters. The sound map is baked, so start settles it.
	protected bool ValidateSoundMapFilters(BaseWorld world, out string failure)
	{
		foreach (VDEP_SpawnArenaConfig arena : m_aArenaConfigs)
		{
			if (!arena.m_aTeamBindings)
				continue;
			array<ref VDEP_PlayArea> exclusions = {};
			if (arena.m_aNoSpawnAreas)
			{
				foreach (VDEP_NoSpawnAreaBinding noSpawn : arena.m_aNoSpawnAreas)
				{
					if (noSpawn.m_eMode == VDEP_ENoSpawnAreaMode.BLOCK_ALL_SPAWNS)
						exclusions.Insert(noSpawn.m_Area);
				}
			}
			foreach (VDEP_TeamSpawnAreaBinding binding : arena.m_aTeamBindings)
			{
				foreach (VDEP_TeamSpawnRegionBinding region : binding.m_aRegions)
				{
					if (!VDEP_SoundMap.IsActive(region.m_fMinimumForest, region.m_fMinimumCity))
						continue;
					VDEP_ESoundMapCoverage coverage = m_Geometry.CheckSoundMapCoverage(world,
						region.m_Area, region.m_fMinimumForest, region.m_fMinimumCity, exclusions,
						region.m_bMatchAnySoundMapFilter);
					if (coverage == VDEP_ESoundMapCoverage.SPAWNABLE)
						continue;
					failure = "sound_map_filter_has_no_valid_spawn";
					if (coverage == VDEP_ESoundMapCoverage.NO_DATA)
						failure = "sound_map_filter_without_sound_map";
					failure += string.Format(" arena=%1 team=%2 region=%3",
						arena.m_sArenaKey, binding.m_sTeamKey, region.m_sRegionKey);
					return false;
				}
			}
		}
		return true;
	}

	protected void TryInitialize()
	{
		if (!m_bRunning || !m_bAuthority || m_bReady)
			return;

		if (!m_Geometry && m_Owner)
		{
			m_Geometry = VDEP_SpawnGeometryComponent.Cast(
				m_Owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		if (!m_Geometry || !m_Geometry.IsStructuredServiceReady())
		{
			m_iInitializationAttempts++;
			GetGame().GetCallqueue().CallLater(TryInitialize, 100, false);
			return;
		}

		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();
		if (!m_aArenaConfigs)
			m_aArenaConfigs = {};
		int authoredArenaCount;
		int authoredBindingCount;
		string authoringFailure;
		if (!VDEP_TeamSpawnWorldAuthoring.Apply(
			world,
			m_aArenaConfigs,
			m_ArenaAuthoringSource,
			authoredArenaCount,
			authoredBindingCount,
			authoringFailure))
		{
			PrintFormat(
				"VDEP_SPAWN event=service_not_ready reason=world_team_spawn_authoring detail=%1",
				authoringFailure,
				level: LogLevel.ERROR
			);
			m_sInitializationFailure = "world team spawn authoring: " + authoringFailure;
			return;
		}
		if (authoredArenaCount > 0)
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=world_hierarchy_compiled arenas=%1 bindings=%2",
				authoredArenaCount,
				authoredBindingCount,
				level: LogLevel.DEBUG
			);
		}

		m_TeamSpawnAreaRouter = new VDEP_TeamSpawnAreaRouter();
		if (!m_TeamSpawnAreaRouter.Compile(m_aArenaConfigs))
		{
			Print(
				"VDEP_SPAWN event=service_not_ready reason=team_spawn_area_configuration",
				LogLevel.ERROR
			);
			m_sInitializationFailure = "team spawn area configuration; see VDEP_TEAM_SPAWN_AREA config_rejected";
			return;
		}
		string filterFailure;
		if (!ValidateSoundMapFilters(world, filterFailure))
		{
			PrintFormat("VDEP_SPAWN event=misconfigured reason=%1", filterFailure, level: LogLevel.FATAL);
			GetGame().RequestClose();
			return;
		}
		m_bReady = true;
		PrintFormat(
			"VDEP_SPAWN event=service_ready arenas=%1 minimumAttemptIntervalMs=%2 capacityCooldownMs=%3 noValidPositionCooldownMs=%4 noValidPositionCooldownMaxMs=%5 initializationAttempts=%6",
			m_aArenaConfigs.Count(),
			GetMinimumAttemptIntervalMs(),
			GetCapacityCooldownMs(),
			GetNoValidPositionCooldownMs(),
			GetNoValidPositionCooldownMaxMs(),
			m_iInitializationAttempts,
			level: LogLevel.DEBUG
		);
	}

	protected void ScheduleWorker(
		int requestedDelayMs,
		bool bypassOrdinaryPacing = false)
	{
		if (!m_bRunning || !m_bReady || m_aRequests.IsEmpty()
			|| m_PendingFramePacedMaterialization || !GetGame())
		{
			return;
		}

		float now = GetTimeMs();
		float pacingDue = m_fLastAttemptAtMs + GetMinimumAttemptIntervalMs();
		int delay = Math.Max(requestedDelayMs, 0);
		if (!bypassOrdinaryPacing && pacingDue > now)
			delay = Math.Max(delay, (int)Math.Ceil(pacingDue - now));
		if (bypassOrdinaryPacing && m_fNextFramePacedAttemptAtMs > now)
		{
			delay = Math.Max(
				delay,
				(int)Math.Ceil(m_fNextFramePacedAttemptAtMs - now)
			);
		}
		float dueAt = now + delay;
		if (m_bWorkerScheduled)
		{
			// Newly submitted work may be eligible before a currently scheduled
			// retry. Pull the worker forward to the earlier due time.
			if (m_fWorkerDueAtMs > 0 && dueAt >= m_fWorkerDueAtMs)
				return;
			GetGame().GetCallqueue().Remove(ProcessOne);
		}

		m_bWorkerScheduled = true;
		m_fWorkerDueAtMs = dueAt;
		GetGame().GetCallqueue().CallLater(ProcessOne, delay, false);
	}

	protected void ProcessOne()
	{
		m_bWorkerScheduled = false;
		m_fWorkerDueAtMs = 0;
		if (!m_bRunning || !m_bReady || m_bProcessing
			|| m_PendingFramePacedMaterialization)
			return;

		// A submission or cancellation can wake this callback again in the same
		// frame. A queue delay alone must not bypass the expensive-spawn yield.
		int currentFrame = GetCurrentFrameNumber();
		if (m_iWorkerDeferredThroughFrame >= 0 && currentFrame >= 0
			&& currentFrame <= m_iWorkerDeferredThroughFrame)
		{
			ScheduleWorker(1, HasPendingFramePacedRequest());
			return;
		}
		m_iWorkerDeferredThroughFrame = -1;

		float workerStartedAtMs;
		if (m_bPerformanceTelemetry)
			workerStartedAtMs = GetProfileTimeMs();
		m_bProcessing = true;
		float now = GetTimeMs();
		VDEP_SpawnRequestRecord record = SelectNextEligible(now);
		// Frame-paced waves normally run inside a protected scenario phase, so
		// anchors committed earlier in the same wave remain current. Avoid an
		// O(n^2) series of component/life-state calls as that wave grows.
		if (!record || !record.m_Request
			|| record.m_Request.m_ePacing
				!= VDEP_ESpawnPacing.FRAME_PACED)
		{
			PruneAnchors();
		}
		bool processedFramePaced;
		if (record)
		{
			processedFramePaced = record.m_Request
				&& record.m_Request.m_ePacing
					== VDEP_ESpawnPacing.FRAME_PACED;
			if (record.m_Request && m_bPerformanceTelemetry)
			{
				m_sPerformanceArena = record.m_Request.m_sArenaKey;
				m_sPerformancePhase = record.m_Request.m_sPhaseLabel;
				m_iPerformanceMatchSequence =
					record.m_Request.m_iSessionId;
			}
			m_fLastAttemptAtMs = now;
			array<ref VDEP_SpawnRequestRecord> batchRecords = {};
			BuildReadyBatch(record, now, batchRecords);
			if (batchRecords.Count() > 1 || record.m_Request.m_PlacementProvider)
				ProcessBatch(batchRecords, now);
			else
				ProcessRecord(record, now);
			if (processedFramePaced)
				m_fNextFramePacedAttemptAtMs = GetTimeMs() + 1;
		}
		m_bProcessing = false;
		if (m_bPerformanceTelemetry)
		{
			float workerTimeMs = GetProfileTimeMs() - workerStartedAtMs;
			m_iPerformanceWorkerCount++;
			m_fPerformanceWorkerTotalMs += workerTimeMs;
			m_fPerformanceWorkerMaximumMs = Math.Max(
				m_fPerformanceWorkerMaximumMs,
				workerTimeMs
			);
			int requestId;
			if (record && record.m_Request)
				requestId = record.m_Request.m_iRequestId;
			PrintFormat(
				"VDEP_SPAWN_PERF event=worker frame=%1 durationMs=%2 requestId=%3",
				GetCurrentFrameNumber(), workerTimeMs, requestId,
				level: LogLevel.DEBUG
			);
		}
		if (m_PendingFramePacedMaterialization)
			return;

		if (!m_aRequests.IsEmpty())
		{
			ScheduleWorker(
				GetNextEligibilityDelayMs(GetTimeMs()),
				processedFramePaced || HasPendingFramePacedRequest()
			);
		}
	}

	// Test-only. Runs one synchronous worker tick without going through the
	// CallLater scheduler, so a test can drive selection deterministically.
	void ProcessOneForTests()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(ProcessOne);
		m_bWorkerScheduled = false;
		m_fWorkerDueAtMs = 0;
		ProcessOne();
	}

	// Test-only. Advances one request's fixed batch deadline without sleeping or
	// altering the production clock, so the integration suite can exercise FIFO
	// breakup deterministically.
	bool ExpireBatchWindowForTests(int requestHandle)
	{
		VDEP_SpawnRequestRecord record = FindRequest(requestHandle);
		if (!record || !record.m_Request)
			return false;
		VDEP_SpawnSession scope = FindSession(
			record.m_Request.m_sArenaKey,
			record.m_Request.m_iSessionId
		);
		VDEP_SpawnBatchPolicy policy = GetBatchPolicy(
			scope,
			record.m_Request
		);
		if (!policy || !policy.m_bEnabled
			|| !record.m_Request.IsBatchCandidate())
		{
			return false;
		}
		record.m_fBatchEligibleAtMs = GetTimeMs()
			- VDEP_SpawnBatchMath.GetMaximumEligibleQueueTimeMs(
				policy,
				record.m_Request
					.m_iMaximumEligibleQueueTimeOverrideMs
			) - 1;
		record.m_fAttemptAfterMs = Math.Min(
			record.m_fAttemptAfterMs,
			GetTimeMs()
		);
		return true;
	}

	// Test-only. Makes one compatible request temporarily unavailable so the
	// integration suite can prove that a later peer cannot skip it.
	bool DelayRequestForTests(int requestHandle, int delayMs)
	{
		VDEP_SpawnRequestRecord record = FindRequest(requestHandle);
		if (!record || !record.m_Request || delayMs < 0)
			return false;
		record.m_fAttemptAfterMs = GetTimeMs() + delayMs;
		return true;
	}

	protected void ProcessRecord(VDEP_SpawnRequestRecord record, float now)
	{
		if (!record || !record.m_Request)
			return;
		VDEP_SpawnRequest request = record.m_Request;
		record.m_AttemptBudget = new VDEP_SpawnAttemptBudget(request.m_iMaximumPhysicalValidations);
		if (request.UsesExactPadConstraint())
		{
			ProcessPadRecord(record, now);
			return;
		}
		float startedAtMs = GetProfileTimeMs();
		VDEP_SpawnSession scope = FindSession(request.m_sArenaKey, request.m_iSessionId);
		if (!scope || !scope.m_bActive)
		{
			Finish(record, VDEP_ESpawnRequestState.CANCELLED,
				VDEP_SpawnResult.CreateFailure(request, VDEP_ESpawnFailure.SESSION_INACTIVE,
					"session_inactive_at_dequeue"));
			return;
		}
		EndExpiredOperationalCooldown(scope, request, now);
		request.m_iSelectionAttempt = Math.Max(request.m_iSelectionAttempt + 1, 1);
		VDEP_SpawnAttemptBudget budget = record.m_AttemptBudget;
		VDEP_EffectiveSpawnAreaQuery areaQuery;
		VDEP_ESpawnFailure areaFailure;
		VDEP_PlayArea overallArea = GetSessionOverallArea(scope);
		float areaStarted = GetProfileTimeMs();
		bool hasArea = m_TeamSpawnAreaRouter.AcquireForAffiliationAtTiming(
			scope.m_ArenaConfig, request.m_eAffiliation, request.m_sTeamKey,
			request.m_eTiming, overallArea, request.m_ActorProfile,
			areaQuery, areaFailure, request.m_bAIControlled);
		budget.m_Diagnostics.m_fAreaQueryTimeMs += GetProfileTimeMs() - areaStarted;
		bool allowsOverallFallback = hasArea && areaQuery.m_bTeamSpawnAreaApplied
			&& areaQuery.m_eCapacityBehavior == VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM;
		if (!allowsOverallFallback)
			record.ResetSearchProgress();
		else if (record.m_iSearchBindingRevision != areaQuery.m_iBindingRevision)
		{
			record.ResetSearchProgress();
			record.m_iSearchBindingRevision = areaQuery.m_iBindingRevision;
		}

		// If a prior primary route spent all physical checks, give its configured
		// fallback the next attempt's budget. Reacquire the route and participants;
		// no stale candidate or occupancy verdict is carried across frames.
		bool fallbackFirst = allowsOverallFallback && record.m_bOverallFallbackPending;
		if (fallbackFirst)
		{
			record.ResetSearchProgress();
			if (!AcquireSoloOverallFallback(scope, record, areaQuery))
				return;
		}

		VDEP_SpawnResult padResult;
		VDEP_SpawnBatchPlanningFailure padFailure;
		if (!fallbackFirst)
		{
			// Reserve generated work. At a one-check limit, alternate routes so a
			// blocked pad cannot consume every future attempt. Pad-only arenas
			// always receive the entire budget.
			int padChecks = request.m_iMaximumPhysicalValidations;
			if (hasArea)
			{
				padChecks = (padChecks + 1) / 2;
				if (request.m_iMaximumPhysicalValidations == 1 && request.m_iSelectionAttempt % 2 == 0)
					padChecks = 0;
			}
			if (padChecks > 0)
				TryResolveBestAutomaticPad(scope, record, padChecks, padResult, padFailure);
			if (padFailure && padFailure.m_bParticipantFailure)
			{
				HandleBatchPlanningFailure(scope, padFailure, now);
				return;
			}
		}

		VDEP_SpawnResult result;
		bool resolved;
		if (hasArea)
		{
			bool searchedArea = budget.m_iPhysicalValidationsRemaining > 0;
			if (!ResolveSoloArea(scope, record, areaQuery, now, result, resolved))
				return;
			if (!fallbackFirst && allowsOverallFallback && searchedArea && !resolved
				&& record.ShouldTryOverallFallback(result))
			{
				if (budget.m_iPhysicalValidationsRemaining > 0)
				{
					record.ResetSearchProgress();
					if (!AcquireSoloOverallFallback(scope, record, areaQuery)
						|| !ResolveSoloArea(scope, record, areaQuery, now, result, resolved))
						return;
				}
				else
					record.m_bOverallFallbackPending = true;
			}
		}
		else if (!padResult)
		{
			if (padFailure)
				HandleBatchPlanningFailure(scope, padFailure, now);
			else if (areaFailure == VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID
				&& overallArea && overallArea.CanResolveAtRuntime())
			{
				DeferRequest(record, now + GetOperationalRetryDelayMs(),
					VDEP_SpawnResult.CreateFailure(request, areaFailure, "runtime_overall_area_unavailable"));
			}
			// A runtime overall area can cover every team region and later
			// uncover one, so the request waits for the next snapshot.
			else if (areaFailure == VDEP_ESpawnFailure.NO_PLAYABLE_INTERIOR
				&& overallArea && overallArea.CanResolveAtRuntime())
			{
				DeferRequest(record, now + GetOperationalRetryDelayMs(),
					VDEP_SpawnResult.CreateFailure(request, areaFailure, "team_spawn_regions_covered"));
			}
			else
			{
				Finish(record, VDEP_ESpawnRequestState.FAILED,
					VDEP_SpawnResult.CreateFailure(request, areaFailure, "team_spawn_area_acquire"));
			}
			return;
		}
		if (padResult && (!resolved || IsPadResultPreferred(padResult, result)))
		{
			result = padResult;
			resolved = true;
		}
		budget.m_Diagnostics.m_fPlacementTimeMs = GetProfileTimeMs() - startedAtMs;
		budget.ApplyTo(result);
		if (!resolved)
		{
			LogStructuredAttemptTelemetry(request, result, "selection_failed");
			if (result.m_eFailure == VDEP_ESpawnFailure.CAPACITY_EXHAUSTED)
				DeferTeamForCapacity(record, result, now);
			else if (result.m_eFailure == VDEP_ESpawnFailure.NO_VALID_POSITION
				|| result.m_eFailure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED)
				DeferSessionForNoValidPosition(scope, record, result, now);
			else
				Finish(record, VDEP_ESpawnRequestState.FAILED, result);
			return;
		}
		record.ResetSearchProgress();
		result.m_Diagnostics.m_iSelectionFrame = GetCurrentFrameNumber();
		if (request.m_ePacing == VDEP_ESpawnPacing.FRAME_PACED)
			StageFramePacedMaterialization(record, result);
		else
			MaterializeResolvedRecord(record, result, now);
	}

	protected bool AcquireSoloOverallFallback(VDEP_SpawnSession scope,
		VDEP_SpawnRequestRecord record, inout VDEP_EffectiveSpawnAreaQuery areaQuery)
	{
		VDEP_EffectiveSpawnAreaQuery fallback;
		VDEP_ESpawnFailure failure;
		float started = GetProfileTimeMs();
		bool acquired = m_TeamSpawnAreaRouter.AcquireOverallCapacityFallback(
			areaQuery, GetSessionOverallArea(scope), record.m_Request.m_ActorProfile,
			fallback, failure);
		record.m_AttemptBudget.m_Diagnostics.m_fAreaQueryTimeMs += GetProfileTimeMs() - started;
		if (!acquired)
		{
			Finish(record, VDEP_ESpawnRequestState.FAILED,
				VDEP_SpawnResult.CreateFailure(record.m_Request, failure, "overall_capacity_fallback_acquire"));
			return false;
		}
		areaQuery = fallback;
		return true;
	}

	// False means a participant callback terminated/deferred the request.
	// A normal spatial failure is returned through result/resolved.
	protected bool ResolveSoloArea(VDEP_SpawnSession scope, VDEP_SpawnRequestRecord record,
		VDEP_EffectiveSpawnAreaQuery areaQuery, float now,
		out VDEP_SpawnResult result, out bool resolved)
	{
		resolved = false;
		VDEP_SpawnRequest request = record.m_Request;
		VDEP_SpawnAttemptBudget budget = record.m_AttemptBudget;
		if (budget.m_iPhysicalValidationsRemaining <= 0)
		{
			result = VDEP_SpawnResult.CreateFailure(request,
				VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED, "selection_route_budget_exhausted");
			return true;
		}
		VDEP_SpawnParticipantSnapshot participants;
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnBatchPlanningFailure failure;
		if (!CollectSoloParticipants(scope, record, areaQuery, participants, anchors, failure))
		{
			HandleBatchPlanningFailure(scope, failure, now);
			return false;
		}
		float started = GetProfileTimeMs();
		resolved = m_Geometry.ResolveSpawnRequestNow(request, participants, areaQuery,
			anchors, result, null, 1, budget);
		budget.m_Diagnostics.m_fSolverTimeMs += GetProfileTimeMs() - started;
		return true;
	}

	protected bool CollectSoloParticipants(VDEP_SpawnSession scope, VDEP_SpawnRequestRecord record,
		VDEP_EffectiveSpawnAreaQuery areaQuery, out VDEP_SpawnParticipantSnapshot participants,
		array<ref VDEP_SpawnAnchor> anchors, out VDEP_SpawnBatchPlanningFailure failure)
	{
		float started = GetProfileTimeMs();
		VDEP_ESpawnParticipantOutcome outcome = record.m_Request.m_ParticipantProvider.Collect(
			record.m_Request, areaQuery.m_Area, participants);
		record.m_AttemptBudget.m_Diagnostics.m_fParticipantCollectionTimeMs += GetProfileTimeMs() - started;
		if (outcome != VDEP_ESpawnParticipantOutcome.READY || !participants)
		{
			if (outcome == VDEP_ESpawnParticipantOutcome.READY)
				outcome = VDEP_ESpawnParticipantOutcome.FATAL;
			failure = VDEP_SpawnBatchPlanningFailure.ForParticipant(record, outcome, "selection_participant_provider");
			return false;
		}
		participants.NormalizeForRequest(record.m_Request);
		started = GetProfileTimeMs();
		BuildAttemptAnchors(scope, participants, anchors);
		record.m_AttemptBudget.m_Diagnostics.m_fAnchorBuildTimeMs += GetProfileTimeMs() - started;
		return true;
	}

	// Exact pads and generated destinations compete within one attempt budget.
	protected bool TryResolveBestAutomaticPad(VDEP_SpawnSession scope,
		VDEP_SpawnRequestRecord record, int maximumChecks,
		out VDEP_SpawnResult bestResult, out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		bestResult = null;
		planningFailure = null;
		VDEP_SpawnRequest request = record.m_Request;
		VDEP_SpawnAttemptBudget budget = record.m_AttemptBudget;
		array<ref VDEP_EffectiveSpawnPadQuery> pads;
		VDEP_ESpawnFailure padFailure;
		float started = GetProfileTimeMs();
		bool acquired = m_TeamSpawnAreaRouter.AcquireEligiblePads(scope.m_ArenaConfig,
			request.m_eAffiliation, request.m_sTeamKey, request.m_eTiming, "",
			GetSessionOverallArea(scope), request.m_ActorProfile, pads, padFailure, request.m_bAIControlled);
		budget.m_Diagnostics.m_fAreaQueryTimeMs += GetProfileTimeMs() - started;
		if (!acquired)
		{
			if (padFailure != VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE)
				planningFailure = VDEP_SpawnBatchPlanningFailure.ForRoute(record, padFailure, "automatic_pad_candidates_unavailable");
			return false;
		}
		int stopAtRemaining = Math.Max(budget.m_iPhysicalValidationsRemaining - maximumChecks, 0);
		int limit = Math.Min(pads.Count(), maximumChecks * 4);
		int start = record.m_iAutomaticPadCursor % pads.Count();
		for (int offset = 0; offset < limit && budget.m_iPhysicalValidationsRemaining > stopAtRemaining; offset++)
		{
			record.m_iAutomaticPadCursor = (start + offset + 1) % pads.Count();
			VDEP_EffectiveSpawnPadQuery pad = pads[(start + offset) % pads.Count()];
			VDEP_SpawnParticipantSnapshot participants;
			array<ref VDEP_SpawnAnchor> anchors = {};
			if (!CollectSoloParticipants(scope, record, pad.m_AreaQuery, participants, anchors, planningFailure))
				return false;
			VDEP_SpawnResult padResult;
			started = GetProfileTimeMs();
			bool resolved = m_Geometry.ResolveExactSpawnPositionNow(request, participants,
				pad.m_AreaQuery, anchors, pad.m_vPosition, VDEP_ESpawnPositionSource.AUTHORED_PAD,
				pad.m_sPadKey, pad.m_vFacingDirection, padResult, budget, pad.m_Pad.CaptureSpawnSurface());
			budget.m_Diagnostics.m_fSolverTimeMs += GetProfileTimeMs() - started;
			if (!resolved)
				continue;
			if (!bestResult || IsPadResultPreferred(padResult, bestResult))
				bestResult = padResult;
			if (bestResult.m_eEnemySafety == VDEP_EEnemySafetyTier.PREFERRED)
				break;
		}
		return bestResult != null;
	}

	protected bool IsPadResultPreferred(
		VDEP_SpawnResult padResult,
		VDEP_SpawnResult otherResult)
	{
		if (!padResult)
			return false;
		if (!otherResult)
			return true;
		return padResult.m_eEnemySafety <= otherResult.m_eEnemySafety;
	}

	protected void ProcessPadRecord(
		VDEP_SpawnRequestRecord record,
		float now)
	{
		VDEP_SpawnRequest request = record.m_Request;
		VDEP_SpawnSession scope = FindSession(
			request.m_sArenaKey,
			request.m_iSessionId
		);
		if (!scope || !scope.m_bActive)
		{
			Finish(record, VDEP_ESpawnRequestState.CANCELLED,
				VDEP_SpawnResult.CreateFailure(
					request,
					VDEP_ESpawnFailure.SESSION_INACTIVE,
					"pad_session_inactive"));
			return;
		}

		array<ref VDEP_EffectiveSpawnPadQuery> pads;
		VDEP_ESpawnFailure padFailure;
		VDEP_PlayArea overallArea = GetSessionOverallArea(scope);
		if (!m_TeamSpawnAreaRouter.AcquireEligiblePads(
			scope.m_ArenaConfig,
			request.m_eAffiliation,
			request.m_sTeamKey,
			request.m_eTiming,
			request.m_sRequiredPadKey,
			overallArea,
			request.m_ActorProfile,
			pads,
			padFailure,
			request.m_bAIControlled))
		{
			string unavailableDetail = "exact_pad_constraint_unavailable";
			if (padFailure == VDEP_ESpawnFailure.REQUIRED_PAD_INVALID)
				unavailableDetail = "required_pad_invalid";
			VDEP_SpawnResult unavailable = VDEP_SpawnResult.CreateFailure(
				request,
				padFailure,
				unavailableDetail
			);
			if (padFailure == VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE)
			{
				DeferRequest(
					record,
					now + GetCapacityCooldownMs(),
					unavailable
				);
			}
			else if (padFailure == VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID
				&& overallArea && overallArea.CanResolveAtRuntime())
			{
				DeferRequest(
					record,
					now + GetOperationalRetryDelayMs(),
					unavailable
				);
			}
			else
			{
				Finish(record, VDEP_ESpawnRequestState.FAILED, unavailable);
			}
			return;
		}

		request.m_iSelectionAttempt = Math.Max(
			request.m_iSelectionAttempt + 1,
			1
		);
		VDEP_SpawnResult lastResult;
		VDEP_SpawnAttemptBudget budget = record.m_AttemptBudget;
		int start = (request.m_iSelectionAttempt - 1) % pads.Count();
		for (int padOffset = 0; padOffset < pads.Count(); padOffset++)
		{
			if (budget.m_iPhysicalValidationsRemaining <= 0)
				break;

			VDEP_EffectiveSpawnPadQuery pad =
				pads[(start + padOffset) % pads.Count()];
			VDEP_SpawnParticipantSnapshot participants;
			VDEP_ESpawnParticipantOutcome participantOutcome =
				request.m_ParticipantProvider.Collect(
					request,
					pad.m_AreaQuery.m_Area,
					participants
				);
			if (participantOutcome == VDEP_ESpawnParticipantOutcome.RETRY)
			{
				DeferRequest(record, now + GetTransientRetryDelayMs(),
					VDEP_SpawnResult.CreateFailure(
						request,
						VDEP_ESpawnFailure.PARTICIPANT_PROVIDER_FAILED,
						"pad_participant_retry"));
				return;
			}
			if (participantOutcome == VDEP_ESpawnParticipantOutcome.CANCELLED)
			{
				Finish(record, VDEP_ESpawnRequestState.CANCELLED,
					VDEP_SpawnResult.CreateFailure(
						request,
						VDEP_ESpawnFailure.CANCELLED,
						"pad_participant_cancelled"));
				return;
			}
			if (participantOutcome != VDEP_ESpawnParticipantOutcome.READY
				|| !participants)
			{
				VDEP_SpawnResult padParticipantFatal =
					VDEP_SpawnResult.CreateFailure(
						request,
						VDEP_ESpawnFailure.PARTICIPANT_PROVIDER_FAILED,
						"pad_participant_fatal"
					);
				padParticipantFatal.m_eFailureDisposition =
					VDEP_ESpawnFailureDisposition.TERMINAL;
				Finish(
					record,
					VDEP_ESpawnRequestState.FAILED,
					padParticipantFatal
				);
				return;
			}
			participants.NormalizeForRequest(request);
			array<ref VDEP_SpawnAnchor> attemptAnchors = {};
			BuildAttemptAnchors(scope, participants, attemptAnchors);

			VDEP_SpawnResult padResult;
			bool resolved = m_Geometry.ResolveExactSpawnPositionNow(
				request,
				participants,
				pad.m_AreaQuery,
				attemptAnchors,
				pad.m_vPosition,
				VDEP_ESpawnPositionSource.AUTHORED_PAD,
				pad.m_sPadKey,
				pad.m_vFacingDirection,
				padResult,
				budget,
				pad.m_Pad.CaptureSpawnSurface()
			);
			lastResult = padResult;
			if (!resolved)
			{
				continue;
			}

			budget.ApplyTo(lastResult);
			lastResult.m_Diagnostics.m_iSelectionFrame =
				GetCurrentFrameNumber();
			if (request.m_ePacing == VDEP_ESpawnPacing.FRAME_PACED)
				StageFramePacedMaterialization(record, lastResult);
			else
				MaterializeResolvedRecord(record, lastResult, now);
			return;
		}

		if (!lastResult)
		{
			lastResult = VDEP_SpawnResult.CreateFailure(
				request,
				VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE,
				"pad_candidates_exhausted"
			);
		}
		// The retry disposition is capacity, but the last pad's own verdict is
		// what an operator needs to see, so it stays in the detail token.
		lastResult.m_sDetail = string.Format(
			"pad_current_fit_unavailable:%1:%2",
			typename.EnumToString(
				VDEP_ESpawnFailure,
				lastResult.m_eFailure
			),
			lastResult.m_sDetail
		);
		lastResult.m_eFailure = VDEP_ESpawnFailure.CAPACITY_EXHAUSTED;
		lastResult.m_eFailureDisposition =
			VDEP_ESpawnFailureDisposition.RETRYABLE;
		DeferTeamForCapacity(record, lastResult, now);
	}

	protected void BuildReadyBatch(
		VDEP_SpawnRequestRecord leader,
		float now,
		notnull array<ref VDEP_SpawnRequestRecord> records)
	{
		records.Clear();
		if (!leader || !leader.m_Request)
			return;
		records.Insert(leader);
		VDEP_SpawnSession scope = FindSession(
			leader.m_Request.m_sArenaKey,
			leader.m_Request.m_iSessionId
		);
		VDEP_SpawnBatchPolicy policy = GetBatchPolicy(scope, leader.m_Request);
		if (!policy || !policy.m_bEnabled || !leader.m_Request.IsBatchCandidate()
			|| policy.m_iMaximumBatchSize <= 1)
		{
			return;
		}

		VDEP_SpawnPlayerQueue playerQueue = FindPlayerQueueForRecord(leader);
		int playerQueueIndex;
		int lastOrder = leader.m_iOrder;
		while (records.Count() < policy.m_iMaximumBatchSize)
		{
			VDEP_SpawnRequestRecord next = FindNextBatchSequenceRecord(
				leader.m_Request,
				lastOrder,
				playerQueue,
				playerQueueIndex
			);
			if (!next || !VDEP_SpawnBatchMath.AreRequestsCompatible(
				leader.m_Request,
				next.m_Request))
			{
				break;
			}
			// A character batch is always a FIFO queue prefix. A temporarily
			// delayed character is a barrier; unrelated generic work is ignored here.
			if (next.m_fAttemptAfterMs > now
				|| next.m_fBatchEligibleAtMs > now)
			{
				break;
			}
			records.Insert(next);
			lastOrder = next.m_iOrder;
		}
	}

	protected void ProcessBatch(
		array<ref VDEP_SpawnRequestRecord> readyRecords,
		float now)
	{
		if (!readyRecords || readyRecords.IsEmpty()
			|| !readyRecords[0] || !readyRecords[0].m_Request)
		{
			return;
		}
		foreach (VDEP_SpawnRequestRecord readyRecord : readyRecords)
			readyRecord.m_AttemptBudget = null;
		VDEP_SpawnRequestRecord leader = readyRecords[0];
		VDEP_SpawnSession scope = FindSession(
			leader.m_Request.m_sArenaKey,
			leader.m_Request.m_iSessionId
		);
		if (leader.m_Request.m_PlacementProvider)
		{
			VDEP_SpawnBatchPlan placementPlan;
			VDEP_SpawnBatchPlanningFailure placementFailure;
			if (TryBuildPlacementPlan(readyRecords, placementPlan, placementFailure))
				MaterializeBatchPlan(placementPlan, now);
			else if (placementFailure)
				HandleBatchPlanningFailure(scope, placementFailure, now);
			else
				DeferTeamForCapacity(leader, VDEP_SpawnResult.CreateFailure(leader.m_Request,
					VDEP_ESpawnFailure.CAPACITY_EXHAUSTED, "placement_area_full"), now);
			return;
		}
		VDEP_SpawnBatchPolicy policy = GetBatchPolicy(scope, leader.m_Request);
		if (!scope || !policy)
		{
			ProcessRecord(leader, now);
			return;
		}

		m_iBatchPlanningResolutionsRemaining = Math.Max(
			m_iBatchPlanningResolutionBudget,
			readyRecords.Count()
		);
		VDEP_SpawnBatchPlan plan;
		VDEP_SpawnBatchPlan alternativePlan;
		VDEP_SpawnBatchPlanningFailure planningFailure;
		VDEP_SpawnRequest leaderRequest = leader.m_Request;
		bool designatedRoundStartPad =
			leaderRequest.m_eDestinationPolicy
				== VDEP_ESpawnDestinationPolicy.AUTOMATIC
			&& leaderRequest.m_eTiming == VDEP_ESpawnTiming.ROUND_START
			&& scope.m_ArenaConfig.FindDesignatedRoundStartPad(
				leaderRequest.m_eAffiliation,
				leaderRequest.m_sTeamKey
			) != null;

		if (designatedRoundStartPad)
		{
			VDEP_SpawnBatchPlan padPlan;
			VDEP_SpawnBatchPlan zonePlan;
			VDEP_SpawnBatchPlanningFailure padFailure;
			VDEP_SpawnBatchPlanningFailure zoneFailure;
			bool hasPadPlan = TryBuildLargestBatchPrefix(
				scope,
				readyRecords,
				true,
				false,
				padPlan,
				padFailure
			);
			// A blocked pad consumes the whole pass budget on rejected pad
			// candidates. The zone route is the overflow guarantee, so it gets
			// its own budget; sharing one leaves the batch deferring forever
			// while the pad stays blocked. Worst-case pass cost is bounded at
			// two budgets.
			m_iBatchPlanningResolutionsRemaining = Math.Max(
				m_iBatchPlanningResolutionBudget,
				readyRecords.Count()
			);
			bool hasZonePlan = TryBuildLargestBatchPrefix(
				scope,
				readyRecords,
				false,
				true,
				zonePlan,
				zoneFailure
			);
			if (hasPadPlan && (!hasZonePlan
				|| IsPadBatchPlanPreferred(padPlan, zonePlan)))
			{
				plan = padPlan;
				alternativePlan = zonePlan;
			}
			else if (hasZonePlan)
			{
				plan = zonePlan;
				alternativePlan = padPlan;
			}
			else if (zoneFailure)
			{
				planningFailure = zoneFailure;
			}
			else if (padFailure
				&& padFailure.m_eFailure
					!= VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE)
			{
				planningFailure = padFailure;
			}
		}
		else
		{
			TryBuildLargestBatchPrefix(
				scope,
				readyRecords,
				true,
				true,
				plan,
				planningFailure
			);
		}

		if (plan)
		{
			VDEP_SpawnBatchPlanningFailure revalidationFailure;
			if (RevalidateBatchPlan(scope, plan, revalidationFailure))
			{
				MaterializeBatchPlan(plan, now);
				return;
			}
			planningFailure = revalidationFailure;
			if (alternativePlan)
			{
				revalidationFailure = null;
				if (RevalidateBatchPlan(
					scope,
					alternativePlan,
					revalidationFailure))
				{
					MaterializeBatchPlan(alternativePlan, now);
					return;
				}
				if (revalidationFailure)
					planningFailure = revalidationFailure;
			}
		}
		if (planningFailure)
		{
			HandleBatchPlanningFailure(scope, planningFailure, now);
			return;
		}

		VDEP_SpawnResult capacity = VDEP_SpawnResult.CreateFailure(
			leader.m_Request,
			VDEP_ESpawnFailure.CAPACITY_EXHAUSTED,
			"batch_complete_plan_unavailable"
		);
		DeferTeamForCapacity(leader, capacity, now);
	}

	// Admission has already waited for a full batch, a FIFO compatibility
	// boundary, or the head's fixed deadline. Find the largest safe FIFO prefix
	// for the requested destination set; the head may still spawn alone.
	protected bool TryBuildLargestBatchPrefix(
		VDEP_SpawnSession scope,
		array<ref VDEP_SpawnRequestRecord> readyRecords,
		bool allowPads,
		bool allowGeneratedArea,
		out VDEP_SpawnBatchPlan plan,
		out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		plan = null;
		planningFailure = null;
		if (!readyRecords || readyRecords.IsEmpty())
			return false;
		VDEP_SpawnRequestRecord leader = readyRecords[0];
		for (int prefix = readyRecords.Count(); prefix >= 1; prefix--)
		{
			array<ref VDEP_SpawnRequestRecord> prefixRecords = {};
			for (int index = 0; index < prefix; index++)
				prefixRecords.Insert(readyRecords[index]);
			VDEP_SpawnBatchPlanningFailure prefixFailure;
			if (TryBuildBatchPlan(
				scope,
				prefixRecords,
				allowPads,
				allowGeneratedArea,
				plan,
				prefixFailure))
			{
				return true;
			}
			if (prefixFailure)
				planningFailure = prefixFailure;
			// A route failure or leader-provider failure applies to every smaller
			// prefix. A later member failure permits a shorter FIFO prefix.
			if (prefixFailure
				&& (!prefixFailure.m_bParticipantFailure
					|| prefixFailure.m_Record == leader))
			{
				return false;
			}
		}
		return false;
	}

	protected bool TryBuildBatchPlan(
		VDEP_SpawnSession scope,
		array<ref VDEP_SpawnRequestRecord> records,
		bool allowPads,
		bool allowGeneratedArea,
		out VDEP_SpawnBatchPlan plan,
		out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		plan = null;
		planningFailure = null;
		if (!scope || !records || records.IsEmpty())
			return false;
		VDEP_SpawnRequest leader = records[0].m_Request;
		VDEP_SpawnBatchPolicy policy = scope.m_ArenaConfig.m_BatchPolicy;
		array<ref VDEP_SpawnActorProfile> profiles = {};
		foreach (VDEP_SpawnRequestRecord profileRecord : records)
			profiles.Insert(profileRecord.m_Request.m_ActorProfile);
		float minimumSpacing = VDEP_SpawnBatchMath.GetEffectiveMinimumSpacing(
			policy,
			profiles
		);
		leader.m_iSelectionAttempt++;

		if (leader.UsesExactPadConstraint())
		{
			return TryBuildBestPadBatchPlan(
				scope,
				records,
				leader.m_sRequiredPadKey,
				minimumSpacing,
				policy.m_fMaximumMemberDistance,
				plan,
				planningFailure
			);
		}

		VDEP_SpawnBatchPlan padPlan;
		VDEP_SpawnBatchPlan areaPlan;
		VDEP_SpawnBatchPlanningFailure padFailure;
		VDEP_SpawnBatchPlanningFailure areaFailure;
		bool hasPadPlan;
		bool hasAreaPlan;
		if (allowPads)
		{
			hasPadPlan = TryBuildBestPadBatchPlan(
				scope,
				records,
				"",
				minimumSpacing,
				policy.m_fMaximumMemberDistance,
				padPlan,
				padFailure
			);
		}
		if (allowGeneratedArea)
		{
			hasAreaPlan = TryBuildGeneratedBatchPlan(
				scope,
				records,
				minimumSpacing,
				policy.m_fMaximumMemberDistance,
				areaPlan,
				areaFailure
			);
		}
		if (hasPadPlan && (!hasAreaPlan
			|| IsPadBatchPlanPreferred(padPlan, areaPlan)))
		{
			plan = padPlan;
			return true;
		}
		if (hasAreaPlan)
		{
			plan = areaPlan;
			return true;
		}
		if (areaFailure)
			planningFailure = areaFailure;
		else if (!allowGeneratedArea)
			planningFailure = padFailure;
		return false;
	}

	protected bool TryBuildBestPadBatchPlan(
		VDEP_SpawnSession scope,
		array<ref VDEP_SpawnRequestRecord> records,
		string requiredPadKey,
		float minimumSpacing,
		float maximumSpacing,
		out VDEP_SpawnBatchPlan plan,
		out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		plan = null;
		planningFailure = null;
		VDEP_SpawnRequest leader = records[0].m_Request;
		if (records.Count() > scope.m_ArenaConfig.m_BatchPolicy.m_iMaximumBatchSize)
			return false;
		array<ref VDEP_EffectiveSpawnPadQuery> pads;
		VDEP_ESpawnFailure padFailure;
		if (!m_TeamSpawnAreaRouter.AcquireEligiblePads(
			scope.m_ArenaConfig,
			leader.m_eAffiliation,
			leader.m_sTeamKey,
			leader.m_eTiming,
			requiredPadKey,
			GetSessionOverallArea(scope),
			leader.m_ActorProfile,
			pads,
			padFailure,
			leader.m_bAIControlled))
		{
			planningFailure = VDEP_SpawnBatchPlanningFailure.ForRoute(
				records[0],
				padFailure,
				"batch_pad_candidates_unavailable"
			);
			return false;
		}

		int start = (leader.m_iSelectionAttempt - 1) % pads.Count();
		for (int padOffset = 0; padOffset < pads.Count(); padOffset++)
		{
			VDEP_EffectiveSpawnPadQuery pad =
				pads[(start + padOffset) % pads.Count()];
			VDEP_SpawnBatchPlan candidatePlan;
			VDEP_SpawnBatchPlanningFailure candidateFailure;
			if (TryBuildBatchAtDestination(
				scope,
				records,
				pad.m_AreaQuery,
				pad.m_vPosition,
				pad.m_vFacingDirection,
				VDEP_ESpawnPositionSource.AUTHORED_PAD,
				pad.m_sPadKey,
				minimumSpacing,
				maximumSpacing,
				candidatePlan,
				candidateFailure))
			{
				if (!plan || IsPadBatchPlanPreferred(candidatePlan, plan))
					plan = candidatePlan;
				if (GetBatchPlanEnemySafety(plan)
					== VDEP_EEnemySafetyTier.PREFERRED)
				{
					break;
				}
			}
			else if (candidateFailure)
			{
				planningFailure = candidateFailure;
				return false;
			}
		}
		return plan != null;
	}

	protected bool TryBuildGeneratedBatchPlan(
		VDEP_SpawnSession scope,
		array<ref VDEP_SpawnRequestRecord> records,
		float minimumSpacing,
		float maximumSpacing,
		out VDEP_SpawnBatchPlan plan,
		out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		plan = null;
		planningFailure = null;
		if (m_iBatchPlanningResolutionsRemaining <= 0)
		{
			planningFailure = VDEP_SpawnBatchPlanningFailure.ForBudget(
				records[0]
			);
			return false;
		}
		VDEP_SpawnRequest leader = records[0].m_Request;
		VDEP_EffectiveSpawnAreaQuery areaQuery;
		VDEP_ESpawnFailure areaFailure;
		if (!AcquireAreaForRequest(scope, leader, areaQuery, areaFailure))
		{
			planningFailure = VDEP_SpawnBatchPlanningFailure.ForRoute(
				records[0],
				areaFailure,
				"batch_area_unavailable"
			);
			return false;
		}
		VDEP_SpawnParticipantSnapshot anchorParticipants;
		VDEP_ESpawnParticipantOutcome anchorParticipantOutcome =
			leader.m_ParticipantProvider.Collect(
			leader,
			areaQuery.m_Area,
			anchorParticipants
		);
		if (anchorParticipantOutcome != VDEP_ESpawnParticipantOutcome.READY
			|| !anchorParticipants)
		{
			if (anchorParticipantOutcome == VDEP_ESpawnParticipantOutcome.READY)
				anchorParticipantOutcome = VDEP_ESpawnParticipantOutcome.FATAL;
			planningFailure =
				VDEP_SpawnBatchPlanningFailure.ForParticipant(
					records[0],
					anchorParticipantOutcome,
					"batch_anchor_participant_provider"
				);
			return false;
		}
		anchorParticipants.NormalizeForRequest(leader);
		array<ref VDEP_SpawnAnchor> anchors = {};
		BuildAttemptAnchors(scope, anchorParticipants, anchors);
		VDEP_SpawnResult anchorResult;
		if (!m_Geometry.ResolveSpawnRequestNow(
			leader,
			anchorParticipants,
			areaQuery,
			anchors,
			anchorResult,
			scope.m_ArenaConfig.m_BatchPolicy,
			records.Count()))
		{
			return false;
		}
		VDEP_EffectiveSpawnRegionQuery selectedRegion =
			areaQuery.FindRegion(anchorResult.m_sTeamSpawnRegionKey);
		if (selectedRegion)
		{
			areaQuery.RestrictToRegion(selectedRegion.m_sRegionKey);
			if (leader.m_bPlayerSpawnRequest && selectedRegion.m_InfantryBatchPolicy)
			{
				VDEP_SpawnBatchPolicy regionPolicy = selectedRegion.m_InfantryBatchPolicy;
				if (records.Count() > regionPolicy.m_iMaximumBatchSize)
					return false;
				minimumSpacing = VDEP_SpawnBatchMath.GetProfileMinimumSpacing(
					regionPolicy.m_fMinimumMemberDistance, leader.m_ActorProfile);
				maximumSpacing = regionPolicy.m_fMaximumMemberDistance;
			}
		}
		else if (records.Count() > scope.m_ArenaConfig.m_BatchPolicy.m_iMaximumBatchSize)
		{
			return false;
		}
		if (!TryBuildBatchAtDestination(
			scope,
			records,
			areaQuery,
			anchorResult.m_vPosition,
			anchorResult.m_vFacingDirection,
			VDEP_ESpawnPositionSource.GENERATED,
			"",
			minimumSpacing,
			maximumSpacing,
			plan,
			planningFailure
		))
			return false;
		plan.m_sRegionKey = anchorResult.m_sTeamSpawnRegionKey;
		return true;
	}

	protected VDEP_EEnemySafetyTier GetBatchPlanEnemySafety(
		VDEP_SpawnBatchPlan plan)
	{
		VDEP_EEnemySafetyTier worst = VDEP_EEnemySafetyTier.PREFERRED;
		if (!plan)
			return VDEP_EEnemySafetyTier.BEST_AVAILABLE;
		foreach (VDEP_SpawnBatchMemberPlan member : plan.m_aMembers)
		{
			if (member && member.m_Result
				&& member.m_Result.m_eEnemySafety > worst)
			{
				worst = member.m_Result.m_eEnemySafety;
			}
		}
		return worst;
	}

	protected bool IsPadBatchPlanPreferred(
		VDEP_SpawnBatchPlan padPlan,
		VDEP_SpawnBatchPlan otherPlan)
	{
		if (!padPlan)
			return false;
		if (!otherPlan)
			return true;
		return GetBatchPlanEnemySafety(padPlan)
			<= GetBatchPlanEnemySafety(otherPlan);
	}

	protected bool TryBuildBatchAtDestination(
		VDEP_SpawnSession scope,
		array<ref VDEP_SpawnRequestRecord> records,
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		vector destinationAnchor,
		vector facingDirection,
		VDEP_ESpawnPositionSource positionSource,
		string padKey,
		float minimumSpacing,
		float maximumSpacing,
		out VDEP_SpawnBatchPlan plan,
		out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		plan = null;
		planningFailure = null;
		if (m_iBatchPlanningResolutionsRemaining <= 0)
		{
			planningFailure = VDEP_SpawnBatchPlanningFailure.ForBudget(
				records[0]
			);
			return false;
		}
		array<ref VDEP_SpawnParticipantSnapshot> snapshots = {};
		foreach (VDEP_SpawnRequestRecord record : records)
		{
			VDEP_SpawnParticipantSnapshot snapshot;
			VDEP_ESpawnParticipantOutcome participantOutcome =
				record.m_Request.m_ParticipantProvider.Collect(
				record.m_Request,
				areaQuery.m_Area,
				snapshot
			);
			if (participantOutcome != VDEP_ESpawnParticipantOutcome.READY
				|| !snapshot)
			{
				if (participantOutcome == VDEP_ESpawnParticipantOutcome.READY)
					participantOutcome = VDEP_ESpawnParticipantOutcome.FATAL;
				planningFailure =
					VDEP_SpawnBatchPlanningFailure.ForParticipant(
						record,
						participantOutcome,
						"batch_member_participant_provider"
					);
				return false;
			}
			snapshot.NormalizeForRequest(record.m_Request);
			snapshots.Insert(snapshot);
		}

		int rotationCount = GetBatchFormationAttemptCount(records.Count());
		for (int rotationAttempt = 0; rotationAttempt < rotationCount; rotationAttempt++)
		{
			OnBatchFormationAttempt(records.Count(), rotationAttempt);
			array<vector> positions;
			float ringRadius;
			if (!VDEP_SpawnBatchMath.BuildRingFormationAtRotation(
				destinationAnchor,
				facingDirection,
				records.Count(),
				minimumSpacing,
				maximumSpacing,
				GetBatchFormationRotation(records.Count(), rotationAttempt),
				positions,
				ringRadius))
			{
				return false;
			}
			float maximumBoundaryClearance;
			foreach (VDEP_SpawnRequestRecord boundaryRecord : records)
			{
				maximumBoundaryClearance = Math.Max(
					maximumBoundaryClearance,
					boundaryRecord.m_Request.m_ActorProfile
						.GetBoundaryClearance()
				);
			}
			if (!areaQuery.m_Area.Contains(destinationAnchor)
				|| areaQuery.m_Area.DistanceToEdge(destinationAnchor) + 0.001
					< ringRadius + maximumBoundaryClearance)
			{
				return false;
			}

			VDEP_SpawnBatchPlan candidatePlan = new VDEP_SpawnBatchPlan();
			candidatePlan.m_sPadKey = padKey;
			candidatePlan.m_vDestinationAnchor = destinationAnchor;
			candidatePlan.m_vFacingDirection = facingDirection;
			bool valid = true;
			for (int memberIndex = 0; memberIndex < records.Count(); memberIndex++)
			{
				VDEP_SpawnRequestRecord memberRecord = records[memberIndex];
				VDEP_SpawnParticipantSnapshot memberSnapshot =
					CopyParticipantSnapshot(snapshots[memberIndex]);
				for (int previousIndex = 0; previousIndex < memberIndex; previousIndex++)
				{
					VDEP_SpawnActorProfile previousProfile =
						records[previousIndex].m_Request.m_ActorProfile;
					memberSnapshot.m_aFriendlies.Insert(
						new VDEP_SpawnParticipant(
							null,
							positions[previousIndex],
							previousProfile.m_fRadius,
							previousProfile.m_fSeparationTolerance,
							memberRecord.m_Request.m_sTeamKey
						)
					);
				}
				array<ref VDEP_SpawnAnchor> memberAnchors = {};
				BuildAttemptAnchors(scope, memberSnapshot, memberAnchors);
				if (m_iBatchPlanningResolutionsRemaining <= 0)
				{
					planningFailure =
						VDEP_SpawnBatchPlanningFailure.ForBudget(
							records[0]
						);
					return false;
				}
				m_iBatchPlanningResolutionsRemaining--;
				VDEP_SpawnResult memberResult;
				if (!m_Geometry.ResolveExactSpawnPositionNow(
					memberRecord.m_Request,
					memberSnapshot,
					areaQuery,
					memberAnchors,
					positions[memberIndex],
					positionSource,
					padKey,
					facingDirection,
					memberResult))
				{
					valid = false;
					break;
				}
				VDEP_SpawnBatchMath.ApplyInfantryFacing(
					memberRecord.m_Request,
					memberResult,
					destinationAnchor,
					records.Count()
				);
				VDEP_SpawnBatchMemberPlan member =
					new VDEP_SpawnBatchMemberPlan();
				member.m_Record = memberRecord;
				member.m_Participants = memberSnapshot;
				member.m_AreaQuery = areaQuery;
				member.m_Result = memberResult;
				candidatePlan.m_aMembers.Insert(member);
			}
			if (!valid)
				continue;

			AssignBatchIdentity(candidatePlan);
			plan = candidatePlan;
			return true;
		}
		return false;
	}

	// Providers choose the layout; all members still pass the service's current
	// region, participant and collision checks before any materializer runs.
	protected bool TryBuildPlacementPlan(array<ref VDEP_SpawnRequestRecord> records,
		out VDEP_SpawnBatchPlan plan, out VDEP_SpawnBatchPlanningFailure failure)
	{
		plan = null;
		failure = null;
		VDEP_SpawnRequest leader = records[0].m_Request;
		VDEP_SpawnSession scope = FindSession(leader.m_sArenaKey, leader.m_iSessionId);
		array<ref VDEP_SpawnPlacementQuery> queries = {};
		foreach (VDEP_SpawnRequestRecord record : records)
		{
			VDEP_SpawnRequest request = record.m_Request;
			if (!scope || !scope.m_bActive || request.m_sArenaKey != leader.m_sArenaKey
				|| request.m_iSessionId != leader.m_iSessionId || request.m_PlacementProvider != leader.m_PlacementProvider)
				return false;
			VDEP_SpawnPlacementQuery query = new VDEP_SpawnPlacementQuery();
			query.m_Request = request;
			query.m_Geometry = m_Geometry;
			VDEP_ESpawnFailure routeFailure;
			if (!AcquireAreaForRequest(scope, request, query.m_Area, routeFailure))
			{
				failure = VDEP_SpawnBatchPlanningFailure.ForRoute(record, routeFailure, "placement_area_unavailable");
				return false;
			}
			VDEP_ESpawnParticipantOutcome outcome = request.m_ParticipantProvider.Collect(request,
				query.m_Area.m_Area, query.m_Participants);
			if (outcome != VDEP_ESpawnParticipantOutcome.READY || !query.m_Participants)
			{
				if (outcome == VDEP_ESpawnParticipantOutcome.READY)
					outcome = VDEP_ESpawnParticipantOutcome.FATAL;
				failure = VDEP_SpawnBatchPlanningFailure.ForParticipant(record, outcome, "placement_participants_unavailable");
				return false;
			}
			query.m_Participants.NormalizeForRequest(request);
			BuildAttemptAnchors(scope, query.m_Participants, query.m_Anchors);
			queries.Insert(query);
		}
		array<ref VDEP_SpawnResult> results;
		leader.m_PlacementProvider.Plan(queries, results);
		if (!results || results.IsEmpty() || results.Count() > records.Count())
			return false;
		VDEP_SpawnBatchPlan candidate = new VDEP_SpawnBatchPlan();
		foreach (int index, VDEP_SpawnResult result : results)
		{
			if (!result)
				return false;
			VDEP_SpawnPlacementQuery query = queries[index];
			foreach (int otherIndex, VDEP_SpawnResult other : results)
			{
				if (otherIndex == index || !other)
					continue;
				VDEP_SpawnActorProfile profile = records[otherIndex].m_Request.m_ActorProfile;
				query.m_Participants.m_aOccupants.Insert(new VDEP_SpawnParticipant(null,
					other.m_vPosition, profile.m_fRadius, profile.m_fSeparationTolerance, ""));
			}
			VDEP_SpawnResult refreshed;
			if (!query.Resolve(result.m_vPosition, result.m_vFacingDirection, refreshed))
				return false;
			VDEP_SpawnBatchMemberPlan member = new VDEP_SpawnBatchMemberPlan();
			member.m_Record = records[index];
			member.m_AreaQuery = query.m_Area;
			member.m_Participants = query.m_Participants;
			member.m_Result = refreshed;
			candidate.m_aMembers.Insert(member);
		}
		AssignBatchIdentity(candidate);
		plan = candidate;
		return true;
	}

	protected void AssignBatchIdentity(VDEP_SpawnBatchPlan plan)
	{
		m_iNextBatchId++;
		if (m_iNextBatchId <= 0)
			m_iNextBatchId = 1;
		plan.m_iBatchId = m_iNextBatchId;
		foreach (int index, VDEP_SpawnBatchMemberPlan member : plan.m_aMembers)
		{
			member.m_Result.m_iBatchId = plan.m_iBatchId;
			member.m_Result.m_iBatchIndex = index;
			member.m_Result.m_iBatchSize = plan.m_aMembers.Count();
		}
	}

	protected bool AcquireAreaForRequest(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequest request,
		out VDEP_EffectiveSpawnAreaQuery areaQuery,
		out VDEP_ESpawnFailure failure)
	{
		areaQuery = null;
		failure = VDEP_ESpawnFailure.NONE;
		return scope && request
			&& m_TeamSpawnAreaRouter.AcquireForAffiliationAtTiming(
				scope.m_ArenaConfig,
				request.m_eAffiliation,
				request.m_sTeamKey,
				request.m_eTiming,
				GetSessionOverallArea(scope),
				request.m_ActorProfile,
				areaQuery,
				failure,
				request.m_bAIControlled
			);
	}

	protected VDEP_SpawnParticipantSnapshot CopyParticipantSnapshot(
		VDEP_SpawnParticipantSnapshot source)
	{
		VDEP_SpawnParticipantSnapshot copy =
			new VDEP_SpawnParticipantSnapshot();
		if (!source)
			return copy;
		foreach (VDEP_SpawnParticipant enemy : source.m_aEnemies)
			copy.m_aEnemies.Insert(enemy);
		foreach (VDEP_SpawnParticipant friendly : source.m_aFriendlies)
			copy.m_aFriendlies.Insert(friendly);
		foreach (VDEP_SpawnParticipant occupant : source.m_aOccupants)
			copy.m_aOccupants.Insert(occupant);
		return copy;
	}

	// Diagnostic extension point used by the loaded-world benchmark. It must
	// not change requests, geometry, or the planning budget.
	protected void OnBatchFormationAttempt(int memberCount, int rotationAttempt)
	{
	}

	// The benchmark overrides these two policies only in its own world.
	protected int GetBatchFormationAttemptCount(int memberCount)
	{
		return 16;
	}

	protected float GetBatchFormationRotation(int memberCount, int rotationAttempt)
	{
		return rotationAttempt * (Math.PI * 2 / 16);
	}

	protected bool RevalidateBatchPlan(
		VDEP_SpawnSession scope,
		VDEP_SpawnBatchPlan plan,
		out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		planningFailure = null;
		if (!scope || !plan || plan.m_aMembers.IsEmpty())
			return false;

		VDEP_SpawnRequest leader = plan.m_aMembers[0].m_Record.m_Request;
		if (!leader)
			return false;
		// Compatibility guarantees one affiliation, policy, timing, and actor
		// profile. Latch that effective area once so every member's final check
		// observes the same dynamic-world snapshot.
		VDEP_EffectiveSpawnAreaQuery currentAreaQuery;
		vector currentFacing = plan.m_vFacingDirection;
		if (!plan.m_sPadKey.IsEmpty())
		{
			array<ref VDEP_EffectiveSpawnPadQuery> pads;
			VDEP_ESpawnFailure padFailure;
			if (!m_TeamSpawnAreaRouter.AcquireEligiblePads(
				scope.m_ArenaConfig,
				leader.m_eAffiliation,
				leader.m_sTeamKey,
				leader.m_eTiming,
				plan.m_sPadKey,
				GetSessionOverallArea(scope),
				leader.m_ActorProfile,
				pads,
				padFailure,
				leader.m_bAIControlled))
			{
				if (leader.UsesExactPadConstraint())
				{
					planningFailure = VDEP_SpawnBatchPlanningFailure.ForRoute(
						plan.m_aMembers[0].m_Record,
						padFailure,
						"batch_pad_revalidation_unavailable"
					);
				}
				return false;
			}
			if (pads.Count() != 1
				|| vector.DistanceXZ(
					pads[0].m_vPosition,
					plan.m_vDestinationAnchor) > 0.05)
			{
				return false;
			}
			currentAreaQuery = pads[0].m_AreaQuery;
			currentFacing = pads[0].m_vFacingDirection;
		}
		else
		{
			VDEP_ESpawnFailure areaFailure;
			if (!AcquireAreaForRequest(
				scope,
				leader,
				currentAreaQuery,
				areaFailure))
			{
				planningFailure = VDEP_SpawnBatchPlanningFailure.ForRoute(
					plan.m_aMembers[0].m_Record,
					areaFailure,
					"batch_area_revalidation_unavailable"
				);
				return false;
			}
		}

		VDEP_SpawnBatchPolicy currentPolicy = scope.m_ArenaConfig.m_BatchPolicy;
		if (!plan.m_sRegionKey.IsEmpty())
		{
			VDEP_EffectiveSpawnRegionQuery currentRegion =
				currentAreaQuery.FindRegion(plan.m_sRegionKey);
			if (!currentRegion || !currentAreaQuery.RestrictToRegion(plan.m_sRegionKey))
				return false;
			if (leader.m_bPlayerSpawnRequest && currentRegion.m_InfantryBatchPolicy)
				currentPolicy = currentRegion.m_InfantryBatchPolicy;
			currentFacing = currentRegion.m_vFacingDirection;
		}
		if (plan.m_aMembers.Count() > 1 && (!currentPolicy.m_bEnabled
			|| plan.m_aMembers.Count() > currentPolicy.m_iMaximumBatchSize))
		{
			return false;
		}
		array<vector> finalPositions = {};
		// Move the entire formation before collecting peer envelopes. Otherwise
		// members would be checked against one another's previous world positions.
		VDEP_SpawnResult leaderResult = plan.m_aMembers[0].m_Result;
		if (leaderResult.m_Surface)
		{
			vector localAnchor = leaderResult.m_Surface.ToLocal(plan.m_vDestinationAnchor);
			foreach (VDEP_SpawnBatchMemberPlan movingMember : plan.m_aMembers)
			{
				if (!movingMember.m_Result.FollowSurface(currentAreaQuery))
					return false;
			}
			plan.m_vDestinationAnchor = leaderResult.m_Surface.ToWorld(localAnchor);
		}
		foreach (int memberIndex, VDEP_SpawnBatchMemberPlan member :
			plan.m_aMembers)
		{
			if (!member || !member.m_Record || !member.m_Record.m_Request
				|| m_aRequests.Find(member.m_Record) < 0)
			{
				return false;
			}
			VDEP_SpawnRequest request = member.m_Record.m_Request;

			VDEP_SpawnParticipantSnapshot participants;
			VDEP_ESpawnParticipantOutcome participantOutcome =
				request.m_ParticipantProvider.Collect(
				request,
				currentAreaQuery.m_Area,
				participants
			);
			if (participantOutcome != VDEP_ESpawnParticipantOutcome.READY
				|| !participants)
			{
				if (participantOutcome == VDEP_ESpawnParticipantOutcome.READY)
					participantOutcome = VDEP_ESpawnParticipantOutcome.FATAL;
				planningFailure =
					VDEP_SpawnBatchPlanningFailure.ForParticipant(
						member.m_Record,
						participantOutcome,
						"batch_revalidation_participant_provider"
					);
				return false;
			}
			participants.NormalizeForRequest(request);
			foreach (int otherIndex, VDEP_SpawnBatchMemberPlan other :
				plan.m_aMembers)
			{
				if (otherIndex == memberIndex || !other || !other.m_Result)
					continue;
				VDEP_SpawnActorProfile otherProfile =
					other.m_Record.m_Request.m_ActorProfile;
				participants.m_aFriendlies.Insert(
					new VDEP_SpawnParticipant(
						null,
						other.m_Result.m_vPosition,
						otherProfile.m_fRadius,
						otherProfile.m_fSeparationTolerance,
						request.m_sTeamKey
					)
				);
			}

			array<ref VDEP_SpawnAnchor> anchors = {};
			BuildAttemptAnchors(scope, participants, anchors);
			float validationStartedAtMs = GetProfileTimeMs();
			VDEP_SpawnResult refreshed;
			if (!m_Geometry.ResolveExactSpawnPositionNow(
				request,
				participants,
				currentAreaQuery,
				anchors,
				member.m_Result.m_vPosition,
				member.m_Result.m_ePositionSource,
				plan.m_sPadKey,
				currentFacing,
				refreshed)
				|| vector.DistanceXZ(
					refreshed.m_vPosition,
					member.m_Result.m_vPosition) > 0.05)
			{
				return false;
			}
			// A capacity-limited prefix can contain just one character. Its
			// generated destination must use the current zone's solo heading.
			if (plan.m_aMembers.Count() == 1 && plan.m_sPadKey.IsEmpty()
				&& !RefreshSoloRegionFacing(currentAreaQuery, refreshed))
			{
				return false;
			}
			VDEP_SpawnBatchMath.ApplyInfantryFacing(
				request,
				refreshed,
				plan.m_vDestinationAnchor,
				plan.m_aMembers.Count()
			);
			refreshed.m_iBatchId = plan.m_iBatchId;
			refreshed.m_iBatchIndex = memberIndex;
			refreshed.m_iBatchSize = plan.m_aMembers.Count();
			refreshed.m_Diagnostics.m_fFinalValidationTimeMs =
				GetProfileTimeMs() - validationStartedAtMs;
			member.m_Result = refreshed;
			finalPositions.Insert(refreshed.m_vPosition);
		}
		float currentSpacing = VDEP_SpawnBatchMath.GetProfileMinimumSpacing(
			currentPolicy.m_fMinimumMemberDistance, leader.m_ActorProfile);
		if (!VDEP_SpawnBatchMath.ValidatePairwiseSpacing(
			finalPositions, currentSpacing, currentPolicy.m_fMaximumMemberDistance))
		{
			return false;
		}
		float radius;
		foreach (vector finalPosition : finalPositions)
			radius = Math.Max(radius, vector.DistanceXZ(finalPosition, plan.m_vDestinationAnchor));
		return currentAreaQuery.m_Area.Contains(plan.m_vDestinationAnchor)
			&& currentAreaQuery.m_Area.DistanceToEdge(plan.m_vDestinationAnchor) + 0.001
				>= radius + leader.m_ActorProfile.GetBoundaryClearance();
	}

	protected void HandleBatchPlanningFailure(
		VDEP_SpawnSession scope,
		VDEP_SpawnBatchPlanningFailure planningFailure,
		float now)
	{
		if (!planningFailure || !planningFailure.m_Record
			|| !planningFailure.m_Record.m_Request
			|| m_aRequests.Find(planningFailure.m_Record) < 0)
		{
			return;
		}

		VDEP_SpawnRequestRecord record = planningFailure.m_Record;
		VDEP_SpawnResult result = VDEP_SpawnResult.CreateFailure(
			record.m_Request,
			planningFailure.m_eFailure,
			planningFailure.m_sDetail
		);
		if (planningFailure.m_eFailure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED)
		{
			// Not a spatial verdict: the pass ran out of planning work units. A
			// short defer resumes with a fresh budget and an advanced selection
			// attempt instead of escalating capacity backoff.
			PrintFormat(
				"VDEP_SPAWN event=batch_deferred reason=budget_exhausted arena=%1 session=%2 detail=%3",
				record.m_Request.m_sArenaKey,
				record.m_Request.m_iSessionId,
				planningFailure.m_sDetail,
				level: LogLevel.DEBUG
			);
			DeferRequest(
				record,
				now + GetTransientRetryDelayMs(),
				result
			);
			return;
		}
		if (planningFailure.m_bParticipantFailure)
		{
			if (planningFailure.m_eParticipantOutcome
				== VDEP_ESpawnParticipantOutcome.RETRY)
			{
				DeferRequest(
					record,
					now + GetTransientRetryDelayMs(),
					result
				);
				return;
			}
			if (planningFailure.m_eParticipantOutcome
				== VDEP_ESpawnParticipantOutcome.CANCELLED)
			{
				Finish(record, VDEP_ESpawnRequestState.CANCELLED, result);
				return;
			}
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.TERMINAL;
			Finish(record, VDEP_ESpawnRequestState.FAILED, result);
			return;
		}

		if (planningFailure.m_eFailure
			== VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE)
		{
			DeferRequest(
				record,
				now + GetCapacityCooldownMs(),
				result
			);
			return;
		}
		VDEP_PlayArea overallArea = GetSessionOverallArea(scope);
		if ((planningFailure.m_eFailure
				== VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID
				|| planningFailure.m_eFailure
					== VDEP_ESpawnFailure.NO_PLAYABLE_INTERIOR)
			&& overallArea && overallArea.CanResolveAtRuntime())
		{
			DeferRequest(
				record,
				now + GetOperationalRetryDelayMs(),
				result
			);
			return;
		}
		Finish(record, VDEP_ESpawnRequestState.FAILED, result);
	}

	protected void MaterializeBatchPlan(
		VDEP_SpawnBatchPlan plan,
		float now)
	{
		if (!plan || plan.m_aMembers.IsEmpty())
			return;
		int committedCount;
		VDEP_ESpawnMaterializeOutcome failureOutcome =
			VDEP_ESpawnMaterializeOutcome.COMMITTED;
		VDEP_SpawnBatchMemberPlan failingMember;
		foreach (VDEP_SpawnBatchMemberPlan member : plan.m_aMembers)
		{
			VDEP_SpawnRequest request = member.m_Record.m_Request;
			// An earlier member's materializer callback may have cancelled this
			// member. Materializing it anyway would create a body with no pending
			// request behind it, so the transaction aborts and rolls back instead.
			if (m_aRequests.Find(member.m_Record) < 0)
			{
				failureOutcome = VDEP_ESpawnMaterializeOutcome.CANCELLED;
				failingMember = member;
				break;
			}
			if (!request.m_Materializer.SupportsBatchRollback(request))
			{
				failureOutcome = VDEP_ESpawnMaterializeOutcome.FATAL;
				failingMember = member;
				break;
			}
			member.m_Result.m_Diagnostics.m_iMaterializationFrame =
				GetCurrentFrameNumber();
			IEntity committedEntity;
			float startedAtMs = GetProfileTimeMs();
			VDEP_ESpawnMaterializeOutcome outcome =
				request.m_Materializer.Materialize(
					request,
					member.m_Result,
					committedEntity
				);
			member.m_Result.m_Diagnostics.m_fMaterializationTimeMs =
				GetProfileTimeMs() - startedAtMs;
			member.m_CommittedEntity = committedEntity;
			if (outcome != VDEP_ESpawnMaterializeOutcome.COMMITTED
				|| !committedEntity || committedEntity.IsDeleted())
			{
				failureOutcome = outcome;
				if (outcome == VDEP_ESpawnMaterializeOutcome.COMMITTED)
					failureOutcome = VDEP_ESpawnMaterializeOutcome.FATAL;
				failingMember = member;
				break;
			}
			if (member.m_Result.m_Surface)
				member.m_Result.m_Surface.InheritVelocity(committedEntity);
			committedCount++;
		}

		if (committedCount != plan.m_aMembers.Count())
		{
			bool rolledBack = RollbackBatchPlan(
				plan,
				committedCount,
				failingMember
			);
			foreach (VDEP_SpawnBatchMemberPlan pendingMember : plan.m_aMembers)
			{
				if (!pendingMember || !pendingMember.m_Record
					|| m_aRequests.Find(pendingMember.m_Record) < 0)
				{
					continue;
				}
				VDEP_SpawnResult failure = VDEP_SpawnResult.CreateFailure(
					pendingMember.m_Record.m_Request,
					VDEP_ESpawnFailure.BATCH_TRANSACTION_FAILED,
					"batch_materialization_rolled_back"
				);
				failure.m_iBatchId = plan.m_iBatchId;
				if (!rolledBack)
				{
					failure.m_eFailure =
						VDEP_ESpawnFailure.MATERIALIZER_CONTRACT_FAILED;
					failure.m_sDetail = "batch_rollback_failed";
					Finish(
						pendingMember.m_Record,
						VDEP_ESpawnRequestState.FAILED,
						failure
					);
					continue;
				}
				if (pendingMember == failingMember
					&& failureOutcome == VDEP_ESpawnMaterializeOutcome.CANCELLED)
				{
					Finish(
						pendingMember.m_Record,
						VDEP_ESpawnRequestState.CANCELLED,
						failure
					);
				}
				else if (pendingMember == failingMember
					&& failureOutcome == VDEP_ESpawnMaterializeOutcome.FATAL)
				{
					Finish(
						pendingMember.m_Record,
						VDEP_ESpawnRequestState.FAILED,
						failure
					);
				}
				else
				{
					DeferRequest(
						pendingMember.m_Record,
						now + GetTransientRetryDelayMs(),
						failure
					);
				}
			}
			return;
		}

		foreach (VDEP_SpawnBatchMemberPlan anchoredMember : plan.m_aMembers)
		{
			InsertCommittedAnchor(
				anchoredMember.m_Record.m_Request,
				anchoredMember.m_CommittedEntity
			);
		}
		RecoverTeam(plan.m_aMembers[0].m_Record.m_Request, now);
		foreach (VDEP_SpawnBatchMemberPlan finishedMember : plan.m_aMembers)
		{
			LogStructuredAttemptTelemetry(
				finishedMember.m_Record.m_Request,
				finishedMember.m_Result,
				"batch_committed"
			);
			Finish(
				finishedMember.m_Record,
				VDEP_ESpawnRequestState.COMMITTED,
				finishedMember.m_Result
			);
		}
	}

	protected bool RollbackBatchPlan(
		VDEP_SpawnBatchPlan plan,
		int committedCount,
		VDEP_SpawnBatchMemberPlan failingMember)
	{
		if (!plan)
			return false;
		bool rolledBack = true;
		if (failingMember && failingMember.m_CommittedEntity
			&& !failingMember.m_CommittedEntity.IsDeleted())
		{
			if (!failingMember.m_Record.m_Request.m_Materializer.Rollback(
				failingMember.m_Record.m_Request,
				failingMember.m_Result,
				failingMember.m_CommittedEntity
			))
			{
				rolledBack = false;
			}
		}
		for (int index = committedCount - 1; index >= 0; index--)
		{
			VDEP_SpawnBatchMemberPlan member = plan.m_aMembers[index];
			if (!member || !member.m_CommittedEntity
				|| member.m_CommittedEntity.IsDeleted())
			{
				rolledBack = false;
				continue;
			}
			if (!member.m_Record.m_Request.m_Materializer.Rollback(
				member.m_Record.m_Request,
				member.m_Result,
				member.m_CommittedEntity))
			{
				rolledBack = false;
				PrintFormat(
					"VDEP_SPAWN event=batch_rollback_failed batchId=%1 requestId=%2",
					plan.m_iBatchId,
					member.m_Record.m_Request.m_iRequestId,
					level: LogLevel.ERROR
				);
			}
		}
		return rolledBack;
	}

	protected void InsertCommittedAnchor(
		VDEP_SpawnRequest request,
		IEntity committedEntity)
	{
		if (!request || !committedEntity || committedEntity.IsDeleted())
			return;
		VDEP_SpawnAnchor anchor = new VDEP_SpawnAnchor();
		anchor.m_iRequestId = request.m_iRequestId;
		anchor.m_sArenaKey = request.m_sArenaKey;
		anchor.m_iSessionId = request.m_iSessionId;
		anchor.m_eAffiliation = request.m_eAffiliation;
		anchor.m_sTeamKey = request.m_sTeamKey;
		anchor.m_Entity = committedEntity;
		anchor.m_fRadius = request.m_ActorProfile.m_fRadius;
		anchor.m_fSeparationTolerance =
			request.m_ActorProfile.m_fSeparationTolerance;
		m_aAnchors.Insert(anchor);
	}

	// Game-runtime Enforce work cannot be moved onto a native worker thread.
	// Frame pacing therefore uses the supported ScriptCallQueue scheduler:
	// select on one tick, materialize on a later tick, then admit the next request.
	protected void StageFramePacedMaterialization(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnResult result)
	{
		if (!record || !record.m_Request || !result || !GetGame()
			|| m_PendingFramePacedMaterialization)
		{
			if (result && record && record.m_Request)
			{
				result.m_eFailure =
					VDEP_ESpawnFailure.MATERIALIZER_CONTRACT_FAILED;
				result.m_eFailureDisposition =
					VDEP_ESpawnFailureDisposition.TERMINAL;
				result.m_sDetail = "frame_paced_materialization_stage_unavailable";
				LogStructuredAttemptTelemetry(
					record.m_Request,
					result,
					"materializer_contract_failed"
				);
			}
			Finish(record, VDEP_ESpawnRequestState.FAILED, result);
			return;
		}

		m_PendingFramePacedMaterialization = record;
		m_PendingFramePacedResult = result;
		GetGame().GetCallqueue().CallLater(
			ProcessPendingFramePacedMaterialization,
			0,
			false
		);
	}

	protected void ProcessPendingFramePacedMaterialization()
	{
		VDEP_SpawnRequestRecord record = m_PendingFramePacedMaterialization;
		VDEP_SpawnResult result = m_PendingFramePacedResult;
		if (!record || !record.m_Request || !result)
		{
			ClearPendingFramePacedMaterialization();
			ScheduleAfterFramePacedMaterialization();
			return;
		}

		// CallLater(0) normally means the next queue tick. Guard with the world's
		// frame serial as well so an implementation detail can never collapse the
		// selection and entity spawn back into one frame.
		int currentFrame = GetCurrentFrameNumber();
		if (currentFrame >= 0 && currentFrame <= result.m_Diagnostics.m_iSelectionFrame)
		{
			GetGame().GetCallqueue().CallLater(
				ProcessPendingFramePacedMaterialization,
				1,
				false
			);
			return;
		}

		ExecutePendingFramePacedMaterialization(record, result, currentFrame);
	}

	// Test-only. Skips the real-frame-gap guard above so a test can drive the
	// stage-then-materialize sequence synchronously without waiting for an
	// actual engine frame to pass. The decision logic — revalidate the
	// position against the current area, then materialize or defer — is
	// identical to the scheduled path; only the frame-gap wait is skipped.
	void ExecutePendingFramePacedMaterializationForTests()
	{
		VDEP_SpawnRequestRecord record = m_PendingFramePacedMaterialization;
		VDEP_SpawnResult result = m_PendingFramePacedResult;
		if (!record || !record.m_Request || !result)
			return;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(
				ProcessPendingFramePacedMaterialization
			);
		}

		ExecutePendingFramePacedMaterialization(
			record,
			result,
			result.m_Diagnostics.m_iSelectionFrame + 1
		);
	}

	protected void ExecutePendingFramePacedMaterialization(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnResult result,
		int currentFrame)
	{
		float jobStartedAtMs = GetProfileTimeMs();
		m_bProcessing = true;
		float now = GetTimeMs();
		if (!m_bRunning || !m_bReady || m_aRequests.Find(record) < 0)
		{
			// Cancellation already notified the observer. Only release the staging
			// gate so another surviving request can run.
		}
		else
		{
			VDEP_SpawnRequest request = record.m_Request;
			VDEP_SpawnSession scope = FindSession(
				request.m_sArenaKey,
				request.m_iSessionId
			);
			if (!scope || !scope.m_bActive)
			{
				Finish(
					record,
					VDEP_ESpawnRequestState.CANCELLED,
					VDEP_SpawnResult.CreateFailure(
						request,
						VDEP_ESpawnFailure.SESSION_INACTIVE,
						"session_inactive_before_materialization"
					)
				);
			}
			else
			{
				float validationStartedAtMs = GetProfileTimeMs();
				string invalidDetail;
				bool stillValid = IsPendingFramePacedPositionStillValid(
					scope,
					request,
					result,
					invalidDetail
				);
				result.m_Diagnostics.m_fFinalValidationTimeMs = GetProfileTimeMs()
					- validationStartedAtMs;
				if (!stillValid)
				{
					if (result.m_eFailure == VDEP_ESpawnFailure.NONE)
					{
						result.m_eFailure = VDEP_ESpawnFailure.NO_VALID_POSITION;
						result.m_eFailureDisposition = VDEP_ESpawnFailureDisposition.RETRYABLE;
					}
					result.m_sDetail = invalidDetail;
					LogStructuredAttemptTelemetry(
						request,
						result,
						"selection_stale"
					);
					if (result.m_eFailureDisposition == VDEP_ESpawnFailureDisposition.CANCELLED)
						Finish(record, VDEP_ESpawnRequestState.CANCELLED, result);
					else if (result.m_eFailureDisposition == VDEP_ESpawnFailureDisposition.TERMINAL)
						Finish(record, VDEP_ESpawnRequestState.FAILED, result);
					else if (result.m_eFailure == VDEP_ESpawnFailure.PARTICIPANT_PROVIDER_FAILED)
						DeferRequest(record, now + GetTransientRetryDelayMs(), result);
					else
						DeferSessionForNoValidPosition(scope, record, result, now);
				}
				else
				{
					result.m_Diagnostics.m_iMaterializationFrame = currentFrame;
					MaterializeResolvedRecord(record, result, now);
				}
			}
		}

		ClearPendingFramePacedMaterialization();
		m_bProcessing = false;
		// Include final validation, creation, and synchronous completion observers.
		// This guard also runs when performance logging is disabled.
		float jobTimeMs = GetProfileTimeMs() - jobStartedAtMs;
		bool deferNextSearch = jobTimeMs >= FRAME_PACED_YIELD_AFTER_MS;
		if (deferNextSearch)
			m_iWorkerDeferredThroughFrame = currentFrame;
		if (m_bPerformanceTelemetry)
		{
			m_iPerformanceMaterializationJobCount++;
			m_fPerformanceMaterializationJobTotalMs += jobTimeMs;
			m_fPerformanceMaterializationJobMaximumMs = Math.Max(
				m_fPerformanceMaterializationJobMaximumMs,
				jobTimeMs
			);
			PrintFormat(
				"VDEP_SPAWN_PERF event=materialization_job frame=%1 durationMs=%2 requestId=%3 deferred=%4",
				currentFrame, jobTimeMs, record.m_Request.m_iRequestId, deferNextSearch,
				level: LogLevel.DEBUG
			);
		}
		ScheduleAfterFramePacedMaterialization(deferNextSearch);
	}

	protected void ClearPendingFramePacedMaterialization()
	{
		m_PendingFramePacedMaterialization = null;
		m_PendingFramePacedResult = null;
	}

	protected void ScheduleAfterFramePacedMaterialization(bool deferNextSearch = false)
	{
		m_fNextFramePacedAttemptAtMs = GetTimeMs();
		if (m_aRequests.IsEmpty())
			return;

		if (deferNextSearch)
		{
			ScheduleWorker(1, HasPendingFramePacedRequest());
			return;
		}

		// The actor committed above is now visible to ally-spacing collection.
		// Cheap jobs retain the same-frame selection pipeline; expensive jobs
		// above leave selection and materialization to subsequent frames.
		if (HasPendingFramePacedRequest())
		{
			ProcessOne();
			return;
		}

		ScheduleWorker(GetNextEligibilityDelayMs(GetTimeMs()));
	}

	protected bool IsPendingFramePacedPositionStillValid(
		VDEP_SpawnSession scope, VDEP_SpawnRequest request,
		VDEP_SpawnResult result, out string invalidDetail)
	{
		invalidDetail = "";
		VDEP_EffectiveSpawnAreaQuery currentAreaQuery;
		vector exactPosition = result.m_vPosition;
		vector facing = result.m_vFacingDirection;
		VDEP_SpawnSurface padSurface;
		if (result.m_ePositionSource == VDEP_ESpawnPositionSource.AUTHORED_PAD)
		{
			array<ref VDEP_EffectiveSpawnPadQuery> pads;
			VDEP_ESpawnFailure padFailure;
			if (!m_TeamSpawnAreaRouter.AcquireEligiblePads(scope.m_ArenaConfig,
				request.m_eAffiliation, request.m_sTeamKey, request.m_eTiming,
				result.m_sPadKey, GetSessionOverallArea(scope), request.m_ActorProfile,
				pads, padFailure, request.m_bAIControlled) || pads.Count() != 1)
			{
				invalidDetail = "selected_pad_no_longer_eligible";
				return false;
			}
			currentAreaQuery = pads[0].m_AreaQuery;
			exactPosition = pads[0].m_vPosition;
			facing = pads[0].m_vFacingDirection;
			padSurface = pads[0].m_Pad.CaptureSpawnSurface();
		}
		else
		{
			VDEP_ESpawnFailure areaFailure;
			if (!m_TeamSpawnAreaRouter.AcquireForAffiliationAtTiming(scope.m_ArenaConfig,
				request.m_eAffiliation, request.m_sTeamKey, request.m_eTiming,
				GetSessionOverallArea(scope), request.m_ActorProfile,
				currentAreaQuery, areaFailure, request.m_bAIControlled))
			{
				invalidDetail = "selected_position_current_area_unavailable";
				return false;
			}
			if (result.m_bOverallCapacityFallbackApplied)
			{
				VDEP_EffectiveSpawnAreaQuery fallback;
				if (!m_TeamSpawnAreaRouter.AcquireOverallCapacityFallback(currentAreaQuery,
					GetSessionOverallArea(scope), request.m_ActorProfile, fallback, areaFailure))
				{
					invalidDetail = "selected_overall_capacity_fallback_unavailable";
					return false;
				}
				currentAreaQuery = fallback;
			}
			if (!result.FollowSurface(currentAreaQuery)
				|| !RefreshSoloRegionFacing(currentAreaQuery, result)
				|| (result.m_Surface && !currentAreaQuery.RestrictToRegion(result.m_sTeamSpawnRegionKey)))
			{
				invalidDetail = "selected_spawn_region_changed_before_materialization";
				return false;
			}
			facing = result.m_vFacingDirection;
			exactPosition = result.m_vPosition;
		}
		if (!currentAreaQuery.m_Area.Contains(exactPosition)
			|| currentAreaQuery.m_Area.DistanceToEdge(exactPosition) + 0.001
				< request.m_ActorProfile.GetBoundaryClearance())
		{
			invalidDetail = "selected_position_left_effective_area";
			return false;
		}
		if (currentAreaQuery.IsPositionExcluded(exactPosition))
		{
			invalidDetail = "selected_position_entered_exclusion";
			return false;
		}

		// Every route uses fresh provider envelopes and committed anchors, then
		// the same exact-position hard constraints. Native body clearance alone
		// does not cover provider-only occupants or their separation tolerance.
		VDEP_SpawnParticipantSnapshot participants;
		VDEP_ESpawnParticipantOutcome outcome = request.m_ParticipantProvider.Collect(
			request, currentAreaQuery.m_Area, participants);
		if (outcome != VDEP_ESpawnParticipantOutcome.READY || !participants)
		{
			invalidDetail = "selected_position_participants_unavailable";
			result.m_eFailure = VDEP_ESpawnFailure.PARTICIPANT_PROVIDER_FAILED;
			result.m_eFailureDisposition = VDEP_ESpawnFailureDisposition.RETRYABLE;
			if (outcome == VDEP_ESpawnParticipantOutcome.CANCELLED)
			{
				result.m_eFailure = VDEP_ESpawnFailure.CANCELLED;
				result.m_eFailureDisposition = VDEP_ESpawnFailureDisposition.CANCELLED;
			}
			else if (outcome != VDEP_ESpawnParticipantOutcome.RETRY)
				result.m_eFailureDisposition = VDEP_ESpawnFailureDisposition.TERMINAL;
			return false;
		}
		participants.NormalizeForRequest(request);
		array<ref VDEP_SpawnAnchor> anchors = {};
		BuildAttemptAnchors(scope, participants, anchors);
		vector expectedPosition = exactPosition;
		// Deck snapping can shift XZ on a slope; carry that offset with the pad.
		if (padSurface && result.m_Surface)
			expectedPosition = padSurface.ToWorld(result.m_vSurfaceLocalPosition);
		VDEP_SpawnResult refreshed;
		if (!m_Geometry.ResolveExactSpawnPositionNow(request, participants, currentAreaQuery,
			anchors, exactPosition, result.m_ePositionSource, result.m_sPadKey, facing, refreshed, null, padSurface)
			|| (!result.m_Surface && vector.Distance(refreshed.m_vPosition, result.m_vPosition) > 0.05)
			|| (result.m_Surface && vector.DistanceXZ(refreshed.m_vPosition, expectedPosition) > 0.05))
		{
			invalidDetail = "selected_position_blocked_before_materialization";
			if (result.m_ePositionSource == VDEP_ESpawnPositionSource.AUTHORED_PAD)
				invalidDetail = "selected_pad_blocked_before_materialization";
			return false;
		}
		// Exact pads may inherit their designated region's surface.
		if (result.m_Surface && !result.m_Surface.IsSameSurface(refreshed.m_Surface))
		{
			invalidDetail = "selected_spawn_surface_unavailable";
			return false;
		}
		result.m_vFacingDirection = refreshed.m_vFacingDirection;
		result.m_vPosition = refreshed.m_vPosition;
		result.m_Surface = refreshed.m_Surface;
		result.m_vSurfaceLocalPosition = refreshed.m_vSurfaceLocalPosition;
		return true;
	}

	// A moving or rotated zone can remain geometrically valid. Refresh its
	// heading from the same current snapshot used by the final placement gate.
	protected bool RefreshSoloRegionFacing(
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		VDEP_SpawnResult result)
	{
		if (result.m_sTeamSpawnRegionKey.IsEmpty())
			return true;
		foreach (VDEP_EffectiveSpawnRegionQuery region : areaQuery.m_aRegions)
		{
			if (region.m_sRegionKey == result.m_sTeamSpawnRegionKey)
			{
				if (!region.m_Area || !region.m_Area.Contains(result.m_vPosition))
					return false;
				result.m_vFacingDirection = region.m_vFacingDirection;
				return true;
			}
		}
		return false;
	}

	protected void MaterializeResolvedRecord(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnResult result,
		float now)
	{
		if (!record || !record.m_Request || !result)
			return;

		VDEP_SpawnRequest request = record.m_Request;
		if (result.m_Diagnostics.m_iMaterializationFrame < 0)
			result.m_Diagnostics.m_iMaterializationFrame = GetCurrentFrameNumber();
		IEntity committedEntity;
		float materializationStartedAtMs = GetProfileTimeMs();
		VDEP_ESpawnMaterializeOutcome materializeOutcome =
			request.m_Materializer.Materialize(
				request,
				result,
				committedEntity
			);
		result.m_Diagnostics.m_fMaterializationTimeMs =
			GetProfileTimeMs() - materializationStartedAtMs;
		if (materializeOutcome == VDEP_ESpawnMaterializeOutcome.RETRY)
		{
			// A materializer that cannot create the entity for this long
			// fails the request, so its caller learns why instead of waiting.
			if (record.m_fMaterializerRetrySinceMs < 0)
				record.m_fMaterializerRetrySinceMs = now;
			if (now - record.m_fMaterializerRetrySinceMs >= MATERIALIZER_RETRY_LIMIT_MS)
			{
				result.m_eFailure = VDEP_ESpawnFailure.MATERIALIZER_FATAL;
				result.m_sDetail = "materializer_retry_limit";
				LogStructuredAttemptTelemetry(request, result, "materializer_retry_limit");
				Finish(record, VDEP_ESpawnRequestState.FAILED, result);
				return;
			}
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
			LogStructuredAttemptTelemetry(
				request,
				result,
				"materializer_retry"
			);
			DeferRequest(
				record,
				now + GetTransientRetryDelayMs(),
				result,
				true
			);
			return;
		}
		if (materializeOutcome == VDEP_ESpawnMaterializeOutcome.CANCELLED)
		{
			result.m_eFailure = VDEP_ESpawnFailure.CANCELLED;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.CANCELLED;
			result.m_sDetail = "materializer_cancelled";
			LogStructuredAttemptTelemetry(request, result, "cancelled");
			Finish(record, VDEP_ESpawnRequestState.CANCELLED, result);
			return;
		}
		if (materializeOutcome == VDEP_ESpawnMaterializeOutcome.FATAL)
		{
			result.m_eFailure = VDEP_ESpawnFailure.MATERIALIZER_FATAL;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.TERMINAL;
			result.m_sDetail = "materializer_fatal";
			LogStructuredAttemptTelemetry(request, result, "materializer_fatal");
			Finish(record, VDEP_ESpawnRequestState.FAILED, result);
			return;
		}
		if (!committedEntity || committedEntity.IsDeleted())
		{
			result.m_eFailure =
				VDEP_ESpawnFailure.MATERIALIZER_CONTRACT_FAILED;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.TERMINAL;
			result.m_sDetail = "committed_without_live_entity";
			LogStructuredAttemptTelemetry(
				request,
				result,
				"materializer_contract_failed"
			);
			Finish(record, VDEP_ESpawnRequestState.FAILED, result);
			return;
		}

		if (result.m_Surface)
			result.m_Surface.InheritVelocity(committedEntity);
		InsertCommittedAnchor(request, committedEntity);
		RecoverTeam(request, now);
		LogStructuredAttemptTelemetry(request, result, "committed");
		Finish(record, VDEP_ESpawnRequestState.COMMITTED, result);
	}

	protected int GetCurrentFrameNumber()
	{
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		if (!world)
			return -1;
		return world.GetFrameNumber();
	}

	protected VDEP_PlayArea GetSessionOverallArea(VDEP_SpawnSession scope)
	{
		if (scope && scope.m_ArenaConfig
			&& scope.m_ArenaConfig.m_OverallAreaOverride)
		{
			return scope.m_ArenaConfig.m_OverallAreaOverride;
		}
		if (!m_Geometry)
			return null;

		return m_Geometry.GetPlayArea();
	}

	protected VDEP_SpawnRequestRecord SelectNextEligible(float now)
	{
		if (m_aSessions.IsEmpty())
			return null;

		int scopeCount = m_aSessions.Count();
		for (int scopeOffset = 0; scopeOffset < scopeCount; scopeOffset++)
		{
			int scopeIndex = (m_iSessionCursor + scopeOffset) % scopeCount;
			VDEP_SpawnSession scope = m_aSessions[scopeIndex];
			VDEP_SpawnRequestRecord selected = SelectForSession(scope, now);
			if (!selected)
				continue;

			m_iSessionCursor = (scopeIndex + 1) % scopeCount;
			return selected;
		}
		return null;
	}

	protected VDEP_SpawnRequestRecord SelectForSession(
		VDEP_SpawnSession scope,
		float now)
	{
		if (!scope || !scope.m_bActive)
			return null;

		VDEP_SpawnRequestRecord playerRecord = SelectPlayerForSession(
			scope,
			now
		);
		if (playerRecord)
		{
			AdvancePlayerQueueCursor(scope, playerRecord);
			return playerRecord;
		}

		VDEP_SpawnRequestRecord genericRecord = SelectGenericForSession(
			scope,
			now
		);
		if (genericRecord)
			scope.m_sLastFairnessKey = genericRecord.m_Request.m_sFairnessKey;
		return genericRecord;
	}

	// Human and AI character requests do not participate in generic scheduling.
	// Each arena session owns one queue per named team plus one shared teamless
	// queue. Selection advances the cursor only after choosing an eligible head.
	protected VDEP_SpawnRequestRecord SelectPlayerForSession(
		VDEP_SpawnSession scope,
		float now)
	{
		if (!scope || !scope.m_aPlayerQueues
			|| scope.m_aPlayerQueues.IsEmpty())
		{
			return null;
		}

		int queueCount = scope.m_aPlayerQueues.Count();
		for (int offset = 0; offset < queueCount; offset++)
		{
			int queueIndex = (scope.m_iPlayerQueueCursor + offset)
				% queueCount;
			VDEP_SpawnPlayerQueue queue = scope.m_aPlayerQueues[queueIndex];
			VDEP_SpawnRequestRecord head = GetPlayerQueueHead(queue);
			if (!head || !IsPlayerQueueHeadEligible(head, scope, now))
				continue;

			return head;
		}
		return null;
	}

	protected void AdvancePlayerQueueCursor(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequestRecord selected)
	{
		VDEP_SpawnPlayerQueue queue = FindPlayerQueueForRecord(selected);
		if (!scope || !queue || !scope.m_aPlayerQueues
			|| scope.m_aPlayerQueues.IsEmpty())
		{
			return;
		}
		int queueIndex = scope.m_aPlayerQueues.Find(queue);
		if (queueIndex >= 0)
		{
			scope.m_iPlayerQueueCursor = (queueIndex + 1)
				% scope.m_aPlayerQueues.Count();
		}
	}

	protected bool IsPlayerQueueHeadEligible(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnSession scope,
		float now)
	{
		return record && record.m_Request
			&& record.m_Request.m_bPlayerSpawnRequest
			&& record.m_Request.m_sArenaKey == scope.m_sArenaKey
			&& record.m_Request.m_iSessionId == scope.m_iSessionId
			&& record.m_fAttemptAfterMs <= now
			&& IsBatchAdmissionReady(record, scope, now);
	}

	protected VDEP_SpawnRequestRecord SelectGenericForSession(
		VDEP_SpawnSession scope,
		float now)
	{

		array<string> fairnessKeys = {};
		foreach (VDEP_SpawnRequestRecord record : m_aRequests)
		{
			if (!IsRecordEligibleForSession(record, scope, now)
				|| record.m_Request.m_bPlayerSpawnRequest)
				continue;

			if (!fairnessKeys.Contains(record.m_Request.m_sFairnessKey))
			{
				fairnessKeys.Insert(record.m_Request.m_sFairnessKey);
			}
		}
		if (fairnessKeys.IsEmpty())
			return null;

		int start = 0;
		int previous = fairnessKeys.Find(scope.m_sLastFairnessKey);
		if (previous >= 0)
			start = (previous + 1) % fairnessKeys.Count();
		else if (fairnessKeys.Count() > 1)
			start = (scope.m_iSessionId - 1) % fairnessKeys.Count();
		string selectedFairnessKey = fairnessKeys[start];

		VDEP_SpawnRequestRecord selected;
		foreach (VDEP_SpawnRequestRecord candidate : m_aRequests)
		{
			if (!IsRecordEligibleForSession(candidate, scope, now)
				|| candidate.m_Request.m_bPlayerSpawnRequest
				|| candidate.m_Request.m_sFairnessKey != selectedFairnessKey)
			{
				continue;
			}
			if (!selected || candidate.m_iOrder < selected.m_iOrder)
				selected = candidate;
		}
		return selected;
	}

	protected bool IsRecordEligibleForSession(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnSession scope,
		float now)
	{
		if (!record || !record.m_Request || !scope
			|| record.m_Request.m_sArenaKey != scope.m_sArenaKey
			|| record.m_Request.m_iSessionId != scope.m_iSessionId
			|| record.m_fAttemptAfterMs > now)
		{
			return false;
		}
		if (scope.m_fOperationalCooldownUntilMs > now)
			return false;

		VDEP_SpawnTeamCooldown cooldown = FindCooldown(
			record.m_Request.m_sArenaKey,
			record.m_Request.m_iSessionId,
			GetCooldownKey(record.m_Request)
		);
		if (cooldown && cooldown.m_fUntilMs > now)
			return false;
		return IsBatchAdmissionReady(record, scope, now);
	}

	protected VDEP_SpawnBatchPolicy GetBatchPolicy(
		VDEP_SpawnSession scope, VDEP_SpawnRequest request)
	{
		VDEP_SpawnBatchPolicy policy = GetConfiguredBatchPolicy(scope, request);
		if (!policy || !request || request.m_ePacing != VDEP_ESpawnPacing.FRAME_PACED)
			return policy;
		int limit = Math.Clamp(m_iMaximumFramePacedBatchSize, 1, 32);
		if (policy.m_iMaximumBatchSize <= limit)
			return policy;
		VDEP_SpawnBatchPolicy capped = policy.CreateCopy();
		capped.m_iMaximumBatchSize = limit;
		return capped;
	}

	protected VDEP_SpawnBatchPolicy GetConfiguredBatchPolicy(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequest request)
	{
		if (!scope || !scope.m_ArenaConfig || !request)
			return null;
		VDEP_SpawnArenaConfig arena = scope.m_ArenaConfig;
		VDEP_SpawnBatchPolicy policy = arena.m_BatchPolicy;
		if (!policy || !policy.m_bEnabled || !request.m_bPlayerSpawnRequest
			|| !request.IsBatchCandidate() || request.UsesExactPadConstraint()
			|| arena.m_ePolicy == VDEP_ETeamSpawnAreaPolicy.DISABLED)
		{
			return policy;
		}
		VDEP_TeamSpawnAreaBinding binding = arena.FindBindingForAffiliation(
			request.m_eAffiliation, request.m_sTeamKey);
		if (!binding || !binding.m_aRegions)
			return policy;
		VDEP_ESpawnTiming timing = request.m_eTiming;
		if (timing == VDEP_ESpawnTiming.ROUND_START
			&& !binding.FindDesignatedRoundStartRegion(request.m_bAIControlled))
			timing = VDEP_ESpawnTiming.STANDARD;
		int maximumSize;
		foreach (VDEP_TeamSpawnRegionBinding region : binding.m_aRegions)
		{
			if (!region || !region.IsEligibleForRequest(timing, request.m_bAIControlled))
				continue;
			int size = region.GetCurrentMaximumBatchSize();
			if (size == 0)
				size = policy.m_iMaximumBatchSize;
			maximumSize = Math.Max(maximumSize, size);
		}
		if (maximumSize == 0)
			return policy;
		// Admission collects up to the largest eligible destination. Placement
		// still enforces each selected zone or pad's own limit and FIFO prefix.
		if (timing == VDEP_ESpawnTiming.STANDARD && binding.m_eCapacityBehavior
			== VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM)
		{
			maximumSize = Math.Max(maximumSize, policy.m_iMaximumBatchSize);
		}
		if (arena.m_aPads)
		{
			foreach (VDEP_SpawnPadBinding pad : arena.m_aPads)
			{
				if (!pad || !pad.Allows(request.m_eAffiliation, request.m_sTeamKey))
					continue;
				if (pad.IsEligibleForStandardTiming()
					|| (request.m_eTiming == VDEP_ESpawnTiming.ROUND_START && pad.IsDesignatedForRoundStart()))
				{
					maximumSize = Math.Max(maximumSize, policy.m_iMaximumBatchSize);
				}
			}
		}
		VDEP_SpawnBatchPolicy admissionPolicy = policy.CreateCopy();
		admissionPolicy.m_iMaximumBatchSize = maximumSize;
		return admissionPolicy;
	}

	protected bool IsBatchAdmissionReady(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnSession scope,
		float now)
	{
		if (HasEarlierPlayerSpawnRecord(record))
			return false;
		VDEP_SpawnBatchPolicy policy = GetBatchPolicy(scope, record.m_Request);
		if (!policy || !policy.m_bEnabled || !record.m_Request.IsBatchCandidate()
			|| policy.m_iMaximumBatchSize <= 1)
		{
			return true;
		}
		int eligibleCount = CountReadyBatchPeers(
			record, now, policy.m_iMaximumBatchSize);
		if (eligibleCount >= policy.m_iMaximumBatchSize
			|| IsPlayerBatchPrefixClosed(record, now))
		{
			return true;
		}
		float firstEligibleAt = GetFirstBatchEligibleAt(record);
		if (firstEligibleAt == float.MAX)
			return false;
		return VDEP_SpawnBatchMath.ShouldRelease(
			eligibleCount,
			now,
			firstEligibleAt,
			policy,
			record.m_Request.m_iMaximumEligibleQueueTimeOverrideMs
		);
	}

	protected int CountReadyBatchPeers(
		VDEP_SpawnRequestRecord record,
		float now,
		int maximumCount)
	{
		if (!record || !record.m_Request || maximumCount <= 0
			|| HasEarlierPlayerSpawnRecord(record)
			|| record.m_fBatchEligibleAtMs > now
			|| record.m_fAttemptAfterMs > now)
		{
			return 0;
		}

		VDEP_SpawnRequest request = record.m_Request;
		VDEP_SpawnPlayerQueue playerQueue = FindPlayerQueueForRecord(record);
		int playerQueueIndex;
		int count = 1;
		int lastOrder = record.m_iOrder;
		// Admission only needs to know whether this batch is full. Counting the
		// rest of a large queue repeats work for every subsequent batch.
		while (count < maximumCount)
		{
			VDEP_SpawnRequestRecord next = FindNextBatchSequenceRecord(
				request,
				lastOrder,
				playerQueue,
				playerQueueIndex
			);
			if (!next || !VDEP_SpawnBatchMath.AreRequestsCompatible(
				request,
				next.m_Request)
				|| next.m_fBatchEligibleAtMs > now
				|| next.m_fAttemptAfterMs > now)
			{
				break;
			}
			count++;
			lastOrder = next.m_iOrder;
		}
		return count;
	}

	protected bool HasEarlierPlayerSpawnRecord(
		VDEP_SpawnRequestRecord record)
	{
		if (!record || !record.m_Request
			|| !record.m_Request.m_bPlayerSpawnRequest)
			return false;
		VDEP_SpawnPlayerQueue queue = FindPlayerQueueForRecord(record);
		return queue && GetPlayerQueueHead(queue) != record;
	}

	// Once an incompatible request follows the ready compatible prefix, no
	// later player can join the current batch without violating queue FIFO. The
	// prefix is therefore ready immediately instead of waiting out its deadline.
	protected bool IsPlayerBatchPrefixClosed(
		VDEP_SpawnRequestRecord record,
		float now)
	{
		if (!record || !record.m_Request
			|| !record.m_Request.m_bPlayerSpawnRequest)
		{
			return false;
		}
		VDEP_SpawnSession scope = FindSession(
			record.m_Request.m_sArenaKey,
			record.m_Request.m_iSessionId
		);
		VDEP_SpawnBatchPolicy policy = GetBatchPolicy(scope, record.m_Request);
		VDEP_SpawnPlayerQueue queue = FindPlayerQueueForRecord(record);
		if (!policy || !queue || GetPlayerQueueHead(queue) != record)
			return false;

		int readyCount = 1;
		for (int index = 1; index < queue.m_aRecords.Count(); index++)
		{
			VDEP_SpawnRequestRecord next = queue.m_aRecords[index];
			if (!next || !next.m_Request)
				continue;
			if (!VDEP_SpawnBatchMath.AreRequestsCompatible(
				record.m_Request,
				next.m_Request))
			{
				return true;
			}
			if (next.m_fBatchEligibleAtMs > now
				|| next.m_fAttemptAfterMs > now)
			{
				return false;
			}
			readyCount++;
			if (readyCount >= policy.m_iMaximumBatchSize)
				return true;
		}
		return false;
	}

	protected VDEP_SpawnRequestRecord FindNextBatchSequenceRecord(
		VDEP_SpawnRequest request,
		int afterOrder,
		VDEP_SpawnPlayerQueue playerQueue,
		inout int playerQueueIndex)
	{
		if (request.m_bPlayerSpawnRequest)
		{
			if (!playerQueue)
				return null;
			// The team queue already preserves submission order. Advance one
			// cursor through its prefix instead of searching all pending work
			// again for each member. No callbacks mutate the queue in this walk.
			while (playerQueueIndex < playerQueue.m_aRecords.Count())
			{
				VDEP_SpawnRequestRecord player = playerQueue.m_aRecords[playerQueueIndex];
				playerQueueIndex++;
				if (player && player.m_Request && player.m_iOrder > afterOrder)
					return player;
			}
			return null;
		}

		// Generic work has fairness groups rather than ordered player queues.
		// The global array uses unordered removal, so retain its order search.
		VDEP_SpawnRequestRecord next;
		foreach (VDEP_SpawnRequestRecord candidate : m_aRequests)
		{
			if (!candidate || !candidate.m_Request
				|| candidate.m_iOrder <= afterOrder)
			{
				continue;
			}
			if (!VDEP_SpawnBatchMath.AreRequestsCompatible(
				request,
				candidate.m_Request))
			{
				continue;
			}
			if (!next || candidate.m_iOrder < next.m_iOrder)
				next = candidate;
		}
		return next;
	}

	protected float GetFirstBatchEligibleAt(VDEP_SpawnRequestRecord record)
	{
		VDEP_SpawnRequest request = record.m_Request;
		if (request.m_bPlayerSpawnRequest)
			return record.m_fBatchEligibleAtMs;

		float earliest = float.MAX;
		foreach (VDEP_SpawnRequestRecord candidate : m_aRequests)
		{
			if (!candidate || !candidate.m_Request)
			{
				continue;
			}
			if (candidate.m_Request == request
				|| VDEP_SpawnBatchMath.AreRequestsCompatible(
					request,
					candidate.m_Request))
			{
				earliest = Math.Min(
					earliest,
					candidate.m_fBatchEligibleAtMs
				);
			}
		}
		return earliest;
	}

	protected float GetRecordAdmissionDueMs(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnSession scope,
		float now)
	{
		if (!record || !record.m_Request)
			return now + 1000;
		float due = Math.Max(
			record.m_fAttemptAfterMs,
			record.m_fBatchEligibleAtMs
		);
		VDEP_SpawnBatchPolicy policy = GetBatchPolicy(scope, record.m_Request);
		if (!policy || !policy.m_bEnabled || !record.m_Request.IsBatchCandidate()
			|| policy.m_iMaximumBatchSize <= 1 || due > now)
		{
			return due;
		}
		if (CountReadyBatchPeers(record, now, policy.m_iMaximumBatchSize)
			>= policy.m_iMaximumBatchSize
			|| IsPlayerBatchPrefixClosed(record, now))
		{
			return now;
		}
		float firstEligibleAt = GetFirstBatchEligibleAt(record);
		if (firstEligibleAt == float.MAX)
			return due;
		return Math.Max(
			due,
			VDEP_SpawnBatchMath.GetFixedDeadlineMs(
				firstEligibleAt,
				policy,
				record.m_Request
					.m_iMaximumEligibleQueueTimeOverrideMs
			)
		);
	}

	// Character failures are scoped to the head request, including repeated
	// stale selections. Successful selection alone must not reset this streak.
	// FIFO is retained until the head commits, is cancelled, or is replaced;
	// other team queues remain eligible throughout its bounded wait.
	protected void DeferCharacterPlacement(VDEP_SpawnRequestRecord record,
		VDEP_SpawnResult result, float now, bool capacity)
	{
		record.m_iPlacementFailureStreak = Math.Min(record.m_iPlacementFailureStreak + 1, 16);
		int maximum = GetNoValidPositionCooldownMs();
		if (capacity)
			maximum = GetCapacityCooldownMs();
		int initial = maximum;
		if (record.m_Request.m_ePacing == VDEP_ESpawnPacing.FRAME_PACED)
			initial = 1;
		int delay = VDEP_SpawnRetryPolicy.DelayMs(record.m_iPlacementFailureStreak, initial, maximum);
		DeferRequest(record, now + delay, result);
	}

	protected void DeferSessionForNoValidPosition(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnResult result,
		float now)
	{
		if (!scope || !record || !record.m_Request)
			return;

		VDEP_SpawnRequest request = record.m_Request;
		if (request.m_bPlayerSpawnRequest)
		{
			DeferCharacterPlacement(record, result, now, false);
			return;
		}
		int baseCooldownMs;
		int maximumCooldownMs;
		if (request.m_ePacing == VDEP_ESpawnPacing.FRAME_PACED)
		{
			// Frame-paced retries advance to a fresh deterministic candidate block.
			// Retry an isolated miss on the next frame so a protected placement wave
			// does not inherit the generic operational stall. Repeated
			// misses still grow exponentially to the bounded operational cooldown,
			// preventing an impossible layout from becoming a hot loop.
			baseCooldownMs = 1;
			maximumCooldownMs = GetNoValidPositionCooldownMs();
		}
		else
		{
			baseCooldownMs = Math.Max(
				GetOperationalRetryDelayMs(),
				GetNoValidPositionCooldownMs()
			);
			maximumCooldownMs = GetNoValidPositionCooldownMaxMs();
		}
		scope.m_iOperationalFailureStreak = Math.Min(
			scope.m_iOperationalFailureStreak + 1,
			16
		);
		int cooldownMs = VDEP_SpawnRetryPolicy.DelayMs(
			scope.m_iOperationalFailureStreak, baseCooldownMs, maximumCooldownMs);
		bool cooldownActive = scope.m_fOperationalCooldownUntilMs > now;
		if (!cooldownActive)
			scope.m_fOperationalCooldownSinceMs = now;
		scope.m_fOperationalCooldownUntilMs = Math.Max(
			scope.m_fOperationalCooldownUntilMs,
			now + cooldownMs
		);

		PrintFormat(
			"VDEP_SPAWN event=session_deferred arena=%1 session=%2 reason=NO_VALID_POSITION failureStreak=%3 cooldownMs=%4 pending=%5",
			request.m_sArenaKey,
			request.m_iSessionId,
			scope.m_iOperationalFailureStreak,
			cooldownMs,
			CountPendingForSession(request.m_sArenaKey, request.m_iSessionId),
			level: LogLevel.DEBUG
		);
		DeferRequest(record, scope.m_fOperationalCooldownUntilMs, result);
	}

	protected void EndExpiredOperationalCooldown(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequest request,
		float now)
	{
		if (!scope || !request || request.m_bPlayerSpawnRequest
			|| scope.m_fOperationalCooldownSinceMs <= 0
			|| scope.m_fOperationalCooldownUntilMs > now)
		{
			return;
		}

		PrintFormat(
			"VDEP_SPAWN event=session_retry_resumed arena=%1 session=%2 failureStreak=%3 deferredMs=%4",
			scope.m_sArenaKey,
			scope.m_iSessionId,
			scope.m_iOperationalFailureStreak,
			now - scope.m_fOperationalCooldownSinceMs,
			level: LogLevel.DEBUG
		);
		scope.m_fOperationalCooldownUntilMs = 0;
		scope.m_fOperationalCooldownSinceMs = 0;
	}

	protected void RecoverSessionFromNoValidPosition(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequest request,
		float now)
	{
		if (!scope || !request || request.m_bPlayerSpawnRequest
			|| scope.m_iOperationalFailureStreak <= 0)
		{
			return;
		}

		PrintFormat(
			"VDEP_SPAWN event=session_recovered arena=%1 session=%2 failures=%3",
			scope.m_sArenaKey,
			scope.m_iSessionId,
			scope.m_iOperationalFailureStreak,
			level: LogLevel.DEBUG
		);
		scope.m_fOperationalCooldownUntilMs = 0;
		scope.m_fOperationalCooldownSinceMs = 0;
		scope.m_iOperationalFailureStreak = 0;
	}

	protected void DeferTeamForCapacity(
		VDEP_SpawnRequestRecord record,
		VDEP_SpawnResult result,
		float now)
	{
		VDEP_SpawnRequest request = record.m_Request;
		if (request.m_bPlayerSpawnRequest)
		{
			DeferCharacterPlacement(record, result, now, true);
			return;
		}
		VDEP_SpawnTeamCooldown cooldown = GetOrCreateCooldown(request);
		if (cooldown.m_fDeferredSinceMs <= 0)
			cooldown.m_fDeferredSinceMs = now;
		int cooldownMs = GetCapacityCooldownMs();
		if (request.m_ePacing == VDEP_ESpawnPacing.FRAME_PACED)
		{
			cooldown.m_iFailureStreak = Math.Min(
				cooldown.m_iFailureStreak + 1,
				16
			);
			cooldownMs = VDEP_SpawnRetryPolicy.DelayMs(
				cooldown.m_iFailureStreak, 1, GetCapacityCooldownMs());
		}
		cooldown.m_fUntilMs = now + cooldownMs;
		if (cooldown.m_fLastDiagnosticMs <= 0
			|| now - cooldown.m_fLastDiagnosticMs
				>= Math.Max(m_iCapacityDiagnosticIntervalMs, 1000))
		{
			cooldown.m_fLastDiagnosticMs = now;
			PrintFormat(
				"VDEP_SPAWN event=team_deferred arena=%1 session=%2 team=%3 reason=CAPACITY_EXHAUSTED cooldownMs=%4 pending=%5",
				request.m_sArenaKey,
				request.m_iSessionId,
				request.m_sFairnessKey,
				cooldownMs,
				CountPendingForTeam(request),
				level: LogLevel.DEBUG
			);
		}
		DeferRequest(record, cooldown.m_fUntilMs, result);
	}

	protected void RecoverTeam(VDEP_SpawnRequest request, float now)
	{
		if (!request || request.m_bPlayerSpawnRequest)
			return;
		VDEP_SpawnTeamCooldown cooldown = FindCooldown(
			request.m_sArenaKey,
			request.m_iSessionId,
			GetCooldownKey(request)
		);
		if (!cooldown)
			return;

		if (cooldown.m_fDeferredSinceMs > 0)
		{
			PrintFormat(
				"VDEP_SPAWN event=team_recovered arena=%1 session=%2 team=%3 deferredMs=%4",
				request.m_sArenaKey,
				request.m_iSessionId,
				request.m_sFairnessKey,
				now - cooldown.m_fDeferredSinceMs,
				level: LogLevel.DEBUG
			);
		}
		m_aCooldowns.RemoveItem(cooldown);
	}

	protected void DeferRequest(
		VDEP_SpawnRequestRecord record,
		float attemptAfterMs,
		VDEP_SpawnResult result,
		bool materializerRetry = false)
	{
		if (!record || m_aRequests.Find(record) < 0)
			return;
		// The materializer retry limit counts only retries in a row.
		if (!materializerRetry)
			record.m_fMaterializerRetrySinceMs = -1;
		if (result)
		{
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
		}
		record.m_eState = VDEP_ESpawnRequestState.DEFERRED;
		record.m_fAttemptAfterMs = attemptAfterMs;
		Notify(record, VDEP_ESpawnRequestState.DEFERRED, result);
	}

	protected void Finish(
		VDEP_SpawnRequestRecord record,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (!record)
			return;
		int index = m_aRequests.Find(record);
		if (index < 0)
			return;
		if (result)
		{
			if (state == VDEP_ESpawnRequestState.CANCELLED)
			{
				result.m_eFailureDisposition =
					VDEP_ESpawnFailureDisposition.CANCELLED;
			}
			else if (state == VDEP_ESpawnRequestState.FAILED)
			{
				result.m_eFailureDisposition =
					VDEP_ESpawnFailureDisposition.TERMINAL;
			}
			else if (state == VDEP_ESpawnRequestState.COMMITTED)
			{
				RecoverSessionFromNoValidPosition(FindSession(record.m_Request.m_sArenaKey,
					record.m_Request.m_iSessionId), record.m_Request, GetTimeMs());
				result.m_eFailureDisposition =
					VDEP_ESpawnFailureDisposition.NONE;
			}
		}

		record.m_eState = state;
		RemoveFromPlayerQueue(record);
		m_aRequests.Remove(index);
		Notify(record, state, result);
	}

	protected void Notify(
		VDEP_SpawnRequestRecord record,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (record && record.m_AttemptBudget)
			record.m_AttemptBudget.ApplyTo(result);
		if (record && record.m_Request && record.m_Request.m_Observer)
		{
			record.m_Request.m_Observer.OnSpawnRequestStateChanged(
				record.m_Request.m_iRequestId,
				record.m_Request,
				state,
				result
			);
		}
	}

	protected void BuildAttemptAnchors(
		VDEP_SpawnSession scope,
		VDEP_SpawnParticipantSnapshot participants,
		notnull array<ref VDEP_SpawnAnchor> outAnchors)
	{
		outAnchors.Clear();
		set<IEntity> participantEntities = new set<IEntity>();
		if (participants)
		{
			foreach (VDEP_SpawnParticipant enemy : participants.m_aEnemies)
			{
				if (enemy && enemy.m_Entity)
					participantEntities.Insert(enemy.m_Entity);
			}
			foreach (VDEP_SpawnParticipant friendly : participants.m_aFriendlies)
			{
				if (friendly && friendly.m_Entity)
					participantEntities.Insert(friendly.m_Entity);
			}
			foreach (VDEP_SpawnParticipant occupant : participants.m_aOccupants)
			{
				if (occupant && occupant.m_Entity)
					participantEntities.Insert(occupant.m_Entity);
			}
		}
		foreach (VDEP_SpawnAnchor anchor : m_aAnchors)
		{
			if (!anchor || anchor.m_sArenaKey != scope.m_sArenaKey
				|| anchor.m_iSessionId != scope.m_iSessionId
				|| !anchor.m_Entity
				|| participantEntities.Contains(anchor.m_Entity)
				|| anchor.m_Entity.IsDeleted())
			{
				continue;
			}
			outAnchors.Insert(anchor);
		}
	}

	protected void PruneAnchors()
	{
		for (int index = m_aAnchors.Count() - 1; index >= 0; index--)
		{
			VDEP_SpawnAnchor anchor = m_aAnchors[index];
			if (!anchor || !IsLiveEntity(anchor.m_Entity)
				|| !FindSession(anchor.m_sArenaKey, anchor.m_iSessionId))
			{
				m_aAnchors.Remove(index);
			}
		}
	}

	protected bool IsLiveEntity(IEntity entity)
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

	protected VDEP_SpawnSession FindSession(
		string arenaKey,
		int sessionId)
	{
		foreach (VDEP_SpawnSession scope : m_aSessions)
		{
			if (scope && scope.m_sArenaKey == arenaKey
				&& scope.m_iSessionId == sessionId)
			{
				return scope;
			}
		}
		return null;
	}

	protected VDEP_SpawnRequestRecord FindRequest(int requestHandle)
	{
		foreach (VDEP_SpawnRequestRecord record : m_aRequests)
		{
			if (record && record.m_Request
				&& record.m_Request.m_iRequestId == requestHandle)
			{
				return record;
			}
		}
		return null;
	}

	protected bool RequestsSharePlayerQueue(
		VDEP_SpawnRequest first,
		VDEP_SpawnRequest second)
	{
		if (!first || !second || !first.m_bPlayerSpawnRequest
			|| !second.m_bPlayerSpawnRequest
			|| first.m_sArenaKey != second.m_sArenaKey
			|| first.m_iSessionId != second.m_iSessionId
			|| first.m_eAffiliation != second.m_eAffiliation)
		{
			return false;
		}
		if (first.m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS)
			return true;
		return first.m_sTeamKey == second.m_sTeamKey;
	}

	protected VDEP_SpawnPlayerQueue FindPlayerQueue(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequest request)
	{
		if (!scope || !scope.m_aPlayerQueues || !request
			|| !request.m_bPlayerSpawnRequest)
		{
			return null;
		}
		foreach (VDEP_SpawnPlayerQueue queue : scope.m_aPlayerQueues)
		{
			if (queue && queue.Matches(request))
				return queue;
		}
		return null;
	}

	protected void AddToPlayerQueue(
		VDEP_SpawnSession scope,
		VDEP_SpawnRequestRecord record)
	{
		if (!scope || !record || !record.m_Request
			|| !record.m_Request.m_bPlayerSpawnRequest)
		{
			return;
		}

		VDEP_SpawnPlayerQueue queue = FindPlayerQueue(scope, record.m_Request);
		if (!queue)
		{
			queue = new VDEP_SpawnPlayerQueue();
			queue.m_eAffiliation = record.m_Request.m_eAffiliation;
			if (!record.m_Request.IsTeamless())
				queue.m_sTeamKey = record.m_Request.m_sTeamKey;
			scope.m_aPlayerQueues.Insert(queue);
		}
		queue.m_aRecords.Insert(record);
	}

	protected void RemoveFromPlayerQueue(VDEP_SpawnRequestRecord record)
	{
		if (!record || !record.m_Request
			|| !record.m_Request.m_bPlayerSpawnRequest)
		{
			return;
		}
		VDEP_SpawnSession scope = FindSession(
			record.m_Request.m_sArenaKey,
			record.m_Request.m_iSessionId
		);
		VDEP_SpawnPlayerQueue queue = FindPlayerQueue(scope, record.m_Request);
		if (!queue)
			return;
		int index = queue.m_aRecords.Find(record);
		// Unordered removal swaps the newest request into this slot, breaking
		// FIFO and fragmenting the next compatible batch after a commit.
		if (index >= 0)
			queue.m_aRecords.RemoveOrdered(index);
	}

	protected VDEP_SpawnRequestRecord GetPlayerQueueHead(
		VDEP_SpawnPlayerQueue queue)
	{
		if (!queue || !queue.m_aRecords)
			return null;
		while (!queue.m_aRecords.IsEmpty())
		{
			VDEP_SpawnRequestRecord head = queue.m_aRecords[0];
			if (head && head.m_Request && m_aRequests.Find(head) >= 0)
				return head;
			queue.m_aRecords.RemoveOrdered(0);
		}
		return null;
	}

	protected VDEP_SpawnPlayerQueue FindPlayerQueueForRecord(
		VDEP_SpawnRequestRecord record)
	{
		if (!record || !record.m_Request)
			return null;
		VDEP_SpawnSession scope = FindSession(
			record.m_Request.m_sArenaKey,
			record.m_Request.m_iSessionId
		);
		return FindPlayerQueue(scope, record.m_Request);
	}

	protected VDEP_SpawnRequestRecord FindPendingByIdentity(
		VDEP_SpawnRequest request)
	{
		foreach (VDEP_SpawnRequestRecord record : m_aRequests)
		{
			if (record && record.m_Request
				&& record.m_Request.HasSameIdentity(request))
			{
				return record;
			}
		}
		return null;
	}

	// A capacity deferral records "this destination cannot take anyone right
	// now". For an automatic request that is a property of the whole effective
	// area, so the queue backs off together. An exact-pad request has no such
	// breadth: the verdict belongs to one pad, and letting it suppress admission
	// for the queue's other pads breaks the blocked-pad retry this service
	// promises, starving every pad behind the blocked one.
	protected string GetCooldownKey(VDEP_SpawnRequest request)
	{
		if (request.UsesExactPadConstraint())
		{
			return string.Format(
				"%1#pad:%2",
				request.m_sFairnessKey,
				request.m_sRequiredPadKey
			);
		}

		return request.m_sFairnessKey;
	}

	protected VDEP_SpawnTeamCooldown GetOrCreateCooldown(
		VDEP_SpawnRequest request)
	{
		string cooldownKey = GetCooldownKey(request);
		VDEP_SpawnTeamCooldown cooldown = FindCooldown(
			request.m_sArenaKey,
			request.m_iSessionId,
			cooldownKey
		);
		if (cooldown)
			return cooldown;

		cooldown = new VDEP_SpawnTeamCooldown();
		cooldown.m_sArenaKey = request.m_sArenaKey;
		cooldown.m_iSessionId = request.m_iSessionId;
		cooldown.m_sFairnessKey = cooldownKey;
		m_aCooldowns.Insert(cooldown);
		return cooldown;
	}

	protected VDEP_SpawnTeamCooldown FindCooldown(
		string arenaKey,
		int sessionId,
		string fairnessKey)
	{
		foreach (VDEP_SpawnTeamCooldown cooldown : m_aCooldowns)
		{
			if (cooldown && cooldown.m_sArenaKey == arenaKey
				&& cooldown.m_iSessionId == sessionId
				&& cooldown.m_sFairnessKey == fairnessKey)
			{
				return cooldown;
			}
		}
		return null;
	}

	protected int CountPendingForTeam(VDEP_SpawnRequest request)
	{
		int count;
		foreach (VDEP_SpawnRequestRecord record : m_aRequests)
		{
			if (record && record.m_Request
				&& record.m_Request.m_sArenaKey == request.m_sArenaKey
				&& record.m_Request.m_iSessionId == request.m_iSessionId
				&& record.m_Request.m_sFairnessKey == request.m_sFairnessKey)
			{
				count++;
			}
		}
		return count;
	}

	protected int CountPendingForSession(string arenaKey, int sessionId)
	{
		int count;
		foreach (VDEP_SpawnRequestRecord record : m_aRequests)
		{
			if (record && record.m_Request
				&& record.m_Request.m_sArenaKey == arenaKey
				&& record.m_Request.m_iSessionId == sessionId)
			{
				count++;
			}
		}
		return count;
	}

	protected bool HasPendingFramePacedRequest()
	{
		foreach (VDEP_SpawnRequestRecord record : m_aRequests)
		{
			if (record && record.m_Request
				&& record.m_Request.m_ePacing
					== VDEP_ESpawnPacing.FRAME_PACED)
			{
				return true;
			}
		}
		return false;
	}

	protected int CountPendingFramePacedRequests()
	{
		int count;
		foreach (VDEP_SpawnRequestRecord record : m_aRequests)
		{
			if (record && record.m_Request
				&& record.m_Request.m_ePacing
					== VDEP_ESpawnPacing.FRAME_PACED)
			{
				count++;
			}
		}
		return count;
	}

	protected int GetNextEligibilityDelayMs(float now)
	{
		float earliest = float.MAX;
		foreach (VDEP_SpawnSession scope : m_aSessions)
		{
			if (!scope || !scope.m_bActive)
				continue;

			// Every character queue contributes only its head. A delayed head therefore
			// cannot be bypassed by later teammates, while another queue may still
			// provide the earliest runnable work.
			foreach (VDEP_SpawnPlayerQueue playerQueue : scope.m_aPlayerQueues)
			{
				VDEP_SpawnRequestRecord playerHead = GetPlayerQueueHead(
					playerQueue
				);
				if (!playerHead)
					continue;
				earliest = Math.Min(
					earliest,
					GetRecordAdmissionDueMs(playerHead, scope, now)
				);
			}

			// Generic work contributes every request. Fairness groups affect which
			// eligible request runs next, not when the worker must wake.
			foreach (VDEP_SpawnRequestRecord record : m_aRequests)
			{
				if (!record || !record.m_Request
					|| record.m_Request.m_bPlayerSpawnRequest
					|| record.m_Request.m_sArenaKey != scope.m_sArenaKey
					|| record.m_Request.m_iSessionId
						!= scope.m_iSessionId)
				{
					continue;
				}

				float due = GetRecordAdmissionDueMs(record, scope, now);
				VDEP_SpawnTeamCooldown cooldown = FindCooldown(
					record.m_Request.m_sArenaKey,
					record.m_Request.m_iSessionId,
					record.m_Request.m_sFairnessKey
				);
				if (cooldown)
					due = Math.Max(due, cooldown.m_fUntilMs);
				if (scope.m_fOperationalCooldownUntilMs > due)
					due = scope.m_fOperationalCooldownUntilMs;
				earliest = Math.Min(earliest, due);
			}
		}

		if (earliest == float.MAX)
			return 1000;
		return Math.Max((int)Math.Ceil(earliest - now), 0);
	}

	protected void RemoveSessionAnchors(string arenaKey, int sessionId)
	{
		for (int index = m_aAnchors.Count() - 1; index >= 0; index--)
		{
			VDEP_SpawnAnchor anchor = m_aAnchors[index];
			if (!anchor || (anchor.m_sArenaKey == arenaKey
				&& anchor.m_iSessionId == sessionId))
			{
				m_aAnchors.Remove(index);
			}
		}
	}

	protected void RemoveSessionCooldowns(string arenaKey, int sessionId)
	{
		for (int index = m_aCooldowns.Count() - 1; index >= 0; index--)
		{
			VDEP_SpawnTeamCooldown cooldown = m_aCooldowns[index];
			if (!cooldown || (cooldown.m_sArenaKey == arenaKey
				&& cooldown.m_iSessionId == sessionId))
			{
				m_aCooldowns.Remove(index);
			}
		}
	}

	protected void CancelAll(VDEP_ESpawnFailure failure, string detail)
	{
		// Terminal observers can synchronously remove peers from the live queue.
		array<ref VDEP_SpawnRequestRecord> requests = {};
		foreach (VDEP_SpawnRequestRecord pending : m_aRequests)
			requests.Insert(pending);
		for (int index = requests.Count() - 1; index >= 0; index--)
		{
			VDEP_SpawnRequestRecord record = requests[index];
			if (!record || !record.m_Request)
			{
				m_aRequests.RemoveItem(record);
				continue;
			}
			Finish(record, VDEP_ESpawnRequestState.CANCELLED,
				VDEP_SpawnResult.CreateFailure(record.m_Request, failure, detail));
		}
	}

	protected void MergeStructuredSelectionMetrics(
		VDEP_SpawnResult destination,
		VDEP_SpawnResult source)
	{
		if (!destination || !source || destination == source)
			return;
		destination.m_Diagnostics.Accumulate(source.m_Diagnostics);
	}

	protected void LogStructuredAttemptTelemetry(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		string outcome)
	{
		if (!request || !result)
			return;
		LogLevel level = LogLevel.DEBUG;
		if (result.GetFailureDisposition() == VDEP_ESpawnFailureDisposition.TERMINAL || result.m_eFailure == VDEP_ESpawnFailure.MATERIALIZER_FATAL)
			level = LogLevel.ERROR;
		if (!m_bPerformanceTelemetry)
		{
			PrintFormat("VDEP_SPAWN event=placement_attempt requestId=%1 arena=%2 session=%3 team=%4 outcome=%5 position=%6 failure=%7 detail=%8",
				request.m_iRequestId, request.m_sArenaKey, request.m_iSessionId, request.m_sTeamKey,
				outcome, result.m_vPosition, typename.EnumToString(VDEP_ESpawnFailure, result.m_eFailure), result.m_sDetail, level: level);
			return;
		}
		float allyThreshold;
		if (result.m_eAllySeparation
			== VDEP_EAllySeparationTier.PREFERRED)
		{
			allyThreshold =
				request.m_AllySeparation.m_fPreferredDistance;
		}
		else if (result.m_eAllySeparation
			== VDEP_EAllySeparationTier.RELAXED)
		{
			allyThreshold =
				request.m_AllySeparation.m_fRelaxedDistance;
		}

		string checkpoint = string.Format(
			"VDEP_SPAWN event=placement_attempt requestId=%1 phase=%2 pacing=%3 arena=%4 session=%5 team=%6 outcome=%7 selectionAttempt=%8 timing=%9",
			request.m_iRequestId,
			request.m_sPhaseLabel,
			typename.EnumToString(VDEP_ESpawnPacing, request.m_ePacing),
			request.m_sArenaKey,
			request.m_iSessionId,
			request.m_sTeamKey,
			outcome,
			request.m_iSelectionAttempt,
			typename.EnumToString(VDEP_ESpawnTiming, request.m_eTiming)
		);
		checkpoint += string.Format(
			" nearestEnemyXZ=%1 enemyTier=%2 nearestAllyXZ=%3 allyTier=%4 allyThreshold=%5 positionSource=%6",
			result.m_fAchievedEnemyDistance,
			typename.EnumToString(
				VDEP_EEnemySafetyTier,
				result.m_eEnemySafety
			),
			result.m_fAchievedFriendlyDistance,
			typename.EnumToString(
				VDEP_EAllySeparationTier,
				result.m_eAllySeparation
			),
			allyThreshold,
			typename.EnumToString(
				VDEP_ESpawnPositionSource,
				result.m_ePositionSource
			)
		);
		checkpoint += string.Format(
			" physicalValidations=%1 candidates=%2 generationAttempts=%3 candidateBudgetHit=%4 candidateBuildMs=%5 physicalValidationMs=%6",
			result.m_Diagnostics.m_iPhysicalValidationCount,
			result.m_Diagnostics.m_iCandidateCount,
			result.m_Diagnostics.m_iGenerationAttemptCount,
			result.m_Diagnostics.m_bCandidateBuildBudgetReached,
			result.m_Diagnostics.m_fCandidateBuildTimeMs,
			result.m_Diagnostics.m_fPhysicalValidationTimeMs
		);
		checkpoint += string.Format(
			" areaQueryMs=%1 participantCollectionMs=%2 anchorBuildMs=%3 solverMs=%4",
			result.m_Diagnostics.m_fAreaQueryTimeMs,
			result.m_Diagnostics.m_fParticipantCollectionTimeMs,
			result.m_Diagnostics.m_fAnchorBuildTimeMs,
			result.m_Diagnostics.m_fSolverTimeMs
		);
		int frameGap = -1;
		if (result.m_Diagnostics.m_iSelectionFrame >= 0
			&& result.m_Diagnostics.m_iMaterializationFrame >= 0)
		{
			frameGap = result.m_Diagnostics.m_iMaterializationFrame
				- result.m_Diagnostics.m_iSelectionFrame;
		}
		checkpoint += string.Format(
			" placementMs=%1 materializationMs=%2 finalValidationMs=%3 selectionFrame=%4 materializationFrame=%5 frameGap=%6",
			result.m_Diagnostics.m_fPlacementTimeMs,
			result.m_Diagnostics.m_fMaterializationTimeMs,
			result.m_Diagnostics.m_fFinalValidationTimeMs,
			result.m_Diagnostics.m_iSelectionFrame,
			result.m_Diagnostics.m_iMaterializationFrame,
			frameGap
		);
		checkpoint += string.Format(
			" failure=%1 failureDisposition=%2 detail=%3 position=%4",
			typename.EnumToString(VDEP_ESpawnFailure, result.m_eFailure),
			typename.EnumToString(
				VDEP_ESpawnFailureDisposition,
				result.m_eFailureDisposition
			),
			result.m_sDetail,
			result.m_vPosition
		);
		checkpoint += string.Format(
			" containmentRejected=%1 exclusionRejected=%2 groundRejected=%3 friendlySpacingRejected=%4 friendlyFloorRejected=%5 occupancyRejected=%6",
			result.m_Diagnostics.m_iContainmentRejected,
			result.m_Diagnostics.m_iExclusionRejected,
			result.m_Diagnostics.m_iGroundRejected,
			result.m_Diagnostics.m_iFriendlySpacingRejected,
			result.m_Diagnostics.m_iFriendlyFloorRejected,
			result.m_Diagnostics.m_iOccupancyRejected
		);
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		int frameNumber = -1;
		if (world)
			frameNumber = world.GetFrameNumber();
		checkpoint += string.Format(
			" fps10=%1 frameTime10Ms=%2 frame=%3",
			System.GetFPS(),
			System.GetFrameTimeS() * 1000,
			frameNumber
		);
		Print(checkpoint, level);
	}

	protected void LogPerformanceWindow(string reason)
	{
		if (!m_bPerformanceTelemetry)
			return;
		if (m_iPerformanceFrameCount <= 0)
		{
			ResetPerformanceWindow();
			return;
		}

		float averageFrameMs = m_fPerformanceFrameTotalMs
			/ m_iPerformanceFrameCount;
		float averageWorkerMs;
		if (m_iPerformanceWorkerCount > 0)
		{
			averageWorkerMs = m_fPerformanceWorkerTotalMs
				/ m_iPerformanceWorkerCount;
		}
		float averageMaterializationJobMs;
		if (m_iPerformanceMaterializationJobCount > 0)
		{
			averageMaterializationJobMs =
				m_fPerformanceMaterializationJobTotalMs
					/ m_iPerformanceMaterializationJobCount;
		}
		string checkpoint = string.Format(
			"VDEP_SPAWN_PERF event=frame_window reason=%1 arena=%2 session=%3 phase=%4 frames=%5 fps10=%6 frameTime10Ms=%7 frameAverageMs=%8 frameMaximumMs=%9",
			reason,
			m_sPerformanceArena,
			m_iPerformanceMatchSequence,
			m_sPerformancePhase,
			m_iPerformanceFrameCount,
			System.GetFPS(),
			System.GetFrameTimeS() * 1000,
			averageFrameMs,
			m_fPerformanceFrameMaximumMs
		);
		checkpoint += string.Format(
			" framesOver16_7=%1 framesOver33_3=%2 framesOver50=%3 framesOver100=%4 workerAttempts=%5 workerAverageMs=%6 workerMaximumMs=%7 workerTotalMs=%8",
			m_iPerformanceFramesOverBudget,
			m_iPerformanceFramesOver33Ms,
			m_iPerformanceFramesOver50Ms,
			m_iPerformanceFramesOver100Ms,
			m_iPerformanceWorkerCount,
			averageWorkerMs,
			m_fPerformanceWorkerMaximumMs,
			m_fPerformanceWorkerTotalMs
		);
		checkpoint += string.Format(
			" materializationJobs=%1 materializationJobAverageMs=%2 materializationJobMaximumMs=%3 materializationJobTotalMs=%4",
			m_iPerformanceMaterializationJobCount,
			averageMaterializationJobMs,
			m_fPerformanceMaterializationJobMaximumMs,
			m_fPerformanceMaterializationJobTotalMs
		);
		checkpoint += string.Format(
			" pending=%1 pendingInitial=%2 memoryAllocations=%3 memoryKB=%4",
			m_aRequests.Count(),
			CountPendingFramePacedRequests(),
			System.MemoryAllocationCount(),
			System.MemoryAllocationKB()
		);
		Print(checkpoint, LogLevel.DEBUG);
		ResetPerformanceWindow();
	}

	protected void ResetPerformanceWindow()
	{
		m_fPerformanceWindowStartedAtMs = System.GetTickCount();
		m_iPerformanceFrameCount = 0;
		m_fPerformanceFrameTotalMs = 0;
		m_fPerformanceFrameMaximumMs = 0;
		m_iPerformanceFramesOverBudget = 0;
		m_iPerformanceFramesOver33Ms = 0;
		m_iPerformanceFramesOver50Ms = 0;
		m_iPerformanceFramesOver100Ms = 0;
		m_iPerformanceWorkerCount = 0;
		m_fPerformanceWorkerTotalMs = 0;
		m_fPerformanceWorkerMaximumMs = 0;
		m_iPerformanceMaterializationJobCount = 0;
		m_fPerformanceMaterializationJobTotalMs = 0;
		m_fPerformanceMaterializationJobMaximumMs = 0;
	}

	protected float GetProfileTimeMs()
	{
		return System.GetTickCount();
	}

	protected float GetTimeMs()
	{
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		if (!world)
			return 0;

		return world.GetWorldTime();
	}

	protected int GetMinimumAttemptIntervalMs()
	{
		return Math.Max(m_iMinimumAttemptIntervalMs, 50);
	}

	protected int GetCapacityCooldownMs()
	{
		return Math.Max(m_iCapacityCooldownMs, 100);
	}

	protected int GetNoValidPositionCooldownMs()
	{
		return Math.Max(m_iNoValidPositionCooldownMs, 100);
	}

	protected int GetNoValidPositionCooldownMaxMs()
	{
		return Math.Max(
			m_iNoValidPositionCooldownMaxMs,
			GetNoValidPositionCooldownMs()
		);
	}

	protected int GetTransientRetryDelayMs()
	{
		return Math.Max(m_iTransientRetryDelayMs, 100);
	}

	protected int GetOperationalRetryDelayMs()
	{
		return Math.Max(m_iOperationalRetryDelayMs, 1000);
	}
}
