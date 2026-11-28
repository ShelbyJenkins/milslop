// Shared sampling for checkpoints, progress and authored AI navigation markers.
// Distance is horizontal; the authored height is retained for editor placement.
class MS_RacePathGeometry
{
	static void Read(MS_RaceTrackEntity track, notnull array<vector> points, notnull array<float> distances)
	{
		points.Clear();
		distances.Clear();
		ShapeEntity shape = track.GetCourseShape();
		if (!shape) return;
		array<vector> localPoints = {};
		shape.GenerateTesselatedShape(localPoints);
		foreach (vector local : localPoints)
		{
			vector point = shape.CoordToParent(local);
			float distance;
			int count = points.Count();
			if (count > 0)
			{
				float step = vector.DistanceXZ(points[count - 1], point);
				if (step <= 0.001) continue;
				distance = distances[count - 1] + step;
			}
			points.Insert(point);
			distances.Insert(distance);
		}
	}

	static bool Project(array<vector> points, array<float> distances, vector position, out float distance, out vector point, float minimum = 0, float maximum = float.MAX)
	{
		if (points.Count() < 2) return false;
		float best = float.MAX;
		for (int i = 1; i < points.Count(); i++)
		{
			if (distances[i] < minimum || distances[i - 1] > maximum) continue;
			vector segment = points[i] - points[i - 1];
			segment[1] = 0;
			vector offset = position - points[i - 1];
			offset[1] = 0;
			float length = distances[i] - distances[i - 1];
			// The default float.MAX window divided by a sub-metre segment overflows.
			float first;
			float last = 1;
			if (minimum > distances[i - 1]) first = (minimum - distances[i - 1]) / length;
			if (maximum < distances[i]) last = (maximum - distances[i - 1]) / length;
			float fraction = Math.Clamp(vector.Dot(offset, segment) / segment.LengthSq(), first, last);
			vector candidate = vector.Lerp(points[i - 1], points[i], fraction);
			float separation = vector.DistanceSqXZ(candidate, position);
			if (separation >= best) continue;
			best = separation;
			point = candidate;
			distance = Math.Lerp(distances[i - 1], distances[i], fraction);
		}
		return best < float.MAX;
	}

	static vector PointAt(array<vector> points, array<float> distances, float distance)
	{
		distance = Math.Clamp(distance, 0, distances[distances.Count() - 1]);
		int i = SegmentAt(distances, distance);
		return vector.Lerp(points[i], points[i + 1], (distance - distances[i]) / (distances[i + 1] - distances[i]));
	}

	static int SegmentAt(array<float> distances, float distance)
	{
		int first = 1;
		int last = distances.Count() - 1;
		while (first < last)
		{
			int middle = (first + last) / 2;
			if (distances[middle] < distance) first = middle + 1;
			else last = middle;
		}
		return first - 1;
	}
}
