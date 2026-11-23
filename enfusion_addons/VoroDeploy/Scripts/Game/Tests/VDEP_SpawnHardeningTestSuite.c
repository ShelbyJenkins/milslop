// Adversarial regressions. Instrumented components are installed only in the
// geometry validation world; ordinary worlds use the production components.
[ComponentEditorProps(category: "GameScripted/VoroDeploy/Validation")]
class VDEP_HardeningGeometryClass : VDEP_SpawnGeometryComponentClass
{
}

class VDEP_HardeningGeometry : VDEP_SpawnGeometryComponent
{
	bool m_bForceSpentBuildBudget;
	int m_iPhysicalChecks;
	int m_iForceCandidateStopAt;

	override protected bool TryAddStructuredCandidate(VDEP_StructuredSpawnSelectionContext context,
		vector position, bool fallbackAnchor, bool regularCandidate,
		VDEP_EffectiveSpawnRegionQuery spotRegion = null)
	{
		bool added = super.TryAddStructuredCandidate(context, position, fallbackAnchor, regularCandidate, spotRegion);
		if (m_iForceCandidateStopAt > 0 && context.m_Result.m_Diagnostics.m_iGenerationAttemptCount >= m_iForceCandidateStopAt)
			context.m_iCandidateBuildStartedAtTick = System.GetTickCount() - context.m_iCandidateBuildBudgetMs - 1;
		return added;
	}

	override protected void BuildStructuredCandidatePool(VDEP_StructuredSpawnSelectionContext context)
	{
		if (m_bForceSpentBuildBudget)
			context.m_iCandidateBuildStartedAtTick = System.GetTickCount() - context.m_iCandidateBuildBudgetMs - 1;
		super.BuildStructuredCandidatePool(context);
	}

	override protected bool ValidateBoundedStructuredCandidate(
		VDEP_StructuredSpawnSelectionContext context, VDEP_StructuredSpawnCandidate candidate)
	{
		int before = context.m_Result.m_Diagnostics.m_iPhysicalValidationCount;
		bool valid = super.ValidateBoundedStructuredCandidate(context, candidate);
		m_iPhysicalChecks += context.m_Result.m_Diagnostics.m_iPhysicalValidationCount - before;
		return valid;
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy/Validation")]
class VDEP_HardeningServiceClass : VDEP_SpawnServiceComponentClass
{
}

class VDEP_HardeningService : VDEP_SpawnServiceComponent
{
	bool m_bUseTestClock;
	int m_iTestFrame;
	float m_fTestProfileTimeMs;

	override protected int GetCurrentFrameNumber()
	{
		if (m_bUseTestClock)
			return m_iTestFrame;
		return super.GetCurrentFrameNumber();
	}

	override protected float GetProfileTimeMs()
	{
		if (m_bUseTestClock)
			return m_fTestProfileTimeMs;
		return super.GetProfileTimeMs();
	}

	void BeginPacingClockForTests()
	{
		m_iTestFrame = GetCurrentFrameNumber() + 1;
		m_fTestProfileTimeMs = 1000;
		m_bUseTestClock = true;
	}

	void EndPacingClockForTests()
	{
		m_bUseTestClock = false;
		// Synthetic frame numbers must not leak into the live fixture scheduler.
		m_iWorkerDeferredThroughFrame = -1;
	}

	bool PerformanceLoggingForTests() { return m_bPerformanceTelemetry; }
	bool WorkerScheduledForTests() { return m_bWorkerScheduled; }
	bool WorkerKeepsOrdinaryPacingForTests()
	{
		return m_bWorkerScheduled
			&& m_fWorkerDueAtMs >= m_fLastAttemptAtMs + GetMinimumAttemptIntervalMs();
	}
	VDEP_SpawnRequestRecord RecordForTests(int handle) { return FindRequest(handle); }
	VDEP_SpawnResult SelectedForTests() { return m_PendingFramePacedResult; }
	void SelectForTests(int handle) { ProcessRecord(FindRequest(handle), GetTimeMs()); }
	void SetFrameBatchLimitForTests(int limit) { m_iMaximumFramePacedBatchSize = limit; }

	float DeferPlacementForTests(int handle, bool capacity)
	{
		VDEP_SpawnRequestRecord record = FindRequest(handle);
		VDEP_SpawnRequest request = record.m_Request;
		VDEP_SpawnResult failure = VDEP_SpawnResult.CreateFailure(request, VDEP_ESpawnFailure.NO_VALID_POSITION);
		float now = GetTimeMs();
		if (capacity)
			DeferTeamForCapacity(record, failure, now);
		else
			DeferSessionForNoValidPosition(FindSession(request.m_sArenaKey, request.m_iSessionId), record, failure, now);
		return record.m_fAttemptAfterMs - now;
	}

	void ConfigureSessionForTests(int session, VDEP_SpawnArenaConfig config)
	{
		FindSession("test-arena", session).m_ArenaConfig = config;
	}

	int BatchLimitForTests(int session, VDEP_SpawnRequest request)
	{
		return GetBatchPolicy(FindSession("test-arena", session), request).m_iMaximumBatchSize;
	}
}

class VDEP_HardeningProvider : VDEP_TestMutableParticipantProvider
{
	VDEP_ESpawnParticipantOutcome m_eOutcome = VDEP_ESpawnParticipantOutcome.READY;
	int Collections() { return m_iCollectCount; }
	override VDEP_ESpawnParticipantOutcome Collect(VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea, out VDEP_SpawnParticipantSnapshot snapshot)
	{
		if (m_eOutcome != VDEP_ESpawnParticipantOutcome.READY)
			return m_eOutcome;
		return super.Collect(request, effectiveArea, snapshot);
	}
}

// Controlled costs exercise the real staged job and worker without sleeping.
class VDEP_HardeningTimedProvider : VDEP_HardeningProvider
{
	VDEP_HardeningService m_Service;
	float m_fCostMs;
	override VDEP_ESpawnParticipantOutcome Collect(VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea, out VDEP_SpawnParticipantSnapshot snapshot)
	{
		m_Service.m_fTestProfileTimeMs += m_fCostMs;
		return super.Collect(request, effectiveArea, snapshot);
	}
}

class VDEP_HardeningTimedMaterializer : VDEP_SpawnMaterializer
{
	VDEP_HardeningService m_Service;
	IEntity m_Entity;
	float m_fCostMs;
	override VDEP_ESpawnMaterializeOutcome Materialize(VDEP_SpawnRequest request,
		VDEP_SpawnResult result, out IEntity committedEntity)
	{
		m_Service.m_fTestProfileTimeMs += m_fCostMs;
		committedEntity = m_Entity;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}
}

class VDEP_HardeningTimedObserver : VDEP_TestQueueObserver
{
	VDEP_HardeningService m_Service;
	float m_fCostMs;
	override void OnSpawnRequestStateChanged(int requestHandle, VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		if (state == VDEP_ESpawnRequestState.COMMITTED)
			m_Service.m_fTestProfileTimeMs += m_fCostMs;
		super.OnSpawnRequestStateChanged(requestHandle, request, state, result);
	}
}

class VDEP_SpawnHardeningTestSuite
{
	static VDEP_SpawnRequest Request(IEntity owner, string key, int session)
	{
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(key, "test-arena", session, "hardening-team",
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
			new VDEP_TestQueueParticipantProvider(), new VDEP_TestQueueMaterializer(owner), new VDEP_TestQueueObserver());
		request.m_bPlayerSpawnRequest = true;
		request.m_bAllowBatching = false;
		request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		return request;
	}

	static VDEP_EffectiveSpawnAreaQuery Query(VDEP_PlayArea area)
	{
		area.BeginQuery();
		VDEP_EffectiveSpawnAreaQuery query = new VDEP_EffectiveSpawnAreaQuery();
		query.m_Area = area;
		query.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.DISABLED;
		query.m_eStatus = VDEP_ETeamSpawnAreaStatus.OVERALL_ONLY;
		return query;
	}

	static void RunAll(IEntity owner)
	{
		VDEP_GeometryTestState state = new VDEP_GeometryTestState();
		VDEP_HardeningGeometry geometry = VDEP_HardeningGeometry.Cast(owner.FindComponent(VDEP_SpawnGeometryComponent));
		VDEP_HardeningService service = VDEP_HardeningService.Cast(owner.FindComponent(VDEP_SpawnServiceComponent));
		state.Check(geometry && service && service.IsReady(), "hardening components ready");
		if (geometry && service && service.IsReady())
		{
			TestFixedSeeds(owner, geometry, state);
			TestInconclusiveSearch(owner, geometry, service, state);
			TestRetryIsolation(owner, service, state);
			TestLateProvider(owner, service, state);
			TestSharedBudget(owner, geometry, service, state);
			TestFrameBatchCap(owner, service, state);
			TestExpensiveSpawnYield(owner, service, state);
			VDEP_NarrowPlacementTestSuite.Run(owner, geometry, state);
		}
		PrintFormat("VDEP_HARDENING_TEST event=complete passed=%1 failed=%2", state.Passed, state.Failed);
	}

	static void TestFixedSeeds(IEntity owner, VDEP_HardeningGeometry geometry, VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaCircle area = new VDEP_PlayAreaCircle();
		area.SetCentre(geometry.GetPlayArea().GetCentre());
		area.SetRadius(50);
		VDEP_EffectiveSpawnAreaQuery query = Query(area);
		for (int i = 0; i < 16; i++)
		{
			int gridX = i % 4;
			int gridZ = i / 4;
			query.m_aInteriorSeeds.Insert(area.GetCentre() + Vector(gridX * 3 - 4.5, 0, gridZ * 3 - 4.5));
		}
		VDEP_SpawnRequest request = Request(owner, "hardening-seeds", 9100);
		VDEP_SpawnParticipantSnapshot participants = new VDEP_SpawnParticipantSnapshot();
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_GroundValidator validator = geometry.GetGroundValidatorForTests();
		validator.BeginCapturedCandidateRejectionForTests(16);
		// Prime the rejection seam with exactly the fixed seeds, not whichever
		// generated points happen to rank first in the implementation under test.
		foreach (vector seed : query.m_aInteriorSeeds)
		{
			VDEP_SpawnResult blocked;
			geometry.ResolveExactSpawnPositionNow(request, participants, query, anchors,
				seed, VDEP_ESpawnPositionSource.GENERATED, "", Vector(0, 0, 1), blocked);
		}
		bool resolved;
		VDEP_SpawnResult result;
		for (int attempt = 1; attempt <= 4 && !resolved; attempt++)
		{
			request.m_iSelectionAttempt = attempt;
			resolved = geometry.ResolveSpawnRequestNow(request, participants, query, anchors, result);
		}
		state.Check(resolved, "blocked fixed seeds cannot starve generated placements");
		state.Check(result.m_Diagnostics.m_iCandidateCount <= 16
			&& result.m_Diagnostics.m_iPhysicalValidationCount <= 6, "fresh sampling retains bounded pools and physical checks");
		validator.EndCapturedCandidateRejectionForTests();
	}

	static void TestInconclusiveSearch(IEntity owner, VDEP_HardeningGeometry geometry,
		VDEP_HardeningService service, VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaCircle small = new VDEP_PlayAreaCircle();
		small.SetCentre(geometry.GetPlayArea().GetCentre());
		small.SetRadius(8);
		VDEP_EffectiveSpawnAreaQuery query = Query(small);
		VDEP_SpawnParticipantSnapshot full = new VDEP_SpawnParticipantSnapshot();
		full.m_aOccupants.Insert(new VDEP_SpawnParticipant(null, small.GetCentre(), 20, 0.25, "blocker"));
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnRequest request = Request(owner, "hardening-budget", 9101);
		geometry.m_bForceSpentBuildBudget = true;
		VDEP_SpawnResult result;
		geometry.ResolveSpawnRequestNow(request, full, query, anchors, result);
		state.Check(result.m_eFailure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED,
			"spent build budget is inconclusive, never evidence of a full area");
		VDEP_SpawnParticipantSnapshot empty = new VDEP_SpawnParticipantSnapshot();
		bool emptyResolved = geometry.ResolveSpawnRequestNow(request, empty, query, anchors, result);
		state.Check(emptyResolved, "an expensive empty area still gets a fresh usable sample");

		VDEP_ESpawnFailure failure;
		service.OpenSession("test-arena", 9101, failure);
		VDEP_TeamSpawnRegionBinding region = new VDEP_TeamSpawnRegionBinding();
		region.ConfigureForTests("hardening-region", small);
		array<ref VDEP_TeamSpawnRegionBinding> regions = {region};
		VDEP_TeamSpawnAreaBinding binding = new VDEP_TeamSpawnAreaBinding();
		binding.ConfigureForTests("hardening-team", regions, VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {binding};
		VDEP_SpawnArenaConfig config = new VDEP_SpawnArenaConfig();
		config.ConfigureForTests("test-arena", VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND, bindings);
		service.ConfigureSessionForTests(9101, config);
		vector centre = small.GetCentre();
		small.SetRadius(0);
		state.Check(service.GetSpawnAreaAvailability(request) == VDEP_ESpawnAreaAvailability.UNKNOWN
			&& service.GetSurfaceAreaAvailability(request) == VDEP_ESpawnAreaAvailability.UNKNOWN,
			"invalid region data cannot close respawns or eliminate a ship");
		small.SetRadius(8);
		small.SetCentre(centre + Vector(1000000, 0, 0));
		state.Check(service.GetSpawnAreaAvailability(request) == VDEP_ESpawnAreaAvailability.UNUSABLE
			&& service.GetSurfaceAreaAvailability(request) == VDEP_ESpawnAreaAvailability.UNUSABLE,
			"a valid region entirely outside the boundary loses its spawn route");
		small.SetCentre(centre);
		state.Check(service.GetSpawnAreaAvailability(request) == VDEP_ESpawnAreaAvailability.USABLE,
			"route availability recovers with the region");
		VDEP_HardeningProvider provider = new VDEP_HardeningProvider();
		provider.SetBlocker(small.GetCentre(), 20);
		request.m_ParticipantProvider = provider;
		VDEP_TestQueueObserver observer = VDEP_TestQueueObserver.Cast(request.m_Observer);
		int handle;
		service.Enqueue(request, handle, failure);
		bool usedFallback;
		for (int retry = 0; retry < 8 && !service.SelectedForTests(); retry++)
			service.SelectForTests(handle);
		VDEP_SpawnResult selected = service.SelectedForTests();
		if (selected)
			usedFallback = selected.m_bOverallCapacityFallbackApplied;
		state.Check(usedFallback, "persistent primary budget exhaustion reaches configured overall fallback");
		if (selected)
			service.ExecutePendingFramePacedMaterializationForTests();
		state.Check(observer.m_iCommittedCount == 1, "overall fallback passes fresh final validation and commits");
		service.CloseSession("test-arena", 9101);
		geometry.m_bForceSpentBuildBudget = false;

		// Physical checks can also spend the whole pass. The fallback must get
		// its own next attempt, rather than repeatedly losing its budget to the
		// primary route. Every request still permits only one selection check.
		service.OpenSession("test-arena", 9106, failure);
		service.ConfigureSessionForTests(9106, config);
		VDEP_SpawnRequest oneCheck = Request(owner, "hardening-fallback-next-pass", 9106);
		oneCheck.m_iMaximumPhysicalValidations = 1;
		service.Enqueue(oneCheck, handle, failure);
		VDEP_GroundValidator validator = geometry.GetGroundValidatorForTests();
		validator.BeginCapturedCandidateRejectionForTests(4);
		for (int physicalAttempt = 0; physicalAttempt < 4; physicalAttempt++)
			service.SelectForTests(handle);
		state.Check(service.RecordForTests(handle).m_bOverallFallbackPending,
			"fallback is retained when the primary route consumes every physical check");
		validator.EndCapturedCandidateRejectionForTests();
		service.SelectForTests(handle);
		selected = service.SelectedForTests();
		state.Check(selected && selected.m_bOverallCapacityFallbackApplied
			&& selected.m_Diagnostics.m_iPhysicalValidationCount == 1,
			"pending fallback receives the next pass budget without overspending");
		service.CloseSession("test-arena", 9106);

		// Neither a wait-only binding nor a designated round-start zone grants
		// permission to leave the zone after inconclusive searches.
		geometry.m_bForceSpentBuildBudget = true;
		for (int restrictedCase = 0; restrictedCase < 2; restrictedCase++)
		{
			int restrictedSession = 9107 + restrictedCase;
			service.OpenSession("test-arena", restrictedSession, failure);
			binding.m_eCapacityBehavior = VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY;
			region.m_eRoundStartUsage = VDEP_ERoundStartRegionUsage.STANDARD;
			VDEP_SpawnRequest restricted = Request(owner, "hardening-restricted", restrictedSession);
			if (restrictedCase == 1)
			{
				binding.m_eCapacityBehavior = VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM;
				region.m_eRoundStartUsage = VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD;
				restricted.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
			}
			restricted.m_ParticipantProvider = provider;
			service.ConfigureSessionForTests(restrictedSession, config);
			service.Enqueue(restricted, handle, failure);
			for (int restrictedAttempt = 0; restrictedAttempt < 8; restrictedAttempt++)
				service.SelectForTests(handle);
			state.Check(!service.SelectedForTests() && !service.RecordForTests(handle).m_bOverallFallbackPending,
				"budget retries retain restricted route " + restrictedCase);
			service.CloseSession("test-arena", restrictedSession);
		}
		geometry.m_bForceSpentBuildBudget = false;
	}

	static void TestRetryIsolation(IEntity owner, VDEP_HardeningService service, VDEP_GeometryTestState state)
	{
		VDEP_ESpawnFailure failure;
		service.OpenSession("test-arena", 9102, failure);
		VDEP_SpawnRequest request = Request(owner, "hardening-retry", 9102);
		int handle;
		service.Enqueue(request, handle, failure);
		float delay;
		for (int i = 0; i < 12; i++)
			delay = service.DeferPlacementForTests(handle, false);
		state.CheckNear(delay, 2000, 0.1, "character search failures reach capped backoff");
		state.CheckNear(service.DeferPlacementForTests(handle, true), 500, 0.1, "capacity failures use capped character backoff");
		VDEP_SpawnRequest other = Request(owner, "hardening-other-team", 9102);
		other.m_sTeamKey = "independent-team";
		int otherHandle;
		service.Enqueue(other, otherHandle, failure);
		service.ProcessOneForTests();
		state.Check(service.SelectedForTests() != null, "a backed-off team does not block another team's queue");
		VDEP_SpawnRequestRecord record = service.RecordForTests(handle);
		state.Check(record.m_iPlacementFailureStreak > 0, "another team's progress does not clear a blocked request's backoff");
		service.ReplacePending(handle, request, failure);
		state.Check(record.m_iPlacementFailureStreak == 0, "explicit request replacement resets retry state");
		service.CloseSession("test-arena", 9102);
	}

	static void TestLateProvider(IEntity owner, VDEP_HardeningService service, VDEP_GeometryTestState state)
	{
		VDEP_ESpawnFailure failure;
		service.OpenSession("test-arena", 9103, failure);
		VDEP_SpawnRequest request = Request(owner, "hardening-late-occupant", 9103);
		VDEP_HardeningProvider provider = new VDEP_HardeningProvider();
		request.m_ParticipantProvider = provider;
		VDEP_TestQueueObserver observer = VDEP_TestQueueObserver.Cast(request.m_Observer);
		int handle;
		service.Enqueue(request, handle, failure);
		for (int attempt = 0; attempt < 12; attempt++)
		{
			provider.ClearBlockers();
			service.SelectForTests(handle);
			VDEP_SpawnResult selected = service.SelectedForTests();
			if (!selected)
				break;
			provider.SetBlocker(selected.m_vPosition, 1);
			service.ExecutePendingFramePacedMaterializationForTests();
		}
		state.Check(observer.m_iCommittedCount == 0 && observer.m_iDeferredCount == 12,
			"fresh provider-only occupants reject generated positions before commit");
		state.Check(provider.Collections() >= 2, "generated final validation recollects participants");
		state.Check(service.RecordForTests(handle).m_iPlacementFailureStreak == 12,
			"repeated stale selections cannot reset retry backoff");
		provider.ClearBlockers();
		service.SelectForTests(handle);
		provider.m_eOutcome = VDEP_ESpawnParticipantOutcome.CANCELLED;
		service.ExecutePendingFramePacedMaterializationForTests();
		state.Check(observer.m_eLastState == VDEP_ESpawnRequestState.CANCELLED,
			"final participant cancellation terminates instead of retrying forever");
		service.CloseSession("test-arena", 9103);
	}

	static void TestSharedBudget(IEntity owner, VDEP_HardeningGeometry geometry,
		VDEP_HardeningService service, VDEP_GeometryTestState state)
	{
		VDEP_ESpawnFailure failure;
		service.OpenSession("pad-batch-test-arena", 9104, failure);
		VDEP_SpawnRequest request = Request(owner, "hardening-pad-budget", 9104);
		request.m_sArenaKey = "pad-batch-test-arena";
		request.m_sTeamKey = "batch-team";
		request.m_iMaximumPhysicalValidations = 1;
		int handle;
		service.Enqueue(request, handle, failure);
		VDEP_GroundValidator validator = geometry.GetGroundValidatorForTests();
		validator.BeginCapturedCandidateRejectionForTests(1);
		int before = geometry.m_iPhysicalChecks;
		service.SelectForTests(handle);
		VDEP_TestQueueObserver observer = VDEP_TestQueueObserver.Cast(request.m_Observer);
		state.Check(geometry.m_iPhysicalChecks - before == 1, "automatic pad and generated selection share one physical check");
		state.Check(observer.m_LastResult && observer.m_LastResult.m_Diagnostics.m_iPhysicalValidationCount == 1,
			"failed pad work remains in cumulative diagnostics");
		before = geometry.m_iPhysicalChecks;
		service.SelectForTests(handle);
		VDEP_SpawnResult selected = service.SelectedForTests();
		state.Check(selected && selected.m_ePositionSource == VDEP_ESpawnPositionSource.GENERATED
			&& geometry.m_iPhysicalChecks - before == 1, "one-check retries give generated work a turn after a blocked pad");
		state.Check(service.RecordForTests(handle).m_Request.m_iMaximumPhysicalValidations == 1,
			"selection leaves submitted budget configuration unchanged");
		service.CloseSession("pad-batch-test-arena", 9104);
		validator.EndCapturedCandidateRejectionForTests();
	}

	static void TestFrameBatchCap(IEntity owner, VDEP_HardeningService service, VDEP_GeometryTestState state)
	{
		VDEP_ESpawnFailure failure;
		service.OpenSession("test-arena", 9105, failure);
		VDEP_SpawnBatchPolicy policy = VDEP_SpawnBatchPolicy.Default();
		policy.m_iMaximumBatchSize = 8;
		VDEP_SpawnArenaConfig config = new VDEP_SpawnArenaConfig();
		config.ConfigureForTests("test-arena", VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null, null, null, 3, null, policy);
		service.ConfigureSessionForTests(9105, config);
		VDEP_SpawnRequest request = Request(owner, "hardening-batch-cap", 9105);
		service.SetFrameBatchLimitForTests(1);
		state.Check(service.BatchLimitForTests(9105, request) == 1, "default frame-paced cap limits atomic creation to one actor");
		request.m_ePacing = VDEP_ESpawnPacing.STANDARD;
		state.Check(service.BatchLimitForTests(9105, request) == 8, "ordinary batches retain authored transactional semantics");
		service.SetFrameBatchLimitForTests(4);
		request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		state.Check(service.BatchLimitForTests(9105, request) == 4, "frame-paced atomic batches require an explicit higher cap");
		service.SetFrameBatchLimitForTests(32);
		service.CloseSession("test-arena", 9105);
	}

	static void TestExpensiveSpawnYield(IEntity owner, VDEP_HardeningService service,
		VDEP_GeometryTestState state)
	{
		state.Check(!service.PerformanceLoggingForTests(), "yield regression runs with telemetry disabled");
		service.BeginPacingClockForTests();
		// Cheap job; validation alone at cutoff; total across validation, spawn,
		// and completion at cutoff; one costly native/materializer call.
		array<float> validationCosts = {0, 8, 2, 0};
		array<float> creationCosts = {7, 0, 3, 25};
		array<float> completionCosts = {0, 0, 3, 0};
		for (int scenario = 0; scenario < 4; scenario++)
		{
			int session = 9200 + scenario;
			string label = string.Format("yield scenario %1: ", scenario);
			VDEP_ESpawnFailure failure;
			service.OpenSession("test-arena", session, failure);
			VDEP_SpawnArenaConfig config = new VDEP_SpawnArenaConfig();
			config.ConfigureForTests("test-arena", VDEP_ETeamSpawnAreaPolicy.DISABLED);
			service.ConfigureSessionForTests(session, config);
			VDEP_SpawnRequest first = Request(owner, "yield-first", session);
			VDEP_HardeningTimedProvider provider = new VDEP_HardeningTimedProvider();
			provider.m_Service = service;
			VDEP_HardeningTimedMaterializer materializer = new VDEP_HardeningTimedMaterializer();
			materializer.m_Service = service;
			materializer.m_Entity = owner;
			materializer.m_fCostMs = creationCosts[scenario];
			VDEP_HardeningTimedObserver observer = new VDEP_HardeningTimedObserver();
			observer.m_Service = service;
			observer.m_fCostMs = completionCosts[scenario];
			first.m_ParticipantProvider = provider;
			first.m_Materializer = materializer;
			first.m_Observer = observer;
			VDEP_SpawnRequest second = Request(owner, "yield-second", session);
			int firstHandle;
			int secondHandle;
			service.Enqueue(first, firstHandle, failure);
			service.Enqueue(second, secondHandle, failure);
			second = service.RecordForTests(secondHandle).m_Request;
			service.SelectForTests(firstHandle);
			state.Check(service.SelectedForTests() != null, label + "first position staged");
			provider.m_fCostMs = validationCosts[scenario];
			service.m_iTestFrame++;
			service.ExecutePendingFramePacedMaterializationForTests();
			state.Check(observer.m_iCommittedCount == 1, label + "first actor committed once");
			if (scenario == 0)
			{
				state.Check(service.SelectedForTests() != null && second.m_iSelectionAttempt == 1,
					label + "7 ms job keeps next selection in the same frame");
			}
			else
			{
				state.Check(!service.SelectedForTests() && second.m_iSelectionAttempt == 0,
					label + "expensive job leaves next request unsearched");
				service.ProcessOneForTests();
				service.ProcessOneForTests();
				state.Check(!service.SelectedForTests() && second.m_iSelectionAttempt == 0,
					label + "repeated same-frame callbacks cannot bypass yield");
				VDEP_SpawnRequest third = Request(owner, "yield-third", session);
				if (scenario == 3)
					third.m_ePacing = VDEP_ESpawnPacing.STANDARD;
				int thirdHandle;
				service.Enqueue(third, thirdHandle, failure);
				third = service.RecordForTests(thirdHandle).m_Request;
				service.CancelRequest(secondHandle);
				service.ProcessOneForTests();
				state.Check(!service.SelectedForTests() && third.m_iSelectionAttempt == 0,
					label + "new submission and head cancellation preserve frame gate");
				if (scenario == 3)
					state.Check(service.WorkerKeepsOrdinaryPacingForTests(),
						label + "ordinary request retains its minimum interval after paced cancellation");
				service.m_iTestFrame++;
				service.ProcessOneForTests();
				state.Check((scenario == 3 || service.SelectedForTests()) && third.m_iSelectionAttempt == 1,
					label + "surviving request runs on the next frame");
				service.m_iTestFrame++;
				service.ExecutePendingFramePacedMaterializationForTests();
				VDEP_TestQueueObserver thirdObserver = VDEP_TestQueueObserver.Cast(third.m_Observer);
				state.Check(thirdObserver.m_iCommittedCount == 1 && !service.IsRequestPending(secondHandle),
					label + "survivor commits once and cancelled request stays cancelled");
			}
			service.CloseSession("test-arena", session);
			state.Check(!service.WorkerScheduledForTests() && !service.SelectedForTests(),
				label + "session close leaves no scheduled or staged work");
			service.m_iTestFrame++;
		}
		service.EndPacingClockForTests();
	}
}
