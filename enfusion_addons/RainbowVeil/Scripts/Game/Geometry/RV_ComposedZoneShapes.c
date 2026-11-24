// Boolean composition over signed distance fields. The sign is exact. Around
// interior seams the magnitude is conservative, as documented in ZONES.md.

class RV_BinaryZoneShape : RV_ZoneShape
{
	protected ref RV_ZoneShape m_ShapeA;
	protected ref RV_ZoneShape m_ShapeB;
	protected int m_iLastSerialA;
	protected int m_iLastSerialB;
	protected bool m_bHasLatchedSerials;

	void Configure(RV_ZoneShape shapeA, RV_ZoneShape shapeB)
	{
		if (m_bSnapshotReadOnly)
			return;

		m_ShapeA = shapeA;
		m_ShapeB = shapeB;
		m_bHasLatchedSerials = false;
		m_iSnapshotSerial++;
	}

	override RV_ZoneShape CreateSnapshot()
	{
		RV_BinaryZoneShape snapshot = RV_BinaryZoneShape.Cast(Type().Spawn());
		PopulateSnapshot(snapshot);
		return snapshot;
	}

	override void BeginQuery()
	{
		if (m_bSnapshotReadOnly)
			return;

		if (!m_ShapeA || !m_ShapeB)
			return;

		m_ShapeA.BeginQuery();
		m_ShapeB.BeginQuery();
		int serialA = m_ShapeA.GetSnapshotSerial();
		int serialB = m_ShapeB.GetSnapshotSerial();

		if (!m_bHasLatchedSerials)
		{
			m_iLastSerialA = serialA;
			m_iLastSerialB = serialB;
			m_bHasLatchedSerials = true;
			return;
		}

		if (serialA == m_iLastSerialA && serialB == m_iLastSerialB)
			return;

		m_iLastSerialA = serialA;
		m_iLastSerialB = serialB;
		m_iSnapshotSerial++;
	}

	override bool IsValid() { return m_ShapeA && m_ShapeB && m_ShapeA.IsValid() && m_ShapeB.IsValid(); }

	override float GetBoundaryLength()
	{
		if (!IsValid())
			return 0;

		return m_ShapeA.GetBoundaryLength() + m_ShapeB.GetBoundaryLength();
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (!IsValid() || count < 1)
			return;

		array<vector> samplesA = {};
		array<vector> samplesB = {};
		m_ShapeA.GetBoundarySamples(count * 2, samplesA);
		m_ShapeB.GetBoundarySamples(count * 2, samplesB);

		array<vector> candidates = {};
		FilterOperandPoints(samplesA, samplesB, candidates);
		CopyEvenly(candidates, count, outSamples);
	}

	override void GetBoundaryMarkerPositions(float spacing, notnull array<vector> outPositions)
	{
		if (!IsValid() || spacing <= 0)
			return;

		array<vector> positionsA = {};
		array<vector> positionsB = {};
		m_ShapeA.GetBoundaryMarkerPositions(spacing, positionsA);
		m_ShapeB.GetBoundaryMarkerPositions(spacing, positionsB);
		FilterOperandPoints(positionsA, positionsB, outPositions);
	}

	override string GetDebugName()
	{
		if (!m_ShapeA || !m_ShapeB)
			return ClassName() + "(unconfigured)";

		return string.Format("%1(%2, %3)", ClassName(), m_ShapeA.GetDebugName(), m_ShapeB.GetDebugName());
	}

	// Whether an operand boundary point lies on the composed boundary.
	protected bool KeepsPointOfA(vector point) { return true; }
	protected bool KeepsPointOfB(vector point) { return true; }

	protected void FilterOperandPoints(notnull array<vector> pointsA, notnull array<vector> pointsB,
		notnull array<vector> outPoints)
	{
		foreach (vector pointA : pointsA)
		{
			if (KeepsPointOfA(pointA))
				outPoints.Insert(pointA);
		}
		foreach (vector pointB : pointsB)
		{
			if (KeepsPointOfB(pointB))
				outPoints.Insert(pointB);
		}
	}

	protected void CopyEvenly(notnull array<vector> candidates, int count, notnull array<vector> outSamples)
	{
		if (count < 1 || candidates.IsEmpty())
			return;

		if (candidates.Count() <= count)
		{
			foreach (vector candidate : candidates)
				outSamples.Insert(candidate);
			return;
		}

		float step = candidates.Count() / (count * 1.0);
		for (int i = 0; i < count; i++)
		{
			int index = Math.Floor(step * i);
			outSamples.Insert(candidates[index]);
		}
	}

	protected void PopulateSnapshot(notnull RV_BinaryZoneShape snapshot)
	{
		if (m_ShapeA)
			snapshot.m_ShapeA = m_ShapeA.CreateSnapshot();
		if (m_ShapeB)
			snapshot.m_ShapeB = m_ShapeB.CreateSnapshot();
		if (snapshot.m_ShapeA && (snapshot.m_ShapeA == m_ShapeA || !snapshot.m_ShapeA.IsSnapshotReadOnly()))
			snapshot.m_ShapeA = null;
		if (snapshot.m_ShapeB && (snapshot.m_ShapeB == m_ShapeB || !snapshot.m_ShapeB.IsSnapshotReadOnly()))
			snapshot.m_ShapeB = null;

		snapshot.m_iSnapshotSerial = m_iSnapshotSerial;
		snapshot.m_iLastSerialA = -1;
		snapshot.m_iLastSerialB = -1;
		snapshot.m_bHasLatchedSerials = false;
		snapshot.MarkSnapshotReadOnly();
	}

	// Finds a definite clearance witness without making absence claims from a
	// finite sample. When no witness is found, callers return UNKNOWN unless a
	// separate bound proves the composition empty.
	protected RV_EPlayableInteriorStatus SearchPlayableInteriorWitness(float minimumClearance)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		float clearance = Math.Max(minimumClearance, 0);
		array<vector> seeds = {};
		seeds.Insert(GetCentre());
		seeds.Insert(m_ShapeA.GetCentre());
		seeds.Insert(m_ShapeB.GetCentre());

		float samplingScale = Math.Max(GetBoundingRadius() / 32.0, 0.25);
		float targetSpacing = Math.Max(clearance, samplingScale);
		int sampleCountA = Math.Ceil(m_ShapeA.GetBoundaryLength() / targetSpacing);
		int sampleCountB = Math.Ceil(m_ShapeB.GetBoundaryLength() / targetSpacing);
		sampleCountA = Math.Min(Math.Max(sampleCountA, 32), 256);
		sampleCountB = Math.Min(Math.Max(sampleCountB, 32), 256);
		m_ShapeA.GetBoundarySamples(sampleCountA, seeds);
		m_ShapeB.GetBoundarySamples(sampleCountB, seeds);

		foreach (vector seed : seeds)
		{
			if (SignedDistance(seed) <= -clearance + 0.0001)
				return RV_EPlayableInteriorStatus.PRESENT;

			vector interior;
			if (!FindNearestInterior(seed, clearance, interior))
				continue;
			if (SignedDistance(interior) <= -clearance + 0.0001)
				return RV_EPlayableInteriorStatus.PRESENT;
		}

		return RV_EPlayableInteriorStatus.UNKNOWN;
	}
}

class RV_ZoneIntersection : RV_BinaryZoneShape
{
	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		RV_EPlayableInteriorStatus statusA = m_ShapeA.GetPlayableInteriorStatus(minimumClearance);
		RV_EPlayableInteriorStatus statusB = m_ShapeB.GetPlayableInteriorStatus(minimumClearance);
		if (statusA == RV_EPlayableInteriorStatus.NONE || statusB == RV_EPlayableInteriorStatus.NONE)
			return RV_EPlayableInteriorStatus.NONE;

		float centreDistance = vector.DistanceXZ(m_ShapeA.GetCentre(), m_ShapeB.GetCentre());
		if (centreDistance > m_ShapeA.GetBoundingRadius() + m_ShapeB.GetBoundingRadius())
			return RV_EPlayableInteriorStatus.NONE;

		return SearchPlayableInteriorWitness(minimumClearance);
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;

		return Math.Max(m_ShapeA.SignedDistance(position), m_ShapeB.SignedDistance(position));
	}

	override vector GetCentre()
	{
		if (!IsValid())
			return vector.Zero;

		vector centreA = m_ShapeA.GetCentre();
		vector centreB = m_ShapeB.GetCentre();
		if (SignedDistance(centreA) <= SignedDistance(centreB))
			return centreA;

		return centreB;
	}

	// Either operand encloses the entire intersection, so the smaller bound
	// suffices once offset from its own centre to GetCentre().
	override float GetBoundingRadius()
	{
		if (!IsValid())
			return 0;

		vector centre = GetCentre();
		float boundA = vector.DistanceXZ(centre, m_ShapeA.GetCentre()) + m_ShapeA.GetBoundingRadius();
		float boundB = vector.DistanceXZ(centre, m_ShapeB.GetCentre()) + m_ShapeB.GetBoundingRadius();
		return Math.Min(boundA, boundB);
	}

	override protected bool KeepsPointOfA(vector point) { return m_ShapeB.SignedDistance(point) <= 0.01; }
	override protected bool KeepsPointOfB(vector point) { return m_ShapeA.SignedDistance(point) <= 0.01; }
}
