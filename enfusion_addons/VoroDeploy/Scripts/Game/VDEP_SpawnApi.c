// Structured contracts shared by VoroDeploy's geometry and queue services,
// and scenario adapters.  Requests deliberately carry callbacks rather than a
// frozen participant list: every attempt must observe current world state, and
// a resolved position may leave VoroDeploy only through the synchronous
// materializer call made by the service.

enum VDEP_ETeamSpawnAreaPolicy
{
	DISABLED = 0,
	USE_WHEN_BOUND = 1,
	REQUIRE_BINDING = 2
}

// Affiliation is explicit so a free-for-all participant is never inferred from
// an empty key or represented by a synthetic shared team.
enum VDEP_ESpawnAffiliation
{
	NAMED_TEAM = 0,
	TEAMLESS = 1
}

// Round-start routing is explicit request intent. The scenario still owns its
// round lifecycle; VoroDeploy only uses this value to choose eligible authored
// regions for this placement.
enum VDEP_ESpawnTiming
{
	STANDARD = 0,
	ROUND_START = 1
}

// Ordinary requests let VoroDeploy choose between authored pads and generated
// positions. The exact-pad constraint is reserved for callers that require one
// particular physical transform and intentionally forbid zone fallback.
enum VDEP_ESpawnDestinationPolicy
{
	AUTOMATIC = 0,
	EXACT_PAD = 1
}

// Shared authoring usage for zones and pads. Each affiliation may designate
// one of each for round start. Reusable destinations remain eligible later;
// start-only destinations are excluded from standard placement.
enum VDEP_ERoundStartRegionUsage
{
	STANDARD = 0,
	ROUND_START_AND_STANDARD = 1,
	ROUND_START_ONLY = 2
}

// Who a team spawn region takes. A region closed to a character is neither a
// destination nor fallback landing space for it, whichever team it belongs to.
enum VDEP_ERegionSpawners
{
	BOTS_AND_PLAYERS = 0,
	PLAYERS_ONLY = 1,
	BOTS_ONLY = 2
}

// Per-binding response when the selected team spawn area currently has no room.
// Configuration/terrain failures never use this escape hatch.
enum VDEP_ETeamSpawnCapacityBehavior
{
	WAIT_FOR_CAPACITY = 0,
	FALLBACK_TO_OVERALL_RANDOM = 1
}

// Scope of an authored no-spawn polygon. General-random blocking is ignored by
// explicitly routed zones, but applies to unbound overall placement and to an
// explicit capacity fallback to overall random.
enum VDEP_ENoSpawnAreaMode
{
	DISABLED = 0,
	BLOCK_GENERAL_RANDOM = 1,
	BLOCK_ALL_SPAWNS = 2
}

enum VDEP_ETeamSpawnAreaStatus
{
	OVERALL_ONLY = 0,
	BOUND = 1,
	UNBOUND_RANDOM = 2,
	INVALID = 3,
	CAPACITY_FALLBACK_OVERALL = 4
}

// How a bound request chose the area used for its final geometry pass. Region
// priority ranks authored destinations; request scheduling has no priority tier.
enum VDEP_ETeamSpawnSelectionRoute
{
	OVERALL = 0,
	PRIORITY_SAFE = 1,
	SAFEST_REGION_RELAXED = 2,
	ALL_REGIONS_RELAXED = 3,
	CAPACITY_FALLBACK_OVERALL = 4
}

// Pacing decides whether selection/materialization may share a frame with
// adjacent requests.
enum VDEP_ESpawnPacing
{
	STANDARD = 0,
	FRAME_PACED = 1,
	// Select and commit together. Additional requests may use the remaining frame budget.
	FRAME_BUDGETED = 2
}

enum VDEP_ESpawnFailure
{
	NONE = 0,
	NOT_AUTHORITY,
	SERVICE_NOT_READY,
	INVALID_REQUEST,
	DUPLICATE_REQUEST,
	REQUEST_NOT_FOUND,
	REQUEST_IDENTITY_MISMATCH,
	SESSION_INACTIVE,
	PARTICIPANT_PROVIDER_FAILED,
	TEAM_SPAWN_AREA_MISSING,
	TEAM_SPAWN_AREA_INVALID,
	EFFECTIVE_AREA_INVALID,
	NO_PLAYABLE_INTERIOR,
	NO_VALID_POSITION,
	CAPACITY_EXHAUSTED,
	MATERIALIZER_FATAL,
	MATERIALIZER_CONTRACT_FAILED,
	CANCELLED,
	PAD_ROUTE_UNAVAILABLE,
	REQUIRED_PAD_INVALID,
	BATCH_TRANSACTION_FAILED,
	REENTRANT_MUTATION,
	// Computation stopped before selection could establish a spatial verdict.
	SEARCH_BUDGET_EXHAUSTED
}

enum VDEP_ESpawnMaterializeOutcome
{
	COMMITTED = 0,
	RETRY = 1,
	CANCELLED = 2,
	FATAL = 3
}

enum VDEP_ESpawnParticipantOutcome
{
	READY = 0,
	RETRY = 1,
	CANCELLED = 2,
	FATAL = 3
}

enum VDEP_ESpawnRequestState
{
	QUEUED = 0,
	DEFERRED = 1,
	COMMITTED = 2,
	CANCELLED = 3,
	FAILED = 4
}

enum VDEP_EAllySeparationTier
{
	PREFERRED = 0,
	RELAXED = 1,
	COLLISION_ONLY = 2
}

// Enemy safety and position provenance are independent. A configured fallback
// can still require relaxed enemy safety, while a generated position can
// satisfy the full preference.
enum VDEP_EEnemySafetyTier
{
	NONE = 0,
	PREFERRED = 1,
	RELAXED = 2,
	BEST_AVAILABLE = 3
}

enum VDEP_ESpawnPositionSource
{
	NONE = 0,
	GENERATED = 1,
	AUTHORED_PAD = 2,
	CONFIGURED_FALLBACK = 3
}

enum VDEP_ESpawnFailureDisposition
{
	NONE = 0,
	RETRYABLE = 1,
	TERMINAL = 2,
	CANCELLED = 3
}

// Physical suitability excludes temporary occupants. An unfinished search is inconclusive.
enum VDEP_ESpawnAreaAvailability
{
	UNKNOWN = 0,
	USABLE,
	UNUSABLE
}

enum VDEP_EGroundValidationFailure
{
	NONE = 0,
	TERRAIN,
	WATER,
	SURFACE,
	SLOPE,
	NAVMESH,
	BODY_CLEARANCE
}

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_SpawnActorProfile
{
	[Attribute("0.5", UIWidgets.EditBox, "Horizontal actor-cylinder radius in metres.", "0.1 5 0.05", category: "VoroDeploy/Spawn Profile")]
	float m_fRadius;

	[Attribute("2", UIWidgets.EditBox, "Actor-cylinder height in metres.", "0.5 5 0.1", category: "VoroDeploy/Spawn Profile")]
	float m_fHeight;

	[Attribute("0.25", UIWidgets.EditBox, "Additional clearance kept inside the effective spawn-area boundary.", "0 5 0.05", category: "VoroDeploy/Spawn Profile")]
	float m_fBoundaryTolerance;

	[Attribute("0.25", UIWidgets.EditBox, "Additional horizontal tolerance between actor cylinders.", "0 5 0.05", category: "VoroDeploy/Spawn Profile")]
	float m_fSeparationTolerance;

	[Attribute("0", UIWidgets.CheckBox, "Require the resolved point to be on navmesh.", category: "VoroDeploy/Spawn Profile")]
	bool m_bRequireNavmesh;

	// Exact airborne pads retain their authored altitude and validate free space.
	bool m_bAirborne;
	bool m_bWaterborne;
	// Exact ground pads may stand under a roof or net, or on an object such as a deck.
	bool m_bCovered;

	static VDEP_SpawnActorProfile Create(
		float radius,
		float height,
		float boundaryTolerance,
		float separationTolerance,
		bool requireNavmesh)
	{
		VDEP_SpawnActorProfile profile = new VDEP_SpawnActorProfile();
		profile.m_fRadius = Math.Max(radius, 0.1);
		profile.m_fHeight = Math.Max(height, 0.5);
		profile.m_fBoundaryTolerance = Math.Max(boundaryTolerance, 0);
		profile.m_fSeparationTolerance = Math.Max(separationTolerance, 0);
		profile.m_bRequireNavmesh = requireNavmesh;
		return profile;
	}

	VDEP_SpawnActorProfile CreateCopy()
	{
		VDEP_SpawnActorProfile copy = Create(
			m_fRadius,
			m_fHeight,
			m_fBoundaryTolerance,
			m_fSeparationTolerance,
			m_bRequireNavmesh
		);
		copy.m_bAirborne = m_bAirborne;
		copy.m_bWaterborne = m_bWaterborne;
		copy.m_bCovered = m_bCovered;
		return copy;
	}

	bool IsValid()
	{
		return m_fRadius > 0
			&& m_fHeight > 0
			&& !(m_bAirborne && m_bWaterborne)
			&& m_fBoundaryTolerance >= 0
			&& m_fSeparationTolerance >= 0;
	}

	float GetBoundaryClearance()
	{
		return m_fRadius + m_fBoundaryTolerance;
	}
}

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_AllySeparationPolicy
{
	[Attribute("18", UIWidgets.EditBox, "Preferred horizontal distance to the nearest ally in metres.", "0 1000 0.1", category: "VoroDeploy/Ally Separation")]
	float m_fPreferredDistance;

	[Attribute("10.8", UIWidgets.EditBox, "Relaxed horizontal distance tried before the hard actor-collision floor.", "0 1000 0.1", category: "VoroDeploy/Ally Separation")]
	float m_fRelaxedDistance;

	static VDEP_AllySeparationPolicy Create(
		float preferredDistance,
		float relaxedDistance)
	{
		VDEP_AllySeparationPolicy policy =
			new VDEP_AllySeparationPolicy();
		policy.m_fPreferredDistance = Math.Max(preferredDistance, 0);
		policy.m_fRelaxedDistance = Math.Clamp(
			relaxedDistance,
			0,
			policy.m_fPreferredDistance
		);
		return policy;
	}

	static VDEP_AllySeparationPolicy Standard()
	{
		return Create(18, 10.8);
	}

	VDEP_AllySeparationPolicy CreateCopy()
	{
		return Create(m_fPreferredDistance, m_fRelaxedDistance);
	}

	bool IsValid()
	{
		return m_fPreferredDistance >= 0
			&& m_fRelaxedDistance >= 0
			&& m_fRelaxedDistance <= m_fPreferredDistance;
	}
}

class VDEP_SpawnParticipant
{
	IEntity m_Entity;
	vector m_vPosition;
	float m_fRadius = 0.5;
	float m_fSeparationTolerance = 0.25;
	string m_sTeamKey;

	void VDEP_SpawnParticipant(
		IEntity entity = null,
		vector position = vector.Zero,
		float radius = 0.5,
		float separationTolerance = 0.25,
		string teamKey = "")
	{
		m_Entity = entity;
		m_vPosition = position;
		m_fRadius = Math.Max(radius, 0.1);
		m_fSeparationTolerance = Math.Max(separationTolerance, 0);
		m_sTeamKey = teamKey;
	}
}

class VDEP_SpawnParticipantSnapshot
{
	ref array<ref VDEP_SpawnParticipant> m_aEnemies = {};
	ref array<ref VDEP_SpawnParticipant> m_aFriendlies = {};
	// Physical occupants that cannot be classified as either team still enforce
	// the hard actor-cylinder floor.
	ref array<ref VDEP_SpawnParticipant> m_aOccupants = {};

	// A teamless actor has no allies. Normalize at the library boundary so a
	// scenario adapter cannot accidentally make free-for-all participants repel
	// one another only at the weaker occupant floor.
	void NormalizeForRequest(VDEP_SpawnRequest request)
	{
		if (!request || !request.IsTeamless())
			return;

		foreach (VDEP_SpawnParticipant friendly : m_aFriendlies)
		{
			if (friendly && !m_aEnemies.Contains(friendly))
				m_aEnemies.Insert(friendly);
		}
		foreach (VDEP_SpawnParticipant occupant : m_aOccupants)
		{
			if (occupant && !m_aEnemies.Contains(occupant))
				m_aEnemies.Insert(occupant);
		}
		m_aFriendlies.Clear();
		m_aOccupants.Clear();
	}
}

class VDEP_SpawnScenarioContext
{
}

class VDEP_SpawnParticipantProvider
{
	VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = null;
		return VDEP_ESpawnParticipantOutcome.FATAL;
	}
}

// A destination-specific layout supplies candidates; the service still owns
// admission, final validation, committed anchors, rollback and retries.
class VDEP_SpawnPlacementProvider
{
	// Return one candidate per admitted member, in query order. A shorter
	// prefix leaves the remainder queued. Planning must not create entities.
	void Plan(array<ref VDEP_SpawnPlacementQuery> queries, out array<ref VDEP_SpawnResult> results)
	{
		results = {};
	}

	// An empty prefix can carry a reason for retrying. Existing providers
	// that only implement Plan retain the capacity retry.
	VDEP_ESpawnFailure PlanWithFailure(array<ref VDEP_SpawnPlacementQuery> queries,
		out array<ref VDEP_SpawnResult> results, out string detail)
	{
		Plan(queries, results);
		detail = "";
		if (results && !results.IsEmpty()) return VDEP_ESpawnFailure.NONE;
		detail = "placement_area_full";
		return VDEP_ESpawnFailure.CAPACITY_EXHAUSTED;
	}
}

class VDEP_SpawnPlacementQuery
{
	ref VDEP_SpawnRequest m_Request;
	ref VDEP_EffectiveSpawnAreaQuery m_Area;
	ref VDEP_SpawnParticipantSnapshot m_Participants;
	ref array<ref VDEP_SpawnAnchor> m_Anchors = {};
	VDEP_SpawnGeometryComponent m_Geometry;

	bool Resolve(vector position, vector facing, out VDEP_SpawnResult result)
	{
		return m_Geometry.ResolveExactSpawnPositionNow(m_Request, m_Participants,
			m_Area, m_Anchors, position, VDEP_ESpawnPositionSource.GENERATED, "", facing, result);
	}
}

class VDEP_SpawnMaterializer
{
	VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		return VDEP_ESpawnMaterializeOutcome.FATAL;
	}

	// Batch materialization is opt-in because VoroDeploy must be able to undo
	// every earlier member if any later member fails. A materializer that opts in
	// must restore its request to the pre-Materialize state synchronously.
	bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		return false;
	}

	bool Rollback(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		IEntity committedEntity)
	{
		return false;
	}
}

class VDEP_SpawnRequestObserver
{
	void OnSpawnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
	}
}

class VDEP_SpawnRequest
{
	// Assigned and advanced only on the service-owned submission copy.
	int m_iRequestId;
	int m_iSelectionAttempt;
	// Geometry advances only on the service-owned copy, by samples actually
	// attempted. A soft-budget cutoff must not permanently skip lattice seats.
	int m_iStripSampleCursor;

	// Stable caller identity within one arena session. It is also the key used
	// for explicit replacement of an already-pending request.
	string m_sRequestKey;
	string m_sArenaKey;
	int m_iSessionId;
	string m_sPhaseLabel;
	VDEP_ESpawnAffiliation m_eAffiliation =
		VDEP_ESpawnAffiliation.NAMED_TEAM;
	string m_sTeamKey;
	// Generic scheduling fairness only. Character queue identity comes from the
	// explicit affiliation and team key; all teamless characters share one queue.
	string m_sFairnessKey;
	VDEP_ESpawnTiming m_eTiming = VDEP_ESpawnTiming.STANDARD;
	VDEP_ESpawnDestinationPolicy m_eDestinationPolicy =
		VDEP_ESpawnDestinationPolicy.AUTOMATIC;
	// Used only by EXACT_PAD. Automatic requests never carry a pad key.
	string m_sRequiredPadKey;
	VDEP_ESpawnPacing m_ePacing = VDEP_ESpawnPacing.STANDARD;
	// Named-team requests batch by default when their arena enables batching.
	// Consumers use the compatibility key to separate materially different
	// materialization intent (for example player bodies from future vehicles).
	// Character requests, whether human- or AI-controlled, set this runtime
	// identity explicitly. The legacy field name means "character queue work";
	// it is not an authored setting or inferred from a generic request key.
	bool m_bPlayerSpawnRequest;
	// AI-controlled character. A team spawn region's Allowed Spawns decides
	// whether it takes such a request or a player's, and human and
	// AI-controlled requests never share a batch. The
	// adapter that knows who will possess the body sets this; the default is
	// a human.
	bool m_bAIControlled;
	// Character sound-map minimums outside team regions; 0 turns one off.
	float m_fOverallMinimumForest;
	float m_fOverallMinimumCity;
	bool m_bAllowBatching = true;
	string m_sBatchCompatibilityKey = "player";
	// Negative uses the arena policy. Zero still batches compatible requests
	// already in the queue, but never waits for future peers to arrive.
	int m_iMaximumEligibleQueueTimeOverrideMs = -1;
	int m_iMaximumPhysicalValidations = 6;
	ref VDEP_SpawnActorProfile m_ActorProfile;
	ref VDEP_AllySeparationPolicy m_AllySeparation;
	IEntity m_SubjectEntity;
	ref VDEP_SpawnParticipantProvider m_ParticipantProvider;
	ref VDEP_SpawnPlacementProvider m_PlacementProvider;
	ref VDEP_SpawnMaterializer m_Materializer;
	ref VDEP_SpawnRequestObserver m_Observer;
	ref VDEP_SpawnScenarioContext m_Context;

	static VDEP_SpawnRequest Create(
		string requestKey,
		string arenaKey,
		int sessionId,
		string teamKey,
		VDEP_SpawnActorProfile actorProfile,
		VDEP_SpawnParticipantProvider participantProvider,
		VDEP_SpawnMaterializer materializer,
		VDEP_SpawnRequestObserver observer = null)
	{
		return CreateForAffiliation(
			requestKey,
			arenaKey,
			sessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			teamKey,
			actorProfile,
			participantProvider,
			materializer,
			observer
		);
	}

	static VDEP_SpawnRequest CreateTeamless(
		string requestKey,
		string arenaKey,
		int sessionId,
		VDEP_SpawnActorProfile actorProfile,
		VDEP_SpawnParticipantProvider participantProvider,
		VDEP_SpawnMaterializer materializer,
		VDEP_SpawnRequestObserver observer = null)
	{
		return CreateForAffiliation(
			requestKey,
			arenaKey,
			sessionId,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			actorProfile,
			participantProvider,
			materializer,
			observer
		);
	}

	protected static VDEP_SpawnRequest CreateForAffiliation(
		string requestKey,
		string arenaKey,
		int sessionId,
		VDEP_ESpawnAffiliation affiliation,
		string teamKey,
		VDEP_SpawnActorProfile actorProfile,
		VDEP_SpawnParticipantProvider participantProvider,
		VDEP_SpawnMaterializer materializer,
		VDEP_SpawnRequestObserver observer)
	{
		VDEP_SpawnRequest request = new VDEP_SpawnRequest();
		request.m_sRequestKey = requestKey;
		request.m_sArenaKey = arenaKey;
		request.m_iSessionId = sessionId;
		request.m_eAffiliation = affiliation;
		request.m_sTeamKey = teamKey;
		request.m_sFairnessKey = request.GetDefaultFairnessKey();
		request.m_ActorProfile = actorProfile;
		request.m_AllySeparation = VDEP_AllySeparationPolicy.Standard();
		request.m_ParticipantProvider = participantProvider;
		request.m_Materializer = materializer;
		request.m_Observer = observer;
		return request;
	}

	bool IsValid()
	{
		// Cover is only meaningful at an authored height.
		if (m_ActorProfile && m_ActorProfile.m_bCovered && !UsesExactPadConstraint())
			return false;
		return !m_sRequestKey.IsEmpty()
			&& !m_sArenaKey.IsEmpty()
			&& m_iSessionId > 0
			&& HasValidAffiliation()
			&& HasValidTiming()
			&& HasValidDestinationPolicy()
			&& m_ActorProfile
			&& m_ActorProfile.IsValid()
			&& (!(m_ActorProfile.m_bAirborne || m_ActorProfile.m_bWaterborne)
				|| ((UsesExactPadConstraint() || m_PlacementProvider) && !m_ActorProfile.m_bRequireNavmesh))
			&& m_AllySeparation
			&& m_AllySeparation.IsValid()
			&& m_iMaximumEligibleQueueTimeOverrideMs >= -1
			&& m_iMaximumPhysicalValidations > 0
			&& m_ParticipantProvider
			&& m_Materializer;
	}

	bool IsTeamless()
	{
		return m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS;
	}

	bool IsRoundStart()
	{
		return m_eTiming == VDEP_ESpawnTiming.ROUND_START;
	}

	bool HasValidTiming()
	{
		return m_eTiming == VDEP_ESpawnTiming.STANDARD
			|| m_eTiming == VDEP_ESpawnTiming.ROUND_START;
	}

	bool HasValidDestinationPolicy()
	{
		if (m_eDestinationPolicy == VDEP_ESpawnDestinationPolicy.AUTOMATIC)
			return m_sRequiredPadKey.IsEmpty();
		return m_eDestinationPolicy == VDEP_ESpawnDestinationPolicy.EXACT_PAD
			&& !m_sRequiredPadKey.IsEmpty();
	}

	bool UsesExactPadConstraint()
	{
		return m_eDestinationPolicy
			== VDEP_ESpawnDestinationPolicy.EXACT_PAD;
	}

	bool IsBatchCandidate()
	{
		return m_bAllowBatching
			&& !IsTeamless()
			&& !m_sBatchCompatibilityKey.IsEmpty()
			&& m_Materializer
			&& m_Materializer.SupportsBatchRollback(this);
	}

	bool HasValidAffiliation()
	{
		if (m_eAffiliation == VDEP_ESpawnAffiliation.NAMED_TEAM)
			return !m_sTeamKey.IsEmpty();
		if (m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS)
			return m_sTeamKey.IsEmpty();
		return false;
	}

	string GetDefaultFairnessKey()
	{
		if (IsTeamless())
			return m_sRequestKey;
		return m_sTeamKey;
	}

	bool HasSameIdentity(VDEP_SpawnRequest other)
	{
		return other
			&& m_sArenaKey == other.m_sArenaKey
			&& m_iSessionId == other.m_iSessionId
			&& m_sRequestKey == other.m_sRequestKey;
	}

	// The service exclusively operates on this copy. Arrays and policies
	// are detached so changing the caller's request after submission cannot
	// change a queued attempt. Callback/context/entity references are identities
	// and intentionally remain shared.
	VDEP_SpawnRequest CreateSubmissionCopy()
	{
		VDEP_SpawnRequest copy = new VDEP_SpawnRequest();
		copy.m_sRequestKey = m_sRequestKey;
		copy.m_sArenaKey = m_sArenaKey;
		copy.m_iSessionId = m_iSessionId;
		copy.m_sPhaseLabel = m_sPhaseLabel;
		copy.m_eAffiliation = m_eAffiliation;
		copy.m_sTeamKey = m_sTeamKey;
		copy.m_sFairnessKey = m_sFairnessKey;
		copy.m_eTiming = m_eTiming;
		copy.m_eDestinationPolicy = m_eDestinationPolicy;
		copy.m_sRequiredPadKey = m_sRequiredPadKey;
		if (copy.m_sFairnessKey.IsEmpty())
			copy.m_sFairnessKey = copy.GetDefaultFairnessKey();
		copy.m_ePacing = m_ePacing;
		copy.m_bPlayerSpawnRequest = m_bPlayerSpawnRequest;
		copy.m_bAIControlled = m_bAIControlled;
		copy.m_fOverallMinimumForest = m_fOverallMinimumForest;
		copy.m_fOverallMinimumCity = m_fOverallMinimumCity;
		copy.m_bAllowBatching = m_bAllowBatching;
		copy.m_sBatchCompatibilityKey = m_sBatchCompatibilityKey;
		copy.m_iMaximumEligibleQueueTimeOverrideMs =
			m_iMaximumEligibleQueueTimeOverrideMs;
		copy.m_iMaximumPhysicalValidations =
			m_iMaximumPhysicalValidations;
		if (m_ActorProfile)
			copy.m_ActorProfile = m_ActorProfile.CreateCopy();
		if (m_AllySeparation)
			copy.m_AllySeparation = m_AllySeparation.CreateCopy();
		copy.m_SubjectEntity = m_SubjectEntity;
		copy.m_ParticipantProvider = m_ParticipantProvider;
		copy.m_PlacementProvider = m_PlacementProvider;
		copy.m_Materializer = m_Materializer;
		copy.m_Observer = m_Observer;
		copy.m_Context = m_Context;
		return copy;
	}
}

class VDEP_SpawnDiagnostics
{
	int m_iEnemyCount;
	int m_iFriendlyCount;
	int m_iAnchorCount;
	int m_iOccupancyCount;
	int m_iContainmentRejected;
	int m_iExclusionRejected;
	int m_iGroundRejected;
	int m_iOccupancyRejected;
	int m_iFriendlySpacingRejected;
	int m_iFriendlyFloorRejected;
	int m_iOtherHardRejected;
	int m_iCandidateCount;
	int m_iGenerationAttemptCount;
	bool m_bCandidateBuildBudgetReached;
	int m_iPhysicalValidationCount;
	float m_fCandidateBuildTimeMs;
	float m_fPhysicalValidationTimeMs;
	float m_fAreaQueryTimeMs;
	float m_fParticipantCollectionTimeMs;
	float m_fAnchorBuildTimeMs;
	float m_fSolverTimeMs;
	float m_fPlacementTimeMs = -1;
	float m_fMaterializationTimeMs = -1;
	float m_fFinalValidationTimeMs = -1;
	int m_iSelectionFrame = -1;
	int m_iMaterializationFrame = -1;

	// Work is accumulated independently of which route ultimately wins.
	void Accumulate(VDEP_SpawnDiagnostics source)
	{
		if (!source || source == this)
			return;
		m_iEnemyCount = Math.Max(m_iEnemyCount, source.m_iEnemyCount);
		m_iFriendlyCount = Math.Max(m_iFriendlyCount, source.m_iFriendlyCount);
		m_iAnchorCount = Math.Max(m_iAnchorCount, source.m_iAnchorCount);
		m_iOccupancyCount = Math.Max(m_iOccupancyCount, source.m_iOccupancyCount);
		m_iCandidateCount += source.m_iCandidateCount;
		m_iGenerationAttemptCount += source.m_iGenerationAttemptCount;
		m_bCandidateBuildBudgetReached = m_bCandidateBuildBudgetReached
			|| source.m_bCandidateBuildBudgetReached;
		m_iPhysicalValidationCount += source.m_iPhysicalValidationCount;
		m_fCandidateBuildTimeMs += source.m_fCandidateBuildTimeMs;
		m_fPhysicalValidationTimeMs += source.m_fPhysicalValidationTimeMs;
		m_iContainmentRejected += source.m_iContainmentRejected;
		m_iExclusionRejected += source.m_iExclusionRejected;
		m_iGroundRejected += source.m_iGroundRejected;
		m_iOccupancyRejected += source.m_iOccupancyRejected;
		m_iFriendlySpacingRejected += source.m_iFriendlySpacingRejected;
		m_iFriendlyFloorRejected += source.m_iFriendlyFloorRejected;
		m_iOtherHardRejected += source.m_iOtherHardRejected;
		m_fAreaQueryTimeMs += source.m_fAreaQueryTimeMs;
		m_fParticipantCollectionTimeMs += source.m_fParticipantCollectionTimeMs;
		m_fAnchorBuildTimeMs += source.m_fAnchorBuildTimeMs;
		m_fSolverTimeMs += source.m_fSolverTimeMs;
	}
}

// Mutable selection state belongs to an attempt, never to request configuration.
// All solo routes share this budget. Final validation is a separate mandatory gate.
class VDEP_SpawnAttemptBudget
{
	int m_iPhysicalValidationsRemaining;
	ref VDEP_SpawnDiagnostics m_Diagnostics = new VDEP_SpawnDiagnostics();

	void VDEP_SpawnAttemptBudget(int physicalValidationLimit)
	{
		m_iPhysicalValidationsRemaining = Math.Max(physicalValidationLimit, 0);
	}

	bool TryConsumePhysicalValidation()
	{
		if (m_iPhysicalValidationsRemaining <= 0)
			return false;
		m_iPhysicalValidationsRemaining--;
		return true;
	}

	void Record(VDEP_SpawnResult result)
	{
		if (result)
			m_Diagnostics.Accumulate(result.m_Diagnostics);
	}

	void ApplyTo(VDEP_SpawnResult result)
	{
		if (!result || result.m_Diagnostics == m_Diagnostics)
			return;
		// Geometry work was already recorded. Keep the winning result's phase
		// markers when attaching the attempt totals, including on early failures.
		m_Diagnostics.m_iSelectionFrame = result.m_Diagnostics.m_iSelectionFrame;
		m_Diagnostics.m_iMaterializationFrame = result.m_Diagnostics.m_iMaterializationFrame;
		m_Diagnostics.m_fFinalValidationTimeMs = result.m_Diagnostics.m_fFinalValidationTimeMs;
		m_Diagnostics.m_fMaterializationTimeMs = result.m_Diagnostics.m_fMaterializationTimeMs;
		result.m_Diagnostics = m_Diagnostics;
	}
}

class VDEP_SpawnResult
{
	vector m_vPosition;
	ref VDEP_SpawnSurface m_Surface;
	vector m_vSurfaceLocalPosition;
	VDEP_EEnemySafetyTier m_eEnemySafety =
		VDEP_EEnemySafetyTier.NONE;
	VDEP_EAllySeparationTier m_eAllySeparation =
		VDEP_EAllySeparationTier.COLLISION_ONLY;
	VDEP_ESpawnPositionSource m_ePositionSource =
		VDEP_ESpawnPositionSource.NONE;
	VDEP_ESpawnFailure m_eFailure = VDEP_ESpawnFailure.NONE;
	VDEP_ESpawnFailureDisposition m_eFailureDisposition =
		VDEP_ESpawnFailureDisposition.NONE;
	float m_fAchievedEnemyDistance = -1;
	float m_fAchievedFriendlyDistance = -1;
	ref VDEP_SpawnDiagnostics m_Diagnostics;
	string m_sArenaKey;
	int m_iSessionId;
	VDEP_ESpawnAffiliation m_eAffiliation =
		VDEP_ESpawnAffiliation.NAMED_TEAM;
	string m_sTeamKey;
	VDEP_ESpawnTiming m_eTiming = VDEP_ESpawnTiming.STANDARD;
	VDEP_ESpawnDestinationPolicy m_eDestinationPolicy =
		VDEP_ESpawnDestinationPolicy.AUTOMATIC;
	VDEP_ETeamSpawnAreaPolicy m_eTeamSpawnAreaPolicy;
	VDEP_ETeamSpawnAreaStatus m_eTeamSpawnAreaStatus;
	VDEP_ETeamSpawnCapacityBehavior m_eTeamSpawnCapacityBehavior;
	VDEP_ETeamSpawnSelectionRoute m_eTeamSpawnSelectionRoute;
	bool m_bTeamSpawnAreaApplied;
	bool m_bOverallCapacityFallbackApplied;
	string m_sTeamSpawnRegionKey;
	string m_sPadKey;
	// Final horizontal heading for every position source: selected zone, pad,
	// or inward-facing infantry batch. Unbound solo results default to world +Z.
	vector m_vFacingDirection = Vector(0, 0, 1);
	int m_iBatchId;
	int m_iBatchIndex = -1;
	int m_iBatchSize = 1;
	int m_iTeamSpawnRegionPriority = -1;
	float m_fTeamSpawnRegionSafetyScore = -1;
	int m_iBindingRevision;
	int m_iOverallAreaSerial;
	int m_iTeamSpawnAreaSerial;
	int m_iExcludedAreaCount;
	string m_sDetail;

	void VDEP_SpawnResult()
	{
		m_Diagnostics = new VDEP_SpawnDiagnostics();
	}

	bool FollowSurface(VDEP_EffectiveSpawnAreaQuery areaQuery)
	{
		if (!m_Surface)
			return true;
		VDEP_EffectiveSpawnRegionQuery region = areaQuery.FindRegion(m_sTeamSpawnRegionKey);
		if (!region || !m_Surface.IsSameSurface(region.m_Surface))
			return false;
		m_Surface = region.m_Surface;
		m_vPosition = m_Surface.ToWorld(m_vSurfaceLocalPosition);
		return true;
	}

	// Math3D.AnglesToMatrix and IEntity.SetYawPitchRoll take yaw first.
	vector GetFacingYawPitchRoll()
	{
		vector horizontal = Vector(m_vFacingDirection[0], 0, m_vFacingDirection[2]);
		if (horizontal.Length() <= 0.001)
			return vector.Zero;
		return Vector(Math.Atan2(horizontal[0], horizontal[2]) * Math.RAD2DEG, 0, 0);
	}

	// X/Y/Z axis rotations in the order of IEntity.GetAngles/SetAngles:
	// horizontal yaw belongs on Y.
	vector GetFacingRotationXYZ()
	{
		vector yawPitchRoll = GetFacingYawPitchRoll();
		return Vector(0, yawPitchRoll[0], 0);
	}

	static VDEP_SpawnResult CreateFailure(
		VDEP_SpawnRequest request,
		VDEP_ESpawnFailure failure,
		string detail = "")
	{
		VDEP_SpawnResult result = new VDEP_SpawnResult();
		result.m_eFailure = failure;
		result.m_eFailureDisposition = DefaultFailureDisposition(failure);
		result.m_sDetail = detail;
		if (request)
		{
			result.m_sArenaKey = request.m_sArenaKey;
			result.m_iSessionId = request.m_iSessionId;
			result.m_eAffiliation = request.m_eAffiliation;
			result.m_sTeamKey = request.m_sTeamKey;
			result.m_eTiming = request.m_eTiming;
			result.m_eDestinationPolicy = request.m_eDestinationPolicy;
		}
		return result;
	}

	VDEP_ESpawnFailureDisposition GetFailureDisposition()
	{
		return m_eFailureDisposition;
	}

	protected static VDEP_ESpawnFailureDisposition DefaultFailureDisposition(
		VDEP_ESpawnFailure failure)
	{
		if (failure == VDEP_ESpawnFailure.NONE)
			return VDEP_ESpawnFailureDisposition.NONE;
		if (failure == VDEP_ESpawnFailure.CANCELLED
			|| failure == VDEP_ESpawnFailure.SESSION_INACTIVE)
		{
			return VDEP_ESpawnFailureDisposition.CANCELLED;
		}
		if (failure == VDEP_ESpawnFailure.SERVICE_NOT_READY
			|| failure == VDEP_ESpawnFailure.PARTICIPANT_PROVIDER_FAILED
			|| failure == VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID
			|| failure == VDEP_ESpawnFailure.NO_VALID_POSITION
			|| failure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED
			|| failure == VDEP_ESpawnFailure.CAPACITY_EXHAUSTED
			|| failure == VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE
			|| failure == VDEP_ESpawnFailure.BATCH_TRANSACTION_FAILED)
		{
			return VDEP_ESpawnFailureDisposition.RETRYABLE;
		}
		return VDEP_ESpawnFailureDisposition.TERMINAL;
	}
}

class VDEP_SpawnAnchor
{
	int m_iRequestId;
	string m_sArenaKey;
	int m_iSessionId;
	VDEP_ESpawnAffiliation m_eAffiliation =
		VDEP_ESpawnAffiliation.NAMED_TEAM;
	string m_sTeamKey;
	IEntity m_Entity;
	float m_fRadius = 0.5;
	float m_fSeparationTolerance = 0.25;

	bool MatchesIdentity(int requestHandle, IEntity expectedEntity)
	{
		return requestHandle > 0
			&& m_iRequestId == requestHandle
			&& expectedEntity
			&& m_Entity == expectedEntity;
	}
}
