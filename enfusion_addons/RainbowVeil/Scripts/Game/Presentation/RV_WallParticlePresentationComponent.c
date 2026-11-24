class RV_WallParticlePresentationComponentClass : RV_BoundaryPresentationComponentClass {}

class RV_WallParticlePresentationComponent : RV_BoundaryPresentationComponent
{
	// A distant wall can have thousands of sites without spending a single spawn slot.
	protected static const int RV_MAX_SITES_PER_BATCH = 256;
	protected float m_fSpawnRangeSq;
	protected float m_fReleaseRangeSq;
	protected bool m_bHasCamera;
	protected vector m_vRangeCamera;
	protected int m_iRangeSnapshotSerial = -1;
	protected int m_iNextParticleSite = -1;
	protected int m_iRemainingParticleSites;
	protected int m_iSpawnBatchSize = 16;
	protected int m_iCompletedSpawnBatches;
	protected int m_iLargestSpawnBatch;
	protected bool m_bBuildingParticleLayout;

	override protected bool ApplyConfiguration(notnull RV_ZoneConfigurationComponent configuration)
	{
		float range = configuration.GetResolvedSettings().m_fWallParticleRange;
		m_fSpawnRangeSq = range * range;
		float releaseRange = range * 1.1;
		m_fReleaseRangeSq = releaseRange * releaseRange;
		return true;
	}

	protected int GetParticleSiteCount() { return 0; }
	// True spends one slot of the effect's authored spawn batch.
	protected bool UpdateParticleSite(int index) { return false; }
	protected void OnParticleLayoutReady() {}

	protected bool IsParticleInRange(vector position, IEntity activeEntity)
	{
		if (m_fSpawnRangeSq == 0)
			return true;
		if (!m_bHasCamera)
			return false;
		float limitSq = m_fSpawnRangeSq;
		if (activeEntity)
			limitSq = m_fReleaseRangeSq;
		return vector.DistanceSq(position, m_vRangeCamera) <= limitSq;
	}

	bool IsBuildPending() { return m_iNextParticleSite >= 0; }

	protected void StartParticleLayout(int batchSize)
	{
		m_iSpawnBatchSize = Math.Max(batchSize, 1);
		m_iCompletedSpawnBatches = 0;
		m_iLargestSpawnBatch = 0;
		m_bBuildingParticleLayout = true;
		RefreshParticleRange(true);
	}

	override protected void OnPresentationCapabilityCheck()
	{
		if (m_fSpawnRangeSq > 0 && GetParticleSiteCount() > 0)
			RefreshParticleRange(false);
	}

	protected void RefreshParticleRange(bool force)
	{
		BaseWorld world = m_Owner.GetWorld();
		bool hasCamera = m_fSpawnRangeSq > 0 && world && world.GetCurrentCameraId() >= 0;
		vector camera[4];
		if (hasCamera)
			world.GetCurrentCamera(camera);
		if (!force && hasCamera == m_bHasCamera && camera[3] == m_vRangeCamera
			&& m_iRangeSnapshotSerial == m_iLastProviderSnapshotSerial)
			return;
		m_bHasCamera = hasCamera;
		m_vRangeCamera = camera[3];
		m_iRangeSnapshotSerial = m_iLastProviderSnapshotSerial;
		// Revisit the whole layout from the current cursor when the camera or wall moves mid-pass.
		m_iRemainingParticleSites = GetParticleSiteCount();
		if (IsBuildPending())
			return;
		m_iNextParticleSite = 0;
		UpdateParticleBatch();
	}

	protected void UpdateParticleBatch()
	{
		if (!m_bPresentationInitialized || !m_Owner || !GetGame())
		{
			CancelParticleBatches();
			return;
		}
		if (!GetGame().GetPlayerController())
		{
			PausePresentationForMissingController();
			return;
		}

		int count = GetParticleSiteCount();
		if (m_iNextParticleSite >= count)
			m_iNextParticleSite = 0;
		int start = m_iNextParticleSite;
		int end = Math.Min(start + Math.Min(m_iRemainingParticleSites, RV_MAX_SITES_PER_BATCH), count);
		int changed;
		while (m_iNextParticleSite < end && changed < m_iSpawnBatchSize)
		{
			if (UpdateParticleSite(m_iNextParticleSite))
				changed++;
			m_iNextParticleSite++;
		}
		if (m_bBuildingParticleLayout)
		{
			m_iCompletedSpawnBatches++;
			m_iLargestSpawnBatch = Math.Max(m_iLargestSpawnBatch, changed);
		}
		m_iRemainingParticleSites -= m_iNextParticleSite - start;
		if (count > 0 && m_iRemainingParticleSites > 0)
		{
			GetGame().GetCallqueue().CallLater(UpdateParticleBatch, 1, false);
			return;
		}
		m_iNextParticleSite = -1;
		if (m_bBuildingParticleLayout)
			OnParticleLayoutReady();
		m_bBuildingParticleLayout = false;
	}

	protected void CancelParticleBatches()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(UpdateParticleBatch);
		m_iNextParticleSite = -1;
		m_bBuildingParticleLayout = false;
	}
}
