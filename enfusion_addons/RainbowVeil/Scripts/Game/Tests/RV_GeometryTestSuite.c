// Pure-maths fixtures for RV-SDF-001 and the deterministic core of RV-SDF-002.
// Call RV_GeometryTestSuite.RunAll() from a validation component once the
// RainbowVeil project has been registered through Workbench.

class RV_GeometryTestSurface : RV_SurfaceHeightSource
{
	override RV_SurfaceHeightSource CreateSnapshot()
	{
		RV_GeometryTestSurface snapshot = new RV_GeometryTestSurface();
		snapshot.MarkSnapshotReadOnly();
		return snapshot;
	}

	override float GetSurfaceY(float x, float z)
	{
		// A deliberately sloped surface so terrain-relative tests cannot pass by
		// accidentally treating the band as absolute.
		return 10 + (x * 0.5) - (z * 0.25);
	}
}

class RV_GeometryTestAliasedShape : RV_ZoneShape
{
	override RV_ZoneShape CreateSnapshot()
	{
		MarkSnapshotReadOnly();
		return this;
	}

	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(
		float minimumClearance = 0.01)
	{
		return RV_EPlayableInteriorStatus.PRESENT;
	}

	override float SignedDistance(vector position)
	{
		return vector.DistanceXZ(position, vector.Zero) - 10;
	}

	override float GetBoundingRadius()
	{
		return 10;
	}

	override bool IsValid()
	{
		return true;
	}
}

class RV_GeometryTestState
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
		PrintFormat(
			"RV_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}

	void CheckNear(float actual, float expected, float tolerance, string caseName)
	{
		Check(Math.AbsFloat(actual - expected) <= tolerance, string.Format(
			"%1 actual=%2 expected=%3 tolerance=%4",
			caseName,
			actual,
			expected,
			tolerance
		));
	}
}

class RV_GeometryTestSuite
{
	protected static const float RV_TEST_TOLERANCE = 0.001;

	static bool RunAll()
	{
		RV_GeometryTestState state = new RV_GeometryTestState();
		TestCircle(state);
		TestRectangle(state);
		TestPolygon(state);
		TestPathCorridor(state);
		TestComposition(state);
		TestSnapshotIsolation(state);
		TestVerticalExtent(state);
		TestRecovery(state);
		TestContiguity(state);
		TestBoundaryMarkerPositions(state);
		TestSmokeEmitterLayout(state);
		TestCurtainSmokePlacement(state);
		TestBoundaryInwardNormals(state);
		TestBoundaryCurtainGeometry(state);
		TestCaveProbeLayout(state);
		TestDenseCurtainLayoutCost(state);
		TestWallSkinGeometry(state);
		TestWallTopIsOneFlatPlane(state);
		TestTerrainGridCrossings(state);
		TestTravelTerrainCoverage(state);
		TestOuterCollisionSpan(state);
		TestZoneDistance(state);
		TestQuickRuleMappings(state);
		TestVehicleEffectsMapping(state);
		TestVehicleImpairmentMapping(state);
		TestSaintPierreRoofPairing(state);
		TestCollapsedArcRoofPairing(state);

		if (state.Failed == 0)
		{
			PrintFormat(
				"RV_TEST event=geometry_complete passed=%1 failed=%2",
				state.Passed,
				state.Failed,
				level: LogLevel.NORMAL
			);
		}
		else
		{
			PrintFormat(
				"RV_TEST event=geometry_complete passed=%1 failed=%2",
				state.Passed,
				state.Failed,
				level: LogLevel.ERROR
			);
		}
		return state.Failed == 0;
	}

	protected static void TestCircle(RV_GeometryTestState state)
	{
		RV_ZoneCircle circle = new RV_ZoneCircle();
		circle.Configure(Vector(10, 50, -5), 10);

		state.Check(circle.IsValid(), "circle valid");
		state.CheckNear(
			circle.SignedDistance(Vector(10, -100, -5)),
			-10,
			RV_TEST_TOLERANCE,
			"circle centre ignores altitude"
		);
		state.CheckNear(
			circle.SignedDistance(Vector(20, 50, -5)),
			0,
			RV_TEST_TOLERANCE,
			"circle boundary"
		);
		state.CheckNear(
			circle.SignedDistance(Vector(25, 50, -5)),
			5,
			RV_TEST_TOLERANCE,
			"circle exterior magnitude"
		);

		RV_ZoneCircle invalid = new RV_ZoneCircle();
		invalid.Configure(vector.Zero, 0);
		state.Check(!invalid.IsValid(), "circle rejects zero radius");
		state.Check(
			invalid.SignedDistance(vector.Zero) == float.MAX,
			"invalid circle fails closed"
		);
	}

	protected static void TestRectangle(RV_GeometryTestState state)
	{
		RV_ZoneRectangle rectangle = new RV_ZoneRectangle();
		rectangle.Configure(vector.Zero, 4, 2, 90);

		state.Check(rectangle.IsValid(), "rectangle valid");
		state.CheckNear(
			rectangle.SignedDistance(Vector(0, 0, 3)),
			-1,
			RV_TEST_TOLERANCE,
			"yawed rectangle interior"
		);
		state.CheckNear(
			rectangle.SignedDistance(Vector(0, 0, 4)),
			0,
			RV_TEST_TOLERANCE,
			"yawed rectangle boundary"
		);
		state.CheckNear(
			rectangle.SignedDistance(Vector(3, 0, 5)),
			Math.Sqrt(2),
			RV_TEST_TOLERANCE,
			"yawed rectangle corner magnitude"
		);

		RV_ZoneRectangle invalid = new RV_ZoneRectangle();
		invalid.Configure(vector.Zero, 4, 0);
		state.Check(!invalid.IsValid(), "rectangle rejects zero extent");
		state.Check(
			invalid.SignedDistance(vector.Zero) == float.MAX,
			"invalid rectangle fails closed"
		);
	}

	protected static void TestPolygon(RV_GeometryTestState state)
	{
		RV_ZonePolygon square = MakeSquare(0, 0, 10);
		state.Check(square.IsValid(), "polygon square valid");
		state.CheckNear(
			square.SignedDistance(Vector(5, 0, 5)),
			-5,
			RV_TEST_TOLERANCE,
			"polygon centre magnitude"
		);
		state.CheckNear(
			square.SignedDistance(Vector(10, 0, 5)),
			0,
			RV_TEST_TOLERANCE,
			"polygon edge"
		);
		state.CheckNear(
			square.SignedDistance(Vector(13, 0, 9)),
			3,
			RV_TEST_TOLERANCE,
			"polygon exterior magnitude"
		);

		array<vector> tooFew = {
			Vector(0, 0, 0),
			Vector(1, 0, 0)
		};
		RV_ZonePolygon degenerate = new RV_ZonePolygon();
		degenerate.Configure(tooFew);
		state.Check(!degenerate.IsValid(), "polygon rejects fewer than three vertices");

		array<vector> bowTiePoints = {
			Vector(0, 0, 0),
			Vector(10, 0, 10),
			Vector(2, 0, 8),
			Vector(8, 0, -1)
		};
		RV_ZonePolygon bowTie = new RV_ZonePolygon();
		bowTie.Configure(bowTiePoints);
		state.Check(!bowTie.IsValid(), "polygon rejects self intersection");

		// A notch whose tip rests on the opposite edge without crossing it.
		array<vector> touchingPoints = {
			Vector(0, 0, 0),
			Vector(10, 0, 0),
			Vector(10, 0, 10),
			Vector(6, 0, 10),
			Vector(5, 0, 0),
			Vector(4, 0, 10),
			Vector(0, 0, 10)
		};
		RV_ZonePolygon touching = new RV_ZonePolygon();
		touching.Configure(touchingPoints);
		state.Check(!touching.IsValid(), "polygon rejects a vertex touching a non-adjacent edge");

		array<vector> strip = {
			"12893.2568 0 14037.7715", "13038.7217 0 14132.8682", "13038.6719 0 14132.9434",
			"13038.6230 0 14133.0195", "13038.5742 0 14133.0947", "13038.5244 0 14133.1699",
			"12893.0596 0 14038.0732", "12893.1094 0 14037.9980", "12893.1582 0 14037.9219",
			"12893.2070 0 14037.8467"
		};
		RV_ZonePolygon narrow = new RV_ZonePolygon();
		narrow.Configure(strip);
		vector query = "12992.5205 0 14102.8799";
		float coldDistance = narrow.CreateSnapshot().SignedDistance(query);
		narrow.SignedDistance("12992.5264 0 14102.8711");
		state.Check(narrow.IsValid() && narrow.SignedDistance(query) == coldDistance,
			"polygon distance across a narrow strip is independent of the previous query");
	}

	protected static void TestPathCorridor(RV_GeometryTestState state)
	{
		array<vector> outline = {};
		string failure;
		array<vector> straight = {Vector(0, 0, 0), Vector(0, 0, 100)};
		state.Check(RV_PathCorridor.Build(straight, 10, 5, 2, outline, failure) && outline.Count() == 4,
			"path corridor of a straight line is a rectangle");
		RV_ZonePolygon rectangle = new RV_ZonePolygon();
		rectangle.Configure(outline);
		state.CheckNear(rectangle.SignedDistance(Vector(0, 0, 50)), -10, RV_TEST_TOLERANCE, "path corridor walls stand half width from the line");
		state.CheckNear(rectangle.SignedDistance(Vector(0, 0, -4)), 4, RV_TEST_TOLERANCE, "path corridor end is flat at the first point");

		array<vector> bend = {Vector(0, 0, 0), Vector(0, 0, 100), Vector(100, 0, 100)};
		state.Check(RV_PathCorridor.Build(bend, 10, 5, 2, outline, failure), "path corridor builds a right-angle bend");
		RV_ZonePolygon corner = new RV_ZonePolygon();
		corner.Configure(outline);
		state.Check(corner.IsValid(), "path corridor bend is a valid polygon");
		state.CheckNear(corner.SignedDistance(Vector(50, 0, 100)), -10, RV_TEST_TOLERANCE, "path corridor follows the line after the bend");
		state.CheckNear(corner.SignedDistance(Vector(-7.071, 0, 107.071)), 0, 0.01, "path corridor wall is an arc at half width outside a bend");
		state.CheckNear(corner.SignedDistance(Vector(-10, 0, 110)), 4.142, 0.01, "path corridor outside corner reaches no farther than half width");

		array<vector> tightBend = {Vector(0, 0, 0), Vector(0, 0, 60), Vector(60, 0, 60)};
		state.Check(RV_PathCorridor.Build(tightBend, 50, 10, 2, outline, failure), "path corridor builds a bend tighter than half width");
		RV_ZonePolygon cutCorner = new RV_ZonePolygon();
		cutCorner.Configure(outline);
		state.Check(cutCorner.IsValid(), "path corridor tight bend is a valid polygon");
		state.CheckNear(cutCorner.SignedDistance(Vector(50, 0, 10)), 0, 0.01, "path corridor tight bend's inside wall cuts the corner");

		// Legs 80 m apart whose outer walls need 2 m each: every wall keeps that, half the snap gap and its margin.
		array<vector> hairpin = {Vector(0, 0, 400), Vector(0, 0, 0), Vector(80, 0, 0), Vector(80, 0, 400)};
		state.Check(RV_PathCorridor.Build(hairpin, 50, 10, 2, outline, failure), "path corridor builds a hairpin narrower than its walls");
		RV_ZonePolygon legs = new RV_ZonePolygon();
		legs.Configure(outline);
		state.Check(legs.IsValid(), "path corridor hairpin is a valid polygon");
		state.CheckNear(legs.SignedDistance(Vector(40, 0, 200)), 2.55, 0.01, "path corridor walls stop short of the midline between two stretches");
		state.CheckNear(legs.SignedDistance(Vector(20, 0, 200)), -17.45, 0.01, "path corridor keeps each stretch its share of the room");
		// The corners of a hairpin average to a point in the gap, outside the zone.
		state.Check(legs.HasPlayableInterior(), "path corridor hairpin has a playable interior");
		array<vector> reversedOutline = {};
		for (int corridorPoint = outline.Count() - 1; corridorPoint >= 0; corridorPoint--)
			reversedOutline.Insert(outline[corridorPoint]);
		RV_ZonePolygon reversedLegs = new RV_ZonePolygon();
		reversedLegs.Configure(reversedOutline);
		state.Check(reversedLegs.HasPlayableInterior(), "path corridor hairpin has a playable interior in either winding");

		// A 10 m outer wall offset does not fit in the 5.1 m between the legs: the two outer walls snap together.
		array<vector> legSegments = {};
		legs.GetStraightBoundarySegments(legSegments);
		array<vector> outerWall = {};
		int fallbackCorners;
		state.Check(!RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(legs, legSegments, 10, outerWall, fallbackCorners),
			"outer wall at its full offset does not fit between two close stretches");
		state.Check(RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(legs, legSegments, 10, outerWall, fallbackCorners, 2),
			"outer walls of two close stretches snap together");
		RV_LoopSegmentIndex snapped = RV_LoopSegmentIndex.FromLoop(outerWall);
		state.Check(snapped && snapped.IsPointInside(Vector(39.9, 0, 200)) && !snapped.IsPointInside(Vector(40, 0, 200))
			&& snapped.IsPointInside(Vector(40.1, 0, 200)), "snapped outer walls stand 0.1 m apart in the middle");
		state.Check(snapped && snapped.IsPointInside(Vector(-59, 0, 200)) && !snapped.IsPointInside(Vector(-61, 0, 200)),
			"snapped outer wall keeps its full offset where there is room");

		array<vector> closeHairpin = {Vector(0, 0, 400), Vector(0, 0, 0), Vector(20, 0, 0), Vector(20, 0, 400)};
		state.Check(!RV_PathCorridor.Build(closeHairpin, 50, 10, 2, outline, failure)
			&& failure == "path_stretches_too_close:points_0_1_and_2_3:world=<0,0,399.95>",
			"path corridor rejects stretches closer than the minimums allow");

		// A bay 40 m to one side of a 25 m corridor adds a strip out to 8 m past the bay.
		array<vector> lane = {Vector(0, 0, 0), Vector(0, 0, 300)};
		state.Check(RV_PathCorridor.Build(lane, 25, 5, 2, outline, failure)
			&& RV_PathCorridor.AddBay(outline, lane, Vector(40, 0, 150), 8, failure) && outline.Count() == 8, "path bay joins the outline");
		RV_ZonePolygon withBay = new RV_ZonePolygon();
		withBay.Configure(outline);
		state.Check(withBay.IsValid(), "path corridor with a bay is a valid polygon");
		state.CheckNear(withBay.SignedDistance(Vector(40, 0, 150)), -8, 0.01, "path bay has its half width of room on every side");
		state.CheckNear(withBay.SignedDistance(Vector(49, 0, 150)), 1, 0.01, "path bay ends its half width past its position");
		state.Check(RV_PathCorridor.Build(lane, 25, 5, 2, outline, failure)
			&& RV_PathCorridor.AddBay(outline, lane, Vector(10, 0, 150), 8, failure) && outline.Count() == 4,
			"path bay inside the corridor changes nothing");
		// Beside an end of the line the strip's near edge crosses the flat wall there.
		state.Check(RV_PathCorridor.Build(lane, 25, 5, 2, outline, failure)
			&& RV_PathCorridor.AddBay(outline, lane, Vector(45, 0, 296), 8, failure) && outline.Count() == 8,
			"path bay beside an end of the line joins the outline");
		RV_ZonePolygon besideEnd = new RV_ZonePolygon();
		besideEnd.Configure(outline);
		state.CheckNear(besideEnd.SignedDistance(Vector(10, 0, 302)), -2, 0.01, "path bay beside an end of the line reaches past that end");
		state.Check(RV_PathCorridor.Build(lane, 25, 5, 2, outline, failure)
			&& RV_PathCorridor.AddBay(outline, lane, Vector(0, 0, 340), 30, failure) && outline.Count() == 8,
			"path bay wider than the path joins past its end");
		RV_ZonePolygon pastEnd = new RV_ZonePolygon();
		pastEnd.Configure(outline);
		state.CheckNear(pastEnd.SignedDistance(Vector(28, 0, 320)), -2, 0.01, "path bay past an end keeps its own half width");
	}

	protected static void TestComposition(RV_GeometryTestState state)
	{
		RV_ZoneCircle left = new RV_ZoneCircle();
		left.Configure(Vector(-4, 0, 0), 6);
		RV_ZoneCircle right = new RV_ZoneCircle();
		right.Configure(Vector(4, 0, 0), 6);

		RV_ZoneUnion unionShape = new RV_ZoneUnion();
		unionShape.Configure(left, right);
		state.Check(unionShape.Contains(vector.Zero), "union contains overlap");
		state.CheckNear(
			unionShape.SignedDistance(vector.Zero),
			-2,
			RV_TEST_TOLERANCE,
			"union overlap magnitude is conservative"
		);
		state.CheckNear(
			unionShape.SignedDistance(Vector(0, 0, 8)),
			Math.Sqrt(80) - 6,
			RV_TEST_TOLERANCE,
			"union exterior exact"
		);

		RV_ZoneIntersection intersectionShape = new RV_ZoneIntersection();
		intersectionShape.Configure(left, right);
		state.Check(
			!intersectionShape.HasOrderedBoundaryLoop(),
			"composed boundary samples do not claim connected-loop topology"
		);
		state.Check(intersectionShape.Contains(vector.Zero), "intersection contains lens");
		state.Check(!intersectionShape.Contains(Vector(-5, 0, 0)), "intersection clips lobe");

		RV_ZoneCircle outer = new RV_ZoneCircle();
		outer.Configure(vector.Zero, 10);
		RV_ZoneCircle hole = new RV_ZoneCircle();
		hole.Configure(vector.Zero, 3);
		RV_ZoneSubtraction subtraction = new RV_ZoneSubtraction();
		subtraction.Configure(outer, hole);
		state.Check(!subtraction.Contains(vector.Zero), "subtraction removes hole");
		state.Check(subtraction.Contains(Vector(5, 0, 0)), "subtraction retains ring");
		state.Check(!subtraction.Contains(Vector(12, 0, 0)), "subtraction retains outer bound");

		vector recovery;
		state.Check(
			subtraction.FindNearestInterior(vector.Zero, 1, recovery),
			"subtraction recovers from symmetric hole"
		);
		state.Check(
			subtraction.SignedDistance(recovery) <= -0.95,
			"subtraction recovery has clearance"
		);
		state.Check(
			intersectionShape.HasPlayableInterior(1),
			"intersection finds a conservative playable witness"
		);
		state.Check(
			subtraction.HasPlayableInterior(1),
			"subtraction finds a conservative playable witness"
		);

		RV_ZoneCircle covered = new RV_ZoneCircle();
		covered.Configure(vector.Zero, 5);
		RV_ZoneCircle covering = new RV_ZoneCircle();
		covering.Configure(vector.Zero, 10);
		RV_ZoneSubtraction emptySubtraction = new RV_ZoneSubtraction();
		emptySubtraction.Configure(covered, covering);
		state.Check(
			!emptySubtraction.HasPlayableInterior(0.5),
			"covering circle proves a subtraction has no playable interior"
		);
	}

	protected static void TestSnapshotIsolation(RV_GeometryTestState state)
	{
		RV_ZoneCircle sourceCircle = new RV_ZoneCircle();
		sourceCircle.Configure(vector.Zero, 10);
		state.Check(
			sourceCircle.HasOrderedBoundaryLoop(),
			"circle advertises ordered closed boundary topology"
		);
		RV_ZoneCircle circleSnapshot = RV_ZoneCircle.Cast(
			sourceCircle.CreateSnapshot()
		);
		state.Check(
			circleSnapshot && circleSnapshot.IsSnapshotReadOnly(),
			"circle snapshot is detached and read only"
		);
		sourceCircle.Configure(Vector(100, 0, 0), 2);
		state.CheckNear(
			circleSnapshot.SignedDistance(vector.Zero),
			-10,
			RV_TEST_TOLERANCE,
			"circle snapshot ignores later source mutation"
		);
		circleSnapshot.Configure(Vector(200, 0, 0), 1);
		state.CheckNear(
			circleSnapshot.SignedDistance(vector.Zero),
			-10,
			RV_TEST_TOLERANCE,
			"circle snapshot rejects mutation through concrete cast"
		);
		RV_ZoneQuery unsafeQuery = new RV_ZoneQuery(sourceCircle, 1);
		state.Check(
			!unsafeQuery.IsValid(),
			"query rejects a mutable shape masquerading as a snapshot"
		);
		RV_ZoneQuery safeQuery = new RV_ZoneQuery(circleSnapshot, 2);
		state.Check(
			safeQuery.IsValid(),
			"query accepts a frozen detached snapshot"
		);

		RV_ZonePolygon sourcePolygon = MakeSquare(0, 0, 10);
		RV_ZonePolygon polygonSnapshot = RV_ZonePolygon.Cast(
			sourcePolygon.CreateSnapshot()
		);
		array<vector> movedVertices = {
			Vector(100, 0, 100),
			Vector(110, 0, 100),
			Vector(110, 0, 110),
			Vector(100, 0, 110)
		};
		bool previouslyInside = sourcePolygon.Contains(Vector(5, 0, 5));
		sourcePolygon.Configure(movedVertices);
		state.Check(previouslyInside && !sourcePolygon.Contains(Vector(5, 0, 5)),
			"polygon rechecks the same position after its outline moves");
		state.Check(
			polygonSnapshot.Contains(Vector(5, 0, 5)),
			"polygon snapshot owns a deep vertex copy"
		);
		state.CheckNear(
			polygonSnapshot.GetBoundaryLength(),
			40,
			RV_TEST_TOLERANCE,
			"polygon snapshot retains its compiled perimeter"
		);

		RV_ZoneCircle left = new RV_ZoneCircle();
		left.Configure(Vector(-4, 0, 0), 6);
		RV_ZoneCircle right = new RV_ZoneCircle();
		right.Configure(Vector(4, 0, 0), 6);
		RV_ZoneUnion sourceUnion = new RV_ZoneUnion();
		sourceUnion.Configure(left, right);
		RV_ZoneUnion unionSnapshot = RV_ZoneUnion.Cast(
			sourceUnion.CreateSnapshot()
		);
		left.Configure(Vector(-100, 0, 0), 1);
		right.Configure(Vector(100, 0, 0), 1);
		state.Check(
			unionSnapshot.Contains(vector.Zero),
			"composition snapshot recursively detaches both operands"
		);
		RV_GeometryTestAliasedShape aliasedCompositionChild =
			new RV_GeometryTestAliasedShape();
		RV_ZoneUnion unsafeUnion = new RV_ZoneUnion();
		unsafeUnion.Configure(aliasedCompositionChild, right);
		RV_ZoneShape unsafeUnionSnapshot = unsafeUnion.CreateSnapshot();
		state.Check(
			unsafeUnionSnapshot && !unsafeUnionSnapshot.IsValid(),
			"composition snapshot rejects an aliased child"
		);

		RV_ZoneCircle verticalFootprint = new RV_ZoneCircle();
		verticalFootprint.Configure(vector.Zero, 10);
		RV_VerticalZoneShape vertical = new RV_VerticalZoneShape();
		vertical.ConfigureAbsolute(verticalFootprint, 0, 10);
		vertical.BeginQuery();
		int verticalSerial = vertical.GetSnapshotSerial();
		verticalFootprint.Configure(Vector(50, 0, 0), 10);
		vertical.BeginQuery();
		state.Check(
			vertical.GetSnapshotSerial() == verticalSerial + 1,
			"vertical wrapper increments instead of summing child revisions"
		);
		RV_VerticalZoneShape verticalSnapshot = RV_VerticalZoneShape.Cast(
			vertical.CreateSnapshot()
		);
		verticalFootprint.Configure(Vector(100, 0, 0), 2);
		state.Check(
			verticalSnapshot.Contains(Vector(50, 5, 0)),
			"vertical snapshot deeply detaches its horizontal child"
		);
		RV_GeometryTestAliasedShape aliasedVerticalChild =
			new RV_GeometryTestAliasedShape();
		RV_VerticalZoneShape unsafeVertical = new RV_VerticalZoneShape();
		unsafeVertical.ConfigureUnbounded(aliasedVerticalChild);
		RV_ZoneShape unsafeVerticalSnapshot = unsafeVertical.CreateSnapshot();
		state.Check(
			unsafeVerticalSnapshot && !unsafeVerticalSnapshot.IsValid(),
			"vertical snapshot rejects an aliased child"
		);
	}

	protected static void TestVerticalExtent(RV_GeometryTestState state)
	{
		RV_ZoneCircle footprint = new RV_ZoneCircle();
		footprint.Configure(vector.Zero, 10);

		RV_VerticalZoneShape absolute = new RV_VerticalZoneShape();
		absolute.ConfigureAbsolute(footprint, 0, 10);
		state.CheckNear(
			absolute.SignedDistance(Vector(0, 12, 0)),
			2,
			RV_TEST_TOLERANCE,
			"absolute band above"
		);
		state.CheckNear(
			absolute.SignedDistance(Vector(12, 12, 0)),
			Math.Sqrt(8),
			RV_TEST_TOLERANCE,
			"absolute band diagonal exterior"
		);
		state.CheckNear(
			absolute.SignedDistance(Vector(0, 5, 0)),
			-5,
			RV_TEST_TOLERANCE,
			"absolute band interior nearest boundary"
		);

		RV_GeometryTestSurface surface = new RV_GeometryTestSurface();
		RV_VerticalZoneShape terrainRelative = new RV_VerticalZoneShape();
		terrainRelative.ConfigureTerrainRelative(footprint, 2, 3, surface);
		state.CheckNear(
			terrainRelative.SignedDistance(Vector(4, 16, 0)),
			1,
			RV_TEST_TOLERANCE,
			"terrain relative follows slope"
		);
		state.Check(
			terrainRelative.Contains(Vector(4, 14, 0)),
			"terrain relative contains in band"
		);
		RV_VerticalZoneShape terrainSnapshot = RV_VerticalZoneShape.Cast(
			terrainRelative.CreateSnapshot()
		);
		state.Check(
			terrainSnapshot && terrainSnapshot.IsValid()
				&& terrainSnapshot.IsSnapshotReadOnly(),
			"terrain-relative snapshot freezes its height source"
		);

		RV_SurfaceHeightSource unsafeSurface = new RV_SurfaceHeightSource();
		RV_VerticalZoneShape unsafeTerrain = new RV_VerticalZoneShape();
		unsafeTerrain.ConfigureTerrainRelative(footprint, 2, 3, unsafeSurface);
		RV_ZoneShape unsafeTerrainSnapshot = unsafeTerrain.CreateSnapshot();
		state.Check(
			unsafeTerrainSnapshot && !unsafeTerrainSnapshot.IsValid(),
			"terrain-relative snapshot rejects an unfrozen height source"
		);

		RV_VerticalZoneShape missingSurface = new RV_VerticalZoneShape();
		missingSurface.ConfigureTerrainRelative(footprint, 2, 3, null);
		state.Check(
			!missingSurface.IsValid(),
			"terrain relative requires height source"
		);

		RV_VerticalZoneShape unbounded = new RV_VerticalZoneShape();
		unbounded.ConfigureUnbounded(footprint);
		state.CheckNear(
			unbounded.SignedDistance(Vector(0, 100000, 0)),
			-10,
			RV_TEST_TOLERANCE,
			"unbounded ignores altitude"
		);
	}

	protected static void TestRecovery(RV_GeometryTestState state)
	{
		vector recovery;

		RV_ZoneCircle circle = new RV_ZoneCircle();
		circle.Configure(vector.Zero, 10);
		state.Check(
			circle.FindNearestInterior(Vector(20, 7, 0), 2, recovery),
			"circle recovery succeeds"
		);
		state.CheckNear(
			circle.SignedDistance(recovery),
			-2,
			RV_TEST_TOLERANCE,
			"circle recovery clearance"
		);
		state.CheckNear(recovery[1], 7, RV_TEST_TOLERANCE, "circle recovery preserves Y");

		RV_ZonePolygon square = MakeSquare(0, 0, 10);
		state.Check(
			square.FindNearestInterior(Vector(12, 0, 12), 1, recovery),
			"polygon corner recovery succeeds"
		);
		state.Check(
			square.SignedDistance(recovery) <= -0.95,
			"polygon recovery has clearance"
		);

		// A rounded arena outline has hundreds of vertices. Recovery from
		// outside and from the boundary must still land on the nearest inset
		// point and must not scale with the square of the vertex count: the
		// every-edge search cost up to 2.7 s per call on a 267-vertex outline.
		// Queries aim at edge midpoints; a query aimed exactly at a vertex has
		// no edge-normal offset clearing both neighbours and resolves through
		// the coarser centre walk by design.
		array<vector> denseVertices = {};
		for (int denseIndex = 0; denseIndex < 300; denseIndex++)
		{
			float denseAngle = denseIndex * Math.PI2 / 300;
			denseVertices.Insert(Vector(
				Math.Cos(denseAngle) * 200,
				0,
				Math.Sin(denseAngle) * 200
			));
		}
		RV_ZonePolygon densePolygon = new RV_ZonePolygon();
		densePolygon.Configure(denseVertices);
		float midEdgeAngle = Math.PI / 300;
		float boundaryAngle = midEdgeAngle + Math.PI * 0.5;
		int denseStartedAt = System.GetTickCount();
		vector denseOutside;
		bool recoveredOutside = densePolygon.FindNearestInterior(
				Vector(Math.Cos(midEdgeAngle) * 400, 0, Math.Sin(midEdgeAngle) * 400),
				5,
				denseOutside
			)
			&& densePolygon.SignedDistance(denseOutside) <= -4.95
			&& vector.DistanceXZ(
				denseOutside,
				Vector(Math.Cos(midEdgeAngle) * 195, 0, Math.Sin(midEdgeAngle) * 195)
			) < 2;
		vector denseBoundary;
		bool recoveredBoundary = densePolygon.FindNearestInterior(
				Vector(Math.Cos(boundaryAngle) * 199.99, 0, Math.Sin(boundaryAngle) * 199.99),
				5,
				denseBoundary
			)
			&& densePolygon.SignedDistance(denseBoundary) <= -4.95
			&& vector.DistanceXZ(
				denseBoundary,
				Vector(Math.Cos(boundaryAngle) * 195, 0, Math.Sin(boundaryAngle) * 195)
			) < 2;
		int denseElapsedMs = System.GetTickCount() - denseStartedAt;
		state.Check(
			recoveredOutside && recoveredBoundary,
			string.Format(
				"dense polygon recovers the nearest inset point from outside and from the boundary (elapsedMs=%1)",
				denseElapsedMs
			)
		);

		RV_ZoneCircle farOuter = new RV_ZoneCircle();
		farOuter.Configure(vector.Zero, 10);
		RV_ZoneCircle farHole = new RV_ZoneCircle();
		farHole.Configure(vector.Zero, 3);
		RV_ZoneSubtraction farRing = new RV_ZoneSubtraction();
		farRing.Configure(farOuter, farHole);
		state.Check(
			farRing.FindNearestInterior(Vector(1000, 0, 0), 1, recovery),
			"composition recovery reaches an interior from far outside"
		);
		state.Check(
			farRing.SignedDistance(recovery) <= -0.95,
			"far composition recovery retains requested clearance"
		);

		RV_ZoneCircle smallFootprint = new RV_ZoneCircle();
		smallFootprint.Configure(vector.Zero, 2);
		RV_VerticalZoneShape tallRecovery = new RV_VerticalZoneShape();
		tallRecovery.ConfigureAbsolute(smallFootprint, 0, 10);
		state.Check(
			tallRecovery.FindNearestInterior(Vector(0, 1000, 0), 0.5, recovery),
			"vertical recovery budget accounts for distant altitude"
		);
		state.Check(
			tallRecovery.SignedDistance(recovery) <= -0.45,
			"far vertical recovery retains requested clearance"
		);
	}

	protected static void TestContiguity(RV_GeometryTestState state)
	{
		RV_ZoneCircle one = new RV_ZoneCircle();
		one.Configure(vector.Zero, 10);
		RV_ContiguityReport oneReport = RV_ContiguityChecker.Check(one, 1, 2);
		state.Check(
			oneReport.Succeeded,
			string.Format(
				"contiguity single succeeds error=%1",
				oneReport.Error
			)
		);
		state.Check(oneReport.GetComponentCount() == 1, "contiguity single component");
		if (oneReport.GetComponentCount() > 0)
		{
			state.Check(
				oneReport.Regions[0].DeepestInteriorDepth >= 9,
				"contiguity deepest point"
			);
		}
		RV_GeometryTestSurface terrainSurface =
			new RV_GeometryTestSurface();
		RV_VerticalZoneShape terrainRelative =
			new RV_VerticalZoneShape();
		terrainRelative.ConfigureTerrainRelative(
			one,
			0.5,
			0.5,
			terrainSurface
		);
		RV_ContiguityReport terrainReport = RV_ContiguityChecker.Check(
			terrainRelative,
			1,
			0
		);
		state.Check(
			terrainReport.Succeeded
				&& terrainReport.GetComponentCount() == 1,
			"terrain-relative contiguity samples each vertical column"
		);
		if (terrainReport.GetComponentCount() > 0
			&& oneReport.GetComponentCount() > 0)
		{
			state.Check(
				terrainReport.Regions[0].CellCount
					== oneReport.Regions[0].CellCount,
				"terrain-relative contiguity preserves the horizontal footprint"
			);
		}

		RV_ZoneCircle left = new RV_ZoneCircle();
		left.Configure(Vector(-20, 0, 0), 5);
		RV_ZoneCircle right = new RV_ZoneCircle();
		right.Configure(Vector(20, 0, 0), 5);
		RV_ZoneUnion disjoint = new RV_ZoneUnion();
		disjoint.Configure(left, right);
		RV_ContiguityReport disjointReport = RV_ContiguityChecker.Check(
			disjoint,
			1,
			0
		);
		state.Check(disjointReport.Succeeded, "contiguity disjoint succeeds");
		state.Check(
			disjointReport.GetComponentCount() == 2,
			"contiguity detects two islands"
		);

		RV_ZoneCircle narrow = new RV_ZoneCircle();
		narrow.Configure(vector.Zero, 1);
		RV_ContiguityReport narrowReport = RV_ContiguityChecker.Check(
			narrow,
			0.25,
			2
		);
		state.Check(narrowReport.Succeeded, "contiguity narrow succeeds");
		if (narrowReport.GetComponentCount() > 0)
		{
			state.Check(
				narrowReport.Regions[0].IsBelowMinimumDepth,
				"contiguity flags shallow region"
			);
		}

		RV_ZoneCircle emptyLeft = new RV_ZoneCircle();
		emptyLeft.Configure(Vector(-20, 0, 0), 5);
		RV_ZoneCircle emptyRight = new RV_ZoneCircle();
		emptyRight.Configure(Vector(20, 0, 0), 5);
		RV_ZoneIntersection emptyIntersection = new RV_ZoneIntersection();
		emptyIntersection.Configure(emptyLeft, emptyRight);
		state.Check(
			!emptyIntersection.HasPlayableInterior(),
			"disjoint intersection proves it has no playable interior"
		);
		RV_ContiguityReport emptyReport = RV_ContiguityChecker.Check(
			emptyIntersection,
			1,
			0
		);
		state.Check(
			!emptyReport.Succeeded,
			"contiguity fails when no playable cells are rasterized"
		);
		state.Check(
			emptyReport.GetComponentCount() == 0 && !emptyReport.Error.IsEmpty(),
			"zero-interior contiguity reports an actionable error"
		);

		RV_GeometryTestAliasedShape unsafeSource =
			new RV_GeometryTestAliasedShape();
		RV_ContiguityReport unsafeReport = RV_ContiguityChecker.Check(
			unsafeSource,
			1,
			0
		);
		state.Check(
			!unsafeReport.Succeeded && !unsafeReport.Error.IsEmpty(),
			"contiguity rejects an aliased mutable snapshot source"
		);
	}

	protected static void TestBoundaryMarkerPositions(RV_GeometryTestState state)
	{
		RV_ZoneCircle circle = new RV_ZoneCircle();
		circle.Configure(vector.Zero, 10);
		array<vector> circleMarkers = {};
		circle.GetBoundaryMarkerPositions(25, circleMarkers);
		state.Check(
			circleMarkers.Count() == 3,
			"circle marker spacing covers perimeter"
		);
		state.CheckNear(
			circle.GetConstantBoundaryRadius(),
			10,
			RV_TEST_TOLERANCE,
			"circle exposes its radius for smoke curvature warnings"
		);

		RV_ZonePolygon square = MakeSquare(0, 0, 10);
		array<vector> squareMarkers = {};
		square.GetBoundaryMarkerPositions(25, squareMarkers);
		state.Check(
			squareMarkers.Count() == 4,
			"polygon marker fitting guarantees every edge"
		);

		array<vector> fittedSquareMarkers = {};
		square.GetBoundaryMarkerPositions(3, fittedSquareMarkers);
		state.Check(
			fittedSquareMarkers.Count() == 16,
			"polygon marker fitting derives count from each edge length"
		);
		state.CheckNear(
			fittedSquareMarkers[0][0],
			1.25,
			RV_TEST_TOLERANCE,
			"polygon marker cell is centred on its edge"
		);
		state.CheckNear(
			fittedSquareMarkers[0][2],
			0,
			RV_TEST_TOLERANCE,
			"polygon marker remains on its edge"
		);
		array<vector> squareSegments = {};
		square.GetStraightBoundarySegments(squareSegments);
		state.Check(
			squareSegments.Count() == 8,
			"polygon exposes four start/end edge pairs for corner smoke"
		);
		state.CheckNear(
			vector.DistanceXZ(squareSegments[0], squareSegments[1]),
			10,
			RV_TEST_TOLERANCE,
			"polygon corner-smoke edge pair preserves authored length"
		);

		RV_ZoneRectangle rectangle = new RV_ZoneRectangle();
		rectangle.Configure(vector.Zero, 5, 10);
		array<vector> rectangleMarkers = {};
		rectangle.GetBoundaryMarkerPositions(6, rectangleMarkers);
		state.Check(
			rectangleMarkers.Count() == 12,
			"rectangle marker fitting derives count per unequal edge"
		);
		array<float> rectangleEdgeLengths = {};
		rectangle.GetStraightBoundaryEdgeLengths(rectangleEdgeLengths);
		state.Check(
			rectangleEdgeLengths.Count() == 4,
			"rectangle exposes four straight edges for smoke validation"
		);
		state.CheckNear(
			rectangleEdgeLengths[0],
			10,
			RV_TEST_TOLERANCE,
			"rectangle reports first edge length"
		);
		state.CheckNear(
			rectangleEdgeLengths[1],
			20,
			RV_TEST_TOLERANCE,
			"rectangle reports unequal second edge length"
		);
		array<vector> rectangleSegments = {};
		rectangle.GetStraightBoundarySegments(rectangleSegments);
		state.Check(
			rectangleSegments.Count() == 8,
			"rectangle exposes four start/end edge pairs for corner smoke"
		);
		state.CheckNear(
			vector.DistanceXZ(rectangleSegments[2], rectangleSegments[3]),
			20,
			RV_TEST_TOLERANCE,
			"rectangle corner-smoke edge pair preserves unequal side"
		);

		array<vector> shortEdgeVertices = {
			Vector(0, 0, 0),
			Vector(2, 0, 0),
			Vector(2, 0, 5),
			Vector(0, 0, 5)
		};
		RV_ZonePolygon shortEdgePolygon = new RV_ZonePolygon();
		shortEdgePolygon.Configure(shortEdgeVertices);
		array<float> shortEdgeLengths = {};
		shortEdgePolygon.GetStraightBoundaryEdgeLengths(shortEdgeLengths);
		int shortEdgeCount;
		foreach (float edgeLength : shortEdgeLengths)
		{
			if (edgeLength < 3)
				shortEdgeCount++;
		}
		state.Check(
			shortEdgeCount == 2,
			"polygon exposes every sub-three-metre edge for warnings"
		);
		state.CheckNear(
			shortEdgePolygon.GetConstantBoundaryRadius(),
			0,
			RV_TEST_TOLERANCE,
			"polygon does not report a constant boundary radius"
		);

		RV_ZoneCircle left = new RV_ZoneCircle();
		left.Configure(Vector(-20, 0, 0), 10);
		RV_ZoneCircle right = new RV_ZoneCircle();
		right.Configure(Vector(20, 0, 0), 10);
		RV_ZoneUnion disjoint = new RV_ZoneUnion();
		disjoint.Configure(left, right);
		array<vector> unionMarkers = {};
		disjoint.GetBoundaryMarkerPositions(25, unionMarkers);
		state.Check(
			unionMarkers.Count() == 6,
			"composition preserves markers on both islands"
		);
	}

	protected static void TestSmokeEmitterLayout(RV_GeometryTestState state)
	{
		RV_ZonePolygon square = MakeSquare(0, 0, 10);
		float turnDegrees;
		state.Check(
			RV_SmokeEmitterLayout.ShouldFillCorner(
				square,
				Vector(0, 0, 10),
				Vector(0, 0, 0),
				Vector(10, 0, 0),
				10,
				turnDegrees
			),
			"convex smoke corner receives a vertex emitter"
		);
		state.CheckNear(
			turnDegrees,
			90,
			0.01,
			"convex smoke corner reports its turn magnitude"
		);

		array<vector> concaveFixtureVertices = {
			Vector(-58, 0, -38),
			Vector(8, 0, -50),
			Vector(55, 0, -24),
			Vector(48, 0, 18),
			Vector(24, 0, 52),
			Vector(-2, 0, 30),
			Vector(-32, 0, 50),
			Vector(-60, 0, 8)
		};
		RV_ZonePolygon concaveFixturePolygon = new RV_ZonePolygon();
		concaveFixturePolygon.Configure(concaveFixtureVertices);
		state.Check(
			!RV_SmokeEmitterLayout.ShouldFillCorner(
				concaveFixturePolygon,
				concaveFixtureVertices[4],
				concaveFixtureVertices[5],
				concaveFixtureVertices[6],
				10,
				turnDegrees
			),
			"concave fixture corner skips its vertex emitter"
		);
		state.Check(
			RV_SmokeEmitterLayout.ShouldFillCorner(
				concaveFixturePolygon,
				concaveFixtureVertices[3],
				concaveFixtureVertices[4],
				concaveFixtureVertices[5],
				10,
				turnDegrees
			),
			"convex corner of the concave fixture receives its vertex emitter"
		);

		int qualifyingFixtureCorners;
		for (int cornerIndex = 0; cornerIndex < concaveFixtureVertices.Count(); cornerIndex++)
		{
			int previousIndex = cornerIndex - 1;
			if (previousIndex < 0)
				previousIndex = concaveFixtureVertices.Count() - 1;
			int nextIndex = (cornerIndex + 1) % concaveFixtureVertices.Count();
			if (RV_SmokeEmitterLayout.ShouldFillCorner(
				concaveFixturePolygon,
				concaveFixtureVertices[previousIndex],
				concaveFixtureVertices[cornerIndex],
				concaveFixtureVertices[nextIndex],
				10,
				turnDegrees
			))
			{
				qualifyingFixtureCorners++;
			}
		}
		state.Check(
			qualifyingFixtureCorners == 7,
			"eight-corner concave fixture has seven convex qualifying smoke corners"
		);

		float rainbowActualSpacing;
		int rainbowEmitterCount =
			RV_RainbowSmokeEmitterLayout.CalculateRequiredEmitterCount(
				100,
				10,
				rainbowActualSpacing
			);
		state.Check(
			rainbowEmitterCount == 10,
			"rainbow smoke uses the configured spacing over a complete loop"
		);
		state.CheckNear(
			rainbowActualSpacing,
			10,
			RV_TEST_TOLERANCE,
			"rainbow smoke preserves exact spacing when the perimeter divides evenly"
		);

		rainbowEmitterCount =
			RV_RainbowSmokeEmitterLayout.CalculateRequiredEmitterCount(
				20,
				10,
				rainbowActualSpacing
			);
		state.Check(
			rainbowEmitterCount == 3,
			"short rainbow loop retains its global three-point minimum"
		);
		state.CheckNear(
			rainbowActualSpacing,
			20.0 / 3.0,
			RV_TEST_TOLERANCE,
			"short rainbow loop reduces spacing evenly for its minimum points"
		);
		rainbowEmitterCount =
			RV_RainbowSmokeEmitterLayout.CalculateRequiredEmitterCount(
				0.00003,
				10,
				rainbowActualSpacing
			);
		state.Check(
			rainbowEmitterCount == 3 && rainbowActualSpacing > 0
				&& rainbowActualSpacing < 0.00002,
			"rainbow minimum survives as spacing approaches zero"
		);

		RV_ZoneRectangle continuousRectangle = new RV_ZoneRectangle();
		continuousRectangle.Configure(vector.Zero, 5, 2, 0);
		array<vector> rainbowPositions = {};
		int requestedRainbowCount;
		RV_RainbowSmokeEmitterLayout.BuildPositions(
			continuousRectangle,
			5,
			100,
			rainbowPositions,
			requestedRainbowCount,
			rainbowActualSpacing
		);
		state.Check(
			requestedRainbowCount == 6 && rainbowPositions.Count() == 6,
			"rainbow smoke fits one evenly spaced sequence over the full rectangle perimeter"
		);
		state.CheckNear(
			rainbowActualSpacing,
			28.0 / 6.0,
			RV_TEST_TOLERANCE,
			"rainbow smoke fits full-perimeter spacing instead of fitting each edge"
		);
		state.CheckNear(
			vector.DistanceXZ(rainbowPositions[2], Vector(4.333333, 0, -2)),
			0,
			0.001,
			"rainbow sequence retains accumulated distance before a corner"
		);
		state.CheckNear(
			vector.DistanceXZ(rainbowPositions[3], Vector(5, 0, 2)),
			0,
			0.001,
			"rainbow sequence carries accumulated distance across the corner"
		);
		state.CheckNear(
			RV_RainbowSmokeEmitterLayout.FitClosedCycleDistance(28, 10),
			28.0 / 3.0,
			RV_TEST_TOLERANCE,
			"a closed RGB cycle distance rounds to whole cycles around the wall"
		);
		state.Check(
			RV_RainbowSmokeEmitterLayout.FitClosedCycleDistance(28, 100) == 28
				&& RV_RainbowSmokeEmitterLayout.FitClosedCycleDistance(28, 0) == 0,
			"a closed RGB cycle never drops below one cycle, and zero keeps the index fit"
		);

		array<vector> corridorVertices = {Vector(0, 0, 0), Vector(200, 0, 0), Vector(200, 0, 20), Vector(0, 0, 20)};
		RV_ZonePolygon matchedCorridor = new RV_ZonePolygon();
		matchedCorridor.Configure(corridorVertices);
		RV_MatchedRainbowSmokeLayout corridorLayout = new RV_MatchedRainbowSmokeLayout();
		state.Check(
			corridorLayout.Build(matchedCorridor, 10, 1000) && corridorLayout.WalkingLength > 199
				&& corridorLayout.WalkingLength < 203,
			"match across measures a straight corridor's length"
		);
		int nearBankEmitters;
		int matchedPartners;
		foreach (int nearIndex, vector nearPosition : corridorLayout.Positions)
		{
			if (nearPosition[2] > 0.01 || nearPosition[0] < 20 || nearPosition[0] > 180)
				continue;

			nearBankEmitters++;
			foreach (int farIndex, vector farPosition : corridorLayout.Positions)
			{
				if (farPosition[2] > 19.99 && Math.AbsFloat(farPosition[0] - nearPosition[0]) < 1
					&& corridorLayout.Distances[farIndex] == corridorLayout.Distances[nearIndex])
				{
					matchedPartners++;
					break;
				}
			}
		}
		state.Check(
			nearBankEmitters >= 15 && matchedPartners == nearBankEmitters,
			"every corridor emitter has a partner straight across with the same distance"
		);

		array<vector> uVertices = {Vector(0, 0, 0), Vector(220, 0, 0), Vector(220, 0, 60), Vector(0, 0, 60), Vector(0, 0, 40),
			Vector(200, 0, 40), Vector(200, 0, 20), Vector(0, 0, 20)};
		RV_ZonePolygon matchedU = new RV_ZonePolygon();
		matchedU.Configure(uVertices);
		RV_MatchedRainbowSmokeLayout uLayout = new RV_MatchedRainbowSmokeLayout();
		float lowerLegEnd = -1;
		float upperLegEnd = -1;
		if (uLayout.Build(matchedU, 10, 1000))
		{
			foreach (int uIndex, vector uPosition : uLayout.Positions)
			{
				if (uPosition[0] > 10)
					continue;
				if (uPosition[2] < 30)
					lowerLegEnd = Math.Max(lowerLegEnd, uLayout.Distances[uIndex]);
				else
					upperLegEnd = Math.Max(upperLegEnd, uLayout.Distances[uIndex]);
			}
		}
		state.Check(
			lowerLegEnd >= 0 && upperLegEnd >= 0 && Math.AbsFloat(upperLegEnd - lowerLegEnd) > 380,
			"match across walks around a U bend instead of across its infield"
		);

		int red;
		int green;
		int blue;

		// Color selection belongs to TastyWax: it commits the whole ring to one
		// authored palette variant. These cases pin the contract RainbowVeil
		// depends on, not a private HSV conversion.
		TW_StaticSmokeHueRing vividRing =
			TW_StaticSmokePalette.SelectHueRing(1, 1, 6);
		state.Check(
			vividRing && vividRing.IsValid() && !vividRing.IsNeutral(),
			"a fully saturated six-point request resolves to a chromatic ring"
		);
		if (vividRing && vividRing.IsValid())
		{
			vividRing.GetRGB255(0, red, green, blue);
			state.Check(
				red == 255 && green == 0 && blue == 0,
				"rainbow point zero is red"
			);
			vividRing.GetRGB255(1, red, green, blue);
			state.Check(
				red == 255 && green == 255 && blue == 0,
				"six-point rainbow advances from red to yellow"
			);
			vividRing.GetRGB255(2, red, green, blue);
			state.Check(
				red == 0 && green == 255 && blue == 0,
				"six-point rainbow reaches green"
			);
			vividRing.GetRGB255(3, red, green, blue);
			state.Check(
				red == 0 && green == 255 && blue == 255,
				"six-point rainbow reaches cyan halfway around the loop"
			);
			vividRing.GetRGB255(4, red, green, blue);
			state.Check(
				red == 0 && green == 0 && blue == 255,
				"six-point rainbow reaches blue"
			);
			vividRing.GetRGB255(5, red, green, blue);
			state.Check(
				red == 255 && green == 0 && blue == 255,
				"six-point rainbow approaches red through magenta"
			);
			state.Check(
				red != 255 || green != 0 || blue != 0,
				"final rainbow point approaches but never duplicates point-zero red"
			);
		}

		// The palette authors no fully saturated half-value tier, so a darkened
		// rainbow lands on the nearest tier it does author. Asserting the tier
		// rather than literal channels keeps this independent of rounding.
		TW_StaticSmokeHueRing darkRing =
			TW_StaticSmokePalette.SelectHueRing(1, 0.5, 6);
		state.Check(
			darkRing && darkRing.IsValid() && !darkRing.IsNeutral()
				&& TW_StaticSmokePalette.GetSaturationPercent(
					darkRing.GetResourceIndex(0)
				) == 70
				&& TW_StaticSmokePalette.GetValuePercent(
					darkRing.GetResourceIndex(0)
				) == 50,
			"half value resolves to the authored half-value chromatic tier"
		);

		// Zero saturation and zero value both reach the achromatic ramp, and the
		// whole ring collapses onto one entry instead of mixing tiers.
		TW_StaticSmokeHueRing whiteRing =
			TW_StaticSmokePalette.SelectHueRing(0, 1, 6);
		if (whiteRing && whiteRing.IsValid())
			whiteRing.GetRGB255(2, red, green, blue);
		state.Check(
			whiteRing && whiteRing.IsNeutral() && whiteRing.GetHueCount() == 1
				&& red == 255 && green == 255 && blue == 255,
			"zero saturation produces white without changing the layout"
		);
		TW_StaticSmokeHueRing grayRing =
			TW_StaticSmokePalette.SelectHueRing(0, 0.5, 6);
		if (grayRing && grayRing.IsValid())
			grayRing.GetRGB255(2, red, green, blue);
		state.Check(
			grayRing && grayRing.IsNeutral()
				&& red == 128 && green == 128 && blue == 128,
			"half value and zero saturation produce middle gray"
		);
		TW_StaticSmokeHueRing blackRing =
			TW_StaticSmokePalette.SelectHueRing(1, 0, 6);
		if (blackRing && blackRing.IsValid())
			blackRing.GetRGB255(4, red, green, blue);
		state.Check(
			blackRing && blackRing.IsNeutral()
				&& red == 0 && green == 0 && blue == 0,
			"zero value produces black without changing the layout"
		);

		rainbowPositions.Clear();
		RV_RainbowSmokeEmitterLayout.BuildPositions(
			continuousRectangle,
			100,
			1,
			rainbowPositions,
			requestedRainbowCount,
			rainbowActualSpacing
		);
		state.Check(
			rainbowPositions.Count() == 3,
			"rainbow safety cap cannot remove the global minimum"
		);

		RV_BoundarySmokeAnchor previousAnchor =
			new RV_BoundarySmokeAnchor();
		previousAnchor.Position = Vector(1, 2, 3);
		previousAnchor.Tangent = Vector(1, 0, 0);
		previousAnchor.Inward = Vector(0, 0, 1);
		previousAnchor.SnapshotSerial = 10;
		RV_BoundarySmokeAnchor serialOnlyAnchor =
			new RV_BoundarySmokeAnchor();
		serialOnlyAnchor.Position = previousAnchor.Position;
		serialOnlyAnchor.Tangent = previousAnchor.Tangent;
		serialOnlyAnchor.Inward = previousAnchor.Inward;
		serialOnlyAnchor.SnapshotSerial = 11;
		array<ref RV_BoundarySmokeAnchor> previousAnchors = {
			previousAnchor
		};
		array<ref RV_BoundarySmokeAnchor> currentAnchors = {
			serialOnlyAnchor
		};
		state.Check(
			!RV_CurtainSmokeGeometryChangeDetector.HasChanged(
				previousAnchors,
				currentAnchors
			),
			"rainbow movement detector ignores serial-only changes"
		);
		serialOnlyAnchor.PresentationPosition = Vector(1.02, 2, 3);
		serialOnlyAnchor.HasPresentationPosition = true;
		state.Check(
			RV_CurtainSmokeGeometryChangeDetector.HasChanged(
				previousAnchors,
				currentAnchors
			),
			"rainbow movement detector observes resolved presentation movement"
		);
	}

	protected static void TestCurtainSmokePlacement(
		RV_GeometryTestState state)
	{
		array<vector> counterClockwiseVertices = {
			Vector(0, 0, 0),
			Vector(10, 0, 0),
			Vector(10, 0, 10),
			Vector(0, 0, 10)
		};
		array<vector> clockwiseVertices = {
			Vector(0, 0, 0),
			Vector(0, 0, 10),
			Vector(10, 0, 10),
			Vector(10, 0, 0)
		};
		RV_ZonePolygon counterClockwise = new RV_ZonePolygon();
		counterClockwise.Configure(counterClockwiseVertices);
		RV_ZonePolygon clockwise = new RV_ZonePolygon();
		clockwise.Configure(clockwiseVertices);

		array<RV_ZonePolygon> windingPolygons = {
			counterClockwise,
			clockwise
		};
		foreach (RV_ZonePolygon windingPolygon : windingPolygons)
		{
			vector boundaryPosition = Vector(5, 20, 0);
			vector inward;
			state.Check(
				windingPolygon.GetBoundaryInwardNormal(
					boundaryPosition,
					inward
				),
				"curtain smoke resolves a winding-independent inward normal"
			);

			RV_BoundarySmokeAnchor anchor = new RV_BoundarySmokeAnchor();
			anchor.Position = boundaryPosition;
			anchor.Tangent = Vector(inward[2], 0, -inward[0]);
			anchor.Inward = inward;
			anchor.WallReference =
				RV_ECurtainSmokeWallReference.OUTER_WALL;
			anchor.SnapshotSerial = 77;

			vector inwardPosition;
			state.Check(
				RV_CurtainSmokePlacement.ResolveGroupPosition(
					anchor,
					2,
					0.25,
					false,
					false,
					0,
					inwardPosition
				),
				"curtain smoke resolves base placement"
			);
			state.Check(
				windingPolygon.SignedDistance(inwardPosition) < 0,
				"positive curtain-smoke horizontal offset moves inward for either winding"
			);
			state.CheckNear(
				inwardPosition[1],
				20.25,
				RV_TEST_TOLERANCE,
				"curtain-smoke base placement adds the group vertical offset"
			);

			vector rainbowOffsetPosition;
			RV_CurtainSmokePlacement.ResolveLocalOffsetPosition(
				anchor,
				Vector(1.5, 0.25, 2),
				false,
				false,
				0,
				rainbowOffsetPosition
			);
			vector expectedRainbowOffsetPosition = boundaryPosition
				+ (anchor.Tangent * 1.5)
				+ (anchor.Inward * 2);
			expectedRainbowOffsetPosition[1] = 20.25;
			state.CheckNear(
				vector.Distance(
					rainbowOffsetPosition,
					expectedRainbowOffsetPosition
				),
				0,
				RV_TEST_TOLERANCE,
				"shared rainbow XYZ offset follows tangent, world-up, and inward axes"
			);
			vector rainbowTopOffsetPosition;
			RV_CurtainSmokePlacement.ResolveLocalOffsetPosition(
				anchor,
				Vector(1.5, 0.25, 2),
				true,
				true,
				106,
				rainbowTopOffsetPosition
			);
			state.CheckNear(
				rainbowTopOffsetPosition[1],
				106.25,
				RV_TEST_TOLERANCE,
				"shared rainbow top reference uses the selected wall's resolved top"
			);

			vector outwardPosition;
			RV_CurtainSmokePlacement.ResolveGroupPosition(
				anchor,
				-2,
				0,
				false,
				false,
				0,
				outwardPosition
			);
			state.Check(
				windingPolygon.SignedDistance(outwardPosition) > 0,
				"negative curtain-smoke horizontal offset moves outward for either winding"
			);

			vector unavailableTopPosition;
			state.Check(
				!RV_CurtainSmokePlacement.ResolveGroupPosition(
					anchor,
					0,
					0.5,
					true,
					false,
					106,
					unavailableTopPosition
				),
				"curtain smoke rejects unavailable top placement without a ground fallback"
			);

			vector firstTopPosition;
			vector changedTopPosition;
			RV_CurtainSmokePlacement.ResolveGroupPosition(
				anchor, 0, 0.5, true, true, 106, firstTopPosition);
			RV_CurtainSmokePlacement.ResolveGroupPosition(
				anchor, 0, 0.5, true, true, 108, changedTopPosition);
			state.CheckNear(
				firstTopPosition[1],
				106.5,
				RV_TEST_TOLERANCE,
				"curtain-smoke top placement adds the group vertical offset"
			);
			state.CheckNear(
				changedTopPosition[1] - firstTopPosition[1],
				2,
				RV_TEST_TOLERANCE,
				"curtain-smoke top placement follows a changed coordinated wall top"
			);

			vector baseAfterInvalidGroup;
			RV_CurtainSmokePlacement.ResolveGroupPosition(
				anchor, 2, 0.25, false, false, 0, baseAfterInvalidGroup);
			state.CheckNear(
				vector.Distance(baseAfterInvalidGroup, inwardPosition),
				0,
				RV_TEST_TOLERANCE,
				"an invalid top group does not mutate another group's placement"
			);

			vector transform[4];
			RV_CurtainSmokePlacement.BuildBoundaryAlignedTransform(
				anchor,
				inwardPosition,
				transform
			);
			state.CheckNear(
				vector.Distance(transform[0], anchor.Tangent),
				0,
				RV_TEST_TOLERANCE,
				"curtain-smoke transform local X follows the shared tangent"
			);
			state.CheckNear(
				vector.Distance(transform[2], anchor.Inward),
				0,
				RV_TEST_TOLERANCE,
				"curtain-smoke transform local Z follows the shared inward normal"
			);
			state.Check(
				anchor.SnapshotSerial == 77
					&& anchor.WallReference
						== RV_ECurtainSmokeWallReference.OUTER_WALL,
				"curtain-smoke group placement preserves snapshot and wall identity"
			);
		}

		RV_CurtainSmokeConfiguration defaults =
			RV_CurtainSmokeConfiguration.CreateRuntimeDefaults();
		state.Check(
			defaults.GetEnabled()
				&& defaults.GetCornerMinimumTurnDegrees() == 10
				&& defaults.GetMaximumOccurrences() == 2048
				&& defaults.GetOccurrenceSpawnBatchSize() == 16,
			"curtain-smoke parent exposes the migrated occurrence defaults"
		);
		RV_CurtainRainbowSmokeConfiguration rainbowDefaults =
			defaults.GetRainbowSmoke();
		state.Check(
			rainbowDefaults && !rainbowDefaults.GetEnabled()
				&& rainbowDefaults.GetSaturation() == 1
				&& rainbowDefaults.GetValue() == 1
				&& rainbowDefaults.GetUpdateMode()
					== RV_ECurtainRainbowUpdateMode.INITIAL_ONLY
				&& rainbowDefaults.GetUpdateIntervalSeconds() == 0.5,
			"curtain-smoke defaults provide explicit rainbow color and update policy"
		);
		state.CheckNear(
			rainbowDefaults.GetOffset()[1],
			0.1,
			RV_TEST_TOLERANCE,
			"rainbow smoke preserves the authored terrain clearance"
		);
		state.Check(
			rainbowDefaults.GetSpacing() == 5
				&& rainbowDefaults.GetWallReference()
					== RV_ECurtainSmokeWallReference.INNER_WALL
				&& rainbowDefaults.GetVerticalReference()
					== RV_ECurtainSmokeVerticalReference.BOTTOM_OF_WALL
				&& !rainbowDefaults.GetPlaceAtCurtainTop(),
			"rainbow smoke defaults expose shared spacing and wall-relative references"
		);
		RV_CurtainPlasmaConfiguration plasmaDefaults = defaults.GetPlasma();
		state.Check(
			plasmaDefaults && plasmaDefaults.GetEnabled()
				&& plasmaDefaults.GetMasterParticleEffect()
					== RV_CurtainPlasmaConfiguration.DEFAULT_MASTER_PTC,
			"plasma keeps the existing TastyWax master and enabled default"
		);
	}

	protected static void TestBoundaryInwardNormals(RV_GeometryTestState state)
	{
		vector inward;
		RV_ZoneCircle circle = new RV_ZoneCircle();
		circle.Configure(vector.Zero, 10);
		state.Check(
			circle.GetBoundaryInwardNormal(Vector(10, 0, 0), inward),
			"circle boundary inward normal resolves"
		);
		state.CheckNear(inward[0], -1, 0.01, "circle inward normal X");
		state.CheckNear(inward[2], 0, 0.01, "circle inward normal Z");

		RV_ZonePolygon square = MakeSquare(0, 0, 10);
		state.Check(
			square.GetBoundaryInwardNormal(Vector(2, 0, 10), inward),
			"polygon boundary inward normal resolves"
		);
		state.CheckNear(inward[0], 0, 0.01, "polygon edge normal stays parallel X");
		state.CheckNear(inward[2], -1, 0.01, "polygon edge normal points inward Z");

		RV_VerticalZoneShape vertical = new RV_VerticalZoneShape();
		vertical.ConfigureAbsolute(square, 100, 200);
		state.Check(
			vertical.GetBoundaryInwardNormal(Vector(8, 0, 10), inward),
			"vertical wrapper delegates horizontal boundary normal"
		);
		state.CheckNear(inward[0], 0, 0.01, "vertical wrapper preserves normal X");
		state.CheckNear(inward[2], -1, 0.01, "vertical wrapper preserves normal Z");
	}

	protected static void TestBoundaryCurtainGeometry(
		RV_GeometryTestState state)
	{
		TestSkauPointOuterWallOffset(state);
		RV_ZonePolygon square = MakeSquare(0, 0, 10);
		array<vector> segments = {};
		square.GetStraightBoundarySegments(segments);
		array<vector> boundaryLoop = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildBoundaryLoop(
				segments,
				boundaryLoop
			),
			"curtain accepts connected closed polygon segments"
		);
		state.Check(
			boundaryLoop.Count() == 4,
			"curtain boundary loop preserves one point per corner"
		);
		RV_ZoneRectangle rectangle = new RV_ZoneRectangle();
		rectangle.Configure(Vector(5, 0, 10), 5, 10, 30);
		array<vector> rectangleSegments = {};
		rectangle.GetStraightBoundarySegments(rectangleSegments);
		array<vector> rectangleLoop = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildBoundaryLoop(
				rectangleSegments,
				rectangleLoop
			),
			"generic boundary-loop validation accepts a yawed rectangle"
		);
		state.Check(
			rectangleLoop.Count() == 4,
			"generic rectangle loop preserves every exact corner"
		);

		array<vector> exactTrimLoop = {};
		int trimFallbackCorners;
		state.Check(
			RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(
				square,
				segments,
				0,
				exactTrimLoop,
				trimFallbackCorners
			),
			"zero curtain trim preserves the authored boundary"
		);
		state.Check(
			exactTrimLoop.Count() == boundaryLoop.Count(),
			"zero curtain trim preserves source topology"
		);
		vector firstExactTrimCorner = exactTrimLoop[0];
		vector firstBoundaryCorner = boundaryLoop[0];
		state.CheckNear(
			firstExactTrimCorner[0],
			firstBoundaryCorner[0],
			0.01,
			"zero curtain trim preserves the first corner"
		);
		array<vector> inwardExtraWallLoop = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(
				square,
				segments,
				-0.3048,
				inwardExtraWallLoop,
				trimFallbackCorners
			),
			"extra wall path one foot inward resolves toward the playable area"
		);
		state.Check(
			RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(
				exactTrimLoop,
				inwardExtraWallLoop
			),
			"inner wall path strictly contains the extra wall path one foot inward"
		);
		state.CheckNear(
			inwardExtraWallLoop[0][0],
			0.3048,
			0.001,
			"extra wall path sits its configured distance inside the inner wall path"
		);

		array<vector> insetLoop = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(
				square,
				segments,
				-2,
				insetLoop,
				trimFallbackCorners
			),
			"negative curtain trim resolves into the playable interior"
		);
		vector firstInsetCorner = insetLoop[0];
		vector oppositeInsetCorner = insetLoop[2];
		state.CheckNear(firstInsetCorner[0], 2, 0.01,
			"negative curtain trim insets first corner X");
		state.CheckNear(firstInsetCorner[2], 2, 0.01,
			"negative curtain trim insets first corner Z");
		state.CheckNear(oppositeInsetCorner[0], 8, 0.01,
			"negative curtain trim insets opposite corner X");
		state.CheckNear(oppositeInsetCorner[2], 8, 0.01,
			"negative curtain trim insets opposite corner Z");
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(
				square,
				segments,
				-6,
				insetLoop,
				trimFallbackCorners
			),
			"collapsing negative curtain trim is rejected"
		);

		array<vector> offsetLoop = {};
		int fallbackCorners;
		state.Check(
			RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(
				square,
				segments,
				4,
				offsetLoop,
				fallbackCorners
			),
			"curtain square offset resolves"
		);
		state.Check(fallbackCorners == 0, "curtain square needs no miter fallback");
		state.Check(offsetLoop.Count() == 4, "curtain square offset keeps topology");
		vector firstOffsetCorner = offsetLoop[0];
		vector oppositeOffsetCorner = offsetLoop[2];
		state.CheckNear(firstOffsetCorner[0], -4, 0.01, "curtain offset first corner X");
		state.CheckNear(firstOffsetCorner[2], -4, 0.01, "curtain offset first corner Z");
		state.CheckNear(oppositeOffsetCorner[0], 14, 0.01, "curtain offset opposite corner X");
		state.CheckNear(oppositeOffsetCorner[2], 14, 0.01, "curtain offset opposite corner Z");

		array<vector> reversedVertices = {
			Vector(0, 0, 0),
			Vector(0, 0, 10),
			Vector(10, 0, 10),
			Vector(10, 0, 0)
		};
		RV_ZonePolygon reversedSquare = new RV_ZonePolygon();
		reversedSquare.Configure(reversedVertices);
		array<vector> reversedSegments = {};
		reversedSquare.GetStraightBoundarySegments(reversedSegments);
		array<vector> reversedOffset = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(
				reversedSquare,
				reversedSegments,
				4,
				reversedOffset,
				fallbackCorners
			),
			"curtain offset is independent of polygon winding"
		);
		vector reversedFirstCorner = reversedOffset[0];
		state.CheckNear(reversedFirstCorner[0], -4, 0.01, "reversed curtain first corner X");
		state.CheckNear(reversedFirstCorner[2], -4, 0.01, "reversed curtain first corner Z");
		float squareArea =
			RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(
				boundaryLoop
			);
		float reversedSquareArea =
			RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(
				reversedOffset
			);
		vector firstThicknessOutward;
		state.Check(
			RV_BoundaryCurtainGeometry.ResolveEdgeOutwardNormal(
				segments[0],
				segments[1],
				squareArea,
				firstThicknessOutward
			),
			"curtain thickness resolves an outward panel normal"
		);
		state.CheckNear(firstThicknessOutward[0], 0, 0.01,
			"curtain thickness normal preserves first-edge X");
		state.CheckNear(firstThicknessOutward[2], -1, 0.01,
			"curtain thickness normal points out of the square");
		vector reversedThicknessOutward;
		state.Check(
			RV_BoundaryCurtainGeometry.ResolveEdgeOutwardNormal(
				reversedSegments[0],
				reversedSegments[1],
				reversedSquareArea,
				reversedThicknessOutward
			),
			"curtain thickness resolves a reversed-winding panel normal"
		);
		state.CheckNear(reversedThicknessOutward[0], -1, 0.01,
			"curtain thickness remains outward with reversed winding");
		state.CheckNear(reversedThicknessOutward[2], 0, 0.01,
			"reversed curtain thickness normal preserves first-edge Z");
		float halfThickness = 0.25;
		vector cornerThicknessOffset =
			RV_BoundaryCurtainGeometry.ResolveCornerMiterOffset(
				Vector(-1, 0, 0),
				Vector(0, 0, -1),
				halfThickness
			);
		state.CheckNear(cornerThicknessOffset[0], -halfThickness, 0.001,
			"curtain corner thickness miters the preceding edge");
		state.CheckNear(cornerThicknessOffset[2], -halfThickness, 0.001,
			"curtain corner thickness miters the following edge");
		state.CheckNear(cornerThicknessOffset[0], cornerThicknessOffset[2], 0.001,
			"curtain corner thickness miter is symmetric");

		array<vector> narrowUVertices = {
			Vector(0, 0, 0),
			Vector(10, 0, 0),
			Vector(10, 0, 10),
			Vector(7, 0, 10),
			Vector(7, 0, 3),
			Vector(3, 0, 3),
			Vector(3, 0, 10),
			Vector(0, 0, 10)
		};
		RV_ZonePolygon narrowU = new RV_ZonePolygon();
		narrowU.Configure(narrowUVertices);
		array<vector> narrowUSegments = {};
		narrowU.GetStraightBoundarySegments(narrowUSegments);
		array<vector> narrowUOffset = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(
				narrowU,
				narrowUSegments,
				1,
				narrowUOffset,
				fallbackCorners
			),
			"curtain accepts concave offset while the notch remains open"
		);
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(
				narrowU,
				narrowUSegments,
				3,
				narrowUOffset,
				fallbackCorners
			),
			"curtain rejects a folded offset across a narrow concave notch"
		);

		array<vector> reversedNarrowUVertices = {
			Vector(0, 0, 10),
			Vector(3, 0, 10),
			Vector(3, 0, 3),
			Vector(7, 0, 3),
			Vector(7, 0, 10),
			Vector(10, 0, 10),
			Vector(10, 0, 0),
			Vector(0, 0, 0)
		};
		RV_ZonePolygon reversedNarrowU = new RV_ZonePolygon();
		reversedNarrowU.Configure(reversedNarrowUVertices);
		array<vector> reversedNarrowUSegments = {};
		reversedNarrowU.GetStraightBoundarySegments(
			reversedNarrowUSegments
		);
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(
				reversedNarrowU,
				reversedNarrowUSegments,
				3,
				narrowUOffset,
				fallbackCorners
			),
			"curtain folded-offset rejection is winding independent"
		);

		// A concave arc tighter than the offset is not a narrow feature: its
		// true offset is the miter of its tangent edges. The rounded L below
		// carries a reflex arc of roughly 7 m radius (trim 10 m at 90 degrees).
		array<vector> roundedLAnchors = {
			Vector(0, 0, 0),
			Vector(100, 0, 0),
			Vector(100, 0, 100),
			Vector(60, 0, 100),
			Vector(60, 0, 40),
			Vector(0, 0, 40)
		};
		array<vector> roundedLVertices = {};
		state.Check(
			RV_PolygonFootprint.BuildRoundedFootprint(
				roundedLAnchors,
				0.5,
				roundedLVertices
			),
			"rounded L footprint resolves"
		);
		RV_ZonePolygon roundedL = new RV_ZonePolygon();
		roundedL.Configure(roundedLVertices);
		array<vector> roundedLSegments = {};
		roundedL.GetStraightBoundarySegments(roundedLSegments);
		array<vector> roundedLLoop = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildBoundaryLoop(
				roundedLSegments,
				roundedLLoop
			),
			"rounded L boundary loop resolves"
		);
		array<vector> roundedLOffset = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(
				roundedL,
				roundedLSegments,
				4,
				roundedLOffset,
				fallbackCorners
			),
			"curtain offset inside the reflex arc radius keeps every corner"
		);
		state.Check(
			roundedLOffset.Count() == roundedLLoop.Count(),
			"curtain offset inside the reflex arc radius preserves topology"
		);
		state.Check(
			RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(
				roundedL,
				roundedLSegments,
				20,
				roundedLOffset,
				fallbackCorners
			),
			"curtain offset beyond the reflex arc radius resolves"
		);
		state.Check(
			roundedLOffset.Count() >= 3
				&& roundedLOffset.Count() < roundedLLoop.Count(),
			"curtain offset beyond the reflex arc radius collapses the folded arc"
		);
		state.Check(
			RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(
				roundedLOffset,
				roundedLLoop
			),
			"collapsed reflex arc offset still encloses the source"
		);
		state.Check(
			RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(roundedLOffset)
				* RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(roundedLLoop)
				> 0,
			"collapsed reflex arc offset keeps the source winding"
		);

		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveCurtainTopDatumY(
				-12,
				false,
				0
			),
			-12,
			0.001,
			"dry curtain top datum preserves negative terrain"
		);
		float oceanTopDatumY =
			RV_CurtainLayoutResolver.ResolveCurtainTopDatumY(
				-50,
				true,
				0
			);
		state.CheckNear(
			oceanTopDatumY,
			0,
			0.001,
			"ocean surface replaces a deeply submerged terrain top datum"
		);
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveCurtainTopDatumY(
				100,
				true,
				125
			),
			125,
			0.001,
			"elevated pond surface raises the curtain top datum"
		);
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveCurtainTopDatumY(
				130,
				true,
				125
			),
			130,
			0.001,
			"higher terrain remains the curtain top datum beside water"
		);
		float oceanOcclusionTopY = RV_CurtainLayoutResolver
			.ResolveSharedCurtainTopY(oceanTopDatumY, oceanTopDatumY, 6);
		state.CheckNear(
			oceanOcclusionTopY,
			6,
			0.001,
			"fully submerged curtain retains preferred clearance above water"
		);
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveSharedCurtainTopY(100, 100, 6),
			106,
			0.001,
			"equal path maxima keep the configured minimum clearance"
		);
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveSharedCurtainTopY(100, 103, 6),
			109,
			0.001,
			"the higher outer path sets the shared top, clearance intact"
		);
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveSharedCurtainTopY(100, 110, 6),
			116,
			0.001,
			"large path elevation gaps still use one shared top"
		);
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveSharedCurtainTopY(110, 100, 6),
			116,
			0.001,
			"higher inner path sets the shared curtain top"
		);
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveSharedCurtainTopY(-20, -18, 5),
			-13,
			0.001,
			"shared curtain top supports negative world elevations"
		);
		// Skau Point: outer path crest 45.5758 m, inner 42.47 m, clearance 5.
		state.CheckNear(
			RV_CurtainLayoutResolver.ResolveSharedCurtainTopY(42.47, 45.5758, 5),
			50.5758,
			0.001,
			"the top is the highest terrain on any path plus the clearance, for both walls"
		);
		TestOuterLoopPairingGeometry(
			state,
			boundaryLoop,
			offsetLoop
		);
	}

	// Skau Point's full-roundness outline used to reject its 100.3 m extra
	// outer wall at a concave bend, preventing the entire curtain from building.
	protected static void TestSkauPointOuterWallOffset(
		RV_GeometryTestState state)
	{
		array<vector> localAnchors = {
			Vector(2201.86, -75.643, 4175.367),
			Vector(-1603.802, -49.215, 3901.912),
			Vector(-282.51, -8.267, 52.861),
			Vector(-238.137, -17.77, -97.587),
			Vector(-289.831, -4.824, -188.834),
			Vector(-266.813, -0.534, -252.318),
			Vector(22.313, 1.628, -149.104),
			Vector(131.391, 0.556, -7.359),
			Vector(168.109, -14.531, 202.732)
		};
		vector worldTransform[4];
		Math3D.AnglesToMatrix(Vector(0, 0.916, 0), worldTransform);
		worldTransform[3] = Vector(9575.825, 15.406, 5240.807);
		array<vector> worldAnchors = {};
		foreach (vector anchor : localAnchors)
			worldAnchors.Insert(anchor.Multiply4(worldTransform));

		array<vector> rounded = {};
		state.Check(
			RV_PolygonFootprint.BuildRoundedFootprint(worldAnchors, 1, rounded),
			"Skau Point rounded boundary resolves"
		);
		RV_ZonePolygon polygon = new RV_ZonePolygon();
		polygon.Configure(rounded);
		array<vector> segments = {};
		polygon.GetStraightBoundarySegments(segments);
		array<vector> extraWallLoop = {};
		int fallbackCorners;
		state.Check(
			RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(
				polygon,
				segments,
				100.3,
				extraWallLoop,
				fallbackCorners
			),
			"Skau Point 100.3 m outer reference wall resolves"
		);
	}

	// A rounded arena outline has hundreds of vertices, and the curtain layout
	// resolves twice per match (warm-up and round start) on the main thread.
	// Its offset loops, nesting checks, annulus pairing and connector
	// validation were nested full-loop scans: about five seconds in Workbench
	// and ten on the dedicated server for a 267-vertex outline, which the
	// player saw as a frozen ten-second wait before spawning. Every check now
	// goes through RV_LoopSegmentIndex / RV_LoopArcSampler; this pins the cost.
	protected static void TestDenseCurtainLayoutCost(RV_GeometryTestState state)
	{
		array<vector> denseVertices = {};
		for (int denseIndex = 0; denseIndex < 300; denseIndex++)
		{
			float angle = denseIndex * Math.PI2 / 300;
			// A wavy outline with gentle concave arcs, on the scale of the
			// Skau Point footprint (about 3.4 km by 4.4 km).
			float radius = 1500 + (250 * Math.Sin(angle * 5));
			denseVertices.Insert(Vector(
				Math.Cos(angle) * radius,
				0,
				Math.Sin(angle) * radius * 1.3
			));
		}
		RV_ZonePolygon denseOutline = new RV_ZonePolygon();
		denseOutline.Configure(denseVertices);
		array<ref RV_PassThroughWall> passThroughWalls = {};
		passThroughWalls.Insert(RV_PassThroughWall.Create("inner",
			RV_ECurtainSmokeWallReference.INNER_WALL, 0, "", true, true));
		passThroughWalls.Insert(RV_PassThroughWall.Create("extra_0",
			RV_ECurtainSmokeWallReference.INNER_WALL, 0.3048, "", true, true));

		int startedAt = System.GetTickCount();
		RV_CurtainLayoutResult layout;
		string failureReason;
		bool resolved = RV_CurtainLayoutResolver.ResolveWithSettings(
			denseOutline,
			GetGame().GetWorld(),
			0,
			passThroughWalls,
			50,
			5,
			true,
			layout,
			failureReason
		);
		int elapsedMs = System.GetTickCount() - startedAt;
		int outerPointCount = 0;
		if (layout)
			outerPointCount = layout.OuterLoop.Count();
		// Always logged: the number is the benchmark, not only its bound.
		PrintFormat(
			"RV_TEST event=dense_curtain_layout resolved=%1 elapsedMs=%2 innerPoints=%3 outerPoints=%4",
			resolved,
			elapsedMs,
			denseVertices.Count(),
			outerPointCount
		);
		state.Check(
			resolved && layout && layout.HasPairedLoops,
			string.Format(
				"dense outline curtain layout resolves with a paired annulus (reason=%1)",
				failureReason
			)
		);
		state.Check(
			resolved && layout
				&& layout.InnerLoop.Count() == 300
				&& layout.PassThroughWalls.Count() == 2
				&& layout.OuterLoop.Count() >= 3
				&& RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(
					layout.OuterLoop,
					layout.PassThroughWalls[1].Loop
				),
			"dense outline outer wall encloses every inner-referenced wall"
		);
		if (resolved && layout)
		{
			state.CheckNear(
				layout.WallTopY,
				Math.Max(layout.InnerPathTopDatumY, layout.OuterPathTopDatumY) + 5,
				RV_TEST_TOLERANCE,
				"the shared top is the highest datum on any path plus the minimum clearance"
			);
		}
		state.Check(
			// 97 ms on the dedicated server after the rewrite; ten seconds before.
			elapsedMs < 1000,
			string.Format(
				"dense outline curtain layout resolves in bounded time (elapsedMs=%1)",
				elapsedMs
			)
		);
	}

	protected static bool IsNearInteger(float value)
	{
		return Math.AbsFloat(value - Math.Round(value)) <= RV_TEST_TOLERANCE;
	}

	// The curtain top reads the heightmap wherever an edge crosses a grid line
	// or a cell diagonal. This pins the enumeration itself; the world-bound
	// maximum is checked on a host through RV_CURTAIN event=terrain_search.
	protected static void TestTerrainGridCrossings(RV_GeometryTestState state)
	{
		array<float> crossings = {};
		// (0.5, 0.5) to (3.5, 2.5) in vertex units: x lines 1, 2, 3; z lines
		// 1, 2; x+z lines 2..5 (1 and 6 sit on the endpoints); x-z runs from
		// 0 to 1, both endpoints, so nothing.
		RV_CurtainSurfaceHeightResolver.CollectGridCrossings(
			0.5, 0.5, 3.5, 2.5, crossings);
		state.Check(crossings.Count() == 9,
			"grid crossings count every axis and diagonal line once");
		bool interior = true;
		bool onLine = true;
		foreach (float parameter : crossings)
		{
			if (parameter <= 0 || parameter >= 1)
				interior = false;
			float x = 0.5 + (3 * parameter);
			float z = 0.5 + (2 * parameter);
			if (!IsNearInteger(x) && !IsNearInteger(z)
				&& !IsNearInteger(x + z) && !IsNearInteger(x - z))
			{
				onLine = false;
			}
		}
		state.Check(interior, "grid crossings exclude both endpoints");
		state.Check(onLine, "every grid crossing lies on a grid line or diagonal");
		RV_CurtainSurfaceHeightResolver.CollectGridCrossings(
			3.5, 2.5, 0.5, 0.5, crossings);
		state.Check(crossings.Count() == 9,
			"grid crossings are direction independent");
		// (0, 0) to (2, 0): x line 1, no z lines, x+z line 1, x-z line 1; the
		// lines through the endpoints are not repeated.
		RV_CurtainSurfaceHeightResolver.CollectGridCrossings(
			0, 0, 2, 0, crossings);
		state.Check(crossings.Count() == 3,
			"grid crossings skip the lines through the endpoints");
		bool halfway = true;
		foreach (float axisParameter : crossings)
		{
			if (Math.AbsFloat(axisParameter - 0.5) > RV_TEST_TOLERANCE)
				halfway = false;
		}
		state.Check(halfway, "an axis-aligned edge crosses its lines at the vertex");
		RV_CurtainSurfaceHeightResolver.CollectGridCrossings(
			1.2, 1.2, 1.2, 1.2, crossings);
		state.Check(crossings.IsEmpty(), "a zero-length edge crosses nothing");
		// A kilometre-scale edge produces about four reads per cell crossed.
		RV_CurtainSurfaceHeightResolver.CollectGridCrossings(
			0.25, 0.5, 1000.25, 500.5, crossings);
		state.Check(crossings.Count() == 1000 + 500 + 1500 + 500,
			"a long edge is read at every axis and diagonal crossing");
	}

	protected static void TestTravelTerrainCoverage(RV_GeometryTestState state)
	{
		array<vector> normals = {Vector(1, 0, 0), Vector(-1, 0, 0),
			Vector(0, 0, 1), Vector(0, 0, -1), Vector(0.6, 0, 0.8), Vector(-0.6, 0, 0.8)};
		foreach (vector normal : normals)
		{
			float minimum = -1.3;
			float maximum = 3.7;
			// Deliberately unequal grid spacing and an off-origin terrain.
			float padding = Math.AbsFloat(normal[0]) * 2 + Math.AbsFloat(normal[2]) * 3;
			bool covered = true;
			for (int zIndex = 0; zIndex < 8; zIndex++)
			{
				for (int xIndex = 0; xIndex < 8; xIndex++)
				{
					array<vector> vertices = {Vector(-8 + xIndex * 2, 0, -12 + zIndex * 3),
						Vector(-6 + xIndex * 2, 0, -12 + zIndex * 3),
						Vector(-8 + xIndex * 2, 0, -9 + zIndex * 3),
						Vector(-6 + xIndex * 2, 0, -9 + zIndex * 3)};
					float cellMinimum = float.MAX;
					float cellMaximum = -float.MAX;
					foreach (vector corner : vertices)
					{
						cellMinimum = Math.Min(cellMinimum, vector.Dot(corner, normal));
						cellMaximum = Math.Max(cellMaximum, vector.Dot(corner, normal));
					}
					if (cellMaximum < minimum || cellMinimum > maximum)
						continue;
					foreach (vector vertex : vertices)
					{
						int first, last;
						bool rowIncluded = RV_CurtainSurfaceHeightResolver.ResolveStripRowRange(normal,
							minimum - padding, maximum + padding, vertex[2], -8, 2, 8, first, last);
						int column = Math.Round((vertex[0] + 8) / 2);
						if (!rowIncluded || column < first || column > last)
							covered = false;
					}
				}
			}
			state.Check(covered, "travel strip includes all vertices of intersecting terrain cells: " + normal.ToString());
		}
		int firstColumn, lastColumn;
		state.Check(!RV_CurtainSurfaceHeightResolver.ResolveStripRowRange(Vector(1, 0, 0),
			100, 200, 0, 0, 2, 8, firstColumn, lastColumn), "travel strip outside terrain reads no columns");
		RV_ZoneStraightWall wall = new RV_ZoneStraightWall();
		wall.ConfigureWall(Vector(-30000, 0, 0), Vector(30000, 0, 0), true);
		RV_StraightWallTravel travel = new RV_StraightWallTravel(vector.Zero, Vector(0, 0, 100), Vector(0, 0, 1));
		wall.SetTravel(travel);
		RV_ZoneStraightWall snapshot = RV_ZoneStraightWall.Cast(wall.CreateSnapshot());
		state.Check(snapshot.GetTravel() == travel, "wall snapshots retain one immutable travel identity for height reuse");
	}

	protected static void TestOuterCollisionSpan(RV_GeometryTestState state)
	{
		vector minimum = "-5000 -100 -4000";
		vector maximum = "5000 1000 6000";
		array<vector> headings = {"1 0 0", "0 0 1", "-1 0 0", "0 0 -1", "0.6 0 0.8", "-0.8 0 0.6"};
		array<vector> origins = {"0 0 0", "4500 0 5000", "-4500 0 -3000"};
		bool covered = true;
		foreach (vector tangent : headings)
		{
			vector normal = Vector(-tangent[2], 0, tangent[0]);
			array<vector> routes = {vector.Zero, normal * 3000, normal * -3000,
				tangent * 2500, normal * 4000 + tangent * 2000};
			foreach (vector origin : origins)
			{
				foreach (vector route : routes)
				{
					vector start = origin - tangent * 18000;
					vector end = origin + tangent * 18000;
					float first, last;
					RV_StraightOuterCollisionSpan.Resolve(minimum, maximum, start, end,
						vector.Zero, route, 5, first, last);
					if (first < 0 || last > 1 || first >= last)
						covered = false;
					for (int step = 0; step <= 20; step++)
					{
						vector offset = route * (step / 20.0);
						// Independent intersection with each of the four world edges.
						for (int axis = 0; axis <= 2; axis += 2)
						{
							if (Math.AbsFloat(tangent[axis]) < 0.0001)
								continue;
							for (int side = 0; side <= 1; side++)
							{
								float edge = minimum[axis];
								if (side == 1)
									edge = maximum[axis];
								float distance = (edge - start[axis] - offset[axis]) / tangent[axis];
								vector point = start + offset + tangent * distance;
								int other = 2 - axis;
								if (point[other] < minimum[other] || point[other] > maximum[other])
									continue;
								float fraction = distance / 36000;
								if (fraction < first - 0.00001 || fraction > last + 0.00001)
									covered = false;
							}
						}
					}
				}
			}
		}
		state.Check(covered, "outer collision span covers every world-edge crossing along cardinal, diagonal and reverse travel");
		// Rebuild at an intermediate position must still cover both travel ends.
		float originalFirst, originalLast, movedFirst, movedLast;
		RV_StraightOuterCollisionSpan.Resolve(minimum, maximum, "-18000 0 0", "18000 0 0", vector.Zero, "1000 0 2000", 5, originalFirst, originalLast);
		RV_StraightOuterCollisionSpan.Resolve(minimum, maximum, "-17500 0 1000", "18500 0 1000", "-500 0 -1000", "500 0 1000", 5, movedFirst, movedLast);
		state.Check(Math.AbsFloat(originalFirst - movedFirst) <= 0.00001 && Math.AbsFloat(originalLast - movedLast) <= 0.00001,
			"outer collision span rebuilt midway through a route covers both travel ends");
	}

	protected static void TestWallSkinGeometry(RV_GeometryTestState state)
	{
		array<vector> narrowRectangle = {
			Vector(0, 0, 0), Vector(40, 0, 0),
			Vector(40, 0, 1), Vector(0, 0, 1)
		};
		array<vector> innerSkin = {};
		array<vector> outerSkin = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				narrowRectangle, 0.01, innerSkin, outerSkin),
			"wall skins retain valid sub-10 cm thickness");
		state.CheckNear(innerSkin[0][0], 0.005, 0.001,
			"wall skins keep a 1 cm wall at its own thickness");
		state.Check(
			!RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(outerSkin, innerSkin),
			"thin-wall validation does not relax ordinary zone clearance");
		state.Check(
			RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				narrowRectangle, 0.9, innerSkin, outerSkin),
			"wall skins accept a narrow rectangle with an open interior");
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				narrowRectangle, 1, innerSkin, outerSkin),
			"wall skins reject collapsed edges at the rectangle width");
		state.Check(innerSkin.IsEmpty() && outerSkin.IsEmpty(),
			"rejected wall skins do not expose invalid output geometry");
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				narrowRectangle, 1.2, innerSkin, outerSkin),
			"wall skins reject inverted narrow rectangles");

		array<vector> smallSquare = {
			Vector(0, 0, 0), Vector(1, 0, 0),
			Vector(1, 0, 1), Vector(0, 0, 1)
		};
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				smallSquare, 3, innerSkin, outerSkin),
			"wall skins reject folded caps even when both loops retain their winding");

		array<vector> notchedLoop = {
			Vector(0, 0, 0), Vector(20, 0, 0),
			Vector(20, 0, 20), Vector(11, 0, 20),
			Vector(11, 0, 10), Vector(9, 0, 10),
			Vector(9, 0, 20), Vector(0, 0, 20)
		};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				notchedLoop, 0.5, innerSkin, outerSkin),
			"wall skins accept an open concave notch");
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				notchedLoop, 2, innerSkin, outerSkin),
			"wall skins reject a touching concave notch");
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				notchedLoop, 3, innerSkin, outerSkin),
			"wall skins reject intersecting offsets across a concave notch");

		array<vector> reversedLoop = {};
		for (int point = notchedLoop.Count() - 1; point >= 0; point--)
			reversedLoop.Insert(notchedLoop[point]);
		state.Check(
			RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				reversedLoop, 0.05, innerSkin, outerSkin),
			"wall skins accept thin concave geometry with reversed winding");
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				reversedLoop, 3, innerSkin, outerSkin),
			"wall skins reject folded concave geometry with reversed winding");

		array<vector> longRectangle = {
			Vector(-40000, 0, -10), Vector(40000, 0, -10),
			Vector(40000, 0, 10), Vector(-40000, 0, 10)
		};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				longRectangle, 0.05, innerSkin, outerSkin),
			"wall skins retain an 80 km straight section without length sampling");

		array<vector> circleLoop = {};
		for (int corner = 0; corner < 72; corner++)
		{
			float angle = corner * Math.PI2 / 72;
			circleLoop.Insert(Vector(128 + Math.Cos(angle) * 60, 1,
				128 + Math.Sin(angle) * 60));
		}
		state.Check(
			RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				circleLoop, 1, innerSkin, outerSkin),
			"wall skins retain the current 72-span circular arena");
		state.Check(innerSkin.Count() == 72 && outerSkin.Count() == 72,
			"wall skin validation preserves the connected wall vertex count");

		array<vector> crossingLoop = {
			Vector(0, 0, 0), Vector(4, 0, 4),
			Vector(0, 0, 3), Vector(3, 0, 0)
		};
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallSkinLoops(
				crossingLoop, 0.05, innerSkin, outerSkin),
			"wall skins reject self-intersecting centerlines with nonzero area");
		state.Check(innerSkin.IsEmpty() && outerSkin.IsEmpty(),
			"invalid centerlines clear output from an earlier successful build");
	}

	// The wall top is one completely flat plane. A loop whose corners sit on
	// wildly different ground must still build every top vertex on the plane
	// and every bottom vertex on the floor: a wall that followed the ground,
	// as the reverted band walls of 2026-09-13 did, shows the relief here.
	protected static void TestWallTopIsOneFlatPlane(RV_GeometryTestState state)
	{
		array<vector> hillLoop = {
			Vector(0, 0, 0), Vector(100, 45.5758, 0),
			Vector(100, 12, 100), Vector(0, -5, 100)
		};
		array<vector> vertices = {};
		bool built = RV_BoundaryCurtainGeometry.BuildWallVertices(
			hillLoop, 50.5758, -304.8, 0.5, vertices);
		state.Check(built && vertices.Count() == 16,
			"a wall builds four vertices per corner");
		float lowestTopY;
		float highestTopY;
		float lowestBottomY;
		float highestBottomY;
		bool measured = RV_BoundaryCurtainGeometry.MeasureWallVertices(
			vertices, lowestTopY, highestTopY, lowestBottomY, highestBottomY);
		state.Check(measured, "a built wall can be measured");
		state.CheckNear(highestTopY - lowestTopY, 0, 0.0001,
			"the wall top is completely flat over uneven ground");
		state.CheckNear(lowestTopY, 50.5758, RV_TEST_TOLERANCE,
			"every top vertex sits on the resolved plane (lowest)");
		state.CheckNear(highestTopY, 50.5758, RV_TEST_TOLERANCE,
			"every top vertex sits on the resolved plane (highest)");
		state.CheckNear(lowestBottomY, -304.8, RV_TEST_TOLERANCE,
			"every bottom vertex sits on the map floor (lowest)");
		state.CheckNear(highestBottomY, -304.8, RV_TEST_TOLERANCE,
			"every bottom vertex sits on the map floor (highest)");
		for (int corner = 0; corner < hillLoop.Count(); corner++)
		{
			vector top = vertices[corner * 4 + 1];
			state.Check(
				Math.AbsFloat(top[1] - hillLoop[corner][1]) > 4.9,
				string.Format("corner %1 ignores its own ground height", corner));
		}

		state.Check(
			!RV_BoundaryCurtainGeometry.BuildWallVertices(
				hillLoop, -304.8, -304.8, 0.5, vertices)
				&& vertices.IsEmpty(),
			"a top at the floor builds no wall");

		array<vector> flatLoop = {
			Vector(0, 7, 0), Vector(10, 7, 0), Vector(10, 7, 10), Vector(0, 7, 10)
		};
		built = RV_BoundaryCurtainGeometry.BuildWallVertices(
			flatLoop, 7, 3, 0.5, vertices);
		RV_BoundaryCurtainGeometry.MeasureWallVertices(
			vertices, lowestTopY, highestTopY, lowestBottomY, highestBottomY);
		state.Check(built && Math.AbsFloat(highestTopY - 7) <= RV_TEST_TOLERANCE
			&& Math.AbsFloat(lowestBottomY - 3) <= RV_TEST_TOLERANCE,
			"a wall above flat ground keeps the given top and floor");

		// Without terrain the world's surface is read as it is; the walk
		// reads every corner and at most one sample per step along each edge.
		int reads;
		float highest = RV_CurtainSurfaceHeightResolver.MeasureHighestSurfaceAlongLoop(
			GetGame().GetWorld(), flatLoop, 2, reads);
		state.Check(reads == 20,
			string.Format("the clearance walk reads corners and every step (reads=%1)", reads));
		state.Check(highest > -100000,
			"the clearance walk returns a surface height");
	}

	protected static bool ProbeCoversAtFullStrength(
		notnull array<ref RV_CaveProbeBox> boxes,
		vector point,
		float fade)
	{
		foreach (RV_CaveProbeBox box : boxes)
		{
			vector delta = point - box.Centre;
			float along = Math.AbsFloat(vector.Dot(delta, box.Tangent));
			float across = Math.AbsFloat(vector.Dot(delta, box.Outward));
			if (along <= box.Size[0] * 0.5 - fade + 0.01
				&& across <= box.Size[2] * 0.5 - fade + 0.01)
				return true;
		}
		return false;
	}

	protected static void TestCaveProbeLayout(RV_GeometryTestState state)
	{
		array<vector> openInner = {Vector(0, 0, 0), Vector(1000, 0, 0)};
		array<vector> openOuter = {Vector(0, 0, -20), Vector(1000, 0, -20)};
		array<ref RV_CaveProbeBox> boxes = {};
		bool built = RV_CaveProbeLayout.Build(openInner, openOuter, 50, -1, 2, boxes);
		state.Check(built && boxes.Count() == 1,
			"a kilometre of open straight wall uses one cave probe");
		if (built)
		{
			state.Check(ProbeCoversAtFullStrength(boxes, openOuter[0], 2)
				&& ProbeCoversAtFullStrength(boxes, Vector(500, 0, -20), 2)
				&& ProbeCoversAtFullStrength(boxes, openOuter[1], 2),
				"the long probe fully darkens both ends and the middle of the outer wall");
		}

		array<vector> straightInner = {
			Vector(0, 0, 0), Vector(100, 0, 0), Vector(200, 0, 0),
			Vector(200, 0, 100), Vector(0, 0, 100)
		};
		array<vector> straightOuter = {
			Vector(-20, 0, -20), Vector(100, 0, -20), Vector(220, 0, -20),
			Vector(220, 0, 120), Vector(-20, 0, 120)
		};
		built = RV_CaveProbeLayout.Build(straightInner, straightOuter, 50, -1, 2, boxes);
		state.Check(built && boxes.Count() == 4,
			"collinear subdivisions share one cave probe per long side");
		if (built)
		{
			bool outerCovered = true;
			for (int edge = 0; edge < straightOuter.Count(); edge++)
			{
				int next = (edge + 1) % straightOuter.Count();
				outerCovered = outerCovered
					&& ProbeCoversAtFullStrength(boxes, straightOuter[edge], 2)
					&& ProbeCoversAtFullStrength(boxes,
						(straightOuter[edge] + straightOuter[next]) * 0.5, 2);
			}
			state.Check(outerCovered,
				"closed straight sides fully darken every outer corner and midpoint");
		}
		array<vector> seamInner = {
			straightInner[1], straightInner[2], straightInner[3],
			straightInner[4], straightInner[0]
		};
		array<vector> seamOuter = {
			straightOuter[1], straightOuter[2], straightOuter[3],
			straightOuter[4], straightOuter[0]
		};
		built = RV_CaveProbeLayout.Build(seamInner, seamOuter, 50, -1, 2, boxes);
		state.Check(built && boxes.Count() == 4
			&& ProbeCoversAtFullStrength(boxes, seamOuter[0], 2),
			"an authored vertex on a straight does not split its long probe");
		array<vector> smallInner = {
			Vector(0, 0, 0), Vector(10, 0, 0),
			Vector(10, 0, 10), Vector(0, 0, 10)
		};
		array<vector> smallOuter = {
			Vector(-2, 0, -2), Vector(12, 0, -2),
			Vector(12, 0, 12), Vector(-2, 0, 12)
		};
		built = RV_CaveProbeLayout.Build(smallInner, smallOuter, 50, -1, 2, boxes);
		state.Check(built && boxes.Count() >= 3,
			"a small closed wall retains at least three probe boxes");

		array<vector> concaveInner = {
			Vector(0, 0, 0), Vector(200, 0, 0), Vector(200, 0, 100),
			Vector(100, 0, 100), Vector(100, 0, 200), Vector(0, 0, 200)
		};
		array<vector> concaveOuter = {
			Vector(-20, 0, -20), Vector(220, 0, -20), Vector(220, 0, 120),
			Vector(120, 0, 120), Vector(120, 0, 220), Vector(-20, 0, 220)
		};
		built = RV_CaveProbeLayout.Build(concaveInner, concaveOuter, 50, -1, 2, boxes);
		state.Check(built, "a concave band builds cave probe boxes");
		if (built)
		{
			bool outerCovered = true;
			for (int edge = 0; edge < concaveOuter.Count(); edge++)
			{
				int next = (edge + 1) % concaveOuter.Count();
				bool cornerCovered = ProbeCoversAtFullStrength(boxes, concaveOuter[edge], 2);
				bool middleCovered = ProbeCoversAtFullStrength(boxes,
					(concaveOuter[edge] + concaveOuter[next]) * 0.5, 2);
				if (!cornerCovered || !middleCovered)
					PrintFormat("RV_TEST event=probe_gap edge=%1 corner=%2 middle=%3",
						edge, cornerCovered, middleCovered);
				outerCovered = outerCovered && cornerCovered && middleCovered;
			}
			state.Check(outerCovered,
				"the concave band's outer wall remains fully dark");
			state.Check(!ProbeCoversAtFullStrength(boxes, Vector(50, 0, 50), 0),
				"concave probes do not darken ground deep in the play area");
		}
	}

	protected static void TestOuterLoopPairingGeometry(
		RV_GeometryTestState state,
		notnull array<vector> boundaryLoop,
		notnull array<vector> offsetLoop)
	{
		array<vector> pairedDistanceInnerLoop = {};
		array<vector> pairedDistanceOuterLoop = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(
				boundaryLoop,
				offsetLoop,
				pairedDistanceInnerLoop,
				pairedDistanceOuterLoop
			),
			"distance-derived outer curtain retains a complete paired annulus"
		);
		state.Check(
			pairedDistanceInnerLoop.Count() == boundaryLoop.Count()
				&& pairedDistanceOuterLoop.Count() == offsetLoop.Count(),
			"distance-derived pairing preserves its direct corner topology"
		);

		array<vector> irregularEnclosingLoop = {
			Vector(-6, 0, -4),
			Vector(4, 0, -7),
			Vector(14, 0, -5),
			Vector(17, 0, 6),
			Vector(13, 0, 16),
			Vector(3, 0, 18),
			Vector(-7, 0, 12),
			Vector(-9, 0, 3)
		};
		state.Check(
			RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(
				irregularEnclosingLoop,
				boundaryLoop
			),
			"containment accepts an irregular enclosing polygon"
		);
		array<vector> pairedInnerLoop = {};
		array<vector> pairedOuterLoop = {};
		state.Check(
			RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(
				boundaryLoop,
				irregularEnclosingLoop,
				pairedInnerLoop,
				pairedOuterLoop
			),
			"nested-loop pairing joins polygons with unrelated vertex counts"
		);
		state.Check(
			pairedInnerLoop.Count()
				== pairedOuterLoop.Count()
				&& pairedInnerLoop.Count() > irregularEnclosingLoop.Count(),
			"nested-loop pairing retains every perimeter vertex event"
		);

		array<vector> reversedIrregularEnclosingLoop = {};
		int irregularReverseIndex = irregularEnclosingLoop.Count() - 1;
		while (irregularReverseIndex >= 0)
		{
			reversedIrregularEnclosingLoop.Insert(
				irregularEnclosingLoop[irregularReverseIndex]
			);
			irregularReverseIndex--;
		}
		state.Check(
			RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(
				boundaryLoop,
				reversedIrregularEnclosingLoop,
				pairedInnerLoop,
				pairedOuterLoop
			),
			"nested-loop pairing is independent of polygon winding"
		);

		array<vector> notchedOuterLoop = {
			Vector(-5, 0, -5),
			Vector(15, 0, -5),
			Vector(15, 0, 15),
			Vector(6, 0, 15),
			Vector(6, 0, 5),
			Vector(4, 0, 5),
			Vector(4, 0, 15),
			Vector(-5, 0, 15)
		};
		state.Check(
			!RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(
				notchedOuterLoop,
				boundaryLoop
			),
			"outer containment rejects a concave notch crossing an inner edge"
		);
		state.Check(
			!RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(
				boundaryLoop,
				notchedOuterLoop,
				pairedInnerLoop,
				pairedOuterLoop
			),
			"nested-loop pairing fails closed when no complete annulus exists"
		);

		state.Check(
			RV_BoundaryCurtainGeometry
				.IsWallOutsideBoundaryLoops(
					boundaryLoop,
					offsetLoop,
					1
				),
			"outer collision validates the complete nested loop separation"
		);
		array<vector> nearOuterLoop = {
			Vector(-0.5, 0, -0.5),
			Vector(10.5, 0, -0.5),
			Vector(10.5, 0, 10.5),
			Vector(-0.5, 0, 10.5)
		};
		state.Check(
			!RV_BoundaryCurtainGeometry
				.IsWallOutsideBoundaryLoops(
					boundaryLoop,
					nearOuterLoop,
					1
				),
			"outer collision rejects a wall whose inner skin reaches the play zone"
		);

		array<vector> arenaScaleZoneLoop = {
			Vector(200, 0, 0),
			Vector(173.205, 0, 100),
			Vector(100, 0, 173.205),
			Vector(0, 0, 200),
			Vector(-100, 0, 173.205),
			Vector(-173.205, 0, 100),
			Vector(-200, 0, 0),
			Vector(-173.205, 0, -100),
			Vector(-100, 0, -173.205),
			Vector(-9.306, 0, -165.269),
			Vector(58.277, 0, -152.517),
			Vector(142.162, 0, -91.682)
		};
		array<vector> chamferedSquareEnclosingLoop = {
			Vector(-182, 0, -260),
			Vector(182, 0, -260),
			Vector(260, 0, -182),
			Vector(260, 0, 182),
			Vector(182, 0, 260),
			Vector(-182, 0, 260),
			Vector(-260, 0, 182),
			Vector(-260, 0, -182)
		};
		state.Check(
			RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(
				chamferedSquareEnclosingLoop,
				arenaScaleZoneLoop
			),
			"a chamfered square strictly contains an arena-scale twelve-corner zone"
		);
		state.Check(
			RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(
				arenaScaleZoneLoop,
				chamferedSquareEnclosingLoop,
				pairedInnerLoop,
				pairedOuterLoop
			),
			"a chamfered square around an arena-scale zone resolves a complete annulus"
		);
		state.Check(
			RV_BoundaryCurtainGeometry
				.IsWallOutsideBoundaryLoops(
					arenaScaleZoneLoop,
					chamferedSquareEnclosingLoop,
					1
				),
			"a chamfered square around an arena-scale zone keeps its wall outside the zone"
		);

	}

	protected static void TestSaintPierreRoofPairing(RV_GeometryTestState state)
	{
		array<vector> anchors = {
			"890.6 0 -2211.959", "77.736 0 -281.79", "-64.759 0 -80.096",
			"-110.008 0 -69.858", "-317.447 0 49.489", "-301.861 0 113.306",
			"-10.061 0 312.723", "51.165 0 308.77", "81.872 0 177.091", "3743.135 0 -557.934"
		};
		for (int placement = 0; placement < 2; placement++)
		{
			array<vector> rounded = {};
			RV_PolygonFootprint.BuildRoundedFootprint(anchors, 1, rounded);
			RV_ZonePolygon shape = new RV_ZonePolygon();
			shape.Configure(rounded);
			array<vector> segments = {}, inner = {}, outer = {}, pairedInner = {}, pairedOuter = {};
			shape.GetStraightBoundarySegments(segments);
			int fallbacks;
			state.Check(RV_BoundaryCurtainGeometry.BuildBoundaryLoop(segments, inner), "SaintPierre roof inner loop resolves");
			state.Check(RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(shape, segments, 100, outer, fallbacks), "SaintPierre roof outer loop resolves");
			state.Check(RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(inner, outer, pairedInner, pairedOuter), "SaintPierre roof pairs at local and world coordinates");
			array<vector> reversedOuter = {};
			for (int reverseIndex = outer.Count() - 1; reverseIndex >= 0; reverseIndex--) reversedOuter.Insert(outer[reverseIndex]);
			state.Check(RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(inner, reversedOuter, pairedInner, pairedOuter), "SaintPierre roof pairs with opposite outer winding");
			for (int i = 0; i < anchors.Count(); i++) anchors[i] = anchors[i] + "9679.432 0 1553.849";
		}
	}

	// The outer offset collapses each narrow gap's concave arc onto one outer
	// corner, so the arc's vertices share their nearest outer point. Every
	// pairing strategy rejected these fans until they were spread around it.
	protected static void TestCollapsedArcRoofPairing(RV_GeometryTestState state)
	{
		array<vector> anchors = {
			"0 0 0", "25 0 0", "45 0 -150", "65 0 0", "90 0 0", "110 0 -150", "130 0 0", "155 0 0", "155 0 200", "0 0 200"
		};
		array<vector> rounded = {};
		RV_PolygonFootprint.BuildRoundedFootprint(anchors, 0.13, rounded);
		RV_ZonePolygon shape = new RV_ZonePolygon();
		shape.Configure(rounded);
		array<vector> segments = {}, inner = {}, outer = {}, pairedInner = {}, pairedOuter = {};
		shape.GetStraightBoundarySegments(segments);
		int fallbacks;
		state.Check(RV_BoundaryCurtainGeometry.BuildBoundaryLoop(segments, inner), "collapsed-arc comb inner loop resolves");
		state.Check(RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(shape, segments, 15, outer, fallbacks)
			&& outer.Count() < inner.Count(), "collapsed-arc comb outer loop drops its collapsed arcs");
		state.Check(RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(inner, outer, pairedInner, pairedOuter),
			"a roof pairs around concave arcs collapsed onto single outer corners");
	}

	protected static void TestZoneDistance(RV_GeometryTestState state)
	{
		RV_ZoneDistance outside = new RV_ZoneDistance();
		outside.Configure(25, 7);
		state.Check(outside.IsOutside(), "distance sample classifies exterior");
		state.CheckNear(
			outside.GetOutsideDistance(),
			25,
			RV_TEST_TOLERANCE,
			"distance sample exposes outside metres"
		);
		state.CheckNear(
			outside.GetOutsideFraction(100),
			0.25,
			RV_TEST_TOLERANCE,
			"outside distance fraction remains available to extensions"
		);
		state.Check(outside.GetSnapshotSerial() == 7, "distance sample retains snapshot");

		RV_ZoneDistance inside = new RV_ZoneDistance();
		inside.Configure(-4, 8);
		state.Check(inside.IsInside(), "distance sample classifies interior");
		state.CheckNear(
			inside.GetInsideDistance(),
			4,
			RV_TEST_TOLERANCE,
			"distance sample exposes inside metres"
		);
		state.CheckNear(
			inside.GetOutsideFraction(100),
			0,
			RV_TEST_TOLERANCE,
			"outside distance fraction remains zero inside"
		);

		RV_ZoneCircle boundarySource = new RV_ZoneCircle();
		boundarySource.Configure(vector.Zero, 10);
		RV_ZoneQuery zoneQuery = new RV_ZoneQuery(
			boundarySource.CreateSnapshot(),
			17
		);
		RV_BoundaryQuery boundaryQuery = new RV_BoundaryQuery(zoneQuery, 40);
		state.Check(boundaryQuery.IsValid(),
			"boundary query accepts a frozen snapshot and positive Outer Bounds");

		RV_BoundaryPositionSample boundarySample =
			new RV_BoundaryPositionSample();
		state.Check(
			boundaryQuery.SamplePositionInto(vector.Zero, boundarySample),
			"boundary query samples an interior position"
		);
		state.Check(
			boundarySample.IsInside(),
			"boundary progress preserves interior classification"
		);
		state.CheckNear(
			boundarySample.GetOuterBoundsProgress01(),
			0,
			RV_TEST_TOLERANCE,
			"boundary progress clamps the playable interior to zero"
		);
		state.CheckNear(
			boundarySample.GetSignedOuterBoundsPercentage(),
			-25,
			RV_TEST_TOLERANCE,
			"signed boundary percentage preserves interior progress"
		);

		state.Check(
			boundaryQuery.SamplePositionInto(Vector(10, 0, 0), boundarySample),
			"boundary query samples the exact authored boundary"
		);
		state.Check(
			!boundarySample.IsOutside(),
			"the exact authored boundary remains inside"
		);
		state.CheckNear(
			boundarySample.GetOuterBoundsPercentage(),
			0,
			RV_TEST_TOLERANCE,
			"the exact authored boundary is zero percent"
		);
		state.CheckNear(
			boundarySample.GetSignedOuterBoundsPercentage(),
			0,
			RV_TEST_TOLERANCE,
			"signed boundary percentage is zero at the authored boundary"
		);

		state.Check(
			boundaryQuery.SamplePositionInto(Vector(20, 0, 0), boundarySample),
			"boundary query samples logical exterior progress"
		);
		state.Check(boundarySample.IsOutside(),
			"positive logical progress remains outside");
		state.CheckNear(
			boundarySample.GetOuterBoundsProgress01(),
			0.25,
			RV_TEST_TOLERANCE,
			"ten of forty exterior metres is one-quarter progress"
		);
		state.CheckNear(
			boundarySample.GetOuterBoundsPercentage(),
			25,
			RV_TEST_TOLERANCE,
			"ten of forty exterior metres is twenty-five percent"
		);
		state.CheckNear(
			boundarySample.GetSignedOuterBoundsPercentage(),
			25,
			RV_TEST_TOLERANCE,
			"signed boundary percentage preserves exterior progress"
		);
		state.Check(
			boundarySample.GetSnapshotSerial() == 17,
			"boundary sample retains its frozen geometry revision"
		);
		state.CheckNear(
			boundarySample.GetOuterBounds(),
			40,
			RV_TEST_TOLERANCE,
			"boundary sample retains the pass Outer Bounds value"
		);

		boundaryQuery.SamplePositionInto(Vector(50, 0, 0), boundarySample);
		state.CheckNear(
			boundarySample.GetOuterBoundsPercentage(),
			100,
			RV_TEST_TOLERANCE,
			"the logical Outer Bounds position is one hundred percent"
		);
		boundaryQuery.SamplePositionInto(Vector(70, 0, 0), boundarySample);
		state.CheckNear(
			boundarySample.GetOuterBoundsProgress01(),
			1,
			RV_TEST_TOLERANCE,
			"boundary progress clamps positions beyond Outer Bounds"
		);

		RV_BoundaryQuery invalidBoundaryQuery =
			new RV_BoundaryQuery(zoneQuery, 0);
		state.Check(
			!invalidBoundaryQuery.IsValid(),
			"boundary query rejects non-positive Outer Bounds"
		);
	}

	protected static void TestQuickRuleMappings(RV_GeometryTestState state)
	{
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveExposureEV(0, -3),
			0,
			RV_TEST_TOLERANCE,
			"vision rule is neutral at zero strength"
		);
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveExposureEV(0.5, -3),
			-1.5,
			RV_TEST_TOLERANCE,
			"vision rule interpolates exposure"
		);
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveExposureEV(2, -3),
			-3,
			RV_TEST_TOLERANCE,
			"vision rule clamps maximum exposure darkness"
		);
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveVisualStrength(0, 0.990, 0.993, 0.997),
			0,
			RV_TEST_TOLERANCE,
			"vision response remains neutral at zero positional strength"
		);
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveVisualStrength(0.25, 0.990, 0.993, 0.997),
			0.990,
			RV_TEST_TOLERANCE,
			"vision response maps authored early opacity directly"
		);
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveVisualStrength(0.5, 0.990, 0.993, 0.997),
			0.993,
			RV_TEST_TOLERANCE,
			"vision response maps authored midpoint opacity directly"
		);
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveVisualStrength(0.9, 0.990, 0.993, 0.997),
			0.9962,
			RV_TEST_TOLERANCE,
			"vision response darkens meaningfully before the endpoint"
		);
		state.CheckNear(
			RV_RuleVisionDarkeningComponent.ResolveVisualStrength(1, 0.990, 0.993, 0.997),
			0.997,
			RV_TEST_TOLERANCE,
			"vision response respects maximum opacity"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(10, 10, 90, -100),
			0,
			RV_TEST_TOLERANCE,
			"vision window starts at zero strength"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(50, 10, 90, -100),
			0.5,
			RV_TEST_TOLERANCE,
			"vision window maps its midpoint to half strength"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(90, 10, 90, -100),
			1,
			RV_TEST_TOLERANCE,
			"vision window reaches full strength at its end"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(120, 10, 90, -100),
			1,
			RV_TEST_TOLERANCE,
			"vision window stays clamped beyond Outer Bounds"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(-10, -10, 10, -100),
			0,
			RV_TEST_TOLERANCE,
			"chromatic aberration begins at zero strength inside the boundary"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(0, -10, 10, -100),
			0.5,
			RV_TEST_TOLERANCE,
			"chromatic aberration reaches half strength at the boundary"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(10, -10, 10, -100),
			1,
			RV_TEST_TOLERANCE,
			"chromatic aberration reaches full strength outside the boundary"
		);
		state.CheckNear(
			RV_RuleChromaticAberrationComponent.ResolveChromAberPower(0.5, 0.05),
			0.025,
			RV_TEST_TOLERANCE,
			"chromatic aberration scales native power by strength"
		);
		state.CheckNear(
			SCR_RegenerationScreenEffect.RV_ResolveComposedChromAberPower(
				0.04,
				0.025
			),
			0.04,
			RV_TEST_TOLERANCE,
			"chromatic aberration preserves a stronger native morphine pulse"
		);
		state.CheckNear(
			SCR_RegenerationScreenEffect.RV_ResolveComposedChromAberPower(
				0.01,
				0.05
			),
			0.05,
			RV_TEST_TOLERANCE,
			"chromatic aberration applies stronger zone power"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(0, 0, 100),
			0,
			RV_TEST_TOLERANCE,
			"radio percentage window preserves range at its start"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(50, 0, 100),
			0.5,
			RV_TEST_TOLERANCE,
			"radio percentage window reaches half strength at its midpoint"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(100, 0, 100),
			1,
			RV_TEST_TOLERANCE,
			"radio percentage window reaches full strength at its end"
		);
		state.CheckNear(
			RV_RuleRadioRangeComponent.ResolveRange(1300, 1, 0),
			1300,
			RV_TEST_TOLERANCE,
			"radio rule preserves range inside"
		);
		state.CheckNear(
			RV_RuleRadioRangeComponent.ResolveRange(1300, 1, 1),
			1,
			RV_TEST_TOLERANCE,
			"radio rule reaches practical minimum"
		);
		state.CheckNear(
			RV_RuleRadioRangeComponent.ResolveRange(1300, 1, 0.5),
			650.5,
			RV_TEST_TOLERANCE,
			"radio rule interpolates range"
		);
		state.CheckNear(
			RV_RuleRadioRangeComponent.ResolveRange(1300, 1, 2),
			1,
			RV_TEST_TOLERANCE,
			"radio rule clamps outside intensity"
		);
		state.CheckNear(
			RV_RuleRadioRangeComponent.ResolveRange(0, 1, 1),
			0,
			RV_TEST_TOLERANCE,
			"radio rule never enables a disabled transceiver"
		);
		state.CheckNear(
			RV_RuleRadioRangeComponent.ResolveRange(-1, 1, 1),
			-1,
			RV_TEST_TOLERANCE,
			"radio rule preserves a negative sentinel range"
		);
		state.CheckNear(
			RV_RadioRangeState.ResolveObservedBaseline(
				1300,
				900,
				650.5,
				true
			),
			900,
			RV_TEST_TOLERANCE,
			"radio rule adopts an external active range change as baseline"
		);
		state.CheckNear(
			RV_RadioRangeState.ResolveObservedBaseline(
				1300,
				900,
				1300,
				false
			),
			1300,
			RV_TEST_TOLERANCE,
			"radio rule keeps the captured baseline before its first write"
		);
	}

	protected static void TestVehicleEffectsMapping(RV_GeometryTestState state)
	{
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(0, 0, 100),
			0,
			RV_TEST_TOLERANCE,
			"vehicle percentage window starts at zero strength"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(50, 0, 100),
			0.5,
			RV_TEST_TOLERANCE,
			"vehicle percentage window reaches half strength at its midpoint"
		);
		state.CheckNear(
			RV_RuntimeRuleComponent.ResolveStrength(100, 0, 100),
			1,
			RV_TEST_TOLERANCE,
			"vehicle percentage window reaches full strength at its end"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveZoneDPS(1000, 0.05, 1),
			50,
			RV_TEST_TOLERANCE,
			"vehicle rule reaches its full fractional DPS"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveZoneDPS(1000, 0.05, 0.25),
			12.5,
			RV_TEST_TOLERANCE,
			"vehicle rule scales DPS by percentage-window strength"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveZoneDPS(1000, 0.05, 2),
			50,
			RV_TEST_TOLERANCE,
			"vehicle rule clamps strength"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveZoneDPS(-100, -0.5, 1),
			0,
			RV_TEST_TOLERANCE,
			"vehicle rule rejects negative health and tuning"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAppliedDPS(12.5, 30),
			30,
			RV_TEST_TOLERANCE,
			"vehicle rule preserves a stronger existing TRUE DOT"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAppliedDPS(50, 30),
			50,
			RV_TEST_TOLERANCE,
			"vehicle rule applies its DOT above a weaker baseline"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveFeedbackPresentationStrength(
				0
			),
			0,
			RV_TEST_TOLERANCE,
			"vehicle feedback is absent at zero strength"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveFeedbackPresentationStrength(
				0.01
			),
			0.1,
			RV_TEST_TOLERANCE,
			"vehicle feedback enters its first presentation stage"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveFeedbackPresentationStrength(
				0.51
			),
			0.6,
			RV_TEST_TOLERANCE,
			"vehicle feedback advances in ten-percent stages"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveFeedbackPresentationStrength(
				2
			),
			1,
			RV_TEST_TOLERANCE,
			"vehicle feedback clamps to full strength"
		);

		vector automaticAnchor =
			RV_RuleVehicleEffectsComponent.ResolveFeedbackLocalAnchor(
				null,
				Vector(-2, -1, -4),
				Vector(2, 3, 6),
				Vector(1, 2, 3)
			);
		state.CheckNear(
			automaticAnchor[0],
			1,
			RV_TEST_TOLERANCE,
			"vehicle feedback centres its bounds-relative X anchor"
		);
		state.CheckNear(
			automaticAnchor[1],
			4.4,
			RV_TEST_TOLERANCE,
			"vehicle feedback falls back to eighty-five-percent height without physics"
		);
		state.CheckNear(
			automaticAnchor[2],
			4,
			RV_TEST_TOLERANCE,
			"vehicle feedback centres its bounds-relative Z anchor"
		);

		vector fallbackAnchor =
			RV_RuleVehicleEffectsComponent.ResolveFeedbackLocalAnchor(
				null,
				vector.Zero,
				vector.Zero,
				Vector(1, 2, 3)
			);
		state.CheckNear(
			fallbackAnchor[0],
			1,
			RV_TEST_TOLERANCE,
			"vehicle feedback falls back to the offset for degenerate bounds X"
		);
		state.CheckNear(
			fallbackAnchor[1],
			2,
			RV_TEST_TOLERANCE,
			"vehicle feedback falls back to the offset for degenerate bounds Y"
		);
		state.CheckNear(
			fallbackAnchor[2],
			3,
			RV_TEST_TOLERANCE,
			"vehicle feedback falls back to the offset for degenerate bounds Z"
		);

		// The bed's loudness is baked per stage in the audio project, so the
		// script contract is which stage gets selected, not what gain is applied.
		state.CheckNear(
			RV_VehicleDamageFeedbackComponent.ResolveStaticStage(0, 11, 1),
			1,
			0.25,
			"vehicle static bed sits on its quietest stage at minimum strength"
		);
		state.CheckNear(
			RV_VehicleDamageFeedbackComponent.ResolveStaticStage(1, 11, 1),
			11,
			0.25,
			"vehicle static bed reaches its loudest stage at full strength"
		);
		state.CheckNear(
			RV_VehicleDamageFeedbackComponent.ResolveStaticStage(0.5, 11, 1),
			6,
			0.25,
			"vehicle static bed lands mid-ladder at half strength"
		);
		state.CheckNear(
			RV_VehicleDamageFeedbackComponent.ResolveStaticStage(1, 11, 0.5),
			6,
			0.25,
			"vehicle static bed volume scale caps how far up the ladder it climbs"
		);
		state.CheckNear(
			RV_VehicleDamageFeedbackComponent.ResolveStaticStage(1, 11, 0),
			0,
			0.25,
			"vehicle static bed volume zero selects no stage at all"
		);
		// Stage 0 means silence and stage 1 means the quietest audible bed, so a
		// positive strength must never collapse to 0 and be mistaken for a mute.
		state.CheckNear(
			RV_VehicleDamageFeedbackComponent.ResolveStaticStage(0.001, 11, 1),
			1,
			0.25,
			"vehicle static bed never returns the mute stage for a live strength"
		);

		// The corona's shape is authored in the .ptc; the only thing script still
		// computes is where to centre the effect on the vehicle. A wrong centre
		// puts the whole glow off the bodywork and is not observable in a log.
		vector coronaDimensions;
		vector coronaCentre;
		bool coronaResolved = RV_VehicleDamageFeedbackComponent.ResolveCoronaBox(
			Vector(-1, 0, -2.3),
			Vector(1, 1.7, 2.3),
			coronaDimensions,
			coronaCentre
		);
		state.Check(
			coronaResolved,
			"vehicle corona box resolves for a plausible vehicle hull"
		);
		state.CheckNear(
			coronaDimensions[0],
			2,
			RV_TEST_TOLERANCE,
			"vehicle corona box reports the hull width as a dimension"
		);
		state.CheckNear(
			coronaDimensions[2],
			4.6,
			RV_TEST_TOLERANCE,
			"vehicle corona box reports the hull length as a dimension"
		);
		state.CheckNear(
			coronaCentre[1],
			0.85,
			RV_TEST_TOLERANCE,
			"vehicle corona box centres on the hull rather than its origin"
		);
		state.Check(
			!RV_VehicleDamageFeedbackComponent.ResolveCoronaBox(
				Vector(-1, 0, -2.3),
				Vector(1, 0, 2.3),
				coronaDimensions,
				coronaCentre
			),
			"vehicle corona box refuses a degenerate hull instead of collapsing"
		);

	}


	// The impairment mappings had no coverage before the vehicle effects
	// merge. These are the three pure helpers the force path depends on.
	protected static void TestVehicleImpairmentMapping(RV_GeometryTestState state)
	{
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ShapeStrength(0.25, 1),
			0.25,
			RV_TEST_TOLERANCE,
			"strength exponent of one is the identity"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ShapeStrength(0.25, 0.5),
			0.5,
			RV_TEST_TOLERANCE,
			"square-root shaping reaches half strength a quarter of the way out"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ShapeStrength(0.5, 0.5),
			0.70710678,
			RV_TEST_TOLERANCE,
			"square-root shaping reaches root-half strength at the midpoint"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ShapeStrength(1, 0.5),
			1,
			RV_TEST_TOLERANCE,
			"shaping leaves full strength at full strength for any exponent"
		);
		// Math.Pow(0, 0) is one, so a zero position must short-circuit before
		// shaping or the ramp becomes a step at the start percentage.
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ShapeStrength(0, 0),
			0,
			RV_TEST_TOLERANCE,
			"shaping keeps zero at zero even for a zero exponent"
		);

		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveDirectionScale(1, 0.5),
			1,
			RV_TEST_TOLERANCE,
			"heading straight out keeps full strength"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveDirectionScale(-1, 0.5),
			0.5,
			RV_TEST_TOLERANCE,
			"heading straight back in falls to the inbound scale"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveDirectionScale(0, 0.5),
			0.75,
			RV_TEST_TOLERANCE,
			"running parallel to the boundary lands midway"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveDirectionScale(-1, 1),
			1,
			RV_TEST_TOLERANCE,
			"an inbound scale of one removes the directional difference"
		);
		// A negative scale would flip the impulse into thrust and accelerate a
		// fleeing vehicle, so the mapping clamps at zero.
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveDirectionScale(-1, -3),
			0,
			RV_TEST_TOLERANCE,
			"a negative inbound scale clamps to zero rather than becoming thrust"
		);

		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAxisDeceleration(4, 8, 1, 0.02),
			4,
			RV_TEST_TOLERANCE,
			"deceleration is speed-proportional below the ceiling"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAxisDeceleration(4, 8, 10, 0.02),
			8,
			RV_TEST_TOLERANCE,
			"deceleration saturates at the ceiling"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAxisDeceleration(4, 8, 0.05, 0.02),
			0.2,
			RV_TEST_TOLERANCE,
			"a barely-moving axis is decelerated by the gain term alone"
		);
		// The step can never remove more speed than the axis actually has, or
		// the rule would push a vehicle backwards through zero. That clamp only
		// binds once the gain exceeds 1/dt, so this case uses a gain well above
		// the 50 that a 20 ms frame implies.
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAxisDeceleration(200, 1000, 1, 0.02),
			50,
			RV_TEST_TOLERANCE,
			"deceleration is bounded by the speed the axis has this frame"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAxisDeceleration(4, 8, 0, 0.02),
			0,
			RV_TEST_TOLERANCE,
			"a stationary axis is never decelerated"
		);
		state.CheckNear(
			RV_RuleVehicleEffectsComponent.ResolveAxisDeceleration(-4, -8, 10, 0.02),
			0,
			RV_TEST_TOLERANCE,
			"negative tuning cannot produce a negative deceleration"
		);
	}
	protected static RV_ZonePolygon MakeSquare(float minimumX, float minimumZ, float size)
	{
		array<vector> vertices = {
			Vector(minimumX, 0, minimumZ),
			Vector(minimumX + size, 0, minimumZ),
			Vector(minimumX + size, 0, minimumZ + size),
			Vector(minimumX, 0, minimumZ + size)
		};
		RV_ZonePolygon polygon = new RV_ZonePolygon();
		polygon.Configure(vertices);
		return polygon;
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Validation", description: "Exercises the live authored-zone registry and atomic selection contract")]
class RV_PlayZoneRegistryValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class RV_PlayZoneRegistryValidationComponent : SCR_BaseGameModeComponent
{
	protected IEntity m_Owner;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!Replication.IsServer())
		{
			Print("RV_TEST event=zone_registry_skipped reason=proxy");
			return;
		}

		GetGame().GetCallqueue().CallLater(RunValidation, 1, false);
	}

	override void OnGameEnd()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RunValidation);
		super.OnGameEnd();
	}

	protected void RunValidation()
	{
		RV_GeometryTestState state = new RV_GeometryTestState();
		RV_PlayZoneComponent provider;
		RV_PlayZoneSelectionComponent selection;
		if (m_Owner)
		{
			provider = RV_PlayZoneComponent.Cast(
				m_Owner.FindComponent(RV_PlayZoneComponent)
			);
			selection = RV_PlayZoneSelectionComponent.Cast(
				m_Owner.FindComponent(RV_PlayZoneSelectionComponent)
			);
		}
		state.Check(provider != null, "zone registry provider resolves");
		state.Check(selection != null, "zone selection component resolves");
		state.Check(
			selection && selection.SelectZoneById("registry_a")
				&& provider && provider.IsReady(),
			"external selection activates the first requested ID"
		);
		if (!provider || !provider.IsReady() || !selection)
		{
			PrintFormat(
				"RV_TEST event=zone_registry_complete passed=%1 failed=%2",
				state.Passed,
				state.Failed,
				level: LogLevel.ERROR
			);
			return;
		}

		array<string> zoneIds = {};
		provider.GetRegisteredZoneIds(zoneIds);
		state.Check(
			zoneIds.Count() == 2
				&& zoneIds[0] == "registry_a"
				&& zoneIds[1] == "registry_b",
			"registry returns sorted IDs and excludes ambiguous IDs and blank templates"
		);
		state.Check(
			provider.GetActiveZoneId() == "registry_a",
			"first external selection publishes active ID"
		);

		RV_ZoneQuery oldQuery;
		state.Check(
			provider.AcquireQuery(oldQuery),
			"registry acquires pre-selection query"
		);
		int beforeSerial = provider.GetSnapshotSerial();
		state.Check(
			selection.SelectZoneById("registry_a")
				&& provider.GetActiveZoneId() == "registry_a"
				&& provider.GetSnapshotSerial() == beforeSerial,
			"reselecting the active external ID has no snapshot churn"
		);
		state.Check(
			selection.SelectZoneById("registry_b")
				&& selection.GetActiveZoneId() == "registry_b",
			"external selection switches to the requested ID"
		);
		state.Check(
			provider.GetSnapshotSerial() == beforeSerial + 1,
			"zone selection publishes exactly one provider revision"
		);
		state.Check(
			provider.GetActiveZoneId() == "registry_b",
			"zone selection updates active ID"
		);

		IEntity configurationHost = provider.GetConfigurationHost();
		RV_ZoneConfigurationComponent configuration;
		if (configurationHost)
		{
			configuration = RV_ZoneConfigurationComponent.Cast(
				configurationHost.FindComponent(
					RV_ZoneConfigurationComponent
				)
			);
		}
		state.Check(
			configuration && configuration.GetZoneId() == "registry_b",
			"configuration host follows selected zone"
		);

		RV_ZoneShape current = provider.GetZoneShape();
		state.Check(
			current && current.Contains(Vector(192, 1, 128))
				&& !current.Contains(Vector(64, 1, 128)),
			"current snapshot answers against selected geometry"
		);
		// registry_b carries a line veil at local x = 10 keeping the west
		// half: the published veil is cut, the rules boundary is not.
		RV_ZoneShape rulesBoundary = provider.GetRulesBoundaryShape();
		state.Check(
			current && !current.Contains(Vector(207, 1, 128))
				&& current.Contains(Vector(197, 1, 128))
				&& rulesBoundary && rulesBoundary.Contains(Vector(207, 1, 128)),
			"line veil cuts the published veil while the rules boundary keeps the polygon"
		);
		RV_ZoneQuery rulesQuery;
		state.Check(
			provider.AcquireRulesBoundaryQuery(rulesQuery)
				&& rulesQuery.GetShape().Contains(Vector(207, 1, 128)),
			"rules boundary query answers with the uncut polygon"
		);
		RV_CompiledVeilDescriptor lineVeil = provider.GetActiveVeilDescriptor();
		state.Check(
			lineVeil && lineVeil.HasLine() && !lineVeil.HasMotion(),
			"selected zone exposes its compiled line veil"
		);
		array<vector> veilSegments = {};
		if (current)
			current.GetStraightBoundarySegments(veilSegments);
		state.Check(
			veilSegments.Count() == 8,
			"cut veil exposes straight segments for curtains"
		);
		state.Check(
			oldQuery && oldQuery.GetShape().Contains(Vector(64, 1, 128))
				&& !oldQuery.GetShape().Contains(Vector(192, 1, 128)),
			"pre-selection query remains bound to old geometry"
		);

		int selectedSerial = provider.GetSnapshotSerial();
		state.Check(
			provider.SelectZoneById("registry_b")
				&& provider.GetSnapshotSerial() == selectedSerial,
			"reselecting active ID is a no-op"
		);
		state.Check(
			!provider.SelectZoneById("missing")
				&& provider.GetActiveZoneId() == "registry_b"
				&& provider.GetSnapshotSerial() == selectedSerial,
			"unknown ID preserves standing zone"
		);
		state.Check(
			!provider.SelectZoneById("registry_duplicate")
				&& provider.GetActiveZoneId() == "registry_b"
				&& provider.GetSnapshotSerial() == selectedSerial,
			"disabled malformed fixture ID is not selectable"
		);

		RV_ZoneQuery retainedAvailableQuery;
		state.Check(
			provider.AcquireQuery(retainedAvailableQuery),
			"runtime gate acquires query before suppression"
		);
		int beforeAvailabilitySerial = provider.GetSnapshotSerial();
		string retainedZoneId = provider.GetActiveZoneId();
		state.Check(
			provider.SetRuntimeAvailable(false)
				&& !provider.IsRuntimeAvailable()
				&& !provider.IsReady()
				&& provider.GetStatus() == RV_EPlayZoneStatus.CLEARED
				&& !provider.GetZoneShape()
				&& provider.GetActiveZoneId() == retainedZoneId
				&& provider.GetSnapshotSerial()
					== beforeAvailabilitySerial + 1,
			"runtime gate clears queries without discarding active zone identity"
		);
		RV_ZoneQuery unavailableQuery;
		state.Check(
			!provider.AcquireQuery(unavailableQuery),
			"runtime gate rejects new queries while suppressed"
		);
		state.Check(
			provider.BeginRetainedQueryScope()
				&& !provider.IsRuntimeAvailable()
				&& !provider.IsReady()
				&& provider.GetStatus() == RV_EPlayZoneStatus.CLEARED
				&& !provider.GetZoneShape()
				&& !provider.SetRuntimeAvailable(true),
			"authority retained-query scope does not publish the suppressed zone"
		);
		RV_ZoneQuery retainedScopeQuery;
		state.Check(
			provider.AcquireQuery(retainedScopeQuery)
				&& retainedScopeQuery.GetShape().Contains(
					Vector(192, 1, 128)
				),
			"authority retained-query scope can read the selected snapshot"
		);
		state.Check(
			provider.EndRetainedQueryScope(),
			"authority retained-query scope closes cleanly"
		);
		RV_ZoneQuery afterRetainedScopeQuery;
		state.Check(
			!provider.AcquireQuery(afterRetainedScopeQuery),
			"runtime gate rejects new queries again after retained scope"
		);
		state.Check(
			retainedAvailableQuery
				&& retainedAvailableQuery.GetShape().Contains(
					Vector(192, 1, 128)
				),
			"runtime gate preserves an already-acquired immutable query"
		);
		state.Check(
			provider.SetRuntimeAvailable(true)
				&& provider.IsRuntimeAvailable()
				&& provider.IsReady()
				&& provider.GetActiveZoneId() == retainedZoneId
				&& provider.GetSnapshotSerial()
					== beforeAvailabilitySerial + 2,
			"runtime gate restores the retained zone in one revision"
		);
		RV_ZoneQuery restoredQuery;
		state.Check(
			provider.AcquireQuery(restoredQuery)
				&& restoredQuery.GetShape().Contains(Vector(192, 1, 128)),
			"runtime gate restores new queries against the same zone"
		);
		state.Check(
			provider.SetRuntimeAvailable(false)
				&& provider.BeginRetainedQueryScope(),
			"atomic retained restore starts from a suppressed authority scope"
		);
		RV_ZoneQuery atomicRetainedQuery;
		state.Check(
			provider.AcquireQuery(atomicRetainedQuery)
				&& atomicRetainedQuery.GetShape().Contains(
					Vector(192, 1, 128)
				),
			"atomic retained restore keeps authority geometry queryable"
		);
		state.Check(
			provider.RestoreRuntimeAvailabilityFromRetainedQueryScope()
				&& provider.IsRuntimeAvailable()
				&& provider.IsReady(),
			"atomic retained restore closes the final scope and republishes runtime state"
		);
		RV_ZoneQuery atomicRestoredQuery;
		state.Check(
			provider.AcquireQuery(atomicRestoredQuery)
				&& atomicRestoredQuery.GetShape().Contains(
					Vector(192, 1, 128)
				),
			"atomic retained restore publishes the same selected zone"
		);

		LogLevel resultLevel = LogLevel.NORMAL;
		if (state.Failed > 0)
			resultLevel = LogLevel.ERROR;
		PrintFormat(
			"RV_TEST event=zone_registry_complete passed=%1 failed=%2",
			state.Passed,
			state.Failed,
			level: resultLevel
		);
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Validation", description: "Runs RainbowVeil's world-free geometry fixtures once when initialized")]
class RV_GeometryValidationComponentClass : ScriptComponentClass
{
}

class RV_GeometryValidationComponent : ScriptComponent
{
	protected static bool s_bRanInProcess;

	[Attribute("1", UIWidgets.CheckBox, "Run the geometry fixture once in this process.", category: "RainbowVeil/Validation")]
	protected bool m_bRunOnInit;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		if (!m_bRunOnInit || s_bRanInProcess)
			return;

		s_bRanInProcess = true;
		RV_GeometryTestSuite.RunAll();
		RV_AuthoringCompilerTestSuite.RunAll();
		RV_VeilModifierTestSuite.RunAll();
		RV_ZoneMembershipTestSuite.RunAll();
	}
}
