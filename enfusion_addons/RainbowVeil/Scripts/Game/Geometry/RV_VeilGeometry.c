// Pure horizontal helpers for veil lines: the side a line keeps and cutting a
// polygon with it. No entity, world, or clock access, so the same code is
// exercised world-free by RV_VeilModifierTestSuite.

class RV_VeilGeometry
{
	protected static const float RV_SIDE_EPSILON = 0.001;
	protected static const float RV_MERGE_EPSILON = 0.001;
	protected static const float RV_ORIENTATION_EPSILON = 0.0001;

	// Horizontal unit normal pointing to the kept side of the line from start
	// to end. Left is the counter-clockwise side on the map: east right,
	// north up.
	static bool ComputeLineInwardNormal(vector start, vector end, bool insideIsLeft, out vector inward)
	{
		inward = vector.Zero;
		vector direction = end - start;
		direction[1] = 0;
		if (direction.Length() <= RV_MERGE_EPSILON)
			return false;

		direction.Normalize();
		inward = Vector(-direction[2], 0, direction[0]);
		if (!insideIsLeft)
			inward = -inward;
		return true;
	}

	// Positive on the kept side, negative on the cut side, zero on the line.
	static float SignedSide(vector point, vector linePoint, vector inward)
	{
		vector offset = point - linePoint;
		offset[1] = 0;
		return vector.Dot(offset, inward);
	}

	// True when the polygon has vertices strictly on both sides of the line,
	// so the cut removes something and keeps something.
	static bool LineCrossesPolygon(notnull array<vector> vertices, vector linePoint, vector inward)
	{
		bool hasKept;
		bool hasCut;
		foreach (vector vertex : vertices)
		{
			float side = SignedSide(vertex, linePoint, inward);
			if (side > RV_SIDE_EPSILON)
				hasKept = true;
			else if (side < -RV_SIDE_EPSILON)
				hasCut = true;
		}
		return hasKept && hasCut;
	}

	// Sutherland-Hodgman against one half-plane. The result is the kept part
	// in boundary order. A concave polygon that the line splits into several
	// pieces comes back with overlapping edges along the line, which
	// RV_ZonePolygon then rejects as self-intersecting: the caller must
	// validate the result rather than trust it.
	static bool ClipPolygonByLine(notnull array<vector> vertices, vector linePoint, vector inward,
		notnull array<vector> outClipped)
	{
		outClipped.Clear();
		int count = vertices.Count();
		if (count < 3)
			return false;

		for (int index = 0; index < count; index++)
		{
			vector current = vertices[index];
			vector next = vertices[(index + 1) % count];
			float currentSide = SignedSide(current, linePoint, inward);
			float nextSide = SignedSide(next, linePoint, inward);
			if (currentSide >= -RV_SIDE_EPSILON)
				AppendUnique(outClipped, current);

			bool crosses = (currentSide > RV_SIDE_EPSILON && nextSide < -RV_SIDE_EPSILON)
				|| (currentSide < -RV_SIDE_EPSILON && nextSide > RV_SIDE_EPSILON);
			if (crosses)
			{
				float fraction = currentSide / (currentSide - nextSide);
				AppendUnique(outClipped, vector.Lerp(current, next, fraction));
			}
		}

		if (outClipped.Count() > 1
			&& vector.DistanceXZ(outClipped[0], outClipped[outClipped.Count() - 1]) <= RV_MERGE_EPSILON)
		{
			outClipped.Remove(outClipped.Count() - 1);
		}
		return outClipped.Count() >= 3;
	}

	protected static void AppendUnique(notnull array<vector> points, vector point)
	{
		if (!points.IsEmpty() && vector.DistanceXZ(points[points.Count() - 1], point) <= RV_MERGE_EPSILON)
			return;

		points.Insert(point);
	}
}
