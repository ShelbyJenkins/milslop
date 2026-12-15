[ComponentEditorProps(category: "GameScripted/MotorPool", description: "Base for airplane-specific MotorPool startup. Holds an air spawn until its occupants are seated and couples the native parking brake to a breakable ground restraint.")]
class MP_AirplaneSpawnComponentClass : ScriptComponentClass {}

class MP_AirplaneSpawnComponent : ScriptComponent
{
	[RplProp()]
	protected MP_EVehicleSpawnMode m_eMode;
	[RplProp()]
	protected bool m_bConfigured;
	[RplProp()]
	protected bool m_bPreparing;
	[RplProp()]
	protected bool m_bStartEngine;
	[RplProp()]
	protected float m_fThrottle;
	[RplProp()]
	protected float m_fSpeed;
	[RplProp()]
	protected float m_fHold;

	protected static ref array<MP_AirplaneSpawnComponent> s_aPlanes = {};
	protected CarControllerComponent m_Controller;
	protected RplComponent m_Replication;
	protected Physics6DOFJoint m_Joint;
	protected vector m_Anchor[4];
	protected bool m_bStarted;
	[RplProp()]
	protected bool m_bParkingBroken;
	protected bool m_bWasPreparing;
	protected bool m_bLaunched;
	protected bool m_bAppliedBrake;
	protected bool m_bAirborneBrakeReleased;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		m_Controller = CarControllerComponent.Cast(owner.FindComponent(CarControllerComponent));
		m_Replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		s_aPlanes.Insert(this);
	}

	// Concrete aircraft adapters initialize the flight mod's power and throttle.
	bool StartAircraft(float throttle) { return false; }
	bool IsMotorPoolAircraft() { return m_bConfigured; }
	bool IsAirborneSpawn() { return m_eMode == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE; }

	void ConfigureGround()
	{
		m_bConfigured = true;
		Replication.BumpMe();
	}

	// Ordinary ground pads request startup after seating, on the physics owner.
	void RequestGroundStart()
	{
		ConfigureGround();
		Rpc(RpcDo_GroundStart);
		RpcDo_GroundStart();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_GroundStart()
	{
		m_bConfigured = true;
		if (OwnsPhysics())
			StartAircraft(0);
	}

	void Prepare(MP_VehiclePadEntity pad, bool startEngine)
	{
		m_bConfigured = true;
		m_bStartEngine = startEngine;
		m_eMode = pad.GetSpawnMode();
		MP_AirborneAirplanePadEntity airborne = MP_AirborneAirplanePadEntity.Cast(pad);
		if (airborne)
		{
			m_fThrottle = airborne.GetAirThrottle();
			m_fSpeed = airborne.GetAirSpeed();
		}
		MP_ParkedAirplanePadEntity parked = MP_ParkedAirplanePadEntity.Cast(pad);
		if (parked)
			m_fHold = parked.GetParkingHold();
		m_bPreparing = true;
		Replication.BumpMe();
	}

	bool IsPrepared()
	{
		return m_Controller && m_Controller.IsEngineOn();
	}

	void ReleaseSpawn()
	{
		if (!m_bPreparing)
			return;
		m_bPreparing = false;
		Replication.BumpMe();
		Rpc(RpcDo_ReleaseSpawn);
		RpcDo_ReleaseSpawn();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_ReleaseSpawn()
	{
		m_bPreparing = false;
		EndPreparation();
		if (!IsAirborneSpawn() || m_bLaunched)
			return;
		Physics physics = GetOwnedPhysics();
		if (!physics)
			return;

		m_bLaunched = true;
		if (m_bStartEngine)
			StartAircraft(m_fThrottle);
		vector transform[4];
		GetOwner().GetWorldTransform(transform);
		physics.SetVelocity(transform[2].Normalized() * m_fSpeed);
		physics.SetAngularVelocity(vector.Zero);
	}

	protected bool OwnsPhysics()
	{
		return !m_Replication || m_Replication.IsOwner();
	}

	protected Physics GetOwnedPhysics()
	{
		if (!OwnsPhysics())
			return null;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(GetOwner());
		if (damage && damage.IsDestroyed())
			return null;
		return GetOwner().GetPhysics();
	}

	// Release the native brake once per peer so later pilot input still works.
	protected void ReleaseAirborneBrake()
	{
		VehicleWheeledSimulation wheels = m_Controller.GetSimulation();
		if (!wheels)
			return;
		m_Controller.SetPersistentHandBrake(false);
		wheels.SetBreak(0, false);
		m_bAirborneBrakeReleased = true;
	}

	// After native controller inputs, before the wheel solver (the Cessna otherwise
	// applies its own automatic brake at zero CarThrust).
	static void BeforePhysics(World world, float timeSlice)
	{
		foreach (MP_AirplaneSpawnComponent plane : s_aPlanes)
		{
			if (plane.GetOwner().GetWorld() == world)
				plane.UpdatePhysics(timeSlice);
		}
	}

	protected void UpdatePhysics(float timeSlice)
	{
		if (!m_bConfigured || !m_Controller)
			return;
		// Replication can precede the RPC. Apply launch velocity in the same step as release.
		if (m_bWasPreparing && !m_bPreparing)
			RpcDo_ReleaseSpawn();

		bool airborne = IsAirborneSpawn();
		if (airborne)
		{
			if (!m_bAirborneBrakeReleased)
				ReleaseAirborneBrake();
			if (m_bLaunched || !m_bPreparing)
				return;
		}
		Physics physics = GetOwnedPhysics();
		if (!physics)
		{
			if (m_bWasPreparing || m_Joint)
				EndPreparation();
			return;
		}

		if (m_eMode == MP_EVehicleSpawnMode.GROUND)
		{
			if (!m_Controller.GetPersistentHandBrake())
				UpdateReleasedBrakes(m_Controller.GetSimulation());
			return;
		}
		if (m_bPreparing)
		{
			m_Controller.SetPersistentHandBrake(m_eMode == MP_EVehicleSpawnMode.PARKED_AIRPLANE);
			if (m_bStartEngine && !m_bStarted)
			{
				float throttle;
				if (airborne)
					throttle = m_fThrottle;
				m_bStarted = StartAircraft(throttle);
			}
			if (airborne)
			{
				// A staging joint can drift far enough for the pad to register a departure.
				if (physics.GetSimulationState() != SimulationState.SIMULATION)
					return;
				physics.ChangeSimulationState(SimulationState.COLLISION);
			}
			m_bWasPreparing = true;
		}

		if (m_eMode != MP_EVehicleSpawnMode.PARKED_AIRPLANE)
			return;
		VehicleWheeledSimulation wheels = m_Controller.GetSimulation();
		if (!m_Controller.GetPersistentHandBrake())
		{
			DestroyJoint();
			SetParkingBroken(false);
			UpdateReleasedBrakes(wheels);
			m_bAppliedBrake = false;
			return;
		}
		wheels.SetBreak(1, true);
		m_bAppliedBrake = true;
		if (m_bParkingBroken)
		{
			DestroyJoint();
			return;
		}
		if (m_Joint)
		{
			vector pose[4];
			physics.GetDirectWorldTransform(pose);
			// Native joints have no break callback; observe the released body's motion.
			// Measure only constrained motion; suspension travel and pitch/roll are free.
			vector offset = pose[3] - m_Anchor[3];
			float across = vector.Dot(offset, m_Anchor[0]);
			float along = vector.Dot(offset, m_Anchor[2]);
			vector heading = pose[2] - m_Anchor[1] * vector.Dot(pose[2], m_Anchor[1]);
			heading.Normalize();
			if (across * across + along * along > 0.0025
				|| vector.Dot(heading, m_Anchor[2]) < 0.9998
				|| !wheels.HasAnyGroundContact())
			{
				DestroyJoint();
				SetParkingBroken(true);
			}
		}
		else if (!m_bParkingBroken && wheels.HasAnyGroundContact() && physics.GetVelocity().LengthSq() < 0.09)
		{
			m_Joint = CreateJoint(GetOwner(), m_Anchor, m_fHold * physics.GetMass() * 9.81 * timeSlice);
		}
	}

	protected void UpdateReleasedBrakes(VehicleWheeledSimulation wheels)
	{
		if (m_bAppliedBrake)
			wheels.SetBreak(0, false);
	}

	protected void SetParkingBroken(bool broken)
	{
		if (m_bParkingBroken == broken)
			return;
		m_bParkingBroken = broken;
		if (Replication.IsServer())
			Replication.BumpMe();
		else
			Rpc(RpcAsk_SetParkingBroken, broken);
	}

	// Vehicle physics belongs to its pilot. Keep the break latch when that
	// ownership moves to another pilot or back to the server.
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_SetParkingBroken(bool broken)
	{
		if (m_eMode != MP_EVehicleSpawnMode.PARKED_AIRPLANE)
			return;
		SetParkingBroken(broken);
	}

	// Anchors a vehicle to the world where it is. MP_VehicleHold pins held vehicles with it.
	static Physics6DOFJoint CreateJoint(IEntity vehicle, out vector anchor[4], float breakImpulse)
	{
		vehicle.GetPhysics().GetDirectWorldTransform(anchor);
		vector frame[4];
		Math3D.MatrixIdentity4(frame);
		Physics6DOFJoint joint = PhysicsJoint.Create6DOF(vehicle, null, frame, anchor, false, breakImpulse);
		if (!joint)
			return null;
		// Leave suspension and pitch/roll free, as on the CBM flight deck.
		joint.SetLinearLimits("0.000001 1 0.000001", "0.000001 -1 0.000001");
		joint.SetAngularLimits("1 0.000001 1", "-1 0.000001 -1");
		return joint;
	}

	protected void EndPreparation()
	{
		if (m_bWasPreparing && IsAirborneSpawn())
		{
			Physics physics = GetOwner().GetPhysics();
			if (physics && physics.GetSimulationState() == SimulationState.COLLISION)
				physics.ChangeSimulationState(SimulationState.SIMULATION);
		}
		m_bWasPreparing = false;
		DestroyJoint();
	}

	protected void DestroyJoint()
	{
		if (m_Joint)
			m_Joint.Destroy();
		m_Joint = null;
	}

	override void OnDelete(IEntity owner)
	{
		DestroyJoint();
		s_aPlanes.RemoveItem(this);
		super.OnDelete(owner);
	}
}

// Use an always-present script system whose physics phase is not consumed by
// CBM's deck or NobodysSea's vehicle hooks. Its normal gadget update is unchanged.
modded class GadgetsSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehiclePostSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddPoint(WorldSystemPoint.PostSimulatePhysics);
		// Deck carry moves vehicles from this system at the same point.
		outInfo.AddExecuteAfter(FuelConsumptionSystem, WorldSystemPoint.PostSimulatePhysics);
		outInfo.AddPoint(WorldSystemPoint.AfterPhysics);
		outInfo.AddPoint(WorldSystemPoint.PostFrame);
	}

	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
		{
			MP_AirplaneSpawnComponent.BeforePhysics(GetWorld(), args.GetTimeSliceSeconds());
			MP_VehicleHold.BeforePhysics(GetWorld());
			MP_VehicleNavigationComponent.BeforePhysics(GetWorld(), args.GetTimeSliceSeconds());
			return;
		}
		if (args.GetPoint() == WorldSystemPoint.PostSimulatePhysics)
		{
			MP_DrivenVehicleView.AfterStep(args.GetTimeSliceSeconds());
			return;
		}
		if (args.GetPoint() == WorldSystemPoint.AfterPhysics)
		{
			MP_DrivenVehicleView.AfterPhysics();
			return;
		}
		if (args.GetPoint() == WorldSystemPoint.PostFrame)
		{
			MP_DrivenVehicleView.AfterFrame(args.GetTimeSliceSeconds());
			return;
		}
		super.OnUpdatePoint(args);
	}
}
