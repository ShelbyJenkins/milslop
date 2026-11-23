[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race/Testing", description: "Drives the named car through acceleration, braking, rough climb, bend and drop tests on the off-road test ground and logs what it measures. Play the world to run it: the local player becomes the driver.")]
class LBR_RallyBenchComponentClass : ScriptComponentClass {}

// One test: stands the car at its start, drives it every frame, then logs its measurements.
// Positions are on Arland, where the off-road test world places its cars.
class LBR_RallyBenchTest
{
	static const float MPH = 1.609344;

	string m_sName;
	protected float m_fTime;

	void Start(IEntity car) {}

	// True once the test is over.
	bool Tick(IEntity car, VehicleWheeledSimulation simulation, float timeSlice) { return true; }

	void Report(LBR_RallyBenchComponent bench) {}

	protected void Place(IEntity car, vector position, vector direction, float height = 0.15)
	{
		vector transform[4];
		Math3D.DirectionAndUpMatrix(direction, vector.Up, transform);
		position[1] = car.GetWorld().GetSurfaceY(position[0], position[2]) + height;
		transform[3] = position;
		car.SetWorldTransform(transform);
		Physics physics = car.GetPhysics();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		physics.SetActive(ActiveState.ACTIVE);
	}

	protected void Press(float steering, float thrust, float brake, bool handbrake = false, bool boost = false)
	{
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext("CarContext");
		input.SetActionValue("CarSteering", steering);
		input.SetActionValue("CarThrust", thrust);
		input.SetActionValue("CarBrake", brake);
		input.SetActionValue("CarHandBrake", handbrake);
		input.SetActionValue("LBR_Boost", boost);
	}

	// Steering toward the point the given distance ahead on a line.
	protected float SteerAlong(IEntity car, vector from, vector direction, float ahead, float limit)
	{
		vector offset = car.GetOrigin() - from;
		offset[1] = 0;
		vector target = direction * (vector.Dot(offset, direction) + ahead) - offset;
		vector local = car.VectorToLocal(target);
		return Math.Clamp(-0.75 * local[0] / Math.Max(8, local[2]), -limit, limit);
	}

	protected float Pitch(IEntity car)
	{
		vector forward = car.GetTransformAxis(2);
		return Math.Atan2(forward[1], Vector(forward[0], 0, forward[2]).Length()) * Math.RAD2DEG;
	}

	protected bool IsFront(VehicleWheeledSimulation simulation, int wheel)
	{
		return simulation.WheelGetPosition(wheel)[2] > 0;
	}

	protected int Grounded(VehicleWheeledSimulation simulation, bool frontOnly = false)
	{
		int grounded;
		for (int wheel = 0; wheel < simulation.WheelCount(); wheel++)
		{
			if (simulation.WheelHasContact(wheel) && (!frontOnly || IsFront(simulation, wheel)))
				grounded++;
		}
		return grounded;
	}
}

// Full throttle from rest along an 800 m dirt straight, then full brake to a stop.
class LBR_RallyBenchStraight : LBR_RallyBenchTest
{
	protected static const float LENGTH = 800;
	protected static const float SETTLE_SECONDS = 1.5;
	protected static const float LAUNCH_SECONDS = 3.5;

	protected bool m_bBoost;
	protected bool m_bRunning;
	protected bool m_bBraking;
	protected float m_fRunTime;
	protected float m_fTopKmh;
	protected ref array<float> m_aMarks = {-1, -1, -1, -1, -1};
	protected float m_fRestPitch;
	protected float m_fNose;
	protected float m_fFrontAir;
	protected vector m_vBrakeFrom;
	protected float m_fBrakeKmh;
	protected float m_fBrakeTime;
	protected float m_fBrakeDistance;
	protected float m_fFrontLock;
	protected float m_fRearLock;

	void LBR_RallyBenchStraight(string name, bool boost)
	{
		m_sName = name;
		m_bBoost = boost;
	}

	override void Start(IEntity car)
	{
		Place(car, "950 0 2750", vector.Right);
	}

	override bool Tick(IEntity car, VehicleWheeledSimulation simulation, float timeSlice)
	{
		m_fTime += timeSlice;
		if (!m_bRunning)
		{
			Press(0, 0, 0);
			if (m_fTime < SETTLE_SECONDS)
				return false;
			m_bRunning = true;
			m_fRestPitch = Pitch(car);
		}
		float kmh = simulation.GetSpeedKmh();
		vector position = car.GetOrigin();
		float steering = SteerAlong(car, "950 0 2750", vector.Right, 30, 0.3);
		if (!m_bBraking)
		{
			m_fRunTime += timeSlice;
			m_fTopKmh = Math.Max(m_fTopKmh, kmh);
			for (int mark = 0; mark < m_aMarks.Count(); mark++)
			{
				if (m_aMarks[mark] < 0 && kmh >= (30 + 10 * mark) * MPH)
					m_aMarks[mark] = m_fRunTime;
			}
			if (m_fRunTime < LAUNCH_SECONDS)
			{
				m_fNose = Math.Max(m_fNose, Pitch(car) - m_fRestPitch);
				if (Grounded(simulation, true) == 0)
					m_fFrontAir += timeSlice;
			}
			Press(steering, 1, 0, false, m_bBoost);
			// Brake where a 0.5 g stop still ends on the straight.
			float speed = kmh / 3.6;
			if (position[0] - 950 + speed * speed / 10 + 40 < LENGTH && m_fRunTime < 60)
				return false;
			m_bBraking = true;
			m_vBrakeFrom = position;
			m_fBrakeKmh = kmh;
		}
		m_fBrakeTime += timeSlice;
		bool frontLocked = true;
		bool rearLocked = true;
		for (int wheel = 0; wheel < simulation.WheelCount(); wheel++)
		{
			if (Math.AbsFloat(simulation.WheelGetRPM(wheel)) < 5)
				continue;
			if (IsFront(simulation, wheel))
				frontLocked = false;
			else
				rearLocked = false;
		}
		if (frontLocked)
			m_fFrontLock += timeSlice;
		if (rearLocked)
			m_fRearLock += timeSlice;
		Press(steering, 0, 1);
		if (kmh >= 3)
			return false;
		m_fBrakeDistance = vector.DistanceXZ(position, m_vBrakeFrom);
		return true;
	}

	override void Report(LBR_RallyBenchComponent bench)
	{
		for (int mark = 0; mark < m_aMarks.Count(); mark++)
		{
			if (m_aMarks[mark] >= 0)
				bench.Info(m_sName, string.Format("0-%1 mph s", 30 + 10 * mark), m_aMarks[mark], 1);
		}
		bench.Info(m_sName, "top speed mph", m_fTopKmh / MPH, 0);
		if (m_bBoost)
		{
			bench.Info(m_sName, "nose lift at launch deg", m_fNose, 1);
			bench.Info(m_sName, "front wheels off ground at launch s", m_fFrontAir, 2);
			return;
		}
		float brakeTime = Math.Max(m_fBrakeTime, 0.001);
		bench.Info(m_sName, "braked from mph", m_fBrakeKmh / MPH, 0);
		bench.Info(m_sName, "stopping distance m", m_fBrakeDistance, 1);
		bench.Info(m_sName, "braking g", m_fBrakeKmh / 3.6 / brakeTime / 9.81, 2);
		bench.Info(m_sName, "front wheels locked %", 100 * m_fFrontLock / brakeTime, 0);
		bench.Info(m_sName, "rear wheels locked %", 100 * m_fRearLock / brakeTime, 0);
	}
}

// Rough climb north along x = 2360 from z = 1750 to the crest at z = 1888, then the jump over the crest.
class LBR_RallyBenchClimb : LBR_RallyBenchTest
{
	protected static const float FROM_Z = 1750;
	protected static const float CREST_Z = 1888;
	protected static const float AFTER_CREST_SECONDS = 3;

	protected float m_fTargetKmh;
	protected float m_fSeconds;
	protected float m_fSpeedSum;
	protected float m_fAllFour;
	protected float m_fAirborne;
	protected float m_fAirRun;
	protected float m_fLongestAir;
	// The wheel sound plays its bottom-out thud when a suspension signal, scaled by the car's sound ranges, passes 0.9,
	// and again only after it fell below 0.2. A muted game has no sound component to scale them, so the bench does.
	protected ref array<ref SCR_NormalizedSignalData> m_aRanges;
	protected ref array<int> m_aSignals = {};
	protected ref array<bool> m_aArmed = {};
	protected int m_iFrontThuds;
	protected int m_iRearThuds;
	protected bool m_bCrested;
	protected float m_fCrestKmh;
	protected float m_fAfterCrest;
	protected float m_fJumpRun;
	protected float m_fJump;
	protected float m_fJumpDistance;
	protected vector m_vJumpFrom;

	// Zero mph drives flat out.
	void LBR_RallyBenchClimb(string name, float mph)
	{
		m_sName = name;
		m_fTargetKmh = mph * MPH;
		if (mph <= 0)
			m_fTargetKmh = 999;
	}

	override void Start(IEntity car)
	{
		Place(car, "2371 0 1718", vector.Forward);
	}

	override bool Tick(IEntity car, VehicleWheeledSimulation simulation, float timeSlice)
	{
		m_fTime += timeSlice;
		float kmh = simulation.GetSpeedKmh();
		Press(SteerAlong(car, "2360 0 1718", vector.Forward, 21, 0.55), Math.Clamp((m_fTargetKmh - kmh) / 6, 0, 1), 0);
		vector position = car.GetOrigin();
		int grounded = Grounded(simulation);
		if (m_bCrested)
		{
			m_fAfterCrest += timeSlice;
			if (grounded > 0)
			{
				m_fJumpRun = 0;
			}
			else
			{
				if (m_fJumpRun == 0)
					m_vJumpFrom = position;
				m_fJumpRun += timeSlice;
				if (m_fJumpRun > m_fJump)
				{
					m_fJump = m_fJumpRun;
					m_fJumpDistance = vector.DistanceXZ(m_vJumpFrom, position);
				}
			}
			return m_fAfterCrest > AFTER_CREST_SECONDS;
		}
		if (position[2] > CREST_Z)
		{
			m_bCrested = true;
			m_fCrestKmh = kmh;
			return false;
		}
		if (position[2] < FROM_Z)
			return m_fTime > 45;
		m_fSeconds += timeSlice;
		m_fSpeedSum += timeSlice * kmh;
		if (grounded == 4)
			m_fAllFour += timeSlice;
		if (grounded == 0)
		{
			m_fAirborne += timeSlice;
			m_fAirRun += timeSlice;
			m_fLongestAir = Math.Max(m_fLongestAir, m_fAirRun);
		}
		else
		{
			m_fAirRun = 0;
		}
		CountThuds(car);
		return m_fTime > 45;
	}

	protected void CountThuds(IEntity car)
	{
		SignalsManagerComponent signals = SignalsManagerComponent.Cast(car.FindComponent(SignalsManagerComponent));
		if (!m_aRanges)
		{
			m_aRanges = {};
			Resource prefab = Resource.Load(car.GetPrefabData().GetPrefabName());
			IEntityComponentSource sound = SCR_BaseContainerTools.FindComponentSource(prefab, SCR_VehicleSoundComponent);
			BaseContainerList ranges;
			if (signals && sound)
				ranges = sound.GetObjectArray("m_aNormalizeSignalData");
			for (int entry = 0; ranges && entry < ranges.Count(); entry++)
			{
				SCR_NormalizedSignalData range = SCR_NormalizedSignalData.Cast(BaseContainerTools.CreateInstanceFromContainer(ranges.Get(entry)));
				int signal = signals.FindSignal(range.m_sSignalName);
				if (signal < 0 || !range.m_sNormalizedSignalName.StartsWith("suspension"))
					continue;
				m_aRanges.Insert(range);
				m_aSignals.Insert(signal);
				m_aArmed.Insert(true);
			}
		}
		foreach (int index, SCR_NormalizedSignalData range : m_aRanges)
		{
			float value = range.GetNormalizedValue(signals.GetSignalValue(m_aSignals[index]));
			if (m_aArmed[index] && value > 0.9)
			{
				m_aArmed[index] = false;
				if (range.m_sNormalizedSignalName.Contains("Front"))
					m_iFrontThuds++;
				else
					m_iRearThuds++;
			}
			else if (value < 0.2)
			{
				m_aArmed[index] = true;
			}
		}
	}

	override void Report(LBR_RallyBenchComponent bench)
	{
		if (!m_bCrested)
		{
			bench.Text(m_sName, "crest", "not reached");
			return;
		}
		float seconds = Math.Max(m_fSeconds, 0.001);
		bench.Info(m_sName, "average speed mph", m_fSpeedSum / seconds / MPH, 0);
		bench.Info(m_sName, "all four tyres down %", 100 * m_fAllFour / seconds, 0);
		bench.Info(m_sName, "all tyres off ground %", 100 * m_fAirborne / seconds, 1);
		bench.Info(m_sName, "longest time off ground s", m_fLongestAir, 2);
		if (!m_aRanges.IsEmpty())
		{
			bench.Info(m_sName, "bottom-out thuds front", m_iFrontThuds, 0);
			bench.Info(m_sName, "bottom-out thuds rear", m_iRearThuds, 0);
		}
		bench.Info(m_sName, "crest speed mph", m_fCrestKmh / MPH, 0);
		bench.Info(m_sName, "crest jump s", m_fJump, 2);
		bench.Info(m_sName, "crest jump m", m_fJumpDistance, 1);
	}
}

// A quarter turn on grass at a held speed with the steering fixed, three times: slide angles vary from run to run.
class LBR_RallyBenchBend : LBR_RallyBenchTest
{
	protected static const int RUNS = 3;
	protected static const float SETTLE_SECONDS = 1.5;
	protected static const float ENTRY_Z = 1710;
	protected static const float STEERING = 0.42;
	protected static const float STEERING_SECONDS = 0.3;

	protected float m_fTargetKmh;
	protected int m_iRun;
	protected bool m_bTurning;
	protected float m_fTurnTime;
	protected float m_fEntryCourse;
	protected float m_fPeak;
	protected ref array<float> m_aPeaks = {};
	protected ref array<float> m_aExits = {};

	void LBR_RallyBenchBend(string name, float mph)
	{
		m_sName = name;
		m_fTargetKmh = mph * MPH;
	}

	override void Start(IEntity car)
	{
		m_fTime = 0;
		m_bTurning = false;
		m_fTurnTime = 0;
		m_fPeak = 0;
		Place(car, "2371 0 1647", vector.Forward);
	}

	protected float Wrap(float degrees)
	{
		if (degrees > 180)
			return degrees - 360;
		if (degrees < -180)
			return degrees + 360;
		return degrees;
	}

	protected bool NextRun(IEntity car)
	{
		m_iRun++;
		if (m_iRun >= RUNS)
			return true;
		Start(car);
		return false;
	}

	override bool Tick(IEntity car, VehicleWheeledSimulation simulation, float timeSlice)
	{
		m_fTime += timeSlice;
		if (m_fTime < SETTLE_SECONDS)
		{
			Press(0, 0, 1);
			return false;
		}
		if (m_fTime > 22)
			return NextRun(car);
		vector velocity = car.GetPhysics().GetVelocity();
		float kmh = Vector(velocity[0], 0, velocity[2]).Length() * 3.6;
		float course = Math.Atan2(velocity[0], velocity[2]) * Math.RAD2DEG;
		float thrust = Math.Clamp(0.24 + (m_fTargetKmh - kmh) * 0.22, 0, 1);
		float brake = Math.Clamp((kmh - m_fTargetKmh - 0.8) * 0.1, 0, 0.38);
		if (!m_bTurning)
		{
			if (car.GetOrigin()[2] < ENTRY_Z)
			{
				Press(SteerAlong(car, "2371 0 1647", vector.Forward, 16, 0.45), thrust, brake);
				return false;
			}
			m_bTurning = true;
			m_fEntryCourse = course;
		}
		m_fTurnTime += timeSlice;
		Press(STEERING * Math.Clamp(m_fTurnTime / STEERING_SECONDS, 0, 1), thrust, brake);
		vector forward = car.GetTransformAxis(2);
		m_fPeak = Math.Max(m_fPeak, Math.AbsFloat(Wrap(Math.Atan2(forward[0], forward[2]) * Math.RAD2DEG - course)));
		if (Math.AbsFloat(Wrap(course - m_fEntryCourse)) < 90)
			return false;
		m_aPeaks.Insert(m_fPeak);
		m_aExits.Insert(kmh);
		return NextRun(car);
	}

	override void Report(LBR_RallyBenchComponent bench)
	{
		if (m_aPeaks.Count() < RUNS)
			bench.Info(m_sName, "runs that did not finish the turn", RUNS - m_aPeaks.Count(), 0);
		if (m_aPeaks.IsEmpty())
			return;
		m_aPeaks.Sort();
		m_aExits.Sort();
		bench.Info(m_sName, "peak slide deg, median", m_aPeaks[m_aPeaks.Count() / 2], 1);
		bench.Info(m_sName, "peak slide deg, worst", m_aPeaks[m_aPeaks.Count() - 1], 1);
		bench.Info(m_sName, "exit speed mph, median", m_aExits[m_aExits.Count() / 2] / MPH, 0);
	}
}

// Level drop onto the wheels: how much ride height the landing uses and how it settles.
class LBR_RallyBenchDrop : LBR_RallyBenchTest
{
	protected float m_fHeight;
	protected bool m_bLanded;
	protected float m_fLastVelocity;
	protected float m_fMinHeight = 99;
	protected float m_fRestHeight;
	protected float m_fPeakG;
	protected float m_fAirRun;
	protected int m_iBounces;

	void LBR_RallyBenchDrop(string name, float height)
	{
		m_sName = name;
		m_fHeight = height;
	}

	override void Start(IEntity car)
	{
		Place(car, "2371 0 1718", vector.Forward, m_fHeight + 0.05);
	}

	override bool Tick(IEntity car, VehicleWheeledSimulation simulation, float timeSlice)
	{
		m_fTime += timeSlice;
		Press(0, 0, 0, true);
		vector position = car.GetOrigin();
		m_fRestHeight = position[1] - car.GetWorld().GetSurfaceY(position[0], position[2]);
		float velocity = car.GetPhysics().GetVelocity()[1];
		int grounded = Grounded(simulation);
		if (grounded > 0)
			m_bLanded = true;
		if (m_bLanded)
		{
			m_fMinHeight = Math.Min(m_fMinHeight, m_fRestHeight);
			if (timeSlice > 0)
				m_fPeakG = Math.Max(m_fPeakG, (velocity - m_fLastVelocity) / timeSlice / 9.81);
			if (grounded > 0)
			{
				m_fAirRun = 0;
			}
			else
			{
				// A bounce counts once all wheels have been off the ground for 0.03 s.
				if (m_fAirRun < 0.03 && m_fAirRun + timeSlice >= 0.03)
					m_iBounces++;
				m_fAirRun += timeSlice;
			}
		}
		m_fLastVelocity = velocity;
		return m_fTime > 4;
	}

	override void Report(LBR_RallyBenchComponent bench)
	{
		bench.Info(m_sName, "ride height used mm", (m_fRestHeight - m_fMinHeight) * 1000, 0);
		bench.Info(m_sName, "peak g", m_fPeakG, 1);
		bench.Info(m_sName, "bounces", m_iBounces, 0);
	}
}

class LBR_RallyBenchComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Entity name of the car with LBR_BoostComponent to drive.")]
	protected string m_sCar;

	protected ref array<ref LBR_RallyBenchTest> m_aTests = {};
	protected IEntity m_Car;
	protected IEntity m_Driver;
	protected CarControllerComponent m_Controller;
	protected VehicleWheeledSimulation m_Simulation;
	protected float m_fClock;
	protected float m_fDriveTime;
	protected int m_iFrames;
	protected int m_iTest;
	protected static LBR_RallyBenchComponent s_Driver;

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
		m_aTests.Insert(new LBR_RallyBenchStraight("straight", false));
		m_aTests.Insert(new LBR_RallyBenchStraight("straight on boost", true));
		m_aTests.Insert(new LBR_RallyBenchClimb("rough climb at 30 mph", 30));
		m_aTests.Insert(new LBR_RallyBenchClimb("rough climb flat out", 0));
		m_aTests.Insert(new LBR_RallyBenchBend("bend at 37 mph", 37));
		m_aTests.Insert(new LBR_RallyBenchDrop("drop from 0.8 m", 0.8));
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
		LBR_RallyBenchTest test = m_aTests[m_iTest];
		if (!test.Tick(m_Car, m_Simulation, timeSlice))
			return;
		test.Report(this);
		m_iTest++;
		if (m_iTest < m_aTests.Count())
		{
			m_aTests[m_iTest].Start(m_Car);
			return;
		}
		// Slow frames change what the physics does, so such a run measures nothing.
		float fps = m_iFrames / Math.Max(m_fDriveTime, 0.001);
		Info("bench", "average FPS", fps, 1);
		if (fps < 50)
			Finish("average_fps_" + Number(fps, 1) + "_below_50");
		else
			Finish();
	}

	protected void Finish(string reason = "")
	{
		if (s_Driver == this)
			s_Driver = null;
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		if (reason.IsEmpty())
			Print("LBR_RALLY_BENCH event=done");
		else
			Print("LBR_RALLY_BENCH event=failed reason=" + reason, LogLevel.ERROR);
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
		}
		if (!m_Controller || !m_Car.FindComponent(LBR_BoostComponent))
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
		m_Controller.SetPersistentHandBrake(false);
		m_Controller.ForceStartEngine();
		Print(string.Format("LBR_RALLY_BENCH event=seated car=%1 mass=%2", m_sCar, m_Car.GetPhysics().GetMass()));
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		s_Driver = this;
		m_aTests[0].Start(m_Car);
	}

	protected string Number(float value, int decimals)
	{
		if (decimals == 0)
			return Math.Round(value).ToString();
		return value.ToString(-1, decimals);
	}

	void Text(string test, string metric, string value)
	{
		Print(string.Format("LBR_RALLY_BENCH row|%1|%2|%3||", test, metric, value));
	}

	void Info(string test, string metric, float value, int decimals)
	{
		Text(test, metric, Number(value, decimals));
	}
}

modded class SCR_PlayerController
{
	override void LBR_UpdateBoostInput(LBR_BoostComponent boost, float timeSlice)
	{
		LBR_RallyBenchComponent.DriveCar(boost.GetOwner(), timeSlice);
		super.LBR_UpdateBoostInput(boost, timeSlice);
	}
}
