enum RV_EVehicleCorrectionCase
{
	PARKED,
	DRIVE,
	COUNT
}

[ComponentEditorProps(category: "RainbowVeil/Tests", description: "Seats the first player of a dedicated server in a car, runs it through the east wall's field and counts native corrections on the driver's machine.")]
class RV_VehicleCorrectionsTestComponentClass : ScriptComponentClass {}

//! The server places the car for each case; the driver's client drives it and judges the case.
class RV_VehicleCorrectionsTestComponent : ScriptComponent
{
	[Attribute(desc: "Car the server seats the first player in.", params: "et", category: "Vehicle corrections")]
	protected ResourceName m_rCar;

	[Attribute("198", desc: "World X of the east wall's outer line. The lane runs along this entity's Z.", category: "Vehicle corrections")]
	protected float m_fWallX;

	[Attribute("188.1", desc: "World X where the east wall's field starts to act: Gravity Start Distance inside the wall line.", category: "Vehicle corrections")]
	protected float m_fFieldX;

	[Attribute("0.1", desc: "Largest correction in metres allowed just after the car leaves the field.", category: "Vehicle corrections")]
	protected float m_fExitLimit;

	[Attribute("2", desc: "Seconds after the car leaves the field in which Exit Limit applies.", category: "Vehicle corrections")]
	protected float m_fExitSeconds;

	[Attribute("27", desc: "Milliseconds the runner's relay delays packets in each direction.", category: "Vehicle corrections")]
	protected int m_iRelayDelayMs;

	// The case start reaches the driver's machine before the placement's correction does.
	protected static const float PLACE_MS = 500;
	protected static const float SETTLE_MS = 3000;
	protected static const float CRUISE_SPEED = 8;
	protected static const float JUMP_METRES = 0.0005;

	// Server
	protected bool m_bAnnounced;
	protected Vehicle m_Car;
	protected int m_iCase = -1;
	protected float m_fCaseStart;
	protected float m_fNextBoard;
	protected bool m_bPlaced;

	// Driver's client
	protected int m_iDriverCase = -1;
	protected float m_fDriverStart;
	protected float m_fEntered;
	protected float m_fLeft;
	protected bool m_bTurned;
	protected int m_iFailed;
	protected ref array<float> m_aCorrectionTimes = {};
	protected ref array<float> m_aCorrectionSizes = {};
	protected vector m_vStepEnd;
	protected bool m_bStepped;

	override void OnPostInit(IEntity owner)
	{
		if (GetGame().InPlayMode())
			SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (RplSession.Mode() == RplMode.Dedicated)
			ServerFrame(owner.GetWorld().GetWorldTime());
		else if (RplSession.Mode() == RplMode.Client)
			DriverFrame(owner.GetWorld().GetWorldTime());
	}

	protected float CaseLength(int index)
	{
		if (index == RV_EVehicleCorrectionCase.DRIVE)
			return 25000;
		return 11000;
	}

	protected void ServerFrame(float now)
	{
		if (m_iCase >= RV_EVehicleCorrectionCase.COUNT)
			return;
		// The runner starts the client's relay with this delay.
		if (!m_bAnnounced)
		{
			m_bAnnounced = true;
			PrintFormat("RV_VEHICLE_CORRECTIONS event=ready relay_delay_ms=%1", m_iRelayDelayMs);
		}
		IEntity driver = FirstPlayer();
		if (!driver)
			return;
		if (!m_Car)
		{
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			params.Transform[3] = GetOwner().GetOrigin();
			m_Car = Vehicle.Cast(GetGame().SpawnEntityPrefab(Resource.Load(m_rCar), GetOwner().GetWorld(), params));
			if (!m_Car)
			{
				Print("RV_VEHICLE_CORRECTIONS event=complete result=fail reason=car_not_spawned", LogLevel.ERROR);
				m_iCase = RV_EVehicleCorrectionCase.COUNT;
			}
			return;
		}
		if (m_iCase < 0)
		{
			if (m_Car.GetPilotCompartmentSlot().GetOccupant() != driver)
			{
				if (now >= m_fNextBoard)
				{
					m_fNextBoard = now + 1000;
					SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(ChimeraCharacter.Cast(driver).GetCompartmentAccessComponent());
					access.MoveInVehicle(m_Car, ECompartmentType.PILOT);
				}
				return;
			}
			// The driver's client takes ownership after boarding.
			RplComponent replication = RplComponent.Cast(m_Car.FindComponent(RplComponent));
			if (replication.IsOwner())
				return;
			CarControllerComponent.Cast(m_Car.FindComponent(CarControllerComponent)).ForceStartEngine();
			StartCase(RV_EVehicleCorrectionCase.PARKED, now);
			return;
		}
		float elapsed = now - m_fCaseStart;
		if (!m_bPlaced && elapsed >= PLACE_MS)
		{
			m_bPlaced = true;
			Place(m_iCase);
		}
		if (elapsed >= CaseLength(m_iCase))
			StartCase(m_iCase + 1, now);
	}

	protected IEntity FirstPlayer()
	{
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		if (players.IsEmpty())
			return null;
		return GetGame().GetPlayerManager().GetPlayerControlledEntity(players[0]);
	}

	protected void StartCase(int index, float now)
	{
		m_iCase = index;
		m_fCaseStart = now;
		m_bPlaced = index >= RV_EVehicleCorrectionCase.COUNT;
		if (!m_bPlaced)
			CarControllerComponent.Cast(m_Car.FindComponent(CarControllerComponent)).SetPersistentHandBrake(index != RV_EVehicleCorrectionCase.DRIVE);
		PrintFormat("RV_VEHICLE_CORRECTIONS event=case_start case=%1", typename.EnumToString(RV_EVehicleCorrectionCase, index));
		Rpc(RpcDo_StartCase, index);
	}

	// Facing the east wall with the car's front at the case's starting X.
	protected void Place(int index)
	{
		float front = m_fFieldX - 18;
		if (index == RV_EVehicleCorrectionCase.PARKED)
			front = m_fWallX - 2.5;
		vector minimum, maximum, pose[4];
		m_Car.GetBounds(minimum, maximum);
		pose[0] = Vector(0, 0, -1);
		pose[1] = vector.Up;
		pose[2] = Vector(1, 0, 0);
		float x = front - maximum[2];
		float z = GetOwner().GetOrigin()[2];
		pose[3] = Vector(x, GetOwner().GetWorld().GetSurfaceY(x, z) - minimum[1] + 0.05, z);
		m_Car.SetWorldTransform(pose);
		m_Car.Update();
		Physics physics = m_Car.GetPhysics();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_StartCase(int index)
	{
		if (m_iDriverCase >= 0)
			FinishCase();
		m_iDriverCase = index;
		m_fDriverStart = GetOwner().GetWorld().GetWorldTime();
		m_fEntered = -1;
		m_fLeft = -1;
		m_bTurned = false;
		m_aCorrectionTimes.Clear();
		m_aCorrectionSizes.Clear();
		if (index < RV_EVehicleCorrectionCase.COUNT)
			return;
		string result = "pass";
		if (m_iFailed > 0)
			result = "fail";
		PrintFormat("RV_VEHICLE_CORRECTIONS event=complete result=%1 failed=%2", result, m_iFailed);
	}

	protected Vehicle DriverCar()
	{
		IEntity character = SCR_PlayerController.GetLocalControlledEntity();
		if (!character)
			return null;
		Vehicle car = Vehicle.Cast(CompartmentAccessComponent.GetVehicleIn(character));
		if (!car || car.GetPilotCompartmentSlot().GetOccupant() != character)
			return null;
		return car;
	}

	//! Driver's client, at each physics point: a native correction moves the car between one step and the next.
	void OnPhysicsPoint(bool beforeStep)
	{
		Vehicle car = DriverCar();
		if (!car)
			return;
		vector pose[4];
		car.GetPhysics().GetWorldTransform(pose);
		if (!beforeStep)
		{
			m_vStepEnd = pose[3];
			m_bStepped = true;
			return;
		}
		float size = vector.Distance(pose[3], m_vStepEnd);
		if (!m_bStepped || size <= JUMP_METRES)
			return;
		m_aCorrectionTimes.Insert(GetOwner().GetWorld().GetWorldTime());
		m_aCorrectionSizes.Insert(size);
		PrintFormat("RV_VEHICLE_CORRECTIONS event=correction size=%1", size.ToString(-1, 4));
	}

	protected void DriverFrame(float now)
	{
		if (m_iDriverCase < 0 || m_iDriverCase >= RV_EVehicleCorrectionCase.COUNT)
			return;
		Vehicle car = DriverCar();
		if (!car)
			return;
		vector minimum, maximum;
		car.GetWorldBounds(minimum, maximum);
		bool settled = now - m_fDriverStart >= SETTLE_MS;
		bool inField = maximum[0] >= m_fFieldX;
		if (settled && inField && m_fEntered < 0)
			m_fEntered = now;
		if (settled && !inField && m_fEntered >= 0 && m_fLeft < 0)
			m_fLeft = now;

		float thrust, steer;
		if (m_iDriverCase == RV_EVehicleCorrectionCase.DRIVE && settled)
		{
			if (maximum[0] >= m_fWallX - 1.5)
				m_bTurned = true;
			if (m_bTurned)
			{
				thrust = 1;
				steer = -1;
			}
			else if (car.GetPhysics().GetVelocity().Length() < CRUISE_SPEED)
				thrust = 1;
		}
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext("CarContext");
		input.SetActionValue("CarThrust", thrust);
		input.SetActionValue("CarBrake", 0);
		input.SetActionValue("CarSteering", steer);
	}

	protected void FinishCase()
	{
		float now = GetOwner().GetWorld().GetWorldTime();
		float from = m_fDriverStart + SETTLE_MS;
		int placed, counted, exits;
		float largest;
		string reason;
		foreach (int index, float time : m_aCorrectionTimes)
		{
			float size = m_aCorrectionSizes[index];
			if (time < from)
				placed++;
			else if (m_fEntered >= 0 && time >= m_fEntered && (m_fLeft < 0 || time <= m_fLeft))
			{
				counted++;
				largest = Math.Max(largest, size);
			}
			else if (m_fLeft >= 0 && time > m_fLeft && time <= m_fLeft + m_fExitSeconds * 1000 && size > m_fExitLimit)
				exits++;
		}
		// Placing the car moves it far from the driver's copy, so working detection always sees a correction.
		if (placed == 0)
			reason = "placement_not_corrected";
		else if (m_iDriverCase == RV_EVehicleCorrectionCase.PARKED && (m_fEntered < 0 || m_fLeft >= 0))
			reason = "not_parked_in_field";
		else if (m_iDriverCase == RV_EVehicleCorrectionCase.DRIVE && (m_fEntered < 0 || m_fLeft < 0 || now - m_fLeft < m_fExitSeconds * 1000))
			reason = "did_not_cross_field";
		else if (counted > 0)
			reason = "corrected_in_field";
		else if (exits > 0)
			reason = "corrected_on_exit";
		string result = "pass";
		if (!reason.IsEmpty())
		{
			result = "fail";
			m_iFailed++;
		}
		PrintFormat("RV_VEHICLE_CORRECTIONS event=case case=%1 result=%2 placement_corrections=%3 field_corrections=%4 largest=%5 exit_over_limit=%6 entered_s=%7 left_s=%8 reason=%9",
			typename.EnumToString(RV_EVehicleCorrectionCase, m_iDriverCase), result, placed, counted, largest.ToString(-1, 3), exits,
			CaseSeconds(m_fEntered), CaseSeconds(m_fLeft), reason);
	}

	protected string CaseSeconds(float time)
	{
		if (time < 0)
			return "never";
		return ((time - m_fDriverStart) / 1000).ToString(-1, 1);
	}
}

// A native correction raises no transform reset event, and an entity's own step events see it already applied.
// Systems run in every world only from the default systems config, so this borrows one already listed there.
modded class FuelConsumptionSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.SimulatePhysics).AddPoint(WorldSystemPoint.PostSimulatePhysics);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		bool beforeStep = args.GetPoint() == WorldSystemPoint.SimulatePhysics;
		if (!beforeStep && args.GetPoint() != WorldSystemPoint.PostSimulatePhysics)
		{
			super.OnUpdatePoint(args);
			return;
		}
		BaseGameMode mode = GetGame().GetGameMode();
		if (!mode || RplSession.Mode() != RplMode.Client)
			return;
		RV_VehicleCorrectionsTestComponent test = RV_VehicleCorrectionsTestComponent.Cast(mode.FindComponent(RV_VehicleCorrectionsTestComponent));
		if (test)
			test.OnPhysicsPoint(beforeStep);
	}
}
