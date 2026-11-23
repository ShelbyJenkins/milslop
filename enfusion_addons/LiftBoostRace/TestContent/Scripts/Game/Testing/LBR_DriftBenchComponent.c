[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race/Testing", description: "Drives the named car through drift manoeuvres with keyboard-style inputs and logs a scorecard. Play the world to run it: the local player becomes the driver.")]
class LBR_DriftBenchComponentClass : ScriptComponentClass {}

class LBR_DriftBenchTest
{
	string m_sName;
	int m_iKind;
	float m_fEntryKmh;

	void LBR_DriftBenchTest(string name, int kind, float entryKmh)
	{
		m_sName = name;
		m_iKind = kind;
		m_fEntryKmh = entryKmh;
	}
}

// Time-weighted mean, spread and peak of one measured value.
class LBR_DriftBenchStat
{
	float m_fTime;
	float m_fSum;
	float m_fSumSq;
	float m_fMax = -1000000;

	void Add(float value, float timeSlice)
	{
		m_fTime += timeSlice;
		m_fSum += value * timeSlice;
		m_fSumSq += value * value * timeSlice;
		m_fMax = Math.Max(m_fMax, value);
	}

	float Mean()
	{
		return m_fSum / Math.Max(m_fTime, 0.001);
	}

	float Spread()
	{
		float mean = Mean();
		return Math.Sqrt(Math.Max(0, m_fSumSq / Math.Max(m_fTime, 0.001) - mean * mean));
	}
}

// The driver only has what a keyboard gives: W, boost and the two steering keys, each fully down or up.
// Scripted input is analog, so the steering keys are turned into a wheel angle with the keyboard steering
// rates of the car. Slide angles are positive with the tail out of the turn.
class LBR_DriftBenchComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Entity name of the car with LBR_BoostComponent to drive.")]
	protected string m_sCar;

	protected static const int DONUT = 0;
	protected static const int DRIFT = 1;
	protected static const int SWITCH = 2;
	protected static const int GRIP = 3;

	protected static const int SETTLE = 0;
	protected static const int RUNUP = 1;
	protected static const int ACT = 2;

	// Keyboard driver.
	protected static const float REACTION = 0.2;
	protected static const float KEY_INTERVAL = 0.08;
	protected static const float TARGET_ANGLE = 30;
	protected static const float STEER_GAIN = 0.8;
	protected static const float STEER_RATE_GAIN = 0.25;
	protected static const float STEER_DEADBAND = 3;
	// The driver stops steering into the turn once the car yaws faster than a turn of this many g needs.
	protected static const float TURN_IN_G = 1;

	// Manoeuvre timing and scoring bands.
	protected static const float SETTLE_SECONDS = 2.5;
	protected static const float DONUT_SECONDS = 12;
	protected static const float DONUT_SCORED_FROM = 4;
	protected static const float ONSET_ANGLE = 15;
	protected static const float ONSET_LIMIT = 2.5;
	protected static const float HOLD_SECONDS = 6;
	protected static const float SWITCH_HOLD_SECONDS = 2.5;
	protected static const float SWITCH_SECONDS = 3;
	protected static const float EXIT_SECONDS = 3;
	protected static const float GRIP_SECONDS = 2.5;
	protected static const float BAND_MIN = 15;
	protected static const float BAND_MAX = 45;
	protected static const float SPIN_ANGLE = 100;
	protected static const float STRAIGHT_ANGLE = 5;
	protected static const float STRAIGHT_SECONDS = 0.75;
	protected static const float MIN_SLIDE_SPEED = 2;
	protected static const float RATE_SMOOTHING = 0.1;
	// The test terrain is 256 m square with no ground beyond it.
	protected static const float EDGE = 14;
	protected static const float NO_LIMIT = 1000000;

	protected ref array<ref LBR_DriftBenchTest> m_aTests = {};
	protected IEntity m_Car;
	protected IEntity m_Driver;
	protected CarControllerComponent m_Controller;
	protected VehicleWheeledSimulation m_Simulation;
	protected LBR_BoostComponent m_Boost;
	protected ref Curve m_SteerAway = new Curve();
	protected ref Curve m_SteerBack = new Curve();
	protected float m_fLock;
	protected float m_fClock;
	protected float m_fDriveTime;
	protected int m_iFrames;
	protected static LBR_DriftBenchComponent s_Driver;

	// Keys held this frame, and the wheel angle the steering keys have reached [deg, positive steering input].
	protected bool m_bThrottleKey;
	protected bool m_bShiftKey;
	protected bool m_bBoostKey;
	protected bool m_bHandbrakeKey;
	protected int m_iSteerKey;
	protected float m_fWheel;

	// Car motion; slide and its rate are signed by heading, not by turn.
	protected bool m_bMotionValid;
	protected float m_fHeading;
	protected float m_fCourse;
	protected float m_fYawRate;
	protected float m_fSlide;
	protected float m_fSlideRate;
	protected float m_fLateralG;
	protected float m_fKmh;
	protected float m_fSpin;

	protected int m_iTest = -1;
	protected int m_iPhase;
	protected int m_iStep;
	protected float m_fPhaseTime;
	protected float m_fStepTime;
	// Steering key of the current turn, and the yaw direction a positive steering key gives.
	protected int m_iTurn = 1;
	protected int m_iYawSign = 1;

	protected ref array<float> m_aSeenTime = {};
	protected ref array<float> m_aSeenSlide = {};
	protected ref array<float> m_aSeenRate = {};
	protected ref array<float> m_aSeenYaw = {};
	protected float m_fKeyTime;

	protected ref LBR_DriftBenchStat m_SlideStat;
	protected ref LBR_DriftBenchStat m_SpinStat;
	protected ref LBR_DriftBenchStat m_YawStat;
	protected ref LBR_DriftBenchStat m_KmhStat;
	protected ref array<float> m_aTrackX = {};
	protected ref array<float> m_aTrackZ = {};
	protected ref array<float> m_aYawTrace = {};
	protected ref array<float> m_aYawTraceTime = {};
	protected float m_fSignedYaw;
	protected float m_fEntryKmh;
	protected int m_iEntryGear;
	protected float m_fOnset;
	protected float m_fSnap;
	protected float m_fHoldTime;
	protected float m_fBandTime;
	protected float m_fLockTime;
	protected float m_fHoldStartKmh;
	protected float m_fHoldEndKmh;
	protected bool m_bSpun;
	protected float m_fExit;
	protected float m_fCatch;
	protected float m_fOvershoot;
	protected float m_fSwitch;
	protected ref LBR_DriftBenchStat m_CorneringStat;
	protected float m_fGripSlide;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient())
			return;
		if (System.IsConsoleApp())
		{
			Finish("needs_a_hosting_player");
			return;
		}
		if (m_sCar.IsEmpty())
		{
			Finish("no_car_name");
			return;
		}
		m_aTests.Insert(new LBR_DriftBenchTest("donut", DONUT, 0));
		m_aTests.Insert(new LBR_DriftBenchTest("drift 40", DRIFT, 40));
		m_aTests.Insert(new LBR_DriftBenchTest("drift 85", DRIFT, 85));
		m_aTests.Insert(new LBR_DriftBenchTest("switch 85", SWITCH, 85));
		m_aTests.Insert(new LBR_DriftBenchTest("grip 50", GRIP, 50));
		owner.SetFlags(EntityFlags.ACTIVE, true);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fClock += timeSlice;
		Seat();
	}

	static void DriveCar(IEntity car, float timeSlice)
	{
		if (s_Driver && s_Driver.m_Car == car)
			s_Driver.Tick(timeSlice);
	}

	protected void Tick(float timeSlice)
	{
		m_fClock += timeSlice;
		m_fDriveTime += timeSlice;
		m_iFrames++;
		Measure(timeSlice);
		m_fPhaseTime += timeSlice;
		m_fStepTime += timeSlice;
		Drive(timeSlice);
		if (s_Driver == this)
			PressKeys(timeSlice);
	}

	protected void Finish(string reason = "")
	{
		if (s_Driver == this)
			s_Driver = null;
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		if (reason.IsEmpty())
			Print("LBR_DRIFT_BENCH event=done");
		else
			Print("LBR_DRIFT_BENCH event=failed reason=" + reason, LogLevel.ERROR);
	}

	override void OnDelete(IEntity owner)
	{
		if (s_Driver == this)
			s_Driver = null;
		super.OnDelete(owner);
	}

	protected void Seat()
	{
		if (m_fClock > 60)
		{
			Finish("no_driver");
			return;
		}
		if (s_Driver)
		{
			Finish("multiple_benchmarks");
			return;
		}
		PlayerController player = GetGame().GetPlayerController();
		if (!player || m_fClock < 3)
			return;
		if (!m_Car)
		{
			m_Car = GetGame().GetWorld().FindEntityByName(m_sCar);
			if (!m_Car)
			{
				Finish("no_car_named_" + m_sCar);
				return;
			}
			m_Controller = CarControllerComponent.Cast(m_Car.FindComponent(CarControllerComponent));
			m_Boost = LBR_BoostComponent.Cast(m_Car.FindComponent(LBR_BoostComponent));
		}
		if (!m_Controller || !m_Boost)
		{
			Finish("car_has_no_boost");
			return;
		}
		m_Simulation = m_Controller.GetSimulation();
		if (!m_Simulation || !m_Simulation.IsValid() || !m_Car.GetPhysics())
			return;
		if (!m_Driver)
		{
			PilotCompartmentSlot pilotSeat = m_Controller.GetPilotCompartmentSlot();
			if (pilotSeat)
				m_Driver = pilotSeat.GetOccupant();
		}
		if (!m_Driver)
		{
			EntitySpawnParams spawn = new EntitySpawnParams();
			spawn.TransformMode = ETransformMode.WORLD;
			spawn.Transform[3] = m_Car.GetOrigin() + m_Car.GetTransformAxis(0) * 3;
			m_Driver = GetGame().SpawnEntityPrefab(Resource.Load("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et"), GetGame().GetWorld(), spawn);
			return;
		}
		if (player.GetControlledEntity() != m_Driver && GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(m_Driver) > 0)
		{
			Finish("car_has_another_player");
			return;
		}
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Driver.FindComponent(SCR_CompartmentAccessComponent));
		if (!access || (!access.IsInCompartment() && !access.MoveInVehicle(m_Car, ECompartmentType.PILOT)))
			return;
		if (player.GetControlledEntity() != m_Driver)
			player.SetControlledEntity(m_Driver);
		if (!ReadSteering())
		{
			Finish("no_keyboard_steering_rates");
			return;
		}
		m_Controller.SetPersistentHandBrake(false);
		m_Controller.ForceStartEngine();
		Print(string.Format("LBR_DRIFT_BENCH event=seated car=%1 lock=%2 mass=%3", m_sCar, m_fLock, m_Car.GetPhysics().GetMass()));
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		s_Driver = this;
		StartTest(0);
	}

	// Keyboard steering rates [km/h, deg/s] and the steering lock, as authored on the car.
	protected bool ReadSteering()
	{
		BaseContainer controllerSource = m_Controller.GetComponentSource(m_Car);
		if (!controllerSource)
			return false;
		controllerSource.Get("SteeringForwardSpeed", m_SteerAway);
		controllerSource.Get("SteeringBackwardSpeed", m_SteerBack);
		BaseContainer simulationSource = m_Simulation.GetComponentSource(m_Car);
		BaseContainer wheeled;
		if (simulationSource)
			wheeled = simulationSource.GetObject("Simulation");
		BaseContainerList axles;
		if (wheeled)
			axles = wheeled.GetObjectArray("Axles");
		if (axles)
		{
			for (int axle = 0; axle < axles.Count(); axle++)
			{
				BaseContainer suspension = axles.Get(axle).GetObject("Suspension");
				float angle;
				if (suspension && suspension.Get("MaxSteeringAngle", angle))
					m_fLock = Math.Max(m_fLock, angle);
			}
		}
		return m_fLock > 0 && !m_SteerAway.IsEmpty() && !m_SteerBack.IsEmpty();
	}

	protected float CurveValue(Curve curve, float x)
	{
		int count = curve.Count();
		vector previous = curve[0];
		if (x <= previous[0])
			return previous[1];
		for (int point = 1; point < count; point++)
		{
			vector next = curve[point];
			if (x <= next[0])
				return previous[1] + (next[1] - previous[1]) * (x - previous[0]) / Math.Max(next[0] - previous[0], 0.001);
			previous = next;
		}
		return previous[1];
	}

	protected float Wrap(float degrees)
	{
		while (degrees > 180)
			degrees -= 360;
		while (degrees < -180)
			degrees += 360;
		return degrees;
	}

	protected void StartTest(int test)
	{
		m_iTest = test;
		if (test >= m_aTests.Count())
		{
			float fps = m_iFrames / Math.Max(m_fDriveTime, 0.001);
			Info("bench", "average FPS", fps, 1);
			if (fps < 50)
				Finish("average_fps_" + Number(fps, 1) + "_below_50");
			else
				Finish();
			return;
		}
		LBR_DriftBenchTest spec = m_aTests[test];
		vector position = "60 0 200";
		float heading = 90;
		if (spec.m_iKind == DONUT)
		{
			position = "128 0 128";
			heading = 0;
		}
		// The switch turns both ways, so it runs along the diagonal.
		if (spec.m_iKind == SWITCH)
		{
			position = "30 0 30";
			heading = 45;
		}
		vector transform[4];
		Math3D.AnglesToMatrix(Vector(heading, 0, 0), transform);
		position[1] = m_Car.GetWorld().GetSurfaceY(position[0], position[2]) + 0.1;
		transform[3] = position;
		m_Car.SetWorldTransform(transform);
		Physics physics = m_Car.GetPhysics();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		physics.SetActive(ActiveState.ACTIVE);

		m_iPhase = SETTLE;
		m_iStep = 0;
		m_fPhaseTime = 0;
		m_fStepTime = 0;
		// Turns run clockwise from the start, toward the open side of the test ground.
		m_iTurn = 1;
		if (spec.m_iKind != DONUT)
			m_iTurn = m_iYawSign;
		m_iSteerKey = 0;
		m_bMotionValid = false;
		m_fYawRate = 0;
		m_fSlideRate = 0;
		m_fLateralG = 0;
		m_fKeyTime = 0;
		m_aSeenTime.Clear();
		m_aSeenSlide.Clear();
		m_aSeenRate.Clear();
		m_aSeenYaw.Clear();
		m_SlideStat = new LBR_DriftBenchStat();
		m_SpinStat = new LBR_DriftBenchStat();
		m_YawStat = new LBR_DriftBenchStat();
		m_KmhStat = new LBR_DriftBenchStat();
		m_aTrackX.Clear();
		m_aTrackZ.Clear();
		m_aYawTrace.Clear();
		m_aYawTraceTime.Clear();
		m_fSignedYaw = 0;
		m_fOnset = -1;
		m_fSnap = 0;
		m_fHoldTime = 0;
		m_fBandTime = 0;
		m_fLockTime = 0;
		m_fHoldStartKmh = 0;
		m_fHoldEndKmh = 0;
		m_bSpun = false;
		m_fExit = -1;
		m_fCatch = 0;
		m_fOvershoot = 0;
		m_fSwitch = -1;
		m_CorneringStat = new LBR_DriftBenchStat();
		m_fGripSlide = 0;
		Print(string.Format("LBR_DRIFT_BENCH event=test name=%1", spec.m_sName));
	}

	protected void StartStep(int step)
	{
		m_iStep = step;
		m_fStepTime = 0;
	}

	protected void Measure(float timeSlice)
	{
		vector forward = m_Car.GetTransformAxis(2);
		forward[1] = 0;
		forward.Normalize();
		vector velocity = m_Car.GetPhysics().GetVelocity();
		velocity[1] = 0;
		float speed = velocity.Length();
		float heading = Math.Atan2(forward[0], forward[2]) * Math.RAD2DEG;
		float course = heading;
		if (speed > MIN_SLIDE_SPEED)
			course = Math.Atan2(velocity[0], velocity[2]) * Math.RAD2DEG;
		float slide = Wrap(heading - course);
		if (m_bMotionValid)
		{
			float step = Math.Max(timeSlice, 0.001);
			float blend = Math.Min(1, timeSlice / RATE_SMOOTHING);
			m_fYawRate += (Wrap(heading - m_fHeading) / step - m_fYawRate) * blend;
			m_fSlideRate += (Wrap(slide - m_fSlide) / step - m_fSlideRate) * blend;
			m_fLateralG += (Wrap(course - m_fCourse) / step * Math.DEG2RAD * speed / 9.81 - m_fLateralG) * blend;
		}
		m_fHeading = heading;
		m_fCourse = course;
		m_fSlide = slide;
		m_fKmh = speed * 3.6;
		m_bMotionValid = true;

		// Fastest tyre surface over the ground it covers; the driven wheels set it.
		m_fSpin = 0;
		for (int wheel = 0; wheel < m_Simulation.WheelCount(); wheel++)
		{
			float surface = Math.AbsFloat(m_Simulation.WheelGetRPM(wheel)) * Math.PI / 30 * m_Simulation.WheelGetRadiusState(wheel);
			float ground = Math.AbsFloat(vector.Dot(m_Simulation.WheelGetVelocityWS(wheel), forward));
			m_fSpin = Math.Max(m_fSpin, (surface - ground) / Math.Max(ground, 1));
		}
	}

	protected void Drive(float timeSlice)
	{
		LBR_DriftBenchTest spec = m_aTests[m_iTest];
		m_bThrottleKey = false;
		m_bShiftKey = false;
		m_bBoostKey = false;
		m_bHandbrakeKey = false;
		vector origin = m_Car.GetOrigin();
		if (m_iPhase != SETTLE && (origin[0] < EDGE || origin[0] > 256 - EDGE || origin[2] < EDGE || origin[2] > 256 - EDGE))
		{
			RowMissing(spec.m_sName, "stayed on the test ground", "yes");
			StartTest(m_iTest + 1);
			return;
		}
		if (m_iPhase == SETTLE)
		{
			m_bHandbrakeKey = true;
			// A standing car does not centre its wheel, so the steering keys straighten it.
			m_iSteerKey = 0;
			if (m_fWheel > 1)
				m_iSteerKey = -1;
			else if (m_fWheel < -1)
				m_iSteerKey = 1;
			bool engineRunning = m_Simulation.EngineIsOn();
			if (!engineRunning && m_fPhaseTime > 20)
				Finish("engine_not_running");
			bool charged = m_Boost.GetSupplyFraction() >= 0.99 || m_fPhaseTime > 20;
			if (m_fPhaseTime < SETTLE_SECONDS || !charged || !engineRunning)
				return;
			m_iPhase = RUNUP;
			m_fPhaseTime = 0;
			if (spec.m_iKind == DONUT)
				BeginAct();
			return;
		}
		if (m_iPhase == RUNUP)
		{
			m_bThrottleKey = true;
			m_bShiftKey = true;
			m_iSteerKey = 0;
			if (m_fKmh >= spec.m_fEntryKmh)
			{
				BeginAct();
			}
			else if (m_fPhaseTime > 25)
			{
				RowMissing(spec.m_sName, "reached the entry speed", "yes");
				StartTest(m_iTest + 1);
			}
			return;
		}
		if (spec.m_iKind == DONUT)
			RunDonut(spec, timeSlice);
		else if (spec.m_iKind == DRIFT)
			RunDrift(spec, timeSlice);
		else if (spec.m_iKind == SWITCH)
			RunSwitch(spec, timeSlice);
		else
			RunGrip(spec, timeSlice);
	}

	protected void BeginAct()
	{
		m_iPhase = ACT;
		m_fPhaseTime = 0;
		StartStep(0);
		m_fEntryKmh = m_fKmh;
		m_iEntryGear = m_Simulation.GetGear();
	}

	protected void RunDonut(LBR_DriftBenchTest spec, float timeSlice)
	{
		m_bThrottleKey = true;
		m_bBoostKey = true;
		m_iSteerKey = 1;
		if (m_fStepTime >= DONUT_SCORED_FROM)
		{
			m_YawStat.Add(Math.AbsFloat(m_fYawRate), timeSlice);
			m_KmhStat.Add(m_fKmh, timeSlice);
			m_SpinStat.Add(m_fSpin, timeSlice);
			m_fSignedYaw += m_fYawRate * timeSlice;
			vector origin = m_Car.GetOrigin();
			m_aTrackX.Insert(origin[0]);
			m_aTrackZ.Insert(origin[2]);
		}
		if (m_fStepTime < DONUT_SECONDS)
			return;
		if (m_fSignedYaw < 0)
			m_iYawSign = -1;
		// Distance of each track point from the middle of the track: a circle keeps it constant.
		float middleX;
		float middleZ;
		int points = m_aTrackX.Count();
		for (int sum = 0; sum < points; sum++)
		{
			middleX += m_aTrackX[sum] / points;
			middleZ += m_aTrackZ[sum] / points;
		}
		LBR_DriftBenchStat radius = new LBR_DriftBenchStat();
		for (int point = 0; point < points; point++)
			radius.Add(vector.Distance(Vector(m_aTrackX[point], 0, m_aTrackZ[point]), Vector(middleX, 0, middleZ)), 1);
		Row(spec.m_sName, "rotation deg/s", m_YawStat.Mean(), 0, 60, NO_LIMIT);
		Row(spec.m_sName, "rotation unsteadiness %", 100 * m_YawStat.Spread() / Math.Max(m_YawStat.Mean(), 0.001), 0, -NO_LIMIT, 15);
		Row(spec.m_sName, "circle radius m", radius.Mean(), 1, -NO_LIMIT, 10);
		Row(spec.m_sName, "circle roundness error %", 100 * radius.Spread() / Math.Max(radius.Mean(), 0.001), 0, -NO_LIMIT, 20);
		Info(spec.m_sName, "speed km/h", m_KmhStat.Mean(), 0);
		Info(spec.m_sName, "wheelspin x", 1 + m_SpinStat.Mean(), 1);
		StartTest(m_iTest + 1);
	}

	// Scores the opening of a slide and how well the keyboard driver holds it. Returns true once the hold is over.
	protected bool HoldSlide(float timeSlice, float seconds)
	{
		float slide = m_fSlide * m_iTurn * m_iYawSign;
		float rate = m_fSlideRate * m_iTurn * m_iYawSign;
		PressSlideKeys(timeSlice, TARGET_ANGLE, true);
		m_fSnap = Math.Max(m_fSnap, rate);
		if (m_fOnset < 0 && slide >= ONSET_ANGLE)
			m_fOnset = m_fStepTime;
		if (Math.AbsFloat(slide) > SPIN_ANGLE)
		{
			m_bSpun = true;
			return true;
		}
		// With no slide there is nothing to hold.
		if (m_fOnset < 0)
			return m_fStepTime >= ONSET_LIMIT;
		if (m_fHoldTime == 0)
			m_fHoldStartKmh = m_fKmh;
		m_fHoldTime += timeSlice;
		m_fHoldEndKmh = m_fKmh;
		if (slide >= BAND_MIN && slide <= BAND_MAX)
			m_fBandTime += timeSlice;
		if (m_fWheel * m_iTurn <= -0.98 * m_fLock)
			m_fLockTime += timeSlice;
		m_SlideStat.Add(slide, timeSlice);
		m_SpinStat.Add(m_fSpin, timeSlice);
		return m_fHoldTime >= seconds;
	}

	protected void HoldRows(LBR_DriftBenchTest spec)
	{
		Info(spec.m_sName, "entry km/h", m_fEntryKmh, 0);
		Info(spec.m_sName, "entry gear", m_iEntryGear - 1, 0);
		if (m_fOnset < 0)
		{
			RowMissing(spec.m_sName, "slide starts after s", "0.3 to 1.2");
			return;
		}
		Row(spec.m_sName, "slide starts after s", m_fOnset, 2, 0.3, 1.2);
		Row(spec.m_sName, "slide opens at deg/s", m_fSnap, 0, -NO_LIMIT, 70);
		Row(spec.m_sName, "spins", Spins(), 0, -NO_LIMIT, 0);
		if (m_fHoldTime <= 0)
			return;
		Row(spec.m_sName, "time held at 15-45 deg %", 100 * m_fBandTime / m_fHoldTime, 0, 85, NO_LIMIT);
		Row(spec.m_sName, "wobble deg", m_SlideStat.Spread(), 1, -NO_LIMIT, 7);
		Row(spec.m_sName, "widest angle deg", m_SlideStat.m_fMax, 0, -NO_LIMIT, 50);
		Row(spec.m_sName, "time at full opposite lock %", 100 * m_fLockTime / m_fHoldTime, 0, -NO_LIMIT, 30);
		Row(spec.m_sName, "speed kept %", 100 * m_fHoldEndKmh / Math.Max(m_fHoldStartKmh, 1), 0, 75, NO_LIMIT);
		Info(spec.m_sName, "wheelspin x", 1 + m_SpinStat.Mean(), 1);
	}

	protected void RunDrift(LBR_DriftBenchTest spec, float timeSlice)
	{
		if (m_iStep == 0)
		{
			if (!HoldSlide(timeSlice, HOLD_SECONDS))
				return;
			HoldRows(spec);
			if (m_bSpun || m_fOnset < 0)
			{
				StartTest(m_iTest + 1);
				return;
			}
			StartStep(1);
			return;
		}
		float slide = m_fSlide * m_iTurn * m_iYawSign;
		PressSlideKeys(timeSlice, 0, false);
		m_fCatch = Math.Max(m_fCatch, -m_fSlideRate * m_iTurn * m_iYawSign);
		m_fOvershoot = Math.Max(m_fOvershoot, -slide);
		if (Math.AbsFloat(slide) >= STRAIGHT_ANGLE)
			m_fExit = -1;
		else if (m_fExit < 0)
			m_fExit = m_fStepTime;
		// A car that has stayed straight needs no more road.
		if (m_fStepTime < EXIT_SECONDS && (m_fExit < 0 || m_fStepTime < m_fExit + STRAIGHT_SECONDS))
			return;
		if (m_fExit < 0)
			RowMissing(spec.m_sName, "straight again after s", "<= 2");
		else
			Row(spec.m_sName, "straight again after s", m_fExit, 2, -NO_LIMIT, 2);
		Row(spec.m_sName, "slide closes at deg/s", m_fCatch, 0, -NO_LIMIT, 70);
		Row(spec.m_sName, "swings back past straight deg", m_fOvershoot, 0, -NO_LIMIT, 8);
		StartTest(m_iTest + 1);
	}

	protected void RunSwitch(LBR_DriftBenchTest spec, float timeSlice)
	{
		if (m_iStep == 0)
		{
			if (!HoldSlide(timeSlice, SWITCH_HOLD_SECONDS))
				return;
			if (m_bSpun || m_fOnset < 0)
			{
				if (m_bSpun)
					Row(spec.m_sName, "spins", 1, 0, -NO_LIMIT, 0);
				else
					RowMissing(spec.m_sName, "slide starts after s", "0.3 to 1.2");
				StartTest(m_iTest + 1);
				return;
			}
			m_iTurn = -m_iTurn;
			m_fHoldTime = 0;
			m_fBandTime = 0;
			m_SlideStat = new LBR_DriftBenchStat();
			StartStep(1);
			return;
		}
		float slide = m_fSlide * m_iTurn * m_iYawSign;
		PressSlideKeys(timeSlice, TARGET_ANGLE, true);
		if (m_fSwitch < 0 && slide >= ONSET_ANGLE)
			m_fSwitch = m_fStepTime;
		if (m_fSwitch >= 0)
		{
			m_fHoldTime += timeSlice;
			m_SlideStat.Add(slide, timeSlice);
			if (slide >= BAND_MIN && slide <= BAND_MAX)
				m_fBandTime += timeSlice;
		}
		if (Math.AbsFloat(slide) > SPIN_ANGLE)
			m_bSpun = true;
		if (m_fStepTime < SWITCH_SECONDS && !m_bSpun)
			return;
		if (m_fSwitch < 0)
		{
			RowMissing(spec.m_sName, "slides the other way after s", "<= 1.6");
		}
		else
		{
			Row(spec.m_sName, "slides the other way after s", m_fSwitch, 2, -NO_LIMIT, 1.6);
			Row(spec.m_sName, "widest angle after deg", m_SlideStat.m_fMax, 0, -NO_LIMIT, 50);
			Row(spec.m_sName, "time held at 15-45 deg after %", 100 * m_fBandTime / Math.Max(m_fHoldTime, 0.001), 0, 80, NO_LIMIT);
		}
		Row(spec.m_sName, "spins", Spins(), 0, -NO_LIMIT, 0);
		StartTest(m_iTest + 1);
	}

	protected void RunGrip(LBR_DriftBenchTest spec, float timeSlice)
	{
		m_bThrottleKey = true;
		m_iSteerKey = m_iTurn;
		m_aYawTrace.Insert(Math.AbsFloat(m_fYawRate));
		m_aYawTraceTime.Insert(m_fStepTime);
		m_YawStat.Add(Math.AbsFloat(m_fYawRate), timeSlice);
		float slide = Math.AbsFloat(m_fSlide);
		// Cornering force counts only while the tail stays in line.
		if (slide < 2 * STRAIGHT_ANGLE)
			m_CorneringStat.Add(Math.AbsFloat(m_fLateralG), timeSlice);
		m_fGripSlide = Math.Max(m_fGripSlide, slide);
		if (m_fStepTime < GRIP_SECONDS)
			return;
		float response = -1;
		for (int point = 0; m_YawStat.m_fMax > 0 && point < m_aYawTrace.Count(); point++)
		{
			if (m_aYawTrace[point] < 0.6 * m_YawStat.m_fMax)
				continue;
			response = m_aYawTraceTime[point];
			break;
		}
		Info(spec.m_sName, "entry km/h", m_fEntryKmh, 0);
		if (response >= 0)
			Row(spec.m_sName, "turns in after s", response, 2, -NO_LIMIT, 0.6);
		else
			RowMissing(spec.m_sName, "turns in after s", "<= 0.60");
		if (m_CorneringStat.m_fTime > 0)
			Row(spec.m_sName, "cornering g", m_CorneringStat.m_fMax, 2, 0.8, NO_LIMIT);
		else
			RowMissing(spec.m_sName, "cornering g", ">= 0.80");
		Row(spec.m_sName, "slide without boost deg", m_fGripSlide, 0, -NO_LIMIT, 6);
		StartTest(m_iTest + 1);
	}

	// Countersteer from delayed measurements, corrected toward the target angle.
	protected void PressSlideKeys(float timeSlice, float target, bool boost)
	{
		m_bThrottleKey = true;
		m_aSeenTime.Insert(m_fClock);
		m_aSeenSlide.Insert(m_fSlide);
		m_aSeenRate.Insert(m_fSlideRate);
		m_aSeenYaw.Insert(m_fYawRate);
		while (m_aSeenTime.Count() > 1 && m_aSeenTime[1] <= m_fClock - REACTION)
		{
			m_aSeenTime.RemoveOrdered(0);
			m_aSeenSlide.RemoveOrdered(0);
			m_aSeenRate.RemoveOrdered(0);
			m_aSeenYaw.RemoveOrdered(0);
		}
		m_fKeyTime -= timeSlice;
		if (m_fKeyTime <= 0)
		{
			m_fKeyTime = KEY_INTERVAL;
			float rate = m_aSeenRate[0] * m_iTurn * m_iYawSign;
			// The driver anticipates: it acts on where the slide will be once its reaction time has passed.
			float slide = m_aSeenSlide[0] * m_iTurn * m_iYawSign + rate * REACTION;
			float wanted = Math.Clamp(-slide - STEER_GAIN * (slide - target) - STEER_RATE_GAIN * rate, -m_fLock, m_fLock);
			float turnRate = TURN_IN_G * 9.81 / Math.Max(m_fKmh / 3.6, 5) * Math.RAD2DEG;
			if (m_aSeenYaw[0] * m_iTurn * m_iYawSign > turnRate)
				wanted = Math.Min(wanted, 0);
			float error = wanted - m_fWheel * m_iTurn;
			m_iSteerKey = 0;
			if (error > STEER_DEADBAND)
				m_iSteerKey = m_iTurn;
			else if (error < -STEER_DEADBAND)
				m_iSteerKey = -m_iTurn;
		}
		m_bBoostKey = boost;
	}

	protected void PressKeys(float timeSlice)
	{
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext("CarContext");
		// With no key the car centres the wheel itself, as it does for a released key; the simulation reports
		// steering with the opposite sign to the input. A held key moves the wheel at its keyboard rate.
		float steering;
		if (m_iSteerKey == 0)
		{
			m_fWheel = -m_Simulation.GetSteering() * m_fLock;
		}
		else
		{
			Curve rates = m_SteerBack;
			if (m_fWheel * m_iSteerKey >= 0)
				rates = m_SteerAway;
			m_fWheel = Math.Clamp(m_fWheel + m_iSteerKey * CurveValue(rates, m_Simulation.GetSpeedKmh()) * timeSlice, -m_fLock, m_fLock);
			steering = m_fWheel / m_fLock;
		}
		input.SetActionValue("CarSteering", steering);
		input.SetActionValue("CarThrust", m_bThrottleKey);
		input.SetActionValue("CarBrake", 0);
		input.SetActionValue("CarHandBrake", m_bHandbrakeKey);
		input.SetActionValue("LBR_Boost", m_bBoostKey);
		// Never written as zero: boost presses this action itself.
		if (m_bShiftKey)
			input.SetActionValue("CarTurbo", 1);
	}

	protected string Number(float value, int decimals)
	{
		if (decimals == 0)
			return Math.Round(value).ToString();
		return value.ToString(-1, decimals);
	}

	protected void Row(string test, string metric, float value, int decimals, float min, float max)
	{
		string target = string.Format("%1 to %2", Number(min, decimals), Number(max, decimals));
		if (min <= -NO_LIMIT)
			target = "<= " + Number(max, decimals);
		else if (max >= NO_LIMIT)
			target = ">= " + Number(min, decimals);
		string mark = "ok";
		if (value < min || value > max)
			mark = "OFF";
		Print(string.Format("LBR_DRIFT_BENCH row|%1|%2|%3|%4|%5", test, metric, Number(value, decimals), target, mark));
	}

	protected float Spins()
	{
		if (m_bSpun)
			return 1;
		return 0;
	}

	protected void RowMissing(string test, string metric, string target)
	{
		Print(string.Format("LBR_DRIFT_BENCH row|%1|%2|never|%3|OFF", test, metric, target));
	}

	protected void Info(string test, string metric, float value, int decimals)
	{
		Print(string.Format("LBR_DRIFT_BENCH row|%1|%2|%3||", test, metric, Number(value, decimals)));
	}
}

modded class SCR_PlayerController
{
	override void LBR_UpdateBoostInput(LBR_BoostComponent boost, float timeSlice)
	{
		LBR_DriftBenchComponent.DriveCar(boost.GetOwner(), timeSlice);
		super.LBR_UpdateBoostInput(boost, timeSlice);
	}
}
