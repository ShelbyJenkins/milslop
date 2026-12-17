[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race/Testing", description: "Boost regression test. The driver of a client connected to a dedicated server drives the car through the legs, and the client counts the position corrections it receives with and without boost. Run it with Test-LBR_BoostRegression.cmd.")]
class LBR_BoostRegressionComponentClass : ScriptComponentClass {}

[BaseContainerProps(), SCR_BaseContainerCustomTitleField("m_sName")]
class LBR_BoostRegressionLeg
{
	[Attribute(desc: "Name in the results.")]
	string m_sName;

	[Attribute("0", desc: "World X where the leg ends. Passes run east from where the car is placed.")]
	float m_fEndX;

	[Attribute("0", desc: "Metres north of the car's placed position at the leg's end. The car steers along straight lines between leg ends.")]
	float m_fNorth;

	[Attribute("40", desc: "Speed to hold. Zero brakes to a stop and ends the pass; the next leg starts a new pass from the placed position.\n[mph]")]
	float m_fMph;

	[Attribute("0", desc: "With zero speed, wait stopped for a second and drive on without ending the pass.")]
	bool m_bDriveOn;

	[Attribute("0", desc: "Hold boost at full throttle.")]
	bool m_bBoost;

	[Attribute("0", desc: "Hold boost at the leg's speed until it runs out, recharges and runs again for a second. The leg ends then, wherever the car is.")]
	bool m_bThroughRecharge;

	[Attribute("0", desc: "A wheel must touch an object placed in the world during this leg.")]
	bool m_bObstacle;

	int m_iPass;
	float m_fSeconds;
	float m_fTopMph;
	float m_fBoostSeconds;
	float m_fObstacleSeconds;
	int m_iCorrections;
	int m_iLarge;
	float m_fMaxShift;
}

// Corrections counted in one kind of driving.
class LBR_BoostRegressionTally
{
	float m_fSeconds;
	int m_iCorrections;
	int m_iLarge;
	float m_fMaxShift;

	float LargePerMinute()
	{
		return 60 * m_iLarge / Math.Max(m_fSeconds, 1);
	}
}

// A joining client builds a placed vehicle from its prefab without the components placed on it, so this component sits on its own entity.
class LBR_BoostRegressionComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Entity name of the placed car with LBR_BoostComponent to drive.")]
	protected string m_sCar;

	[Attribute(desc: "Legs in driving order. The last leg must stop.")]
	protected ref array<ref LBR_BoostRegressionLeg> m_aLegs;

	[Attribute("0.1", desc: "A correction at least this far counts as large.\n[m]")]
	protected float m_fLargeCorrection;

	[Attribute("2", desc: "Large corrections per minute allowed while boost is held or was released less than two seconds earlier.")]
	protected float m_fLargePerMinute;

	static const float MPH = 0.44704;
	// The driver felt corrections up to two seconds after letting go of boost.
	protected static const float BOOST_AFTERMATH = 2;
	protected static const float LOGGED = 0.05;

	protected static LBR_BoostRegressionComponent s_Test;

	protected IEntity m_Car;
	protected CarControllerComponent m_Controller;
	protected LBR_BoostComponent m_Boost;
	protected RplComponent m_Rpl;
	protected vector m_aStart[4];
	protected float m_fClock;
	protected bool m_bBoostRunning;
	protected bool m_bFinished;

	protected bool m_bEngineStarted;
	protected float m_fStill;
	protected float m_fSeatWait;
	protected int m_iSeatAttempts;

	protected bool m_bDriver;
	protected bool m_bDriving;
	protected int m_iLeg;
	protected int m_iPassStart;
	protected int m_iPass;
	protected float m_fWaiting;
	protected float m_fReady;
	protected float m_fLegTime;
	protected float m_fStopped;
	protected int m_iRechargeStage;
	protected float m_fRestarted;
	protected float m_fSteering;
	protected bool m_bBoostKey;
	protected float m_fSinceBoostKey = 1000;
	protected float m_fSinceObstacle = 1000;
	protected int m_iFrames;
	protected float m_fDriveTime;
	protected int m_iSteps;
	protected float m_fRttSum;
	protected int m_iRttSamples;
	protected ref LBR_BoostRegressionTally m_Boosted = new LBR_BoostRegressionTally();
	protected ref LBR_BoostRegressionTally m_Plain = new LBR_BoostRegressionTally();

	protected bool m_bTracked;
	protected vector m_vFramePosition;
	protected vector m_vFrameVelocity;
	protected bool m_bInStep;
	protected vector m_vStepPosition;
	protected vector m_vStepVelocity;
	protected vector m_vStepped;
	protected vector m_vStepAcceleration;
	protected int m_iFrameSteps;
	protected int m_iGear = -2;
	protected int m_iFutureGear = -2;
	protected bool m_bTurbo;
	protected bool m_bSlipping;
	protected float m_fPeakSlip;
	protected float m_fPushMph;
	protected int m_iPushSteps;
	protected int m_iLoggedPushSteps;
	protected float m_fStepPushMph;
	protected int m_iPushBucket;
	protected int m_iCarSteps;
	protected int m_iStepBucket;
	protected bool m_bStepMoving;
	protected vector m_vLastStepPosition;
	protected int m_iRestSteps;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode(owner))
			return;
		if (!m_aLegs || m_aLegs.IsEmpty() || m_aLegs[m_aLegs.Count() - 1].m_fMph > 0)
		{
			Finish("last_leg_must_stop");
			return;
		}
		s_Test = this;
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void OnDelete(IEntity owner)
	{
		if (s_Test == this)
			s_Test = null;
		super.OnDelete(owner);
	}

	static void DriveCar(IEntity car, float timeSlice)
	{
		if (s_Test && !s_Test.m_bFinished)
			s_Test.Drive(car, timeSlice);
	}

	protected bool SetCar(IEntity car)
	{
		m_Controller = CarControllerComponent.Cast(car.FindComponent(CarControllerComponent));
		m_Boost = LBR_BoostComponent.Cast(car.FindComponent(LBR_BoostComponent));
		m_Rpl = RplComponent.Cast(car.FindComponent(RplComponent));
		if (!m_Controller || !m_Boost || !m_Rpl || !car.GetPhysics())
		{
			Finish("car_has_no_boost");
			return false;
		}
		m_Car = car;
		car.GetWorldTransform(m_aStart);
		return true;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_fClock == 0)
			PrintFormat("LBR_BOOST_REGRESSION event=ready client=%1", Replication.IsClient());
		m_fClock += timeSlice;
		if (Replication.IsServer())
			ServeCar(timeSlice);
		if (!m_bDriver && Replication.IsClient() && m_fClock > 120)
			Finish("driver_never_seated");
	}

	// The server starts the engine and returns the car to its placed position once the driver has stopped it elsewhere.
	protected void ServeCar(float timeSlice)
	{
		if (!m_Car)
		{
			IEntity car = GetGame().GetWorld().FindEntityByName(m_sCar);
			if (!car)
			{
				Finish("no_car_named_" + m_sCar);
				return;
			}
			if (!SetCar(car))
				return;
		}
		PilotCompartmentSlot seat = m_Controller.GetPilotCompartmentSlot();
		if (!seat)
			return;
		if (!seat.GetOccupant())
		{
			SeatPlayer(timeSlice);
			return;
		}
		if (!m_bDriver)
			LogBoost("server");
		if (!m_bEngineStarted)
		{
			m_bEngineStarted = true;
			m_Boost.LBR_WatchGears(this);
			PrintFormat("LBR_BOOST_REGRESSION server event=seated attempts=%1", m_iSeatAttempts);
			m_Controller.SetPersistentHandBrake(false);
			m_Controller.ForceStartEngine();
		}
		Physics physics = m_Car.GetPhysics();
		if (physics.GetVelocity().Length() < 0.5 && vector.DistanceXZ(m_Car.GetOrigin(), m_aStart[3]) > 20)
			m_fStill += timeSlice;
		else
			m_fStill = 0;
		if (m_fStill < 2)
			return;
		m_fStill = 0;
		vector transform[4];
		for (int axis = 0; axis < 3; axis++)
		{
			transform[axis] = m_aStart[axis];
		}
		vector position = m_aStart[3];
		position[1] = m_Car.GetWorld().GetSurfaceY(position[0], position[2]) + 0.15;
		transform[3] = position;
		m_Car.SetWorldTransform(transform);
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		physics.SetActive(ActiveState.ACTIVE);
		Print("LBR_BOOST_REGRESSION server event=placed");
	}

	// Seating at spawn did not take effect on a dedicated server.
	protected void SeatPlayer(float timeSlice)
	{
		m_fSeatWait += timeSlice;
		if (m_fSeatWait < 1)
			return;
		m_fSeatWait = 0;
		PlayerManager players = GetGame().GetPlayerManager();
		array<int> ids = {};
		if (players.GetPlayers(ids) == 0)
			return;
		ChimeraCharacter character = ChimeraCharacter.Cast(players.GetPlayerControlledEntity(ids[0]));
		if (!character)
			return;
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(character.GetCompartmentAccessComponent());
		if (!access || access.GetCompartment())
			return;
		m_iSeatAttempts++;
		access.MoveInVehicle(m_Car, ECompartmentType.PILOT);
	}

	protected void LogBoost(string peer)
	{
		bool running = m_Boost.LBR_IsRunning();
		if (running == m_bBoostRunning)
			return;
		m_bBoostRunning = running;
		vector position = m_Car.GetOrigin();
		float x = position[0];
		float mph = m_Car.GetPhysics().GetVelocity().Length() / MPH;
		PrintFormat("LBR_BOOST_REGRESSION %1 boost=%2 x=%3 mph=%4 %5", peer, running, x.ToString(-1, 2), mph.ToString(-1, 1), m_Boost.LBR_DescribeBoost());
	}

	protected void Drive(IEntity car, float timeSlice)
	{
		if (!m_Car && !SetCar(car))
			return;
		if (car != m_Car)
			return;
		if (!m_bDriver)
		{
			m_bDriver = true;
			m_Boost.LBR_WatchSteps(this);
			Print("LBR_BOOST_REGRESSION event=driver_seated");
		}
		vector position = car.GetOrigin();
		float speed = car.GetPhysics().GetVelocity().Length();
		if (!m_bDriving)
		{
			Press(0, 0, 0, true, false);
			m_fWaiting += timeSlice;
			if (m_fWaiting > 30)
			{
				Finish("car_not_at_start_before_pass_" + (m_iPass + 1));
				return;
			}
			if (vector.DistanceXZ(position, m_aStart[3]) < 5 && speed < 0.3 && m_Rpl.IsOwner())
				m_fReady += timeSlice;
			else
				m_fReady = 0;
			if (m_fReady < 1.5)
				return;
			m_bDriving = true;
			m_iPass++;
			m_fWaiting = 0;
			m_fReady = 0;
			StartLeg();
		}
		if (!m_Rpl.IsOwner())
		{
			Finish("client_lost_ownership");
			return;
		}
		LBR_BoostRegressionLeg leg = m_aLegs[m_iLeg];
		m_fLegTime += timeSlice;
		if (m_fLegTime > 45)
		{
			Finish("leg_timed_out_" + leg.m_sName);
			return;
		}
		if (LegDone(leg, position, speed, timeSlice))
		{
			EndLeg(leg);
			if (m_bFinished || !m_bDriving)
				return;
			leg = m_aLegs[m_iLeg];
		}

		float target = leg.m_fMph * MPH;
		float thrust;
		float brake;
		bool handbrake;
		bool boost = leg.m_bBoost || leg.m_bThroughRecharge;
		if (leg.m_bBoost)
			thrust = 1;
		else if (leg.m_fMph <= 0)
		{
			// Holding the brake at rest would select reverse.
			handbrake = speed < 1;
			if (!handbrake)
				brake = 1;
		}
		else
		{
			thrust = Math.Clamp(0.3 * (target - speed), 0, 1);
			// Braking would select reverse while boost is held.
			if (leg.m_bThroughRecharge)
				thrust = Math.Max(thrust, 0.05);
			else
				brake = Math.Clamp(0.25 * (speed - target - 1), 0, 1);
		}
		float ahead = Math.Max(10, speed);
		float aheadX = position[0] + ahead;
		vector local = car.VectorToLocal(Vector(aheadX, position[1], RouteZ(aheadX)) - position);
		m_fSteering = Math.Clamp(-0.75 * local[0] / Math.Max(8, local[2]), -0.6, 0.6);
		Press(m_fSteering, thrust, brake, handbrake, boost);
	}

	protected void StartLeg()
	{
		m_fLegTime = 0;
		m_fStopped = 0;
		m_iRechargeStage = 0;
		m_aLegs[m_iLeg].m_iPass = m_iPass;
	}

	protected bool LegDone(LBR_BoostRegressionLeg leg, vector position, float speed, float timeSlice)
	{
		if (leg.m_fMph <= 0)
		{
			if (speed < 0.3)
				m_fStopped += timeSlice;
			if (leg.m_bDriveOn)
				return m_fStopped > 1;
			return m_fStopped > 0.5;
		}
		if (!leg.m_bThroughRecharge)
			return position[0] >= leg.m_fEndX;
		if (m_iRechargeStage == 0 && m_Boost.LBR_IsWaitingForRecharge())
			m_iRechargeStage = 1;
		else if (m_iRechargeStage == 1 && m_Boost.LBR_IsRunning() && !m_Boost.LBR_IsWaitingForRecharge())
		{
			m_iRechargeStage = 2;
			m_fRestarted = 0;
		}
		else if (m_iRechargeStage == 2)
			m_fRestarted += timeSlice;
		return m_iRechargeStage == 2 && m_fRestarted >= 1;
	}

	protected void EndLeg(LBR_BoostRegressionLeg leg)
	{
		PrintFormat("LBR_BOOST_REGRESSION leg pass=%1 name=\"%2\" seconds=%3 top_mph=%4 boost_s=%5 obstacle_s=%6 corrections=%7 large=%8 max_m=%9",
			leg.m_iPass, leg.m_sName, leg.m_fSeconds.ToString(-1, 1), leg.m_fTopMph.ToString(-1, 0), leg.m_fBoostSeconds.ToString(-1, 1),
			leg.m_fObstacleSeconds.ToString(-1, 2), leg.m_iCorrections, leg.m_iLarge, leg.m_fMaxShift.ToString(-1, 3));
		if (leg.m_bObstacle && leg.m_fObstacleSeconds == 0)
		{
			Finish("missed_obstacle_on_" + leg.m_sName);
			return;
		}
		if ((leg.m_bBoost || leg.m_bThroughRecharge) && leg.m_fBoostSeconds == 0)
		{
			Finish("boost_never_ran_on_" + leg.m_sName);
			return;
		}
		m_iLeg++;
		if (m_iLeg == m_aLegs.Count())
		{
			FinishRun();
			return;
		}
		if (leg.m_fMph <= 0 && !leg.m_bDriveOn)
		{
			m_bDriving = false;
			m_iPassStart = m_iLeg;
			return;
		}
		StartLeg();
	}

	// Lateral position of the current pass's line at the given X.
	protected float RouteZ(float x)
	{
		vector start = m_aStart[3];
		float fromX = start[0];
		float fromZ = start[2];
		for (int index = m_iPassStart; index < m_aLegs.Count(); index++)
		{
			LBR_BoostRegressionLeg leg = m_aLegs[index];
			float toZ = start[2] + leg.m_fNorth;
			if (x <= leg.m_fEndX && leg.m_fEndX > fromX)
				return Math.Lerp(fromZ, toZ, Math.Clamp((x - fromX) / (leg.m_fEndX - fromX), 0, 1));
			fromX = Math.Max(fromX, leg.m_fEndX);
			fromZ = toZ;
			if (leg.m_fMph <= 0 && !leg.m_bDriveOn)
				break;
		}
		return fromZ;
	}

	protected void Press(float steering, float thrust, float brake, bool handbrake, bool boost)
	{
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext("CarContext");
		input.SetActionValue("CarSteering", steering);
		input.SetActionValue("CarThrust", thrust);
		input.SetActionValue("CarBrake", brake);
		input.SetActionValue("CarHandBrake", handbrake);
		input.SetActionValue("LBR_Boost", boost);
		if (boost == m_bBoostKey)
			return;
		m_bBoostKey = boost;
		m_fSinceBoostKey = 0;
	}

	// A correction moves the car outside its physics steps.
	void OnCarSimulate(IEntity car)
	{
		Physics physics = car.GetPhysics();
		vector pose[4];
		physics.GetWorldTransform(pose);
		m_vStepPosition = pose[3];
		m_vStepVelocity = physics.GetVelocity();
		m_bInStep = true;
	}

	// Both peers log each gear or turbo change at the start of a step, so their shifts can be matched by position.
	void LogGear(IEntity car)
	{
		VehicleWheeledSimulation simulation = m_Controller.GetSimulation();
		if (!simulation || !simulation.IsValid())
			return;
		int gear = simulation.GetGear();
		int futureGear = m_Controller.GetFutureGear();
		bool turbo = m_Controller.IsThrottleTurbo();
		if (gear == m_iGear && futureGear == m_iFutureGear && turbo == m_bTurbo)
			return;
		m_iGear = gear;
		m_iFutureGear = futureGear;
		m_bTurbo = turbo;
		string peer = "server";
		if (Replication.IsClient())
			peer = "client";
		float x = car.GetOrigin()[0];
		float mph = car.GetPhysics().GetVelocity().Length() / MPH;
		float noseMph = simulation.GetVelocityLocal()[2] / MPH;
		string drive = string.Format("clutch=%1 throttle=%2 rpm=%3 assistance=%4 turbo=%5", simulation.GetClutch().ToString(-1, 2), simulation.GetThrottle().ToString(-1, 2), simulation.EngineGetRPM().ToString(-1, 0), BaseVehicleControllerComponent.GetDrivingAssistanceMode(), turbo);
		PrintFormat("LBR_BOOST_REGRESSION %1 gear=%2 future=%3 x=%4 mph=%5 nose_mph=%6 %7 %8", peer, gear, futureGear, x.ToString(-1, 2), mph.ToString(-1, 1), noseMph.ToString(-1, 1), drive, m_Boost.LBR_DescribeBoost());
	}

	// With the clutch engaged in a settled gear, engine RPM above the wheels' RPM through the gearbox is clutch slip.
	void LogSlip(IEntity car)
	{
		VehicleWheeledSimulation simulation = m_Controller.GetSimulation();
		if (!simulation || !simulation.IsValid())
			return;
		float rpm = simulation.EngineGetRPM();
		float feedback = Math.AbsFloat(simulation.EngineGetRPMFeedback());
		float slip;
		if (simulation.GetClutch() >= 0.98 && simulation.GetGear() == m_Controller.GetFutureGear() && feedback > 0)
			slip = (rpm - feedback) / feedback;
		bool slipping = slip > 0.03;
		if (slipping)
			m_fPeakSlip = Math.Max(m_fPeakSlip, slip);
		if (slipping == m_bSlipping)
			return;
		m_bSlipping = slipping;
		string peer = "server";
		if (Replication.IsClient())
			peer = "client";
		string state = "end";
		if (slipping)
			state = "start";
		float x = car.GetOrigin()[0];
		float peak = m_fPeakSlip * 100;
		PrintFormat("LBR_BOOST_REGRESSION %1 clutch_slip=%2 x=%3 gear=%4 rpm=%5 wheel_rpm=%6 peak_percent=%7 %8", peer, state, x.ToString(-1, 2), simulation.GetGear(), rpm.ToString(-1, 0), feedback.ToString(-1, 0), peak.ToString(-1, 1), m_Boost.LBR_DescribeBoost());
		if (!slipping)
			m_fPeakSlip = 0;
	}

	void AddPush(float mph)
	{
		m_fPushMph += mph;
		m_iPushSteps++;
		m_fStepPushMph = mph;
	}

	// Both peers log the push they have applied every 5 m, so their totals can be matched by position.
	void LogPush(IEntity car)
	{
		m_fStepPushMph = 0;
		float x = car.GetOrigin()[0];
		int bucket = Math.Floor(x / 5);
		if (bucket == m_iPushBucket || m_iPushSteps == m_iLoggedPushSteps)
			return;
		m_iPushBucket = bucket;
		m_iLoggedPushSteps = m_iPushSteps;
		string peer = "server";
		if (Replication.IsClient())
			peer = "client";
		PrintFormat("LBR_BOOST_REGRESSION %1 push x=%2 total_mph=%3 steps=%4", peer, x.ToString(-1, 2), m_fPushMph.ToString(-1, 3), m_iPushSteps);
	}

	// Both peers count the car's steps and log the count every 5 m, when the car starts, stops or jumps, and every 30 steps at rest.
	void CountStep(IEntity car)
	{
		m_iCarSteps++;
		Physics physics = car.GetPhysics();
		float speed = physics.GetVelocity().Length();
		bool moving = speed >= 1;
		float x = car.GetOrigin()[0];
		int bucket = Math.Floor(x / 5);
		vector position = car.GetOrigin();
		bool jumped = vector.Distance(position, m_vLastStepPosition) > 5;
		m_vLastStepPosition = position;
		m_iRestSteps++;
		if (moving)
			m_iRestSteps = 0;
		string change;
		if (jumped)
			change = "jump";
		else if (moving != m_bStepMoving)
		{
			change = "stop";
			if (moving)
				change = "start";
		}
		else if (bucket != m_iStepBucket && moving)
			change = "distance";
		else if (!moving && m_iRestSteps % 30 == 0)
			change = "rest";
		m_bStepMoving = moving;
		m_iStepBucket = bucket;
		if (change.IsEmpty())
			return;
		string peer = "server";
		if (Replication.IsClient())
			peer = "client";
		float mph = speed / MPH;
		bool awake = physics.IsActive();
		PrintFormat("LBR_BOOST_REGRESSION %1 car_step=%2 event=%3 x=%4 mph=%5 time_ms=%6 active=%7", peer, m_iCarSteps, change, x.ToString(-1, 2), mph.ToString(-1, 2), car.GetWorld().GetWorldTime(), awake);
	}

	void LogShiftInput(IEntity car, float shift)
	{
		float x = car.GetOrigin()[0];
		PrintFormat("LBR_BOOST_REGRESSION client shift_input=%1 x=%2", shift, x.ToString(-1, 2));
	}

	// VehiclePostSimulationSystem corrects the car after the step and before the car's own post-step event.
	static void ReadStep()
	{
		if (s_Test && s_Test.m_bInStep)
			s_Test.EndStep();
	}

	protected void EndStep()
	{
		m_bInStep = false;
		Physics physics = m_Car.GetPhysics();
		vector pose[4];
		physics.GetWorldTransform(pose);
		m_vStepped += pose[3] - m_vStepPosition;
		m_vStepAcceleration += physics.GetVelocity() - m_vStepVelocity;
		m_iFrameSteps++;
	}

	void OnCarPostFrame(IEntity car, float timeSlice)
	{
		Physics physics = car.GetPhysics();
		vector pose[4];
		physics.GetWorldTransform(pose);
		vector velocity = physics.GetVelocity();
		vector shift = pose[3] - m_vFramePosition - m_vStepped;
		vector velocityChange = velocity - m_vFrameVelocity - m_vStepAcceleration;
		float velocityShift = velocityChange.Length();
		int steps = m_iFrameSteps;
		bool tracked = m_bTracked;
		m_vFramePosition = pose[3];
		m_vFrameVelocity = velocity;
		m_vStepped = vector.Zero;
		m_vStepAcceleration = vector.Zero;
		m_iFrameSteps = 0;
		m_bTracked = true;
		LogBoost("client");
		if (!tracked || !m_bDriving || m_bFinished)
			return;

		m_fSinceBoostKey += timeSlice;
		m_fSinceObstacle += timeSlice;
		m_iFrames++;
		m_fDriveTime += timeSlice;
		m_iSteps += steps;
		RplConnectionStats stats = Replication.GetConnectionStats(RplIdentity.Local());
		if (stats)
		{
			m_fRttSum += stats.GetRoundTripTimeInMs();
			m_iRttSamples++;
		}
		LBR_BoostRegressionLeg leg = m_aLegs[m_iLeg];
		vector position = pose[3];
		float x = position[0];
		float mph = velocity.Length() / MPH;
		leg.m_fSeconds += timeSlice;
		leg.m_fTopMph = Math.Max(leg.m_fTopMph, mph);
		if (m_bBoostRunning)
			leg.m_fBoostSeconds += timeSlice;
		VehicleWheeledSimulation simulation = m_Controller.GetSimulation();
		for (int wheel = 0; simulation && wheel < simulation.WheelCount(); wheel++)
		{
			IEntity contact = simulation.WheelGetContactEntity(wheel);
			if (!contact || GenericTerrainEntity.Cast(contact))
				continue;
			if (m_fSinceObstacle > 1)
				PrintFormat("LBR_BOOST_REGRESSION event=obstacle leg=\"%1\" entity=%2 x=%3 mph=%4", leg.m_sName, contact.GetName(), x.ToString(-1, 1), mph.ToString(-1, 0));
			leg.m_fObstacleSeconds += timeSlice;
			m_fSinceObstacle = 0;
			break;
		}

		LBR_BoostRegressionTally tally = m_Plain;
		if (m_bBoostKey || m_fSinceBoostKey < BOOST_AFTERMATH)
			tally = m_Boosted;
		tally.m_fSeconds += timeSlice;
		float distance = shift.Length();
		if (distance < 0.001 && velocityShift < 0.05)
			return;
		tally.m_iCorrections++;
		tally.m_fMaxShift = Math.Max(tally.m_fMaxShift, distance);
		leg.m_iCorrections++;
		leg.m_fMaxShift = Math.Max(leg.m_fMaxShift, distance);
		if (distance >= m_fLargeCorrection)
		{
			tally.m_iLarge++;
			leg.m_iLarge++;
		}
		if (distance < LOGGED)
			return;
		vector local = car.VectorToLocal(shift);
		float dvMph = velocityShift / MPH;
		string boost = string.Format("boost_key=%1 since_key_s=%2 boost_running=%3 since_obstacle_s=%4", m_bBoostKey, m_fSinceBoostKey.ToString(-1, 2), m_bBoostRunning, m_fSinceObstacle.ToString(-1, 2));
		float forwardMph = car.VectorToLocal(velocityChange)[2] / MPH;
		boost += string.Format(" dv_forward_mph=%1 push_step_mph=%2 push_total_mph=%3 push_steps=%4", forwardMph.ToString(-1, 3), m_fStepPushMph.ToString(-1, 3), m_fPushMph.ToString(-1, 3), m_iPushSteps);
		PrintFormat("LBR_BOOST_REGRESSION correction_m=%1 local=%2 dv_mph=%3 pass=%4 leg=\"%5\" x=%6 mph=%7 steering=%8 steps=%9 " + boost,
			distance.ToString(-1, 3), local, dvMph.ToString(-1, 2), m_iPass, leg.m_sName, x.ToString(-1, 1), mph.ToString(-1, 1), m_fSteering.ToString(-1, 2), steps);
	}

	protected void PrintTally(string kind, LBR_BoostRegressionTally tally)
	{
		float rate = tally.LargePerMinute();
		PrintFormat("LBR_BOOST_REGRESSION total kind=%1 seconds=%2 corrections=%3 large=%4 large_per_minute=%5 max_m=%6",
			kind, tally.m_fSeconds.ToString(-1, 1), tally.m_iCorrections, tally.m_iLarge, rate.ToString(-1, 1), tally.m_fMaxShift.ToString(-1, 3));
	}

	protected void FinishRun()
	{
		PrintTally("boosted", m_Boosted);
		PrintTally("plain", m_Plain);
		float fps = m_iFrames / Math.Max(m_fDriveTime, 0.001);
		string reason;
		// Slow frames change how the client steps physics, so such a run measures nothing.
		if (fps < 50)
			reason = "client_fps_" + fps.ToString(-1, 0) + "_below_50";
		else if (m_iSteps == 0)
			reason = "no_physics_steps_observed";
		else if (!Replication.IsClient())
			reason = "needs_a_dedicated_server";
		else if (m_Boosted.LargePerMinute() > m_fLargePerMinute)
			reason = "boosted_large_per_minute_" + m_Boosted.LargePerMinute().ToString(-1, 1);
		Finish(reason, fps);
	}

	protected void Finish(string reason, float fps = 0)
	{
		if (m_bFinished)
			return;
		m_bFinished = true;
		string result = "PASS";
		if (!reason.IsEmpty())
			result = "FAIL";
		float rtt = m_fRttSum / Math.Max(m_iRttSamples, 1);
		PrintFormat("LBR_BOOST_REGRESSION result=%1 reason=%2 fps=%3 rtt_ms=%4", result, reason, fps.ToString(-1, 0), rtt.ToString(-1, 1));
	}
}

modded class LBR_BoostComponent
{
	protected LBR_BoostRegressionComponent m_LBR_RegressionTest;
	protected LBR_BoostRegressionComponent m_LBR_GearTest;

	void LBR_WatchSteps(LBR_BoostRegressionComponent test)
	{
		m_LBR_RegressionTest = test;
		LBR_WatchGears(test);
		SetEventMask(GetOwner(), EntityEvent.POSTFRAME);
	}

	void LBR_WatchGears(LBR_BoostRegressionComponent test)
	{
		m_LBR_GearTest = test;
		SetEventMask(GetOwner(), EntityEvent.SIMULATE);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (m_LBR_GearTest)
		{
			m_LBR_GearTest.LogGear(owner);
			m_LBR_GearTest.LogSlip(owner);
			m_LBR_GearTest.LogPush(owner);
			m_LBR_GearTest.CountStep(owner);
		}
		if (m_LBR_RegressionTest)
			m_LBR_RegressionTest.OnCarSimulate(owner);
		super.EOnSimulate(owner, timeSlice);
		// Released boost turns this event off; its release step does nothing more when repeated.
		if (m_LBR_GearTest)
			SetEventMask(owner, EntityEvent.SIMULATE);
	}

	override protected void ShiftGears(InputManager input, VehicleWheeledSimulation simulation, int gear, vector velocity)
	{
		float before = input.GetActionValue("CarShift");
		super.ShiftGears(input, simulation, gear, velocity);
		float shift = input.GetActionValue("CarShift");
		if (m_LBR_GearTest && shift != 0 && shift != before)
			m_LBR_GearTest.LogShiftInput(GetOwner(), shift);
	}

	// The speed the push adds this step, as ApplyWheelBoost spreads it over the drive wheels.
	override protected void ApplyWheelBoost(VehicleWheeledSimulation simulation, Physics physics, vector pose[4], vector forward, float deltaSpeed, float fraction, bool bodyBoost)
	{
		super.ApplyWheelBoost(simulation, physics, pose, forward, deltaSpeed, fraction, bodyBoost);
		if (!m_LBR_GearTest)
			return;
		float push = deltaSpeed * fraction;
		if (!bodyBoost)
			push *= Math.Clamp((90 - Math.AbsFloat(m_fForwardPitch)) / 45, 0, 1);
		if (!bodyBoost && (m_bRequireWheelContact || simulation.HasAnyGroundContact()))
		{
			float pushed;
			foreach (int wheel : m_aDriveWheels)
			{
				if (!m_bRequireWheelContact || simulation.WheelHasContact(wheel))
					pushed++;
			}
			push *= pushed / Math.Max(m_aDriveWheels.Count(), 1);
		}
		m_LBR_GearTest.AddPush(push / LBR_BoostRegressionComponent.MPH);
	}

	override void EOnPostFrame(IEntity owner, float timeSlice)
	{
		if (m_LBR_RegressionTest)
			m_LBR_RegressionTest.OnCarPostFrame(owner, timeSlice);
	}

	bool LBR_IsRunning()
	{
		return m_bRunning;
	}

	bool LBR_IsWaitingForRecharge()
	{
		return m_bWaitingForRecharge;
	}

	string LBR_DescribeBoost()
	{
		return string.Format("held=%1 age=%2 supply=%3 waiting=%4 engine=%5", m_bHeld, m_fBoostAge.ToString(-1, 2), m_fSupply.ToString(-1, 2), m_bWaitingForRecharge, m_bEngineBoosted);
	}
}

modded class SCR_PlayerController
{
	override void LBR_UpdateBoostInput(LBR_BoostComponent boost, float timeSlice)
	{
		LBR_BoostRegressionComponent.DriveCar(boost.GetOwner(), timeSlice);
		super.LBR_UpdateBoostInput(boost, timeSlice);
	}
}

// The injected Lift, Boost, Race fixtures mod FuelConsumptionSystem. This system also runs on every peer before VehiclePostSimulationSystem.
modded class SCR_DeployableSpawnPointSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(ESystemPoint.PostSimulatePhysics);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == ESystemPoint.PostSimulatePhysics)
			LBR_BoostRegressionComponent.ReadStep();
		else
			super.OnUpdatePoint(args);
	}
}
