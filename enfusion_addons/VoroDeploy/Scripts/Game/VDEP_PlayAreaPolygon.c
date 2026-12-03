// Immutable-between-Configure polygon play area owned by VoroDeploy.
//
// It provides the complete horizontal contract required by spawn selection:
// containment, distance to the boundary, even boundary samples, an enclosing
// radius, structural validation, and recovery to an inset interior point.

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_PlayAreaPolygon : VDEP_PlayArea
{
	protected static const float VDEP_POLYGON_EPSILON = 0.0001;

	[Attribute(desc: "World-space polygon vertices in boundary order.", category: "VoroDeploy/Polygon")]
	protected ref array<vector> m_aVertices;

	protected bool m_bCacheReady;
	protected bool m_bCachedValid;
	protected vector m_vCachedCentre;
	protected float m_fCachedBoundingRadius;
	protected float m_fCachedBoundaryLength;
	protected ref array<float> m_aCachedEdgeLengths = {};
	protected vector m_vSamplingCentre;
	protected vector m_vSamplingAxisX;
	protected vector m_vSamplingHalfExtents;
	// Ear-clipped triangles as vertex index triples, with running area totals.
	protected ref array<int> m_aCachedTriangles = {};
	protected ref array<float> m_aCachedTriangleAreaSums = {};
	protected int m_iSnapshotSerial;

	void Configure(notnull array<vector> vertices)
	{
		m_aVertices = {};
		foreach (vector vertex : vertices)
			m_aVertices.Insert(vertex);

		RemoveSyntheticClosingVertex();
		InvalidateCache();
		EnsureCache();
		AdvanceSnapshotSerial();
	}

	void GetVertices(notnull array<vector> vertices)
	{
		vertices.Clear();
		if (!m_aVertices)
			return;

		foreach (vector vertex : m_aVertices)
			vertices.Insert(vertex);
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	override bool Contains(vector position)
	{
		if (!IsValid())
			return false;

		if (IsPointInsideXZ(position))
			return true;

		// Ray casting is ambiguous exactly on an edge, so a point within epsilon
		// of the boundary still counts as contained. Checked second: the interior
		// case is the hot path and needs only the single crossing pass.
		return GetNearestBoundaryDistance(position) <= VDEP_POLYGON_EPSILON;
	}

	override float DistanceToEdge(vector position)
	{
		if (!Contains(position))
			return 0;

		return GetNearestBoundaryDistance(position);
	}

	override vector GetCentre()
	{
		EnsureCache();
		return m_vCachedCentre;
	}

	override float GetBoundingRadius()
	{
		EnsureCache();
		return m_fCachedBoundingRadius;
	}

	override bool GetSamplingBounds(out vector centre, out vector axisX, out vector halfExtents)
	{
		EnsureCache();
		centre = m_vSamplingCentre;
		axisX = m_vSamplingAxisX;
		halfExtents = m_vSamplingHalfExtents;
		return m_bCachedValid;
	}

	// u picks a triangle by area and its remainder is reused with v inside
	// that triangle, so every sample lands inside the polygon.
	override vector GetSamplePoint(float u, float v)
	{
		EnsureCache();
		int triangleCount = m_aCachedTriangleAreaSums.Count();
		if (triangleCount == 0)
			return super.GetSamplePoint(u, v);

		float target = u * m_aCachedTriangleAreaSums[triangleCount - 1];
		int low;
		int high = triangleCount - 1;
		while (low < high)
		{
			int middle = (low + high) / 2;
			if (m_aCachedTriangleAreaSums[middle] < target)
				low = middle + 1;
			else
				high = middle;
		}
		float start;
		if (low > 0)
			start = m_aCachedTriangleAreaSums[low - 1];
		float span = m_aCachedTriangleAreaSums[low] - start;
		float s;
		if (span > 0)
			s = (target - start) / span;
		float t = v;
		if (s + t > 1)
		{
			s = 1 - s;
			t = 1 - t;
		}
		vector a = m_aVertices[m_aCachedTriangles[low * 3]];
		vector b = m_aVertices[m_aCachedTriangles[low * 3 + 1]];
		vector c = m_aVertices[m_aCachedTriangles[low * 3 + 2]];
		return a + (b - a) * s + (c - a) * t;
	}

	override void GetBoundarySamples(
		int count,
		notnull array<vector> outSamples)
	{
		if (!IsValid() || count < 1)
			return;

		EnsureCache();
		if (m_fCachedBoundaryLength <= VDEP_POLYGON_EPSILON)
			return;

		float step = m_fCachedBoundaryLength / count;
		int edgeIndex;
		float edgeStartDistance;
		for (int sampleIndex = 0; sampleIndex < count; sampleIndex++)
		{
			float targetDistance = step * sampleIndex;
			while (edgeIndex < m_aCachedEdgeLengths.Count() - 1
				&& targetDistance
					> edgeStartDistance + m_aCachedEdgeLengths[edgeIndex])
			{
				edgeStartDistance += m_aCachedEdgeLengths[edgeIndex];
				edgeIndex++;
			}

			float edgeFraction = (
				targetDistance - edgeStartDistance
			) / m_aCachedEdgeLengths[edgeIndex];
			vector start = m_aVertices[edgeIndex];
			vector end = m_aVertices[
				(edgeIndex + 1) % m_aVertices.Count()
			];
			outSamples.Insert(start + ((end - start) * edgeFraction));
		}
	}

	// Edge-normal offsets are only tried for the few edges nearest the query
	// point. Each trial costs a full boundary pass, so trying every edge made
	// one call quadratic in vertex count: on a 267-vertex arena outline that
	// was ~285k segment tests, about 0.8 s of script time, paid on the main
	// thread every time a spawn request fell back to projection. The centre
	// walk below still recovers a corner where the nearest normals fail.
	protected static const int NEAREST_EDGE_TRIALS = 8;

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		interior = vector.Zero;
		if (!IsValid())
			return false;

		float clearance = Math.Max(edgeClearance, 0);
		if (Contains(position)
			&& DistanceToEdge(position) + 0.001 >= clearance)
		{
			interior = position;
			return true;
		}

		int vertexCount = m_aVertices.Count();
		array<int> nearestEdges = {};
		array<float> nearestEdgeDistances = {};
		for (int scanIndex = 0; scanIndex < vertexCount; scanIndex++)
		{
			float edgeDistance = DistanceToSegmentXZ(
				position,
				m_aVertices[scanIndex],
				m_aVertices[(scanIndex + 1) % vertexCount]
			);
			if (nearestEdges.Count() >= NEAREST_EDGE_TRIALS
				&& edgeDistance
					>= nearestEdgeDistances[nearestEdges.Count() - 1])
			{
				continue;
			}
			int insertAt = nearestEdges.Count();
			for (int rank = 0; rank < nearestEdges.Count(); rank++)
			{
				if (edgeDistance < nearestEdgeDistances[rank])
				{
					insertAt = rank;
					break;
				}
			}
			nearestEdges.InsertAt(scanIndex, insertAt);
			nearestEdgeDistances.InsertAt(edgeDistance, insertAt);
			if (nearestEdges.Count() > NEAREST_EDGE_TRIALS)
			{
				nearestEdges.Remove(nearestEdges.Count() - 1);
				nearestEdgeDistances.Remove(nearestEdgeDistances.Count() - 1);
			}
		}

		// Edge distance grows by at most the distance moved. At a tied corner
		// the two normals can reach different points, so keep comparing them.
		float minimumTravel = clearance - nearestEdgeDistances[0];
		bool uniqueEdge = nearestEdgeDistances[1] - nearestEdgeDistances[0] > VDEP_POLYGON_EPSILON;
		float bestDistance = -1;
		vector bestCandidate;
		foreach (int edgeIndex : nearestEdges)
		{
			vector segmentStart = m_aVertices[edgeIndex];
			vector segmentEnd = m_aVertices[(edgeIndex + 1) % vertexCount];
			float segmentX = segmentEnd[0] - segmentStart[0];
			float segmentZ = segmentEnd[2] - segmentStart[2];
			float segmentLength = Math.Sqrt(
				(segmentX * segmentX) + (segmentZ * segmentZ)
			);
			if (segmentLength <= VDEP_POLYGON_EPSILON)
				continue;

			vector boundaryPoint = ClosestPointOnSegmentXZ(
				position,
				segmentStart,
				segmentEnd
			);
			for (int directionIndex = 0; directionIndex < 2; directionIndex++)
			{
				float directionSign = 1;
				if (directionIndex == 1)
					directionSign = -1;

				vector candidate = Vector(
					boundaryPoint[0]
						+ ((-segmentZ / segmentLength)
							* clearance * directionSign),
					position[1],
					boundaryPoint[2]
						+ ((segmentX / segmentLength)
							* clearance * directionSign)
				);
				if (!Contains(candidate)
					|| DistanceToEdge(candidate) + 0.001 < clearance)
				{
					continue;
				}

				float distance = vector.DistanceXZ(position, candidate);
				if (uniqueEdge && distance <= minimumTravel + VDEP_POLYGON_EPSILON)
				{
					interior = candidate;
					return true;
				}
				if (bestDistance < 0 || distance < bestDistance)
				{
					bestDistance = distance;
					bestCandidate = candidate;
				}
			}
		}

		// An edge normal may satisfy one edge but not its neighbour at a corner.
		// Walk toward the polygon centre as the bounded recovery path.
		vector centre = GetCentre();
		centre[1] = position[1];
		for (int step = 1; step <= 32; step++)
		{
			float fraction = step / 32.0;
			vector candidateTowardsCentre = position
				+ ((centre - position) * fraction);
			if (!Contains(candidateTowardsCentre)
				|| DistanceToEdge(candidateTowardsCentre) + 0.001
					< clearance)
			{
				continue;
			}

			float centreDistance = vector.DistanceXZ(
				position,
				candidateTowardsCentre
			);
			if (bestDistance < 0 || centreDistance < bestDistance)
			{
				bestDistance = centreDistance;
				bestCandidate = candidateTowardsCentre;
			}
			break;
		}

		if (bestDistance < 0)
			return super.FindNearestInterior(position, clearance, interior);

		interior = bestCandidate;
		return true;
	}

	override bool IsValid()
	{
		EnsureCache();
		return m_bCachedValid;
	}

	override string GetDebugName()
	{
		int count;
		if (m_aVertices)
			count = m_aVertices.Count();
		return string.Format("VDEP_PlayAreaPolygon(vertices=%1)", count);
	}

	protected void InvalidateCache()
	{
		m_bCacheReady = false;
		m_bCachedValid = false;
		m_vCachedCentre = vector.Zero;
		m_fCachedBoundingRadius = 0;
		m_fCachedBoundaryLength = 0;
		m_aCachedEdgeLengths = {};
		m_aCachedTriangles = {};
		m_aCachedTriangleAreaSums = {};
	}

	protected void EnsureCache()
	{
		if (m_bCacheReady)
			return;

		m_bCacheReady = true;
		m_bCachedValid = false;
		m_vCachedCentre = vector.Zero;
		m_fCachedBoundingRadius = 0;
		m_fCachedBoundaryLength = 0;
		m_aCachedEdgeLengths = {};
		m_aCachedTriangles = {};
		m_aCachedTriangleAreaSums = {};
		if (!m_aVertices || m_aVertices.Count() < 3)
			return;

		int vertexCount = m_aVertices.Count();
		foreach (vector vertex : m_aVertices)
			m_vCachedCentre += vertex;
		m_vCachedCentre = m_vCachedCentre / vertexCount;

		bool edgesValid = true;
		for (int edgeIndex = 0; edgeIndex < vertexCount; edgeIndex++)
		{
			float edgeLength = vector.DistanceXZ(
				m_aVertices[edgeIndex],
				m_aVertices[(edgeIndex + 1) % vertexCount]
			);
			m_aCachedEdgeLengths.Insert(edgeLength);
			m_fCachedBoundaryLength += edgeLength;
			if (edgeLength <= VDEP_POLYGON_EPSILON)
				edgesValid = false;
		}

		foreach (vector boundVertex : m_aVertices)
		{
			m_fCachedBoundingRadius = Math.Max(
				m_fCachedBoundingRadius,
				vector.DistanceXZ(m_vCachedCentre, boundVertex)
			);
		}
		if (!edgesValid)
			return;

		// Measured from the first vertex: in floats, products of raw world
		// coordinates lose a few-metre polygon's area and with it the winding.
		vector areaOrigin = m_aVertices[0];
		float doubledArea;
		for (int areaIndex = 0; areaIndex < vertexCount; areaIndex++)
		{
			vector areaStart = m_aVertices[areaIndex] - areaOrigin;
			vector areaEnd = m_aVertices[(areaIndex + 1) % vertexCount] - areaOrigin;
			doubledArea += (areaStart[0] * areaEnd[2])
				- (areaEnd[0] * areaStart[2]);
		}
		if (Math.AbsFloat(doubledArea) <= VDEP_POLYGON_EPSILON)
			return;

		for (int firstEdge = 0; firstEdge < vertexCount; firstEdge++)
		{
			int firstNext = (firstEdge + 1) % vertexCount;
			for (int secondEdge = firstEdge + 1; secondEdge < vertexCount; secondEdge++)
			{
				int secondNext = (secondEdge + 1) % vertexCount;
				if (firstNext == secondEdge || secondNext == firstEdge)
					continue;

				if (SegmentsIntersectXZ(
					m_aVertices[firstEdge],
					m_aVertices[firstNext],
					m_aVertices[secondEdge],
					m_aVertices[secondNext]))
				{
					return;
				}
			}
		}

		BuildSamplingBounds();
		BuildTriangles(doubledArea);
		m_bCachedValid = true;
	}

	// Ear clipping. Runs only when the polygon changes.
	protected void BuildTriangles(float doubledArea)
	{
		float winding = 1;
		if (doubledArea < 0)
			winding = -1;
		array<int> remaining = {};
		for (int vertexIndex = 0; vertexIndex < m_aVertices.Count(); vertexIndex++)
			remaining.Insert(vertexIndex);

		int cursor;
		int stalled;
		while (remaining.Count() > 3 && stalled < remaining.Count())
		{
			int count = remaining.Count();
			cursor = cursor % count;
			int previous = remaining[(cursor + count - 1) % count];
			int current = remaining[cursor];
			int next = remaining[(cursor + 1) % count];
			if (IsEarXZ(remaining, previous, current, next, winding))
			{
				AddTriangle(previous, current, next);
				remaining.RemoveOrdered(cursor);
				stalled = 0;
			}
			else
			{
				cursor++;
				stalled++;
			}
		}
		if (remaining.Count() == 3)
			AddTriangle(remaining[0], remaining[1], remaining[2]);
	}

	protected bool IsEarXZ(
		array<int> remaining,
		int previous,
		int current,
		int next,
		float winding)
	{
		vector a = m_aVertices[previous];
		vector b = m_aVertices[current];
		vector c = m_aVertices[next];
		if (OrientationXZ(a, b, c) * winding <= VDEP_POLYGON_EPSILON)
			return false;
		foreach (int other : remaining)
		{
			if (other == previous || other == current || other == next)
				continue;
			vector point = m_aVertices[other];
			if (OrientationXZ(a, b, point) * winding >= 0
				&& OrientationXZ(b, c, point) * winding >= 0
				&& OrientationXZ(c, a, point) * winding >= 0)
			{
				return false;
			}
		}
		return true;
	}

	protected void AddTriangle(int first, int second, int third)
	{
		float area = Math.AbsFloat(OrientationXZ(
			m_aVertices[first],
			m_aVertices[second],
			m_aVertices[third]
		)) * 0.5;
		if (!m_aCachedTriangleAreaSums.IsEmpty())
			area += m_aCachedTriangleAreaSums[m_aCachedTriangleAreaSums.Count() - 1];
		m_aCachedTriangles.Insert(first);
		m_aCachedTriangles.Insert(second);
		m_aCachedTriangles.Insert(third);
		m_aCachedTriangleAreaSums.Insert(area);
	}

	// Align to the longest authored edge. This costs two linear passes only
	// when the polygon changes, and works for rotated strips without a costly
	// minimum-area-box search. Concave/clipped bounds are still just hints.
	protected void BuildSamplingBounds()
	{
		int longest;
		for (int i = 1; i < m_aCachedEdgeLengths.Count(); i++)
		{
			if (m_aCachedEdgeLengths[i] > m_aCachedEdgeLengths[longest])
				longest = i;
		}
		vector edge = m_aVertices[(longest + 1) % m_aVertices.Count()] - m_aVertices[longest];
		edge[1] = 0;
		m_vSamplingAxisX = edge / m_aCachedEdgeLengths[longest];
		vector axisZ = Vector(-m_vSamplingAxisX[2], 0, m_vSamplingAxisX[0]);
		vector minimum = Vector(float.MAX, 0, float.MAX);
		vector maximum = Vector(-float.MAX, 0, -float.MAX);
		foreach (vector vertex : m_aVertices)
		{
			vector offset = vertex - m_vCachedCentre;
			float x = vector.Dot(offset, m_vSamplingAxisX);
			float z = vector.Dot(offset, axisZ);
			minimum[0] = Math.Min(minimum[0], x);
			minimum[2] = Math.Min(minimum[2], z);
			maximum[0] = Math.Max(maximum[0], x);
			maximum[2] = Math.Max(maximum[2], z);
		}
		vector midpoint = (minimum + maximum) * 0.5;
		m_vSamplingCentre = m_vCachedCentre + m_vSamplingAxisX * midpoint[0] + axisZ * midpoint[2];
		m_vSamplingHalfExtents = (maximum - minimum) * 0.5;
	}

	protected void RemoveSyntheticClosingVertex()
	{
		if (!m_aVertices || m_aVertices.Count() < 4)
			return;

		if (vector.DistanceXZ(
			m_aVertices[0],
			m_aVertices[m_aVertices.Count() - 1]
		) <= VDEP_POLYGON_EPSILON)
		{
			m_aVertices.Remove(m_aVertices.Count() - 1);
		}
	}

	protected float GetNearestBoundaryDistance(vector position)
	{
		if (!m_aVertices || m_aVertices.IsEmpty())
			return 0;

		float nearestDistance = float.MAX;
		for (int index = 0; index < m_aVertices.Count(); index++)
		{
			nearestDistance = Math.Min(
				nearestDistance,
				DistanceToSegmentXZ(
					position,
					m_aVertices[index],
					m_aVertices[(index + 1) % m_aVertices.Count()]
				)
			);
		}
		return nearestDistance;
	}

	protected bool IsPointInsideXZ(vector position)
	{
		bool inside;
		int previous = m_aVertices.Count() - 1;
		for (int current = 0; current < m_aVertices.Count(); current++)
		{
			vector currentVertex = m_aVertices[current];
			vector previousVertex = m_aVertices[previous];
			bool crosses = (currentVertex[2] > position[2])
				!= (previousVertex[2] > position[2]);
			if (crosses)
			{
				float crossingX = (
					(previousVertex[0] - currentVertex[0])
					* (position[2] - currentVertex[2])
					/ (previousVertex[2] - currentVertex[2])
				) + currentVertex[0];
				if (position[0] < crossingX)
					inside = !inside;
			}
			previous = current;
		}
		return inside;
	}

	protected vector ClosestPointOnSegmentXZ(
		vector position,
		vector segmentStart,
		vector segmentEnd)
	{
		float segmentX = segmentEnd[0] - segmentStart[0];
		float segmentZ = segmentEnd[2] - segmentStart[2];
		float lengthSquared = (segmentX * segmentX)
			+ (segmentZ * segmentZ);
		if (lengthSquared <= VDEP_POLYGON_EPSILON)
			return Vector(segmentStart[0], position[1], segmentStart[2]);

		float offsetX = position[0] - segmentStart[0];
		float offsetZ = position[2] - segmentStart[2];
		float factor = ((offsetX * segmentX) + (offsetZ * segmentZ))
			/ lengthSquared;
		factor = Math.Clamp(factor, 0, 1);
		return Vector(
			segmentStart[0] + (segmentX * factor),
			position[1],
			segmentStart[2] + (segmentZ * factor)
		);
	}

	protected float DistanceToSegmentXZ(
		vector position,
		vector segmentStart,
		vector segmentEnd)
	{
		return vector.DistanceXZ(
			position,
			ClosestPointOnSegmentXZ(position, segmentStart, segmentEnd)
		);
	}

	protected float OrientationXZ(vector a, vector b, vector c)
	{
		return ((b[0] - a[0]) * (c[2] - a[2]))
			- ((b[2] - a[2]) * (c[0] - a[0]));
	}

	protected bool IsPointOnSegmentXZ(vector point, vector start, vector end)
	{
		if (Math.AbsFloat(OrientationXZ(start, end, point))
			> VDEP_POLYGON_EPSILON)
		{
			return false;
		}

		return point[0] >= Math.Min(start[0], end[0]) - VDEP_POLYGON_EPSILON
			&& point[0] <= Math.Max(start[0], end[0]) + VDEP_POLYGON_EPSILON
			&& point[2] >= Math.Min(start[2], end[2]) - VDEP_POLYGON_EPSILON
			&& point[2] <= Math.Max(start[2], end[2]) + VDEP_POLYGON_EPSILON;
	}

	protected bool SegmentsIntersectXZ(vector a, vector b, vector c, vector d)
	{
		float abC = OrientationXZ(a, b, c);
		float abD = OrientationXZ(a, b, d);
		float cdA = OrientationXZ(c, d, a);
		float cdB = OrientationXZ(c, d, b);

		if (((abC > VDEP_POLYGON_EPSILON && abD < -VDEP_POLYGON_EPSILON)
				|| (abC < -VDEP_POLYGON_EPSILON && abD > VDEP_POLYGON_EPSILON))
			&& ((cdA > VDEP_POLYGON_EPSILON && cdB < -VDEP_POLYGON_EPSILON)
				|| (cdA < -VDEP_POLYGON_EPSILON && cdB > VDEP_POLYGON_EPSILON)))
		{
			return true;
		}

		if (Math.AbsFloat(abC) <= VDEP_POLYGON_EPSILON
			&& IsPointOnSegmentXZ(c, a, b))
			return true;
		if (Math.AbsFloat(abD) <= VDEP_POLYGON_EPSILON
			&& IsPointOnSegmentXZ(d, a, b))
			return true;
		if (Math.AbsFloat(cdA) <= VDEP_POLYGON_EPSILON
			&& IsPointOnSegmentXZ(a, c, d))
			return true;
		if (Math.AbsFloat(cdB) <= VDEP_POLYGON_EPSILON
			&& IsPointOnSegmentXZ(b, c, d))
			return true;

		return false;
	}

	protected void AdvanceSnapshotSerial()
	{
		m_iSnapshotSerial++;
		if (m_iSnapshotSerial <= 0)
			m_iSnapshotSerial = 1;
	}
}
