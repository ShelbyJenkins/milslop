enum RV_EVerticalMode
{
	UNBOUNDED,
	TERRAIN_RELATIVE,
	ABSOLUTE_BAND
}

// The terrain-relative mode receives height through this seam so its tests do
// not need a world.
class RV_SurfaceHeightSource
{
	protected bool m_bSnapshotReadOnly;

	float GetSurfaceY(float x, float z)
	{
		return 0;
	}

	// Custom sources must return a detached, read-only reader. Returning null by
	// default is fail-closed: the enclosing zone cannot otherwise guarantee that
	// a published query stays immutable for its complete lifetime.
	RV_SurfaceHeightSource CreateSnapshot()
	{
		return null;
	}

	bool IsSnapshotReadOnly()
	{
		return m_bSnapshotReadOnly;
	}

	protected void MarkSnapshotReadOnly()
	{
		m_bSnapshotReadOnly = true;
	}
}

class RV_VerticalZoneShape : RV_ZoneShape
{
	protected ref RV_ZoneShape m_HorizontalShape;
	protected RV_EVerticalMode m_eVerticalMode;
	protected float m_fHeightAboveTerrain;
	protected float m_fDepthBelowTerrain;
	protected float m_fMinimumY;
	protected float m_fMaximumY;
	protected ref RV_SurfaceHeightSource m_SurfaceHeightSource;
	protected RV_ZoneShape m_LastObservedHorizontalShape;
	protected int m_iLastHorizontalSnapshotSerial = -1;
	protected bool m_bHasObservedHorizontalSnapshot;

	void ConfigureUnbounded(RV_ZoneShape horizontalShape)
	{
		if (m_bSnapshotReadOnly)
			return;

		m_HorizontalShape = horizontalShape;
		m_eVerticalMode = RV_EVerticalMode.UNBOUNDED;
		ResetHorizontalObservation();
		m_iSnapshotSerial++;
	}

	void ConfigureAbsolute(
		RV_ZoneShape horizontalShape,
		float minimumY,
		float maximumY)
	{
		if (m_bSnapshotReadOnly)
			return;

		m_HorizontalShape = horizontalShape;
		m_eVerticalMode = RV_EVerticalMode.ABSOLUTE_BAND;
		m_fMinimumY = minimumY;
		m_fMaximumY = maximumY;
		ResetHorizontalObservation();
		m_iSnapshotSerial++;
	}

	void ConfigureTerrainRelative(
		RV_ZoneShape horizontalShape,
		float depthBelow,
		float heightAbove,
		RV_SurfaceHeightSource heightSource)
	{
		if (m_bSnapshotReadOnly)
			return;

		m_HorizontalShape = horizontalShape;
		m_eVerticalMode = RV_EVerticalMode.TERRAIN_RELATIVE;
		m_fDepthBelowTerrain = depthBelow;
		m_fHeightAboveTerrain = heightAbove;
		m_SurfaceHeightSource = heightSource;
		ResetHorizontalObservation();
		m_iSnapshotSerial++;
	}

	override RV_ZoneShape CreateSnapshot()
	{
		RV_VerticalZoneShape snapshot = new RV_VerticalZoneShape();
		if (m_HorizontalShape)
			snapshot.m_HorizontalShape = m_HorizontalShape.CreateSnapshot();
		if (snapshot.m_HorizontalShape
			&& (snapshot.m_HorizontalShape == m_HorizontalShape
				|| !snapshot.m_HorizontalShape.IsSnapshotReadOnly()))
		{
			snapshot.m_HorizontalShape = null;
		}

		snapshot.m_eVerticalMode = m_eVerticalMode;
		snapshot.m_fHeightAboveTerrain = m_fHeightAboveTerrain;
		snapshot.m_fDepthBelowTerrain = m_fDepthBelowTerrain;
		snapshot.m_fMinimumY = m_fMinimumY;
		snapshot.m_fMaximumY = m_fMaximumY;
		if (m_SurfaceHeightSource)
		{
			snapshot.m_SurfaceHeightSource =
				m_SurfaceHeightSource.CreateSnapshot();
			if (snapshot.m_SurfaceHeightSource == m_SurfaceHeightSource
				|| (snapshot.m_SurfaceHeightSource
					&& !snapshot.m_SurfaceHeightSource.IsSnapshotReadOnly()))
			{
				snapshot.m_SurfaceHeightSource = null;
			}
		}
		snapshot.m_iSnapshotSerial = m_iSnapshotSerial;
		snapshot.ResetHorizontalObservation();
		snapshot.MarkSnapshotReadOnly();
		return snapshot;
	}

	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(
		float minimumClearance = 0.01)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		float clearance = Math.Max(minimumClearance, 0);
		RV_EPlayableInteriorStatus horizontalStatus =
			m_HorizontalShape.GetPlayableInteriorStatus(clearance);
		if (horizontalStatus == RV_EPlayableInteriorStatus.NONE)
			return RV_EPlayableInteriorStatus.NONE;

		if (m_eVerticalMode == RV_EVerticalMode.UNBOUNDED)
			return horizontalStatus;

		float verticalThickness;
		if (m_eVerticalMode == RV_EVerticalMode.ABSOLUTE_BAND)
			verticalThickness = m_fMaximumY - m_fMinimumY;
		else
			verticalThickness = m_fDepthBelowTerrain + m_fHeightAboveTerrain;

		if (verticalThickness * 0.5 < clearance)
			return RV_EPlayableInteriorStatus.NONE;

		return horizontalStatus;
	}

	override void BeginQuery()
	{
		if (m_bSnapshotReadOnly)
			return;

		if (m_HorizontalShape)
		{
			m_HorizontalShape.BeginQuery();
			ObserveHorizontalSnapshot();
		}
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;

		float horizontalDistance = m_HorizontalShape.SignedDistance(position);
		if (m_eVerticalMode == RV_EVerticalMode.UNBOUNDED)
			return horizontalDistance;

		float minimumY;
		float maximumY;
		if (!GetVerticalLimits(position, minimumY, maximumY))
			return float.MAX;

		float verticalDistance;
		if (position[1] < minimumY)
			verticalDistance = minimumY - position[1];
		else if (position[1] > maximumY)
			verticalDistance = position[1] - maximumY;
		else
			verticalDistance = -Math.Min(
				position[1] - minimumY,
				maximumY - position[1]
			);

		float horizontalOutside = Math.Max(horizontalDistance, 0);
		float verticalOutside = Math.Max(verticalDistance, 0);
		return Math.Sqrt(
			(horizontalOutside * horizontalOutside)
			+ (verticalOutside * verticalOutside)
		) + Math.Min(Math.Max(horizontalDistance, verticalDistance), 0);
	}

	override vector GetCentre()
	{
		if (!m_HorizontalShape)
			return vector.Zero;

		vector centre = m_HorizontalShape.GetCentre();
		if (m_eVerticalMode == RV_EVerticalMode.ABSOLUTE_BAND)
			centre[1] = (m_fMinimumY + m_fMaximumY) * 0.5;
		else if (m_eVerticalMode == RV_EVerticalMode.TERRAIN_RELATIVE
			&& m_SurfaceHeightSource)
		{
			float surfaceY = m_SurfaceHeightSource.GetSurfaceY(centre[0], centre[2]);
			centre[1] = surfaceY
				+ ((m_fHeightAboveTerrain - m_fDepthBelowTerrain) * 0.5);
		}

		return centre;
	}

	override float GetBoundingRadius()
	{
		if (!m_HorizontalShape)
			return 0;

		return m_HorizontalShape.GetBoundingRadius();
	}

	override float GetBoundaryLength()
	{
		if (!m_HorizontalShape)
			return 0;

		return m_HorizontalShape.GetBoundaryLength();
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (m_HorizontalShape)
			m_HorizontalShape.GetBoundarySamples(count, outSamples);
	}

	override bool TryGetContiguitySample(
		float x,
		float z,
		out vector sample)
	{
		if (!IsValid())
			return false;

		vector probe = Vector(x, GetCentre()[1], z);
		if (m_eVerticalMode == RV_EVerticalMode.UNBOUNDED)
		{
			sample = probe;
			return true;
		}

		float minimumY;
		float maximumY;
		if (!GetVerticalLimits(probe, minimumY, maximumY))
			return false;

		sample = Vector(x, (minimumY + maximumY) * 0.5, z);
		return true;
	}

	override bool HasOrderedBoundaryLoop()
	{
		return m_HorizontalShape
			&& m_HorizontalShape.HasOrderedBoundaryLoop();
	}

	override void GetBoundaryMarkerPositions(
		float spacing,
		notnull array<vector> outPositions)
	{
		if (m_HorizontalShape)
			m_HorizontalShape.GetBoundaryMarkerPositions(spacing, outPositions);
	}

	override void GetStraightBoundaryEdgeLengths(
		notnull array<float> outEdgeLengths)
	{
		if (m_HorizontalShape)
			m_HorizontalShape.GetStraightBoundaryEdgeLengths(outEdgeLengths);
	}

	override void GetStraightBoundarySegments(
		notnull array<vector> outSegments)
	{
		if (m_HorizontalShape)
			m_HorizontalShape.GetStraightBoundarySegments(outSegments);
	}

	override float GetConstantBoundaryRadius()
	{
		if (!m_HorizontalShape)
			return 0;

		return m_HorizontalShape.GetConstantBoundaryRadius();
	}

	override bool GetBoundaryInwardNormal(vector position, out vector inward)
	{
		if (!m_HorizontalShape)
			return false;

		// Boundary presentation is horizontal. Delegating prevents the vertical
		// SDF term from masking the XZ gradient at terrain height.
		return m_HorizontalShape.GetBoundaryInwardNormal(position, inward);
	}

	override bool IsValid()
	{
		if (!m_HorizontalShape || !m_HorizontalShape.IsValid())
			return false;

		if (m_eVerticalMode == RV_EVerticalMode.UNBOUNDED)
			return true;
		if (m_eVerticalMode == RV_EVerticalMode.ABSOLUTE_BAND)
			return m_fMaximumY > m_fMinimumY;

		return m_SurfaceHeightSource
			&& m_fDepthBelowTerrain >= 0
			&& m_fHeightAboveTerrain >= 0
			&& (m_fDepthBelowTerrain + m_fHeightAboveTerrain) > 0;
	}

	override string GetDebugName()
	{
		if (!m_HorizontalShape)
			return "RV_VerticalZoneShape(unconfigured)";

		return string.Format(
			"RV_VerticalZoneShape(mode=%1 horizontal=%2)",
			m_eVerticalMode,
			m_HorizontalShape.GetDebugName()
		);
	}

	protected bool GetVerticalLimits(
		vector position,
		out float minimumY,
		out float maximumY)
	{
		if (m_eVerticalMode == RV_EVerticalMode.ABSOLUTE_BAND)
		{
			minimumY = m_fMinimumY;
			maximumY = m_fMaximumY;
			return true;
		}

		if (m_eVerticalMode != RV_EVerticalMode.TERRAIN_RELATIVE
			|| !m_SurfaceHeightSource)
		{
			return false;
		}

		float surfaceY = m_SurfaceHeightSource.GetSurfaceY(position[0], position[2]);
		minimumY = surfaceY - m_fDepthBelowTerrain;
		maximumY = surfaceY + m_fHeightAboveTerrain;
		return true;
	}

	protected void ResetHorizontalObservation()
	{
		m_LastObservedHorizontalShape = null;
		m_iLastHorizontalSnapshotSerial = -1;
		m_bHasObservedHorizontalSnapshot = false;
	}

	protected void ObserveHorizontalSnapshot()
	{
		if (!m_HorizontalShape)
			return;

		int childSerial = m_HorizontalShape.GetSnapshotSerial();
		if (!m_bHasObservedHorizontalSnapshot)
		{
			m_LastObservedHorizontalShape = m_HorizontalShape;
			m_iLastHorizontalSnapshotSerial = childSerial;
			m_bHasObservedHorizontalSnapshot = true;
			return;
		}

		if (m_LastObservedHorizontalShape == m_HorizontalShape
			&& m_iLastHorizontalSnapshotSerial == childSerial)
		{
			return;
		}

		m_LastObservedHorizontalShape = m_HorizontalShape;
		m_iLastHorizontalSnapshotSerial = childSerial;
		m_iSnapshotSerial++;
	}
}
