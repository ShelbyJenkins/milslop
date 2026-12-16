[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race/Testing", description: "Drives the named car through a donut and a grip turn with keyboard-style inputs and logs a scorecard. Play the world to run it: the local player becomes the driver.")]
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
// rates of the car.
class LBR_DriftBenchComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Entity name of the car with LBR_BoostComponent to drive.")]
	protected string m_sCar;

	protected static const int DONUT = 0;
	protected static const int GRIP = 1;

	protected static const int SETTLE = 0;
	protected static const int RUNUP = 1;
	protected static const int ACT = 2;

	// Manoeuvre timing and scoring bands.
	protected static const float SETTLE_SECONDS = 2.5;
	protected static const float DONUT_SECONDS = 12;
	protected static const float DONUT_SCORED_FROM = 4;
	protected static const float GRIP_SECONDS = 2.5;
	protected static const float STRAIGHT_ANGLE = 5;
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

	// Car motion.
	protected bool m_bMotionValid;
	protected float m_fHeading;
	protected float m_fCourse;
	protected float m_fYawRate;
	protected float m_fSlide;
	protected float m_fLateralG;
	protected float m_fKmh;
	protected float m_fSpin;

	protected int m_iTest = -1;
	protected int m_iPhase;
	protected float m_fPhaseTime;
	protected int m_iYawSign = 1;

	protected ref LBR_DriftBenchStat m_SpinStat;
	protected ref LBR_DriftBenchStat m_YawStat;
	protected ref LBR_DriftBenchStat m_KmhStat;
	protected ref array<float> m_aTrackX = {};
	protected ref array<float> m_aTrackZ = {};
	protected ref array<float> m_aYawTrace = {};
	protected ref array<float> m_aYawTraceTime = {};
	protected float m_fSignedYaw;
	protected float m_fEntryKmh;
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
		m_fDriveTime += timeSlice;
		m_iFrames++;
		Measure(timeSlice);
		m_fPhaseTime += timeSlice;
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
		m_fPhaseTime = 0;
		m_iSteerKey = 0;
		m_bMotionValid = false;
		m_fYawRate = 0;
		m_fLateralG = 0;
		m_SpinStat = new LBR_DriftBenchStat();
		m_YawStat = new LBR_DriftBenchStat();
		m_KmhStat = new LBR_DriftBenchStat();
		m_aTrackX.Clear();
		m_aTrackZ.Clear();
		m_aYawTrace.Clear();
		m_aYawTraceTime.Clear();
		m_fSignedYaw = 0;
		m_CorneringStat = new LBR_DriftBenchStat();
		m_fGripSlide = 0;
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
		else
			RunGrip(spec, timeSlice);
	}

	protected void BeginAct()
	{
		m_iPhase = ACT;
		m_fPhaseTime = 0;
		m_fEntryKmh = m_fKmh;
	}

	protected void RunDonut(LBR_DriftBenchTest spec, float timeSlice)
	{
		m_bThrottleKey = true;
		m_bBoostKey = true;
		m_iSteerKey = 1;
		if (m_fPhaseTime >= DONUT_SCORED_FROM)
		{
			m_YawStat.Add(Math.AbsFloat(m_fYawRate), timeSlice);
			m_KmhStat.Add(m_fKmh, timeSlice);
			m_SpinStat.Add(m_fSpin, timeSlice);
			m_fSignedYaw += m_fYawRate * timeSlice;
			vector origin = m_Car.GetOrigin();
			m_aTrackX.Insert(origin[0]);
			m_aTrackZ.Insert(origin[2]);
		}
		if (m_fPhaseTime < DONUT_SECONDS)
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

	protected void RunGrip(LBR_DriftBenchTest spec, float timeSlice)
	{
		m_bThrottleKey = true;
		m_iSteerKey = m_iYawSign;
		m_aYawTrace.Insert(Math.AbsFloat(m_fYawRate));
		m_aYawTraceTime.Insert(m_fPhaseTime);
		m_YawStat.Add(Math.AbsFloat(m_fYawRate), timeSlice);
		float slide = Math.AbsFloat(m_fSlide);
		// Cornering force counts only while the tail stays in line.
		if (slide < 2 * STRAIGHT_ANGLE)
			m_CorneringStat.Add(Math.AbsFloat(m_fLateralG), timeSlice);
		m_fGripSlide = Math.Max(m_fGripSlide, slide);
		if (m_fPhaseTime < GRIP_SECONDS)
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
