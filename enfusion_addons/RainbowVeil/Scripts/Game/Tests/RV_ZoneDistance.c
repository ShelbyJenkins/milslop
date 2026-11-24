// A reusable interpretation of one signed-distance sample.
//
// Geometry remains the source of truth: negative is inside, positive is
// outside, and zero is the boundary. This geometry-only value deliberately
// exposes metres; rules use RV_BoundaryQuery for canonical Outer Bounds
// progress instead of selecting their own normalization distance.

class RV_ZoneDistance
{
	protected float m_fSignedDistance;
	protected float m_fOutsideDistance;
	protected float m_fInsideDistance;
	protected int m_iSnapshotSerial;

	void Configure(float signedDistance, int snapshotSerial)
	{
		m_fSignedDistance = signedDistance;
		m_fOutsideDistance = Math.Max(signedDistance, 0);
		m_fInsideDistance = Math.Max(-signedDistance, 0);
		m_iSnapshotSerial = snapshotSerial;
	}

	float GetSignedDistance()
	{
		return m_fSignedDistance;
	}

	float GetOutsideDistance()
	{
		return m_fOutsideDistance;
	}

	float GetInsideDistance()
	{
		return m_fInsideDistance;
	}

	int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	bool IsInside()
	{
		return m_fSignedDistance <= 0;
	}

	bool IsOutside()
	{
		return m_fSignedDistance > 0;
	}

	// Compatibility helper for geometry-only extensions with their own scale.
	// Bundled rules must use RV_BoundaryQuery so they all share canonical Outer
	// Bounds rather than supplying independent normalization distances here.
	float GetOutsideFraction(float fullEffectDistance)
	{
		if (!IsOutside())
			return 0;

		if (fullEffectDistance <= 0)
			return 1;

		return Math.Min(m_fOutsideDistance / fullEffectDistance, 1);
	}

}
