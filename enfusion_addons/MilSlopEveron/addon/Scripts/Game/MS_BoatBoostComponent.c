[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Rechargeable boat boost: more engine power for a Catalina Boat Mixer boat.")]
class MS_BoatBoostComponentClass : ScriptComponentClass {}

//! Adds engine power and missing throttle through CBM's helm without changing retained levers.
class MS_BoatBoostComponent : ScriptComponent
{
	[Attribute("3", UIWidgets.EditBox, "Maximum seconds of boost carried.", "0.1 60 0.1")]
	protected float m_fCapacity;

	[Attribute("10", UIWidgets.EditBox, "Seconds of idle time needed to refill an empty supply.", "1 600 1")]
	protected float m_fRechargeTime;

	[Attribute("6", UIWidgets.EditBox, "Multiplies peak engine torque and power while boost runs. Engine damage still scales them. A Catalina 79 pushed past about 29 m/s can pitch up and flip backwards.", "1 30 0.5")]
	protected float m_fEngineTorqueMultiplier;

	[Attribute(uiwidget: UIWidgets.CurveDialog, desc: "Boost onset. X is seconds of boost; Y is the share of the extra torque and power, and of the engine's revs between RpmRedline and RpmMax. Full supply starts at zero; otherwise uses Partial Charge Start Time. Empty keeps instant boost.", params: "type=Custom, ends=Flat, default=1, paramRange=0 3 fixed, valueRange=0 1 fixed")]
	protected ref CurveFloat m_BoostCurve;

	[Attribute("1", UIWidgets.EditBox, "Starting time on the boost curve when a new activation has less than full charge. Full charge always starts at zero. Skipped curve time costs no charge. Zero always plays the full curve.\n[s]", "0 3 0.05")]
	protected float m_fPartialChargeStartTime;

	protected IEntity m_Driver;
	protected bool m_bHeld;
	protected int m_iDriveDirection;
	protected bool m_bManualGears;
	protected bool m_bRunning;
	protected bool m_bWaitingForRecharge;
	protected bool m_bWasOwner;
	protected float m_fSupply;
	protected float m_fBoostAge;
	protected float m_fSnapshotTime;
	protected bool m_bEngineBoosted;
	protected float m_fRedline;
	protected ref map<string, float> m_mEngineConfig = new map<string, float>();
	[RplProp()] protected float m_fServerSupply;
	[RplProp()] protected bool m_bServerRunning;
	[RplProp()] protected WorldTimestamp m_SupplyTimestamp;
	[RplProp(onRplName: "OnBoostStateReplicated")] protected int m_iBoostStateRevision;
	protected RplComponent m_RplComponent;
	protected CBM_HelmComponent m_Helm;
	protected CarControllerComponent m_Controller;
	protected VehicleWheeledSimulation m_Simulation;
	protected BuoyancyComponent m_Buoyancy;
	protected SCR_VehicleDamageManagerComponent m_Damage;

	//! The boost of the boat a driver sits at the controls of, as the boost input and HUD bar use it.
	static MS_BoatBoostComponent FindForDriver(IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (!character || !character.GetCompartmentAccessComponent() || character.GetCharacterController().IsDead())
			return null;
		BaseCompartmentSlot seat = character.GetCompartmentAccessComponent().GetCompartment();
		if (!seat || seat.GetType() != ECompartmentType.PILOT)
			return null;
		return MS_BoatBoostComponent.Cast(seat.GetVehicle().FindComponent(MS_BoatBoostComponent));
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		m_fCapacity = Math.Max(0.1, m_fCapacity);
		m_fRechargeTime = Math.Max(1, m_fRechargeTime);
		m_fPartialChargeStartTime = Math.Max(0, m_fPartialChargeStartTime);
		if (!Replication.IsClient()) m_fSupply = m_fCapacity;
		m_RplComponent = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Helm = CBM_HelmComponent.Cast(owner.FindComponent(CBM_HelmComponent));
		m_Controller = CarControllerComponent.Cast(owner.FindComponent(CarControllerComponent));
		m_Buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		m_Damage = SCR_VehicleDamageManagerComponent.Cast(owner.FindComponent(SCR_VehicleDamageManagerComponent));
		m_Simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		if (!m_Helm || !m_Controller || !m_Simulation || !m_Buoyancy)
		{
			PrintFormat("MS boat boost: %1 requires a CBM helm, car controller, vehicle simulation and buoyancy", owner, level: LogLevel.ERROR);
			return;
		}
		SetEventMask(owner, EntityEvent.FRAME | EntityEvent.SIMULATE);
		PublishBoostState();
	}

	// Called on the driver's machine and, through the driver's controller, on the server.
	void SetHeld(IEntity driver, bool held, int driveDirection = 0, bool manualGears = false)
	{
		if (held && !IsDriver(driver))
			return;
		m_iDriveDirection = driveDirection;
		m_bManualGears = manualGears;
		if (driver == m_Driver && held == m_bHeld)
			return;
		m_Driver = driver;
		m_bHeld = held;
		m_bRunning = false;
		m_bWaitingForRecharge = held && m_fSupply <= 0;
		m_fBoostAge = 0;
		PublishBoostState();
	}

	float GetSupplyFraction()
	{
		return m_fSupply / m_fCapacity;
	}

	protected bool IsDriver(IEntity driver)
	{
		return driver && FindForDriver(driver) == this;
	}

	int ReadDriveInput(InputManager input)
	{
		// Helm Hold already replicates its lever; only Direct needs raw pedal direction.
		if (m_Helm && m_Helm.IsHelmHoldEnabled()) return 0;
		bool forward = input.GetActionValue("CarThrust") > 0.001;
		bool reverse = input.GetActionValue("CarBrake") > 0.001;
		if (forward && !reverse) return 1;
		if (reverse && !forward) return -1;
		return 0;
	}

	protected int GetDriveDirection()
	{
		if (!m_Helm.IsHelmHoldEnabled() && m_bManualGears)
		{
			int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
			int gear = m_Simulation.GetGear();
			if (gear == neutral) return 0;
			if (gear < neutral) return -1;
			return 1;
		}
		if (m_Helm.IsHelmHoldEnabled())
		{
			float throttle = m_Helm.GetHeldThrottle();
			if (throttle > 0) return 1;
			if (throttle < 0) return -1;
		}
		else if (m_iDriveDirection != 0) return m_iDriveDirection;
		if (m_Simulation.GetVelocityLocal()[2] < -0.1) return -1;
		return 1;
	}

	protected bool HasBoostRequest()
	{
		return m_bHeld && m_fSupply > 0 && !m_bWaitingForRecharge && m_Controller && !m_Controller.ArePilotControlsLocked();
	}

	float GetMissingThrottle()
	{
		if (!HasBoostRequest() || !m_Simulation || !m_Simulation.IsValid() || !m_Simulation.EngineIsOn()
			|| GetEngineEfficiency() <= 0 || !m_Buoyancy.IsInWater() || !IsDriver(m_Driver)) return 0;
		if (m_Helm.IsHelmHoldEnabled())
		{
			if (m_Helm.GetHeldThrottle() != 0) return 0;
		}
		else if (m_iDriveDirection != 0) return 0;
		return GetDriveDirection();
	}

	void ApplyMissingThrottle()
	{
		float throttle = GetMissingThrottle();
		if (throttle == 0) return;
		if (!m_bManualGears || m_Helm.IsHelmHoldEnabled())
		{
			int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
			int gear = neutral + 1;
			if (throttle < 0) gear = neutral - 1;
			if (m_Simulation.GetGear() != gear) m_Simulation.SetGear(gear);
		}
		m_Simulation.SetBreak(0, false);
		m_Simulation.SetThrottle(Math.AbsFloat(throttle));
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!CanSimulateBoost()) return;
		if (m_bHeld && !IsDriver(m_Driver))
			SetHeld(m_Driver, false);
		if (!m_bRunning)
			m_fSupply = Math.Min(m_fSupply + timeSlice * m_fCapacity / m_fRechargeTime, m_fCapacity);
		if (m_fSupply >= m_fCapacity) m_bWaitingForRecharge = false;
		m_fSnapshotTime += timeSlice;
		if (m_fSnapshotTime >= 0.1)
		{
			m_fSnapshotTime = 0;
			PublishBoostState();
		}
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (!CanSimulateBoost()) return;
		bool wasRunning = m_bRunning;
		// The helm's push share is from its last step, so boost follows the push one step behind.
		m_bRunning = HasBoostRequest() && IsDriver(m_Driver) && m_Simulation.EngineIsOn()
			&& m_Helm.GetPushShare() * GetDriveDirection() > 0 && GetEngineEfficiency() > 0 && m_Buoyancy.IsInWater();
		float share;
		if (m_bRunning)
		{
			// Decide before spending charge; interruptions retain the curve position.
			if (m_fBoostAge == 0 && m_fSupply < m_fCapacity) m_fBoostAge = m_fPartialChargeStartTime;
			float activeTime = Math.Min(timeSlice, m_fSupply);
			m_fSupply = Math.Max(0, m_fSupply - activeTime);
			m_fBoostAge += activeTime;
			if (m_fSupply <= 0) m_bWaitingForRecharge = true;
			share = GetBoostEnvelope() * activeTime / timeSlice;
		}
		else if (!m_bHeld || m_bWaitingForRecharge) m_fBoostAge = 0;
		// Release restores the native damage efficiency once; otherwise the damage manager owns the engine.
		if (share > 0 || m_bEngineBoosted)
		{
			SetRedlineShare(share);
			float scale = GetEngineEfficiency() * (1 + (m_fEngineTorqueMultiplier - 1) * share);
			m_Simulation.EngineSetPeakTorqueState(m_Simulation.EngineGetPeakTorque() * scale);
			m_Simulation.EngineSetPeakPowerState(m_Simulation.EngineGetPeakPower() * scale);
			m_bEngineBoosted = share > 0;
		}
		if (wasRunning != m_bRunning) PublishBoostState();
	}

	//! The native limiter holds the revs at the redline however much torque the engine has, and the helm's
	//! extra push comes from revs past the boat's full revs.
	protected void SetRedlineShare(float share)
	{
		if (m_fRedline <= 0) m_fRedline = m_Simulation.EngineGetRPMRedline();
		float redline = m_fRedline + Math.Max(0, m_Simulation.EngineGetRPMMax() - m_fRedline) * share;
		if (redline == m_Simulation.EngineGetRPMRedline()) return;
		m_mEngineConfig.Set("RpmRedline", redline);
		m_Simulation.UpdateEngineConfiguration(m_mEngineConfig);
	}

	protected bool CanSimulateBoost()
	{
		if (!Replication.IsClient()) return true;
		bool owns = !m_RplComponent || m_RplComponent.IsOwner();
		if (owns && !m_bWasOwner)
		{
			m_bRunning = false;
			m_fBoostAge = 0;
			OnBoostStateReplicated();
		}
		m_bWasOwner = owns;
		return owns;
	}

	protected void PublishBoostState()
	{
		if (Replication.IsClient()) return;
		if (m_iBoostStateRevision > 0 && m_fServerSupply == m_fSupply && m_bServerRunning == m_bRunning) return;
		m_fServerSupply = m_fSupply;
		m_bServerRunning = m_bRunning;
		ChimeraWorld world = GetOwner().GetWorld();
		m_SupplyTimestamp = world.GetServerTimestamp();
		m_iBoostStateRevision++;
		Replication.BumpMe();
	}

	protected void OnBoostStateReplicated()
	{
		if (!Replication.IsClient() || m_iBoostStateRevision == 0) return;
		ChimeraWorld world = GetOwner().GetWorld();
		float elapsed = Math.Max(0, world.GetServerTimestamp().DiffSeconds(m_SupplyTimestamp));
		float rate = m_fCapacity / m_fRechargeTime;
		if (m_bServerRunning) rate = -1;
		m_fSupply = Math.Clamp(m_fServerSupply + rate * elapsed, 0, m_fCapacity);
		if (m_bHeld && m_fSupply <= 0) m_bWaitingForRecharge = true;
	}

	protected float GetEngineEfficiency()
	{
		if (m_Damage) return m_Damage.GetEngineEfficiency();
		return 1;
	}

	protected float GetBoostEnvelope()
	{
		if (!m_BoostCurve || m_BoostCurve.IsEmpty()) return 1;
		return Math.Clamp(m_BoostCurve.Compute(m_fBoostAge), 0, 1);
	}
}

modded class CBM_HelmComponent
{
	protected MS_BoatBoostComponent m_MSBoost;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_MSBoost = MS_BoatBoostComponent.Cast(owner.FindComponent(MS_BoatBoostComponent));
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		if (!m_MSBoost) return;
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!player || !IsThrottlePilot(player.GetControlledEntity())) return;
		player.MS_UpdateVehicleBoostInput();
		float throttle = m_MSBoost.GetMissingThrottle();
		if (throttle == 0) return;
		float thrust = Math.Max(throttle, 0);
		float brake = Math.Max(-throttle, 0);
		if (!IsHelmHoldEnabled() && BaseVehicleControllerComponent.GetDrivingAssistanceMode() != EVehicleDrivingAssistanceMode.FULL)
		{
			thrust = 1;
			brake = 0;
		}
		FeedNativeControls(thrust, brake, GetGame().GetInputManager().GetActionValue("CarSteering"));
		Wake();
	}

	override void PrepareNavigation(float timeSlice)
	{
		super.PrepareNavigation(timeSlice);
		if (m_MSBoost) m_MSBoost.ApplyMissingThrottle();
	}

	override protected float GetPlayerThrottle()
	{
		float throttle = super.GetPlayerThrottle();
		if (throttle == 0 && m_MSBoost) return m_MSBoost.GetMissingThrottle();
		return throttle;
	}
}
