// Converts a PolylineShapeEntity's authored local anchors to the same world
// space used by IEntity.GetOrigin(). GetTransform returns the complete world
// transform, so this remains correct when the shape is nested beneath moved,
// rotated, or scaled authoring parents. It also avoids the analyser's synthetic
// closing anchor.

class RV_PolygonFootprint
{
	// Bound both geometric error and work before the ordinary polygon validator
	// and curtain offset builders see the tessellated outline.
	protected static const float RV_CURVE_ERROR = 0.1;
	protected static const int RV_MAX_ROUNDED_POINTS = 1024;
	protected static const int RV_MAX_CURVE_DEPTH = 12;
	// Rounded points this close are one point. Coordinates resolve only about
	// a millimetre ten kilometres from the origin, so a tighter limit leaves
	// two points where curves meet.
	protected static const float RV_ROUNDED_POINT_MERGE = 0.01;

	static bool GetWorldFootprint(
		PolylineShapeEntity shapeEntity,
		out array<vector> points)
	{
		if (!shapeEntity || !shapeEntity.IsClosed())
			return false;

		array<vector> relativePoints = {};
		shapeEntity.GetPointsPositions(relativePoints);
		if (!relativePoints || relativePoints.Count() < 3)
			return false;

		int pointCount = relativePoints.Count();
		if (pointCount > 3
			&& vector.Distance(
				relativePoints[0],
				relativePoints[pointCount - 1]
			) <= 0.001)
		{
			pointCount--;
		}

		points = {};
		vector worldTransform[4];
		shapeEntity.GetTransform(worldTransform);
		for (int i = 0; i < pointCount; i++)
			points.Insert(relativePoints[i].Multiply4(worldTransform));

		return points.Count() >= 3;
	}

	// World-space anchors of an open or closed polyline: GetWorldFootprint
	// without the closed requirement.
	static bool GetWorldAnchors(PolylineShapeEntity shapeEntity, out array<vector> points, out bool closed)
	{
		points = {};
		closed = false;
		if (!shapeEntity)
			return false;

		closed = shapeEntity.IsClosed();
		if (closed)
			return GetWorldFootprint(shapeEntity, points);

		array<vector> relativePoints = {};
		shapeEntity.GetPointsPositions(relativePoints);
		if (!relativePoints || relativePoints.IsEmpty())
			return false;

		vector worldTransform[4];
		shapeEntity.GetTransform(worldTransform);
		foreach (vector relativePoint : relativePoints)
			points.Insert(relativePoint.Multiply4(worldTransform));
		return true;
	}

	// Exactly two distinct world-space points on an open polyline.
	static bool GetOpenLine(PolylineShapeEntity shapeEntity, out array<vector> points)
	{
		bool closed;
		if (!GetWorldAnchors(shapeEntity, points, closed) || closed || points.Count() != 2)
			return false;
		return vector.DistanceXZ(points[0], points[1]) > 0.001;
	}

	static bool BuildShape(
		PolylineShapeEntity shapeEntity,
		out RV_ZonePolygon polygon)
	{
		polygon = null;
		array<vector> points;
		if (!GetWorldFootprint(shapeEntity, points))
			return false;

		polygon = new RV_ZonePolygon();
		polygon.Configure(points);
		// Reject an invalid control polygon loudly: a layer that drops inherited
		// prefab points silently regains them outside Workbench, and the merged
		// outline then crosses.
		if (!polygon.IsValid())
		{
			PrintFormat(
				"RV_AUTHORING event=polygon_rejected entity=%1 reason=control_polygon_invalid points=%2",
				shapeEntity.GetName(),
				points.Count(),
				level: LogLevel.ERROR
			);
			polygon = null;
			return false;
		}
		return true;
	}

	// Each anchor controls a quadratic corner between two points on its adjacent
	// edges. Half-edge trims cannot overlap. The curve meets the remaining straight
	// spans tangentially, never extends beyond the corner's control triangle, and
	// does not replace or add authoring handles. The last corner closes normally.
	static bool BuildRoundedFootprint(
		notnull array<vector> points,
		float roundness,
		notnull array<vector> rounded)
	{
		string failure;
		return BuildRoundedFootprint(points, roundness, rounded, failure);
	}

	static bool BuildRoundedFootprint(
		notnull array<vector> points,
		float roundness,
		notnull array<vector> rounded,
		out string failure)
	{
		failure = "";
		rounded.Clear();
		int count = points.Count();
		if (count < 3 || count > RV_MAX_ROUNDED_POINTS)
		{
			failure = string.Format("rounding_anchor_count_out_of_range:%1 (3-%2)", count, RV_MAX_ROUNDED_POINTS);
			return false;
		}

		float trimFraction = Math.Clamp(roundness, 0, 1) * 0.5;
		for (int index = 0; index < count; index++)
		{
			vector corner = points[index];
			vector previous = points[(index + count - 1) % count];
			vector next = points[(index + 1) % count];
			vector incoming = corner - previous;
			vector outgoing = next - corner;
			incoming[1] = 0;
			outgoing[1] = 0;
			float incomingLength = incoming.Length();
			float outgoingLength = outgoing.Length();
			if (incomingLength <= 0.001 || outgoingLength <= 0.001)
			{
				failure = string.Format("rounding_coincident_anchors:%1", index + 1);
				return false;
			}

			float trim = Math.Min(incomingLength, outgoingLength) * trimFraction;
			vector entry = vector.Lerp(corner, previous, trim / incomingLength);
			vector departure = vector.Lerp(corner, next, trim / outgoingLength);
			if (!AppendRoundedPoint(rounded, entry)
				|| !AppendQuadraticCorner(entry, corner, departure, 0, rounded))
			{
				failure = "rounding_subdivision_limit";
				if (rounded.Count() >= RV_MAX_ROUNDED_POINTS)
					failure = string.Format("rounded_polygon_point_limit:%1 (reduce Corner Roundness or simplify the arena outline)", RV_MAX_ROUNDED_POINTS);
				rounded.Clear();
				return false;
			}
		}

		// At full roundness adjacent curves can meet exactly at edge midpoints.
		if (rounded.Count() > 3
			&& vector.Distance(rounded[0], rounded[rounded.Count() - 1]) <= RV_ROUNDED_POINT_MERGE)
		{
			rounded.Remove(rounded.Count() - 1);
		}
		return rounded.Count() >= 3;
	}

	protected static bool AppendRoundedPoint(
		notnull array<vector> rounded,
		vector point)
	{
		if (!rounded.IsEmpty()
			&& vector.Distance(rounded[rounded.Count() - 1], point) <= RV_ROUNDED_POINT_MERGE)
			return true;
		if (rounded.Count() >= RV_MAX_ROUNDED_POINTS)
			return false;
		rounded.Insert(point);
		return true;
	}

	protected static bool AppendQuadraticCorner(
		vector entry,
		vector control,
		vector departure,
		int depth,
		notnull array<vector> rounded)
	{
		// A quadratic's deviation from its linear interpolation is bounded by
		// half the control point's displacement from the chord midpoint.
		vector deviation = control - (entry + departure) * 0.5;
		deviation[1] = 0;
		if (deviation.Length() * 0.5 <= RV_CURVE_ERROR)
			return AppendRoundedPoint(rounded, departure);
		if (depth >= RV_MAX_CURVE_DEPTH)
			return false;

		vector firstControl = (entry + control) * 0.5;
		vector secondControl = (control + departure) * 0.5;
		vector midpoint = (firstControl + secondControl) * 0.5;
		return AppendQuadraticCorner(entry, firstControl, midpoint, depth + 1, rounded)
			&& AppendQuadraticCorner(midpoint, secondControl, departure, depth + 1, rounded);
	}
}
