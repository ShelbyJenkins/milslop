[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Rechargeable engine boost with optional wheel thrust, pitch and slide damping.")]
class LBR_BoostComponentClass : ScriptComponentClass {}

class LBR_BoostInput
{
	IEntity Driver;
	bool Held;
	int Direction;
	EVehicleDrivingAssistanceMode Assistance;
	vector Position;
	float Deadline;
	float Supply;
	bool Charge;
}

class LBR_BoostComponent : ScriptComponent
{
	[Attribute("3", UIWidgets.EditBox, "Seconds of extra engine torque, wheel push and pitch available at full charge.", "0.1 60 0.1")]
	protected float m_fCapacity;

	[Attribute("10", UIWidgets.EditBox, "Seconds to refill an empty boost bar.", "1 600 1")]
	protected float m_fRechargeTime;

	[Attribute("0", UIWidgets.EditBox, "Strength of wheel push and pitch in forward gear.\n[m/s2]", "0 50 0.1")]
	protected float m_fAcceleration;

	[Attribute("0", UIWidgets.EditBox, "Strength of wheel push and pitch in reverse gear.\n[m/s2]", "0 50 0.1")]
	protected float m_fReverseAcceleration;

	[Attribute("1.5", UIWidgets.EditBox, "Multiplies peak engine torque and power.", "1 30 0.05")]
	protected float m_fEngineTorqueMultiplier;

	[Attribute("", UIWidgets.Auto, "Simulation wheel names used for direction checks, push and slide damping. Empty checks direction at every wheel and disables push and slide damping.")]
	protected ref array<string> m_aBoostWheels;

	[Attribute("1", UIWidgets.CheckBox, "Require contact at each boost wheel. Clear to allow airborne thrust. Boost pitch requires at least one grounded wheel.")]
	protected bool m_bRequireWheelContact;

	[Attribute("0", UIWidgets.CheckBox, "Apply boost thrust and pitch along the vehicle axes when the boost wheels are off the ground or the vehicle is on its side. Overrides Require Wheel Contact in those cases.")]
	protected bool m_bAirborneBoostAndTwist;

	[Attribute(uiwidget: UIWidgets.CurveDialog, desc: "Engine boost and wheel push. X is active boost time and Y is the boost fraction. An empty curve applies full strength immediately.", params: "type=Custom, ends=Flat, default=1, paramRange=0 3 fixed, valueRange=0 1 fixed")]
	protected ref CurveFloat m_ForwardBoostCurve;

	[Attribute("1", UIWidgets.EditBox, "Starting time on the boost curves when a new activation has less than full charge. Full charge always starts at zero. Skipped curve time costs no charge. Zero always plays the full curve.\n[s]", "0 3 0.05")]
	protected float m_fPartialChargeStartTime;

	[Attribute(uiwidget: UIWidgets.CurveDialog, desc: "Pitch torque over active boost time. Y scales Forward Pitch. An empty curve applies full strength immediately.", params: "type=Custom, ends=Flat, default=1, paramRange=0 3 fixed, valueRange=0 1 fixed")]
	protected ref CurveFloat m_TwistBoostCurve;

	[Attribute("0", UIWidgets.EditBox, "Positive tips the nose up and negative tips it down. Wheel push tapers from full at 45 degrees to zero at 90.\n[deg]", "-90 90 1")]
	protected float m_fForwardPitch;

	[Attribute(uiwidget: UIWidgets.CurveDialog, desc: "Boost twist removed while steering. X is steering in either direction from straight to full lock and Y is the fraction of twist removed. An empty curve removes none.", params: "type=Custom, ends=OpenFlat, default=0, paramRange=0 1 fixed, valueRange=0 1 fixed")]
	protected ref CurveFloat m_SteeringTwistDampingCurve;

	[Attribute("1", UIWidgets.EditBox, "Throttle removed while boost is held and the tail swings out, per 100 deg/s of drift angle change. Zero disables it.", "0 2 0.05")]
	protected float m_fSlideDampingThrottle;

	[Attribute("0.85", UIWidgets.EditBox, "Fraction of redline for upshifts. Uses forward road speed or engine RPM confirmed by the drivetrain.", "0.5 1 0.01")]
	protected float m_fShiftUpSpeed;

	[Attribute("0", UIWidgets.EditBox, "Fraction of the lower gear's redline road speed for downshifts. Wheelspin uses the road speed lost in the current gear. Zero uses 80% of Shift Up Speed.", "0 1 0.01")]
	protected float m_fShiftDownSpeed;

	[Attribute(desc: "Optional hint shown the first time the player drives a vehicle with a boost hint.")]
	protected ref SCR_HintUIInfo m_BoostHint;

	protected static const float SLIDE_RATE_SMOOTHING = 0.05;
	protected static const float SLIDE_SIGN_ANGLE = 2;
	protected static const float SHIFT_INTERVAL_MS = 500;
	protected static const int MAX_PENDING_INPUTS = 16;

	protected IEntity m_Driver;
	protected SCR_PlayerController m_LocalPlayer;
	protected bool m_bHeld;
	protected int m_iDriveDirection;
	protected int m_iPressShifts;
	protected EVehicleDrivingAssistanceMode m_eAssistance;
	protected bool m_bRunning;
	protected bool m_bEngineBoosted;
	protected float m_fSupply;
	protected float m_fBoostAge;
	protected bool m_bWaitingForRecharge;
	protected bool m_bHeldThroughRecharge;
	protected bool m_bWasOwner;
	protected float m_fSnapshotTime;
	[RplProp()] protected float m_fServerSupply;
	[RplProp()] protected float m_fServerBoostAge;
	[RplProp()] protected bool m_bServerRunning;
	[RplProp()] protected bool m_bServerWaitingForRecharge;
	[RplProp()] protected WorldTimestamp m_SupplyTimestamp;
	[RplProp(onRplName: "OnBoostStateReplicated")] protected int m_iBoostStateRevision;
	protected RplComponent m_RplComponent;
	protected CarControllerComponent m_Controller;
	protected SCR_VehicleDamageManagerComponent m_Damage;
	protected ref array<int> m_aDriveWheels;
	protected ref array<int> m_aWheelRpmSigns;
	protected bool m_bSlideTracked;
	protected float m_fSlideAngle;
	protected float m_fSlideRate;
	protected bool m_bAssistanceSuspended;
	protected ref array<float> m_aGearSpeeds;
	protected int m_iSelectedGear;
	protected float m_fNextShiftTime;
	protected float m_fRpmShiftReadyTime;
	protected float m_fPeakGearSpeedFraction;
	protected float m_fUpshiftSpeedFraction;
	protected EventHandlerManagerComponent m_VehicleEvents;
	protected ref array<ref LBR_BoostInput> m_aInputs = {};
	protected float m_fStepSupply;
	protected vector m_vStepPosition;

	static LBR_BoostComponent FindForDriver(IEntity entity)
	{
		IEntity vehicle = SCR_PlayerController.LBR_GetDrivenVehicle(entity);
		if (!vehicle) return null;
		return LBR_BoostComponent.Cast(vehicle.FindComponent(LBR_BoostComponent));
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		m_fCapacity = Math.Max(0.1, m_fCapacity);
		m_fRechargeTime = Math.Max(1, m_fRechargeTime);
		m_fEngineTorqueMultiplier = Math.Max(1, m_fEngineTorqueMultiplier);
		m_fForwardPitch = Math.Clamp(m_fForwardPitch, -90, 90);
		if (m_fShiftDownSpeed <= 0)
			m_fShiftDownSpeed = 0.8 * m_fShiftUpSpeed;
		m_fShiftDownSpeed = Math.Min(m_fShiftDownSpeed, m_fShiftUpSpeed - 0.01);
		if (!Replication.IsClient()) m_fSupply = m_fCapacity;
		m_RplComponent = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Controller = CarControllerComponent.Cast(owner.FindComponent(CarControllerComponent));
		m_Damage = SCR_VehicleDamageManagerComponent.Cast(owner.FindComponent(SCR_VehicleDamageManagerComponent));
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		if (!m_Controller || !simulation)
		{
			m_Controller = null;
			PrintFormat("LBR Boost requires a car controller and wheeled simulation on %1.", owner, level: LogLevel.ERROR);
			return;
		}
		PublishBoostState();
		if (Replication.IsClient()) return;
		m_VehicleEvents = EventHandlerManagerComponent.Cast(owner.FindComponent(EventHandlerManagerComponent));
		if (m_VehicleEvents) m_VehicleEvents.RegisterScriptHandler("OnCompartmentLeft", this, OnCompartmentLeft, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_VehicleEvents) m_VehicleEvents.RemoveScriptHandler("OnCompartmentLeft", this, OnCompartmentLeft);
		RestoreEngine();
		ReleaseDriverControls();
		super.OnDelete(owner);
	}

	protected void OnCompartmentLeft(IEntity vehicle, BaseCompartmentManagerComponent manager, IEntity occupant, int managerId, int slotId)
	{
		if (!m_aInputs.IsEmpty() && m_aInputs[0].Driver == occupant) m_aInputs.Clear();
		if (m_Driver == occupant) ApplyHeld(occupant, false);
	}

	void SetHeld(IEntity driver, bool held, int driveDirection = 0, EVehicleDrivingAssistanceMode assistance = EVehicleDrivingAssistanceMode.FULL)
	{
		// An immediate input (including a release without a physics body) supersedes pending moves.
		m_aInputs.Clear();
		ApplyHeld(driver, held, driveDirection, assistance);
	}

	// The driver's charge comes with each press, so both machines start the same boost curve.
	void QueueInput(IEntity driver, bool held, int direction, EVehicleDrivingAssistanceMode assistance, float supplyFraction, vector position)
	{
		if (!m_aInputs.IsEmpty() && m_aInputs[0].Driver != driver) m_aInputs.Clear();
		LBR_BoostInput input = new LBR_BoostInput();
		input.Held = held;
		input.Direction = direction;
		input.Assistance = assistance;
		input.Supply = Math.Clamp(supplyFraction, 0, 1) * m_fCapacity;
		if (HasBufferedMoves(GetOwner().GetPhysics()) && m_aInputs.Count() < MAX_PENDING_INPUTS)
			QueueAt(driver, input, position);
		else
		{
			if (held) m_fSupply = input.Supply;
			SetHeld(driver, held, direction, assistance);
		}
	}

	// The driver's run-out and recharge, timed like its presses.
	void QueueCharge(IEntity driver, float supply, vector position)
	{
		if (!m_aInputs.IsEmpty() && m_aInputs[0].Driver != driver) m_aInputs.Clear();
		LBR_BoostInput input = new LBR_BoostInput();
		input.Supply = Math.Clamp(supply, 0, m_fCapacity);
		input.Charge = true;
		if (HasBufferedMoves(GetOwner().GetPhysics()) && m_aInputs.Count() < MAX_PENDING_INPUTS)
			QueueAt(driver, input, position);
		else if (driver == m_Driver)
			ApplyCharge(input);
	}

	protected void QueueAt(IEntity driver, LBR_BoostInput input, vector position)
	{
		input.Driver = driver;
		input.Position = position;
		input.Deadline = GetOwner().GetWorld().GetWorldTime() + 100;
		m_aInputs.Insert(input);
		SetEventMask(GetOwner(), EntityEvent.FRAME | EntityEvent.SIMULATE);
	}

	protected void ApplyInputs(IEntity owner, float timeSlice)
	{
		while (!m_aInputs.IsEmpty())
		{
			LBR_BoostInput input = m_aInputs[0];
			if (WaitForMove(owner, input, timeSlice)) break;
			m_aInputs.RemoveOrdered(0);
			if (input.Charge)
			{
				if (input.Driver == m_Driver) ApplyCharge(input);
			}
			else if (FindForDriver(input.Driver) == this)
			{
				if (input.Held) m_fSupply = input.Supply;
				ApplyHeld(input.Driver, input.Held, input.Direction, input.Assistance);
			}
		}
	}

	protected void ApplyCharge(LBR_BoostInput input)
	{
		m_fSupply = input.Supply;
		m_bWaitingForRecharge = false;
	}

	protected vector GetBodyPosition()
	{
		vector pose[4];
		Physics body = GetOwner().GetPhysics();
		if (body) body.GetWorldTransform(pose);
		return pose[3];
	}

	protected bool HasBufferedMoves(Physics body)
	{
		return m_RplComponent && !m_RplComponent.IsOwner() && body && body.IsDynamic() && body.IsActive();
	}

	protected bool WaitForMove(IEntity owner, LBR_BoostInput input, float timeSlice)
	{
		if (owner.GetWorld().GetWorldTime() >= input.Deadline) return false;
		if (timeSlice <= 0) return true;
		Physics body = owner.GetPhysics();
		if (!HasBufferedMoves(body)) return false;
		return SCR_PlayerController.LBR_IsAheadOfMove(body, input.Position, timeSlice);
	}

	protected void ApplyHeld(IEntity driver, bool held, int driveDirection = 0, EVehicleDrivingAssistanceMode assistance = EVehicleDrivingAssistanceMode.FULL)
	{
		if (!held || driver != m_Driver)
			m_bHeldThroughRecharge = false;
		if (!m_Controller || (!held && driver != m_Driver))
			return;
		int direction = Math.ClampInt(driveDirection, -1, 1);
		if (held != m_bHeld || direction != m_iDriveDirection)
			m_iPressShifts = 0;
		m_iDriveDirection = direction;
		m_eAssistance = assistance;
		if (held == m_bHeld && (!held || driver == m_Driver))
			return;
		m_bHeld = held;
		m_bRunning = false;
		m_bWaitingForRecharge = held && m_fSupply <= 0 && m_iBoostStateRevision > 0;
		m_fBoostAge = 0;
		if (held)
		{
			m_Driver = driver;
			SetEventMask(GetOwner(), EntityEvent.FRAME | EntityEvent.SIMULATE);
		}
		else
		{
			m_Driver = null;
			RestoreEngine();
		}
		PublishBoostState();
	}

	float GetSupplyFraction()
	{
		return m_fSupply / m_fCapacity;
	}

	bool IsDrivenBy(PlayerController player)
	{
		return player && player == m_LocalPlayer;
	}

	bool ShowBoostHint()
	{
		return m_BoostHint && SCR_HintManagerComponent.ShowHint(m_BoostHint);
	}

	protected bool HasBoostRequest()
	{
		return m_bHeld && !m_Controller.ArePilotControlsLocked();
	}

	protected bool HasChargedBoostRequest()
	{
		return m_fSupply > 0 && !m_bWaitingForRecharge && HasBoostRequest();
	}

	protected bool HasBoostDirectionInput()
	{
		return m_eAssistance == EVehicleDrivingAssistanceMode.FULL && m_iDriveDirection != 0 && !m_Controller.GetPersistentHandBrake();
	}

	protected void UpdateLocalControls(float timeSlice)
	{
		if (HasBoostRequest() && (!m_RplComponent || m_RplComponent.IsOwner()))
		{
			VehicleWheeledSimulation simulation = m_Controller.GetSimulation();
			Physics body = GetOwner().GetPhysics();
			if (simulation && simulation.IsValid() && body)
			{
				UpdateDriverControls(simulation, body, timeSlice);
				return;
			}
		}
		ReleaseDriverControls();
	}

	protected void ReleaseDriverControls()
	{
		SetBoostAssistance(false);
		m_bSlideTracked = false;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		// A suspended body can miss physics callbacks, including the input deadline.
		if (!m_aInputs.IsEmpty()) ApplyInputs(owner, 0);
		// Scripted throttle and shift actions are consumed in the vehicle's frame.
		if (m_LocalPlayer && (!m_RplComponent || m_RplComponent.IsOwner()))
			m_LocalPlayer.LBR_UpdateBoostInput(this, timeSlice);
		if (CanSimulateBoost() && (m_bHeld || m_fSupply < m_fCapacity))
			UpdateSupply(owner, timeSlice);
		if (m_LocalPlayer)
			UpdateLocalControls(timeSlice);
		else if (!m_bHeld && m_aInputs.IsEmpty() && (m_fSupply >= m_fCapacity || Replication.IsClient()))
			ClearEventMask(owner, EntityEvent.FRAME);
	}

	protected void UpdateSupply(IEntity owner, float timeSlice)
	{
		if (m_bHeld && FindForDriver(m_Driver) != this)
			SetHeld(m_Driver, false);
		if (!m_bRunning)
			m_fSupply = Math.Min(m_fSupply + timeSlice * m_fCapacity / m_fRechargeTime, m_fCapacity);
		if (m_fSupply >= m_fCapacity)
		{
			SetWaitingForRecharge(false);
			if (!m_bHeld)
			{
				PublishBoostState();
				return;
			}
		}
		if (HasChargedBoostRequest())
		{
			Physics body = owner.GetPhysics();
			if (body && body.IsDynamic() && !body.IsActive()) body.SetActive(ActiveState.ACTIVE);
		}
		m_fSnapshotTime += timeSlice;
		if (m_fSnapshotTime >= 0.1)
		{
			m_fSnapshotTime = 0;
			PublishBoostState();
		}
	}

	void EnterDriver(SCR_PlayerController player)
	{
		if (!m_Controller) return;
		m_LocalPlayer = player;
		SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	void LeaveDriver(IEntity driver)
	{
		m_LocalPlayer = null;
		SetHeld(driver, false);
		m_bWasOwner = false;
		ReleaseDriverControls();
	}

	// A seated client can send controls while the server still owns the vehicle physics.
	void UpdateProxyDriverInput(float timeSlice)
	{
		if (!m_LocalPlayer || CheckDriverOwnership()) return;
		m_LocalPlayer.LBR_UpdateBoostInput(this, timeSlice);
		if (!HasChargedBoostRequest() || m_iDriveDirection != 0) return;
		VehicleWheeledSimulation simulation = m_Controller.GetSimulation();
		if (simulation && simulation.IsValid())
			SupplyThrottle(GetGame().GetInputManager(), GetDriveDirection(simulation) > 0);
	}

	bool CheckDriverOwnership()
	{
		if (!m_RplComponent || m_RplComponent.IsOwner()) return true;
		if (m_bWasOwner)
		{
			m_bWasOwner = false;
			RestoreEngine();
		}
		if (m_bAssistanceSuspended || m_bSlideTracked) ReleaseDriverControls();
		return false;
	}

	protected bool CanSimulateBoost()
	{
		if (!Replication.IsClient()) return true;
		if (!CheckDriverOwnership() || m_iBoostStateRevision == 0) return false;
		if (!m_bWasOwner)
		{
			m_bRunning = m_bHeld && m_bServerRunning;
			OnBoostStateReplicated();
			m_bWasOwner = true;
			m_fBoostAge = m_fServerBoostAge;
			if (m_bRunning) m_fBoostAge += m_fServerSupply - m_fSupply;
		}
		return true;
	}

	protected void PublishBoostState()
	{
		if (Replication.IsClient()) return;
		if (m_iBoostStateRevision > 0 && m_fServerSupply == m_fSupply && m_fServerBoostAge == m_fBoostAge
			&& m_bServerRunning == m_bRunning && m_bServerWaitingForRecharge == m_bWaitingForRecharge) return;
		m_fServerSupply = m_fSupply;
		m_fServerBoostAge = m_fBoostAge;
		m_bServerRunning = m_bRunning;
		m_bServerWaitingForRecharge = m_bWaitingForRecharge;
		ChimeraWorld world = GetOwner().GetWorld();
		m_SupplyTimestamp = world.GetServerTimestamp();
		m_iBoostStateRevision++;
		Replication.BumpMe();
	}

	protected void SetWaitingForRecharge(bool waiting)
	{
		if (waiting == m_bWaitingForRecharge || !m_bHeld) return;
		// While the driver's client simulates the car, only its recharge restarts boost here.
		if (!waiting && m_RplComponent && !m_RplComponent.IsOwner()) return;
		m_bWaitingForRecharge = waiting;
		if (!m_LocalPlayer || !m_bWasOwner) return;
		// The step that runs out starts from its remaining charge, so the server spends it on the same step.
		if (waiting)
			m_LocalPlayer.LBR_SendCharge(this, m_fStepSupply, m_vStepPosition);
		else
			m_LocalPlayer.LBR_SendCharge(this, m_fSupply, GetBodyPosition());
	}

	// The driver's client keeps its own charge while it simulates the car.
	protected void OnBoostStateReplicated()
	{
		if (!Replication.IsClient() || m_iBoostStateRevision == 0 || m_bWasOwner) return;
		// Local charge can fill before the first running snapshot, which has already spent charge.
		if (m_bHeldThroughRecharge && m_bServerRunning && m_fBoostAge == 0)
			m_fBoostAge = m_fServerBoostAge;
		if (m_bServerRunning || m_bServerWaitingForRecharge)
			m_bHeldThroughRecharge = m_bHeld && m_bServerWaitingForRecharge;
		ChimeraWorld world = GetOwner().GetWorld();
		float elapsed = Math.Max(0, world.GetServerTimestamp().DiffSeconds(m_SupplyTimestamp));
		float rate = m_fCapacity / m_fRechargeTime;
		if (m_bServerRunning) rate = -1;
		m_fSupply = Math.Clamp(m_fServerSupply + rate * elapsed, 0, m_fCapacity);
		m_bWaitingForRecharge = m_bHeld && (m_bServerWaitingForRecharge || m_fSupply <= 0);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (!m_aInputs.IsEmpty()) ApplyInputs(owner, timeSlice);
		m_fStepSupply = m_fSupply;
		m_vStepPosition = GetBodyPosition();
		if (timeSlice <= 0) return;
		if (!m_bHeld)
		{
			if (m_aInputs.IsEmpty()) ClearEventMask(owner, EntityEvent.SIMULATE);
			return;
		}
		if (!CanSimulateBoost()) return;
		bool requested = HasChargedBoostRequest();
		if (!requested && !m_bRunning && !m_bEngineBoosted) return;
		VehicleWheeledSimulation simulation = m_Controller.GetSimulation();
		Physics body = owner.GetPhysics();
		if (!simulation || !simulation.IsValid() || !body)
		{
			RestoreEngine();
			AdvanceBoost(timeSlice, false);
			return;
		}

		float efficiency = 1;
		if (m_Damage) efficiency = m_Damage.GetEngineEfficiency();
		requested = requested && body.IsDynamic() && simulation.EngineIsOn() && efficiency > 0;
		SimulateDriveBoost(simulation, body, timeSlice, efficiency, requested);
	}

	protected void SimulateDriveBoost(VehicleWheeledSimulation simulation, Physics body, float timeSlice, float efficiency, bool requested)
	{
		// Each press shifts once, on the machine that simulates the car. A gearbox that
		// shifts back keeps its choice, so a correction cannot start a shift loop.
		bool pedal = requested && HasBoostDirectionInput();
		if (pedal && m_iPressShifts < 2 && (!m_RplComponent || m_RplComponent.IsOwner()))
		{
			int gear = simulation.GetGear();
			if ((m_iDriveDirection < 0 && gear >= EVehicleGearboxGear.FORWARD) || (m_iDriveDirection > 0 && gear == EVehicleGearboxGear.REVERSE))
			{
				if (m_iPressShifts > 0)
					PrintFormat("LBR Boost on %1: the gearbox undid the boost shift; it keeps gear %2 until the next press.", GetOwner(), gear, level: LogLevel.WARNING);
				else if (m_iDriveDirection < 0)
					simulation.SetGear(EVehicleGearboxGear.REVERSE);
				else
					simulation.SetGear(EVehicleGearboxGear.FORWARD);
				m_iPressShifts++;
			}
		}
		bool contact;
		requested = requested && HasBoostDrive(simulation, contact, pedal);
		// Native pedal input can drop out while the server owns a remote driver's car.
		if (requested && pedal && !m_LocalPlayer && m_RplComponent && m_RplComponent.IsOwner()
			&& !m_Controller.GetHandBrake() && simulation.GetThrottle() == 0)
			simulation.SetThrottle(1);
		vector pose[4];
		body.GetWorldTransform(pose);
		vector forward = pose[2];
		bool onSide = Math.AbsFloat(pose[0][1]) > Math.AbsFloat(pose[1][1]);
		bool bodyBoost = m_bAirborneBoostAndTwist && m_aBoostWheels && !m_aBoostWheels.IsEmpty() && (!contact || onSide);
		if (!bodyBoost) forward[1] = 0;
		float acceleration = m_fAcceleration;
		if (simulation.GetGear() == EVehicleGearboxGear.REVERSE)
		{
			acceleration = m_fReverseAcceleration;
			forward = -forward;
		}
		bool canPush = bodyBoost || contact || (!m_bRequireWheelContact && m_aBoostWheels && !m_aBoostWheels.IsEmpty());
		bool assisted = requested && canPush && acceleration > 0 && forward.LengthSq() > 0.01;
		bool engine = simulation.GetThrottle() > 0 && simulation.GetClutch() > 0 && m_fEngineTorqueMultiplier > 1;
		float activeTime = AdvanceBoost(timeSlice, requested && (assisted || engine));
		if (activeTime <= 0)
		{
			RestoreEngine();
			return;
		}
		float envelope = GetBoostEnvelope(m_ForwardBoostCurve);
		float multiplier = 1 + (m_fEngineTorqueMultiplier - 1) * envelope * (activeTime / timeSlice);
		if (multiplier > 1 || m_bEngineBoosted)
			SetEngineBoost(simulation, multiplier, efficiency);
		if (assisted)
		{
			forward.Normalize();
			ApplyWheelBoost(simulation, body, pose, forward, acceleration * activeTime * efficiency, envelope, bodyBoost);
		}
	}

	protected void SetEngineBoost(VehicleWheeledSimulation simulation, float multiplier, float efficiency)
	{
		float peakTorque = simulation.EngineGetPeakTorque();
		float scale = efficiency * multiplier;
		simulation.EngineSetPeakTorqueState(peakTorque * scale);
		simulation.EngineSetPeakPowerState(simulation.EngineGetPeakPower() * scale);
		m_bEngineBoosted = multiplier > 1;
	}

	protected void RestoreEngine()
	{
		if (!m_bEngineBoosted || !m_Controller) return;
		VehicleWheeledSimulation simulation = m_Controller.GetSimulation();
		if (!simulation || !simulation.IsValid()) return;
		float efficiency = 1;
		if (m_Damage) efficiency = m_Damage.GetEngineEfficiency();
		SetEngineBoost(simulation, 1, efficiency);
	}

	protected float AdvanceBoost(float timeSlice, bool running)
	{
		bool wasRunning = m_bRunning;
		m_bRunning = running;
		float activeTime;
		if (m_bRunning)
		{
			// Decide before spending charge; interruptions retain the curve position.
			if (m_fBoostAge == 0 && m_fSupply < m_fCapacity) m_fBoostAge = m_fPartialChargeStartTime;
			activeTime = Math.Min(timeSlice, m_fSupply);
			m_fSupply = Math.Max(0, m_fSupply - activeTime);
			m_fBoostAge += activeTime;
			if (m_fSupply <= 0) SetWaitingForRecharge(true);
		}
		else if (!m_bHeld || m_bWaitingForRecharge) m_fBoostAge = 0;
		if (wasRunning != m_bRunning) PublishBoostState();
		return activeTime;
	}

	protected int GetDriveDirection(VehicleWheeledSimulation simulation)
	{
		if (m_eAssistance == EVehicleDrivingAssistanceMode.NONE)
		{
			if (simulation.GetGear() == EVehicleGearboxGear.REVERSE) return -1;
			return 1;
		}
		if (m_iDriveDirection != 0) return m_iDriveDirection;
		if (simulation.GetVelocityLocal()[2] < -0.1) return -1;
		return 1;
	}

	protected void ReadDriveWheels(VehicleWheeledSimulation simulation)
	{
		m_aDriveWheels = {};
		m_aWheelRpmSigns = {};
		SlotManagerComponent slots = SlotManagerComponent.Cast(GetOwner().FindComponent(SlotManagerComponent));
		for (int wheel = 0; wheel < simulation.WheelCount(); wheel++)
		{
			string name = simulation.WheelGetName(wheel);
			if (m_aBoostWheels && !m_aBoostWheels.IsEmpty() && m_aBoostWheels.Find(name) < 0) continue;
			m_aDriveWheels.Insert(wheel);
			EntitySlotInfo slot;
			if (slots) slot = slots.GetSlotByName(name);
			int sign = 0;
			if (slot)
			{
				sign = 1;
				if (slot.GetModelTransformAxis(0)[0] > 0) sign = -1;
			}
			m_aWheelRpmSigns.Insert(sign);
		}
	}

	protected bool HasBoostDrive(VehicleWheeledSimulation simulation, out bool contact, bool allowCounterRotation)
	{
		int gear = simulation.GetGear();
		int direction = GetDriveDirection(simulation);
		if (gear < EVehicleGearboxGear.REVERSE || gear == EVehicleGearboxGear.NEUTRAL || (gear == EVehicleGearboxGear.REVERSE) != (direction < 0)) return false;
		if (!m_aDriveWheels) ReadDriveWheels(simulation);
		bool named = m_aBoostWheels && !m_aBoostWheels.IsEmpty();
		foreach (int index, int wheel : m_aDriveWheels)
		{
			// RPM follows the mirrored wheel mount. Ignore settling noise below 1 RPM.
			if (!allowCounterRotation && simulation.WheelGetRPM(wheel) * m_aWheelRpmSigns[index] * direction < -1) return false;
			if (named && !contact) contact = simulation.WheelHasContact(wheel);
		}
		return !m_aDriveWheels.IsEmpty();
	}

	protected float GetBoostEnvelope(CurveFloat curve)
	{
		if (!curve || curve.IsEmpty()) return 1;
		return Math.Clamp(curve.Compute(m_fBoostAge), 0, 1);
	}

	protected void UpdateDriverControls(VehicleWheeledSimulation simulation, Physics body, float timeSlice)
	{
		bool forward = GetDriveDirection(simulation) > 0;
		int gear = simulation.GetGear() - EVehicleGearboxGear.FORWARD;
		// Keep full assistance on the pedals until the controller accepts the new direction.
		bool assist = m_eAssistance != EVehicleDrivingAssistanceMode.NONE && forward && gear >= 0
			&& m_Controller.GetFutureGear() >= EVehicleGearboxGear.FORWARD && simulation.EngineIsOn() && !m_Controller.GetPersistentHandBrake();
		if (assist && !m_aGearSpeeds) ReadGearSpeeds(simulation);
		SetBoostAssistance(assist && gear < m_aGearSpeeds.Count());

		InputManager input = GetGame().GetInputManager();
		if (m_iDriveDirection == 0)
			SupplyThrottle(input, forward);
		bool contact;
		bool drive = HasBoostDrive(simulation, contact, HasChargedBoostRequest() && HasBoostDirectionInput());
		if (drive) input.SetActionValue("CarTurbo", 1);

		bool damp = m_fSlideDampingThrottle > 0 && drive && simulation.EngineIsOn();
		if (!damp && !m_bAssistanceSuspended)
		{
			m_bSlideTracked = false;
			return;
		}
		vector velocity = GetOwner().VectorToLocal(body.GetVelocity());
		velocity[1] = 0;
		if (m_bAssistanceSuspended)
			ShiftGears(input, simulation, gear, velocity);
		if (!damp || velocity[2] <= 0 || timeSlice <= 0)
		{
			m_bSlideTracked = false;
			return;
		}

		float angle = Math.Atan2(velocity[0], velocity[2]) * Math.RAD2DEG;
		if (m_bSlideTracked)
			m_fSlideRate = Math.Lerp(m_fSlideRate, (angle - m_fSlideAngle) / timeSlice, Math.Min(1, timeSlice / SLIDE_RATE_SMOOTHING));
		else
			m_fSlideRate = 0;
		m_fSlideAngle = angle;
		m_bSlideTracked = true;
		// Fade the sign near straight ahead and trim only an opening slide.
		float trim = 0.01 * m_fSlideDampingThrottle * m_fSlideRate * angle / Math.Max(Math.AbsFloat(angle), SLIDE_SIGN_ANGLE);
		float thrust = input.GetActionValue("CarThrust");
		if (trim > 0 && thrust > 0 && contact)
			input.SetActionValue("CarThrust", Math.Max(thrust - trim, 0));
	}

	protected void SupplyThrottle(InputManager input, bool forward)
	{
		string action = "CarThrust";
		if (!forward && BaseVehicleControllerComponent.GetDrivingAssistanceMode() == EVehicleDrivingAssistanceMode.FULL)
			action = "CarBrake";
		input.SetActionValue(action, 1);
	}

	static EVehicleDrivingAssistanceMode GetConfiguredDrivingAssistance()
	{
		BaseContainer settings = GetGame().GetGameUserSettings().GetModule("SCR_GameplaySettings");
		EVehicleDrivingAssistanceMode mode = BaseVehicleControllerComponent.GetDrivingAssistanceMode();
		if (settings) settings.Get("m_eDrivingAssistance", mode);
		return mode;
	}

	protected void SetBoostAssistance(bool suspend)
	{
		// Another car can restore this player-wide mode in the same frame as a seat change.
		if (suspend)
		{
			if (!m_bAssistanceSuspended)
			{
				m_iSelectedGear = m_Controller.GetFutureGear();
				m_fPeakGearSpeedFraction = 1;
				m_fUpshiftSpeedFraction = 0;
			}
			if (BaseVehicleControllerComponent.GetDrivingAssistanceMode() != EVehicleDrivingAssistanceMode.NONE)
				BaseVehicleControllerComponent.SetDrivingAssistanceMode(EVehicleDrivingAssistanceMode.NONE);
		}
		else if (m_bAssistanceSuspended)
			BaseVehicleControllerComponent.SetDrivingAssistanceMode(GetConfiguredDrivingAssistance());
		m_bAssistanceSuspended = suspend;
	}

	protected void ShiftGears(InputManager input, VehicleWheeledSimulation simulation, int gear, vector velocity)
	{
		float now = GetOwner().GetWorld().GetWorldTime();
		float speed = velocity.Length();
		int selectedGear = m_Controller.GetFutureGear();
		if (selectedGear != m_iSelectedGear)
		{
			m_fUpshiftSpeedFraction = 0;
			int previousGear = m_iSelectedGear - EVehicleGearboxGear.FORWARD;
			if (selectedGear > m_iSelectedGear && previousGear >= 0 && previousGear < m_aGearSpeeds.Count())
			{
				float fraction = speed / m_aGearSpeeds[previousGear];
				if (fraction < m_fShiftDownSpeed) m_fUpshiftSpeedFraction = fraction;
			}
			m_fPeakGearSpeedFraction = 0;
			m_iSelectedGear = selectedGear;
			m_fNextShiftTime = now + SHIFT_INTERVAL_MS;
		}
		if (simulation.GetClutch() < 0.98) m_fRpmShiftReadyTime = now + SHIFT_INTERVAL_MS;
		if (now < m_fNextShiftTime || selectedGear != simulation.GetGear()) return;
		bool settled = now >= m_fRpmShiftReadyTime;
		float gearSpeed = m_aGearSpeeds[gear];
		if (settled) m_fPeakGearSpeedFraction = Math.Max(m_fPeakGearSpeedFraction, speed / gearSpeed);
		float redline = simulation.EngineGetRPMRedline();
		float rpm = simulation.EngineGetRPM();
		float feedback = simulation.EngineGetRPMFeedback();
		int shift;
		bool highRpm = settled && Math.Min(rpm, feedback) >= m_fShiftUpSpeed * redline
			&& speed >= m_fUpshiftSpeedFraction * gearSpeed && vector.Dot(velocity, simulation.GetAccelerationLocal()) >= 0;
		// At the limiter, tyre slip and RPM oscillation can keep both readings just below nominal redline.
		bool atLimiter = settled && velocity[2] >= 0.99 * gearSpeed && Math.Min(rpm, feedback) >= 0.99 * redline;
		if (gear + 1 < m_aGearSpeeds.Count() && (velocity[2] >= m_fShiftUpSpeed * gearSpeed || highRpm || atLimiter))
			shift = 1;
		else if (gear > 0)
		{
			float lowerSpeed = m_aGearSpeeds[gear - 1];
			float downSpeed = m_fShiftDownSpeed * lowerSpeed;
			float shaftRpm = Math.AbsFloat(feedback);
			float lowerRpm = Math.Max(rpm, shaftRpm) * gearSpeed / lowerSpeed;
			bool gripping = shaftRpm <= speed * redline / gearSpeed + simulation.EngineGetRPMIdle();
			// After a wheelspin upshift, keep the spacing between gear ranges at the observed road speed.
			bool slowed = settled && speed * m_fShiftUpSpeed < downSpeed * m_fPeakGearSpeedFraction;
			if (speed < downSpeed && (slowed || (gripping && lowerRpm < m_fShiftDownSpeed * redline)))
				shift = -1;
		}
		if (shift == 0) return;
		input.SetActionValue("CarShift", shift);
	}

	protected float GetAxleRatioPerRadius(BaseContainerList axles, string output)
	{
		for (int index = 0; index < axles.Count(); index++)
		{
			BaseContainer axle = axles.Get(index);
			BaseContainer differential = axle.GetObject("Differential");
			if (!differential || differential.GetName() != output) continue;
			BaseContainer wheel = axle.GetObject("Wheel");
			float ratio, radius;
			if (wheel && wheel.Get("Radius", radius) && radius > 0 && differential.Get("Ratio", ratio))
				return ratio / radius;
		}
		return 0;
	}

	protected void ReadGearSpeeds(VehicleWheeledSimulation simulation)
	{
		m_aGearSpeeds = {};
		BaseContainer source = simulation.GetComponentSource(GetOwner());
		if (source) source = source.GetObject("Simulation");
		if (!source) return;
		BaseContainerList axles = source.GetObjectArray("Axles");
		if (!axles || axles.Count() == 0) return;
		BaseContainer gearbox = source.GetObject("Gearbox");
		string output;
		if (!gearbox || !gearbox.Get("Output", output) || output.IsEmpty()) return;

		float ratioPerRadius = GetAxleRatioPerRadius(axles, output);
		if (ratioPerRadius <= 0)
		{
			BaseContainerList differentials = source.GetObjectArray("Differentials");
			for (int index = 0; differentials && index < differentials.Count(); index++)
			{
				BaseContainer center = differentials.Get(index);
				if (center.GetName() != output) continue;
				string output0, output1;
				float ratio;
				center.Get("Output0", output0);
				center.Get("Output1", output1);
				center.Get("Ratio", ratio);
				float firstAxle = GetAxleRatioPerRadius(axles, output0);
				float secondAxle = GetAxleRatioPerRadius(axles, output1);
				// The center differential carrier turns at the mean of its two output speeds.
				if (firstAxle > 0 && secondAxle > 0) ratioPerRadius = ratio * (firstAxle + secondAxle) * 0.5;
				break;
			}
		}
		float redline = simulation.EngineGetRPMRedline();
		if (redline <= 0 || ratioPerRadius <= 0) return;
		array<float> gears = {};
		gearbox.Get("Forward", gears);
		float speed = redline / 60 * Math.PI2 / ratioPerRadius;
		foreach (float gearRatio : gears)
		{
			if (gearRatio <= 0)
			{
				m_aGearSpeeds.Clear();
				return;
			}
			m_aGearSpeeds.Insert(speed / gearRatio);
		}
	}

	protected void ApplyWheelBoost(VehicleWheeledSimulation simulation, Physics physics, vector pose[4], vector forward, float deltaSpeed, float fraction, bool bodyBoost)
	{
		float magnitude = physics.GetMass() * deltaSpeed;
		float pushScale = Math.Clamp((90 - Math.AbsFloat(m_fForwardPitch)) / 45, 0, 1);
		vector impulse = forward * (magnitude * fraction * pushScale);
		if (bodyBoost)
		{
			physics.ApplyImpulse(forward * (magnitude * fraction));
			impulse = vector.Zero;
		}
		else if (!m_bRequireWheelContact && !simulation.HasAnyGroundContact())
		{
			physics.ApplyImpulse(impulse);
			return;
		}
		float wheelCount = m_aDriveWheels.Count();
		impulse = impulse / wheelCount;
		float twist = GetBoostEnvelope(m_TwistBoostCurve);
		if (m_SteeringTwistDampingCurve && !m_SteeringTwistDampingCurve.IsEmpty())
			twist *= 1 - Math.Clamp(m_SteeringTwistDampingCurve.Compute(Math.AbsFloat(simulation.GetSteering())), 0, 1);
		float pitchImpulse = (magnitude / wheelCount) * twist * Math.Sin(m_fForwardPitch * Math.DEG2RAD);
		if (impulse.LengthSq() == 0 && pitchImpulse == 0) return;
		vector up = pose[1];
		vector pitchAxis = vector.Up;
		if (bodyBoost) pitchAxis = up;
		float verticalImpulse;
		foreach (int wheel : m_aDriveWheels)
		{
			vector point;
			if (!bodyBoost && simulation.WheelHasContact(wheel))
				point = simulation.WheelGetContactPosition(wheel) + up * simulation.WheelGetRadiusState(wheel);
			else if (!bodyBoost && m_bRequireWheelContact)
				continue;
			else
				point = simulation.WheelGetPosition(wheel).Multiply4(pose);
			float wheelPitch = pitchImpulse;
			if (pitchImpulse != 0 && simulation.WheelGetPosition(wheel)[2] < 0) wheelPitch = -pitchImpulse;
			physics.ApplyImpulseAt(point, impulse + pitchAxis * wheelPitch);
			verticalImpulse += wheelPitch;
		}
		// Balance any remaining vertical impulse at the centre of mass.
		if (verticalImpulse != 0) physics.ApplyImpulse(pitchAxis * -verticalImpulse);
	}
}
