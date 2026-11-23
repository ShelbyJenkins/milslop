// Opt-in instrumentation: only the benchmark world installs these subclasses.
// Timers wrap production work, including failures. The fixture may also
// select an experimental rotation policy without changing normal worlds.
// Timings are elapsed engine milliseconds, not CPU-cycle measurements.
class VDEP_InfantryBatchBenchmarkMetrics
{
	int m_iServiceMs;
	int m_iServiceJobs;
	int m_iMaximumJobMs;
	int m_iMaximumFrameServiceMs;
	int m_iAdmissionMs;
	int m_iQueueScanCalls;
	int m_iQueueScanRecords;
	protected int m_iServiceFrame = -1;
	protected int m_iFrameServiceMs;
	int m_iPlanningMs;
	int m_iFinalValidationMs;
	int m_iCommitMs;
	int m_iCreationMs;
	int m_iCreationCalls;
	int m_iRollbacks;
	int m_iBatchPasses;
	int m_iPrefixAttempts;
	int m_iFormationAttempts;
	int m_iRotationRetries;
	int m_iGeometricPhases;
	int m_iSeatPermutations;
	int m_iCentreSearches;
	int m_iCentreMs;
	int m_iExactChecks;
	int m_iExactMs;
	int m_iPhysicalChecks;
	int m_iGroundRejected;
	int m_iContainmentRejected;
	int m_iOccupancyRejected;
	int m_iFrames;
	float m_fMaximumFrameMs;

	void RecordServiceJob(int elapsedMs)
	{
		m_iServiceJobs++;
		m_iServiceMs += elapsedMs;
		m_iMaximumJobMs = Math.Max(m_iMaximumJobMs, elapsedMs);
		int frame = GetGame().GetWorld().GetFrameNumber();
		if (frame != m_iServiceFrame)
		{
			m_iServiceFrame = frame;
			m_iFrameServiceMs = 0;
		}
		m_iFrameServiceMs += elapsedMs;
		m_iMaximumFrameServiceMs = Math.Max(m_iMaximumFrameServiceMs, m_iFrameServiceMs);
	}

	void RecordGeometry(VDEP_SpawnResult result)
	{
		if (!result || !result.m_Diagnostics)
			return;
		VDEP_SpawnDiagnostics d = result.m_Diagnostics;
		m_iPhysicalChecks += d.m_iPhysicalValidationCount;
		m_iGroundRejected += d.m_iGroundRejected;
		m_iContainmentRejected += d.m_iContainmentRejected;
		m_iOccupancyRejected += d.m_iOccupancyRejected;
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy/Benchmark", description: "Production geometry with scoped measurements for the infantry batch benchmark.")]
class VDEP_InfantryBatchBenchmarkGeometryClass : VDEP_SpawnGeometryComponentClass
{
}

class VDEP_InfantryBatchBenchmarkGeometry : VDEP_SpawnGeometryComponent
{
	ref VDEP_InfantryBatchBenchmarkMetrics m_Metrics;
	// Fixture-only capacity witness, explicitly separated from solver trials.
	bool m_bNarrowReference;
	bool m_bLegacyDisc;
	protected ref VDEP_SpawnRequest m_LastRequest;
	protected ref VDEP_EffectiveSpawnAreaQuery m_LastAreaQuery;

	override protected void ConfigureStructuredStripGrid(VDEP_StructuredSpawnSelectionContext context)
	{
		if (m_bLegacyDisc)
			context.m_bStripGrid = false;
		else
			super.ConfigureStructuredStripGrid(context);
	}

	void ClearProbe()
	{
		m_LastRequest = null;
		m_LastAreaQuery = null;
	}

	// Untimed, fixture-only exact checks against all settled bodies. A valid
	// witness is still physically placeable after the generated search stopped.
	void ProbeNarrowGaps(int trial)
	{
		if (!m_LastRequest || !m_LastAreaQuery || m_LastRequest.m_sTeamKey != "narrow")
			return;
		VDEP_SpawnParticipantSnapshot participants;
		if (m_LastRequest.m_ParticipantProvider.Collect(m_LastRequest, m_LastAreaQuery.m_Area, participants)
			!= VDEP_ESpawnParticipantOutcome.READY)
			return;
		array<ref VDEP_SpawnAnchor> anchors = {};
		int valid;
		for (int ordinal = 0; ordinal < 128; ordinal++)
		{
			int column = ordinal % 4;
			int row = ordinal / 4;
			VDEP_SpawnResult probe;
			if (super.ResolveExactSpawnPositionNow(m_LastRequest, participants, m_LastAreaQuery, anchors,
				Vector(125.75 + column * 1.5, 0, 168.75 + row * 1.5),
				VDEP_ESpawnPositionSource.GENERATED, "", "0 0 1", probe))
			{
				valid++;
				PrintFormat("VDEP_NARROW_GAP trial=%1 position=%2", trial, probe.m_vPosition);
			}
		}
		PrintFormat("VDEP_NARROW_GAPS trial=%1 checked=128 exactValid=%2", trial, valid);
	}

	override bool ResolveSpawnRequestNow(VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot participants, VDEP_EffectiveSpawnAreaQuery areaQuery,
		array<ref VDEP_SpawnAnchor> anchors, out VDEP_SpawnResult result,
		VDEP_SpawnBatchPolicy batchPolicy = null, int batchMemberCount = 1,
		VDEP_SpawnAttemptBudget attemptBudget = null)
	{
		m_LastRequest = request;
		m_LastAreaQuery = areaQuery;
		int started = System.GetTickCount();
		bool resolved;
		if (m_bNarrowReference)
		{
			VDEP_InfantryBatchBenchmarkContext context = VDEP_InfantryBatchBenchmarkContext.Cast(request.m_Context);
			int ordinal = context.m_Trial.m_aMembers.Find(context.m_Member);
			// The authored strip is centred at (128, 192), with half extents
			// (3, 24). Keep 0.75 m edge clearance and 1.5 m centre spacing.
			int column = ordinal % 4;
			int row = ordinal / 4;
			vector referencePosition = Vector(125.75 + column * 1.5, 0, 168.75 + row * 1.5);
			resolved = super.ResolveExactSpawnPositionNow(request, participants, areaQuery,
				anchors, referencePosition, VDEP_ESpawnPositionSource.GENERATED, "", "0 0 1", result, attemptBudget);
		}
		else
		{
			resolved = super.ResolveSpawnRequestNow(request, participants, areaQuery,
				anchors, result, batchPolicy, batchMemberCount, attemptBudget);
		}
		if (m_Metrics)
		{
			m_Metrics.m_iCentreSearches++;
			m_Metrics.m_iCentreMs += (System.GetTickCount() - started);
			m_Metrics.RecordGeometry(result);
		}
		return resolved;
	}

	override bool ResolveExactSpawnPositionNow(VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot participants, VDEP_EffectiveSpawnAreaQuery areaQuery,
		array<ref VDEP_SpawnAnchor> anchors, vector exactPosition,
		VDEP_ESpawnPositionSource positionSource, string padKey, vector facingDirection,
		out VDEP_SpawnResult result, VDEP_SpawnAttemptBudget attemptBudget = null, VDEP_SpawnSurface surface = null)
	{
		int started = System.GetTickCount();
		bool resolved = super.ResolveExactSpawnPositionNow(request, participants, areaQuery,
			anchors, exactPosition, positionSource, padKey, facingDirection, result, attemptBudget, surface);
		if (m_Metrics)
		{
			m_Metrics.m_iExactChecks++;
			m_Metrics.m_iExactMs += (System.GetTickCount() - started);
			m_Metrics.RecordGeometry(result);
		}
		return resolved;
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy/Benchmark", description: "Production scheduler with scoped measurements for the infantry batch benchmark.")]
class VDEP_InfantryBatchBenchmarkServiceClass : VDEP_SpawnServiceComponentClass
{
}

class VDEP_InfantryBatchBenchmarkService : VDEP_SpawnServiceComponent
{
	ref VDEP_InfantryBatchBenchmarkMetrics m_Metrics;
	string m_sRotationStrategy = "legacy";
	protected int m_iServiceJobDepth;
	protected int m_iServiceJobStartedTick;

	protected int GetUniqueLegacyPhases(int memberCount)
	{
		if (memberCount <= 1)
			return 1;
		int a = memberCount;
		int b = 16;
		while (b != 0)
		{
			int remainder = a % b;
			a = b;
			b = remainder;
		}
		return 16 / a;
	}

	override protected int GetBatchFormationAttemptCount(int memberCount)
	{
		if (m_sRotationStrategy == "deduplicated")
			return GetUniqueLegacyPhases(memberCount);
		return super.GetBatchFormationAttemptCount(memberCount);
	}

	override protected float GetBatchFormationRotation(int memberCount, int rotationAttempt)
	{
		if (m_sRotationStrategy == "distinct" && memberCount > 1)
			return rotationAttempt * (Math.PI * 2 / memberCount / 16);
		return super.GetBatchFormationRotation(memberCount, rotationAttempt);
	}

	int GetPlanningResolutionBudget()
	{
		return m_iBatchPlanningResolutionBudget;
	}

	bool ConfigureBenchmarkBudget(int budget)
	{
		if (budget < 4 || budget > 256)
			return false;
		m_iBatchPlanningResolutionBudget = budget;
		return true;
	}

	int GetFramePacedBatchLimit()
	{
		return Math.Clamp(m_iMaximumFramePacedBatchSize, 1, 32);
	}

	bool ConfigureFramePacedBatchLimit(int limit)
	{
		if (limit < 1 || limit > 32)
			return false;
		m_iMaximumFramePacedBatchSize = limit;
		return true;
	}

	override protected void ProcessOne()
	{
		BeginServiceTiming();
		super.ProcessOne();
		EndServiceTiming();
	}

	override protected void ExecutePendingFramePacedMaterialization(
		VDEP_SpawnRequestRecord record, VDEP_SpawnResult result, int currentFrame)
	{
		BeginServiceTiming();
		super.ExecutePendingFramePacedMaterialization(record, result, currentFrame);
		EndServiceTiming();
	}

	protected void BeginServiceTiming()
	{
		if (m_iServiceJobDepth == 0)
			m_iServiceJobStartedTick = System.GetTickCount();
		m_iServiceJobDepth++;
	}

	protected void EndServiceTiming()
	{
		m_iServiceJobDepth--;
		// Deferred solo creation can synchronously select the next request.
		// Count that nested worker once, within its outer callback's elapsed time.
		if (m_iServiceJobDepth == 0 && m_Metrics)
			m_Metrics.RecordServiceJob(System.GetTickCount() - m_iServiceJobStartedTick);
	}

	override protected int CountReadyBatchPeers(
		VDEP_SpawnRequestRecord record, float now, int maximumCount)
	{
		int started = System.GetTickCount();
		int count = super.CountReadyBatchPeers(record, now, maximumCount);
		if (m_Metrics)
			m_Metrics.m_iAdmissionMs += System.GetTickCount() - started;
		return count;
	}

	override protected VDEP_SpawnRequestRecord FindNextBatchSequenceRecord(
		VDEP_SpawnRequest request, int afterOrder,
		VDEP_SpawnPlayerQueue playerQueue, inout int playerQueueIndex)
	{
		int firstIndex = playerQueueIndex;
		VDEP_SpawnRequestRecord next = super.FindNextBatchSequenceRecord(
			request, afterOrder, playerQueue, playerQueueIndex);
		if (m_Metrics)
		{
			m_Metrics.m_iQueueScanCalls++;
			if (request.m_bPlayerSpawnRequest)
				m_Metrics.m_iQueueScanRecords += playerQueueIndex - firstIndex;
			else
				m_Metrics.m_iQueueScanRecords += m_aRequests.Count();
		}
		return next;
	}

	override protected void ProcessRecord(VDEP_SpawnRequestRecord record, float now)
	{
		// Ordinary solo creation is nested here; exclude it from planning time.
		int started = System.GetTickCount();
		int commitBefore;
		if (m_Metrics)
			commitBefore = m_Metrics.m_iCommitMs;
		super.ProcessRecord(record, now);
		if (m_Metrics)
			m_Metrics.m_iPlanningMs += Math.Max(0,
				System.GetTickCount() - started - (m_Metrics.m_iCommitMs - commitBefore));
	}

	override protected void ProcessBatch(array<ref VDEP_SpawnRequestRecord> readyRecords, float now)
	{
		if (m_Metrics)
			m_Metrics.m_iBatchPasses++;
		super.ProcessBatch(readyRecords, now);
	}

	override protected bool TryBuildBatchPlan(VDEP_SpawnSession scope,
		array<ref VDEP_SpawnRequestRecord> records, bool allowPads, bool allowGeneratedArea,
		out VDEP_SpawnBatchPlan plan, out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		int started = System.GetTickCount();
		bool built = super.TryBuildBatchPlan(scope, records, allowPads, allowGeneratedArea, plan, planningFailure);
		if (m_Metrics)
		{
			m_Metrics.m_iPrefixAttempts++;
			m_Metrics.m_iPlanningMs += (System.GetTickCount() - started);
		}
		return built;
	}

	override protected void OnBatchFormationAttempt(int memberCount, int rotationAttempt)
	{
		if (!m_Metrics)
			return;
		m_Metrics.m_iFormationAttempts++;
		if ((m_sRotationStrategy == "distinct" && memberCount > 1)
			|| rotationAttempt < GetUniqueLegacyPhases(memberCount))
			m_Metrics.m_iGeometricPhases++;
		else
			m_Metrics.m_iSeatPermutations++;
		if (rotationAttempt > 0)
			m_Metrics.m_iRotationRetries++;
	}

	override protected bool RevalidateBatchPlan(VDEP_SpawnSession scope,
		VDEP_SpawnBatchPlan plan, out VDEP_SpawnBatchPlanningFailure planningFailure)
	{
		int started = System.GetTickCount();
		bool valid = super.RevalidateBatchPlan(scope, plan, planningFailure);
		if (m_Metrics)
			m_Metrics.m_iFinalValidationMs += (System.GetTickCount() - started);
		return valid;
	}

	override protected bool IsPendingFramePacedPositionStillValid(VDEP_SpawnSession scope,
		VDEP_SpawnRequest request, VDEP_SpawnResult result, out string invalidDetail)
	{
		int started = System.GetTickCount();
		bool valid = super.IsPendingFramePacedPositionStillValid(scope, request, result, invalidDetail);
		if (m_Metrics)
			m_Metrics.m_iFinalValidationMs += (System.GetTickCount() - started);
		return valid;
	}

	override protected void MaterializeBatchPlan(VDEP_SpawnBatchPlan plan, float now)
	{
		int started = System.GetTickCount();
		super.MaterializeBatchPlan(plan, now);
		if (m_Metrics)
			m_Metrics.m_iCommitMs += (System.GetTickCount() - started);
	}

	override protected void MaterializeResolvedRecord(VDEP_SpawnRequestRecord record,
		VDEP_SpawnResult result, float now)
	{
		int started = System.GetTickCount();
		super.MaterializeResolvedRecord(record, result, now);
		if (m_Metrics)
			m_Metrics.m_iCommitMs += (System.GetTickCount() - started);
	}
}
