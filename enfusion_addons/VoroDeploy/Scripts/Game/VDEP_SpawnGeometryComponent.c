// VoroDeploy's authoritative geometry engine.
//
// The queue service uses the bounded structured path: generate a small,
// deterministic candidate pool; reject boundary, exclusion, collision, enemy,
// and ally failures with horizontal math; then spend a capped number of world
// queries on the best survivors.
//
// Success always means that one candidate passed every hard area and physical
// check. Everything here is server-only; the component takes no part in
// replication.

[ComponentEditorProps(category: "GameScripted/VoroDeploy", description: "Selects bounded, threat-aware spawn positions and physically validates a capped candidate set.")]
class VDEP_SpawnGeometryComponentClass : SCR_BaseGameModeComponentClass
{
}

enum VDEP_EStructuredCandidatePhysicalState
{
	UNTESTED = 0,
	PASSED = 1,
	FAILED = 2
}

// Request-local record used by the structured service path. Keeping resolved
// physical state on each candidate prevents fallback passes from querying the
// same point twice.
class VDEP_StructuredSpawnCandidate
{
	vector m_vPosition;
	vector m_vResolvedPosition;
	float m_fNearestEnemy = float.MAX;
	float m_fNearestFriendly = float.MAX;
	float m_fTieBreaker;
	bool m_bFallbackAnchor;
	bool m_bRegularCandidate;
	ref VDEP_EffectiveSpawnRegionQuery m_Region;
	VDEP_EStructuredCandidatePhysicalState m_ePhysicalState =
		VDEP_EStructuredCandidatePhysicalState.UNTESTED;
}

// Session-owned sampling progress survives a soft budget without changing queued requests.
class VDEP_SurfaceAvailabilityProbe
{
	ref VDEP_SpawnRequest m_Request;
	int m_iLastFrame = -1;
	VDEP_ESpawnAreaAvailability m_eLastState;

	void VDEP_SurfaceAvailabilityProbe(VDEP_SpawnRequest request)
	{
		m_Request = request.CreateSubmissionCopy();
	}

	bool Matches(VDEP_SpawnRequest request)
	{
		VDEP_SpawnActorProfile a = m_Request.m_ActorProfile;
		VDEP_SpawnActorProfile b = request.m_ActorProfile;
		return m_Request.m_eAffiliation == request.m_eAffiliation
			&& m_Request.m_sTeamKey == request.m_sTeamKey
			&& m_Request.m_eTiming == request.m_eTiming
			&& m_Request.m_bAIControlled == request.m_bAIControlled
			&& a.m_fRadius == b.m_fRadius && a.m_fHeight == b.m_fHeight
			&& a.m_fBoundaryTolerance == b.m_fBoundaryTolerance
			&& a.m_bRequireNavmesh == b.m_bRequireNavmesh
			&& a.m_bAirborne == b.m_bAirborne && a.m_bWaterborne == b.m_bWaterborne;
	}

}

class VDEP_StructuredSpawnSelectionContext
{
	ref VDEP_SpawnSurface m_ExactSurface;
	BaseWorld m_World;
	ref VDEP_SpawnRequest m_Request;
	ref VDEP_SpawnParticipantSnapshot m_Participants;
	ref VDEP_EffectiveSpawnAreaQuery m_AreaQuery;
	ref VDEP_SpawnResult m_Result;
	ref array<ref VDEP_SpawnAnchor> m_aAnchors = {};
	ref array<ref VDEP_SpawnParticipant> m_aRelevantEnemies = {};
	ref array<ref VDEP_SpawnParticipant> m_aRelevantFriendlies = {};
	ref array<ref VDEP_SpawnParticipant> m_aRelevantOccupants = {};
	// The request's regions in sampling order: those holding the fewest allies first.
	ref array<ref VDEP_EffectiveSpawnRegionQuery> m_aSampleRegions = {};
	ref array<ref VDEP_StructuredSpawnCandidate> m_aCandidates = {};
	float m_fBoundaryClearance;
	ref VDEP_SpawnBatchPolicy m_BatchPolicy;
	int m_iBatchMemberCount = 1;
	int m_iCandidateLimit;
	int m_iGenerationAttemptLimit;
	// Tick arithmetic must stay in int: the ms tick count exceeds float32
	// integer precision within hours of process uptime, so a float deadline of
	// now + budget rounds back to now and the budget collapses to zero.
	int m_iCandidateBuildStartedAtTick;
	int m_iCandidateBuildBudgetMs;
	int m_iPhysicalValidationLimit;
	ref VDEP_SpawnAttemptBudget m_AttemptBudget;
	int m_iProjectionFallbackLimit;
	float m_fDedupeDistanceSq;
	bool m_bStripGrid;
	// Whether this search may draw the spots a session tests at its start.
	bool m_bSpawnSpots;
	bool m_bUseOpeningGroundHints;
	bool m_bSurfaceGeometryOnly;
	vector m_vGridOrigin;
	vector m_vGridStepX;
	vector m_vGridStepZ;
	int m_iGridCountX;
	int m_iGridCountZ;
}

class VDEP_SpawnGeometryComponent : SCR_BaseGameModeComponent
{
	[Attribute(desc: "Bounded region within which spawns may be placed. Required.", category: "VoroDeploy")]
	protected ref VDEP_PlayArea m_PlayArea;

	[Attribute(desc: "Physical validation applied to sampled candidates.", category: "VoroDeploy")]
	protected ref VDEP_GroundValidator m_GroundValidator;

	[Attribute("60", UIWidgets.EditBox, "Preferred minimum distance from any threat, in metres. Treated as a preference: when no region satisfies it the service relaxes rather than failing.", "1 100000 1", category: "VoroDeploy/Threats")]
	protected float m_fPreferredThreatDistance;

	[Attribute("0.6", UIWidgets.EditBox, "Multiplier applied to the threat distance on each relaxation step.", "0.1 0.95 0.05", category: "VoroDeploy/Threats")]
	protected float m_fRelaxationFactor;

	[Attribute("4", UIWidgets.EditBox, "Number of relaxation steps before falling back to the most isolated candidate.", "0 10 1", category: "VoroDeploy/Threats")]
	protected int m_iRelaxationSteps;

	[Attribute("1", UIWidgets.CheckBox, "Log spawn placement attempts and failed deck availability queries.", category: "VoroDeploy/Diagnostics")]
	protected bool m_bLogQueries;

	[Attribute("16", UIWidgets.EditBox, "Maximum cheap-valid candidates retained by one structured request. Sixteen keeps more alternatives than the physical-validation budget can consume without multiplying fallback scans.", "8 256 1", category: "VoroDeploy/Structured Selection")]
	protected int m_iStructuredCandidateLimit;

	[Attribute("64", UIWidgets.EditBox, "Maximum spatial generation attempts made by one structured request. A retry advances to a fresh deterministic block.", "16 2048 1", category: "VoroDeploy/Structured Selection")]
	protected int m_iStructuredGenerationAttemptLimit;

	[Attribute("4", UIWidgets.EditBox, "Soft main-thread budget in milliseconds for structured candidate generation. When reached, selection uses candidates already retained and a failed request retries from a fresh block on a later frame.", "1 16 1", category: "VoroDeploy/Structured Selection")]
	protected int m_iStructuredCandidateBuildBudgetMs;

	// Candidate build time beyond this multiple of the soft budget is logged
	// as a warning: it means work outside the budgeted sampling loop stalled
	// the frame.
	protected static const int SLOW_CANDIDATE_BUILD_FACTOR = 8;

	[Attribute("6", UIWidgets.EditBox, "Maximum unique physical validations per spawn attempt. Read-only deck availability checks may examine the complete bounded candidate pool.", "1 64 1", category: "VoroDeploy/Structured Selection")]
	protected int m_iStructuredPhysicalValidationLimit;

	[Attribute("2", UIWidgets.EditBox, "Maximum expensive area projections used only when direct structured sampling retains no candidate.", "0 8 1", category: "VoroDeploy/Structured Selection")]
	protected int m_iStructuredProjectionFallbackLimit;

	[Attribute("0.5", UIWidgets.EditBox, "Horizontal distance at which generated structured candidates are considered duplicates.", "0.05 10 0.05", category: "VoroDeploy/Structured Selection")]
	protected float m_fStructuredCandidateDedupeDistance;

	protected bool m_bAuthority;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		RplComponent replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bAuthority = !replication || !replication.IsProxy();
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();

		if (!m_bAuthority)
			return;

		if (!m_PlayArea)
		{
			Print("VDEP_SPAWN event=misconfigured reason=no_play_area", LogLevel.ERROR);
			return;
		}

		if (!m_GroundValidator)
		{
			Print("VDEP_SPAWN event=misconfigured reason=no_ground_validator", LogLevel.ERROR);
			return;
		}
		if (m_iStructuredPhysicalValidationLimit <= 0)
		{
			Print(
				"VDEP_SPAWN event=misconfigured reason=physical_validation_budget_non_positive",
				LogLevel.ERROR
			);
			return;
		}

		m_PlayArea.BeginQuery();
		if (!m_PlayArea.IsValid())
		{
			if (m_PlayArea.CanResolveAtRuntime())
			{
				PrintFormat("VDEP_SPAWN event=deferred reason=play_area_not_ready area=%1", m_PlayArea.GetDebugName(), level: LogLevel.DEBUG);
				return;
			}

			Print(
				"VDEP_SPAWN event=misconfigured reason=no_play_area",
				LogLevel.ERROR
			);
			return;
		}

	}

	// Structured, already-latched entry point used exclusively by the spawn
	// service. It never returns a raw centre, never retains a position, and
	// keeps enemy preference, teammate preference, and hard actor separation as
	// independent constraints.
	bool ResolveSpawnRequestNow(
		VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot participants,
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		array<ref VDEP_SpawnAnchor> anchors,
		out VDEP_SpawnResult result,
		VDEP_SpawnBatchPolicy batchPolicy = null,
		int batchMemberCount = 1,
		VDEP_SpawnAttemptBudget attemptBudget = null)
	{
		bool resolved = ResolveBoundedStructuredSpawnRequestNow(
			request,
			participants,
			areaQuery,
			anchors,
			result,
			batchPolicy,
			batchMemberCount,
			attemptBudget
		);
		if (attemptBudget)
			attemptBudget.Record(result);
		return resolved;
	}

	// Read-only deck availability uses the ordinary candidate search and physical
	// validator, without participant preferences, occupancy or materialization.
	VDEP_ESpawnAreaAvailability GetSurfaceAreaAvailability(VDEP_SurfaceAvailabilityProbe probe,
		VDEP_EffectiveSpawnAreaQuery areaQuery)
	{
		if (!probe) return VDEP_ESpawnAreaAvailability.UNKNOWN;
		VDEP_SpawnRequest request = probe.m_Request;
		if (!m_bAuthority || !request || !request.IsValid() || !m_GroundValidator
			|| !areaQuery || !areaQuery.m_aRegions || areaQuery.m_aRegions.IsEmpty())
			return VDEP_ESpawnAreaAvailability.UNKNOWN;
		bool availableSurface;
		foreach (VDEP_EffectiveSpawnRegionQuery region : areaQuery.m_aRegions)
		{
			if (!region || !region.m_Surface || !region.m_Surface.m_FrameEntity
				|| !region.m_Surface.m_FrameEntity.UsesVehicleSurface())
				return VDEP_ESpawnAreaAvailability.UNKNOWN;
			availableSurface |= region.m_Surface.IsAvailable();
		}
		if (!availableSurface) return VDEP_ESpawnAreaAvailability.UNUSABLE;
		request.m_iSelectionAttempt++;
		VDEP_SpawnResult result;
		if (ResolveBoundedStructuredSpawnRequestNow(request, new VDEP_SpawnParticipantSnapshot(),
			areaQuery, null, result, null, 1, null, true))
			return VDEP_ESpawnAreaAvailability.USABLE;
		if (result && result.m_eFailure == VDEP_ESpawnFailure.NO_VALID_POSITION)
			return VDEP_ESpawnAreaAvailability.UNUSABLE;
		return VDEP_ESpawnAreaAvailability.UNKNOWN;
	}

	// Validates one caller-selected position through the same authoritative
	// containment, exclusion, participant, committed-anchor, terrain, navmesh,
	// slope, water, surface, and body-clearance path as generated candidates.
	// Used by exact pads and by each final member of a batch formation.
	bool ResolveExactSpawnPositionNow(
		VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot participants,
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		array<ref VDEP_SpawnAnchor> anchors,
		vector exactPosition,
		VDEP_ESpawnPositionSource positionSource,
		string padKey,
		vector facingDirection,
		out VDEP_SpawnResult result,
		VDEP_SpawnAttemptBudget attemptBudget = null,
		VDEP_SpawnSurface surface = null)
	{
		bool resolved = ResolveExactSpawnPositionInternal(request, participants,
			areaQuery, anchors, exactPosition, positionSource, padKey,
			facingDirection, result, attemptBudget, surface);
		if (attemptBudget)
			attemptBudget.Record(result);
		return resolved;
	}

	bool ResolvePlacementCandidate(VDEP_SpawnPlacementQuery query, vector position,
		vector facing, out VDEP_SpawnResult result)
	{
		// The provider still has its own footprint checks to do. The service
		// reports the selected positions when it revalidates the plan.
		bool logQueries = m_bLogQueries;
		m_bLogQueries = false;
		bool resolved = query.Resolve(position, facing, result);
		m_bLogQueries = logQueries;
		return resolved;
	}

	protected bool ResolveExactSpawnPositionInternal(
		VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot participants,
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		array<ref VDEP_SpawnAnchor> anchors,
		vector exactPosition,
		VDEP_ESpawnPositionSource positionSource,
		string padKey,
		vector facingDirection,
		out VDEP_SpawnResult result,
		VDEP_SpawnAttemptBudget attemptBudget,
		VDEP_SpawnSurface surface)
	{
		result = VDEP_SpawnResult.CreateFailure(
			request,
			VDEP_ESpawnFailure.INVALID_REQUEST,
			"exact_input"
		);
		if (!m_bAuthority)
		{
			result.m_eFailure = VDEP_ESpawnFailure.NOT_AUTHORITY;
			return false;
		}
		if (!request || !request.IsValid() || !participants || !areaQuery
			|| !areaQuery.m_Area || !m_GroundValidator)
		{
			return false;
		}
		participants.NormalizeForRequest(request);
		if (!areaQuery.m_Area.IsValid())
		{
			result.m_eFailure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
			result.m_sDetail = "exact_effective_area_invalid";
			return false;
		}
		BaseWorld world = GetOwner().GetWorld();
		if (!world)
		{
			result.m_eFailure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
			result.m_sDetail = "exact_world_unavailable";
			return false;
		}

		PopulateStructuredResultMetadata(
			request,
			participants,
			areaQuery,
			anchors,
			result
		);
		VDEP_StructuredSpawnSelectionContext context =
			new VDEP_StructuredSpawnSelectionContext();
		context.m_World = world;
		context.m_ExactSurface = surface;
		context.m_Request = request;
		context.m_Participants = participants;
		context.m_AreaQuery = areaQuery;
		context.m_Result = result;
		if (anchors)
		{
			foreach (VDEP_SpawnAnchor anchor : anchors)
				context.m_aAnchors.Insert(anchor);
		}
		context.m_fBoundaryClearance =
			request.m_ActorProfile.GetBoundaryClearance();
		context.m_iCandidateLimit = 1;
		context.m_AttemptBudget = attemptBudget;
		context.m_fDedupeDistanceSq = 0.0001;
		context.m_iPhysicalValidationLimit = Math.Min(
			request.m_iMaximumPhysicalValidations,
			1
		);
		if (attemptBudget && attemptBudget.m_iPhysicalValidationsRemaining <= 0)
		{
			result.m_eFailure = VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED;
			result.m_eFailureDisposition = VDEP_ESpawnFailureDisposition.RETRYABLE;
			result.m_sDetail = "exact_physical_validation_budget_exhausted";
			return false;
		}
		BuildRelevantStructuredParticipants(context);

		if (!TryAddStructuredCandidate(
			context,
			exactPosition,
			false,
			true)
			|| context.m_aCandidates.IsEmpty())
		{
			result.m_eFailure = VDEP_ESpawnFailure.CAPACITY_EXHAUSTED;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
			result.m_sDetail = "exact_hard_constraints";
			return false;
		}

		VDEP_StructuredSpawnCandidate candidate = context.m_aCandidates[0];
		if (!ValidateBoundedStructuredCandidate(context, candidate)
			|| !ResolvedStructuredCandidateIsEligible(
				context,
				candidate,
				m_iRelaxationSteps + 1,
				0,
				-1,
				""))
		{
			result.m_eFailure = VDEP_ESpawnFailure.NO_VALID_POSITION;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
			if (result.m_sDetail == "exact_input")
				result.m_sDetail = "exact_physical_or_dynamic_constraints";
			return false;
		}

		int enemySafetyStep = GetEnemySafetyStepForDistance(
			candidate.m_fNearestEnemy,
			candidate.m_Region
		);
		CommitBoundedStructuredCandidate(
			context,
			candidate,
			2,
			enemySafetyStep,
			areaQuery.m_eSelectionRoute,
			false
		);
		result.m_ePositionSource = positionSource;
		result.m_sPadKey = padKey;
		if (surface)
		{
			result.m_Surface = surface;
			result.m_vSurfaceLocalPosition = surface.ToLocal(result.m_vPosition);
		}
		result.m_vFacingDirection = facingDirection;
		result.m_sDetail = "resolved_exact_position";
		if (positionSource == VDEP_ESpawnPositionSource.AUTHORED_PAD)
			result.m_sDetail = "resolved_authored_pad";
		return CompleteStructuredSuccess(request, result);
	}

	// Exact destinations participate in the same enemy-safety tiers as generated
	// candidates. This lets the service compare pad and zone results without
	// teaching game modes about either destination type.
	protected int GetEnemySafetyStepForDistance(
		float nearestEnemy,
		VDEP_EffectiveSpawnRegionQuery region)
	{
		for (int step = 0; step <= m_iRelaxationSteps; step++)
		{
			if (nearestEnemy == float.MAX || nearestEnemy + 0.001
				>= GetStructuredEnemyThreshold(region, step))
			{
				return step;
			}
		}
		return m_iRelaxationSteps + 1;
	}

	// Steps past the last relaxation are BEST_AVAILABLE and need no distance.
	// A region with a negative distance uses this component's.
	protected float GetStructuredEnemyThreshold(
		VDEP_EffectiveSpawnRegionQuery region,
		int enemyStep)
	{
		if (enemyStep > m_iRelaxationSteps)
			return 0;
		float preferred = m_fPreferredThreatDistance;
		if (region && region.m_fPreferredThreatDistance >= 0)
			preferred = region.m_fPreferredThreatDistance;
		return preferred * Math.Pow(m_fRelaxationFactor, enemyStep);
	}

	// Enemies matter out to the largest preferred distance any region uses.
	protected float GetStructuredThreatInfluence(
		VDEP_StructuredSpawnSelectionContext context)
	{
		float influence = m_fPreferredThreatDistance;
		foreach (VDEP_EffectiveSpawnRegionQuery region :
			context.m_AreaQuery.m_aRegions)
		{
			if (region)
				influence = Math.Max(influence, region.m_fPreferredThreatDistance);
		}
		return influence;
	}
	protected void ApplySelectedRegionMetadata(
		VDEP_EffectiveSpawnRegionQuery selectedRegion,
		float safetyScore,
		VDEP_SpawnResult result)
	{
		if (!selectedRegion || !result)
			return;
		result.m_sTeamSpawnRegionKey = selectedRegion.m_sRegionKey;
		result.m_Surface = selectedRegion.m_Surface;
		if (result.m_Surface)
			result.m_vSurfaceLocalPosition = result.m_Surface.ToLocal(result.m_vPosition);
		result.m_vFacingDirection = selectedRegion.m_vFacingDirection;
		result.m_iTeamSpawnRegionPriority = selectedRegion.m_iPriority;
		result.m_fTeamSpawnRegionSafetyScore = safetyScore;
		result.m_iTeamSpawnAreaSerial = selectedRegion.m_iAreaSerial;
	}

	protected bool ResolveBoundedStructuredSpawnRequestNow(
		VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot participants,
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		array<ref VDEP_SpawnAnchor> anchors,
		out VDEP_SpawnResult result,
		VDEP_SpawnBatchPolicy batchPolicy,
		int batchMemberCount,
		VDEP_SpawnAttemptBudget attemptBudget,
		bool surfaceGeometryOnly = false)
	{
		result = VDEP_SpawnResult.CreateFailure(
			request,
			VDEP_ESpawnFailure.INVALID_REQUEST,
			"structured_input"
		);
		if (!m_bAuthority)
		{
			result.m_eFailure = VDEP_ESpawnFailure.NOT_AUTHORITY;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.TERMINAL;
			return false;
		}
		if (!request || !request.IsValid() || !participants
			|| !areaQuery || !areaQuery.m_Area || !m_GroundValidator)
		{
			return false;
		}
		participants.NormalizeForRequest(request);
		if (!areaQuery.m_Area.IsValid())
		{
			result.m_eFailure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.TERMINAL;
			result.m_sDetail = "effective_area_invalid";
			return false;
		}

		BaseWorld world = GetGame().GetWorld();
		if (!world)
		{
			result.m_eFailure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
			result.m_sDetail = "world_unavailable";
			return false;
		}

		PopulateStructuredResultMetadata(
			request,
			participants,
			areaQuery,
			anchors,
			result
		);

		VDEP_StructuredSpawnSelectionContext context =
			new VDEP_StructuredSpawnSelectionContext();
		context.m_World = world;
		context.m_Request = request;
		context.m_Participants = participants;
		context.m_AreaQuery = areaQuery;
		context.m_Result = result;
		context.m_bSurfaceGeometryOnly = surfaceGeometryOnly;
		context.m_bUseOpeningGroundHints = !surfaceGeometryOnly && request.m_bPlayerSpawnRequest
			&& request.m_eTiming == VDEP_ESpawnTiming.ROUND_START && !areaQuery.m_bPreferNearAnchor
			&& !request.m_ActorProfile.m_bAirborne && !request.m_ActorProfile.m_bWaterborne;
		if (anchors)
		{
			foreach (VDEP_SpawnAnchor anchor : anchors)
				context.m_aAnchors.Insert(anchor);
		}
		context.m_fBoundaryClearance =
			request.m_ActorProfile.GetBoundaryClearance();
		context.m_iCandidateLimit = Math.Max(
			m_iStructuredCandidateLimit,
			8
		);
		context.m_BatchPolicy = batchPolicy;
		context.m_AttemptBudget = attemptBudget;
		context.m_iBatchMemberCount = batchMemberCount;
		context.m_iGenerationAttemptLimit = Math.Max(
			m_iStructuredGenerationAttemptLimit,
			context.m_iCandidateLimit
		);
		context.m_iPhysicalValidationLimit = Math.Max(
			m_iStructuredPhysicalValidationLimit,
			1
		);
		if (request.m_iMaximumPhysicalValidations >= 0)
		{
			context.m_iPhysicalValidationLimit = Math.Min(
				context.m_iPhysicalValidationLimit,
				request.m_iMaximumPhysicalValidations
			);
		}
		if (attemptBudget)
		{
			context.m_iPhysicalValidationLimit = Math.Min(
				context.m_iPhysicalValidationLimit,
				attemptBudget.m_iPhysicalValidationsRemaining);
		}
		// Exhaust the bounded candidate pool before declaring a deck unusable.
		if (surfaceGeometryOnly) context.m_iPhysicalValidationLimit = context.m_iCandidateLimit + 1;
		context.m_iProjectionFallbackLimit = Math.Clamp(
			m_iStructuredProjectionFallbackLimit,
			0,
			8
		);
		float dedupeDistance = Math.Max(
			m_fStructuredCandidateDedupeDistance,
			0.05
		);
		context.m_fDedupeDistanceSq = dedupeDistance * dedupeDistance;

		int candidateBuildStartedAtTick = System.GetTickCount();
		BuildRelevantStructuredParticipants(context);
		OrderStructuredSampleRegions(context);
		context.m_iCandidateBuildStartedAtTick = System.GetTickCount();
		context.m_iCandidateBuildBudgetMs =
			Math.Clamp(m_iStructuredCandidateBuildBudgetMs, 1, 16);
		BuildStructuredCandidatePool(context);
		SortStructuredCandidates(context);
		result.m_Diagnostics.m_fCandidateBuildTimeMs =
			System.GetTickCount() - candidateBuildStartedAtTick;
		result.m_Diagnostics.m_iCandidateCount = context.m_aCandidates.Count();
		// The soft budget only gates the sampling loop; a single expensive
		// step around it (a projection fallback on a dense outline once cost
		// 0.8 s) stalls the frame for every request that hits it. Name it.
		if (result.m_Diagnostics.m_fCandidateBuildTimeMs
			> context.m_iCandidateBuildBudgetMs * SLOW_CANDIDATE_BUILD_FACTOR)
		{
			PrintFormat(
				"VDEP_SPAWN event=slow_candidate_build requestId=%1 team=%2 budgetMs=%3 actualMs=%4 candidates=%5 generationAttempts=%6 area=%7",
				request.m_iRequestId,
				request.m_sTeamKey,
				context.m_iCandidateBuildBudgetMs,
				result.m_Diagnostics.m_fCandidateBuildTimeMs,
				context.m_aCandidates.Count(),
				result.m_Diagnostics.m_iGenerationAttemptCount,
				context.m_AreaQuery.m_Area.GetDebugName(),
				level: LogLevel.WARNING
			);
		}

		bool resolved;
		if (areaQuery.m_bTeamSpawnAreaApplied
			&& areaQuery.m_aRegions
			&& !areaQuery.m_aRegions.IsEmpty())
		{
			resolved = TryResolveBoundedRanked(context);
		}
		else
		{
			resolved = TryResolveBoundedRelaxation(
				context,
				-1,
				"",
				areaQuery.m_eSelectionRoute
			);
		}

		if (!resolved)
			resolved = TryResolveBoundedFallbackAnchor(context);
		if (resolved)
			return CompleteStructuredSuccess(request, result, !surfaceGeometryOnly);

		bool actorCapacityObserved = result.m_Diagnostics.m_iOccupancyRejected > 0
			|| result.m_Diagnostics.m_iFriendlyFloorRejected > 0;
		bool nonCapacityHardFailureObserved =
			result.m_Diagnostics.m_iGroundRejected > 0
			|| result.m_Diagnostics.m_iContainmentRejected > 0
			|| result.m_Diagnostics.m_iExclusionRejected > 0
			|| result.m_Diagnostics.m_iOtherHardRejected > 0;
		// A soft-budget stop is deliberately inconclusive. Fixed witnesses can
		// all coincide with the first few actors while most of a large region has
		// not been sampled yet; treating that partial observation as capacity
		// exhaustion incorrectly sends the request to its overall-area fallback.
		if (actorCapacityObserved && !nonCapacityHardFailureObserved
			&& !result.m_Diagnostics.m_bCandidateBuildBudgetReached)
		{
			result.m_eFailure = VDEP_ESpawnFailure.CAPACITY_EXHAUSTED;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
			result.m_sDetail = "current_actor_capacity";
		}
		else
		{
			result.m_eFailure = VDEP_ESpawnFailure.NO_VALID_POSITION;
			result.m_eFailureDisposition =
				VDEP_ESpawnFailureDisposition.RETRYABLE;
			if (result.m_Diagnostics.m_iPhysicalValidationCount
				>= context.m_iPhysicalValidationLimit)
			{
				result.m_eFailure = VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED;
				result.m_sDetail = "physical_validation_budget_exhausted";
			}
			else if (result.m_Diagnostics.m_bCandidateBuildBudgetReached)
			{
				result.m_eFailure = VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED;
				result.m_sDetail = "candidate_build_budget_exhausted";
			}
			else
			{
				result.m_sDetail = "bounded_candidates_exhausted";
			}
		}
		LogStructuredResult(request, result);
		return false;
	}

	protected bool TryResolveBoundedRanked(
		VDEP_StructuredSpawnSelectionContext context)
	{
		// Preserve the authored route: full enemy safety traverses descending
		// priority before either enemy safety or region ordering is relaxed.
		for (int priority = 10; priority >= 0; priority--)
		{
			if (CountStructuredCandidatesAtPriority(context, priority) == 0)
				continue;
			if (TryResolveBoundedEnemyTier(
				context,
				0,
				priority,
				"",
				VDEP_ETeamSpawnSelectionRoute.PRIORITY_SAFE))
			{
				return true;
			}
		}

		VDEP_EffectiveSpawnRegionQuery safestRegion;
		float safestScore = -1;
		foreach (VDEP_StructuredSpawnCandidate candidate : context.m_aCandidates)
		{
			if (!candidate || !candidate.m_bRegularCandidate
				|| !candidate.m_Region)
			{
				continue;
			}
			float score = GetCappedStructuredEnemyScore(candidate);
			if (!safestRegion || score > safestScore)
			{
				safestRegion = candidate.m_Region;
				safestScore = score;
			}
		}

		if (safestRegion && TryResolveBoundedRelaxation(
			context,
			-1,
			safestRegion.m_sRegionKey,
			VDEP_ETeamSpawnSelectionRoute.SAFEST_REGION_RELAXED))
		{
			context.m_Result.m_fTeamSpawnRegionSafetyScore = safestScore;
			return true;
		}

		context.m_Result.m_fTeamSpawnRegionSafetyScore = safestScore;
		return TryResolveBoundedRelaxation(
			context,
			-1,
			"",
			VDEP_ETeamSpawnSelectionRoute.ALL_REGIONS_RELAXED
		);
	}

	protected bool TryResolveBoundedRelaxation(
		VDEP_StructuredSpawnSelectionContext context,
		int requiredRegionPriority,
		string requiredRegionKey,
		VDEP_ETeamSpawnSelectionRoute route)
	{
		// The step after the last relaxation is BEST_AVAILABLE.
		for (int step = 0; step <= m_iRelaxationSteps + 1; step++)
		{
			if (TryResolveBoundedEnemyTier(
				context,
				step,
				requiredRegionPriority,
				requiredRegionKey,
				route))
			{
				return true;
			}
		}
		return false;
	}

	protected bool TryResolveBoundedEnemyTier(
		VDEP_StructuredSpawnSelectionContext context,
		int enemyStep,
		int requiredRegionPriority,
		string requiredRegionKey,
		VDEP_ETeamSpawnSelectionRoute route)
	{
		float preferredSpacing = Math.Max(
			context.m_Request.m_AllySeparation.m_fPreferredDistance,
			0
		);
		// Regions holding fewer allies come first; ally spacing then orders
		// the spots inside them. Every fuller count still waiting keeps one
		// physical check, so a region with no usable spot cannot hold up the
		// spawn.
		array<int> friendlyCounts = {};
		CollectStructuredFriendlyCounts(context, enemyStep,
			requiredRegionPriority, requiredRegionKey, friendlyCounts);
		int validationLimit = context.m_iPhysicalValidationLimit;
		bool selected;
		foreach (int level, int friendlyCount : friendlyCounts)
		{
			context.m_iPhysicalValidationLimit = Math.Min(validationLimit,
				Math.Max(validationLimit - (friendlyCounts.Count() - level - 1),
					context.m_Result.m_Diagnostics.m_iPhysicalValidationCount + 1));
			for (int spacingPass = 0; spacingPass < 3 && !selected; spacingPass++)
			{
				float spacingTarget;
				if (spacingPass == 0)
					spacingTarget = preferredSpacing;
				else if (spacingPass == 1)
					spacingTarget =
						context.m_Request.m_AllySeparation.m_fRelaxedDistance;
				else
					spacingTarget = 0;

				selected = TrySelectBoundedStructuredCandidate(
					context,
					spacingTarget,
					spacingPass,
					enemyStep,
					requiredRegionPriority,
					requiredRegionKey,
					route,
					false,
					friendlyCount);
			}
			if (selected)
				break;
		}
		context.m_iPhysicalValidationLimit = validationLimit;
		return selected;
	}

	// The ally counts, ascending, of the regions whose candidates this tier
	// could take.
	protected void CollectStructuredFriendlyCounts(
		VDEP_StructuredSpawnSelectionContext context,
		int enemyStep,
		int requiredRegionPriority,
		string requiredRegionKey,
		notnull array<int> friendlyCounts)
	{
		foreach (VDEP_StructuredSpawnCandidate candidate : context.m_aCandidates)
		{
			if (!IsStructuredCandidateInitiallyEligible(candidate, enemyStep, 0,
				requiredRegionPriority, requiredRegionKey, false, -1))
			{
				continue;
			}
			int friendlyCount = GetStructuredFriendlyCount(candidate);
			int insertAt = 0;
			while (insertAt < friendlyCounts.Count()
				&& friendlyCounts[insertAt] < friendlyCount)
			{
				insertAt++;
			}
			if (insertAt == friendlyCounts.Count()
				|| friendlyCounts[insertAt] != friendlyCount)
			{
				friendlyCounts.InsertAt(friendlyCount, insertAt);
			}
		}
	}

	protected int GetStructuredFriendlyCount(
		VDEP_StructuredSpawnCandidate candidate)
	{
		if (!candidate || !candidate.m_Region)
			return 0;
		return candidate.m_Region.m_iFriendlyCount;
	}

	protected bool TryResolveBoundedFallbackAnchor(
		VDEP_StructuredSpawnSelectionContext context)
	{
		return TrySelectBoundedStructuredCandidate(
			context,
			0,
			2,
			m_iRelaxationSteps + 1,
			-1,
			"",
			context.m_AreaQuery.m_eSelectionRoute,
			true,
			-1
		);
	}

	protected void BuildRelevantStructuredParticipants(
		VDEP_StructuredSpawnSelectionContext context)
	{
		VDEP_PlayArea area = context.m_AreaQuery.m_Area;
		if (!area || (context.m_Participants.m_aEnemies.IsEmpty()
			&& context.m_Participants.m_aFriendlies.IsEmpty()
			&& context.m_Participants.m_aOccupants.IsEmpty() && context.m_aAnchors.IsEmpty()))
			return;
		// Composite areas may traverse their boundary to calculate these bounds.
		vector centre = area.GetCentre();
		float radius = area.GetBoundingRadius();
		float threatInfluence = GetStructuredThreatInfluence(context);
		foreach (VDEP_SpawnParticipant enemy :
			context.m_Participants.m_aEnemies)
		{
			if (IsStructuredParticipantRelevant(
				context,
				centre, radius,
				enemy,
				threatInfluence))
			{
				context.m_aRelevantEnemies.Insert(enemy);
			}
		}
		foreach (VDEP_SpawnParticipant friendly :
			context.m_Participants.m_aFriendlies)
		{
			if (IsStructuredParticipantRelevant(
				context,
				centre, radius,
				friendly,
				context.m_Request.m_AllySeparation.m_fPreferredDistance))
			{
				context.m_aRelevantFriendlies.Insert(friendly);
			}
		}
		foreach (VDEP_SpawnParticipant occupant :
			context.m_Participants.m_aOccupants)
		{
			if (IsStructuredParticipantRelevant(
				context,
				centre, radius,
				occupant,
				0))
			{
				context.m_aRelevantOccupants.Insert(occupant);
			}
		}
		foreach (VDEP_SpawnAnchor anchor : context.m_aAnchors)
		{
			if (!anchor || !anchor.m_Entity || anchor.m_Entity.IsDeleted()
				|| anchor.m_Entity == context.m_Request.m_SubjectEntity)
			{
				continue;
			}
			// All candidates in this synchronous search see the same body.
			VDEP_SpawnParticipant anchorParticipant = new VDEP_SpawnParticipant(
				anchor.m_Entity, anchor.m_Entity.GetOrigin(), anchor.m_fRadius,
				anchor.m_fSeparationTolerance, anchor.m_sTeamKey);
			bool friendlyAnchor = IsAnchorFriendlyToRequest(anchor, context.m_Request);
			float influence = threatInfluence;
			if (friendlyAnchor)
				influence = context.m_Request.m_AllySeparation.m_fPreferredDistance;
			if (!IsStructuredParticipantRelevant(context, centre, radius, anchorParticipant, influence))
				continue;
			if (friendlyAnchor)
				context.m_aRelevantFriendlies.Insert(anchorParticipant);
			else
				context.m_aRelevantEnemies.Insert(anchorParticipant);
		}
	}

	protected bool IsStructuredParticipantRelevant(
		VDEP_StructuredSpawnSelectionContext context,
		vector centre, float radius,
		VDEP_SpawnParticipant participant,
		float softInfluence)
	{
		if (!participant || (context.m_Request.m_SubjectEntity
			&& participant.m_Entity == context.m_Request.m_SubjectEntity))
		{
			return false;
		}
		float hardFloor = context.m_Request.m_ActorProfile.m_fRadius
			+ participant.m_fRadius
			+ Math.Max(
				context.m_Request.m_ActorProfile.m_fSeparationTolerance,
				participant.m_fSeparationTolerance
			);
		return IsPositionRelevantToStructuredArea(
			centre, radius,
			participant.m_vPosition,
			Math.Max(softInfluence, hardFloor)
		);
	}

	protected bool IsPositionRelevantToStructuredArea(
		vector centre, float radius,
		vector position,
		float influence)
	{
		float maximumDistance = radius + Math.Max(influence, 0);
		return vector.DistanceSqXZ(position, centre)
			<= maximumDistance * maximumDistance;
	}

	protected void BuildStructuredCandidatePool(
		VDEP_StructuredSpawnSelectionContext context)
	{
		if (TryBuildStagingCandidate(context))
			return;
		ConfigureStructuredStripGrid(context);
		context.m_bSpawnSpots = AllowsSpawnSpots(context);
		// Bound fixed work as well as pool occupancy. On alternate retries use
		// only fresh samples: fixed points must not monopolize the physical
		// budget even when they rank above every generated candidate.
		int retry = Math.Max(context.m_Request.m_iSelectionAttempt - 1, 0);
		if (retry % 2 == 0)
			AddStructuredFixedCandidates(context, retry / 2);

		// Sample in the order selection accepts regions. The highest priority
		// takes tries until it holds one candidate fewer than the physical
		// check budget, so the next priority keeps a check, or until half the
		// search is spent, so a nearly consumed region cannot starve the rest.
		// A one-check budget has no check to spare. Within a priority the
		// regions holding the fewest allies take the first tries.
		array<ref VDEP_EffectiveSpawnRegionQuery> topRegions = {};
		array<ref VDEP_EffectiveSpawnRegionQuery> lowerRegions = {};
		int topPriority = SplitStructuredRegionsByTopPriority(
			context.m_aSampleRegions,
			topRegions,
			lowerRegions
		);
		bool topPhase = !topRegions.IsEmpty() && !lowerRegions.IsEmpty()
			&& context.m_iPhysicalValidationLimit > 1;
		array<ref VDEP_EffectiveSpawnRegionQuery> sampleRegions =
			context.m_aSampleRegions;
		if (topPhase)
			sampleRegions = topRegions;
		int phaseStart;
		int seedOffset = Math.AbsInt(
			context.m_Request.m_iRequestId * 17
				+ context.m_Request.m_iSessionId * 31
		) % 997;
		int retrySequenceOffset = Math.Max(
			context.m_Request.m_iSelectionAttempt - 1,
			0
		);
		// One new sample is guaranteed even when fixed work consumed the soft
		// budget. Rotate regions across retries instead of forcing an unbounded
		// first layer through every authored region in one frame.
		int minimumGeneratedAttempts = 1;
		int spotOffset = Math.RandomInt(0, 4096);
		bool mixLiveSamples;
		int generationStartedAtTick = System.GetTickCount();
		int generationBudgetMs = context.m_iCandidateBuildBudgetMs
			- (generationStartedAtTick - context.m_iCandidateBuildStartedAtTick);
		for (int attempt = 0; attempt < context.m_iGenerationAttemptLimit; attempt++)
		{
			int now = System.GetTickCount();
			if (attempt >= minimumGeneratedAttempts && CandidateBuildBudgetReached(context, now))
				break;
			if (context.m_aCandidates.Count() >= context.m_iCandidateLimit)
				break;
			if (topPhase && ((attempt >= minimumGeneratedAttempts
					&& (now - generationStartedAtTick) * 2 >= generationBudgetMs)
				|| attempt * 2 >= context.m_iGenerationAttemptLimit
				|| CountStructuredCandidatesAtPriority(context, topPriority)
					>= context.m_iPhysicalValidationLimit - 1))
			{
				topPhase = false;
				sampleRegions = lowerRegions;
				phaseStart = attempt;
			}
			int regionCount = sampleRegions.Count();
			int phaseAttempt = attempt - phaseStart;
			VDEP_PlayArea sampleArea = context.m_AreaQuery.m_Area;
			int sequenceLayer = phaseAttempt;
			VDEP_EffectiveSpawnRegionQuery sampleRegion = null;
			if (regionCount > 0)
			{
				sampleRegion =
					sampleRegions[(phaseAttempt + retrySequenceOffset) % regionCount];
				if (sampleRegion && sampleRegion.m_Area)
					sampleArea = sampleRegion.m_Area;
				sequenceLayer = phaseAttempt / regionCount;
			}
			// Once a tested spot is blocked, alternate with fresh samples in
			// this search so a crowded region needn't spend a frame retrying.
			if (OffersSpawnSpots(context, sampleRegion)
				&& sequenceLayer < sampleRegion.m_Region.m_aSpawnSpots.Count()
				&& (!mixLiveSamples || sequenceLayer % 2 == 0))
			{
				array<vector> spots = sampleRegion.m_Region.m_aSpawnSpots;
				vector spot = spots[(spotOffset + sequenceLayer) % spots.Count()];
				if (sampleRegion.m_Surface)
					spot = sampleRegion.m_Surface.ToWorld(spot);
				if (!TryAddStructuredCandidate(context, spot, false, true, sampleRegion))
					mixLiveSamples = true;
				continue;
			}
			// The guaranteed first layer stays contiguous across retries so a
			// budget-limited request eventually covers the sequence. If the frame
			// has time for more work, use a retry-specific block for the remaining
			// layers so physical validation is not spent on the prior candidate set.
			int sequenceIndex = sequenceLayer + seedOffset;
			if (sequenceLayer == 0)
				sequenceIndex += retrySequenceOffset / Math.Max(regionCount, 1);
			else
			{
				sequenceIndex += retrySequenceOffset
					* context.m_iGenerationAttemptLimit;
			}

			vector generated;
			if (context.m_bStripGrid)
			{
				int gridCount = context.m_iGridCountX * context.m_iGridCountZ;
				int cell = (seedOffset + context.m_Request.m_iStripSampleCursor) % gridCount;
				context.m_Request.m_iStripSampleCursor = (context.m_Request.m_iStripSampleCursor + 1) % gridCount;
				int columnIndex = cell % context.m_iGridCountX;
				int rowIndex = cell / context.m_iGridCountX;
				float column = columnIndex;
				float row = rowIndex;
				generated = context.m_vGridOrigin + context.m_vGridStepX * column + context.m_vGridStepZ * row;
			}
			else
			{
				generated = GenerateStructuredCandidatePoint(
					sampleArea, sequenceIndex, context.m_AreaQuery.m_bPreferNearAnchor,
					context.m_AreaQuery.m_vPreferredAnchor);
				if (context.m_bUseOpeningGroundHints && sampleRegion && sampleRegion.m_Region
					&& !sampleRegion.m_Surface && retry % 4 != 3)
				{
					// Try other parts of the same region first. An unfiltered retry
					// still reaches clear ground in a mixed land/water cell.
					VDEP_TeamSpawnRegionBinding binding = sampleRegion.m_Region;
					for (int redraw = 0; redraw < 4 && binding.HasRejectedOpeningGround(generated); redraw++)
					{
						int next = SPAWN_SPOT_SAMPLES + binding.m_iOpeningGroundSample;
						binding.m_iOpeningGroundSample++;
						generated = GenerateStructuredCandidatePoint(sampleArea, next, false, vector.Zero);
					}
				}
			}
			TryAddStructuredCandidate(
				context,
				generated,
				false,
				true
			);
		}

		if (context.m_aCandidates.IsEmpty()
			&& !context.m_bStripGrid
			&& !context.m_Result.m_Diagnostics.m_bCandidateBuildBudgetReached)
			TryAddStructuredProjectionFallbacks(context);
	}

	// Returns the highest priority, or -1 without regions.
	protected int SplitStructuredRegionsByTopPriority(
		notnull array<ref VDEP_EffectiveSpawnRegionQuery> regions,
		notnull array<ref VDEP_EffectiveSpawnRegionQuery> topRegions,
		notnull array<ref VDEP_EffectiveSpawnRegionQuery> lowerRegions)
	{
		int topPriority = -1;
		foreach (VDEP_EffectiveSpawnRegionQuery region : regions)
		{
			if (region.m_iPriority > topPriority)
				topPriority = region.m_iPriority;
		}
		foreach (VDEP_EffectiveSpawnRegionQuery candidateRegion : regions)
		{
			if (candidateRegion.m_iPriority == topPriority)
				topRegions.Insert(candidateRegion);
			else
				lowerRegions.Insert(candidateRegion);
		}
		return topPriority;
	}

	// A spot's height from a region's floor. A region without one ranks after
	// a floor whose band holds the spot and before a floor the spot misses.
	protected static const float OFF_FLOOR = 1000;

	protected float GetStructuredFloorDistance(
		VDEP_EffectiveSpawnRegionQuery region,
		vector position)
	{
		vector floor;
		if (!region.m_Surface
			|| !region.m_Surface.ProjectOntoPlane(position, floor))
		{
			return OFF_FLOOR;
		}
		float distance = Math.AbsFloat(position[1] - floor[1]);
		if (distance > region.m_Surface.m_fSearchHalfHeight)
			return OFF_FLOOR + distance;
		return distance;
	}

	// Lists the request's regions for sampling: those holding the fewest
	// allies first, equal ones in authored sequence from a random start so
	// none of them always leads. A round-start spawn spreading from its pad
	// keeps to the pad instead and counts no one.
	protected void OrderStructuredSampleRegions(
		VDEP_StructuredSpawnSelectionContext context)
	{
		VDEP_EffectiveSpawnAreaQuery query = context.m_AreaQuery;
		int regionCount = query.m_aRegions.Count();
		array<vector> friendlies = {};
		int start;
		if (regionCount > 1)
		{
			start = Math.RandomInt(0, regionCount);
			if (!query.m_bPreferNearAnchor)
				CollectStructuredFriendlyPositions(context, friendlies);
		}
		for (int offset = 0; offset < regionCount; offset++)
		{
			VDEP_EffectiveSpawnRegionQuery region =
				query.m_aRegions[(start + offset) % regionCount];
			if (!region || !region.m_Area)
				continue;
			VDEP_PlayArea outline = GetStructuredRegionOutline(region);
			vector centre = outline.GetCentre();
			float reach = outline.GetBoundingRadius();
			region.m_iFriendlyCount = 0;
			foreach (vector friendly : friendlies)
			{
				// The enclosing circle spares the outline test, which is slow
				// for a point outside it, for every ally standing elsewhere.
				if (vector.DistanceSqXZ(friendly, centre) <= reach * reach
					&& outline.Contains(friendly)
					&& GetStructuredFloorDistance(region, friendly) <= OFF_FLOOR)
				{
					region.m_iFriendlyCount++;
				}
			}
			int insertAt = context.m_aSampleRegions.Count();
			while (insertAt > 0 && context.m_aSampleRegions[insertAt - 1]
				.m_iFriendlyCount > region.m_iFriendlyCount)
			{
				insertAt--;
			}
			context.m_aSampleRegions.InsertAt(region, insertAt);
		}
	}

	// The region's own outline, which answers without the costlier overall one.
	protected VDEP_PlayArea GetStructuredRegionOutline(
		VDEP_EffectiveSpawnRegionQuery region)
	{
		if (region.m_Region && region.m_Region.m_Area)
			return region.m_Region.m_Area;
		return region.m_Area;
	}

	// The final check pins a spot to its floor region, so the spot must clear
	// that region's own edge, not only the edge of one stacked over it.
	protected bool ClearsOwnFloorRegion(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_EffectiveSpawnRegionQuery region,
		vector position)
	{
		return !region || !region.m_Surface
			|| GetStructuredRegionOutline(region).DistanceToEdge(position) + 0.001
				>= context.m_fBoundaryClearance;
	}

	// The stock standing character and the number of spots tried per region
	// when a session tests its regions' spots.
	protected static const float SPAWN_SPOT_RADIUS = 0.5;
	protected static const float SPAWN_SPOT_HEIGHT = 2;
	protected static const float SPAWN_SPOT_TOLERANCE = 0.25;
	protected static const int SPAWN_SPOT_SAMPLES = 80;

	// Tries the next spots of one region against every check a session cannot
	// change: clear of the region's own edge, the sound-map filter, a floor,
	// slope and standing room. Stops at the tick deadline and returns whether
	// the region is finished. Searches then draw from the spots kept and test
	// only what moves, so none is spent on a hole, a wall or a blocked centre.
	// A region that cannot be read yet stays on live sampling.
	bool SampleSpawnSpots(VDEP_TeamSpawnRegionBinding region, int deadlineTick)
	{
		BaseWorld world = GetGame().GetWorld();
		VDEP_PlayArea area = region.m_Area;
		if (!m_bAuthority || !world || !m_GroundValidator || !area)
			return true;
		area.BeginQuery();
		VDEP_SpawnSurface surface;
		if (region.m_SourceEntity)
			surface = region.m_SourceEntity.CaptureSpawnSurface();
		if (!area.IsValid() || (surface && !surface.IsAvailable()))
			return true;
		if (!region.m_aSpawnSpots)
			region.m_aSpawnSpots = {};
		VDEP_SpawnActorProfile actor = VDEP_SpawnActorProfile.Create(
			SPAWN_SPOT_RADIUS, SPAWN_SPOT_HEIGHT, SPAWN_SPOT_TOLERANCE,
			SPAWN_SPOT_TOLERANCE, false);
		while (region.m_iSpawnSpotSamples < SPAWN_SPOT_SAMPLES)
		{
			if (System.GetTickCount() >= deadlineTick)
				return false;
			region.m_iSpawnSpotSamples++;
			vector spot = area.GetSamplePoint(
				StructuredRadicalInverse(region.m_iSpawnSpotSamples, 2),
				StructuredRadicalInverse(region.m_iSpawnSpotSamples, 3));
			if (area.DistanceToEdge(spot) + 0.001 < actor.GetBoundaryClearance()
				|| !VDEP_SoundMap.Passes(world, spot, region.m_fMinimumForest,
					region.m_fMinimumCity, region.m_bMatchAnySoundMapFilter))
			{
				continue;
			}
			vector resolved;
			VDEP_EGroundValidationFailure failure;
			if (!surface)
			{
				bool clear = m_GroundValidator.ValidateForActor(world, spot, actor, null, resolved, failure);
				if (clear)
					region.m_aSpawnSpots.Insert(spot);
				if (clear || m_GroundValidator.IsFixedGroundFailure(failure))
					region.RecordOpeningGround(spot, clear);
			}
			else if (m_GroundValidator.ValidateSurfaceGeometry(world, spot, actor, surface, resolved, failure))
			{
				// The plane, not the floor found: the search resolves it again.
				surface.ProjectOntoPlane(spot, spot);
				region.m_aSpawnSpots.Insert(surface.ToLocal(spot));
			}
		}
		region.m_bSpawnSpotsReady = true;
		return true;
	}

	// Tested spots suit a lone character no larger than the stock one, placed
	// by ordinary sampling: the sound-map filter they passed binds characters
	// only. Every other retry samples live instead, so a team that has filled
	// its spots still finds room between them.
	protected bool AllowsSpawnSpots(VDEP_StructuredSpawnSelectionContext context)
	{
		VDEP_SpawnActorProfile actor = context.m_Request.m_ActorProfile;
		int retry = Math.Max(context.m_Request.m_iSelectionAttempt - 1, 0);
		return retry % 2 == 0 && context.m_Request.m_bPlayerSpawnRequest
			&& context.m_iBatchMemberCount <= 1 && !context.m_bStripGrid
			&& !context.m_bSurfaceGeometryOnly
			&& !context.m_AreaQuery.m_bPreferNearAnchor
			&& !actor.m_bRequireNavmesh
			&& actor.m_fRadius <= SPAWN_SPOT_RADIUS
			&& actor.m_fHeight <= SPAWN_SPOT_HEIGHT
			&& actor.GetBoundaryClearance()
				<= SPAWN_SPOT_RADIUS + SPAWN_SPOT_TOLERANCE;
	}

	// Whether this search draws the region's tested spots. A region that
	// kept none is still sampled live.
	protected bool OffersSpawnSpots(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_EffectiveSpawnRegionQuery region)
	{
		return context.m_bSpawnSpots && region && region.m_Region
			&& region.m_Region.m_bSpawnSpotsReady
			&& !region.m_Region.m_aSpawnSpots.IsEmpty();
	}

	protected void CollectStructuredFriendlyPositions(
		VDEP_StructuredSpawnSelectionContext context,
		notnull array<vector> positions)
	{
		IEntity subject = context.m_Request.m_SubjectEntity;
		foreach (VDEP_SpawnParticipant friendly : context.m_aRelevantFriendlies)
		{
			if (friendly && (!subject || friendly.m_Entity != subject))
				positions.Insert(friendly.m_vPosition);
		}
	}

	protected int CountStructuredCandidatesAtPriority(
		VDEP_StructuredSpawnSelectionContext context,
		int priority)
	{
		int count;
		foreach (VDEP_StructuredSpawnCandidate candidate : context.m_aCandidates)
		{
			if (candidate && candidate.m_bRegularCandidate
				&& candidate.m_Region
				&& candidate.m_Region.m_iPriority == priority)
			{
				count++;
			}
		}
		return count;
	}

	protected void AddStructuredFixedCandidates(
		VDEP_StructuredSpawnSelectionContext context, int rotation)
	{
		// In rotation order: fallback anchors, then the interior witnesses.
		array<vector> fixed = {};
		foreach (vector anchor : context.m_AreaQuery.m_aFallbackAnchors)
			fixed.Insert(anchor);
		int fallbackCount = fixed.Count();
		// Arbitrary centre/seed positions fragment a dense strip's lattice.
		// Explicit fallback anchors retain their meaning and are never moved.
		if (!context.m_bStripGrid)
			AddStructuredInteriorWitnesses(context, fixed);
		int total = fixed.Count();
		if (total == 0)
			return;
		int limit = Math.Min(total, context.m_iCandidateLimit / 2);
		int start = (rotation * limit) % total;
		for (int offset = 0; offset < limit; offset++)
		{
			int index = (start + offset) % total;
			bool fallback = index < fallbackCount;
			TryAddStructuredCandidate(context, fixed[index], fallback, !fallback);
			// Fixed points take at most half the soft budget, as they take half
			// the slots: a region's seed can be blocked for good, a sample not.
			if ((System.GetTickCount() - context.m_iCandidateBuildStartedAtTick) * 2
				>= context.m_iCandidateBuildBudgetMs)
				break;
		}
	}

	// Region seeds and centres follow the sampling order, so a search cut
	// short still starts in the emptiest regions. A region offering tested
	// spots needs neither. Seeds outside every region come after the regions'.
	protected void AddStructuredInteriorWitnesses(
		VDEP_StructuredSpawnSelectionContext context,
		notnull array<vector> fixed)
	{
		VDEP_EffectiveSpawnAreaQuery query = context.m_AreaQuery;
		int seedCount = query.m_aInteriorSeeds.Count();
		array<int> regionSeeds = {};
		array<vector> centres = {};
		foreach (VDEP_EffectiveSpawnRegionQuery region : context.m_aSampleRegions)
		{
			bool sampled = !OffersSpawnSpots(context, region);
			int seedEnd = Math.Min(region.m_iSeedEnd, seedCount);
			for (int seed = region.m_iFirstSeed; seed < seedEnd; seed++)
			{
				regionSeeds.Insert(seed);
				if (sampled)
					fixed.Insert(query.m_aInteriorSeeds[seed]);
			}
			if (sampled)
				centres.Insert(region.m_Area.GetCentre());
		}
		for (int otherSeed = 0; otherSeed < seedCount; otherSeed++)
		{
			if (!regionSeeds.Contains(otherSeed))
				fixed.Insert(query.m_aInteriorSeeds[otherSeed]);
		}
		if (query.m_bPreferNearAnchor)
			fixed.Insert(query.m_vPreferredAnchor);
		// The overall centre serves only where some region is still sampled.
		if (!centres.IsEmpty() || context.m_aSampleRegions.IsEmpty())
			fixed.Insert(query.m_Area.GetCentre());
		foreach (vector centre : centres)
			fixed.Insert(centre);
	}

	// Candidate quality is fixed after the pool is built. Ranking once turns all
	// enemy/ally/region fallback passes into linear scans; the former selector
	// repeatedly searched the whole pool for the next-best unvisited candidate.
	protected void SortStructuredCandidates(
		VDEP_StructuredSpawnSelectionContext context)
	{
		if (!context || context.m_aCandidates.Count() < 2)
			return;

		array<ref VDEP_StructuredSpawnCandidate> ranked = {};
		foreach (VDEP_StructuredSpawnCandidate candidate : context.m_aCandidates)
		{
			float score = GetStructuredCandidateScore(context, candidate);
			int insertAt = ranked.Count();
			for (int index = 0; index < ranked.Count(); index++)
			{
				if (score > GetStructuredCandidateScore(context, ranked[index]))
				{
					insertAt = index;
					break;
				}
			}
			ranked.InsertAt(candidate, insertAt);
		}
		context.m_aCandidates = ranked;
	}

	// A single teamless region with no threat preference can take its first
	// clear position. Staggered rows leave space for the rest of the wave.
	protected bool TryBuildStagingCandidate(VDEP_StructuredSpawnSelectionContext context)
	{
		VDEP_SpawnRequest request = context.m_Request;
		if (request.m_ePacing != VDEP_ESpawnPacing.FRAME_BUDGETED
			|| !request.m_bPlayerSpawnRequest || !request.IsTeamless()
			|| context.m_iBatchMemberCount > 1 || context.m_AreaQuery.m_bPreferNearAnchor
			|| context.m_AreaQuery.m_aRegions.Count() != 1 || context.m_aSampleRegions.Count() != 1
			|| request.m_iSelectionAttempt % 4 == 0)
			return false;
		VDEP_EffectiveSpawnRegionQuery region = context.m_aSampleRegions[0];
		VDEP_SpawnActorProfile profile = request.m_ActorProfile;
		vector centre, axisX, halfExtents;
		if (!region.m_Region || region.m_Surface || region.m_fPreferredThreatDistance != 0
			|| profile.m_bAirborne || profile.m_bWaterborne
			|| !region.m_Area.GetSamplingBounds(centre, axisX, halfExtents))
			return false;

		float spacing = 2 * profile.m_fRadius + profile.m_fSeparationTolerance;
		float rowSpacing = spacing * 0.8660254; // sin(60 degrees)
		float width = 2 * (halfExtents[0] - context.m_fBoundaryClearance);
		float depth = 2 * (halfExtents[2] - context.m_fBoundaryClearance);
		if (width < 0 || depth < 0 || width / spacing > 32766 || depth / rowSpacing > 32766)
			return false;
		int columns = Math.Floor(width / spacing) + 1;
		int rows = Math.Floor(depth / rowSpacing) + 1;
		int cells = columns * rows;
		int period = 1;
		while (period < cells)
			period *= 2;
		vector axisZ = Vector(-axisX[2], 0, axisX[0]);
		for (int attempt = 0; attempt < context.m_iGenerationAttemptLimit; attempt++)
		{
			if (attempt > 0 && System.GetTickCount() - context.m_iCandidateBuildStartedAtTick >= context.m_iCandidateBuildBudgetMs)
				break;
			// Bit-reversed order spreads early bodies across the region and visits
			// every cell before repeating. Only the cursor survives the request.
			int ordinal = region.m_Region.m_iStagingCellCursor;
			region.m_Region.m_iStagingCellCursor = (ordinal + 1) % period;
			int cell = 0;
			for (int bit = period / 2; bit > 0; bit /= 2)
			{
				cell += (ordinal % 2) * bit;
				ordinal /= 2;
			}
			if (cell >= cells)
				continue;
			int column = cell % columns;
			int row = cell / columns;
			int stagger = row % 2;
			float x = (column - (columns - 1) * 0.5 + stagger * 0.5) * spacing;
			float z = (row - (rows - 1) * 0.5) * rowSpacing;
			int index = context.m_aCandidates.Count();
			if (!TryAddStructuredCandidate(context, centre + axisX * x + axisZ * z, false, true)
				|| context.m_aCandidates.Count() == index)
				continue;
			VDEP_StructuredSpawnCandidate candidate = context.m_aCandidates[index];
			if (ValidateBoundedStructuredCandidate(context, candidate)
				&& ResolvedStructuredCandidateIsEligible(context, candidate, 0, 0, region.m_iPriority, region.m_sRegionKey))
				return true;
			if (context.m_Result.m_Diagnostics.m_iPhysicalValidationCount >= context.m_iPhysicalValidationLimit)
				break;
		}
		return false;
	}

	protected void ConfigureStructuredStripGrid(VDEP_StructuredSpawnSelectionContext context)
	{
		context.m_bStripGrid = false;
		// Keep formations, pad overflow and disconnected-region routing on their
		// existing sampler. Every fourth retry also uses that sampler, so blocked
		// lattice seats never exclude valid positions between them indefinitely.
		int retry = Math.Max(context.m_Request.m_iSelectionAttempt - 1, 0);
		if (context.m_iBatchMemberCount > 1 || context.m_AreaQuery.m_bPreferNearAnchor
			|| context.m_AreaQuery.m_aRegions.Count() > 1 || retry % 4 == 3)
			return;
		VDEP_PlayArea sampleArea = context.m_AreaQuery.m_Area;
		if (context.m_AreaQuery.m_aRegions.Count() == 1)
		{
			VDEP_EffectiveSpawnRegionQuery region = context.m_AreaQuery.m_aRegions[0];
			if (!region)
				return;
			sampleArea = region.m_Area;
		}
		vector centre, axisX, halfExtents;
		if (!sampleArea || !sampleArea.GetSamplingBounds(centre, axisX, halfExtents))
			return;
		float shorter = Math.Min(halfExtents[0], halfExtents[2]);
		float longer = Math.Max(halfExtents[0], halfExtents[2]);
		if (shorter <= 0 || longer < shorter * 4)
			return;
		float width = 2 * (halfExtents[0] - context.m_fBoundaryClearance);
		float depth = 2 * (halfExtents[2] - context.m_fBoundaryClearance);
		if (width < 0 || depth < 0)
			return;
		VDEP_SpawnActorProfile profile = context.m_Request.m_ActorProfile;
		// Give both actors their separation tolerance: 1.5 m for the stock
		// infantry profile, above its unchanged 1.25 m hard collision floor.
		float spacing = 2 * (profile.m_fRadius + profile.m_fSeparationTolerance);
		// Avoid overflowing the virtual grid count on enormous custom areas.
		if (width / spacing > 32766 || depth / spacing > 32766)
			return;
		int intervalsX = Math.Floor(width / spacing + 0.0001);
		int intervalsZ = Math.Floor(depth / spacing + 0.0001);
		context.m_iGridCountX = intervalsX + 1;
		context.m_iGridCountZ = intervalsZ + 1;
		vector axisZ = Vector(-axisX[2], 0, axisX[0]);
		context.m_vGridOrigin = centre;
		context.m_vGridStepX = vector.Zero;
		context.m_vGridStepZ = vector.Zero;
		if (intervalsX > 0)
		{
			context.m_vGridOrigin -= axisX * width * 0.5;
			context.m_vGridStepX = axisX * (width / intervalsX);
		}
		if (intervalsZ > 0)
		{
			context.m_vGridOrigin -= axisZ * depth * 0.5;
			context.m_vGridStepZ = axisZ * (depth / intervalsZ);
		}
		context.m_bStripGrid = true;
	}

	protected vector GenerateStructuredCandidatePoint(
		VDEP_PlayArea area,
		int sequenceIndex,
		bool preferNearAnchor,
		vector preferredAnchor)
	{
		if (!area)
			return vector.Zero;
		int index = Math.Max(sequenceIndex + 1, 1);
		float u = StructuredRadicalInverse(index, 2);
		float v = StructuredRadicalInverse(index, 3);
		if (!preferNearAnchor)
			return area.GetSamplePoint(u, v);

		// A pad-only round start may place its preferred anchor outside the
		// normal overflow area. Cover the complete area from that anchor so
		// retained candidates can still be ranked outward from the pad.
		float radius = (area.GetBoundingRadius()
			+ vector.DistanceXZ(preferredAnchor, area.GetCentre())) * Math.Sqrt(u);
		float angle = v * Math.PI * 2;
		return Vector(
			preferredAnchor[0] + Math.Cos(angle) * radius,
			preferredAnchor[1],
			preferredAnchor[2] + Math.Sin(angle) * radius
		);
	}

	protected void TryAddStructuredProjectionFallbacks(
		VDEP_StructuredSpawnSelectionContext context)
	{
		VDEP_EffectiveSpawnAreaQuery query = context.m_AreaQuery;
		int regionCount = context.m_aSampleRegions.Count();
		int limit = Math.Min(regionCount + 1, context.m_iProjectionFallbackLimit);
		for (int i = 0; i < limit; i++)
		{
			VDEP_PlayArea area = query.m_Area;
			VDEP_EffectiveSpawnRegionQuery region = null;
			if (i < regionCount)
			{
				region = context.m_aSampleRegions[i];
				area = region.m_Area;
			}
			else if (regionCount > 0 && (query.m_Binding || area == context.m_aSampleRegions[0].m_Area))
			{
				// The router builds the overall query from these same intersections.
				return;
			}
			if (CandidateBuildBudgetReached(context, System.GetTickCount()))
				return;
			VDEP_PlayAreaIntersection intersection = VDEP_PlayAreaIntersection.Cast(area);
			if (intersection && region && region.m_iFirstSeed < region.m_iSeedEnd)
			{
				AddStructuredWitnessCandidates(context, intersection, query.m_aInteriorSeeds[region.m_iFirstSeed]);
			}
			else
			{
				vector projected;
				if (area.FindNearestInterior(area.GetCentre(), context.m_fBoundaryClearance, projected))
					TryAddStructuredCandidate(context, projected, false, true);
			}
			if (!context.m_aCandidates.IsEmpty() || context.m_Result.m_Diagnostics.m_bCandidateBuildBudgetReached)
				return;
		}
	}

	protected bool CandidateBuildBudgetReached(VDEP_StructuredSpawnSelectionContext context, int now)
	{
		if (now - context.m_iCandidateBuildStartedAtTick < context.m_iCandidateBuildBudgetMs)
			return false;
		context.m_Result.m_Diagnostics.m_bCandidateBuildBudgetReached = true;
		return true;
	}

	protected void AddStructuredWitnessCandidates(VDEP_StructuredSpawnSelectionContext context,
		VDEP_PlayAreaIntersection intersection, vector witness)
	{
		TryAddStructuredCandidate(context, witness, false, true);
		array<vector> boundary = {};
		intersection.GetTeamSpawnBoundary(boundary);
		int count = boundary.Count();
		int start = count * StructuredRadicalInverse(context.m_Request.m_iSelectionAttempt, 2);
		for (int i = 0; i < count; i++)
		{
			if (CandidateBuildBudgetReached(context, System.GetTickCount()))
				return;
			vector point;
			if (intersection.ProjectTeamBoundarySample(boundary[(start + i) % count], context.m_fBoundaryClearance, point)
				&& point != witness && TryAddStructuredCandidate(context, point, false, true)
				&& context.m_aCandidates.Count() >= 2)
				return;
		}
	}

	static float StructuredRadicalInverse(int index, int baseValue)
	{
		float result;
		float fraction = 1.0 / baseValue;
		while (index > 0)
		{
			int digit = index % baseValue;
			result += digit * fraction;
			index = index / baseValue;
			fraction = fraction / baseValue;
		}
		return result;
	}

	// A tested spot clears its own region. The current overall boundary and
	// its inset still apply, including where the two outlines cross.
	protected bool TryAddStructuredCandidate(
		VDEP_StructuredSpawnSelectionContext context,
		vector position,
		bool fallbackAnchor,
		bool regularCandidate,
		VDEP_EffectiveSpawnRegionQuery spotRegion = null)
	{
		context.m_Result.m_Diagnostics.m_iGenerationAttemptCount++;
		foreach (VDEP_StructuredSpawnCandidate existing :
			context.m_aCandidates)
		{
			// Height counts: the same spot on two stacked floors is two spots.
			if (!existing || vector.DistanceSq(
				existing.m_vPosition,
				position) > context.m_fDedupeDistanceSq)
			{
				continue;
			}
			existing.m_bFallbackAnchor =
				existing.m_bFallbackAnchor || fallbackAnchor;
			existing.m_bRegularCandidate =
				existing.m_bRegularCandidate || regularCandidate;
			return true;
		}
		if (context.m_aCandidates.Count() >= context.m_iCandidateLimit)
			return false;

		VDEP_PlayArea area = context.m_AreaQuery.m_Area;
		if (!area.Contains(position)
			|| area.DistanceToEdge(position) + 0.001
				< context.m_fBoundaryClearance)
		{
			context.m_Result.m_Diagnostics.m_iContainmentRejected++;
			return false;
		}
		if (context.m_AreaQuery.IsPositionExcluded(position))
		{
			context.m_Result.m_Diagnostics.m_iExclusionRejected++;
			return false;
		}
		VDEP_StructuredSpawnCandidate candidate =
			new VDEP_StructuredSpawnCandidate();
		candidate.m_vPosition = position;
		candidate.m_bFallbackAnchor = fallbackAnchor;
		candidate.m_bRegularCandidate = regularCandidate;
		candidate.m_fTieBreaker = Math.RandomFloat01();
		candidate.m_Region = spotRegion;
		if (!spotRegion)
		{
			candidate.m_Region = FindHighestStructuredRegionAtPosition(
				context.m_AreaQuery,
				position,
				context
			);
			if ((context.m_AreaQuery.m_bTeamSpawnAreaApplied && !candidate.m_Region)
				|| !ClearsOwnFloorRegion(context, candidate.m_Region, position)
				|| !PassesSoundMapFilters(context, candidate.m_Region, position)
				|| !CanContainStructuredBatch(context, candidate.m_Region, position))
			{
				context.m_Result.m_Diagnostics.m_iContainmentRejected++;
				return false;
			}
		}
		if (!EvaluateStructuredHardFloors(
			context,
			position,
			candidate.m_fNearestEnemy,
			candidate.m_fNearestFriendly))
		{
			return false;
		}
		context.m_aCandidates.Insert(candidate);
		return true;
	}

	protected VDEP_EffectiveSpawnRegionQuery FindHighestStructuredRegionAtPosition(
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		vector position,
		VDEP_StructuredSpawnSelectionContext context)
	{
		VDEP_EffectiveSpawnRegionQuery selected;
		float selectedFloorDistance;
		foreach (VDEP_EffectiveSpawnRegionQuery region : areaQuery.m_aRegions)
		{
			if (!region || !region.m_Area || !region.m_Area.Contains(position))
				continue;
			if (!CanContainStructuredBatch(context, region, position))
				continue;
			float floorDistance = GetStructuredFloorDistance(region, position);
			if (!selected || IsStructuredRegionPreferred(region, floorDistance,
				selected, selectedFloorDistance))
			{
				selected = region;
				selectedFloorDistance = floorDistance;
			}
		}
		return selected;
	}

	// Regions stacked over one another share an outline, so a spot goes to a
	// region whose floor band holds its height before one whose floor it
	// misses. Authored priority, the nearer floor and authoring order follow.
	protected bool IsStructuredRegionPreferred(
		VDEP_EffectiveSpawnRegionQuery region,
		float floorDistance,
		VDEP_EffectiveSpawnRegionQuery other,
		float otherFloorDistance)
	{
		bool holdsSpot = floorDistance <= OFF_FLOOR;
		if (holdsSpot != (otherFloorDistance <= OFF_FLOOR))
			return holdsSpot;
		if (region.m_iPriority != other.m_iPriority)
			return region.m_iPriority > other.m_iPriority;
		if (floorDistance != otherFloorDistance)
			return floorDistance < otherFloorDistance;
		return region.m_iAuthoringOrder < other.m_iAuthoringOrder;
	}

	// Only character spawns are filtered: by their team region's minimums, or
	// by the request's for overall-random placement.
	protected bool PassesSoundMapFilters(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_EffectiveSpawnRegionQuery region,
		vector position)
	{
		VDEP_SpawnRequest request = context.m_Request;
		if (!request.m_bPlayerSpawnRequest)
			return true;
		if (region && region.m_Region)
		{
			return VDEP_SoundMap.Passes(context.m_World, position,
				region.m_Region.m_fMinimumForest, region.m_Region.m_fMinimumCity,
				region.m_Region.m_bMatchAnySoundMapFilter);
		}
		return VDEP_SoundMap.Passes(context.m_World, position,
			request.m_fOverallMinimumForest, request.m_fOverallMinimumCity);
	}

	// Search for a centre that fits the whole batch, using each candidate
	// region's own settings. Checking only the leader can repeatedly select a
	// small high-priority region while a larger compatible region is available.
	protected bool CanContainStructuredBatch(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_EffectiveSpawnRegionQuery region,
		vector position)
	{
		if (!context.m_BatchPolicy || context.m_iBatchMemberCount <= 1)
			return true;
		VDEP_SpawnBatchPolicy policy = context.m_BatchPolicy;
		VDEP_PlayArea area = context.m_AreaQuery.m_Area;
		if (region)
		{
			area = region.m_Area;
			if (context.m_Request.m_bPlayerSpawnRequest && region.m_InfantryBatchPolicy)
				policy = region.m_InfantryBatchPolicy;
		}
		if (!policy.m_bEnabled || context.m_iBatchMemberCount > policy.m_iMaximumBatchSize)
			return false;
		float spacing = VDEP_SpawnBatchMath.GetProfileMinimumSpacing(
			policy.m_fMinimumMemberDistance, context.m_Request.m_ActorProfile);
		float radius = VDEP_SpawnBatchMath.GetRingRadius(context.m_iBatchMemberCount, spacing);
		return VDEP_SpawnBatchMath.GetMaximumPairDistance(context.m_iBatchMemberCount, radius)
				<= policy.m_fMaximumMemberDistance + 0.001
			&& area.Contains(position)
			&& area.DistanceToEdge(position) + 0.001 >= radius + context.m_fBoundaryClearance;
	}

	protected bool EvaluateStructuredHardFloors(
		VDEP_StructuredSpawnSelectionContext context,
		vector position,
		out float nearestEnemy,
		out float nearestFriendly)
	{
		float nearestEnemySq = float.MAX;
		float nearestFriendlySq = float.MAX;
		float ignoredNearestSq = float.MAX;
		bool valid = true;
		if (!ScanStructuredParticipantFloors(
			context,
			position,
			context.m_aRelevantEnemies,
			false,
			true,
			nearestEnemySq))
		{
			valid = false;
		}
		if (!ScanStructuredParticipantFloors(
			context,
			position,
			context.m_aRelevantFriendlies,
			true,
			true,
			nearestFriendlySq))
		{
			valid = false;
		}
		if (!ScanStructuredParticipantFloors(
			context,
			position,
			context.m_aRelevantOccupants,
			false,
			false,
			ignoredNearestSq))
		{
			valid = false;
		}

		nearestEnemy = float.MAX;
		if (nearestEnemySq < float.MAX)
			nearestEnemy = Math.Sqrt(nearestEnemySq);
		nearestFriendly = float.MAX;
		if (nearestFriendlySq < float.MAX)
			nearestFriendly = Math.Sqrt(nearestFriendlySq);
		return valid;
	}

	protected bool ScanStructuredParticipantFloors(
		VDEP_StructuredSpawnSelectionContext context,
		vector position,
		array<ref VDEP_SpawnParticipant> others,
		bool friendly,
		bool trackNearest,
		inout float nearestSq)
	{
		bool valid = true;
		foreach (VDEP_SpawnParticipant other : others)
		{
			if (!other || (context.m_Request.m_SubjectEntity
				&& other.m_Entity == context.m_Request.m_SubjectEntity))
			{
				continue;
			}
			float distanceSq = vector.DistanceSqXZ(position, other.m_vPosition);
			if (trackNearest)
				nearestSq = Math.Min(nearestSq, distanceSq);
			float hardFloor = context.m_Request.m_ActorProfile.m_fRadius
				+ other.m_fRadius
				+ Math.Max(
					context.m_Request.m_ActorProfile.m_fSeparationTolerance,
					other.m_fSeparationTolerance
				);
			float floorWithTolerance = Math.Max(hardFloor - 0.001, 0);
			if (distanceSq >= floorWithTolerance * floorWithTolerance
				|| HasVerticalClearance(context, position, other.m_Entity, other.m_fSeparationTolerance))
				continue;
			valid = false;
			if (friendly)
				context.m_Result.m_Diagnostics.m_iFriendlyFloorRejected++;
			else
				context.m_Result.m_Diagnostics.m_iOccupancyRejected++;
		}
		return valid;
	}

	// Air and surface-bound pads can share XZ when their actor cylinder clears
	// the other body's world bounds. Terrain placement retains horizontal separation.
	protected bool HasVerticalClearance(VDEP_StructuredSpawnSelectionContext context, vector position, IEntity other, float otherTolerance)
	{
		VDEP_SpawnActorProfile profile = context.m_Request.m_ActorProfile;
		if ((!profile.m_bAirborne && !context.m_ExactSurface) || !other || other.IsDeleted()) return false;
		vector mins, maxs;
		other.GetWorldBounds(mins, maxs);
		if (maxs[1] <= mins[1]) return false;
		float tolerance = Math.Max(profile.m_fSeparationTolerance, otherTolerance);
		return position[1] > maxs[1] + tolerance || position[1] + profile.m_fHeight < mins[1] - tolerance;
	}

	protected float GetCappedStructuredEnemyScore(
		VDEP_StructuredSpawnCandidate candidate)
	{
		if (!candidate || candidate.m_fNearestEnemy == float.MAX)
			return m_fPreferredThreatDistance;
		return Math.Min(
			candidate.m_fNearestEnemy,
			m_fPreferredThreatDistance
		);
	}

	protected float GetStructuredCandidateScore(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_StructuredSpawnCandidate candidate)
	{
		float enemyScore = GetCappedStructuredEnemyScore(candidate);
		float allyScore = context.m_Request.m_AllySeparation
			.m_fPreferredDistance;
		if (candidate.m_fNearestFriendly != float.MAX)
		{
			allyScore = Math.Min(
				candidate.m_fNearestFriendly,
				context.m_Request.m_AllySeparation.m_fPreferredDistance
			);
		}
		float score = enemyScore * 1000 + allyScore
			+ candidate.m_fTieBreaker * 0.01;
		if (context.m_AreaQuery.m_bPreferNearAnchor)
		{
			// Enemy and ally thresholds are filtered before selection. Within a
			// passing tier, round-start overflow expands outward from its pad.
			score = 0 - vector.DistanceXZ(
				candidate.m_vPosition,
				context.m_AreaQuery.m_vPreferredAnchor
			) + enemyScore * 0.001 + allyScore * 0.0001;
		}
		return score;
	}

	protected bool IsStructuredCandidateInitiallyEligible(
		VDEP_StructuredSpawnCandidate candidate,
		int enemyStep,
		float allyThreshold,
		int requiredRegionPriority,
		string requiredRegionKey,
		bool fallbackOnly,
		int requiredFriendlyCount)
	{
		if (!candidate
			|| candidate.m_ePhysicalState
				== VDEP_EStructuredCandidatePhysicalState.FAILED)
		{
			return false;
		}
		if (requiredFriendlyCount >= 0
			&& GetStructuredFriendlyCount(candidate) != requiredFriendlyCount)
		{
			return false;
		}
		if (fallbackOnly)
		{
			if (!candidate.m_bFallbackAnchor)
				return false;
		}
		else if (!candidate.m_bRegularCandidate)
		{
			return false;
		}
		if (requiredRegionPriority >= 0
			&& (!candidate.m_Region
				|| candidate.m_Region.m_iPriority != requiredRegionPriority))
		{
			return false;
		}
		if (!requiredRegionKey.IsEmpty()
			&& (!candidate.m_Region
				|| candidate.m_Region.m_sRegionKey != requiredRegionKey))
		{
			return false;
		}
		if (candidate.m_fNearestEnemy != float.MAX
			&& candidate.m_fNearestEnemy + 0.001
				< GetStructuredEnemyThreshold(candidate.m_Region, enemyStep))
		{
			return false;
		}
		return candidate.m_fNearestFriendly == float.MAX
			|| candidate.m_fNearestFriendly + 0.001 >= allyThreshold;
	}

	protected bool TrySelectBoundedStructuredCandidate(
		VDEP_StructuredSpawnSelectionContext context,
		float allyThreshold,
		int spacingPass,
		int enemyStep,
		int requiredRegionPriority,
		string requiredRegionKey,
		VDEP_ETeamSpawnSelectionRoute route,
		bool fallbackOnly,
		int requiredFriendlyCount)
	{
		foreach (VDEP_StructuredSpawnCandidate candidate :
			context.m_aCandidates)
		{
			if (!IsStructuredCandidateInitiallyEligible(
				candidate,
				enemyStep,
				allyThreshold,
				requiredRegionPriority,
				requiredRegionKey,
				fallbackOnly,
				requiredFriendlyCount))
			{
				continue;
			}
			if (candidate.m_ePhysicalState
				== VDEP_EStructuredCandidatePhysicalState.UNTESTED
				&& context.m_Result.m_Diagnostics.m_iPhysicalValidationCount
					>= context.m_iPhysicalValidationLimit)
			{
				continue;
			}
			if (!ValidateBoundedStructuredCandidate(context, candidate))
				continue;
			if (!ResolvedStructuredCandidateIsEligible(
				context,
				candidate,
				enemyStep,
				allyThreshold,
				requiredRegionPriority,
				requiredRegionKey))
			{
				continue;
			}

			CommitBoundedStructuredCandidate(
				context,
				candidate,
				spacingPass,
				enemyStep,
				route,
				fallbackOnly
			);
			return true;
		}
		return false;
	}

	protected bool ValidateBoundedStructuredCandidate(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_StructuredSpawnCandidate candidate)
	{
		if (candidate.m_ePhysicalState
			== VDEP_EStructuredCandidatePhysicalState.PASSED)
		{
			return true;
		}
		if (candidate.m_ePhysicalState
			== VDEP_EStructuredCandidatePhysicalState.FAILED)
		{
			return false;
		}

		if (context.m_Result.m_Diagnostics.m_iPhysicalValidationCount
			>= context.m_iPhysicalValidationLimit
			|| (context.m_AttemptBudget
				&& !context.m_AttemptBudget.TryConsumePhysicalValidation()))
		{
			return false;
		}
		context.m_Result.m_Diagnostics.m_iPhysicalValidationCount++;
		int validationStartedAtTick = System.GetTickCount();
		vector resolved;
		VDEP_EGroundValidationFailure groundFailure;
		VDEP_SpawnSurface surface = context.m_ExactSurface;
		if (!surface && candidate.m_Region)
			surface = candidate.m_Region.m_Surface;
		bool physicallyValid;
		if (context.m_bSurfaceGeometryOnly)
			physicallyValid = m_GroundValidator.ValidateSurfaceGeometry(context.m_World,
				candidate.m_vPosition, context.m_Request.m_ActorProfile, surface, resolved, groundFailure);
		else
			physicallyValid = m_GroundValidator.ValidateForActor(context.m_World,
				candidate.m_vPosition, context.m_Request.m_ActorProfile,
				context.m_Request.m_SubjectEntity, resolved, groundFailure, surface);
		context.m_Result.m_Diagnostics.m_fPhysicalValidationTimeMs +=
			System.GetTickCount() - validationStartedAtTick;
		if (context.m_bUseOpeningGroundHints && !surface && candidate.m_Region && candidate.m_Region.m_Region
			&& (physicallyValid || m_GroundValidator.IsFixedGroundFailure(groundFailure)))
			candidate.m_Region.m_Region.RecordOpeningGround(candidate.m_vPosition, physicallyValid);
		if (!physicallyValid)
		{
			candidate.m_ePhysicalState =
				VDEP_EStructuredCandidatePhysicalState.FAILED;
			context.m_Result.m_Diagnostics.m_iGroundRejected++;
			context.m_Result.m_sDetail = "ground_" + typename.EnumToString(VDEP_EGroundValidationFailure, groundFailure);
			return false;
		}

		candidate.m_vResolvedPosition = resolved;
		candidate.m_ePhysicalState =
			VDEP_EStructuredCandidatePhysicalState.PASSED;
		return true;
	}

	protected bool ResolvedStructuredCandidateIsEligible(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_StructuredSpawnCandidate candidate,
		int enemyStep,
		float allyThreshold,
		int requiredRegionPriority,
		string requiredRegionKey)
	{
		vector resolved = candidate.m_vResolvedPosition;
		VDEP_PlayArea area = context.m_AreaQuery.m_Area;
		if (!area.Contains(resolved)
			|| area.DistanceToEdge(resolved) + 0.001
				< context.m_fBoundaryClearance)
		{
			context.m_Result.m_Diagnostics.m_iContainmentRejected++;
			return false;
		}
		if (context.m_AreaQuery.IsPositionExcluded(resolved))
		{
			context.m_Result.m_Diagnostics.m_iExclusionRejected++;
			return false;
		}
		VDEP_EffectiveSpawnRegionQuery resolvedRegion =
			FindHighestStructuredRegionAtPosition(
				context.m_AreaQuery,
				resolved,
				context
			);
		if ((context.m_AreaQuery.m_bTeamSpawnAreaApplied && !resolvedRegion)
			|| !ClearsOwnFloorRegion(context, resolvedRegion, resolved))
		{
			context.m_Result.m_Diagnostics.m_iContainmentRejected++;
			return false;
		}
		if (!PassesSoundMapFilters(context, resolvedRegion, resolved))
		{
			context.m_Result.m_Diagnostics.m_iContainmentRejected++;
			return false;
		}
		if (!CanContainStructuredBatch(context, resolvedRegion, resolved))
		{
			context.m_Result.m_Diagnostics.m_iContainmentRejected++;
			return false;
		}
		if (requiredRegionPriority >= 0
			&& (!resolvedRegion
				|| resolvedRegion.m_iPriority != requiredRegionPriority))
		{
			context.m_Result.m_Diagnostics.m_iContainmentRejected++;
			return false;
		}
		if (!requiredRegionKey.IsEmpty()
			&& (!resolvedRegion
				|| resolvedRegion.m_sRegionKey != requiredRegionKey))
		{
			context.m_Result.m_Diagnostics.m_iContainmentRejected++;
			return false;
		}

		float nearestEnemy;
		float nearestFriendly;
		if (!EvaluateStructuredHardFloors(
			context,
			resolved,
			nearestEnemy,
			nearestFriendly))
		{
			return false;
		}
		candidate.m_fNearestEnemy = nearestEnemy;
		candidate.m_fNearestFriendly = nearestFriendly;
		candidate.m_Region = resolvedRegion;
		if (nearestEnemy != float.MAX && nearestEnemy + 0.001
			< GetStructuredEnemyThreshold(resolvedRegion, enemyStep))
		{
			return false;
		}
		if (nearestFriendly != float.MAX
			&& nearestFriendly + 0.001 < allyThreshold)
		{
			context.m_Result.m_Diagnostics.m_iFriendlySpacingRejected++;
			return false;
		}
		return true;
	}

	protected void CommitBoundedStructuredCandidate(
		VDEP_StructuredSpawnSelectionContext context,
		VDEP_StructuredSpawnCandidate candidate,
		int spacingPass,
		int enemyStep,
		VDEP_ETeamSpawnSelectionRoute route,
		bool fallbackOnly)
	{
		VDEP_SpawnResult result = context.m_Result;
		result.m_vPosition = candidate.m_vResolvedPosition;
		result.m_fAchievedEnemyDistance = candidate.m_fNearestEnemy;
		if (candidate.m_fNearestEnemy == float.MAX)
			result.m_fAchievedEnemyDistance = -1;
		float measuredNearestFriendly = MeasureStructuredNearestFriendly(
			context,
			candidate.m_vResolvedPosition
		);
		result.m_fAchievedFriendlyDistance = measuredNearestFriendly;
		if (measuredNearestFriendly == float.MAX)
			result.m_fAchievedFriendlyDistance = -1;
		result.m_eAllySeparation = GetSpacingResolution(spacingPass);
		result.m_eTeamSpawnSelectionRoute = route;
		if (candidate.m_Region)
		{
			ApplySelectedRegionMetadata(
				candidate.m_Region,
				GetCappedStructuredEnemyScore(candidate),
				result
			);
		}

		result.m_ePositionSource = VDEP_ESpawnPositionSource.GENERATED;
		if (fallbackOnly)
		{
			result.m_ePositionSource =
				VDEP_ESpawnPositionSource.CONFIGURED_FALLBACK;
		}

		if (enemyStep == 0)
			result.m_eEnemySafety = VDEP_EEnemySafetyTier.PREFERRED;
		else if (enemyStep <= m_iRelaxationSteps)
			result.m_eEnemySafety = VDEP_EEnemySafetyTier.RELAXED;
		else
			result.m_eEnemySafety = VDEP_EEnemySafetyTier.BEST_AVAILABLE;

		result.m_eFailure = VDEP_ESpawnFailure.NONE;
		result.m_eFailureDisposition =
			VDEP_ESpawnFailureDisposition.NONE;
		result.m_sDetail = "resolved_bounded_candidates";
		if (route == VDEP_ETeamSpawnSelectionRoute.PRIORITY_SAFE)
			result.m_sDetail = "priority_safe_region";
	}

	protected float MeasureStructuredNearestFriendly(
		VDEP_StructuredSpawnSelectionContext context,
		vector position)
	{
		float nearestSq = float.MAX;
		foreach (VDEP_SpawnParticipant friendly :
			context.m_Participants.m_aFriendlies)
		{
			if (!friendly || (context.m_Request.m_SubjectEntity
				&& friendly.m_Entity == context.m_Request.m_SubjectEntity))
			{
				continue;
			}
			nearestSq = Math.Min(
				nearestSq,
				vector.DistanceSqXZ(position, friendly.m_vPosition)
			);
		}
		foreach (VDEP_SpawnAnchor anchor : context.m_aAnchors)
		{
			if (!anchor
				|| !IsAnchorFriendlyToRequest(anchor, context.m_Request)
				|| !anchor.m_Entity || anchor.m_Entity.IsDeleted()
				|| anchor.m_Entity == context.m_Request.m_SubjectEntity)
			{
				continue;
			}
			nearestSq = Math.Min(
				nearestSq,
				vector.DistanceSqXZ(position, anchor.m_Entity.GetOrigin())
			);
		}
		if (nearestSq == float.MAX)
			return float.MAX;
		return Math.Sqrt(nearestSq);
	}

	protected bool IsAnchorFriendlyToRequest(
		VDEP_SpawnAnchor anchor,
		VDEP_SpawnRequest request)
	{
		return anchor && request && !request.IsTeamless()
			&& anchor.m_eAffiliation == VDEP_ESpawnAffiliation.NAMED_TEAM
			&& request.m_eAffiliation == VDEP_ESpawnAffiliation.NAMED_TEAM
			&& anchor.m_sTeamKey == request.m_sTeamKey;
	}

	protected VDEP_EAllySeparationTier GetSpacingResolution(int pass)
	{
		if (pass == 0)
			return VDEP_EAllySeparationTier.PREFERRED;
		if (pass == 1)
			return VDEP_EAllySeparationTier.RELAXED;
		return VDEP_EAllySeparationTier.COLLISION_ONLY;
	}

	protected void PopulateStructuredResultMetadata(
		VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot participants,
		VDEP_EffectiveSpawnAreaQuery areaQuery,
		array<ref VDEP_SpawnAnchor> anchors,
		VDEP_SpawnResult result)
	{
		result.m_sArenaKey = request.m_sArenaKey;
		result.m_iSessionId = request.m_iSessionId;
		result.m_eAffiliation = request.m_eAffiliation;
		result.m_sTeamKey = request.m_sTeamKey;
		result.m_eTiming = request.m_eTiming;
		result.m_eDestinationPolicy = request.m_eDestinationPolicy;
		result.m_Diagnostics.m_iEnemyCount = participants.m_aEnemies.Count();
		result.m_Diagnostics.m_iFriendlyCount = participants.m_aFriendlies.Count();
		result.m_Diagnostics.m_iOccupancyCount = participants.m_aOccupants.Count();
		result.m_Diagnostics.m_iAnchorCount = 0;
		if (anchors)
			result.m_Diagnostics.m_iAnchorCount = anchors.Count();
		result.m_eTeamSpawnAreaPolicy = areaQuery.m_ePolicy;
		result.m_eTeamSpawnAreaStatus = areaQuery.m_eStatus;
		result.m_eTeamSpawnCapacityBehavior =
			areaQuery.m_eCapacityBehavior;
		result.m_eTeamSpawnSelectionRoute =
			areaQuery.m_eSelectionRoute;
		result.m_bTeamSpawnAreaApplied =
			areaQuery.m_bTeamSpawnAreaApplied;
		result.m_bOverallCapacityFallbackApplied =
			areaQuery.m_bOverallCapacityFallbackApplied;
		result.m_iBindingRevision = areaQuery.m_iBindingRevision;
		result.m_iOverallAreaSerial = areaQuery.m_iOverallAreaSerial;
		result.m_iTeamSpawnAreaSerial =
			areaQuery.m_iTeamSpawnAreaSerial;
		result.m_sTeamSpawnRegionKey =
			areaQuery.m_sSelectedRegionKey;
		result.m_iTeamSpawnRegionPriority =
			areaQuery.m_iSelectedRegionPriority;
		result.m_fTeamSpawnRegionSafetyScore =
			areaQuery.m_fSelectedRegionSafetyScore;
		result.m_iExcludedAreaCount = areaQuery.m_aExcludedAreas.Count();
	}

	protected bool CompleteStructuredSuccess(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		bool logSuccess = true)
	{
		result.m_eFailure = VDEP_ESpawnFailure.NONE;
		result.m_eFailureDisposition =
			VDEP_ESpawnFailureDisposition.NONE;
		if (logSuccess)
			LogStructuredResult(request, result);
		return true;
	}

	protected void LogStructuredResult(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result)
	{
		if (!m_bLogQueries || !request || !result)
			return;

		string checkpoint = string.Format(
			"VDEP_SPAWN event=attempt requestId=%1 requestKey=%2 pacing=%3 arena=%4 session=%5 affiliation=%6 team=%7 timing=%8",
			request.m_iRequestId,
			request.m_sRequestKey,
			typename.EnumToString(VDEP_ESpawnPacing, request.m_ePacing),
			request.m_sArenaKey,
			request.m_iSessionId,
			typename.EnumToString(
				VDEP_ESpawnAffiliation,
				request.m_eAffiliation
			),
			request.m_sTeamKey,
			typename.EnumToString(VDEP_ESpawnTiming, request.m_eTiming)
		);
		checkpoint += string.Format(
			" teamSpawnAreaApplied=%1 route=%2 region=%3 regionPriority=%4 regionSafety=%5 exclusions=%6 enemies=%7 friendlies=%8 anchors=%9",
			result.m_bTeamSpawnAreaApplied,
			typename.EnumToString(VDEP_ETeamSpawnSelectionRoute, result.m_eTeamSpawnSelectionRoute),
			result.m_sTeamSpawnRegionKey,
			result.m_iTeamSpawnRegionPriority,
			result.m_fTeamSpawnRegionSafetyScore,
			result.m_iExcludedAreaCount,
			result.m_Diagnostics.m_iEnemyCount,
			result.m_Diagnostics.m_iFriendlyCount,
			result.m_Diagnostics.m_iAnchorCount
		);
		checkpoint += string.Format(
			" enemySafety=%1 allySeparation=%2 positionSource=%3 failure=%4 position=%5 detail=%6",
			typename.EnumToString(VDEP_EEnemySafetyTier, result.m_eEnemySafety),
			typename.EnumToString(VDEP_EAllySeparationTier, result.m_eAllySeparation),
			typename.EnumToString(VDEP_ESpawnPositionSource, result.m_ePositionSource),
			typename.EnumToString(VDEP_ESpawnFailure, result.m_eFailure),
			result.m_vPosition,
			result.m_sDetail
		);
		Print(checkpoint, LogLevel.DEBUG);
	}

	VDEP_ESoundMapCoverage CheckSoundMapCoverage(BaseWorld world, VDEP_PlayArea area,
		float minimumForest, float minimumCity, array<ref VDEP_PlayArea> exclusions, bool matchAny = false)
	{
		return VDEP_SoundMap.FindSpawnablePoint(world, area, minimumForest,
			minimumCity, m_GroundValidator, exclusions, matchAny);
	}

	// True when the actor's ground check fails on terrain, water or a static
	// object, which will not clear by itself.
	bool HasFixedGroundFailure(notnull BaseWorld world, vector position,
		VDEP_SpawnActorProfile actorProfile, out VDEP_EGroundValidationFailure failure)
	{
		vector resolved;
		return m_GroundValidator
			&& !m_GroundValidator.ValidateForActor(world, position, actorProfile, null, resolved, failure)
			&& m_GroundValidator.IsFixedGroundFailure(failure);
	}

	bool IsPositionStillClearForActor(
		vector position,
		VDEP_SpawnActorProfile actorProfile,
		IEntity relocationSubject)
	{
		if (!m_GroundValidator)
			return true;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return true;
		return m_GroundValidator.IsStillClearForActor(
			world,
			position,
			actorProfile,
			relocationSubject
		);
	}

	// True when the position is inside the configured area as it stands now.
	// Start a fresh query so provider-backed areas do not reuse a snapshot from
	// an earlier placement or arena.
	bool IsPositionInArea(vector position)
	{
		if (!m_PlayArea)
			return true;

		m_PlayArea.BeginQuery();
		return m_PlayArea.Contains(position);
	}

	VDEP_PlayArea GetPlayArea()
	{
		return m_PlayArea;
	}

	VDEP_GroundValidator GetGroundValidatorForTests()
	{
		return m_GroundValidator;
	}

	bool IsReady()
	{
		return m_bAuthority && m_PlayArea && m_PlayArea.IsValid()
			&& m_GroundValidator != null
			&& m_iStructuredPhysicalValidationLimit > 0;
	}

	// Structured service requests may supply an arena-owned overall area.
	// They need the authoritative solver and ground validator, but they do not
	// require the component's default play area to be publicly queryable (for
	// example while a scenario deliberately suppresses its combat zone during
	// geographic warm-up).
	bool IsStructuredServiceReady()
	{
		return m_bAuthority && m_GroundValidator != null
			&& m_iStructuredPhysicalValidationLimit > 0;
	}
}
