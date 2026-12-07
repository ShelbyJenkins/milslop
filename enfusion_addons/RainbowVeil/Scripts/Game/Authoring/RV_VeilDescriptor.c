// The compiled veil of one zone: the authored closed polygon, the optional line
// cut and the optional motion. A straight-wall zone compiles to a world-spanning wall.

enum RV_EVeilShapeKind
{
	POLYGON,
	LINE,
	STRAIGHT_WALL
}

enum RV_EStraightWallTransition
{
	HOLD_SPEED,
	LINEAR_RAMP,
	EASE_IN_RAMP
}

class RV_StraightWallMovementPoint
{
	float m_fDistance;
	float m_fSpeedMetresPerSecond;
	RV_EStraightWallTransition m_eTransition;

	void RV_StraightWallMovementPoint(float distance = 0, float speedMetresPerSecond = 2.75, RV_EStraightWallTransition transition = RV_EStraightWallTransition.HOLD_SPEED)
	{
		m_fDistance = distance;
		m_fSpeedMetresPerSecond = speedMetresPerSecond;
		m_eTransition = transition;
	}
}

enum RV_EStraightWallVisualCadence
{
	EVERY_FRAME = 1,
	EVERY_SECOND_FRAME = 2,
	EVERY_FOURTH_FRAME = 4
}

// The schedule values a Movement Path supplies; geometry is never part of this object.
class RV_VeilMotionParameters
{
	float m_fStartDelaySeconds;
	RV_EStraightWallVisualCadence m_eVisualCadence = RV_EStraightWallVisualCadence.EVERY_FRAME;
	RV_EStraightWallVisualCadence m_eEffectsCadence = RV_EStraightWallVisualCadence.EVERY_FRAME;

	bool IsValid(out string failure)
	{
		failure = "";
		if (m_fStartDelaySeconds < 0)
			failure = "negative_start_delay";
		return failure.IsEmpty();
	}
}

class RV_CompiledVeilDescriptor
{
	RV_EVeilShapeKind m_eShapeKind = RV_EVeilShapeKind.POLYGON;

	// The zone polygon's Vector Tool anchors in world space, before corner
	// rounding. This is the rules boundary.
	ref array<vector> m_aBoundControlPoints = {};
	float m_fCornerRoundness;

	// Two world-space endpoints when a line veil is present. The kept side is
	// derived from the endpoints, so a moving line keeps its handedness.
	ref array<vector> m_aLinePoints = {};
	bool m_bLineInsideIsLeft = true;
	float m_fRGBCycleDistance = 1000;
	vector m_vWorldMinimum;
	vector m_vWorldMaximum;
	float m_fWorldWallHalfLength;
	float m_fAbsoluteTopY;
	ref RV_StraightWallTravel m_StraightTravel;
	ref array<ref RV_StraightWallMovementPoint> m_aMovementPoints = {};

	// A path zone keeps its own boundary while its linked straight wall moves.
	ref RV_CompiledVeilDescriptor m_MovingWall;
	bool m_bInsideZone;

	ref RV_VeilMotionParameters m_Motion = new RV_VeilMotionParameters();

	// Source modifier entities, reused to recompile when corner roundness changes.
	IEntity m_LineEntity;
	IEntity m_MotionEntity;

	bool HasLine()
	{
		return m_eShapeKind != RV_EVeilShapeKind.POLYGON;
	}

	bool IsStraightWall() { return m_eShapeKind == RV_EVeilShapeKind.STRAIGHT_WALL; }

	// The straight wall a Movement Path moves: this veil, or the wall inside it.
	RV_CompiledVeilDescriptor GetStraightWallVeil()
	{
		if (IsStraightWall())
			return this;
		return m_MovingWall;
	}

	// Resolve once, including both ends of the travel path. A constant length
	// covers the world's complete projection throughout translation, avoiding
	// per-tick clipping, changing emitter counts and native collider rebuilds.
	void ResolveWorldWallLength()
	{
		if (!IsStraightWall())
			return;
		vector tangent = GetLineTangentXZ();
		vector centre = (m_aLinePoints[0] + m_aLinePoints[1]) * 0.5 - (m_vWorldMinimum + m_vWorldMaximum) * 0.5;
		float reach = Math.Max(Math.AbsFloat(vector.Dot(centre, tangent)),
			Math.AbsFloat(vector.Dot(centre + GetTravelOffset(), tangent)));
		m_fWorldWallHalfLength = reach + (Math.AbsFloat(tangent[0]) * (m_vWorldMaximum[0] - m_vWorldMinimum[0])
			+ Math.AbsFloat(tangent[2]) * (m_vWorldMaximum[2] - m_vWorldMinimum[2])) * 0.5 + 100;
	}

	// Cover the corridor at both ends of travel, including movement along the wall.
	void FitToCorridor(notnull array<vector> outline, float margin)
	{
		vector centre = m_StraightTravel.GetStart();
		vector tangent = GetLineTangentXZ();
		float first = float.MAX;
		float last = -float.MAX;
		foreach (vector point : outline)
		{
			float along = vector.Dot(point - centre, tangent);
			first = Math.Min(first, along);
			last = Math.Max(last, along);
		}
		float sideways = vector.Dot(GetTravelOffset(), tangent);
		first -= Math.Max(0, sideways) + margin;
		last += margin - Math.Min(0, sideways);
		m_aLinePoints = {centre + tangent * first, centre + tangent * last};
		m_fWorldWallHalfLength = (last - first) * 0.5;
	}

	// The wall once it has covered this fraction of its Movement Path.
	void ConfigureStraightShape(notnull RV_ZoneStraightWall wall, float travelled = 0)
	{
		vector centre = (m_aLinePoints[0] + m_aLinePoints[1]) * 0.5 + GetTravelOffset() * travelled;
		// The heading stays as authored. Rederived from moved points it drifts, and
		// across kilometres that shears the endpoints enough to reject a translation.
		vector tangent = GetLineTangentXZ();
		wall.ConfigureWall(centre - tangent * m_fWorldWallHalfLength,
			centre + tangent * m_fWorldWallHalfLength, m_bLineInsideIsLeft, m_fAbsoluteTopY);
		wall.SetTravel(m_StraightTravel);
	}

	protected vector GetLineTangentXZ()
	{
		vector tangent = m_aLinePoints[1] - m_aLinePoints[0];
		tangent[1] = 0;
		tangent.Normalize();
		return tangent;
	}

	// How far the Movement Path carries the wall from start to finish.
	vector GetTravelOffset()
	{
		if (!m_StraightTravel)
			return vector.Zero;
		return m_StraightTravel.GetDestination() - m_StraightTravel.GetStart();
	}

	bool HasMotion()
	{
		return m_StraightTravel != null;
	}
}

class RV_VeilShapeEvaluator
{
	protected static const float RV_DISTANCE_EPSILON = 0.001;

	// The rules boundary: the rounded closed polygon, exactly what the zone
	// entity's BuildZoneShape produces.
	static bool BuildBoundPolygon(notnull RV_CompiledVeilDescriptor descriptor, out RV_ZonePolygon bound, out string failure)
	{
		bound = null;
		array<vector> vertices = {};
		if (!RoundControlPoints(descriptor.m_aBoundControlPoints, descriptor.m_fCornerRoundness, vertices, failure))
			return false;
		bound = new RV_ZonePolygon();
		bound.Configure(vertices);
		if (!bound.IsValid())
		{
			failure = "polygon_invalid";
			bound = null;
			return false;
		}
		return true;
	}

	// The veil before any motion: the polygon, cut by the line when present.
	static bool BuildStaticVeilVertices(notnull RV_CompiledVeilDescriptor descriptor, notnull array<vector> outVertices,
		out string failure)
	{
		return ComposeVeilVertices(descriptor, descriptor.m_aBoundControlPoints, descriptor.m_aLinePoints, outVertices, failure);
	}

	static bool BuildStaticVeil(notnull RV_CompiledVeilDescriptor descriptor, out RV_ZoneShape veil, out string failure)
	{
		veil = null;
		array<vector> vertices = {};
		if (!BuildStaticVeilVertices(descriptor, vertices, failure))
			return false;
		if (descriptor.IsStraightWall())
		{
			RV_ZoneStraightWall wall = new RV_ZoneStraightWall();
			descriptor.ConfigureStraightShape(wall);
			veil = wall;
		}
		else
		{
			RV_ZonePolygon polygon = new RV_ZonePolygon();
			polygon.Configure(vertices);
			veil = polygon;
		}
		if (!veil.IsValid())
		{
			failure = "veil_invalid";
			veil = null;
			return false;
		}
		return true;
	}

	// Rounds the polygon control points and, when the descriptor carries a
	// line, cuts the rounded polygon by it. The cut must remove and keep
	// something and must leave one simple polygon.
	static bool ComposeVeilVertices(notnull RV_CompiledVeilDescriptor descriptor, notnull array<vector> polygonControlPoints,
		array<vector> linePoints, notnull array<vector> outVertices, out string failure)
	{
		outVertices.Clear();
		failure = "";
		if (descriptor.IsStraightWall())
			return CopyPoints(linePoints, outVertices);
		array<vector> rounded = {};
		if (!RoundControlPoints(polygonControlPoints, descriptor.m_fCornerRoundness, rounded, failure))
			return false;
		RV_ZonePolygon polygon = new RV_ZonePolygon();
		polygon.Configure(rounded);
		if (!polygon.IsValid())
		{
			failure = "polygon_invalid";
			return false;
		}
		if (!descriptor.HasLine())
		{
			foreach (vector vertex : rounded)
				outVertices.Insert(vertex);
			return true;
		}

		if (!linePoints || linePoints.Count() != 2)
		{
			failure = "line_needs_two_points";
			return false;
		}
		vector inward;
		if (!RV_VeilGeometry.ComputeLineInwardNormal(linePoints[0], linePoints[1], descriptor.m_bLineInsideIsLeft, inward))
		{
			failure = "line_points_coincident";
			return false;
		}
		array<vector> polygonVertices = polygon.GetVertices();
		if (!RV_VeilGeometry.LineCrossesPolygon(polygonVertices, linePoints[0], inward))
		{
			failure = "line_does_not_cross_polygon";
			return false;
		}
		if (!RV_VeilGeometry.ClipPolygonByLine(polygonVertices, linePoints[0], inward, outVertices))
		{
			failure = "line_cut_empty";
			return false;
		}
		RV_ZonePolygon cut = new RV_ZonePolygon();
		cut.Configure(outVertices);
		if (!cut.IsValid())
		{
			outVertices.Clear();
			failure = "line_cut_invalid";
			return false;
		}
		return true;
	}

	protected static bool RoundControlPoints(notnull array<vector> controlPoints, float cornerRoundness,
		notnull array<vector> outVertices, out string failure)
	{
		outVertices.Clear();
		failure = "";
		if (controlPoints.Count() < 3)
		{
			failure = "polygon_needs_three_points";
			return false;
		}
		float roundness = Math.Clamp(cornerRoundness, 0, 1);
		if (roundness <= 0)
			return CopyPoints(controlPoints, outVertices);
		if (!RV_PolygonFootprint.BuildRoundedFootprint(controlPoints, roundness, outVertices, failure))
			return false;
		return true;
	}

	protected static bool CopyPoints(array<vector> source, notnull array<vector> outPoints)
	{
		outPoints.Clear();
		if (!source)
			return false;
		foreach (vector point : source)
			outPoints.Insert(point);
		return !outPoints.IsEmpty();
	}
}
