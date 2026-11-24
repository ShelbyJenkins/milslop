// Grid index and arc-length sampler for closed XZ loops. Queries visit only
// the cells their box touches, keeping curtain layout validation near-linear.

// Plain XZ segment predicates shared by the index and the curtain geometry.
class RV_LoopSegmentMath
{
	static const float RV_EDGE_EPSILON = 0.001;

	static float CrossXZ(vector first, vector second)
	{
		return (first[0] * second[2]) - (first[2] * second[0]);
	}

	static float OrientationXZ(vector a, vector b, vector c) { return CrossXZ(b - a, c - a); }

	static bool IsPointOnSegmentXZ(vector point, vector start, vector end)
	{
		return point[0] >= Math.Min(start[0], end[0]) - RV_EDGE_EPSILON
			&& point[0] <= Math.Max(start[0], end[0]) + RV_EDGE_EPSILON
			&& point[2] >= Math.Min(start[2], end[2]) - RV_EDGE_EPSILON
			&& point[2] <= Math.Max(start[2], end[2]) + RV_EDGE_EPSILON;
	}

	// How far a point's side of a segment may be from zero and still count as
	// on its line. A side is the segment's length times the point's distance
	// from that line, so a segment shorter than a metre needs less: the plain
	// epsilon puts a point a centimetre from an 8 cm segment on its line.
	protected static float SideToleranceXZ(vector start, vector end)
	{
		float lengthSq = (end[0] - start[0]) * (end[0] - start[0]) + (end[2] - start[2]) * (end[2] - start[2]);
		if (lengthSq >= 1)
			return RV_EDGE_EPSILON;
		return RV_EDGE_EPSILON * Math.Sqrt(lengthSq);
	}

	static bool SegmentsIntersectXZ(vector firstStart, vector firstEnd, vector secondStart, vector secondEnd)
	{
		float firstStartSide = CrossXZ(firstEnd - firstStart, secondStart - firstStart);
		float firstEndSide = CrossXZ(firstEnd - firstStart, secondEnd - firstStart);
		float secondStartSide = CrossXZ(secondEnd - secondStart, firstStart - secondStart);
		float secondEndSide = CrossXZ(secondEnd - secondStart, firstEnd - secondStart);
		float firstTolerance = SideToleranceXZ(firstStart, firstEnd);
		float secondTolerance = SideToleranceXZ(secondStart, secondEnd);

		if (((firstStartSide > firstTolerance && firstEndSide < -firstTolerance)
			|| (firstStartSide < -firstTolerance && firstEndSide > firstTolerance))
			&& ((secondStartSide > secondTolerance && secondEndSide < -secondTolerance)
			|| (secondStartSide < -secondTolerance && secondEndSide > secondTolerance)))
		{
			return true;
		}

		if (Math.AbsFloat(firstStartSide) <= firstTolerance && IsPointOnSegmentXZ(secondStart, firstStart, firstEnd))
			return true;
		if (Math.AbsFloat(firstEndSide) <= firstTolerance && IsPointOnSegmentXZ(secondEnd, firstStart, firstEnd))
			return true;
		if (Math.AbsFloat(secondStartSide) <= secondTolerance && IsPointOnSegmentXZ(firstStart, secondStart, secondEnd))
			return true;
		if (Math.AbsFloat(secondEndSide) <= secondTolerance && IsPointOnSegmentXZ(firstEnd, secondStart, secondEnd))
			return true;

		return false;
	}

	// Carries the segment's interpolated height, so callers needing a world
	// position get a usable one. A degenerate segment resolves to its start.
	static vector NearestPointOnSegmentXZ(vector point, vector start, vector end)
	{
		vector segment = end - start;
		float lengthSq = (segment[0] * segment[0]) + (segment[2] * segment[2]);
		if (lengthSq <= RV_EDGE_EPSILON * RV_EDGE_EPSILON)
			return start;

		float fraction = (((point[0] - start[0]) * segment[0]) + ((point[2] - start[2]) * segment[2])) / lengthSq;
		return start + (segment * Math.Clamp(fraction, 0, 1));
	}

	static float PointSegmentDistanceXZ(vector point, vector start, vector end)
	{
		return vector.DistanceXZ(point, NearestPointOnSegmentXZ(point, start, end));
	}

	static float SegmentDistanceXZ(vector firstStart, vector firstEnd, vector secondStart, vector secondEnd)
	{
		if (SegmentsIntersectXZ(firstStart, firstEnd, secondStart, secondEnd))
			return 0;

		float firstStartDistance = PointSegmentDistanceXZ(firstStart, secondStart, secondEnd);
		float firstEndDistance = PointSegmentDistanceXZ(firstEnd, secondStart, secondEnd);
		float secondStartDistance = PointSegmentDistanceXZ(secondStart, firstStart, firstEnd);
		float secondEndDistance = PointSegmentDistanceXZ(secondEnd, firstStart, firstEnd);
		return Math.Min(Math.Min(firstStartDistance, firstEndDistance), Math.Min(secondStartDistance, secondEndDistance));
	}
}

// Uniform grid over a set of XZ segments. FromLoop indexes the edges of a
// closed loop (edge i runs from point i to point i+1, wrapping); FromSegments
// indexes an arbitrary open set such as annulus connectors. Every segment is
// registered in each cell its bounding box overlaps, so a query only visits
// the cells its own bounding box overlaps and de-duplicates with a visit stamp.
class RV_LoopSegmentIndex
{
	protected static const float RV_QUERY_MARGIN = 0.01;
	protected static const int RV_MAX_CELLS_PER_AXIS = 64;

	protected ref array<vector> m_aStarts = {};
	protected ref array<vector> m_aEnds = {};
	protected ref array<ref array<int>> m_aCells = {};
	// Candidates of the query in progress; no query nests another.
	protected ref array<int> m_aCandidates = {};
	protected ref array<int> m_aVisitStamps = {};
	protected int m_iVisitStamp;
	protected bool m_bClosedLoop;
	protected float m_fMinX;
	protected float m_fMinZ;
	protected float m_fMaxX;
	protected float m_fMaxZ;
	protected float m_fCellSize = 1;
	protected int m_iColumns = 1;
	protected int m_iRows = 1;

	static RV_LoopSegmentIndex FromLoop(notnull array<vector> loop)
	{
		int count = loop.Count();
		if (count < 3)
			return null;

		RV_LoopSegmentIndex index = new RV_LoopSegmentIndex();
		index.m_bClosedLoop = true;
		for (int pointIndex = 0; pointIndex < count; pointIndex++)
		{
			index.m_aStarts.Insert(loop[pointIndex]);
			index.m_aEnds.Insert(loop[(pointIndex + 1) % count]);
		}
		index.BuildCells();
		return index;
	}

	static RV_LoopSegmentIndex FromSegments(notnull array<vector> starts, notnull array<vector> ends)
	{
		int count = Math.Min(starts.Count(), ends.Count());
		if (count < 1)
			return null;

		RV_LoopSegmentIndex index = new RV_LoopSegmentIndex();
		for (int segmentIndex = 0; segmentIndex < count; segmentIndex++)
		{
			index.m_aStarts.Insert(starts[segmentIndex]);
			index.m_aEnds.Insert(ends[segmentIndex]);
		}
		index.BuildCells();
		return index;
	}

	vector GetStart(int segmentIndex) { return m_aStarts[segmentIndex]; }
	vector GetEnd(int segmentIndex) { return m_aEnds[segmentIndex]; }

	protected void BuildCells()
	{
		int count = m_aStarts.Count();
		m_fMinX = float.MAX;
		m_fMinZ = float.MAX;
		m_fMaxX = -float.MAX;
		m_fMaxZ = -float.MAX;
		for (int segmentIndex = 0; segmentIndex < count; segmentIndex++)
		{
			vector start = m_aStarts[segmentIndex];
			vector end = m_aEnds[segmentIndex];
			m_fMinX = Math.Min(m_fMinX, Math.Min(start[0], end[0]));
			m_fMaxX = Math.Max(m_fMaxX, Math.Max(start[0], end[0]));
			m_fMinZ = Math.Min(m_fMinZ, Math.Min(start[2], end[2]));
			m_fMaxZ = Math.Max(m_fMaxZ, Math.Max(start[2], end[2]));
		}
		m_fMinX -= RV_QUERY_MARGIN;
		m_fMinZ -= RV_QUERY_MARGIN;
		m_fMaxX += RV_QUERY_MARGIN;
		m_fMaxZ += RV_QUERY_MARGIN;

		// About one cell per segment along the longer axis keeps the cells
		// near the typical edge length, so a query touches a handful of edges.
		int cellsPerAxis = Math.Clamp(Math.Ceil(Math.Sqrt(count)), 1, RV_MAX_CELLS_PER_AXIS);
		float longestExtent = Math.Max(m_fMaxX - m_fMinX, m_fMaxZ - m_fMinZ);
		m_fCellSize = Math.Max(longestExtent / cellsPerAxis, 0.01);
		m_iColumns = Math.Clamp(Math.Ceil((m_fMaxX - m_fMinX) / m_fCellSize), 1, RV_MAX_CELLS_PER_AXIS);
		m_iRows = Math.Clamp(Math.Ceil((m_fMaxZ - m_fMinZ) / m_fCellSize), 1, RV_MAX_CELLS_PER_AXIS);
		m_aCells.Clear();
		m_aCells.Resize(m_iColumns * m_iRows);
		m_aVisitStamps.Clear();
		m_aVisitStamps.Resize(count);

		for (int segmentIndex = 0; segmentIndex < count; segmentIndex++)
		{
			vector start = m_aStarts[segmentIndex];
			vector end = m_aEnds[segmentIndex];
			int firstColumn;
			int lastColumn;
			int firstRow;
			int lastRow;
			ResolveCellRange(Math.Min(start[0], end[0]) - RV_QUERY_MARGIN, Math.Max(start[0], end[0]) + RV_QUERY_MARGIN,
				Math.Min(start[2], end[2]) - RV_QUERY_MARGIN, Math.Max(start[2], end[2]) + RV_QUERY_MARGIN,
				firstColumn, lastColumn, firstRow, lastRow);
			for (int row = firstRow; row <= lastRow; row++)
			{
				for (int column = firstColumn; column <= lastColumn; column++)
				{
					int cellIndex = (row * m_iColumns) + column;
					array<int> cell = m_aCells[cellIndex];
					if (!cell)
					{
						cell = {};
						m_aCells[cellIndex] = cell;
					}
					cell.Insert(segmentIndex);
				}
			}
		}
	}

	// Clamped cell span of an XZ box. Returns false when the box misses the
	// grid entirely, in which case no indexed segment can touch it.
	protected bool ResolveCellRange(float minX, float maxX, float minZ, float maxZ,
		out int firstColumn, out int lastColumn, out int firstRow, out int lastRow)
	{
		firstColumn = 0;
		lastColumn = -1;
		firstRow = 0;
		lastRow = -1;
		if (maxX < m_fMinX || minX > m_fMaxX || maxZ < m_fMinZ || minZ > m_fMaxZ)
			return false;

		firstColumn = Math.Clamp(Math.Floor((minX - m_fMinX) / m_fCellSize), 0, m_iColumns - 1);
		lastColumn = Math.Clamp(Math.Floor((maxX - m_fMinX) / m_fCellSize), 0, m_iColumns - 1);
		firstRow = Math.Clamp(Math.Floor((minZ - m_fMinZ) / m_fCellSize), 0, m_iRows - 1);
		lastRow = Math.Clamp(Math.Floor((maxZ - m_fMinZ) / m_fCellSize), 0, m_iRows - 1);
		return true;
	}

	// Segments whose registered cells overlap the box, each reported once.
	void CollectSegmentsInBox(float minX, float maxX, float minZ, float maxZ, notnull array<int> outSegments)
	{
		outSegments.Clear();
		int firstColumn;
		int lastColumn;
		int firstRow;
		int lastRow;
		if (!ResolveCellRange(minX, maxX, minZ, maxZ, firstColumn, lastColumn, firstRow, lastRow))
			return;

		m_iVisitStamp++;
		for (int row = firstRow; row <= lastRow; row++)
		{
			for (int column = firstColumn; column <= lastColumn; column++)
			{
				array<int> cell = m_aCells[(row * m_iColumns) + column];
				if (!cell)
					continue;

				foreach (int segmentIndex : cell)
				{
					if (m_aVisitStamps[segmentIndex] == m_iVisitStamp)
						continue;

					m_aVisitStamps[segmentIndex] = m_iVisitStamp;
					outSegments.Insert(segmentIndex);
				}
			}
		}
	}

	// Even-odd crossing count along +X, identical to a full-loop scan: every
	// edge crossing the ray to the right of the point sits in the point's row
	// at a column at or beyond the point's, and cells there hold each of them.
	bool IsPointInside(vector point)
	{
		if (!m_bClosedLoop)
			return false;
		if (point[2] < m_fMinZ || point[2] > m_fMaxZ || point[0] < m_fMinX || point[0] > m_fMaxX)
			return false;

		int row = Math.Clamp(Math.Floor((point[2] - m_fMinZ) / m_fCellSize), 0, m_iRows - 1);
		int firstColumn = 0;
		if (point[0] > m_fMinX)
			firstColumn = Math.Clamp(Math.Floor((point[0] - m_fMinX) / m_fCellSize), 0, m_iColumns - 1);

		bool inside;
		m_iVisitStamp++;
		for (int column = firstColumn; column < m_iColumns; column++)
		{
			array<int> cell = m_aCells[(row * m_iColumns) + column];
			if (!cell)
				continue;

			foreach (int segmentIndex : cell)
			{
				if (m_aVisitStamps[segmentIndex] == m_iVisitStamp)
					continue;

				m_aVisitStamps[segmentIndex] = m_iVisitStamp;
				vector current = m_aEnds[segmentIndex];
				vector previous = m_aStarts[segmentIndex];
				bool crosses = (current[2] > point[2]) != (previous[2] > point[2]);
				if (!crosses)
					continue;

				float crossingX = current[0]
					+ ((point[2] - current[2]) * (previous[0] - current[0]) / (previous[2] - current[2]));
				if (point[0] < crossingX)
					inside = !inside;
			}
		}

		return inside;
	}

	bool AnySegmentWithin(vector point, float distance)
	{
		CollectSegmentsNearSegment(point, point, distance, m_aCandidates);
		foreach (int segment : m_aCandidates)
		{
			if (RV_LoopSegmentMath.PointSegmentDistanceXZ(point, m_aStarts[segment], m_aEnds[segment]) <= distance)
				return true;
		}

		return false;
	}

	// Nearest point on the loop within the search radius: the horizontal normal
	// pointing into the loop there, and the signed distance inward from the
	// loop, positive inside. At a corner the nearest point is the vertex, so
	// the normal turns with the query position instead of snapping between the
	// two incident edges. False when no segment lies within the radius.
	bool NearestInward(vector position, float searchRadius, out vector inward, out float distance)
	{
		CollectSegmentsNearSegment(position, position, searchRadius, m_aCandidates);
		float nearest = float.MAX;
		int nearestSegment = -1;
		vector nearestPoint;
		foreach (int segmentIndex : m_aCandidates)
		{
			vector candidate = RV_LoopSegmentMath.NearestPointOnSegmentXZ(position,
				m_aStarts[segmentIndex], m_aEnds[segmentIndex]);
			float candidateDistance = vector.DistanceXZ(position, candidate);
			if (candidateDistance >= nearest)
				continue;

			nearest = candidateDistance;
			nearestPoint = candidate;
			nearestSegment = segmentIndex;
		}

		if (nearestSegment < 0 || nearest > searchRadius)
			return false;

		bool inside = IsPointInside(position);
		distance = nearest;
		inward = Vector(position[0] - nearestPoint[0], 0, position[2] - nearestPoint[2]);
		if (!inside)
		{
			distance = -nearest;
			inward = -inward;
		}

		if (inward.LengthSq() > RV_LoopSegmentMath.RV_EDGE_EPSILON * RV_LoopSegmentMath.RV_EDGE_EPSILON)
		{
			inward.Normalize();
			return true;
		}

		// Standing on the line itself: the offset carries no direction, so take
		// the segment's own perpendicular and point it at the interior.
		vector segment = m_aEnds[nearestSegment] - m_aStarts[nearestSegment];
		inward = Vector(-segment[2], 0, segment[0]);
		if (inward.LengthSq() <= 0)
			return false;

		inward.Normalize();
		if (!IsPointInside(position + (inward * (RV_LoopSegmentMath.RV_EDGE_EPSILON * 10))))
			inward = -inward;
		return true;
	}

	// Nearest indexed segment to a query segment when one lies within cutoff,
	// otherwise float.MAX. Two segments are no closer than their bounding
	// boxes, so a candidate whose box lies beyond the cutoff is not measured.
	float NearestDistanceToSegment(vector start, vector end, float cutoff)
	{
		CollectSegmentsNearSegment(start, end, cutoff, m_aCandidates);
		float minimumX = Math.Min(start[0], end[0]);
		float maximumX = Math.Max(start[0], end[0]);
		float minimumZ = Math.Min(start[2], end[2]);
		float maximumZ = Math.Max(start[2], end[2]);
		float cutoffSq = cutoff * cutoff;
		float nearest = float.MAX;
		foreach (int segmentIndex : m_aCandidates)
		{
			vector segmentStart = m_aStarts[segmentIndex];
			vector segmentEnd = m_aEnds[segmentIndex];
			float gapX = 0;
			if (segmentStart[0] < minimumX && segmentEnd[0] < minimumX)
				gapX = minimumX - Math.Max(segmentStart[0], segmentEnd[0]);
			else if (segmentStart[0] > maximumX && segmentEnd[0] > maximumX)
				gapX = Math.Min(segmentStart[0], segmentEnd[0]) - maximumX;
			float gapZ = 0;
			if (segmentStart[2] < minimumZ && segmentEnd[2] < minimumZ)
				gapZ = minimumZ - Math.Max(segmentStart[2], segmentEnd[2]);
			else if (segmentStart[2] > maximumZ && segmentEnd[2] > maximumZ)
				gapZ = Math.Min(segmentStart[2], segmentEnd[2]) - maximumZ;
			if ((gapX * gapX) + (gapZ * gapZ) > cutoffSq)
				continue;

			nearest = Math.Min(nearest, RV_LoopSegmentMath.SegmentDistanceXZ(start, end, segmentStart, segmentEnd));
			if (nearest <= 0)
				break;
		}
		if (nearest > cutoff)
			return float.MAX;

		return nearest;
	}

	// Index of the first indexed segment crossing the query, or -1. The ignored
	// segment is skipped (a connector against itself).
	int FindIntersectingSegment(vector start, vector end, int ignoredSegment = -1)
	{
		CollectSegmentsNearSegment(start, end, RV_QUERY_MARGIN, m_aCandidates);
		foreach (int segmentIndex : m_aCandidates)
		{
			if (segmentIndex == ignoredSegment)
				continue;

			if (RV_LoopSegmentMath.SegmentsIntersectXZ(start, end, m_aStarts[segmentIndex], m_aEnds[segmentIndex]))
				return segmentIndex;
		}

		return -1;
	}

	// Segments registered near a query segment's box grown by margin.
	void CollectSegmentsNearSegment(vector start, vector end, float margin, notnull array<int> outSegments)
	{
		CollectSegmentsInBox(Math.Min(start[0], end[0]) - margin, Math.Max(start[0], end[0]) + margin,
			Math.Min(start[2], end[2]) - margin, Math.Max(start[2], end[2]) + margin, outSegments);
	}

	// Any two non-adjacent edges of a closed loop crossing or touching.
	bool HasSelfIntersection(out int failedSegment = -1)
	{
		failedSegment = -1;
		if (!m_bClosedLoop)
			return false;

		int count = m_aStarts.Count();
		for (int edgeIndex = 0; edgeIndex < count; edgeIndex++)
		{
			vector start = m_aStarts[edgeIndex];
			vector end = m_aEnds[edgeIndex];
			int nextEdge = (edgeIndex + 1) % count;
			int previousEdge = (edgeIndex + count - 1) % count;
			CollectSegmentsNearSegment(start, end, RV_QUERY_MARGIN, m_aCandidates);
			foreach (int otherEdge : m_aCandidates)
			{
				if (otherEdge <= edgeIndex || otherEdge == nextEdge || otherEdge == previousEdge)
					continue;

				if (RV_LoopSegmentMath.SegmentsIntersectXZ(start, end, m_aStarts[otherEdge], m_aEnds[otherEdge]))
				{
					failedSegment = edgeIndex;
					return true;
				}
			}
		}

		return false;
	}
}

// Cumulative arc lengths of a closed loop, so a point at any perimeter
// progress from any start vertex in either direction is one binary search.
class RV_LoopArcSampler
{
	protected ref array<vector> m_aPoints = {};
	// m_aCumulative[i] is the perimeter distance from point 0 to point i;
	// the final entry is the full loop length.
	protected ref array<float> m_aCumulative = {};
	protected float m_fLength;

	static RV_LoopArcSampler FromLoop(notnull array<vector> loop)
	{
		int count = loop.Count();
		if (count < 3)
			return null;

		RV_LoopArcSampler sampler = new RV_LoopArcSampler();
		float travelled = 0;
		for (int pointIndex = 0; pointIndex < count; pointIndex++)
		{
			sampler.m_aPoints.Insert(loop[pointIndex]);
			sampler.m_aCumulative.Insert(travelled);
			float edgeLength = vector.DistanceXZ(loop[pointIndex], loop[(pointIndex + 1) % count]);
			if (edgeLength <= RV_LoopSegmentMath.RV_EDGE_EPSILON)
				return null;

			travelled += edgeLength;
		}
		sampler.m_aCumulative.Insert(travelled);
		sampler.m_fLength = travelled;
		if (travelled <= RV_LoopSegmentMath.RV_EDGE_EPSILON)
			return null;

		return sampler;
	}

	int Count() { return m_aPoints.Count(); }
	float GetLength() { return m_fLength; }
	vector GetPoint(int pointIndex) { return m_aPoints[WrapIndex(pointIndex)]; }

	// Perimeter distance from point 0 to the vertex, walking forward.
	float GetVertexDistance(int pointIndex) { return m_aCumulative[pointIndex]; }

	// Point at a forward perimeter distance from point 0; any distance wraps.
	vector SampleAtDistance(float distance)
	{
		distance = NormalizeDistance(distance);
		int count = m_aPoints.Count();
		// Largest edge whose start distance is at or before the target.
		int low = 0;
		int high = count - 1;
		while (low < high)
		{
			int middle = (low + high + 1) / 2;
			if (m_aCumulative[middle] <= distance)
				low = middle;
			else
				high = middle - 1;
		}
		vector start = m_aPoints[low];
		vector end = m_aPoints[(low + 1) % count];
		float edgeLength = m_aCumulative[low + 1] - m_aCumulative[low];
		float edgeProgress = Math.Clamp((distance - m_aCumulative[low]) / edgeLength, 0, 1);
		return start + ((end - start) * edgeProgress);
	}

	// Point reached after travelling progress (0..1) of the perimeter from a
	// forward start distance (a vertex or a phase inside an edge), in either direction.
	vector SampleFromDistance(float startDistance, bool reverse, float progress)
	{
		float travelled = Math.Clamp(progress, 0, 1) * m_fLength;
		if (reverse)
			return SampleAtDistance(startDistance - travelled);

		return SampleAtDistance(startDistance + travelled);
	}

	// Perimeter progress (0..1) of every vertex measured from a forward start
	// distance in the walking direction.
	void CollectVertexProgressesFromDistance(float startDistance, bool reverse, notnull array<float> outProgresses)
	{
		int count = m_aPoints.Count();
		for (int pointIndex = 0; pointIndex < count; pointIndex++)
		{
			float relative = m_aCumulative[pointIndex] - startDistance;
			if (reverse)
				relative = -relative;
			outProgresses.Insert(NormalizeDistance(relative) / m_fLength);
		}
	}

	protected int WrapIndex(int pointIndex)
	{
		int count = m_aPoints.Count();
		while (pointIndex < 0)
			pointIndex += count;
		return pointIndex % count;
	}

	protected float NormalizeDistance(float distance)
	{
		while (distance < 0)
			distance += m_fLength;
		while (distance >= m_fLength)
			distance -= m_fLength;
		return distance;
	}
}
