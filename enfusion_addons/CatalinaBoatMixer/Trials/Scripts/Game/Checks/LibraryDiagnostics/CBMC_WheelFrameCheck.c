//! Diagnostic only: -cbmCheck wheel-frame. Does the native wheel solver read the body's live
//! velocity? A handbraked M151 is set down on the runway, given the trial speed along it and
//! watched. Unshifted it skids to rest within a second. Shifted, the trial speed is subtracted
//! from its velocity before the vehicle simulation systems run and added back after them, so the
//! solver sees a car at rest on a deck that moves with it. If the premise holds the car coasts,
//! its tyres report no slip, and its free wheels report no spin while the body moves.
//!
//! -cbmcWheelFrameHook names where the shift is written: system, around VehicleSimulationSystem
//! and VehiclePostSimulationSystem at the physics point, which needs the Trials world-systems
//! configuration; or entity, subtracted after each step in EOnPostSimulate and restored in
//! EOnSimulate, which needs no configuration but leaves the native post-simulation reading the
//! true velocity.
class CBMC_WheelFrameCheck : CBMC_Check
{
	static const float SETTLE_SECONDS = 3;
	static const float CONTROL_SECONDS = 3;
	static const float SHIFT_BRAKE_SECONDS = 5;
	static const float SHIFT_ROLL_SECONDS = 4;
	static const float SHIFT_DRIVE_SECONDS = 4;
	static const float RELEASE_SECONDS = 3;
	static const float DROP_HEIGHT = 0.5;
	static const float SKID_SECONDS = 1.5;

	protected static CBMC_WheelFrameCheck s_Active;

	protected vector m_vStart;
	protected float m_fHeading;
	protected float m_fSpeed;
	protected string m_sHook;

	protected Vehicle m_Vehicle;
	protected VehicleWheeledSimulation m_Car;
	protected CarControllerComponent m_Controller;
	protected ref FileHandle m_Data;

	protected vector m_vForward;
	protected vector m_vShift;
	protected bool m_bShiftWanted;
	protected bool m_bShiftApplied;
	protected bool m_bHandbrake = true;
	protected float m_fThrottle;
	protected int m_iShiftApplications;
	protected int m_iShiftRestores;
	protected int m_iSteps;
	protected int m_iBeforeSystemCalls;
	protected int m_iAfterSystemCalls;

	protected string m_sPhase = "settle";
	protected float m_fPhaseStart;
	protected float m_fPhaseEnd = SETTLE_SECONDS;
	protected int m_iPhaseSamples;
	protected float m_fPhaseSpeedSum;
	protected float m_fPhaseRpmSum;
	protected float m_fPhaseSlipSum;
	protected float m_fPhaseForceSum;
	protected float m_fPhaseSeenSpeedSum;
	protected int m_iPhaseContactSamples;
	protected float m_fPhaseStartSpeed;
	protected float m_fPhaseSkidSpeed = -1;
	protected bool m_bEngineStarted;

	//------------------------------------------------------------------------------------------------
	static bool IsSelected()
	{
		string name;
		return System.GetCLIParam("cbmCheck", name) && name == "wheel-frame";
	}

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		string text;
		if (!RequireArgument("cbmcWheelFrameStart", text))
			return false;

		vector start = ParseVector(text);
		m_vStart = Vector(start[0], 0, start[1]);
		if (!RequireArgument("cbmcWheelFrameHeading", text))
			return false;

		m_fHeading = text.ToFloat();
		if (!RequireArgument("cbmcWheelFrameSpeed", text))
			return false;

		m_fSpeed = text.ToFloat();
		m_sHook = "system";
		System.GetCLIParam("cbmcWheelFrameHook", m_sHook);
		if (m_sHook != "system" && m_sHook != "entity")
		{
			Fail("invalid_hook value=" + m_sHook);
			return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The car never touches the sea, so the sea need not fall flat first.
	override protected float GetCalmSeconds()
	{
		return FLOAT_WINDOW_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		World world = GetGame().GetWorld();
		if (m_sHook == "system")
		{
			if (!world || !world.FindSystem(VehicleSimulationSystem) || !world.FindSystem(VehiclePostSimulationSystem))
			{
				Fail("native_vehicle_system_missing");
				return;
			}

			if (!world.FindSystem(CBMC_WheelFrameBeforeVehicle) || !world.FindSystem(CBMC_WheelFrameAfterVehicle))
			{
				Fail("shift_systems_missing: pass -worldSystemsConfig with the Trials systems configuration");
				return;
			}
		}

		vector rotation[3];
		Math3D.AnglesToMatrix(Vector(m_fHeading, 0, 0), rotation);
		m_vForward = rotation[2];
		m_vShift = m_vForward * m_fSpeed;

		ResourceName prefab = "{F649585ABB3706C4}Prefabs/Vehicles/Wheeled/M151A2/M151A2.et";
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[0] = rotation[0];
		params.Transform[1] = rotation[1];
		params.Transform[2] = rotation[2];
		float ground = m_World.GetSurfaceY(m_vStart[0], m_vStart[2]);
		params.Transform[3] = Vector(m_vStart[0], ground + 2, m_vStart[2]);
		m_Vehicle = Vehicle.Cast(GetGame().SpawnEntityPrefab(Resource.Load(prefab), m_World, params));
		if (!m_Vehicle || !m_Vehicle.GetPhysics())
		{
			Fail("vehicle_spawn");
			return;
		}

		m_Vehicle.SetName("CBMC_WheelFrameCar");
		m_Car = VehicleWheeledSimulation.Cast(m_Vehicle.FindComponent(VehicleWheeledSimulation));
		m_Controller = CarControllerComponent.Cast(m_Vehicle.GetVehicleController());
		if (!m_Car || !m_Controller)
		{
			Fail("no_wheeled_simulation");
			return;
		}

		// Set the car down with its lowest point DROP_HEIGHT above the terrain, as the runway check
		// sets the boat down, clear of a paved runway's road mesh.
		vector mins, maxs;
		m_Vehicle.GetBounds(mins, maxs);
		vector target[4];
		m_Vehicle.GetTransform(target);
		target[3] = Vector(m_vStart[0], ground - mins[1] + DROP_HEIGHT, m_vStart[2]);
		Physics physics = m_Vehicle.GetPhysics();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		m_Vehicle.SetTransform(target);
		physics.SetActive(ActiveState.ALWAYS_ACTIVE);
		m_Controller.SetPersistentHandBrake(true);

		m_Data = FileIO.OpenFile("$profile:wheel-frame.csv", FileMode.WRITE);
		if (!m_Data)
		{
			Fail("measurement_file");
			return;
		}

		m_Data.WriteLine("step,t,phase,hook,shift_wanted,speed,seen_speed,forward_speed,wheel0_rpm,wheel1_rpm,wheel2_rpm,wheel3_rpm,slip0,slip1,slip2,slip3,lateral0,contacts,force_forward,force_y,engine_on,engine_rpm,throttle,gear,handbrake,x,y,z");
		// The car's own step events carry the sampling and the entity hook; an entity without a
		// physics body receives no SIMULATE events.
		m_Vehicle.SetEventMask(EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
		s_Active = this;
		Log(string.Format("event=wheel_frame_setup hook=%1 start=%2 heading=%3 speed=%4 ground=%5 origin=%6 wheels=%7 mass=%8 radius=%9", m_sHook, m_vStart, m_fHeading, m_fSpeed, ground, target[3], m_Car.WheelCount(), physics.GetMass(), m_Car.WheelGetRadius(0)));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (!m_Vehicle || !m_Vehicle.GetPhysics())
		{
			Fail("vehicle_missing");
			return;
		}

		Physics physics = m_Vehicle.GetPhysics();
		if (TrueVelocity().Length() > 60 || vector.DistanceXZ(m_Vehicle.GetOrigin(), m_vStart) > 600)
		{
			Case("stable", false, string.Format("reason=runaway phase=%1 speed=%2 origin=%3", m_sPhase, TrueVelocity().Length(), m_Vehicle.GetOrigin()));
			Finish();
			return;
		}

		float sincePhase = t - m_fPhaseStart;
		if (m_fPhaseSkidSpeed < 0 && sincePhase >= SKID_SECONDS)
			m_fPhaseSkidSpeed = TrueVelocity().Length();

		if (t >= m_fPhaseEnd)
		{
			ClosePhase(t);
			if (m_bFinished)
				return;
		}

		m_Controller.SetPersistentHandBrake(m_bHandbrake);
		if (m_bHandbrake)
			m_Car.SetBreak(1, true);
		else
			m_Car.SetBreak(0, false);

		if (m_fThrottle > 0)
		{
			if (!m_Car.EngineIsOn())
				m_Car.EngineStart();

			m_Car.SetClutch(1);
			if (m_Car.GetGear() != 1)
				m_Car.SetGear(1);

			m_Car.SetThrottle(m_fThrottle);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Judges the phase that ends and starts the next one.
	protected void ClosePhase(float t)
	{
		float speed = TrueVelocity().Length();
		float meanSpeed, meanRpm, meanSlip, meanForce, meanSeen;
		if (m_iPhaseSamples > 0)
		{
			meanSpeed = m_fPhaseSpeedSum / m_iPhaseSamples;
			meanRpm = m_fPhaseRpmSum / m_iPhaseSamples;
			meanSlip = m_fPhaseSlipSum / m_iPhaseSamples;
			meanForce = m_fPhaseForceSum / m_iPhaseSamples;
			meanSeen = m_fPhaseSeenSpeedSum / m_iPhaseSamples;
		}

		Log(string.Format("event=wheel_frame_phase phase=%1 hook=%2 t=%3 samples=%4 start_speed=%5 skid_speed=%6 end_speed=%7 mean_speed=%8 mean_seen_speed=%9", m_sPhase, m_sHook, t.ToString(-1, 2), m_iPhaseSamples, m_fPhaseStartSpeed.ToString(-1, 3), m_fPhaseSkidSpeed.ToString(-1, 3), speed.ToString(-1, 3), meanSpeed.ToString(-1, 3), meanSeen.ToString(-1, 3)));
		Log(string.Format("event=wheel_frame_phase_wheels phase=%1 mean_abs_rpm=%2 mean_abs_slip=%3 mean_force_forward=%4 contact_samples=%5 shift_applications=%6 shift_restores=%7 engine_on=%8 travel=%9", m_sPhase, meanRpm.ToString(-1, 2), meanSlip.ToString(-1, 4), meanForce.ToString(-1, 1), m_iPhaseContactSamples, m_iShiftApplications, m_iShiftRestores, m_Car.EngineIsOn(), vector.DistanceXZ(m_Vehicle.GetOrigin(), m_vStart).ToString(-1, 2)));
		string details = string.Format("hook=%1 start_speed=%2 skid_speed=%3 end_speed=%4 mean_speed=%5 mean_abs_rpm=%6 mean_abs_slip=%7 mean_force_forward=%8", m_sHook, m_fPhaseStartSpeed.ToString(-1, 3), m_fPhaseSkidSpeed.ToString(-1, 3), speed.ToString(-1, 3), meanSpeed.ToString(-1, 3), meanRpm.ToString(-1, 2), meanSlip.ToString(-1, 4), meanForce.ToString(-1, 1));
		string next;
		float seconds;
		switch (m_sPhase)
		{
			case "settle":
			{
				Case("settled_on_ground", AllWheelsInContact() && speed < 0.1, details + string.Format(" contacts=%1", ContactCount()));
				next = "control";
				seconds = CONTROL_SECONDS;
				break;
			}
			case "control":
			{
				// A locked tyre takes about 0.15 m/s per step, so the trial speed is gone within a second.
				Case("control_skids_to_rest", m_fPhaseStartSpeed > 0.9 * m_fSpeed && m_fPhaseSkidSpeed >= 0 && m_fPhaseSkidSpeed < 0.2 * m_fSpeed, details);
				next = "shift_brake";
				seconds = SHIFT_BRAKE_SECONDS;
				break;
			}
			case "shift_brake":
			{
				Case("shift_handbrake_coasts", m_fPhaseSkidSpeed > 0.8 * m_fSpeed && speed > 0.7 * m_fSpeed, details);
				Case("shift_solver_sees_rest", m_iPhaseSamples > 30 && meanSlip < 0.1 && meanSeen < 0.5, details);
				next = "shift_roll";
				seconds = SHIFT_ROLL_SECONDS;
				break;
			}
			case "shift_roll":
			{
				// A free wheel rolling at the trial speed turns at speed / (2 pi radius) revolutions a second.
				float rollingRpm = m_fSpeed / (Math.PI2 * m_Car.WheelGetRadius(0)) * 60;
				Case("shift_free_wheels_rest", m_iPhaseSamples > 30 && meanSpeed > 0.5 * m_fSpeed && meanRpm < 0.2 * rollingRpm, details + string.Format(" rolling_rpm=%1", rollingRpm.ToString(-1, 1)));
				next = "shift_drive";
				seconds = SHIFT_DRIVE_SECONDS;
				break;
			}
			case "shift_drive":
			{
				// Informational: a driverless engine may refuse to run. A running engine should
				// accelerate the car from the trial speed as if from rest.
				Log(string.Format("event=wheel_frame_drive engine_started=%1 speed_gain=%2 %3", m_Car.EngineIsOn(), (speed - m_fPhaseStartSpeed).ToString(-1, 3), details));
				next = "release";
				seconds = RELEASE_SECONDS;
				break;
			}
			case "release":
			{
				Case("release_skids_to_rest", m_fPhaseSkidSpeed >= 0 && m_fPhaseSkidSpeed < 0.2 * m_fSpeed, details);
				Case("shift_bookkeeping", m_iShiftApplications == m_iShiftRestores && !m_bShiftApplied, string.Format("applications=%1 restores=%2 applied=%3 before_calls=%4 after_calls=%5 steps=%6", m_iShiftApplications, m_iShiftRestores, m_bShiftApplied, m_iBeforeSystemCalls, m_iAfterSystemCalls, m_iSteps));
				Finish();
				return;
			}
		}

		StartPhase(next, t, seconds);
	}

	//------------------------------------------------------------------------------------------------
	protected void StartPhase(string phase, float t, float seconds)
	{
		m_sPhase = phase;
		m_fPhaseStart = t;
		m_fPhaseEnd = t + seconds;
		m_iPhaseSamples = 0;
		m_fPhaseSpeedSum = 0;
		m_fPhaseRpmSum = 0;
		m_fPhaseSlipSum = 0;
		m_fPhaseForceSum = 0;
		m_fPhaseSeenSpeedSum = 0;
		m_iPhaseContactSamples = 0;
		m_fPhaseSkidSpeed = -1;
		bool shift = phase == "shift_brake" || phase == "shift_roll" || phase == "shift_drive";
		m_bHandbrake = phase != "shift_roll" && phase != "shift_drive";
		m_fThrottle = 0;
		if (phase == "shift_drive")
			m_fThrottle = 0.5;

		if (!shift)
			RestoreShift();

		m_bShiftWanted = shift;
		if (phase == "control" || phase == "shift_brake")
			Inject(m_vShift);

		if (phase == "release")
			m_Car.SetThrottle(0);

		m_fPhaseStartSpeed = TrueVelocity().Length();
		Log(string.Format("event=stage check=wheel-frame stage=%1 t=%2 shift=%3 handbrake=%4 throttle=%5 speed=%6", phase, t.ToString(-1, 2), shift, m_bHandbrake, m_fThrottle, m_fPhaseStartSpeed.ToString(-1, 3)));
	}

	//------------------------------------------------------------------------------------------------
	//! Gives the car a true velocity between steps, keeping the shift's bookkeeping exact.
	protected void Inject(vector velocity)
	{
		RestoreShift();
		Physics physics = m_Vehicle.GetPhysics();
		physics.SetVelocity(velocity);
		physics.SetAngularVelocity(vector.Zero);
		if (m_sHook == "entity" && m_bShiftWanted)
			ApplyShift();
	}

	//------------------------------------------------------------------------------------------------
	//! The car's velocity with the shift undone, whichever side of it the caller stands.
	protected vector TrueVelocity()
	{
		vector velocity = m_Vehicle.GetPhysics().GetVelocity();
		if (m_bShiftApplied)
			velocity += m_vShift;

		return velocity;
	}

	//------------------------------------------------------------------------------------------------
	void ApplyShift()
	{
		if (!m_bShiftWanted || m_bShiftApplied || !m_Vehicle || m_bFinished)
			return;

		Physics physics = m_Vehicle.GetPhysics();
		if (!physics)
			return;

		physics.SetVelocity(physics.GetVelocity() - m_vShift);
		m_bShiftApplied = true;
		m_iShiftApplications++;
	}

	//------------------------------------------------------------------------------------------------
	void RestoreShift()
	{
		if (!m_bShiftApplied || !m_Vehicle)
			return;

		Physics physics = m_Vehicle.GetPhysics();
		if (!physics)
			return;

		physics.SetVelocity(physics.GetVelocity() + m_vShift);
		m_bShiftApplied = false;
		m_iShiftRestores++;
	}

	//------------------------------------------------------------------------------------------------
	//! Before the native vehicle systems at the physics point.
	static void BeforeVehicleSystems(World world)
	{
		if (!s_Active || s_Active.m_bFinished || world != s_Active.m_World)
			return;

		s_Active.m_iBeforeSystemCalls++;
		if (s_Active.m_sHook == "system")
			s_Active.ApplyShift();
	}

	//------------------------------------------------------------------------------------------------
	//! After the native vehicle systems at the physics point, before EntityEvent.SIMULATE.
	static void AfterVehicleSystems(World world)
	{
		if (!s_Active || s_Active.m_bFinished || world != s_Active.m_World)
			return;

		s_Active.m_iAfterSystemCalls++;
		if (s_Active.m_sHook == "system")
			s_Active.RestoreShift();
	}

	//------------------------------------------------------------------------------------------------
	//! The car's EntityEvent.SIMULATE: after the vehicle systems, before the native step. The
	//! forces the solver wrote stand; the velocity is the true one by here in either hook.
	static void VehicleSimulate(IEntity owner, float dt)
	{
		if (!s_Active || s_Active.m_bFinished || owner != s_Active.m_Vehicle || !owner.GetPhysics())
			return;

		if (s_Active.m_sHook == "entity")
			s_Active.RestoreShift();

		s_Active.Sample(dt);
	}

	//------------------------------------------------------------------------------------------------
	//! The car's EntityEvent.POSTSIMULATE: after the native step.
	static void VehiclePostSimulate(IEntity owner, float dt)
	{
		if (!s_Active || s_Active.m_bFinished || owner != s_Active.m_Vehicle)
			return;

		if (s_Active.m_sHook == "entity")
			s_Active.ApplyShift();
	}

	//------------------------------------------------------------------------------------------------
	protected void Sample(float dt)
	{
		Physics physics = m_Vehicle.GetPhysics();
		m_iSteps++;
		vector velocity = TrueVelocity();
		float speed = velocity.Length();
		vector seen = velocity;
		if (m_bShiftWanted)
			seen -= m_vShift;

		float forwardSpeed = vector.Dot(velocity, m_vForward);
		vector force = physics.GetTotalForce();
		float forceForward = vector.Dot(force, m_vForward);
		int wheels = m_Car.WheelCount();
		float rpm[4];
		float slip[4];
		float rpmSum, slipSum;
		for (int wheel = 0; wheel < wheels && wheel < 4; wheel++)
		{
			rpm[wheel] = m_Car.WheelGetRPM(wheel);
			slip[wheel] = m_Car.WheelGetLongitudinalSlip(wheel);
			rpmSum += Math.AbsFloat(rpm[wheel]);
			slipSum += Math.AbsFloat(slip[wheel]);
		}

		int contacts = ContactCount();
		if (wheels > 0)
		{
			rpmSum /= wheels;
			slipSum /= wheels;
		}

		m_iPhaseSamples++;
		m_fPhaseSpeedSum += speed;
		m_fPhaseSeenSpeedSum += seen.Length();
		m_fPhaseRpmSum += rpmSum;
		m_fPhaseSlipSum += slipSum;
		m_fPhaseForceSum += forceForward;
		if (contacts == wheels)
			m_iPhaseContactSamples++;

		if (!m_Data)
			return;

		vector origin = m_Vehicle.GetOrigin();
		string row = string.Format("%1,%2,%3,%4,%5,", m_iSteps, (m_World.GetWorldTime() / 1000 - m_fBegin).ToString(-1, 4), m_sPhase, m_sHook, m_bShiftWanted);
		row += speed.ToString(-1, 5) + "," + seen.Length().ToString(-1, 5) + "," + forwardSpeed.ToString(-1, 5) + ",";
		row += rpm[0].ToString(-1, 3) + "," + rpm[1].ToString(-1, 3) + "," + rpm[2].ToString(-1, 3) + "," + rpm[3].ToString(-1, 3) + ",";
		row += slip[0].ToString(-1, 5) + "," + slip[1].ToString(-1, 5) + "," + slip[2].ToString(-1, 5) + "," + slip[3].ToString(-1, 5) + ",";
		row += m_Car.WheelGetLateralSlip(0).ToString(-1, 5) + "," + contacts.ToString() + "," + forceForward.ToString(-1, 3) + "," + force[1].ToString(-1, 3) + ",";
		row += string.Format("%1,%2,%3,%4,%5,", m_Car.EngineIsOn(), m_Car.EngineGetRPM().ToString(-1, 1), m_Car.GetThrottle().ToString(-1, 3), m_Car.GetGear(), m_Controller.GetHandBrake());
		row += origin[0].ToString(-1, 4) + "," + origin[1].ToString(-1, 4) + "," + origin[2].ToString(-1, 4);
		m_Data.WriteLine(row);
	}

	//------------------------------------------------------------------------------------------------
	protected int ContactCount()
	{
		int contacts;
		for (int wheel = 0; wheel < m_Car.WheelCount(); wheel++)
		{
			if (m_Car.WheelHasContact(wheel))
				contacts++;
		}

		return contacts;
	}

	//------------------------------------------------------------------------------------------------
	protected bool AllWheelsInContact()
	{
		return m_Car.WheelCount() > 0 && ContactCount() == m_Car.WheelCount();
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		RestoreShift();
		s_Active = null;
		if (m_Data)
		{
			m_Data.Close();
			m_Data = null;
		}

		if (m_Vehicle)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Vehicle);

		super.End();
	}
}

//! Shift writers around the native vehicle systems at the physics point. Abstract, so never
//! created, unless this check is selected; the Trials systems configuration lists them.
class CBMC_WheelFrameSystem : GameSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		outInfo.SetAbstract(true).SetUnique(false);
	}

	protected static void Configure(WorldSystemInfo info, bool before)
	{
		if (!CBMC_WheelFrameCheck.IsSelected())
			return;

		info.SetAbstract(false).AddPoint(WorldSystemPoint.SimulatePhysics);
		if (before)
		{
			info.AddExecuteBefore(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
			info.AddExecuteBefore(VehiclePostSimulationSystem, WorldSystemPoint.SimulatePhysics);
		}
		else
		{
			info.AddExecuteAfter(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
			info.AddExecuteAfter(VehiclePostSimulationSystem, WorldSystemPoint.SimulatePhysics);
		}
	}
}

class CBMC_WheelFrameBeforeVehicle : CBMC_WheelFrameSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, true);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		CBMC_WheelFrameCheck.BeforeVehicleSystems(GetWorld());
	}
}

class CBMC_WheelFrameAfterVehicle : CBMC_WheelFrameSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		Configure(outInfo, false);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		CBMC_WheelFrameCheck.AfterVehicleSystems(GetWorld());
	}
}
