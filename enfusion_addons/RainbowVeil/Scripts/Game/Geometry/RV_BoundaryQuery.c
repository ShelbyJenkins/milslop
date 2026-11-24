// Immutable handle over one detached play-zone snapshot.
class RV_ZoneQuery
{
	protected ref RV_ZoneShape m_Snapshot;
	protected int m_iSnapshotSerial;

	void RV_ZoneQuery(RV_ZoneShape snapshot, int snapshotSerial)
	{
		m_Snapshot = snapshot;
		m_iSnapshotSerial = snapshotSerial;
	}

	bool IsValid() { return m_Snapshot && m_Snapshot.IsSnapshotReadOnly() && m_Snapshot.IsValid(); }
	int GetSnapshotSerial() { return m_iSnapshotSerial; }
	RV_ZoneShape GetShape() { return m_Snapshot; }

	bool SampleSignedDistance(vector position, out float signedDistance)
	{
		signedDistance = float.MAX;
		if (!IsValid())
			return false;

		signedDistance = m_Snapshot.SignedDistance(position);
		return signedDistance != float.MAX;
	}
}

// Canonical logical progress from the authored play-zone boundary to Outer
// Bounds. Presentation trims are deliberately absent from this contract.
class RV_BoundaryPositionSample
{
	protected float m_fSignedDistance;
	protected float m_fOuterBounds;
	protected int m_iSnapshotSerial;

	// Public only because Enforce Script has no friend access. Consumers should
	// treat samples as query-owned scratch output and not configure them directly.
	void Configure(float signedDistance, int snapshotSerial, float outerBounds)
	{
		m_fSignedDistance = signedDistance;
		m_fOuterBounds = outerBounds;
		m_iSnapshotSerial = snapshotSerial;
	}

	float GetSignedDistance() { return m_fSignedDistance; }
	float GetOutsideDistance() { return Math.Max(m_fSignedDistance, 0); }
	int GetSnapshotSerial() { return m_iSnapshotSerial; }
	bool IsInside() { return m_fSignedDistance <= 0; }
	bool IsOutside() { return m_fSignedDistance > 0; }

	// 0 at or inside the authored boundary, 1 at or beyond Outer Bounds.
	float GetOuterBoundsProgress01()
	{
		if (m_fOuterBounds <= 0)
			return 0;

		return Math.Clamp(GetOutsideDistance() / m_fOuterBounds, 0, 1);
	}

	float GetOuterBoundsPercentage() { return GetOuterBoundsProgress01() * 100; }

	// Same Outer Bounds denominator, negative inside the play zone and positive outside.
	float GetSignedOuterBoundsPercentage()
	{
		if (m_fOuterBounds <= 0)
			return 0;

		return Math.Clamp((m_fSignedDistance / m_fOuterBounds) * 100, -100, 100);
	}
}

// Binds one frozen geometry revision and Outer Bounds denominator so every
// entity sampled in one evaluation pass uses the same contract.
class RV_BoundaryQuery
{
	protected ref RV_ZoneQuery m_ZoneQuery;
	protected float m_fOuterBounds;
	protected float m_fOuterWallMinimum;

	void RV_BoundaryQuery(RV_ZoneQuery zoneQuery, float outerBounds, float outerWallMinimum = 0)
	{
		m_ZoneQuery = zoneQuery;
		m_fOuterBounds = outerBounds;
		m_fOuterWallMinimum = outerWallMinimum;
	}

	bool IsValid() { return m_ZoneQuery && m_ZoneQuery.IsValid() && m_fOuterBounds > 0; }

	int GetSnapshotSerial()
	{
		if (!m_ZoneQuery)
			return 0;

		return m_ZoneQuery.GetSnapshotSerial();
	}

	float GetOuterBounds() { return m_fOuterBounds; }
	float GetOuterWallMinimum() { return m_fOuterWallMinimum; }

	RV_ZoneShape GetShape()
	{
		if (!m_ZoneQuery)
			return null;

		return m_ZoneQuery.GetShape();
	}

	bool SamplePositionInto(vector position, notnull RV_BoundaryPositionSample sample)
	{
		if (!IsValid())
			return false;

		float signedDistance;
		if (!m_ZoneQuery.SampleSignedDistance(position, signedDistance))
			return false;

		sample.Configure(signedDistance, m_ZoneQuery.GetSnapshotSerial(), m_fOuterBounds);
		return true;
	}
}
