// Exact horizontal signed-distance primitives. Altitude is deliberately ignored.

class RV_ZoneCircle : RV_ZoneShape
{
	protected vector m_vCentre;
	protected float m_fRadius;

	void Configure(vector centre, float radius)
	{
		if (m_bSnapshotReadOnly)
			return;

		m_vCentre = centre;
		m_fRadius = radius;
		m_iSnapshotSerial++;
	}

	override RV_ZoneShape CreateSnapshot()
	{
		RV_ZoneCircle snapshot = new RV_ZoneCircle();
		snapshot.Configure(m_vCentre, m_fRadius);
		snapshot.m_iSnapshotSerial = m_iSnapshotSerial;
		snapshot.MarkSnapshotReadOnly();
		return snapshot;
	}

	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		float clearance = Math.Max(minimumClearance, 0);
		if (m_fRadius < clearance)
			return RV_EPlayableInteriorStatus.NONE;

		return RV_EPlayableInteriorStatus.PRESENT;
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;

		return vector.DistanceXZ(position, m_vCentre) - m_fRadius;
	}

	override vector GetCentre() { return m_vCentre; }
	override float GetBoundingRadius() { return Math.Max(m_fRadius, 0); }

	override float GetBoundaryLength()
	{
		if (!IsValid())
			return 0;

		return Math.PI * 2 * m_fRadius;
	}

	override float GetConstantBoundaryRadius() { return Math.Max(m_fRadius, 0); }

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (count < 1 || !IsValid())
			return;

		float step = (Math.PI * 2) / count;
		for (int i = 0; i < count; i++)
		{
			float angle = step * i;
			outSamples.Insert(Vector(m_vCentre[0] + Math.Cos(angle) * m_fRadius, m_vCentre[1],
				m_vCentre[2] + Math.Sin(angle) * m_fRadius));
		}
	}

	override bool HasOrderedBoundaryLoop() { return IsValid(); }
	override bool IsValid() { return m_fRadius > 0; }
	override string GetDebugName() { return string.Format("RV_ZoneCircle(centre=%1 radius=%2)", m_vCentre, m_fRadius); }

	override bool FindNearestInterior(vector position, float edgeClearance, out vector interior)
	{
		if (!IsValid())
			return false;

		float clearance = Math.Max(edgeClearance, 0);
		float availableRadius = m_fRadius - clearance;
		if (availableRadius < 0)
			return false;

		if (SignedDistance(position) <= -clearance)
		{
			interior = position;
			return true;
		}

		float offsetX = position[0] - m_vCentre[0];
		float offsetZ = position[2] - m_vCentre[2];
		float offsetLength = Math.Sqrt((offsetX * offsetX) + (offsetZ * offsetZ));
		if (offsetLength <= 0.000001)
		{
			interior = Vector(m_vCentre[0], position[1], m_vCentre[2]);
			return true;
		}

		interior = Vector(m_vCentre[0] + (offsetX / offsetLength) * availableRadius, position[1],
			m_vCentre[2] + (offsetZ / offsetLength) * availableRadius);
		return true;
	}
}

class RV_ZonePolygon : RV_ZoneShape
{
	protected static const float RV_POLYGON_EPSILON = 0.0001;

	protected ref array<vector> m_aVertices;

	// Structural validation and the derived values are cached per Configure.
	protected bool m_bCacheReady;
	protected bool m_bHasDistance;
	protected vector m_vDistancePosition;
	protected float m_fSignedDistance;
	protected bool m_bCachedValid;
	protected vector m_vCachedCentre;
	protected float m_fCachedBoundingRadius;
	protected float m_fCachedBoundaryLength;
	protected float m_fCachedMinimumX;
	protected float m_fCachedMaximumX;
	protected float m_fCachedMinimumZ;
	protected float m_fCachedMaximumZ;
	protected ref array<float> m_aCachedEdgeLengths = {};
	protected ref RV_LoopSegmentIndex m_EdgeGrid;
	protected ref array<int> m_aNearbyEdges = {};
	protected int m_iNearestEdge;
	protected vector m_vNearestEdgeCentre;
	protected float m_fNearestEdgeRadiusSq;

	void Configure(notnull array<vector> vertices)
	{
		if (m_bSnapshotReadOnly)
			return;

		m_aVertices = {};
		m_aVertices.Copy(vertices);
		RemoveSyntheticClosingVertex();
		m_bCacheReady = false;
		m_bHasDistance = false;
		m_iNearestEdge = 0;
		m_fNearestEdgeRadiusSq = 0;
		m_EdgeGrid = null;
		EnsureCache();
		m_iSnapshotSerial++;
	}

	override RV_ZoneShape CreateSnapshot()
	{
		RV_ZonePolygon snapshot = new RV_ZonePolygon();
		snapshot.m_aVertices = {};
		if (m_aVertices)
			snapshot.m_aVertices.Copy(m_aVertices);

		snapshot.m_iSnapshotSerial = m_iSnapshotSerial;
		snapshot.EnsureCache();
		snapshot.MarkSnapshotReadOnly();
		return snapshot;
	}

	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		EnsureCache();
		if (!m_bCachedValid)
			return RV_EPlayableInteriorStatus.NONE;

		float clearance = Math.Max(minimumClearance, 0);
		if (clearance <= RV_POLYGON_EPSILON)
			return RV_EPlayableInteriorStatus.PRESENT;

		float maximumPossibleClearance = Math.Min(m_fCachedMaximumX - m_fCachedMinimumX,
			m_fCachedMaximumZ - m_fCachedMinimumZ) * 0.5;
		if (clearance > maximumPossibleClearance)
			return RV_EPlayableInteriorStatus.NONE;

		if (HasVerifiedInteriorFromSeed(m_vCachedCentre, clearance))
			return RV_EPlayableInteriorStatus.PRESENT;

		int sampleCount = Math.Max(m_aVertices.Count() * 4, 64);
		sampleCount = Math.Min(sampleCount, 256);
		array<vector> boundarySamples = {};
		GetBoundarySamples(sampleCount, boundarySamples);
		foreach (vector boundarySample : boundarySamples)
		{
			if (HasVerifiedInteriorFromSeed(boundarySample, clearance))
				return RV_EPlayableInteriorStatus.PRESENT;
		}

		return RV_EPlayableInteriorStatus.UNKNOWN;
	}

	array<vector> GetVertices()
	{
		array<vector> vertices = {};
		if (m_aVertices)
			vertices.Copy(m_aVertices);

		return vertices;
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;

		// Containment and edge clearance often query the same horizontal point.
		if (m_bHasDistance && position[0] == m_vDistancePosition[0] && position[2] == m_vDistancePosition[2])
			return m_fSignedDistance;

		float nearestDistance = DistanceToSegmentXZ(position, m_aVertices[m_iNearestEdge],
			m_aVertices[(m_iNearestEdge + 1) % m_aVertices.Count()]);
		if (vector.DistanceSqXZ(position, m_vNearestEdgeCentre) >= m_fNearestEdgeRadiusSq)
			nearestDistance = FindNearestEdgeDistance(position, nearestDistance);

		m_vDistancePosition = position;
		m_bHasDistance = true;
		m_fSignedDistance = nearestDistance;
		if (nearestDistance <= RV_POLYGON_EPSILON)
			m_fSignedDistance = 0;
		else if (IsPointInsideXZ(position))
			m_fSignedDistance = -nearestDistance;
		return m_fSignedDistance;
	}

	protected float FindNearestEdgeDistance(vector position, float nearestDistance)
	{
		int seedEdge = m_iNearestEdge;
		// Search past the seed distance so the gap can cover subsequent probes.
		// Edges outside the box are at least radius metres away.
		float radius = nearestDistance + m_aCachedEdgeLengths[seedEdge];
		m_EdgeGrid.CollectSegmentsInBox(position[0] - radius, position[0] + radius,
			position[2] - radius, position[2] + radius, m_aNearbyEdges);
		float secondDistance = radius;
		foreach (int edge : m_aNearbyEdges)
		{
			if (edge == seedEdge)
				continue;

			float distance = DistanceToSegmentXZ(position, m_aVertices[edge],
				m_aVertices[(edge + 1) % m_aVertices.Count()]);
			if (distance >= nearestDistance)
			{
				secondDistance = Math.Min(secondDistance, distance);
				continue;
			}
			secondDistance = nearestDistance;
			nearestDistance = distance;
			m_iNearestEdge = edge;
		}

		// Each distance changes by at most the distance travelled. Less than
		// half the gap to any other edge leaves this edge strictly nearest.
		float clearance = (secondDistance - nearestDistance) * 0.5;
		m_vNearestEdgeCentre = position;
		m_fNearestEdgeRadiusSq = clearance * clearance;
		return nearestDistance;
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

	override float GetBoundaryLength()
	{
		EnsureCache();
		if (!m_bCachedValid)
			return 0;

		return m_fCachedBoundaryLength;
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (!IsValid() || count < 1)
			return;

		EnsureCache();
		if (m_fCachedBoundaryLength <= RV_POLYGON_EPSILON)
			return;

		float step = m_fCachedBoundaryLength / count;
		int edgeIndex;
		float edgeStartDistance;
		for (int sampleIndex = 0; sampleIndex < count; sampleIndex++)
		{
			float targetDistance = step * sampleIndex;
			while (edgeIndex < m_aCachedEdgeLengths.Count() - 1
				&& targetDistance > edgeStartDistance + m_aCachedEdgeLengths[edgeIndex])
			{
				edgeStartDistance += m_aCachedEdgeLengths[edgeIndex];
				edgeIndex++;
			}

			float edgeFraction = (targetDistance - edgeStartDistance) / m_aCachedEdgeLengths[edgeIndex];
			vector start = m_aVertices[edgeIndex];
			vector end = m_aVertices[(edgeIndex + 1) % m_aVertices.Count()];
			outSamples.Insert(start + ((end - start) * edgeFraction));
		}
	}

	override bool HasOrderedBoundaryLoop() { return IsValid(); }

	override void GetStraightBoundaryEdgeLengths(notnull array<float> outEdgeLengths)
	{
		if (!IsValid())
			return;

		foreach (float edgeLength : m_aCachedEdgeLengths)
			outEdgeLengths.Insert(edgeLength);
	}

	override void GetStraightBoundarySegments(notnull array<vector> outSegments)
	{
		if (!IsValid())
			return;

		for (int edgeIndex = 0; edgeIndex < m_aVertices.Count(); edgeIndex++)
		{
			outSegments.Insert(m_aVertices[edgeIndex]);
			outSegments.Insert(m_aVertices[(edgeIndex + 1) % m_aVertices.Count()]);
		}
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

		return string.Format("RV_ZonePolygon(vertices=%1)", count);
	}

	// Only the nearest edges get normal-offset trials; each trial is a full
	// SignedDistance pass. The centre walk below covers a failed corner.
	protected static const int RV_NEAREST_EDGE_TRIALS = 8;

	override bool FindNearestInterior(vector position, float edgeClearance, out vector interior)
	{
		if (!IsValid())
			return false;

		float clearance = Math.Max(edgeClearance, 0);
		if (SignedDistance(position) <= -clearance)
		{
			interior = position;
			return true;
		}

		int vertexCount = m_aVertices.Count();
		array<int> nearestEdges = {};
		array<float> nearestEdgeDistances = {};
		for (int scanIndex = 0; scanIndex < vertexCount; scanIndex++)
		{
			float edgeDistance = DistanceToSegmentXZ(position, m_aVertices[scanIndex],
				m_aVertices[(scanIndex + 1) % vertexCount]);
			if (nearestEdges.Count() >= RV_NEAREST_EDGE_TRIALS
				&& edgeDistance >= nearestEdgeDistances[nearestEdges.Count() - 1])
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
			if (nearestEdges.Count() > RV_NEAREST_EDGE_TRIALS)
			{
				nearestEdges.Remove(nearestEdges.Count() - 1);
				nearestEdgeDistances.Remove(nearestEdgeDistances.Count() - 1);
			}
		}

		float bestDistance = -1;
		vector bestCandidate;
		foreach (int edgeIndex : nearestEdges)
		{
			vector segmentStart = m_aVertices[edgeIndex];
			vector segmentEnd = m_aVertices[(edgeIndex + 1) % vertexCount];
			float segmentX = segmentEnd[0] - segmentStart[0];
			float segmentZ = segmentEnd[2] - segmentStart[2];
			float segmentLength = Math.Sqrt((segmentX * segmentX) + (segmentZ * segmentZ));
			if (segmentLength <= RV_POLYGON_EPSILON)
				continue;

			vector boundaryPoint = ClosestPointOnSegmentXZ(position, segmentStart, segmentEnd);
			for (int directionIndex = 0; directionIndex < 2; directionIndex++)
			{
				float directionSign = 1;
				if (directionIndex == 1)
					directionSign = -1;

				vector candidate = Vector(boundaryPoint[0] + ((-segmentZ / segmentLength) * clearance * directionSign),
					position[1], boundaryPoint[2] + ((segmentX / segmentLength) * clearance * directionSign));
				if (SignedDistance(candidate) > -clearance + RV_RECOVERY_EPSILON)
					continue;

				float distance = vector.DistanceXZ(position, candidate);
				if (bestDistance < 0 || distance < bestDistance)
				{
					bestDistance = distance;
					bestCandidate = candidate;
				}
			}
		}

		// An edge normal can satisfy one edge but not its neighbour, so walk
		// toward the centre until the complete inset contract holds.
		vector centre = GetCentre();
		centre[1] = position[1];
		for (int step = 1; step <= 32; step++)
		{
			float fraction = step / 32.0;
			vector candidateTowardsCentre = position + ((centre - position) * fraction);
			if (SignedDistance(candidateTowardsCentre) > -clearance + RV_RECOVERY_EPSILON)
				continue;

			float centreDistance = vector.DistanceXZ(position, candidateTowardsCentre);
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

	protected bool HasVerifiedInteriorFromSeed(vector seed, float clearance)
	{
		vector interior;
		// The search accepts a point up to its recovery tolerance short of the
		// depth asked for, which from a seed on the boundary can be a point
		// outside it. Ask for that much more than the depth to verify.
		if (!FindNearestInterior(seed, clearance + RV_RECOVERY_EPSILON * 2, interior))
			return false;

		return SignedDistance(interior) <= -clearance + RV_POLYGON_EPSILON;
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
		m_aCachedEdgeLengths.Clear();
		if (!m_aVertices || m_aVertices.IsEmpty())
			return;

		int vertexCount = m_aVertices.Count();
		vector firstVertex = m_aVertices[0];
		m_fCachedMinimumX = firstVertex[0];
		m_fCachedMaximumX = firstVertex[0];
		m_fCachedMinimumZ = firstVertex[2];
		m_fCachedMaximumZ = firstVertex[2];

		foreach (vector vertex : m_aVertices)
		{
			m_vCachedCentre += vertex;
			m_fCachedMinimumX = Math.Min(m_fCachedMinimumX, vertex[0]);
			m_fCachedMaximumX = Math.Max(m_fCachedMaximumX, vertex[0]);
			m_fCachedMinimumZ = Math.Min(m_fCachedMinimumZ, vertex[2]);
			m_fCachedMaximumZ = Math.Max(m_fCachedMaximumZ, vertex[2]);
		}
		m_vCachedCentre = m_vCachedCentre / vertexCount;

		bool edgesValid = true;
		for (int edgeIndex = 0; edgeIndex < vertexCount; edgeIndex++)
		{
			float edgeLength = vector.DistanceXZ(m_aVertices[edgeIndex], m_aVertices[(edgeIndex + 1) % vertexCount]);
			m_aCachedEdgeLengths.Insert(edgeLength);
			m_fCachedBoundaryLength += edgeLength;
			if (edgeLength <= RV_POLYGON_EPSILON)
				edgesValid = false;
		}

		foreach (vector boundVertex : m_aVertices)
			m_fCachedBoundingRadius = Math.Max(m_fCachedBoundingRadius, vector.DistanceXZ(m_vCachedCentre, boundVertex));

		if (vertexCount < 3 || !edgesValid)
			return;

		float doubledArea;
		for (int areaIndex = 0; areaIndex < vertexCount; areaIndex++)
		{
			vector areaStart = m_aVertices[areaIndex] - firstVertex;
			vector areaEnd = m_aVertices[(areaIndex + 1) % vertexCount] - firstVertex;
			doubledArea += (areaStart[0] * areaEnd[2]) - (areaEnd[0] * areaStart[2]);
		}
		if (Math.AbsFloat(doubledArea) <= RV_POLYGON_EPSILON)
			return;

		// Edges can only intersect where their bounding boxes overlap within the
		// tolerance, so the grid finds every pair the test below could fail.
		m_EdgeGrid = RV_LoopSegmentIndex.FromLoop(m_aVertices);
		for (int firstEdge = 0; firstEdge < vertexCount; firstEdge++)
		{
			int firstNext = (firstEdge + 1) % vertexCount;
			vector firstStart = m_aVertices[firstEdge];
			vector firstEnd = m_aVertices[firstNext];
			m_EdgeGrid.CollectSegmentsInBox(Math.Min(firstStart[0], firstEnd[0]) - RV_POLYGON_EPSILON,
				Math.Max(firstStart[0], firstEnd[0]) + RV_POLYGON_EPSILON, Math.Min(firstStart[2], firstEnd[2]) - RV_POLYGON_EPSILON,
				Math.Max(firstStart[2], firstEnd[2]) + RV_POLYGON_EPSILON, m_aNearbyEdges);
			foreach (int secondEdge : m_aNearbyEdges)
			{
				int secondNext = (secondEdge + 1) % vertexCount;
				if (secondEdge <= firstEdge || firstNext == secondEdge || secondNext == firstEdge)
					continue;

				if (SegmentsIntersectXZ(firstStart, firstEnd, m_aVertices[secondEdge], m_aVertices[secondNext]))
					return;
			}
		}

		m_bCachedValid = true;
	}

	protected void RemoveSyntheticClosingVertex()
	{
		if (!m_aVertices || m_aVertices.Count() < 4)
			return;

		if (vector.DistanceXZ(m_aVertices[0], m_aVertices[m_aVertices.Count() - 1]) <= RV_POLYGON_EPSILON)
			m_aVertices.Remove(m_aVertices.Count() - 1);
	}

	protected bool IsPointInsideXZ(vector position)
	{
		return Math2D.IsPointInPolygonXZ(m_aVertices, position);
	}

	protected vector ClosestPointOnSegmentXZ(vector position, vector segmentStart, vector segmentEnd)
	{
		float segmentX = segmentEnd[0] - segmentStart[0];
		float segmentZ = segmentEnd[2] - segmentStart[2];
		float lengthSquared = (segmentX * segmentX) + (segmentZ * segmentZ);
		if (lengthSquared <= RV_POLYGON_EPSILON)
			return Vector(segmentStart[0], position[1], segmentStart[2]);

		float offsetX = position[0] - segmentStart[0];
		float offsetZ = position[2] - segmentStart[2];
		float factor = ((offsetX * segmentX) + (offsetZ * segmentZ)) / lengthSquared;
		factor = Math.Clamp(factor, 0, 1);
		return Vector(segmentStart[0] + (segmentX * factor), position[1], segmentStart[2] + (segmentZ * factor));
	}

	protected float DistanceToSegmentXZ(vector position, vector segmentStart, vector segmentEnd)
	{
		return vector.DistanceXZ(position, ClosestPointOnSegmentXZ(position, segmentStart, segmentEnd));
	}

	protected float OrientationXZ(vector a, vector b, vector c)
	{
		return ((b[0] - a[0]) * (c[2] - a[2])) - ((b[2] - a[2]) * (c[0] - a[0]));
	}

	protected bool IsPointOnSegmentXZ(vector point, vector start, vector end)
	{
		if (Math.AbsFloat(OrientationXZ(start, end, point)) > RV_POLYGON_EPSILON)
			return false;

		return point[0] >= Math.Min(start[0], end[0]) - RV_POLYGON_EPSILON
			&& point[0] <= Math.Max(start[0], end[0]) + RV_POLYGON_EPSILON
			&& point[2] >= Math.Min(start[2], end[2]) - RV_POLYGON_EPSILON
			&& point[2] <= Math.Max(start[2], end[2]) + RV_POLYGON_EPSILON;
	}

	protected bool SegmentsIntersectXZ(vector a, vector b, vector c, vector d)
	{
		float abC = OrientationXZ(a, b, c);
		float abD = OrientationXZ(a, b, d);
		float cdA = OrientationXZ(c, d, a);
		float cdB = OrientationXZ(c, d, b);

		if (((abC > RV_POLYGON_EPSILON && abD < -RV_POLYGON_EPSILON)
			|| (abC < -RV_POLYGON_EPSILON && abD > RV_POLYGON_EPSILON))
			&& ((cdA > RV_POLYGON_EPSILON && cdB < -RV_POLYGON_EPSILON)
			|| (cdA < -RV_POLYGON_EPSILON && cdB > RV_POLYGON_EPSILON)))
		{
			return true;
		}

		if (Math.AbsFloat(abC) <= RV_POLYGON_EPSILON && IsPointOnSegmentXZ(c, a, b))
			return true;
		if (Math.AbsFloat(abD) <= RV_POLYGON_EPSILON && IsPointOnSegmentXZ(d, a, b))
			return true;
		if (Math.AbsFloat(cdA) <= RV_POLYGON_EPSILON && IsPointOnSegmentXZ(a, c, d))
			return true;
		if (Math.AbsFloat(cdB) <= RV_POLYGON_EPSILON && IsPointOnSegmentXZ(b, c, d))
			return true;

		return false;
	}
}
