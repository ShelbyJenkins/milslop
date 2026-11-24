// World-free coverage for the veil modifiers: the line cut and the straight
// wall's schedule. The ownership rules live in RV_AuthoringCompilerTestSuite;
// the loaded-world fixture in RV_GeometryValidation proves the play zone
// publishes the cut veil.

class RV_VeilModifierTestSuite
{
	protected static const float RV_TOLERANCE = 0.001;

	static bool RunAll()
	{
		RV_GeometryTestState state = new RV_GeometryTestState();
		TestLineCut(state);
		TestLineRejections(state);
		TestStraightWallFixedHeading(state);
		TestStraightWallSpeedRamps(state);
		TestStraightWallScheduleEdgeCases(state);
		TestStraightWallField(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.Failed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"RV_VEIL_TEST event=complete passed=%1 failed=%2",
			state.Passed,
			state.Failed,
			level: level
		);
		return state.Failed == 0;
	}

	protected static void TestStraightWallField(RV_GeometryTestState state)
	{
		state.CheckNear(RV_WallGravity.ClosingSpeed(5.5, vector.Zero, "0 0 1"), 5.5, 0.001, "stationary body closes at wall speed");
		state.CheckNear(RV_WallGravity.ClosingSpeed(0.25, "0 0 -8", "0 0 1"), 8.25, 0.001, "approach velocity adds to wall closing speed");
		state.CheckNear(RV_WallGravity.ClosingSpeed(5.5, "0 0 3", "0 0 1"), 2.5, 0.001, "outward velocity reduces closing speed");
		state.CheckNear(RV_WallGravity.ClosingSpeed(5.5, "0 0 8", "0 0 1"), 0, 0.001, "separating body has no closing speed");
		state.CheckNear(RV_WallGravity.ClosingSpeed(5.5, "8 4 0", "0 0 1"), 5.5, 0.001, "sideways and vertical motion do not increase closing speed");
		RV_ZoneStraightWall wall = new RV_ZoneStraightWall();
		wall.ConfigureWall("-10 0 0", "10 0 0", true);
		vector inward;
		wall.GetBoundaryInwardNormal(vector.Zero, inward);
		vector clipped = RV_WallCamera.Constrain(-inward * 52, wall, 50);
		state.CheckNear(50 - wall.SignedDistance(clipped), 2.8, 0.001, "third-person camera remains in front of visible skin");
		vector safe = inward * 10;
		state.CheckNear(vector.Distance(RV_WallCamera.Constrain(safe, wall, 50), safe), 0, 0.001, "safe camera is unchanged");
	}

	protected static void TestStraightWallSpeedRamps(RV_GeometryTestState state)
	{
		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		descriptor.m_eShapeKind = RV_EVeilShapeKind.STRAIGHT_WALL;
		descriptor.m_aLinePoints = {Vector(-10, 0, 0), Vector(10, 0, 0)};
		descriptor.m_aMovementPoints = {
			new RV_StraightWallMovementPoint(0, 0.25),
			new RV_StraightWallMovementPoint(112.77488, 0.25, RV_EStraightWallTransition.LINEAR_RAMP),
			new RV_StraightWallMovementPoint(627.114, 5.5, RV_EStraightWallTransition.LINEAR_RAMP),
			new RV_StraightWallMovementPoint(1327.114, 10.0555555556)};
		RV_VeilMotionParameters parameters = new RV_VeilMotionParameters();
		RV_StraightWallSchedule schedule;
		string failure;
		state.Check(RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "two-stage wall ramp resolves");
		if (!schedule) return;
		state.CheckNear(schedule.GetTimeAtDistance(627.114), 630, 0.002, "lighthouse crossing at 10:30");
		state.CheckNear(schedule.GetSpeedAtTime(630), 5.5, 0.001, "5.5 m/s at lighthouse");
		state.CheckNear(schedule.GetDistanceAtTime(720), 1327.114, 0.002, "700 m final section ends at 12:00");
		state.CheckNear(schedule.m_fDuration, 720, 0.002, "twelve-minute duration includes both ramps");
		state.CheckNear(schedule.GetSpeedAtTime(675), 7.777778, 0.001, "final ramp is linear in time");
		for (int i = 0; i <= 40; i++)
		{
			float seconds = schedule.m_fDuration * i / 40;
			state.CheckNear(schedule.GetTimeAtDistance(schedule.GetDistanceAtTime(seconds)), seconds, 0.002, "two-ramp time-distance inverse");
		}
		descriptor.m_aMovementPoints[2].m_eTransition = RV_EStraightWallTransition.HOLD_SPEED;
		state.Check(RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "constant final section resolves");
		state.CheckNear(schedule.m_fDuration, 630 + 700.0 / 5.5, 0.002, "hold transition preserves end-speed cruise");
		descriptor.m_aMovementPoints[2].m_eTransition = RV_EStraightWallTransition.LINEAR_RAMP;
		descriptor.m_aMovementPoints[3].m_fSpeedMetresPerSecond = 50;
		state.Check(RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "50 m/s authored ceiling accepted");
		descriptor.m_aMovementPoints[3].m_fSpeedMetresPerSecond = 50.0277777778;
		state.Check(!RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "above 50 m/s rejected");
		descriptor.m_aMovementPoints[3].m_fSpeedMetresPerSecond = 0;
		state.Check(!RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "zero final speed rejected");
		descriptor.m_aMovementPoints[3].m_fSpeedMetresPerSecond = 2.75;
		state.Check(RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "decelerating final ramp resolves");
		state.CheckNear(schedule.GetTimeAtDistance(schedule.m_fLength), schedule.m_fDuration, 0.002, "decelerating ramp reaches destination");
	}

	protected static void TestStraightWallScheduleEdgeCases(RV_GeometryTestState state)
	{
		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		descriptor.m_eShapeKind = RV_EVeilShapeKind.STRAIGHT_WALL;
		descriptor.m_aLinePoints = {Vector(-10, 0, 0), Vector(10, 0, 0)};
		descriptor.m_aMovementPoints = {
			new RV_StraightWallMovementPoint(0, 2, RV_EStraightWallTransition.EASE_IN_RAMP),
			new RV_StraightWallMovementPoint(40, 8)};
		RV_VeilMotionParameters parameters = new RV_VeilMotionParameters();
		RV_StraightWallSchedule schedule;
		string failure;

		// Over ten seconds, v(t) = 2 + 0.06 t^2 covers forty metres.
		state.Check(RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "ease-in schedule resolves");
		if (!schedule) return;
		state.CheckNear(schedule.m_fDuration, 10, RV_TOLERANCE, "ease-in arrival time");
		state.CheckNear(schedule.GetSpeedAtTime(5), 3.5, RV_TOLERANCE, "ease-in midpoint speed");
		state.CheckNear(schedule.GetDistanceAtTime(5), 12.5, RV_TOLERANCE, "ease-in midpoint distance");
		state.CheckNear(schedule.GetTimeAtDistance(12.5), 5, RV_TOLERANCE, "ease-in distance-to-time inverse");
		state.CheckNear(schedule.GetDistanceAtTime(10), 40, RV_TOLERANCE, "ease-in reaches finish");

		descriptor.m_aMovementPoints[0].m_fSpeedMetresPerSecond = 0;
		descriptor.m_aMovementPoints[0].m_eTransition = RV_EStraightWallTransition.LINEAR_RAMP;
		state.Check(RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "linear ramp can start from rest");
		if (!schedule) return;
		state.CheckNear(schedule.m_fDuration, 10, RV_TOLERANCE, "linear ramp from rest arrival time");
		state.CheckNear(schedule.GetSpeedAtTime(0), 0, RV_TOLERANCE, "ramp starts at zero speed");
		state.CheckNear(schedule.GetTimeAtDistance(0), 0, RV_TOLERANCE, "inverse at rest avoids division by zero");
		state.CheckNear(schedule.GetDistanceAtTime(5), 10, RV_TOLERANCE, "linear ramp accelerates from rest");
		state.CheckNear(schedule.GetTimeAtDistance(10), 5, RV_TOLERANCE, "linear ramp from rest inverse");
		descriptor.m_aMovementPoints[0].m_eTransition = RV_EStraightWallTransition.EASE_IN_RAMP;
		state.Check(RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "ease-in can start from rest");
		if (!schedule) return;
		state.CheckNear(schedule.m_fDuration, 15, RV_TOLERANCE, "ease-in from rest arrival time");
		state.CheckNear(schedule.GetDistanceAtTime(7.5), 5, RV_TOLERANCE, "ease-in from rest midpoint distance");
		state.CheckNear(schedule.GetTimeAtDistance(5), 7.5, RV_TOLERANCE, "ease-in from rest inverse");
		descriptor.m_aMovementPoints[0].m_eTransition = RV_EStraightWallTransition.HOLD_SPEED;
		state.Check(!RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "zero-speed hold cannot reach next point");

		descriptor.m_aMovementPoints = {
			new RV_StraightWallMovementPoint(0, 2),
			new RV_StraightWallMovementPoint(20, 2),
			new RV_StraightWallMovementPoint(20, 4),
			new RV_StraightWallMovementPoint(40, 4)};
		state.Check(!RV_StraightWallPath.ResolveSchedule(descriptor, parameters, schedule, failure), "overlapping movement points rejected");
		state.Check(failure == "straight_wall_points_overlap_or_next_point_unreachable:index=1", "overlap identifies the invalid interval");
		state.Check(schedule == null, "overlap does not publish a partial schedule");
	}

	protected static void TestStraightWallFixedHeading(RV_GeometryTestState state)
	{
		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		descriptor.m_eShapeKind = RV_EVeilShapeKind.STRAIGHT_WALL;
		descriptor.m_aLinePoints = {Vector(4471.829, 23.08, 10486.517), Vector(4567.104, 17.286, 10642.969)};
		descriptor.m_fWorldWallHalfLength = 30000;
		descriptor.m_StraightTravel = new RV_StraightWallTravel(vector.Zero, Vector(-573.3605, 0, 443.088), vector.Zero);
		array<vector> previous = {};
		RV_ZoneStraightWall wall = new RV_ZoneStraightWall();
		descriptor.ConfigureStraightShape(wall);
		wall.GetStraightBoundarySegments(previous);
		float maximumShear;
		for (int step = 1; step <= 8000; step++)
		{
			descriptor.ConfigureStraightShape(wall, step / 8000.0);
			array<vector> current = {};
			wall.GetStraightBoundarySegments(current);
			maximumShear = Math.Max(maximumShear, vector.DistanceXZ(current[0] - previous[0], current[1] - previous[1]));
			previous.Copy(current);
		}
		state.Check(maximumShear <= 0.01, "60 km diagonal wall keeps fixed heading throughout 8000 translated snapshots");
	}

	protected static void TestLineCut(RV_GeometryTestState state)
	{
		RV_CompiledVeilDescriptor descriptor = MakeSquareDescriptor(20);
		descriptor.m_eShapeKind = RV_EVeilShapeKind.LINE;
		// A north-south line at x = 5; the kept side is west.
		descriptor.m_aLinePoints = {Vector(5, 0, -100), Vector(5, 0, 100)};
		descriptor.m_bLineInsideIsLeft = true;

		RV_ZoneShape veil;
		string failure;
		state.Check(
			RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, veil, failure),
			"line cut builds a veil polygon"
		);
		if (!veil)
			return;

		state.Check(
			RV_ZonePolygon.Cast(veil).GetVertices().Count() == 4,
			"line cut of a square is a four-vertex polygon"
		);
		state.Check(
			veil.Contains(Vector(0, 0, 0)) && veil.Contains(Vector(-19, 0, 0)),
			"line cut keeps the inside half"
		);
		state.Check(
			!veil.Contains(Vector(10, 0, 0)),
			"line cut removes the outside half"
		);
		state.CheckNear(
			veil.SignedDistance(Vector(3, 0, 0)),
			-2,
			RV_TOLERANCE,
			"line cut edge measures from the line"
		);
		array<vector> segments = {};
		veil.GetStraightBoundarySegments(segments);
		state.Check(
			segments.Count() == 8,
			"line cut exposes straight boundary segments for curtains"
		);
		state.Check(
			veil.GetBoundingRadius() > 0 && veil.GetBoundingRadius() < 40,
			"line cut keeps a finite bounding radius"
		);
		state.Check(
			veil.GetPlayableInteriorStatus() == RV_EPlayableInteriorStatus.PRESENT,
			"line cut keeps a playable interior"
		);

		descriptor.m_bLineInsideIsLeft = false;
		RV_ZoneShape flipped;
		state.Check(
			RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, flipped, failure)
				&& flipped.Contains(Vector(10, 0, 0))
				&& !flipped.Contains(Vector(0, 0, 0)),
			"inside side flips which half survives"
		);

		RV_ZonePolygon bound;
		state.Check(
			RV_VeilShapeEvaluator.BuildBoundPolygon(descriptor, bound, failure)
				&& bound.Contains(Vector(10, 0, 0))
				&& bound.Contains(Vector(-10, 0, 0)),
			"rules boundary is the uncut polygon"
		);
	}

	protected static void TestLineRejections(RV_GeometryTestState state)
	{
		RV_CompiledVeilDescriptor descriptor = MakeSquareDescriptor(20);
		descriptor.m_eShapeKind = RV_EVeilShapeKind.LINE;
		descriptor.m_aLinePoints = {Vector(50, 0, -100), Vector(50, 0, 100)};
		RV_ZoneShape veil;
		string failure;
		state.Check(
			!RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, veil, failure)
				&& failure == "line_does_not_cross_polygon",
			"line outside the polygon is rejected"
		);

		descriptor.m_aLinePoints = {Vector(5, 0, 0), Vector(5, 0, 0)};
		failure = "";
		state.Check(
			!RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, veil, failure)
				&& failure == "line_points_coincident",
			"coincident line points are rejected"
		);

		// A U shape cut across both arms leaves two pieces, which the polygon
		// validator reports as self-intersecting overlap along the line.
		RV_CompiledVeilDescriptor concave = new RV_CompiledVeilDescriptor();
		concave.m_eShapeKind = RV_EVeilShapeKind.LINE;
		concave.m_aBoundControlPoints = {
			Vector(-30, 0, -30),
			Vector(30, 0, -30),
			Vector(30, 0, 30),
			Vector(10, 0, 30),
			Vector(10, 0, -10),
			Vector(-10, 0, -10),
			Vector(-10, 0, 30),
			Vector(-30, 0, 30)
		};
		concave.m_aLinePoints = {Vector(-100, 0, 10), Vector(100, 0, 10)};
		failure = "";
		state.Check(
			!RV_VeilShapeEvaluator.BuildStaticVeil(concave, veil, failure)
				&& failure == "line_cut_invalid",
			"cut that splits a concave polygon into two pieces is rejected"
		);
	}

	protected static array<vector> MakeSquare(float halfExtent)
	{
		array<vector> square = {
			Vector(-halfExtent, 0, -halfExtent),
			Vector(halfExtent, 0, -halfExtent),
			Vector(halfExtent, 0, halfExtent),
			Vector(-halfExtent, 0, halfExtent)
		};
		return square;
	}

	protected static RV_CompiledVeilDescriptor MakeSquareDescriptor(
		float halfExtent)
	{
		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		descriptor.m_aBoundControlPoints = MakeSquare(halfExtent);
		return descriptor;
	}
}
