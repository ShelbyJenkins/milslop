// Shapes and production-class hooks used only by the geometry tests.

modded class RV_ZoneShape
{
	bool HasPlayableInterior(float minimumClearance = 0.01)
	{
		return GetPlayableInteriorStatus(minimumClearance) != RV_EPlayableInteriorStatus.NONE;
	}

	bool TryGetContiguitySample(float x, float z, out vector sample)
	{
		if (!IsValid())
			return false;

		sample = Vector(x, GetCentre()[1], z);
		return true;
	}
}

modded class RV_BoundaryPositionSample
{
	float GetOuterBounds() { return m_fOuterBounds; }
}

class RV_ZoneRectangle : RV_ZoneShape
{
	protected static const float RV_DEG_TO_RAD = 0.01745329252;

	protected vector m_vCentre;
	protected float m_fHalfExtentX;
	protected float m_fHalfExtentZ;
	protected float m_fYaw;

	void Configure(vector centre, float halfExtentX, float halfExtentZ, float yaw = 0)
	{
		if (m_bSnapshotReadOnly)
			return;

		m_vCentre = centre;
		m_fHalfExtentX = halfExtentX;
		m_fHalfExtentZ = halfExtentZ;
		m_fYaw = yaw;
		m_iSnapshotSerial++;
	}

	override RV_ZoneShape CreateSnapshot()
	{
		RV_ZoneRectangle snapshot = new RV_ZoneRectangle();
		snapshot.m_vCentre = m_vCentre;
		snapshot.m_fHalfExtentX = m_fHalfExtentX;
		snapshot.m_fHalfExtentZ = m_fHalfExtentZ;
		snapshot.m_fYaw = m_fYaw;
		snapshot.m_iSnapshotSerial = m_iSnapshotSerial;
		snapshot.MarkSnapshotReadOnly();
		return snapshot;
	}

	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		float clearance = Math.Max(minimumClearance, 0);
		if (m_fHalfExtentX < clearance || m_fHalfExtentZ < clearance)
			return RV_EPlayableInteriorStatus.NONE;

		return RV_EPlayableInteriorStatus.PRESENT;
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;

		float localX;
		float localZ;
		ToLocal(position, localX, localZ);

		float deltaX = Math.AbsFloat(localX) - m_fHalfExtentX;
		float deltaZ = Math.AbsFloat(localZ) - m_fHalfExtentZ;
		float outsideX = Math.Max(deltaX, 0);
		float outsideZ = Math.Max(deltaZ, 0);
		float outsideDistance = Math.Sqrt((outsideX * outsideX) + (outsideZ * outsideZ));
		float insideDistance = Math.Min(Math.Max(deltaX, deltaZ), 0);
		return outsideDistance + insideDistance;
	}

	override vector GetCentre() { return m_vCentre; }

	override float GetBoundingRadius()
	{
		if (!IsValid())
			return 0;

		return Math.Sqrt((m_fHalfExtentX * m_fHalfExtentX) + (m_fHalfExtentZ * m_fHalfExtentZ));
	}

	override float GetBoundaryLength()
	{
		if (!IsValid())
			return 0;

		return 4 * (m_fHalfExtentX + m_fHalfExtentZ);
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (!IsValid())
			return;

		if (count < 4)
			count = 4;

		float sideX = m_fHalfExtentX * 2;
		float sideZ = m_fHalfExtentZ * 2;
		float perimeter = 2 * (sideX + sideZ);
		float step = perimeter / count;

		for (int i = 0; i < count; i++)
		{
			float travelled = step * i;
			if (travelled < sideX)
			{
				outSamples.Insert(ToWorld(-m_fHalfExtentX + travelled, -m_fHalfExtentZ));
				continue;
			}

			travelled -= sideX;
			if (travelled < sideZ)
			{
				outSamples.Insert(ToWorld(m_fHalfExtentX, -m_fHalfExtentZ + travelled));
				continue;
			}

			travelled -= sideZ;
			if (travelled < sideX)
			{
				outSamples.Insert(ToWorld(m_fHalfExtentX - travelled, m_fHalfExtentZ));
				continue;
			}

			travelled -= sideX;
			outSamples.Insert(ToWorld(-m_fHalfExtentX, m_fHalfExtentZ - travelled));
		}
	}

	override bool HasOrderedBoundaryLoop() { return IsValid(); }

	override void GetStraightBoundaryEdgeLengths(notnull array<float> outEdgeLengths)
	{
		if (!IsValid())
			return;

		float sideX = m_fHalfExtentX * 2;
		float sideZ = m_fHalfExtentZ * 2;
		outEdgeLengths.Insert(sideX);
		outEdgeLengths.Insert(sideZ);
		outEdgeLengths.Insert(sideX);
		outEdgeLengths.Insert(sideZ);
	}

	override void GetStraightBoundarySegments(notnull array<vector> outSegments)
	{
		if (!IsValid())
			return;

		vector bottomLeft = ToWorld(-m_fHalfExtentX, -m_fHalfExtentZ);
		vector bottomRight = ToWorld(m_fHalfExtentX, -m_fHalfExtentZ);
		vector topRight = ToWorld(m_fHalfExtentX, m_fHalfExtentZ);
		vector topLeft = ToWorld(-m_fHalfExtentX, m_fHalfExtentZ);
		outSegments.Insert(bottomLeft);
		outSegments.Insert(bottomRight);
		outSegments.Insert(bottomRight);
		outSegments.Insert(topRight);
		outSegments.Insert(topRight);
		outSegments.Insert(topLeft);
		outSegments.Insert(topLeft);
		outSegments.Insert(bottomLeft);
	}

	override bool IsValid() { return m_fHalfExtentX > 0 && m_fHalfExtentZ > 0; }

	override string GetDebugName()
	{
		return string.Format("RV_ZoneRectangle(centre=%1 halfX=%2 halfZ=%3 yaw=%4)", m_vCentre, m_fHalfExtentX,
			m_fHalfExtentZ, m_fYaw);
	}

	override bool FindNearestInterior(vector position, float edgeClearance, out vector interior)
	{
		if (!IsValid())
			return false;

		float clearance = Math.Max(edgeClearance, 0);
		float availableX = m_fHalfExtentX - clearance;
		float availableZ = m_fHalfExtentZ - clearance;
		if (availableX < 0 || availableZ < 0)
			return false;

		if (SignedDistance(position) <= -clearance)
		{
			interior = position;
			return true;
		}

		float localX;
		float localZ;
		ToLocal(position, localX, localZ);
		localX = Math.Clamp(localX, -availableX, availableX);
		localZ = Math.Clamp(localZ, -availableZ, availableZ);
		interior = ToWorld(localX, localZ);
		interior[1] = position[1];
		return true;
	}

	protected void ToLocal(vector position, out float localX, out float localZ)
	{
		float offsetX = position[0] - m_vCentre[0];
		float offsetZ = position[2] - m_vCentre[2];
		float radians = m_fYaw * RV_DEG_TO_RAD;
		float cosine = Math.Cos(radians);
		float sine = Math.Sin(radians);
		localX = (offsetX * cosine) + (offsetZ * sine);
		localZ = (-offsetX * sine) + (offsetZ * cosine);
	}

	protected vector ToWorld(float localX, float localZ)
	{
		float radians = m_fYaw * RV_DEG_TO_RAD;
		float cosine = Math.Cos(radians);
		float sine = Math.Sin(radians);
		return Vector(m_vCentre[0] + (localX * cosine) - (localZ * sine), m_vCentre[1],
			m_vCentre[2] + (localX * sine) + (localZ * cosine));
	}
}

class RV_ZoneUnion : RV_BinaryZoneShape
{
	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		RV_EPlayableInteriorStatus statusA = m_ShapeA.GetPlayableInteriorStatus(minimumClearance);
		RV_EPlayableInteriorStatus statusB = m_ShapeB.GetPlayableInteriorStatus(minimumClearance);
		if (statusA == RV_EPlayableInteriorStatus.PRESENT || statusB == RV_EPlayableInteriorStatus.PRESENT)
			return RV_EPlayableInteriorStatus.PRESENT;
		if (statusA == RV_EPlayableInteriorStatus.NONE && statusB == RV_EPlayableInteriorStatus.NONE)
			return RV_EPlayableInteriorStatus.NONE;

		return RV_EPlayableInteriorStatus.UNKNOWN;
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;

		return Math.Min(m_ShapeA.SignedDistance(position), m_ShapeB.SignedDistance(position));
	}

	override vector GetCentre() { return GetCombinedCentre(); }
	override float GetBoundingRadius() { return GetCombinedBoundingRadius(); }
	override protected bool KeepsPointOfA(vector point) { return m_ShapeB.SignedDistance(point) >= -0.01; }
	override protected bool KeepsPointOfB(vector point) { return m_ShapeA.SignedDistance(point) >= -0.01; }

	protected vector GetCombinedCentre()
	{
		if (!IsValid())
			return vector.Zero;

		vector centreA = m_ShapeA.GetCentre();
		vector centreB = m_ShapeB.GetCentre();
		float radiusA = m_ShapeA.GetBoundingRadius();
		float radiusB = m_ShapeB.GetBoundingRadius();
		float centreDistance = vector.DistanceXZ(centreA, centreB);

		if (radiusA >= centreDistance + radiusB)
			return centreA;
		if (radiusB >= centreDistance + radiusA)
			return centreB;
		if (centreDistance <= 0.000001)
			return centreA;

		float combinedRadius = (centreDistance + radiusA + radiusB) * 0.5;
		float fraction = (combinedRadius - radiusA) / centreDistance;
		return centreA + ((centreB - centreA) * fraction);
	}

	protected float GetCombinedBoundingRadius()
	{
		if (!IsValid())
			return 0;

		vector combinedCentre = GetCombinedCentre();
		float radiusA = vector.DistanceXZ(combinedCentre, m_ShapeA.GetCentre()) + m_ShapeA.GetBoundingRadius();
		float radiusB = vector.DistanceXZ(combinedCentre, m_ShapeB.GetCentre()) + m_ShapeB.GetBoundingRadius();
		return Math.Max(radiusA, radiusB);
	}
}

class RV_ZoneSubtraction : RV_BinaryZoneShape
{
	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		if (m_ShapeA.GetPlayableInteriorStatus(minimumClearance) == RV_EPlayableInteriorStatus.NONE)
			return RV_EPlayableInteriorStatus.NONE;

		// A concrete unbounded circle that encloses A's complete horizontal
		// bound plus the requested clearance proves the subtraction empty. Do
		// not generalize this from GetConstantBoundaryRadius alone: a vertical
		// wrapper exposes the same presentation radius without covering all Y.
		RV_ZoneCircle coveringCircle = RV_ZoneCircle.Cast(m_ShapeB);
		if (coveringCircle)
		{
			float clearance = Math.Max(minimumClearance, 0);
			float centreDistance = vector.DistanceXZ(coveringCircle.GetCentre(), m_ShapeA.GetCentre());
			if (coveringCircle.GetConstantBoundaryRadius() >= centreDistance + m_ShapeA.GetBoundingRadius() + clearance)
				return RV_EPlayableInteriorStatus.NONE;
		}

		return SearchPlayableInteriorWitness(minimumClearance);
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;

		return Math.Max(m_ShapeA.SignedDistance(position), -m_ShapeB.SignedDistance(position));
	}

	override vector GetCentre()
	{
		if (!m_ShapeA)
			return vector.Zero;

		return m_ShapeA.GetCentre();
	}

	override float GetBoundingRadius()
	{
		if (!m_ShapeA)
			return 0;

		return m_ShapeA.GetBoundingRadius();
	}

	override protected bool KeepsPointOfA(vector point) { return m_ShapeB.SignedDistance(point) >= -0.01; }
	override protected bool KeepsPointOfB(vector point) { return m_ShapeA.SignedDistance(point) <= 0.01; }
}
