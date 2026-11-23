// Adversarial geometry tests complement the benchmark's real-body waves.
class VDEP_NarrowPlacementTestSuite
{
	static void Run(IEntity owner, VDEP_HardeningGeometry geometry, VDEP_GeometryTestState state)
	{
		vector centre = geometry.GetPlayArea().GetCentre();
		array<float> yaws = {0.0, 37.0};
		foreach (float yaw : yaws)
		{
			VDEP_PlayAreaRect rectangle = new VDEP_PlayAreaRect();
			rectangle.SetCentre(centre);
			rectangle.SetHalfExtents(3, 24);
			rectangle.SetYaw(yaw);
			array<vector> corners = {};
			vector axisX = Vector(Math.Cos(yaw * Math.DEG2RAD), 0, Math.Sin(yaw * Math.DEG2RAD));
			vector axisZ = Vector(-axisX[2], 0, axisX[0]);
			corners.Insert(centre + axisX * 3.0 + axisZ * 24.0);
			corners.Insert(centre - axisX * 3.0 + axisZ * 24.0);
			corners.Insert(centre - axisX * 3.0 - axisZ * 24.0);
			corners.Insert(centre + axisX * 3.0 - axisZ * 24.0);
			VDEP_PlayAreaPolygon polygon = new VDEP_PlayAreaPolygon();
			polygon.Configure(corners);
			TestPopulation(owner, geometry, rectangle, state);
			TestPopulation(owner, geometry, polygon, state);
		}
		TestBlockedGrid(owner, geometry, centre, state);
		TestBudgetCutoff(owner, geometry, centre, state);
		TestSamplingSnapshot(centre, state);
		TestMinimumSpacing(owner, geometry, centre, state);
		TestSoundMapFilters(owner, geometry, centre, state);
	}

	protected static void TestSoundMapFilters(IEntity owner, VDEP_HardeningGeometry geometry,
		vector centre, VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaCircle area = new VDEP_PlayAreaCircle();
		area.SetCentre(centre);
		area.SetRadius(50);
		VDEP_EffectiveSpawnAreaQuery overall = VDEP_SpawnHardeningTestSuite.Query(area);
		VDEP_EffectiveSpawnAreaQuery zoned = VDEP_SpawnHardeningTestSuite.Query(area);
		zoned.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND;
		zoned.m_eStatus = VDEP_ETeamSpawnAreaStatus.BOUND;
		zoned.m_bTeamSpawnAreaApplied = true;
		VDEP_EffectiveSpawnRegionQuery zone = new VDEP_EffectiveSpawnRegionQuery();
		zone.m_Area = area;
		zone.m_sRegionKey = "forest-zone";
		zone.m_iAreaSerial = area.GetQuerySnapshotSerial();
		zone.m_Region = new VDEP_TeamSpawnRegionBinding();
		zone.m_Region.m_fMinimumForest = 0.5;
		zoned.m_aRegions.Insert(zone);
		vector forest = centre + Vector(30, 0, 0);
		vector town = centre - Vector(30, 0, 0);
		array<ref VDEP_PlayArea> exclusions = {};
		VDEP_SoundMap.BeginStandInForTests(forest, 10, town, 10);
		state.Check(CountFilteredSpawns(owner, geometry, overall, 0.5, 0, true, forest, 9406) == 4,
			"an overall forest filter keeps character spawns in forest");
		state.Check(CountFilteredSpawns(owner, geometry, overall, 0, 0.5, true, town, 9407) == 4,
			"an overall town filter keeps character spawns in town");
		state.Check(CountFilteredSpawns(owner, geometry, zoned, 0, 0, true, forest, 9408) == 4,
			"a zone's forest filter keeps its spawns in forest");
		state.Check(CountFilteredSpawns(owner, geometry, overall, 0.5, 0.5, false, forest, 9409) < 4,
			"sound-map filters ignore non-character requests");
		state.Check(geometry.CheckSoundMapCoverage(owner.GetWorld(), area, 0.5, 0, exclusions)
			== VDEP_ESoundMapCoverage.SPAWNABLE, "coverage finds a filtered spawn");
		VDEP_SoundMap.BeginStandInForTests(centre + Vector(500, 0, 0), 10, town, 10);
		state.Check(geometry.CheckSoundMapCoverage(owner.GetWorld(), area, 0.5, 0, exclusions)
			== VDEP_ESoundMapCoverage.NO_SPAWN, "coverage fails without a filtered spawn");
		VDEP_SoundMap.EndStandInForTests();
		state.Check(geometry.CheckSoundMapCoverage(owner.GetWorld(), area, 0.5, 0, exclusions)
			== VDEP_ESoundMapCoverage.NO_DATA, "coverage reports a world without a sound map");
	}

	// Places four requests and counts those within 10 m of the target.
	protected static int CountFilteredSpawns(IEntity owner, VDEP_HardeningGeometry geometry,
		VDEP_EffectiveSpawnAreaQuery query, float minimumForest, float minimumCity,
		bool character, vector target, int session)
	{
		VDEP_SpawnParticipantSnapshot participants = new VDEP_SpawnParticipantSnapshot();
		array<ref VDEP_SpawnAnchor> anchors = {};
		int hits;
		for (int ordinal = 0; ordinal < 4; ordinal++)
		{
			VDEP_SpawnRequest request = VDEP_SpawnHardeningTestSuite.Request(owner, "sound-map-filter", session);
			request.m_iRequestId = ordinal + 1;
			request.m_bPlayerSpawnRequest = character;
			request.m_fOverallMinimumForest = minimumForest;
			request.m_fOverallMinimumCity = minimumCity;
			VDEP_SpawnResult result = null;
			bool resolved = false;
			for (int attempt = 1; attempt <= 16 && !resolved; attempt++)
			{
				request.m_iSelectionAttempt = attempt;
				resolved = geometry.ResolveSpawnRequestNow(request, participants, query, anchors, result);
			}
			if (!resolved)
				continue;
			if (vector.DistanceXZ(result.m_vPosition, target) <= 10)
				hits++;
			participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(null, result.m_vPosition, 0.5, 0.25, request.m_sTeamKey));
		}
		return hits;
	}

	protected static void TestPopulation(IEntity owner, VDEP_HardeningGeometry geometry,
		VDEP_PlayArea area, VDEP_GeometryTestState state)
	{
		VDEP_EffectiveSpawnAreaQuery query = VDEP_SpawnHardeningTestSuite.Query(area);
		VDEP_SpawnParticipantSnapshot participants = new VDEP_SpawnParticipantSnapshot();
		array<ref VDEP_SpawnAnchor> anchors = {};
		bool bounded = true;
		bool contained = true;
		bool separated = true;
		int placed;
		for (int ordinal = 0; ordinal < 128; ordinal++)
		{
			VDEP_SpawnRequest request = VDEP_SpawnHardeningTestSuite.Request(owner, "strip-population", 9400);
			request.m_iRequestId = ordinal + 1;
			VDEP_SpawnResult result;
			bool resolved;
			for (int attempt = 1; attempt <= 16 && !resolved; attempt++)
			{
				request.m_iSelectionAttempt = attempt;
				resolved = geometry.ResolveSpawnRequestNow(request, participants, query, anchors, result);
				bounded = bounded && result.m_Diagnostics.m_iCandidateCount <= 16
					&& result.m_Diagnostics.m_iGenerationAttemptCount <= 72
					&& result.m_Diagnostics.m_iPhysicalValidationCount <= 6;
			}
			if (!resolved)
				break;
			contained = contained && area.Contains(result.m_vPosition) && area.DistanceToEdge(result.m_vPosition) >= 0.749;
			foreach (VDEP_SpawnParticipant other : participants.m_aFriendlies)
				separated = separated && vector.DistanceXZ(other.m_vPosition, result.m_vPosition) >= 1.249;
			participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(null, result.m_vPosition, 0.5, 0.25, request.m_sTeamKey));
			placed++;
		}
		state.Check(placed == 128, "translated/rotated strip admits all 128 actors");
		state.Check(contained && separated, "strip packing preserves boundary and actor floors");
		state.Check(bounded, "strip packing retains per-query work caps");
	}

	protected static void TestBlockedGrid(IEntity owner, VDEP_HardeningGeometry geometry,
		vector centre, VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaRect area = new VDEP_PlayAreaRect();
		area.SetCentre(centre);
		area.SetHalfExtents(1.5, 6);
		VDEP_EffectiveSpawnAreaQuery query = VDEP_SpawnHardeningTestSuite.Query(area);
		VDEP_SpawnRequest request = VDEP_SpawnHardeningTestSuite.Request(owner, "blocked-strip-grid", 9401);
		VDEP_SpawnParticipantSnapshot participants = new VDEP_SpawnParticipantSnapshot();
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_GroundValidator validator = geometry.GetGroundValidatorForTests();
		// Capture every lattice seat as a blocked physical point. Space between
		// seats stays clear; the ordinary retry must find it without raising caps.
		validator.BeginCapturedCandidateRejectionForTests(16);
		for (int x = 0; x < 2; x++)
		{
			for (int z = 0; z < 8; z++)
			{
				VDEP_SpawnResult blocked;
				geometry.ResolveExactSpawnPositionNow(request, participants, query, anchors,
					centre + Vector(-0.75 + x * 1.5, 0, -5.25 + z * 1.5),
					VDEP_ESpawnPositionSource.GENERATED, "", "0 0 1", blocked);
			}
		}
		bool escaped;
		VDEP_SpawnResult result;
		for (int attempt = 1; attempt <= 8 && !escaped; attempt++)
		{
			request.m_iSelectionAttempt = attempt;
			escaped = geometry.ResolveSpawnRequestNow(request, participants, query, anchors, result);
		}
		state.Check(escaped, "blocked grid seats cannot starve valid off-grid placement");
		state.Check(result.m_Diagnostics.m_iPhysicalValidationCount <= 6, "off-grid recovery retains physical budget");
		validator.EndCapturedCandidateRejectionForTests();
	}

	protected static void TestBudgetCutoff(IEntity owner, VDEP_HardeningGeometry geometry,
		vector centre, VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaRect area = new VDEP_PlayAreaRect();
		area.SetCentre(centre);
		area.SetHalfExtents(3, 24);
		VDEP_EffectiveSpawnAreaQuery query = VDEP_SpawnHardeningTestSuite.Query(area);
		VDEP_SpawnRequest request = VDEP_SpawnHardeningTestSuite.Request(owner, "strip-budget-cutoff", 9403);
		request.m_iRequestId = 1;
		int seed = (17 + 9403 * 31) % 997;
		int freeCell = (seed + 60) % 128;
		VDEP_SpawnParticipantSnapshot participants = new VDEP_SpawnParticipantSnapshot();
		for (int cell = 0; cell < 128; cell++)
		{
			if (cell == freeCell)
				continue;
			int x = cell % 4;
			int z = cell / 4;
			participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(null,
				centre + Vector(-2.25 + x * 1.5, 0, -23.25 + z * 1.5), 0.5, 0.25, request.m_sTeamKey));
		}
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnResult result;
		geometry.m_iForceCandidateStopAt = 58;
		request.m_iSelectionAttempt = 1;
		bool first = geometry.ResolveSpawnRequestNow(request, participants, query, anchors, result);
		state.Check(!first && result.m_eFailure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED,
			"partial grid scan is inconclusive, never a capacity verdict");
		request.m_iSelectionAttempt = 2;
		bool second = geometry.ResolveSpawnRequestNow(request, participants, query, anchors, result);
		state.Check(second, "soft-budget retry resumes at unvisited grid seats");
		state.Check(request.CreateSubmissionCopy().m_iStripSampleCursor == 0,
			"a new submission cannot inherit caller sampling progress");
		geometry.m_iForceCandidateStopAt = 0;
	}

	protected static void TestSamplingSnapshot(vector centre, VDEP_GeometryTestState state)
	{
		array<vector> vertices = {centre + Vector(-3, 0, -24), centre + Vector(3, 0, -24),
			centre + Vector(3, 0, 24), centre + Vector(-3, 0, 24)};
		VDEP_PlayAreaPolygon polygon = new VDEP_PlayAreaPolygon();
		polygon.Configure(vertices);
		vector sampleCentre, axis, extents;
		state.Check(polygon.GetSamplingBounds(sampleCentre, axis, extents)
			&& vector.DistanceXZ(sampleCentre, centre) < 0.001, "polygon sampling bounds use world coordinates");
		for (int i = 0; i < vertices.Count(); i++)
			vertices[i] = vertices[i] + Vector(7, 0, 5);
		polygon.Configure(vertices);
		state.Check(polygon.GetSamplingBounds(sampleCentre, axis, extents)
			&& vector.DistanceXZ(sampleCentre, centre + Vector(7, 0, 5)) < 0.001, "sampling bounds rebuild after polygon movement");
		VDEP_PlayAreaCircle overall = new VDEP_PlayAreaCircle();
		overall.SetCentre(centre);
		overall.SetRadius(100);
		VDEP_PlayAreaIntersection intersection = new VDEP_PlayAreaIntersection();
		intersection.Configure(overall, polygon, 1);
		intersection.BeginQuery();
		state.Check(intersection.GetSamplingBounds(sampleCentre, axis, extents)
			&& Math.Min(extents[0], extents[2]) < 3.001, "clipped strip retains its tighter sampling bound");
	}

	protected static void TestMinimumSpacing(IEntity owner, VDEP_HardeningGeometry geometry,
		vector centre, VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaCircle area = new VDEP_PlayAreaCircle();
		area.SetCentre(centre);
		area.SetRadius(20);
		VDEP_EffectiveSpawnAreaQuery query = VDEP_SpawnHardeningTestSuite.Query(area);
		VDEP_SpawnRequest request = VDEP_SpawnHardeningTestSuite.Request(owner, "minimum-spacing", 9402);
		VDEP_SpawnParticipantSnapshot participants = new VDEP_SpawnParticipantSnapshot();
		participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(null, centre, 0.5, 0.25, request.m_sTeamKey));
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnResult result;
		bool below = geometry.ResolveExactSpawnPositionNow(request, participants, query, anchors,
			centre + Vector(1.24, 0, 0), VDEP_ESpawnPositionSource.GENERATED, "", "0 0 1", result);
		state.Check(!below && result.m_Diagnostics.m_iPhysicalValidationCount == 0,
			"1.24 m infantry spacing is rejected before physical work");
		bool floor = geometry.ResolveExactSpawnPositionNow(request, participants, query, anchors,
			centre + Vector(1.25, 0, 0), VDEP_ESpawnPositionSource.GENERATED, "", "0 0 1", result);
		state.Check(floor, "1.25 m infantry spacing satisfies the unchanged actor floor");
		state.CheckNear(VDEP_SpawnBatchMath.GetProfileMinimumSpacing(0.5, request.m_ActorProfile),
			1.25, 0.0001, "legacy low spacing is safely raised to the actor floor");
	}
}
