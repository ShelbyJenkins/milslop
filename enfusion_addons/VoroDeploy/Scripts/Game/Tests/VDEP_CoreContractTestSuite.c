// World-free fixtures for VoroDeploy's core geometry and public API contracts.
//
// These cover the geometric primitives every placement path is built on — play
// area containment, edge distance, boundary sampling, and snapshot latching —
// plus the VDEP_SpawnRequest/VDEP_SpawnResult contract every caller of
// VDEP_SpawnServiceComponent depends on. See docs/validation.md for which parts
// of the gate still need a loaded world or real clients.
//
// Nothing here touches the world, allocates an entity, or reads game state, so
// the suite runs anywhere a script can run. Call
// VDEP_CoreContractTestSuite.RunAll() from a validation component, or attach
// VDEP_GeometryValidationComponent to any entity in a test world.
//
// Two conventions matter for reading failures:
//
//   - Every case reports through VDEP_GeometryTestState, which logs the case name
//     and the numbers that produced the failure, so a failing line is
//     diagnosable without re-running.
//   - The cases that assert an absence — an unlatched area giving consistent
//     answers, for example — are paired with a negative control that
//     deliberately breaks the thing being asserted. A fixture that cannot fail
//     proves nothing.

class VDEP_GeometryTestState
{
	int Passed;
	int Failed;

	void Check(bool condition, string caseName)
	{
		if (condition)
		{
			Passed++;
			return;
		}

		Failed++;
		PrintFormat("VDEP_TEST case=%1 result=failed", caseName, level: LogLevel.ERROR);
	}

	void CheckNear(float actual, float expected, float tolerance, string caseName)
	{
		Check(Math.AbsFloat(actual - expected) <= tolerance, string.Format(
			"%1 actual=%2 expected=%3 tolerance=%4", caseName, actual, expected, tolerance));
	}

	void CheckAtLeast(float actual, float floor, string caseName)
	{
		Check(actual >= floor, string.Format("%1 actual=%2 floor=%3", caseName, actual, floor));
	}
}

// Play area whose centre advances on every read unless latched.
//
// Any caller that reads an area many times per query — GetCentre, boundary
// samples, Contains and DistanceToEdge per candidate — needs every one of
// those reads to agree, or whatever it computed satisfies no single area.
// Drifting on every unlatched read makes that failure certain rather than
// occasional, so the case is deterministic.
//
// With latching disabled the same class is the negative control: the assertions
// must fail, or they were never testing anything.
class VDEP_TestDriftingArea : VDEP_PlayArea
{
	protected vector m_vLiveCentre;
	protected vector m_vLatchedCentre;
	protected float m_fRadius;
	protected float m_fDriftPerRead;
	protected bool m_bLatchEnabled;
	protected int m_iSnapshotSerial;
	protected int m_iLiveReads;

	void Configure(vector centre, float radius, float driftPerRead, bool latchEnabled)
	{
		m_vLiveCentre = centre;
		m_vLatchedCentre = centre;
		m_fRadius = radius;
		m_fDriftPerRead = driftPerRead;
		m_bLatchEnabled = latchEnabled;
		m_iSnapshotSerial = 0;
		m_iLiveReads = 0;
	}

	override void BeginQuery()
	{
		m_vLatchedCentre = ReadLiveCentre();
		m_iSnapshotSerial++;
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	override bool Contains(vector position)
	{
		return vector.DistanceSqXZ(position, ReadCentre()) <= m_fRadius * m_fRadius;
	}

	override float DistanceToEdge(vector position)
	{
		return m_fRadius - Math.Sqrt(vector.DistanceSqXZ(position, ReadCentre()));
	}

	override vector GetCentre()
	{
		return ReadCentre();
	}

	override float GetBoundingRadius()
	{
		return m_fRadius;
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (count < 1)
			return;

		vector centre = ReadCentre();
		float step = (Math.PI * 2) / count;

		for (int i = 0; i < count; i++)
		{
			float angle = step * i;
			outSamples.Insert(Vector(
				centre[0] + Math.Cos(angle) * m_fRadius,
				centre[1],
				centre[2] + Math.Sin(angle) * m_fRadius));
		}
	}

	override bool IsValid()
	{
		return m_fRadius > 0;
	}

	override string GetDebugName()
	{
		return string.Format("VDEP_TestDriftingArea(latch=%1 reads=%2 latched=%3 radius=%4)",
			m_bLatchEnabled, m_iLiveReads, m_vLatchedCentre, m_fRadius);
	}

	// The area the query should have resolved against, as a plain static area.
	// Invariants are asserted against this rather than against the drifting area,
	// so the assertions cannot themselves advance the drift.
	VDEP_PlayAreaCircle BuildSnapshotArea()
	{
		VDEP_PlayAreaCircle snapshot = new VDEP_PlayAreaCircle();
		snapshot.SetCentre(m_vLatchedCentre);
		snapshot.SetRadius(m_fRadius);
		return snapshot;
	}

	// Number of reads that reached live state. A correctly latched area reads live
	// state exactly once per query, in BeginQuery.
	int GetLiveReadCount()
	{
		return m_iLiveReads;
	}

	protected vector ReadCentre()
	{
		if (m_bLatchEnabled)
			return m_vLatchedCentre;

		return ReadLiveCentre();
	}

	protected vector ReadLiveCentre()
	{
		m_iLiveReads++;
		m_vLiveCentre = m_vLiveCentre + Vector(m_fDriftPerRead, 0, 0);
		return m_vLiveCentre;
	}
}

class VDEP_TestBatchRollbackMaterializer : VDEP_SpawnMaterializer
{
	override bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		return true;
	}

	override bool Rollback(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		IEntity committedEntity)
	{
		return true;
	}
}

class VDEP_CoreContractTestSuite
{
	// Metres. Centres derived from circumcentres accumulate float error, so
	// distances are compared to centimetre tolerance rather than exactly.
	protected static const float VDEP_TEST_TOLERANCE = 0.02;

	// Matches the boundary-sample count VDEP_SpawnGeometryComponent defaults to,
	// so the suite exercises the density that actually ships.
	protected static const int VDEP_TEST_BOUNDARY_SAMPLES = 24;

	static bool RunAll()
	{
		VDEP_GeometryTestState state = new VDEP_GeometryTestState();

		TestPublicContracts(state);
		TestPlayAreaCircle(state);
		TestPlayAreaRect(state);
		TestPlayAreaPolygon(state);
		TestSnapshotSerials(state);
		TestAreaLatching(state);
		TestBatchPolicyAndCompatibility(state);
		TestBatchAdmissionAndFormation(state);

		if (state.Failed == 0)
		{
			PrintFormat("VDEP_TEST event=geometry_complete passed=%1 failed=%2",
				state.Passed, state.Failed, level: LogLevel.NORMAL);
		}
		else
		{
			PrintFormat("VDEP_TEST event=geometry_complete passed=%1 failed=%2",
				state.Passed, state.Failed, level: LogLevel.ERROR);
		}

		return state.Failed == 0;
	}

	protected static void TestPublicContracts(VDEP_GeometryTestState state)
	{
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
			"request-one",
			"arena-one",
			7,
			"team-one",
			VDEP_SpawnActorProfile.Create(
				0.6,
				1.9,
				0.2,
				0.3,
				false
			),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_SpawnMaterializer()
		);
		request.m_sFairnessKey = "";
		request.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		request.m_bPlayerSpawnRequest = true;
		request.m_bAIControlled = true;
		request.m_iRequestId = 99;
		request.m_iSelectionAttempt = 4;

		VDEP_SpawnRequest copy = request.CreateSubmissionCopy();
		state.Check(request.IsValid() && copy && copy.IsValid(),
			"public request factory produces valid submissions");
		state.Check(copy.m_iRequestId == 0
			&& copy.m_iSelectionAttempt == 0,
			"submission copy resets service-owned state");
		state.Check(copy.m_sFairnessKey == "team-one",
			"submission copy defaults fairness to team key");
		state.Check(copy.m_eAffiliation == VDEP_ESpawnAffiliation.NAMED_TEAM
			&& copy.m_sTeamKey == "team-one",
			"named-team affiliation is explicit and copied");
		state.Check(copy.m_eTiming == VDEP_ESpawnTiming.ROUND_START
			&& copy.IsRoundStart(),
			"submission copy preserves explicit round-start timing");
		state.Check(copy.m_bAIControlled,
			"submission copy preserves the AI-controlled flag");
		request.m_sRequiredPadKey = "unexpected";
		state.Check(!request.IsValid(),
			"automatic destination requests reject caller-supplied pad keys");
		request.m_sRequiredPadKey = "";
		request.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		state.Check(!request.IsValid(),
			"exact-pad constraints require a non-empty authored pad key");
		request.m_sRequiredPadKey = "required-pad";
		state.Check(request.IsValid(),
			"exact-pad constraint is valid only with its required key");
		request.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.AUTOMATIC;
		request.m_sRequiredPadKey = "";
		state.Check(copy.HasSameIdentity(request),
			"submission copy preserves structured request identity");
		VDEP_SpawnRequest delimiterLeft = VDEP_SpawnRequest.Create(
			"2|request",
			"arena",
			1,
			"team-one",
			VDEP_SpawnActorProfile.Create(0.6, 1.9, 0.2, 0.3, false),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_SpawnMaterializer()
		);
		VDEP_SpawnRequest delimiterRight = VDEP_SpawnRequest.Create(
			"request",
			"arena|1",
			2,
			"team-one",
			VDEP_SpawnActorProfile.Create(0.6, 1.9, 0.2, 0.3, false),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_SpawnMaterializer()
		);
		state.Check(!delimiterLeft.HasSameIdentity(delimiterRight),
			"request identity compares fields without delimiter collisions");
		state.Check(copy.m_ePacing == VDEP_ESpawnPacing.FRAME_PACED,
			"submission copy preserves independent pacing");
		state.Check(copy.m_bPlayerSpawnRequest,
			"submission copy preserves player FIFO identity");
		state.Check(copy.m_ActorProfile != request.m_ActorProfile
			&& copy.m_AllySeparation != request.m_AllySeparation,
			"submission copy owns policy objects");

		request.m_ActorProfile.m_fRadius = 4;
		request.m_AllySeparation.m_fPreferredDistance = 2;
		state.CheckNear(copy.m_ActorProfile.m_fRadius, 0.6,
			VDEP_TEST_TOLERANCE,
			"queued actor profile is isolated from caller mutation");
		state.CheckNear(
			copy.m_AllySeparation.m_fPreferredDistance,
			18,
			VDEP_TEST_TOLERANCE,
			"queued ally policy is isolated from caller mutation"
		);

		VDEP_SpawnRequest teamless = VDEP_SpawnRequest.CreateTeamless(
			"free-agent-one",
			"arena-one",
			7,
			VDEP_SpawnActorProfile.Create(0.6, 1.9, 0.2, 0.3, false),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_SpawnMaterializer()
		);
		VDEP_SpawnRequest otherTeamless = VDEP_SpawnRequest.CreateTeamless(
			"free-agent-two",
			"arena-one",
			7,
			VDEP_SpawnActorProfile.Create(0.6, 1.9, 0.2, 0.3, false),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_SpawnMaterializer()
		);
		VDEP_SpawnRequest teamlessCopy = teamless.CreateSubmissionCopy();
		state.Check(teamless.IsValid() && teamlessCopy.IsValid()
			&& teamlessCopy.m_eAffiliation
				== VDEP_ESpawnAffiliation.TEAMLESS
			&& teamlessCopy.m_sTeamKey.IsEmpty(),
			"teamless request is explicit rather than a synthetic team key");
		state.Check(teamlessCopy.m_sFairnessKey == "free-agent-one"
			&& teamless.m_sFairnessKey != otherTeamless.m_sFairnessKey,
			"teamless requests use independent fairness identities");

		VDEP_SpawnRequest invalidNamed = VDEP_SpawnRequest.Create(
			"invalid-named",
			"arena-one",
			7,
			"",
			VDEP_SpawnActorProfile.Create(0.6, 1.9, 0.2, 0.3, false),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_SpawnMaterializer()
		);
		teamless.m_sTeamKey = "synthetic-teamless";
		state.Check(!invalidNamed.IsValid() && !teamless.IsValid(),
			"affiliation and team-key combinations fail closed");

		VDEP_SpawnParticipantSnapshot teamlessParticipants =
			new VDEP_SpawnParticipantSnapshot();
		VDEP_SpawnParticipant declaredFriendly = new VDEP_SpawnParticipant(
			null, Vector(1, 0, 0), 0.5, 0.25, "named-team");
		VDEP_SpawnParticipant unclassified = new VDEP_SpawnParticipant(
			null, Vector(2, 0, 0));
		teamlessParticipants.m_aFriendlies.Insert(declaredFriendly);
		teamlessParticipants.m_aOccupants.Insert(unclassified);
		teamlessParticipants.NormalizeForRequest(teamlessCopy);
		state.Check(teamlessParticipants.m_aFriendlies.IsEmpty()
			&& teamlessParticipants.m_aOccupants.IsEmpty()
			&& teamlessParticipants.m_aEnemies.Contains(declaredFriendly)
			&& teamlessParticipants.m_aEnemies.Contains(unclassified),
			"teamless requests classify every other participant as hostile");

		VDEP_SpawnResult capacity = VDEP_SpawnResult.CreateFailure(
			copy,
			VDEP_ESpawnFailure.CAPACITY_EXHAUSTED
		);
		VDEP_SpawnResult invalid = VDEP_SpawnResult.CreateFailure(
			copy,
			VDEP_ESpawnFailure.INVALID_REQUEST
		);
		VDEP_SpawnResult requiredPadInvalid = VDEP_SpawnResult.CreateFailure(
			copy,
			VDEP_ESpawnFailure.REQUIRED_PAD_INVALID
		);
		VDEP_SpawnResult cancelled = VDEP_SpawnResult.CreateFailure(
			copy,
			VDEP_ESpawnFailure.CANCELLED
		);
		state.Check(capacity.GetFailureDisposition()
			== VDEP_ESpawnFailureDisposition.RETRYABLE,
			"capacity failure is classified retryable");
		state.Check(capacity.m_eFailureDisposition
			== VDEP_ESpawnFailureDisposition.RETRYABLE,
			"failure disposition is available as stable result data");
		state.Check(capacity.m_eTiming == VDEP_ESpawnTiming.ROUND_START,
			"failure results preserve round-start timing metadata");
		state.Check(invalid.GetFailureDisposition()
			== VDEP_ESpawnFailureDisposition.TERMINAL,
			"invalid request is classified terminal");
		state.Check(requiredPadInvalid.GetFailureDisposition()
			== VDEP_ESpawnFailureDisposition.TERMINAL,
			"missing or inaccessible required pad is classified terminal");
		state.Check(cancelled.GetFailureDisposition()
			== VDEP_ESpawnFailureDisposition.CANCELLED,
			"cancelled request is classified cancelled");
		state.Check(capacity.m_Diagnostics != null,
			"result diagnostics are structurally separate and available");
	}

	// ------------------------------------------------------------------
	// Play areas.
	//
	// Not a numbered case, but every case below is stated in terms of Contains
	// and DistanceToEdge. A fault here would make the rest of the suite agree
	// with a broken oracle, so the oracle is checked first.
	// ------------------------------------------------------------------

	protected static void TestPlayAreaCircle(VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaCircle circle = MakeCircle(Vector(20, 30, -10), 100);

		state.Check(circle.IsValid(), "circle valid");
		state.Check(circle.Contains(Vector(20, -500, -10)), "circle ignores altitude");
		state.Check(circle.Contains(Vector(120, 0, -10)), "circle boundary counts as inside");
		state.Check(!circle.Contains(Vector(121, 0, -10)), "circle excludes beyond radius");
		state.CheckNear(circle.DistanceToEdge(Vector(20, 0, -10)), 100, VDEP_TEST_TOLERANCE,
			"circle edge distance at centre");
		state.CheckNear(circle.DistanceToEdge(Vector(120, 0, -10)), 0, VDEP_TEST_TOLERANCE,
			"circle edge distance on boundary");
		state.CheckNear(circle.GetBoundingRadius(), 100, VDEP_TEST_TOLERANCE, "circle bounding radius");

		array<vector> samples = {};
		circle.GetBoundarySamples(VDEP_TEST_BOUNDARY_SAMPLES, samples);
		state.Check(samples.Count() == VDEP_TEST_BOUNDARY_SAMPLES, "circle sample count");

		int offBoundary = 0;
		foreach (vector sample : samples)
		{
			if (Math.AbsFloat(circle.DistanceToEdge(sample)) > VDEP_TEST_TOLERANCE)
				offBoundary++;
		}
		state.Check(offBoundary == 0, string.Format("circle samples lie on the boundary off=%1", offBoundary));

		// A new play area is not built from a BaseContainer, so its attribute
		// defaults do not apply and the radius starts at zero. Configuring it is
		// mandatory, and an unconfigured one must fail visibly.
		VDEP_PlayAreaCircle unconfigured = new VDEP_PlayAreaCircle();
		state.Check(!unconfigured.IsValid(), "unconfigured circle is invalid");
	}

	protected static void TestPlayAreaRect(VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaRect axisAligned = MakeRect(vector.Zero, 40, 10, 0);
		state.Check(axisAligned.IsValid(), "rect valid");
		state.Check(axisAligned.Contains(Vector(39, 0, 9)), "rect contains interior");
		state.Check(!axisAligned.Contains(Vector(39, 0, 11)), "rect excludes beyond short extent");
		state.CheckNear(axisAligned.DistanceToEdge(vector.Zero), 10, VDEP_TEST_TOLERANCE,
			"rect edge distance takes the nearer axis");
		state.CheckNear(axisAligned.DistanceToEdge(Vector(35, 0, 0)), 5, VDEP_TEST_TOLERANCE,
			"rect edge distance near the short edge");
		state.CheckNear(axisAligned.GetBoundingRadius(), Math.Sqrt(1700), VDEP_TEST_TOLERANCE,
			"rect bounding radius spans the diagonal");

		// A 90 degree yaw must swap the extents. This is the cheapest check that
		// ToLocal inverts ToWorld rather than repeating it, which is the mistake
		// that makes a yawed rectangle silently wrong in only one direction.
		VDEP_PlayAreaRect yawed = MakeRect(vector.Zero, 40, 10, 90);
		state.Check(yawed.Contains(Vector(9, 0, 39)), "yawed rect swaps extents");
		state.Check(!yawed.Contains(Vector(11, 0, 39)), "yawed rect excludes the swapped exterior");
		state.CheckNear(yawed.DistanceToEdge(Vector(0, 0, 35)), 5, VDEP_TEST_TOLERANCE,
			"yawed rect edge distance");

		VDEP_PlayAreaRect thin = MakeRect(vector.Zero, 100, 10, 37);
		array<vector> samples = {};
		thin.GetBoundarySamples(VDEP_TEST_BOUNDARY_SAMPLES, samples);
		state.Check(samples.Count() == VDEP_TEST_BOUNDARY_SAMPLES, "rect sample count");

		int offBoundary = 0;
		int alongLongEdge = 0;
		foreach (vector sample : samples)
		{
			if (Math.AbsFloat(thin.DistanceToEdge(sample)) > VDEP_TEST_TOLERANCE)
				offBoundary++;

			// On this rectangle a point within 50 m of the centre can only be on a
			// long edge: every point on a short edge is at least the long half
			// extent, 100 m, away. Counting those is enough to show the samples are
			// distributed by perimeter share rather than one per side.
			if (vector.DistanceXZ(sample, thin.GetCentre()) < 50)
				alongLongEdge++;
		}
		state.Check(offBoundary == 0, string.Format("rect samples lie on the boundary off=%1", offBoundary));
		state.CheckAtLeast(alongLongEdge, 6,
			string.Format("rect samples favour the long edges along=%1", alongLongEdge));

		VDEP_PlayAreaRect degenerate = MakeRect(vector.Zero, 40, 0, 0);
		state.Check(!degenerate.IsValid(), "rect rejects a zero extent");

		VDEP_PlayAreaRect unconfigured = new VDEP_PlayAreaRect();
		state.Check(!unconfigured.IsValid(), "unconfigured rect is invalid");
	}

	protected static void TestPlayAreaPolygon(VDEP_GeometryTestState state)
	{
		array<vector> vertices = {
			Vector(-50, 0, -50),
			Vector(50, 0, -50),
			Vector(50, 0, 50),
			Vector(-50, 0, 50)
		};
		VDEP_PlayAreaPolygon polygon = new VDEP_PlayAreaPolygon();
		polygon.Configure(vertices);

		state.Check(polygon.IsValid(), "polygon valid");
		state.Check(polygon.Contains(Vector(0, -500, 0)),
			"polygon ignores altitude");
		state.Check(polygon.Contains(Vector(50, 0, 0)),
			"polygon boundary counts as inside");
		state.Check(!polygon.Contains(Vector(51, 0, 0)),
			"polygon excludes exterior");
		state.CheckNear(polygon.DistanceToEdge(vector.Zero), 50,
			VDEP_TEST_TOLERANCE, "polygon edge distance at centre");
		state.CheckNear(polygon.GetBoundingRadius(), Math.Sqrt(5000),
			VDEP_TEST_TOLERANCE, "polygon bounding radius");

		array<vector> samples = {};
		polygon.GetBoundarySamples(VDEP_TEST_BOUNDARY_SAMPLES, samples);
		state.Check(samples.Count() == VDEP_TEST_BOUNDARY_SAMPLES,
			"polygon sample count");
		int offBoundary;
		foreach (vector sample : samples)
		{
			if (Math.AbsFloat(polygon.DistanceToEdge(sample))
				> VDEP_TEST_TOLERANCE)
			{
				offBoundary++;
			}
		}
		state.Check(offBoundary == 0,
			string.Format("polygon samples lie on boundary off=%1", offBoundary));

		vector interior;
		state.Check(polygon.FindNearestInterior(Vector(70, 0, 0), 5, interior)
			&& polygon.Contains(interior)
			&& polygon.DistanceToEdge(interior) + 0.001 >= 5,
			"polygon recovers an inset interior point");

		// A rounded arena outline has hundreds of vertices. Recovery from
		// outside and from the boundary must still land on the nearest inset
		// point, and must not scale with the square of the vertex count: the
		// old every-edge search cost ~0.8 s per call on a 267-vertex outline.
		array<vector> denseVertices = {};
		for (int denseIndex = 0; denseIndex < 300; denseIndex++)
		{
			float angle = denseIndex * Math.PI2 / 300;
			denseVertices.Insert(Vector(
				Math.Cos(angle) * 200,
				0,
				Math.Sin(angle) * 200
			));
		}
		VDEP_PlayAreaPolygon densePolygon = new VDEP_PlayAreaPolygon();
		densePolygon.Configure(denseVertices);
		// Queries aim at the middle of an edge: a query aimed exactly at a
		// vertex has no edge-normal offset that clears both adjacent edges
		// and resolves through the coarser centre walk by design.
		float midEdgeAngle = Math.PI / 300;
		vector outsideQuery = Vector(
			Math.Cos(midEdgeAngle) * 400,
			0,
			Math.Sin(midEdgeAngle) * 400
		);
		vector outsideExpected = Vector(
			Math.Cos(midEdgeAngle) * 195,
			0,
			Math.Sin(midEdgeAngle) * 195
		);
		float boundaryAngle = midEdgeAngle + Math.PI * 0.5;
		vector boundaryQuery = Vector(
			Math.Cos(boundaryAngle) * 199.99,
			0,
			Math.Sin(boundaryAngle) * 199.99
		);
		vector boundaryExpected = Vector(
			Math.Cos(boundaryAngle) * 195,
			0,
			Math.Sin(boundaryAngle) * 195
		);
		int denseStartedAt = System.GetTickCount();
		vector denseOutside;
		bool recoveredOutside = densePolygon.FindNearestInterior(
				outsideQuery,
				5,
				denseOutside
			)
			&& densePolygon.Contains(denseOutside)
			&& densePolygon.DistanceToEdge(denseOutside) + 0.001 >= 5
			&& vector.DistanceXZ(denseOutside, outsideExpected) < 2;
		vector denseBoundary;
		bool recoveredBoundary = densePolygon.FindNearestInterior(
				boundaryQuery,
				5,
				denseBoundary
			)
			&& densePolygon.Contains(denseBoundary)
			&& densePolygon.DistanceToEdge(denseBoundary) + 0.001 >= 5
			&& vector.DistanceXZ(denseBoundary, boundaryExpected) < 2;
		int denseElapsedMs = System.GetTickCount() - denseStartedAt;
		state.Check(recoveredOutside && recoveredBoundary,
			string.Format(
				"dense polygon recovers the nearest inset point from outside and from the boundary (elapsedMs=%1)",
				denseElapsedMs
			));

		// A thin concave L fills under 20% of its enclosing circle. Every
		// sample must still land inside it, and in both arms.
		array<vector> lVertices = {
			Vector(0, 0, 0),
			Vector(100, 0, 0),
			Vector(100, 0, 10),
			Vector(10, 0, 10),
			Vector(10, 0, 100),
			Vector(0, 0, 100)
		};
		VDEP_PlayAreaPolygon lPolygon = new VDEP_PlayAreaPolygon();
		lPolygon.Configure(lVertices);
		int outside;
		int alongX;
		int alongZ;
		for (int uIndex = 0; uIndex < 16; uIndex++)
		{
			for (int vIndex = 0; vIndex < 16; vIndex++)
			{
				vector point = lPolygon.GetSamplePoint(
					(uIndex + 0.5) / 16,
					(vIndex + 0.5) / 16
				);
				if (!lPolygon.Contains(point))
					outside++;
				if (point[0] > 20)
					alongX++;
				if (point[2] > 20)
					alongZ++;
			}
		}
		state.Check(outside == 0 && alongX > 64 && alongZ > 64,
			string.Format(
				"polygon samples land inside both arms of a concave shape outside=%1 alongX=%2 alongZ=%3",
				outside,
				alongX,
				alongZ
			));

		// A few-metre L far from the world origin. Its area summed from raw
		// world coordinates in floats comes out negative, which turns the
		// triangulation inside out and puts samples in the notch.
		vector smallOrigin = Vector(10014.5, 0, 10261);
		array<vector> smallVertices = {
			smallOrigin,
			smallOrigin + Vector(3, 0, 0),
			smallOrigin + Vector(3, 0, 1),
			smallOrigin + Vector(1, 0, 1),
			smallOrigin + Vector(1, 0, 3),
			smallOrigin + Vector(0, 0, 3)
		};
		VDEP_PlayAreaPolygon smallPolygon = new VDEP_PlayAreaPolygon();
		smallPolygon.Configure(smallVertices);
		int inNotch;
		for (int smallU = 0; smallU < 16; smallU++)
		{
			for (int smallV = 0; smallV < 16; smallV++)
			{
				vector local = smallPolygon.GetSamplePoint(
					(smallU + 0.5) / 16,
					(smallV + 0.5) / 16
				) - smallOrigin;
				if (local[0] > 1.01 && local[2] > 1.01)
					inNotch++;
			}
		}
		state.Check(smallPolygon.IsValid() && inNotch == 0,
			string.Format(
				"a small concave polygon far from the origin samples inside its own outline inNotch=%1",
				inNotch
			));

		int firstSnapshot = polygon.GetSnapshotSerial();
		vertices[0] = Vector(-500, 0, -500);
		state.Check(polygon.Contains(Vector(-49, 0, -49)),
			"polygon owns a copy of configured vertices");
		polygon.Configure(vertices);
		state.Check(polygon.GetSnapshotSerial() > firstSnapshot,
			"polygon serial advances after configuration");

		array<vector> selfIntersecting = {
			Vector(-50, 0, -50),
			Vector(50, 0, 50),
			Vector(-50, 0, 50),
			Vector(50, 0, -50)
		};
		VDEP_PlayAreaPolygon invalid = new VDEP_PlayAreaPolygon();
		invalid.Configure(selfIntersecting);
		state.Check(!invalid.IsValid(),
			"polygon rejects self-intersection");
	}

	// Snapshot serials are how a caller detects that a held position may have
	// fallen outside a moved area, so a serial that fails to advance is a silent
	// staleness bug rather than a visible one.
	protected static void TestSnapshotSerials(VDEP_GeometryTestState state)
	{
		VDEP_PlayAreaCircle circle = MakeCircle(Vector(5, 0, 5), 100);
		int initial = circle.GetSnapshotSerial();

		circle.SetCentre(Vector(5, 0, 5));
		circle.SetRadius(100);
		state.Check(circle.GetSnapshotSerial() == initial, "serial ignores no-op writes");

		circle.SetCentre(Vector(6, 0, 5));
		state.Check(circle.GetSnapshotSerial() > initial, "serial advances on a centre change");

		int moved = circle.GetSnapshotSerial();
		circle.SetRadius(90);
		state.Check(circle.GetSnapshotSerial() > moved, "serial advances on a radius change");

		VDEP_PlayAreaRect rect = MakeRect(vector.Zero, 40, 10, 0);
		int rectInitial = rect.GetSnapshotSerial();
		rect.SetYaw(0);
		state.Check(rect.GetSnapshotSerial() == rectInitial, "rect serial ignores a no-op yaw");
		rect.SetYaw(45);
		state.Check(rect.GetSnapshotSerial() > rectInitial, "rect serial advances on a yaw change");

		VDEP_PlayAreaRect closing = MakeRect(vector.Zero, 40, 10, 0);
		int extentInitial = closing.GetSnapshotSerial();
		closing.SetHalfExtents(40, 10);
		state.Check(closing.GetSnapshotSerial() == extentInitial, "rect serial ignores no-op extents");
		closing.SetHalfExtents(40, 9);
		state.Check(closing.GetSnapshotSerial() > extentInitial, "rect serial advances on an extent change");
	}

	// ------------------------------------------------------------------
	// Areas are latched for the duration of a query.
	// ------------------------------------------------------------------

	protected static void TestAreaLatching(VDEP_GeometryTestState state)
	{
		// Latched: every read within the query answers from the snapshot, so
		// repeated calls to the area's own contract methods must all agree with
		// one fixed snapshot rather than with whatever the live centre currently
		// is by the time of the call.
		VDEP_TestDriftingArea latched = new VDEP_TestDriftingArea();
		latched.Configure(vector.Zero, 140, 3, true);
		latched.BeginQuery();

		VDEP_PlayAreaCircle snapshot = latched.BuildSnapshotArea();

		vector probeA = Vector(90, 0, 0);
		vector probeB = Vector(-120, 0, 40);
		state.Check(latched.Contains(probeA) == snapshot.Contains(probeA),
			"latched Contains agrees with the snapshot across repeated reads (a)");
		state.Check(latched.Contains(probeB) == snapshot.Contains(probeB),
			"latched Contains agrees with the snapshot across repeated reads (b)");
		state.CheckNear(latched.DistanceToEdge(probeA), snapshot.DistanceToEdge(probeA),
			VDEP_TEST_TOLERANCE, "latched DistanceToEdge agrees with the snapshot");
		state.Check(vector.DistanceXZ(latched.GetCentre(), snapshot.GetCentre()) <= VDEP_TEST_TOLERANCE,
			"latched GetCentre agrees with the snapshot");

		array<vector> latchedSamples = {};
		array<vector> snapshotSamples = {};
		latched.GetBoundarySamples(VDEP_TEST_BOUNDARY_SAMPLES, latchedSamples);
		snapshot.GetBoundarySamples(VDEP_TEST_BOUNDARY_SAMPLES, snapshotSamples);
		int sampleMismatches = 0;
		for (int i = 0; i < latchedSamples.Count() && i < snapshotSamples.Count(); i++)
		{
			if (vector.DistanceXZ(latchedSamples[i], snapshotSamples[i]) > VDEP_TEST_TOLERANCE)
				sampleMismatches++;
		}
		state.Check(sampleMismatches == 0,
			string.Format("latched boundary samples agree with the snapshot mismatches=%1", sampleMismatches));

		// BeginQuery should be the only read of live state a latched area makes.
		// Any other means part of the query saw something the rest did not.
		state.Check(latched.GetLiveReadCount() == 1,
			string.Format("latched area reads live state once reads=%1", latched.GetLiveReadCount()));

		// Negative control. The same area with latching disabled drifts on every
		// read, so the same style of repeated-read agreement must fail. Without
		// this, the case above could be passing because the assertions are
		// vacuous rather than because the latch works — and BeginQuery could be
		// deleted with the suite still green.
		VDEP_TestDriftingArea drifting = new VDEP_TestDriftingArea();
		drifting.Configure(vector.Zero, 140, 3, false);
		drifting.BeginQuery();

		// After BeginQuery places the live centre at x=3, consecutive reads place
		// it at x=6 and x=9. The same probe point is therefore exactly on the
		// first circle and outside the second — deterministic, not a coin flip.
		vector boundaryProbe = Vector(-134, 0, 0);
		bool firstContains = drifting.Contains(boundaryProbe);
		bool secondContains = drifting.Contains(boundaryProbe);
		state.Check(firstContains && !secondContains,
			"an unlatched area gives inconsistent answers for one position");
		state.CheckAtLeast(drifting.GetLiveReadCount(), 2,
			string.Format("an unlatched area is read repeatedly reads=%1", drifting.GetLiveReadCount()));

		// Re-latching must track live state rather than freezing on the first
		// snapshot, or a following area would stop following after one query.
		vector firstSnapshotCentre = snapshot.GetCentre();
		int firstSerial = latched.GetSnapshotSerial();
		latched.BeginQuery();

		VDEP_PlayAreaCircle relatched = latched.BuildSnapshotArea();
		state.Check(latched.GetSnapshotSerial() > firstSerial, "re-latching advances the serial");
		state.Check(vector.DistanceXZ(relatched.GetCentre(), firstSnapshotCentre) > 0,
			"re-latching picks up movement");
	}

	protected static void TestBatchPolicyAndCompatibility(
		VDEP_GeometryTestState state)
	{
		VDEP_SpawnBatchPolicy policy = VDEP_SpawnBatchPolicy.Default();
		state.Check(policy.IsValid(), "default batch policy is valid");
		policy.m_fMaximumMemberDistance = 1;
		policy.m_fMinimumMemberDistance = 2;
		state.Check(!policy.IsValid(),
			"batch policy rejects maximum spacing below authored minimum");

		VDEP_SpawnActorProfile profile = VDEP_SpawnActorProfile.Create(
			0.5,
			2,
			0.25,
			0.25,
			false
		);
		VDEP_TestBatchRollbackMaterializer materializer =
			new VDEP_TestBatchRollbackMaterializer();
		VDEP_SpawnRequest first = VDEP_SpawnRequest.Create(
			"batch-a",
			"arena",
			1,
			"A",
			profile,
			new VDEP_SpawnParticipantProvider(),
			materializer
		);
		VDEP_SpawnRequest second = VDEP_SpawnRequest.Create(
			"batch-b",
			"arena",
			1,
			"A",
			profile.CreateCopy(),
			new VDEP_SpawnParticipantProvider(),
			materializer
		);
		first.m_sBatchCompatibilityKey = "players";
		second.m_sBatchCompatibilityKey = "players";
		state.Check(VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"same-team requests with one materialization intent are compatible");
		first.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		second.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		state.Check(VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"frame pacing schedules atomic batches without splitting their members");
		first.m_ePacing = VDEP_ESpawnPacing.STANDARD;
		second.m_ePacing = VDEP_ESpawnPacing.STANDARD;
		first.m_bPlayerSpawnRequest = true;
		state.Check(!VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"player requests never share a batch with generic work");
		second.m_bPlayerSpawnRequest = true;
		second.m_sFairnessKey = "legacy-fairness-override";
		state.Check(VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"one team character queue batches independently of legacy fairness keys");
		first.m_bPlayerSpawnRequest = false;
		second.m_bPlayerSpawnRequest = false;
		second.m_sFairnessKey = "separate-fairness-group";
		state.Check(!VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"separate fairness groups never share one batch transaction");
		second.m_sFairnessKey = first.m_sFairnessKey;
		second.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		second.m_sRequiredPadKey = "required-pad";
		state.Check(!VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"automatic and exact-pad constraints never share a batch");
		second.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.AUTOMATIC;
		second.m_sRequiredPadKey = "";
		second.m_sBatchCompatibilityKey = "vehicle";
		state.Check(!VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"different materialization intent never shares a batch");
		second.m_sBatchCompatibilityKey = first.m_sBatchCompatibilityKey;
		second.m_bAIControlled = true;
		state.Check(!VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"human and AI-controlled requests never share a batch");
		first.m_bAIControlled = true;
		state.Check(VDEP_SpawnBatchMath.AreRequestsCompatible(first, second),
			"AI-controlled requests batch with each other");
		first.m_bAIControlled = false;
		second.m_bAIControlled = false;

		VDEP_SpawnRequest teamless = VDEP_SpawnRequest.CreateTeamless(
			"ffa",
			"arena",
			1,
			profile.CreateCopy(),
			new VDEP_SpawnParticipantProvider(),
			materializer
		);
		state.Check(!teamless.IsBatchCandidate(),
			"teamless requests bypass batching even with rollback support");

		array<ref VDEP_SpawnActorProfile> profiles = {};
		profiles.Insert(VDEP_SpawnActorProfile.Create(
			0.8, 2, 0.1, 0.4, false));
		profiles.Insert(VDEP_SpawnActorProfile.Create(
			0.7, 2, 0.1, 0.2, false));
		policy = VDEP_SpawnBatchPolicy.Default();
		policy.m_fMinimumMemberDistance = 1;
		state.CheckNear(
			VDEP_SpawnBatchMath.GetEffectiveMinimumSpacing(policy, profiles),
			1.9,
			0.001,
			"actor-cylinder floor raises configured batch minimum"
		);
	}

	protected static void TestBatchAdmissionAndFormation(
		VDEP_GeometryTestState state)
	{
		VDEP_SpawnBatchPolicy policy = VDEP_SpawnBatchPolicy.Default();
		policy.m_iMaximumBatchSize = 4;
		policy.m_iMaximumEligibleQueueTimeMs = 3000;
		state.CheckNear(
			VDEP_SpawnBatchMath.GetFixedDeadlineMs(1000, policy),
			4000,
			0.001,
			"first eligibility establishes a fixed batch deadline"
		);
		state.Check(!VDEP_SpawnBatchMath.ShouldRelease(2, 3999, 1000, policy),
			"partial batch waits before its fixed deadline");
		state.Check(VDEP_SpawnBatchMath.ShouldRelease(4, 1100, 1000, policy),
			"full batch releases before its deadline");
		state.Check(VDEP_SpawnBatchMath.ShouldRelease(2, 4000, 1000, policy),
			"partial batch releases at its original deadline");
		state.CheckNear(
			VDEP_SpawnBatchMath.GetFixedDeadlineMs(1000, policy, 0),
			1000,
			0.001,
			"a zero request override removes only its collection window"
		);
		state.Check(VDEP_SpawnBatchMath.ShouldRelease(
			1,
			1000,
			1000,
			policy,
			0
		), "an immediate request releases without filling the batch");

		VDEP_SpawnRequest immediate = VDEP_SpawnRequest.Create(
			"immediate-batch",
			"arena",
			1,
			"A",
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_TestBatchRollbackMaterializer()
		);
		immediate.m_iMaximumEligibleQueueTimeOverrideMs = 0;
		VDEP_SpawnRequest immediateCopy = immediate.CreateSubmissionCopy();
		state.Check(immediateCopy
			&& immediateCopy.m_iMaximumEligibleQueueTimeOverrideMs == 0,
			"submission copy preserves the request-local collection override");

		array<vector> positions;
		float enclosingRadius;
		state.Check(VDEP_SpawnBatchMath.BuildRingFormation(
			Vector(10, 0, 20),
			Vector(0, 0, 1),
			4,
			2,
			4,
			0,
			positions,
			enclosingRadius),
			"four-member compact ring can be planned");
		state.Check(positions.Count() == 4
			&& VDEP_SpawnBatchMath.ValidatePairwiseSpacing(positions, 2, 4),
			"ring respects pairwise minimum and maximum spacing");
		state.Check(!VDEP_SpawnBatchMath.BuildRingFormation(
			vector.Zero,
			Vector(0, 0, 1),
			8,
			2,
			3,
			0,
			positions,
			enclosingRadius),
			"formation rejects a maximum too small for the requested batch");

		array<vector> concaveVertices = {
			Vector(-8, 0, -8),
			Vector(8, 0, -8),
			Vector(8, 0, -2),
			Vector(2, 0, -2),
			Vector(2, 0, 8),
			Vector(-8, 0, 8)
		};
		VDEP_PlayAreaPolygon concave = new VDEP_PlayAreaPolygon();
		concave.Configure(concaveVertices);
		state.Check(VDEP_SpawnBatchMath.BuildRingFormation(
			Vector(-3, 0, 1),
			Vector(0, 0, 1),
			3,
			1.5,
			4,
			2,
			positions,
			enclosingRadius),
			"formation math supplies a concave-zone candidate");
		int outsideCount;
		foreach (vector position : positions)
		{
			if (!concave.Contains(position))
				outsideCount++;
		}
		state.Check(outsideCount == 0,
			"concave-zone formation validates every final member individually");
	}

	// ------------------------------------------------------------------
	// Fixtures and helpers
	// ------------------------------------------------------------------

	protected static VDEP_PlayAreaCircle MakeCircle(vector centre, float radius)
	{
		VDEP_PlayAreaCircle circle = new VDEP_PlayAreaCircle();
		circle.SetCentre(centre);
		circle.SetRadius(radius);
		return circle;
	}

	protected static VDEP_PlayAreaRect MakeRect(vector centre, float halfX, float halfZ, float yaw)
	{
		VDEP_PlayAreaRect rect = new VDEP_PlayAreaRect();
		rect.SetCentre(centre);
		rect.SetHalfExtents(halfX, halfZ);
		rect.SetYaw(yaw);
		return rect;
	}
}
