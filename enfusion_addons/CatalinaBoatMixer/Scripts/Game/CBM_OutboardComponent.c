[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "An outboard motor's push: the boat's thrust, applied here and turned with the helm.")]
class CBM_OutboardComponentClass : ScriptComponentClass
{
}

//! Where an outboard motor pushes its boat, and how far it turns.
//!
//! It sits on an entity with no model in a slot of the boat, placed at the propeller by the slot's
//! Offset and Angles and on no PivotID, so the slot holds it still while the helm turns its push.
//! The boat's CBM_HelmComponent pushes the boat here every physics step with the thrust the boat's
//! buoyancy component authors, along this entity's forward axis turned about its up axis by the
//! helm: the helm's Lock Angle at full helm, the push toward port as the boat turns to starboard.
//! The helm also pushes the turned leg sideways as a rudder, by the square of the boat's speed
//! along its hull. A boat with outboards authors no ThrustPoints; with none the native thrust and
//! native steering do nothing.
class CBM_OutboardComponent : ScriptComponent
{
	protected CBM_HelmComponent m_Helm;

	//! The helm's Lock Angle, degrees; 0 for an outboard on no boat.
	protected float GetLockAngle()
	{
		if (!m_Helm)
			m_Helm = CBM_HelmComponent.Find(GetOwner().GetParent());

		if (!m_Helm)
			return 0;

		return m_Helm.GetLockAngle();
	}

	//! Effects use the same shaft direction as thrust, including on remote proxies.
	vector GetEffectDirection(float steering)
	{
		vector transform[4];
		GetOwner().GetWorldTransform(transform);
		float angle = steering * GetLockAngle() * Math.DEG2RAD;
		return (transform[2] * Math.Cos(angle) - transform[0] * Math.Sin(angle)).Normalized();
	}

	float GetEffectPower(float power, float steering, bool pivot, float surge) { return power; }

	//! Estimated hull-forward acceleration, yaw moment per mass, and sideways acceleration; a negative power pushes astern.
	vector EstimateSteering(float speed, float ahead, float astern, float power, bool pivot, float steering, float rudder)
	{
		vector local[4];
		GetOwner().GetLocalTransform(local);
		float angle = steering * GetLockAngle() * Math.DEG2RAD;
		float push = ahead * power;
		if (power < 0) push = astern * power;
		float forward = push * Math.Cos(angle);
		float side = -push * Math.Sin(angle) - steering * rudder * speed * Math.AbsFloat(speed);
		return Vector(forward, local[3][2] * side - local[3][0] * forward, side);
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the propeller is in the water where the boat is drawn, for its effects: the thrust's
	//! own test at the thrust's own point.
	bool IsPropInWater()
	{
		IEntity owner = GetOwner();
		return IsInWater(owner.GetWorld(), owner.GetOrigin());
	}

	//------------------------------------------------------------------------------------------------
	//! Whether a propeller at this point is in the water: under the surface, or, run into the ground,
	//! under ground that the water covers, so it pushes through the bed of shallows but not on a bank.
	protected static bool IsInWater(BaseWorld world, vector point)
	{
		vector test = point;
		// Terrain-free test oceans have no ground to read.
		GenericWorldEntity worldEntity = GetGame().GetWorldEntity();
		if (worldEntity && worldEntity.GetTerrain(0, 0))
			test[1] = Math.Max(point[1], world.GetSurfaceY(point[0], point[2]));

		vector surface;
		EWaterSurfaceType surfaceType;
		vector surfaceTransform[4];
		vector surfaceExtents;
		return ChimeraWorldUtils.TryGetWaterSurface(world, test, surface, surfaceType, surfaceTransform, surfaceExtents) && surface[1] > test[1];
	}

	//------------------------------------------------------------------------------------------------
	//! Resolve the thrust point from the hull snapshot and check that it is in the water.
	protected bool IsUnderWater(IEntity boat, CBM_VesselStep step, out vector transform[4])
	{
		vector local[4];
		GetOwner().GetLocalTransform(local);
		Math3D.MatrixMultiply4(step.ModelPose, local, transform);
		return IsInWater(boat.GetWorld(), transform[3]);
	}

	//------------------------------------------------------------------------------------------------
	//! Apply thrust only while this point is in the water.
	//! \param acceleration the boat's acceleration from this outboard, m/s2, negative astern
	//! \param steering the helm, from -1, hard to port, to 1, hard to starboard
	void Push(IEntity boat, CBM_VesselStep step, float acceleration, float steering)
	{
		vector transform[4];
		if (!IsUnderWater(boat, step, transform))
			return;

		float angle = steering * GetLockAngle() * Math.DEG2RAD;
		vector direction = transform[2] * Math.Cos(angle) - transform[0] * Math.Sin(angle);
		step.AddImpulseAt(transform[3], direction * (acceleration * step.Mass * step.Seconds));
	}

	//------------------------------------------------------------------------------------------------
	//! Apply rudder force from steering and surge speed, toward port as the boat turns to starboard
	//! and the other way with sternway.
	//! \param steering the helm, from -1, hard to port, to 1, hard to starboard
	//! \param rudder the boat's sideways acceleration at full helm, m/s2 per (m/s)2 of speed along the hull
	void Rudder(IEntity boat, CBM_VesselStep step, float steering, float rudder)
	{
		vector transform[4];
		if (rudder <= 0 || steering == 0 || !IsUnderWater(boat, step, transform))
			return;

		float surge = vector.Dot(step.Velocity, transform[2]);
		float acceleration = -steering * rudder * surge * Math.AbsFloat(surge);
		step.AddImpulseAt(transform[3], transform[0] * (acceleration * step.Mass * step.Seconds));
	}
}
