// Contained tornadoes roam between the inner and outer walls, or anywhere inside
// the outer wall when entry is enabled, following the wall while it moves.
// Tornadoes the director does not own keep stock behavior.

modded class C3Tornado_Component
{
	// Short local legs follow the wall while allowing outward travel.
	protected static const float RV_ROAM_REACH_FACTOR = 1.2;
	protected static const float RV_ROAM_STEP_MINIMUM = 40;
	protected static const float RV_ROAM_STEP_MAXIMUM = 250;
	// A leg sampled at eight points can bulge slightly past a curved band edge.
	protected static const float RV_CONTAINMENT_SLACK_METRES = 1.0;
	// A blocked tornado is asked for a destination on every movement update.
	protected static const float RV_SEARCH_BACKOFF_SECONDS = 2.0;

	protected ref RV_TornadoContainment m_RV_Containment;
	protected float m_fRV_RoamStep;
	protected float m_fRV_SearchBackoff;
	protected int m_iRV_RecoveryCount;

	// Called by the director right after the spawn, before the first movement
	// update, so the arena's ranges replace the prefab's.
	void RV_Configure(RV_TornadoContainment containment, float lifetimeSeconds, float movementSpeed)
	{
		if (lifetimeSeconds > 0)
			m_fLifetimeSeconds = lifetimeSeconds;

		if (movementSpeed > 0)
			m_fMovementSpeed = movementSpeed;

		m_eMovementMode = C3Tornado_EMovementMode.RANDOM_ROAM;
		IEntity owner = GetOwner();
		if (owner)
			m_vHomePosition = owner.GetOrigin();

		RV_SetContainment(containment);
	}

	void RV_SetContainment(RV_TornadoContainment containment)
	{
		m_RV_Containment = containment;
		// New geometry may be satisfiable where the old one was not.
		m_fRV_SearchBackoff = 0;
		if (!containment || !containment.IsValid())
		{
			m_fRV_RoamStep = 0;
			m_bHasDestination = false;
			return;
		}

		float reach = Math.Max(RV_ROAM_STEP_MINIMUM, containment.GetMinimumSignedDistance() * 2) * RV_ROAM_REACH_FACTOR;
		m_fRV_RoamStep = Math.Clamp(reach, RV_ROAM_STEP_MINIMUM, RV_ROAM_STEP_MAXIMUM);

		// A destination the new geometry still allows is kept, so a moving veil
		// does not force a candidate search per tick per tornado.
		if (m_bHasDestination && !containment.Contains(m_vDestination))
			m_bHasDestination = false;
	}

	bool RV_IsContained() { return m_RV_Containment != null && m_RV_Containment.IsValid(); }
	int RV_GetRecoveryCount() { return m_iRV_RecoveryCount; }
	vector RV_GetSpawnPosition() { return m_vHomePosition; }

	override protected void ChooseNewDestination(IEntity owner)
	{
		if (!RV_IsContained() || !owner)
		{
			super.ChooseNewDestination(owner);
			return;
		}

		vector current = owner.GetOrigin();
		if (m_fRV_SearchBackoff > 0)
		{
			m_vDestination = current;
			m_bHasDestination = false;
			return;
		}

		vector destination;
		if (m_RV_Containment.TryFindRoamDestination(GetGame().GetWorld(), current, m_vTravelDirection, m_fRV_RoamStep,
			m_fGroundOffset, destination))
		{
			m_vDestination = destination;
			m_bHasDestination = true;
			return;
		}

		// No legal leg from here. Holding position is correct: the stock
		// fallback would resume roaming a circle that leaves the veil.
		m_vDestination = current;
		m_bHasDestination = false;
		m_fRV_SearchBackoff = RV_SEARCH_BACKOFF_SECONDS;
	}

	// Legs are already band-checked, so this only recovers a tornado that a zone
	// refresh or terrain query left outside the band, along the wall normal.
	override protected void UpdateAuthoritativeMovement(IEntity owner, float timeSlice)
	{
		// Retired before super, so the tick the backoff expires on searches again.
		if (m_fRV_SearchBackoff > 0)
			m_fRV_SearchBackoff = Math.Max(m_fRV_SearchBackoff - timeSlice, 0);

		super.UpdateAuthoritativeMovement(owner, timeSlice);
		if (!RV_IsContained() || !owner || owner.IsDeleted())
			return;

		vector position = owner.GetOrigin();
		if (m_RV_Containment.MeasureExcess(position) <= RV_CONTAINMENT_SLACK_METRES)
			return;

		vector recovered;
		if (!m_RV_Containment.TryProjectInside(position, recovered))
			return;

		World world = GetGame().GetWorld();
		if (world)
			recovered[1] = world.GetSurfaceY(recovered[0], recovered[2]) + m_fGroundOffset;

		vector previousPosition = position;
		owner.SetOrigin(recovered);
		if (m_RplComponent)
			m_RplComponent.ForceNodeMovement(previousPosition);

		m_iRV_RecoveryCount++;
		m_bHasDestination = false;
	}
}
