modded class C172_FlightModel
{
	// The Workshop body mesh also meets vehicles and the world, so two airplanes in contact tested
	// 31,428 triangles against each other at tens of milliseconds a frame. The wing, tail and hull
	// shapes still do; the mesh keeps meeting characters, cameras and loose props.
	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		Physics physics = owner.GetPhysics();
		int mesh = -1;
		if (physics)
			mesh = physics.GetGeom("UTM_VC_body");
		if (mesh >= 0)
			physics.SetGeomInteractionLayer(mesh, physics.GetGeomInteractionLayer(mesh) & ~EPhysicsLayerDefs.VehicleSimple);
		else if (!SCR_Global.IsEditMode())
			PrintFormat("Armed Cessna: %1 has no body mesh UTM_VC_body, so airplanes in contact may test mesh against mesh", owner, level: LogLevel.ERROR);
	}
}

class ACS_CessnaFlightModelClass : C172_FlightModelClass {}

class ACS_CessnaWingSection : PFC_AeroSurface
{
	float m_fLiftEffectiveness;
	protected float m_fLiftDeflection;

	override void SetFlapAngle(float deg)
	{
		super.SetFlapAngle(deg);
		m_fLiftDeflection = GetFlapAngle() * Math.DEG2RAD * m_fLiftEffectiveness;
	}

	protected override float CalculateLiftCoefficient(float aoaRad)
	{
		// The trailing-edge control cambers the whole section until the airflow separates.
		float flap = GetFlapAngle() * Math.DEG2RAD;
		float attack = aoaRad - flap * m_Config.m_fFlapFraction;
		float beyondStall = Math.Max(attack - m_Config.m_fStallAngleHigh * Math.DEG2RAD, m_Config.m_fStallAngleLow * Math.DEG2RAD - attack);
		float attached = 1 - Math.Clamp(beyondStall / STALL_BLEND_RAD, 0, 1);
		return super.CalculateLiftCoefficient(attack) + m_Config.m_fLiftSlope * m_fLiftDeflection * attached;
	}

	protected override float CalculateDragCoefficient(float aoaRad, float cl)
	{
		return DeflectedWingDrag(aoaRad, cl, Math.Sin(GetFlapAngle() * Math.DEG2RAD));
	}

	protected float DeflectedWingDrag(float aoaRad, float cl, float flapSine)
	{
		// Pressure drag acts over the deflected part of the section.
		return super.CalculateDragCoefficient(aoaRad, cl) + m_Config.m_fFlapFraction * flapSine * flapSine;
	}
}

class ACS_CessnaAileron : ACS_CessnaWingSection
{
	ACS_CessnaFlightModel m_FlapDrive;

	override void SetFlapAngle(float deg)
	{
		// Positive adds camber. The 172S linkage travels 15 degrees down for 20 up.
		if (deg > 0)
			deg *= 0.75;
		// The flap linkage lowers both ailerons. Full landing droop is estimated at 13 degrees.
		float droop = m_FlapDrive.GetCurrentFlapAngle() * (13.0 / 40.0);
		super.SetFlapAngle(deg + droop);
		m_fLiftDeflection = (0.39 * deg + m_Config.m_fFlapFraction * droop) * Math.DEG2RAD * m_fACSEfficiency;
	}

	protected override float CalculateDragCoefficient(float aoaRad, float cl)
	{
		// Pressure on the hinged part of the loaded wing also acts along the chord.
		float flapSine = Math.Sin(GetFlapAngle() * Math.DEG2RAD);
		float hingeDrag = m_Config.m_fFlapFraction * cl * flapSine;
		return Math.Max(m_Config.m_fSkinFriction, DeflectedWingDrag(aoaRad, cl, flapSine) + hingeDrag);
	}
}

class ACS_CessnaFlightModel : C172_FlightModel
{
	static const float CONTINUOUS_POWER = 235.0 / 250.0;

	[Attribute("153", UIWidgets.EditBox, "Power delivered to the propeller disk at the Franklin's 250 hp takeoff rating (kW).", params: "1 250 1")]
	protected float m_fPropulsivePowerKW;

	[Attribute("2", UIWidgets.EditBox, "Seconds to lower the flaps fully. Retraction uses the Flight Core travel time.")]
	protected float m_fFlapExtensionSeconds;

	protected vector m_vSpin;
	protected vector m_vCentreOfMass;
	protected float m_fPropellerAxialSpeed;
	protected float m_fPowerAtGovernedRPM;
	protected EffectManagerSystem m_WheelSolver;
	protected VehicleWheeledSimulation m_Wheels;
	protected int m_iMainWheel = -1;
	protected float m_fStepSeconds, m_fPendingWheelImpulse;
	protected bool m_bSampledSpin;
	protected int m_iTachometer = -1;
	protected int m_iIndicatedSpeed = -1;
	protected int m_iAltimeter = -1;
	protected int m_iVerticalSpeed = -1;

	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
		if (world)
			m_WheelSolver = EffectManagerSystem.Cast(world.FindSystem(EffectManagerSystem));
		m_Wheels = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		if (m_Wheels)
			m_iMainWheel = m_Wheels.WheelGetIndex("Wheel_L02");
		if (m_SignalsMgr && !System.IsConsoleApp())
		{
			m_iTachometer = m_SignalsMgr.AddOrFindSignal("ACS_PropellerRPM");
			m_iIndicatedSpeed = m_SignalsMgr.AddOrFindSignal("ACS_IndicatedAirspeed");
			m_iAltimeter = m_SignalsMgr.AddOrFindSignal("ACS_Altitude");
			m_iVerticalSpeed = m_SignalsMgr.AddOrFindSignal("ACS_ClimbRate");
		}
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		// The native wheeled engine also writes EngineRPM. Drive the cockpit from the flight core's signals.
		if (m_iTachometer >= 0 && !m_aSigEngineRPMs.IsEmpty())
			m_SignalsMgr.SetSignalValue(m_iTachometer, m_SignalsMgr.GetSignalValue(m_aSigEngineRPMs[0]) * m_fMaxRPM);
		Physics physics = owner.GetPhysics();
		if (m_iIndicatedSpeed < 0 || !physics)
			return;
		// Like the attitude instruments (ACS_CessnaDashboardSignals), the air data gauges read the aircraft's
		// motion rather than Flight Core's replicated signals. Flight Core refreshes the wind only where it simulates.
		if (m_RplComponent && !m_RplComponent.IsOwner() && !Replication.IsServer())
			RefreshWind(owner, timeSlice);
		vector velocity = physics.GetVelocity();
		float altitude = owner.GetOrigin()[1];
		m_SignalsMgr.SetSignalValue(m_iAltimeter, altitude);
		m_SignalsMgr.SetSignalValue(m_iVerticalSpeed, velocity[1]);
		m_SignalsMgr.SetSignalValue(m_iIndicatedSpeed, (velocity - m_vWindWS).Length() * 3.6 * Math.Sqrt(GetAirDensity(altitude) / 1.225));
	}

	protected override void SpawnSurfaceFromDef(PFC_AeroSurfaceDef def, bool mirrored)
	{
		super.SpawnSurfaceFromDef(def, mirrored);
		int index = m_aSurfaces.Count() - 1;
		PFC_AeroSurface surface = m_aSurfaces[index];
		if (def.m_iControlAxis == PFC_ControlAxis.FLAPS)
		{
			ACS_CessnaWingSection flap = new ACS_CessnaWingSection(surface.GetConfig(), surface.GetLocalPosition(), surface.GetLocalNormal(), surface.GetLocalForward());
			// Thin-airfoil flap effectiveness from the hinge position, for the attached, slotted landing flap.
			float hinge = Math.Acos(Math.Clamp(2 * def.m_fFlapFraction - 1, -1, 1));
			flap.m_fLiftEffectiveness = 1 - (hinge - Math.Sin(hinge)) / Math.PI;
			m_aSurfaces[index] = flap;
		}
		else if (def.m_iControlAxis == PFC_ControlAxis.AILERON)
		{
			ACS_CessnaAileron aileron = new ACS_CessnaAileron(surface.GetConfig(), surface.GetLocalPosition(), surface.GetLocalNormal(), surface.GetLocalForward());
			aileron.m_FlapDrive = this;
			m_aSurfaces[index] = aileron;
		}
	}

	protected override void UpdateProxyControlVisuals(float timeSlice)
	{
		super.UpdateProxyControlVisuals(timeSlice);
		// Flight Core skips the rendering host when a remote pilot owns the aircraft.
		if (!Replication.IsServer() || System.IsConsoleApp() || !m_SignalsMgr || !m_NwkMovement || !m_RplComponent || m_RplComponent.IsOwner())
			return;
		vector controls, configuration;
		if (!m_NwkMovement.GetProxyControlState(controls, configuration))
			return;
		vector travel = controls * m_fMaxControlDeflectionDeg;
		m_SignalsMgr.SetSignalValue(m_iSigElevator, -travel[0]);
		m_SignalsMgr.SetSignalValue(m_iSigAileron, travel[1]);
		m_SignalsMgr.SetSignalValue(m_iSigRudder, -travel[2]);
		m_SignalsMgr.SetSignalValue(m_iSigFlap, configuration[0]);
	}

	protected override bool GetSurfaceDeflection(int axis, float pitch, float roll, float yaw, float maxDef, out float deflection)
	{
		if (axis == PFC_ControlAxis.AILERON)
			maxDef *= 20.0 / 30.0;
		else if (axis == PFC_ControlAxis.RUDDER)
			maxDef *= 16.167 / 30.0; // Rudder travel projected onto the horizontal plane.
		return super.GetSurfaceDeflection(axis, pitch, roll, yaw, maxDef, deflection);
	}

	protected override float GetFlapTargetAngle()
	{
		if (m_C172Flaps && m_C172Flaps.GetFlapTarget() != 0)
			return m_fFlapDeflectionDeg;
		return 0;
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		m_fStepSeconds = timeSlice;
		m_bSampledSpin = false;
		float retractSeconds = m_fFlapDeployDurationSeconds;
		if (GetFlapTargetAngle() > 0)
			m_fFlapDeployDurationSeconds = m_fFlapExtensionSeconds;
		super.EOnSimulate(owner, timeSlice);
		m_fFlapDeployDurationSeconds = retractSeconds;
		if (m_bSampledSpin)
		{
			// Flight Core applied these forces at the interpolated entity pose. Shift
			// their moments to the same points on the rigid body for this physics step.
			Physics body = owner.GetPhysics();
			vector pose[4];
			body.GetDirectWorldTransform(pose);
			vector torque;
			foreach (int i, vector force : m_aDebugForces)
			{
				vector arm = m_aSurfaces[i].GetLocalPosition() - m_vCentreOfMass;
				vector point = arm.Multiply4(pose);
				torque += (point - m_aDebugPositions[i]) * force;
			}
			body.ApplyTorque(torque);
		}
	}

	protected override vector GetSurfaceAirVelocityLS(IEntity owner, Physics physics, vector surfLocalPos, vector velocityLS)
	{
		// Sample before the first surface impulse, after the core updates fuel mass and limits spin.
		if (!m_bSampledSpin)
		{
			m_vSpin = owner.VectorToLocal(physics.GetAngularVelocity());
			m_vCentreOfMass = physics.GetCenterOfMass();
			m_fPropellerAxialSpeed = Math.Max(0, velocityLS[2]);
			m_bSampledSpin = true;
		}
		return velocityLS + m_vSpin * (surfLocalPos - m_vCentreOfMass);
	}

	protected override void UpdateEngineSpool(float throttle, float timeSlice, bool destroyed)
	{
		// The top of the single lever adds manifold pressure while the governor holds 2,800 RPM at both ratings.
		m_fPowerAtGovernedRPM = Math.Max(CONTINUOUS_POWER, throttle);
		super.UpdateEngineSpool(throttle / m_fPowerAtGovernedRPM, timeSlice, destroyed);
	}

	protected float GetTurboPowerLimit(float airDensity)
	{
		// FAA E18EA gives critical pressure altitudes of 12,500 ft at takeoff and 15,000 ft at maximum continuous power.
		float takeoffDensity = GetAirDensity(3810);
		if (airDensity >= takeoffDensity)
			return 1;
		float continuousDensity = GetAirDensity(4572);
		if (airDensity > continuousDensity)
			return Math.Lerp(CONTINUOUS_POWER, 1, (airDensity - continuousDensity) / (takeoffDensity - continuousDensity));
		return Math.Max(0, CONTINUOUS_POWER * (1.1324 * airDensity / continuousDensity - 0.1324));
	}

	protected override float ComputeThrustMagnitude(float speed, float airDensity, bool destroyed)
	{
		if (m_C172Engine && !m_C172Engine.IsEngineOn())
			return 0;
		float demand = super.ComputeThrustMagnitude(speed, airDensity, destroyed);
		if (demand <= 0 || m_fMaxThrustPerEngine <= 0 || m_fPropulsivePowerKW <= 0 || airDensity <= 0)
			return 0;
		float power = m_fPowerAtGovernedRPM * demand / (m_iNumEngines * m_fMaxThrustPerEngine);
		float turboLimit = GetTurboPowerLimit(airDensity);
		if (turboLimit < 1)
			power = Math.Min(power, GetThrustHealthMultiplier() * turboLimit);
		if (power <= 0)
			return 0;
		float watts = m_fPropulsivePowerKW * 1000 * power;
		float staticThrust = m_fMaxThrustPerEngine * Math.Pow(power * power * airDensity / 1.225, 1.0 / 3.0);
		// Actuator-disk momentum balance: T/staticThrust solves x^3 + advance*x = 1.
		if (m_bSampledSpin)
			speed = m_fPropellerAxialSpeed;
		float advance = speed * staticThrust / watts;
		float fraction = 1 / Math.Max(1, advance);
		for (int i = 0; i < 3; i++)
		{
			float squared = fraction * fraction;
			fraction -= (fraction * (squared + advance) - 1) / (3 * squared + advance);
		}
		float thrust = m_iNumEngines * staticThrust * fraction;
		// A propeller impulse after the wheel solve moves even a locked tyre by one physics step.
		if (m_WheelSolver && m_iMainWheel >= 0 && (m_Wheels.GetBrake() > 0.5 || m_Wheels.IsHandbrakeOn()) && m_Wheels.WheelHasContact(m_iMainWheel))
		{
			if (m_fPendingWheelImpulse == 0)
				m_WheelSolver.ACS_QueuePropeller(this);
			m_fPendingWheelImpulse += thrust * m_fStepSeconds;
			return 0;
		}
		// Apply thrust once at the body's center of mass. Flight Core uses the interpolated center.
		IEntity plane = GetOwner();
		plane.GetPhysics().ApplyImpulse(plane.VectorToParent(Vector(0, 0, thrust * m_fStepSeconds)));
		return 0;
	}

	void ApplyQueuedPropellerImpulse()
	{
		float impulse = m_fPendingWheelImpulse;
		m_fPendingWheelImpulse = 0;
		if (m_RplComponent && !m_RplComponent.IsOwner() && (m_bServerLiteSim || !Replication.IsServer()))
			return;
		IEntity plane = GetOwner();
		if (!plane)
			return;
		Physics body = plane.GetPhysics();
		if (body && body.IsDynamic())
			body.ApplyImpulse(plane.VectorToParent(Vector(0, 0, impulse)));
	}
}

// Taking control of an already seated pilot does not fire the compartment entry event.
modded class PFC_FreeLookController
{
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bLocalSeated && PFC_PilotUtil.IsLocalActivePilot(owner))
		{
			m_bLocalSeated = true;
			m_bApplied = false;
		}
		super.EOnFrame(owner, timeSlice);
	}
}

// Override the car's automatic standstill brake before the wheel solver. The vanilla
// effect manager runs on Frame only and would update all effects again on a physics tick.
modded class EffectManagerSystem
{
	protected ref array<ACS_CessnaFlightModel> m_aACSBrakedAircraft = {};

	void ACS_QueuePropeller(ACS_CessnaFlightModel plane)
	{
		m_aACSBrakedAircraft.Insert(plane);
	}

	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehiclePostSimulationSystem, WorldSystemPoint.SimulatePhysics);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
		{
			if (!System.IsConsoleApp())
				ACS_ApplyPilotBrakes();
			foreach (ACS_CessnaFlightModel plane : m_aACSBrakedAircraft)
				if (plane)
					plane.ApplyQueuedPropellerImpulse();
			m_aACSBrakedAircraft.Clear();
			return;
		}
		super.OnUpdatePoint(args);
	}

	protected void ACS_ApplyPilotBrakes()
	{
		ChimeraCharacter pilot = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!pilot || pilot.GetWorld() != GetWorld())
			return;
		CompartmentAccessComponent access = pilot.GetCompartmentAccessComponent();
		if (!access)
			return;
		BaseCompartmentSlot seat = access.GetCompartment();
		if (!seat || !seat.IsPiloting())
			return;
		IEntity plane = seat.GetOwner().GetRootParent();
		if (!plane || !plane.FindComponent(ACS_CessnaFlightModel))
			return;
		RplComponent replication = RplComponent.Cast(plane.FindComponent(RplComponent));
		CarControllerComponent controller = CarControllerComponent.Cast(plane.FindComponent(CarControllerComponent));
		if ((replication && !replication.IsOwner()) || !controller)
			return;
		VehicleWheeledSimulation wheels = controller.GetSimulation();
		if (!wheels)
			return;
		float pressure = GetGame().GetInputManager().GetActionValue("PFC_WheelBrake");
		// The car's momentary handbrake shares Space with the aircraft wheel brake.
		if (pressure <= 0 && controller.GetHandBrake())
			pressure = 1;
		ACS_SetWheelBrakes(wheels, pressure, controller.GetPersistentHandBrake());
	}

	static void ACS_SetWheelBrakes(VehicleWheeledSimulation wheels, float pressure, bool parking)
	{
		if (parking)
			pressure = 1;
		if (pressure > 0)
		{
			// The unbraked nose wheel measures speed relative to the runway or a moving deck.
			float rolling = 1;
			int nose = wheels.WheelGetIndex("Wheel_L01");
			if (nose >= 0 && wheels.WheelHasContact(nose))
				rolling = Math.Clamp(Math.AbsFloat(wheels.WheelGetAngularSpeed(nose)) * wheels.WheelGetRadiusState(nose) / 2, 0, 1);
			pressure *= Math.Lerp(1, 0.25, rolling);
		}
		wheels.SetBreak(Math.Clamp(pressure, 0, 1), parking);
	}
}
