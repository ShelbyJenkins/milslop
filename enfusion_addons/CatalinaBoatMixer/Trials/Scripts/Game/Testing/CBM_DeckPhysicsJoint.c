//! Trial-only native constraint. Script runs only on attach, mode change and release.
//! The engine solver carries the bodies; this class never writes a transform or velocity.
class CBM_DeckPhysicsJoint
{
	protected Physics6DOFJoint m_Joint;
	protected bool m_bDeckMotion;

	bool IsAttached() { return m_Joint != null; }
	bool AllowsDeckMotion() { return m_bDeckMotion && IsAttached(); }

	bool Attach(IEntity boat, IEntity vehicle)
	{
		if (m_Joint || !boat || !vehicle || vehicle.GetParent())
			return false;
		Physics boatPhysics = boat.GetPhysics();
		Physics vehiclePhysics = vehicle.GetPhysics();
		if (!boatPhysics || !vehiclePhysics || !boatPhysics.IsDynamic() || !vehiclePhysics.IsDynamic())
			return false;

		vector boatTransform[4], vehicleTransform[4], anchor[4];
		boat.GetTransform(boatTransform);
		vehicle.GetTransform(vehicleTransform);
		boat.GetTransform(anchor);
		anchor[3] = vehicle.CoordToParent(vehiclePhysics.GetCenterOfMass());
		vector boatFrame[4], vehicleFrame[4];
		Math3D.MatrixInvMultiply4(boatTransform, anchor, boatFrame);
		Math3D.MatrixInvMultiply4(vehicleTransform, anchor, vehicleFrame);
		// Match vanilla SCR_JointBaseEntity: the native frames are relative to
		// each body's centre of mass, not the entity's model origin.
		boatFrame[3] = boatFrame[3] - boatPhysics.GetCenterOfMass();
		vehicleFrame[3] = vehicleFrame[3] - vehiclePhysics.GetCenterOfMass();
		m_Joint = PhysicsJoint.Create6DOF(vehicle, boat, vehicleFrame, boatFrame, false, -1);
		if (!m_Joint)
			return false;
		m_Joint.SetLinearLimits(vector.Zero, vector.Zero);
		m_Joint.SetAngularLimits(vector.Zero, vector.Zero);
		vehiclePhysics.SetActive(ActiveState.ALWAYS_ACTIVE);
		m_bDeckMotion = false;
		return true;
	}

	//! A hypothesis to test: free deck X/Z and yaw, retain height, pitch and roll.
	//! Free axes supply no force along the deck. This is not a claim of working carry.
	void AllowDeckMotion()
	{
		if (!m_Joint)
			return;
		m_Joint.SetLimit(0, 1, -1);
		m_Joint.SetLimit(2, 1, -1);
		m_Joint.SetLimit(4, 1, -1);
		m_bDeckMotion = true;
	}

	void Release()
	{
		if (m_Joint)
			m_Joint.Destroy();
		m_Joint = null;
		m_bDeckMotion = false;
	}

	void ~CBM_DeckPhysicsJoint()
	{
		Release();
	}
}
