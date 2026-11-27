//! One deck vehicle a bot sits in, and what the watching client measures of it each frame.
class CBMC_DeckBotVehicle : CBMC_DeckVehicleWatch
{
	string Situation;
	vector Spot;
	bool Heli;
	ChimeraCharacter Bot;
	float SeatAskedAt = -1;
	//! The tyre slip signals that drive the native skid sound, the most slip and the frames over the
	//! sound's threshold.
	ref array<int> Slips = {};
	float MostSlip;
	int SquealFrames;
	float FirstSquealAt = -1;
	string VelocityJumpStage;
	string FrameJumpStage;
	string SpeedJumpStage;
}

//! Bots sit in four deck vehicles while the ship runs at the multiplayer check's speed and turn: a
//! parked car's driver, a parked helicopter's pilot, a car driven slowly and a helicopter flown off
//! the deck. The server seats them directly and drives them; the watching client judges each vehicle
//! as it draws it: frame jumps of its corners, jumps of its speedometer and tyre slip loud enough for
//! the native skid sound.
class CBMC_DeckBotsCheck : CBMC_Check
{
	static const float CLIENT_CALM_SECONDS = 2;
	static const float FIND_METRES = 5;
	static const float SEAT_TIMEOUT_SECONDS = 20;
	//! The window opens TURN_SETTLE_SECONDS after the ship starts its turn.
	static const float TURN_SETTLE_SECONDS = 5;
	static const float CRUISE_TIMEOUT_SECONDS = 120;
	static const float WINDOW_SECONDS = 40;
	//! The slow drive: its speed against the deck, pedal per m/s of error, and how long it drives
	//! before braking to a stand.
	static const float SLOW_SPEED = 1;
	static const float THROTTLE_GAIN = 0.4;
	static const float BRAKE_GAIN = 0.1;
	static const float DRIVE_SECONDS = 15;
	static const float CLIENT_DRIVE_SECONDS = 8;
	static const float CLIENT_COAST_SECONDS = 4;
	static const float CLIENT_STOP_SECONDS = 4;
	static const float CLIENT_IDLE_SECONDS = 5;
	static const float CLIENT_PARK_SECONDS = 6;
	//! The driver leans to the handbrake lever for up to a second after using it, which moves the
	//! first-person camera 3 cm a frame in the cab of a car that stands still.
	static const float HANDBRAKE_LEAN_SECONDS = 1.5;
	//! The flight, steered as the deck-world check flies: spin-up held on the gear, then a climb to
	//! FLIGHT_METRES and a hover over its place.
	static const float SPIN_UP_SECONDS = 10;
	static const float FLIGHT_METRES = 1.5;
	static const float CLIMB_SPEED = 0.6;
	static const float HELD_ROTOR_FORCE = 0.5;
	static const float MAX_ROTOR_FORCE = 3;
	static const float ROTOR_FORCE_GAIN = 1;
	static const float HOVER_PLACE_GAIN = 2;
	static const float HOVER_SPEED_GAIN = 3;
	static const float HOVER_ACCEL = 4;
	static const float HOVER_TURN_DAMPING = 8;
	//! Slip where the native skid sound starts (XMin of Vehicles_Tires_Skid_4.sig).
	static const float SKID_SLIP = 0.05;

	protected static ref array<CBMC_DeckBotsCheck> s_aActive = {};

	protected CBM_FlightDeckComponent m_Deck;
	protected CBM_DeckHierarchyBoatDriveComponent m_Drive;
	protected ref array<ref CBMC_DeckBotVehicle> m_aVehicles = {};
	protected CBMC_DeckBotVehicle m_Driven;
	protected CBMC_DeckBotVehicle m_Flown;
	protected CBMC_DeckBotVehicle m_Seeking;
	protected bool m_bTurning;
	protected float m_fTurningFrom = -1;
	protected float m_fWindowFrom = -1;
	protected vector m_vDriveStart;
	protected vector m_vDriveForward;
	protected float m_fDriven;
	protected float m_fDrivenSlip;
	protected float m_fRotorForce;
	protected vector m_vFlightPlace;
	protected vector m_vFlightVelocity;
	protected float m_fHeight;
	protected float m_fHoverLowest = FLIGHT_METRES;
	protected float m_fHoverFarthest;
	protected float m_fClientFrom = -1;
	protected float m_fClientSeatedAt = -1;
	protected float m_fClientProgress;
	protected float m_fClientLowest;
	protected float m_fClientUnsupported;
	protected float m_fClientMostUnsupported;
	protected bool m_bClientOwned;
	protected float m_fPlayerThrottle, m_fPlayerBrake;
	protected vector m_vPlayerLastPlace;
	protected float m_fPlayerLastAt = -1;
	protected float m_fPlayerSpeed;
	protected bool m_bPlayerBrakeReleased;
	protected float m_fParkingActionAt = -1;
	protected bool m_bPlayerDriveOwned;
	protected int m_iPlayerOwnershipLosses;
	protected int m_iPlayerOwnedFrames;
	protected int m_iPlayerStage = -1;
	protected string m_sPlayerStage = "seated";
	protected ref CBMC_DeckVehicleWatch m_DriverView = new CBMC_DeckVehicleWatch();
	protected string m_sCameraJumpStage;
	protected float m_fParkStarted = -1;
	protected float m_fParkMeasured;
	protected vector m_vParkPlace;
	protected float m_fParkDrift;
	protected bool m_bParkBrakeLost;
	protected bool m_bFlightGroundKnown;
	protected float m_fFlightGroundHeight;
	protected float m_fAirborneFrom = -1;
	protected float m_fAirborneCovered;
	protected float m_fPlaybackWhileAirborne;

	//------------------------------------------------------------------------------------------------
	override bool RunsOnClients() { return true; }

	override bool RunsOnThisClient()
	{
		// Native helicopter flight uses the first client; the jeep uses the second.
		if (m_Settings && m_Settings.m_eCheck == CBM_DeckAcceptance.JEEP)
			return !CBM_DeckViewRecorderComponent.IsActor();
		return super.RunsOnThisClient();
	}

	//------------------------------------------------------------------------------------------------
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient())
			return CLIENT_CALM_SECONDS;

		return 0;
	}

	//------------------------------------------------------------------------------------------------
	override protected void CalmSea()
	{
		// The world keeps its authored sea on both machines.
	}

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		CBM_DeckTestComponent settings = GetDeckSettings();
		if (!settings || (settings.m_eCheck != CBM_DeckAcceptance.HELICOPTER_BOTS && settings.m_eCheck != CBM_DeckAcceptance.JEEP))
		{
			Fail("select_bots_on_deck_test_in_workbench");
			return false;
		}
		if (settings.m_eCheck == CBM_DeckAcceptance.JEEP)
		{
			m_Driven = AddVehicle("driving_slowly", settings.m_vCarSpot, false);
			return true;
		}
		AddVehicle("seated_driver", settings.m_vParkedCarSpot, false);
		AddVehicle("seated_pilot", settings.m_vParkedHelicopterSpot, true);
		m_Flown = AddVehicle("taking_off", settings.m_vHelicopterSpot, true);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected CBMC_DeckBotVehicle AddVehicle(string situation, vector spot, bool heli)
	{
		CBMC_DeckBotVehicle vehicle = new CBMC_DeckBotVehicle();
		vehicle.Situation = situation;
		vehicle.Spot = spot;
		vehicle.Heli = heli;
		m_aVehicles.Insert(vehicle);
		return vehicle;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		m_Deck = CBM_FlightDeckComponent.Cast(m_Boat.FindComponent(CBM_FlightDeckComponent));
		if (!m_Deck)
		{
			Fail("flight_deck_missing");
			return;
		}
		s_aActive.Insert(this);
		if (Replication.IsClient())
			return;

		m_Drive = CBM_DeckHierarchyBoatDriveComponent.Cast(m_Boat.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
		if (!m_Drive || Math.AbsFloat(m_Drive.GetMultiplayerCheckRudder()) < 0.5)
		{
			Fail("drive_missing");
			return;
		}
		m_Drive.SetCruiseSpeed(m_Drive.GetMultiplayerCheckSpeed());
		m_Drive.SetPaused(true);
		m_Drive.SetAcceleration(0);
		m_Helm.CBMC_SetCheckPhase(0);
		if (!FindVehicles())
		{
			Fail("vehicle_missing");
			return;
		}
		m_fRotorForce = HELD_ROTOR_FORCE;
		Log(string.Format("event=ready check=%1", m_sName));
	}

	//------------------------------------------------------------------------------------------------
	//! Each vehicle is the first of its kind within FIND_METRES of its spot. A client's copies carry
	//! no names, so both machines find them the same way.
	protected bool FindVehicles()
	{
		bool found = true;
		foreach (CBMC_DeckBotVehicle vehicle : m_aVehicles)
		{
			if (vehicle.Body)
				continue;

			m_Seeking = vehicle;
			m_World.QueryEntitiesBySphere(m_Boat.CoordToParent(vehicle.Spot), FIND_METRES, AddFound, null, EQueryEntitiesFlags.ALL);
			if (!vehicle.Body)
			{
				found = false;
				continue;
			}

			vehicle.Signals = SignalsManagerComponent.Cast(vehicle.Body.FindComponent(SignalsManagerComponent));
			if (!vehicle.Signals)
				continue;

			string speedometer = "speed";
			if (vehicle.Heli)
				speedometer = "airspeed";
			vehicle.Speedometer = vehicle.Signals.FindSignal(speedometer);
			for (int wheel = 0; wheel < 8; wheel++)
			{
				int lateral = vehicle.Signals.FindSignal("latslip" + wheel);
				if (lateral >= 0)
					vehicle.Slips.Insert(lateral);
				int along = vehicle.Signals.FindSignal("longSlip" + wheel);
				if (along >= 0)
					vehicle.Slips.Insert(along);
			}
		}
		m_Seeking = null;
		return found;
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddFound(IEntity entity)
	{
		Vehicle vehicle = Vehicle.Cast(entity);
		if (!vehicle || vehicle == m_Boat)
			return true;

		bool heli = vehicle.FindComponent(VehicleHelicopterSimulation) != null;
		if (heli != m_Seeking.Heli || (!heli && !vehicle.FindComponent(VehicleWheeledSimulation)))
			return true;

		m_Seeking.Body = vehicle;
		return false;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (Replication.IsClient())
		{
			UpdateClient(t);
			return;
		}

		if (m_fClientFrom < 0 && !SeatBots(t))
			return;
		m_Helm.StartEngine();
		m_Helm.SetThrottle(Math.Clamp((m_Drive.GetMultiplayerCheckSpeed() - ShipSpeed()) * 0.35, 0, 1));
		m_bTurning = m_bTurning || ShipSpeed() >= 9;
		if (m_bTurning)
			m_Helm.SetRudder(m_Drive.GetMultiplayerCheckRudder());
		if (m_fClientFrom >= 0)
		{
			Fly(t - m_fWindowFrom, timeSlice);
			m_fClientProgress = vector.Dot(BodyLocal(m_Driven.Body) - m_vDriveStart, m_vDriveForward);
			m_fClientLowest = Math.Min(m_fClientLowest, BodyLocal(m_Driven.Body)[1]);
			m_fDrivenSlip = Math.Max(m_fDrivenSlip, Slip(m_Driven));
			if (DrivenWheelsOnDeck())
				m_fClientUnsupported = 0;
			else
				m_fClientUnsupported += timeSlice;
			m_fClientMostUnsupported = Math.Max(m_fClientMostUnsupported, m_fClientUnsupported);
			RplComponent replication = RplComponent.Cast(m_Driven.Body.FindComponent(RplComponent));
			m_bClientOwned = m_bClientOwned || !replication.IsOwner();
			if (m_Helm.m_iCBMCClientPhase == 4)
				MeasureParking(t);
			if (m_Helm.m_iCBMCClientPhase != 3 && !m_Helm.m_bCBMCClientEnded && t - m_fClientFrom < 180)
				return;
			Case("client_controls_slow_drive", m_Helm.m_iCBMCClientPhase == 3 && m_fClientProgress >= SLOW_SPEED * CLIENT_DRIVE_SECONDS * 0.5 && m_fClientMostUnsupported < 0.25, string.Format("client_owned=%1 forward_progress_m=%2 lowest_m=%3 start_local=%4 end_local=%5 unsupported_s=%6", m_bClientOwned, m_fClientProgress, m_fClientLowest, m_vDriveStart, BodyLocal(m_Driven.Body), m_fClientMostUnsupported));
			JudgeParking("server");
			Case("no_tyre_squeal_client_driver_on_server", m_fDrivenSlip <= SKID_SLIP, string.Format("most_slip=%1 skid_sound_slip=%2", m_fDrivenSlip.ToString(-1, 3), SKID_SLIP));
			Case("no_speed_jump_client_driver_on_server", m_Driven.VelocityPassed(), m_Driven.VelocityDetails());
			m_Helm.CBMC_SetCheckPhase(3);
			Finish();
			return;
		}
		if (m_fWindowFrom < 0)
		{
			if (m_bTurning && m_fTurningFrom < 0)
				m_fTurningFrom = t;
			if (m_fTurningFrom >= 0 && t - m_fTurningFrom >= TURN_SETTLE_SECONDS)
			{
				m_fWindowFrom = t;
				if (m_Driven)
					m_vDriveStart = BodyLocal(m_Driven.Body);
				if (m_Flown)
				{
					m_vFlightPlace = BodyLocal(m_Flown.Body);
					m_vFlightVelocity = m_Boat.GetPhysics().GetVelocityAt(m_Boat.CoordToParent(m_vFlightPlace));
					VehicleHelicopterSimulation.Cast(m_Flown.Body.FindComponent(VehicleHelicopterSimulation)).EngineStart();
				}
				m_Helm.CBMC_SetCheckPhase(1);
				Log(string.Format("event=stage check=%1 stage=window t=%2 ship_speed=%3", m_sName, t.ToString(-1, 2), ShipSpeed().ToString(-1, 2)));
			}
			else if (t > CRUISE_TIMEOUT_SECONDS)
			{
				Case("reaches_turn", false, string.Format("ship_speed=%1", ShipSpeed().ToString(-1, 2)));
				Finish();
			}
			return;
		}

		float inWindow = t - m_fWindowFrom;
		Fly(inWindow, timeSlice);
		if (m_Driven)
		{
			m_fDriven = Math.Max(m_fDriven, vector.Distance(BodyLocal(m_Driven.Body), m_vDriveStart));
			m_fDrivenSlip = Math.Max(m_fDrivenSlip, Slip(m_Driven));
		}
		if (inWindow < WINDOW_SECONDS)
			return;

		if (m_Driven)
			Case("drives_slowly_on_server", m_fDriven >= SLOW_SPEED * DRIVE_SECONDS * 0.5 && m_fDrivenSlip <= SKID_SLIP, string.Format("distance_m=%1 most_slip=%2", m_fDriven.ToString(-1, 2), m_fDrivenSlip.ToString(-1, 3)));
		if (m_Flown)
			Case("takes_off_and_hovers_on_server", m_fHeight >= FLIGHT_METRES * 0.8 && m_fHoverLowest >= FLIGHT_METRES * 0.8 && m_fHoverFarthest < 1, string.Format("height_m=%1 hover_low_m=%2 hover_offset_m=%3", m_fHeight.ToString(-1, 2), m_fHoverLowest.ToString(-1, 2), m_fHoverFarthest.ToString(-1, 2)));
		Case("bots_stay_seated_on_server", SeatBots(t), "through_window");
		foreach (CBMC_DeckBotVehicle vehicle : m_aVehicles)
			Case("no_speed_jump_" + vehicle.Situation + "_on_server", vehicle.VelocityPassed(), vehicle.VelocityDetails());
		JudgeAirbornePlayback("server");
		if (!m_Driven)
		{
			Finish();
			return;
		}
		m_fClientFrom = t;
		m_fDrivenSlip = 0;
		m_vDriveStart = BodyLocal(m_Driven.Body);
		m_fClientLowest = m_vDriveStart[1];
		vector outside[4];
		m_Driven.Body.GetWorldTransform(outside);
		m_vDriveForward = m_Boat.VectorToLocal(outside[2]);
		m_vDriveForward[1] = 0;
		m_vDriveForward.Normalize();
		outside[3] = outside[3] + outside[0] * 3;
		m_Driven.Bot.GetCompartmentAccessComponent().GetOutVehicle_NoDoor(outside, false, false, true);
		m_Helm.CBMC_SetCheckPhase(2);
		Log("event=stage check=deck-bots stage=client_drive");
	}

	//------------------------------------------------------------------------------------------------
	//! Contact identifies the deck independently of carry state and follows its authored slope.
	protected bool DrivenWheelsOnDeck()
	{
		VehicleWheeledSimulation wheels = VehicleWheeledSimulation.Cast(m_Driven.Body.FindComponent(VehicleWheeledSimulation));
		for (int wheel = 0; wheel < wheels.WheelCount(); wheel++)
		{
			IEntity contact = wheels.WheelGetContactEntity(wheel);
			if (wheels.WheelHasContact(wheel) && contact && contact.GetRootParent() == m_Boat)
				return true;
		}
		return false;
	}

	//! Seats each bot in its vehicle's driver or pilot seat; true once all are seated.
	protected bool SeatBots(float t)
	{
		bool seated = true;
		foreach (CBMC_DeckBotVehicle vehicle : m_aVehicles)
		{
			// Spawn when seating can run, after clients join; waiting beside a fixture can crush a bot.
			if (!vehicle.Bot)
			{
				vehicle.Bot = ChimeraCharacter.Cast(SpawnCharacter(m_Boat.CoordToLocal(vehicle.Body.GetOrigin()) + Vector(3, 1, 0)));
				if (!vehicle.Bot)
					return false;
			}
			BaseCompartmentSlot slot = vehicle.Body.GetVehicleController().GetPilotCompartmentSlot();
			if (slot && slot.GetOccupant() == vehicle.Bot)
				continue;

			seated = false;
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(vehicle.Bot.GetCompartmentAccessComponent());
			if (slot && access && t - vehicle.SeatAskedAt >= 1)
			{
				vehicle.SeatAskedAt = t;
				access.GetInVehicle(vehicle.Body, slot, true, slot.PickDoorIndexForPoint(vehicle.Bot.GetOrigin()), ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			}
		}
		if (seated || t <= SEAT_TIMEOUT_SECONDS || m_fWindowFrom >= 0)
			return seated;

		string states;
		foreach (CBMC_DeckBotVehicle unseated : m_aVehicles)
		{
			BaseCompartmentSlot seat = unseated.Body.GetVehicleController().GetPilotCompartmentSlot();
			CompartmentAccessComponent bot = unseated.Bot.GetCompartmentAccessComponent();
			states += string.Format(" %1=seat:%2,occupied:%3,in_compartment:%4,getting_in:%5", unseated.Situation, seat != null, seat && seat.GetOccupant() != null, bot.IsInCompartment(), bot.IsGettingIn());
		}
		Case("bots_seated", false, string.Format("waited_s=%1%2", t.ToString(-1, 1), states));
		Finish();
		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Refreshes the slow car's pedals before every native vehicle step.
	static void BeforeVehicleSystems(BaseWorld world)
	{
		foreach (CBMC_DeckBotsCheck active : s_aActive)
		{
			if (active.m_Driven && active.m_World == world && !active.m_bFinished && !Replication.IsClient() && active.m_fWindowFrom >= 0 && active.m_fClientFrom < 0)
				active.Drive();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The bot holds SLOW_SPEED along the car's heading against the deck for DRIVE_SECONDS, then brakes
	//! to a stand. Engage the clutch over a second; use the handbrake only once stopped.
	protected void Drive()
	{
		Vehicle car = m_Driven.Body;
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(car.FindComponent(VehicleWheeledSimulation));
		CarControllerComponent controller = CarControllerComponent.Cast(car.GetVehicleController());
		if (!simulation || !controller)
			return;

		float target;
		float elapsed = m_World.GetWorldTime() / 1000 - m_fBegin - m_fWindowFrom;
		if (elapsed < DRIVE_SECONDS)
			target = SLOW_SPEED;
		float clutch;
		if (target > 0)
			clutch = Math.Clamp(elapsed, 0, 1);
		Physics physics = car.GetPhysics();
		vector center = car.CoordToParent(physics.GetCenterOfMass());
		vector relative = physics.GetVelocity() + m_Deck.GetAppliedShift(car) - m_Boat.GetPhysics().GetVelocityAt(center);
		float speed = vector.Dot(relative, car.GetTransformAxis(2));
		float error = target - speed;
		float throttle;
		float brake = Math.Clamp(-error * BRAKE_GAIN, 0, 0.15);
		bool parked = target == 0 && Math.AbsFloat(speed) < 0.05;
		int gear = 1;
		if (target > 0)
		{
			throttle = Math.Clamp(error * THROTTLE_GAIN, 0, 1);
			gear = 2;
		}

		controller.SetPersistentHandBrake(parked);
		CharacterInputContext input = m_Driven.Bot.GetCharacterController().GetInputContext();
		if (input)
		{
			input.SetVehicleThrottle(throttle);
			input.SetVehicleBrake(brake);
			input.SetVehicleClutch(1 - clutch);
			input.SetVehicleSteering(0);
		}

		if (throttle > 0 && !simulation.EngineIsOn())
			simulation.EngineStart();
		simulation.SetThrottle(throttle);
		simulation.SetBreak(brake, parked);
		simulation.SetSteering(0);
		simulation.SetClutch(clutch);
		if (simulation.GetGear() != gear)
			simulation.SetGear(gear);
	}

	//------------------------------------------------------------------------------------------------
	//! The flown helicopter's pilot: spin-up held on its gear, then a climb to FLIGHT_METRES and a
	//! hover over its place.
	protected void Fly(float inWindow, float timeSlice)
	{
		if (!m_Flown)
			return;
		Vehicle heli = m_Flown.Body;
		VehicleHelicopterSimulation simulation = VehicleHelicopterSimulation.Cast(heli.FindComponent(VehicleHelicopterSimulation));
		simulation.SetThrottle(1);
		vector local = BodyLocal(heli);
		vector deckVelocity = m_Boat.GetPhysics().GetVelocityAt(m_Boat.CoordToParent(m_vFlightPlace));
		vector deckAcceleration = (deckVelocity - m_vFlightVelocity) / Math.Max(timeSlice, 0.001);
		m_vFlightVelocity = deckVelocity;
		float height = local[1] - m_vFlightPlace[1];
		m_fHeight = Math.Max(m_fHeight, height);
		if (inWindow >= SPIN_UP_SECONDS + 10)
		{
			m_fHoverLowest = Math.Min(m_fHoverLowest, height);
			vector offset = local - m_vFlightPlace;
			offset[1] = 0;
			m_fHoverFarthest = Math.Max(m_fHoverFarthest, offset.Length());
		}
		if (inWindow >= SPIN_UP_SECONDS)
		{
			float target = Math.Clamp((FLIGHT_METRES - height) * 0.5, -CLIMB_SPEED, CLIMB_SPEED);
			m_fRotorForce = Math.Clamp(m_fRotorForce + ROTOR_FORCE_GAIN * (target - ClimbSpeed(heli)) * timeSlice, 0, MAX_ROTOR_FORCE);
			if (!m_Deck.IsCarrying(heli))
				Hover(heli, local, deckAcceleration, timeSlice);
		}
		simulation.RotorSetForceScaleState(0, m_fRotorForce);
	}

	//------------------------------------------------------------------------------------------------
	//! Pushes the helicopter toward its place over the deck and against its motion over the deck, and
	//! follows the turning deck's acceleration and keeps the rotor upright.
	protected void Hover(IEntity heli, vector local, vector deckAcceleration, float timeSlice)
	{
		Physics physics = heli.GetPhysics();
		Physics shipPhysics = m_Boat.GetPhysics();
		vector ship[4];
		vector pose[4];
		shipPhysics.GetDirectWorldTransform(ship);
		physics.GetDirectWorldTransform(pose);
		vector off = ship[0] * (local[0] - m_vFlightPlace[0]) + ship[2] * (local[2] - m_vFlightPlace[2]);
		vector relative = physics.GetVelocity() - m_vFlightVelocity;
		relative = relative - ship[1] * vector.Dot(relative, ship[1]);
		vector accel = off * -HOVER_PLACE_GAIN - relative * HOVER_SPEED_GAIN;
		if (accel.Length() > HOVER_ACCEL)
			accel = accel.Normalized() * HOVER_ACCEL;

		deckAcceleration = deckAcceleration - ship[1] * vector.Dot(deckAcceleration, ship[1]);
		physics.ApplyImpulse((accel + deckAcceleration) * (physics.GetMass() * timeSlice));
		vector turn = physics.GetAngularVelocity() - shipPhysics.GetAngularVelocity();
		vector level = CBM_DeckPlacement.Cross(pose[1], ship[1]);
		physics.SetAngularVelocity(physics.GetAngularVelocity() + (level * HOVER_TURN_DAMPING - turn) * Math.Min(1, HOVER_TURN_DAMPING * timeSlice));
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateClient(float t)
	{
		if (!FindVehicles())
		{
			if (t > SEAT_TIMEOUT_SECONDS + CRUISE_TIMEOUT_SECONDS)
				Fail("vehicles_not_found_on_client");
			return;
		}
		if (m_Helm.CBMC_GetCheckPhase() < 2)
			return;
		if (m_Helm.CBMC_GetCheckPhase() == 2)
		{
			PlayerDrive(t);
			return;
		}

		JudgeAirbornePlayback("client");
		foreach (CBMC_DeckBotVehicle vehicle : m_aVehicles)
		{
			Judge(vehicle);
		}
		if (m_Driven)
		{
			Case("no_ownership_churn_while_driving", m_bPlayerBrakeReleased && m_iPlayerOwnershipLosses == 0 && m_iPlayerStage == 8, string.Format("drive_started=%1 owned_frames=%2 active_ownership_losses=%3 completed_stage=%4", m_bPlayerBrakeReleased, m_iPlayerOwnedFrames, m_iPlayerOwnershipLosses, m_iPlayerStage));
			JudgeParking("client");
			Case("no_camera_pulse_while_seated", m_DriverView.Frames > 2 && m_DriverView.MostJump < CBMC_DeckVehicleWatch.FRAME_JUMP_METRES, string.Format("frames=%1 most_jump_m=%2 at_t=%3 stage=%4 limit_m=%5", m_DriverView.Frames, m_DriverView.MostJump.ToString(-1, 4), m_DriverView.JumpAt.ToString(-1, 3), m_sCameraJumpStage, CBMC_DeckVehicleWatch.FRAME_JUMP_METRES));
		}
		Finish();
	}

	//! Repeat the slow drive through native player input; a server bot never exercises client prediction.
	protected void PlayerDrive(float t)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		BaseCompartmentSlot slot = m_Driven.Body.GetVehicleController().GetPilotCompartmentSlot();
		if (!character || !slot)
			return;
		if (slot.GetOccupant() != character)
		{
			if (slot.GetOccupant() || t - m_Driven.SeatAskedAt < 1)
				return;
			m_Driven.SeatAskedAt = t;
			vector entry[4];
			m_Driven.Body.GetWorldTransform(entry);
			entry[3] = entry[3] - entry[0] * 2;
			character.Teleport(entry);
			character.GetCompartmentAccessComponent().GetInVehicle(m_Driven.Body, slot, true, 0, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			return;
		}
		if (m_fClientSeatedAt < 0)
		{
			m_fClientSeatedAt = t;
			CameraHandlerComponent camera = CameraHandlerComponent.Cast(character.FindComponent(CameraHandlerComponent));
			if (camera)
				camera.SetThirdPerson(false);
			Log("event=stage check=deck-bots stage=client_seated");
		}
		float elapsed = t - m_fClientSeatedAt;
		if (elapsed >= 2 && !m_bPlayerBrakeReleased && SetPlayerParkingBrake(character, false, t))
		{
			m_bPlayerBrakeReleased = true;
		}
		float cycleSeconds = CLIENT_DRIVE_SECONDS + CLIENT_COAST_SECONDS + CLIENT_STOP_SECONDS + CLIENT_IDLE_SECONDS;
		if (elapsed >= 2 + cycleSeconds * 2)
		{
			m_fPlayerThrottle = 0;
			m_fPlayerBrake = 0;
			if (m_iPlayerStage != 8 && SetPlayerParkingBrake(character, true, t))
			{
				m_iPlayerStage = 8;
				m_sPlayerStage = "parked";
				ReportClientPhase(4);
				Log("event=stage check=deck-bots stage=parked parking_brake_requested=1");
			}
			ApplyPlayerControls();
			if (m_iPlayerStage == 8)
				MeasureParking(t);
			if (m_fParkStarted >= 0 && t - m_fParkStarted >= CLIENT_PARK_SECONDS)
				ReportClientPhase(3);
			return;
		}
		int cycle = Math.Floor(Math.Max(0, elapsed - 2) / cycleSeconds);
		float inCycle = elapsed - 2 - cycle * cycleSeconds;
		int stage;
		if (inCycle >= CLIENT_DRIVE_SECONDS) stage = 1;
		if (inCycle >= CLIENT_DRIVE_SECONDS + CLIENT_COAST_SECONDS) stage = 2;
		if (inCycle >= CLIENT_DRIVE_SECONDS + CLIENT_COAST_SECONDS + CLIENT_STOP_SECONDS) stage = 3;
		if (elapsed >= 2 && m_iPlayerStage != cycle * 4 + stage)
		{
			array<string> names = {"drive", "coast", "stop", "idle"};
			m_iPlayerStage = cycle * 4 + stage;
			m_sPlayerStage = string.Format("%1_%2", names[stage], cycle + 1);
			Log(string.Format("event=stage check=deck-bots stage=%1 since_client_seated_s=%2", m_sPlayerStage, elapsed.ToString(-1, 3)));
		}
		vector place = m_Boat.CoordToLocal(m_Driven.Body.GetOrigin());
		if (m_fPlayerLastAt < 0 || t - m_fPlayerLastAt >= 0.1)
		{
			if (m_fPlayerLastAt >= 0)
			{
				vector velocity = (place - m_vPlayerLastPlace) / (t - m_fPlayerLastAt);
				m_fPlayerSpeed = vector.Dot(velocity, m_Boat.VectorToLocal(m_Driven.Body.GetTransformAxis(2)));
			}
			m_vPlayerLastPlace = place;
			m_fPlayerLastAt = t;
		}
		m_fPlayerThrottle = 0;
		m_fPlayerBrake = 0;
		if (elapsed >= 2 && (stage == 0 || stage == 2))
		{
			float target;
			if (stage == 0)
				target = SLOW_SPEED;
			m_fPlayerThrottle = Math.Clamp((target - m_fPlayerSpeed) * THROTTLE_GAIN, 0, 0.4);
			m_fPlayerBrake = Math.Clamp((m_fPlayerSpeed - target - 0.05) * BRAKE_GAIN, 0, 0.15);
		}
		ApplyPlayerControls();
	}

	//! The native parking action also applies the brakes and updates the gearbox.
	protected bool SetPlayerParkingBrake(ChimeraCharacter character, bool parked, float t)
	{
		CarControllerComponent controller = CarControllerComponent.Cast(m_Driven.Body.GetVehicleController());
		if (controller.GetPersistentHandBrake() == parked)
			return true;
		if (t - m_fParkingActionAt < 1)
			return false;
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(m_Driven.Body.FindComponent(ActionsManagerComponent));
		if (!manager)
			return false;
		array<BaseUserAction> actions = {};
		manager.GetActionsList(actions);
		foreach (BaseUserAction action : actions)
		{
			if (!SCR_ToggleHandbrakeAction.Cast(action) || !action.CanBeShown(character) || !action.CanBePerformed(character))
				continue;
			m_fParkingActionAt = t;
			character.DoStartObjectAction(action);
			character.DoPerformObjectAction(action);
			Log(string.Format("event=parking_action check=deck-bots requested=%1 at_t=%2", parked, t));
			break;
		}
		return false;
	}

	//! Allow one second for braking, then judge drift in the ship's frame on each peer.
	protected void MeasureParking(float t)
	{
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(m_Driven.Body.FindComponent(VehicleWheeledSimulation));
		if (!simulation.IsHandbrakeOn())
		{
			m_bParkBrakeLost = m_bParkBrakeLost || m_fParkStarted >= 0;
			return;
		}
		if (m_fParkStarted < 0)
			m_fParkStarted = t;
		vector place;
		if (Replication.IsClient())
			place = m_Boat.CoordToLocal(m_Driven.Body.GetOrigin());
		else
			place = BodyLocal(m_Driven.Body);
		place[1] = 0;
		if (t - m_fParkStarted <= 1 || m_fParkMeasured == 0)
			m_vParkPlace = place;
		m_fParkMeasured = Math.Max(0, t - m_fParkStarted - 1);
		m_fParkDrift = Math.Max(m_fParkDrift, vector.Distance(place, m_vParkPlace));
	}

	protected void JudgeParking(string peer)
	{
		Case("parking_brake_holds_on_" + peer, m_fParkMeasured >= 3 && !m_bParkBrakeLost && m_fParkDrift <= CBM_FlightDeckComponent.CARGO_SPRING_METRES, string.Format("measured_s=%1 drift_m=%2 limit_m=%3 brake_lost=%4", m_fParkMeasured.ToString(-1, 2), m_fParkDrift.ToString(-1, 4), CBM_FlightDeckComponent.CARGO_SPRING_METRES, m_bParkBrakeLost));
	}

	static void ApplyPlayerControls()
	{
		if (!Replication.IsClient())
			return;
		foreach (CBMC_DeckBotsCheck active : s_aActive)
		{
			if (active.m_bFinished || active.m_fClientSeatedAt < 0)
				continue;
			InputManager input = GetGame().GetInputManager();
			input.ActivateContext("CarContext", 100);
			input.SetActionValue("CarThrust", active.m_fPlayerThrottle);
			input.SetActionValue("CarBrake", active.m_fPlayerBrake);
			input.SetActionValue("CarHandBrake", 0);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Inspect the native solver before deck restoration and presentation.
	static void RecordNativeMotion(float timeSlice)
	{
		foreach (CBMC_DeckBotsCheck active : s_aActive)
		{
			if (!active || active.m_bFinished || !active.m_Helm || active.m_Helm.CBMC_GetCheckPhase() < 1 || active.m_Helm.CBMC_GetCheckPhase() > 2) continue;
			float t = active.m_World.GetWorldTime() / 1000 - active.m_fBegin;
			foreach (CBMC_DeckBotVehicle vehicle : active.m_aVehicles)
				vehicle.MeasureNativeStep(t, timeSlice, active.MeasurementStage());
		}
	}

	//! Sample after physics restores world velocity and client playback places the drawn frame.
	static void RecordMotion()
	{
		foreach (CBMC_DeckBotsCheck active : s_aActive)
			active.MeasureMotion();
	}

	protected void MeasureMotion()
	{
		if (m_bFinished)
			return;
		if (!m_Helm)
		{
			Fail("test_ship_disappeared");
			return;
		}
		if (m_Helm.CBMC_GetCheckPhase() < 1 || m_Helm.CBMC_GetCheckPhase() > 2)
			return;

		float t = m_World.GetWorldTime() / 1000 - m_fBegin;
		MeasureAirbornePlayback(t);
		foreach (CBMC_DeckBotVehicle vehicle : m_aVehicles)
		{
			if (vehicle.Body)
			{
				float previous = vehicle.MostVelocityJump;
				vehicle.MeasureVelocity(m_Boat, t);
				if (vehicle.MostVelocityJump > previous)
					vehicle.VelocityJumpStage = MeasurementStage();
			}
		}
		if (!Replication.IsClient())
		{
			if (m_fClientFrom < 0)
				return;
			CBMC_DeckBotVehicle driven = m_Driven;
			Physics physics = driven.Body.GetPhysics();
			vector pose[4];
			physics.GetDirectWorldTransform(pose);
			vector relative = physics.GetVelocity() + m_Deck.GetAppliedShift(driven.Body) - m_Boat.GetPhysics().GetVelocityAt(pose[3]);
			driven.MeasureSpeed(vector.Dot(relative, pose[2]) * 3.6, t);
			driven.Advance(t);
			return;
		}
		foreach (CBMC_DeckBotVehicle vehicle : m_aVehicles)
		{
			if (vehicle.Body)
				Measure(vehicle, t);
		}
		if (m_Driven && m_fClientSeatedAt >= 0)
		{
			RplComponent replication = RplComponent.Cast(m_Driven.Body.FindComponent(RplComponent));
			bool mine = replication && replication.IsOwner();
			if (mine != m_bPlayerDriveOwned)
			{
				if (!mine && m_iPlayerStage >= 0 && m_iPlayerStage < 8)
					m_iPlayerOwnershipLosses++;
				Log(string.Format("event=driver_ownership check=deck-bots owned=%1 stage=%2 since_client_seated_s=%3 locked=%4 throttle=%5 brake=%6", mine, m_sPlayerStage, (t - m_fClientSeatedAt).ToString(-1, 3), m_Deck.IsLocked(m_Driven.Body), m_fPlayerThrottle, m_fPlayerBrake));
			}
			m_bPlayerDriveOwned = mine;
			if (mine)
				m_iPlayerOwnedFrames++;
			CameraManager cameras = GetGame().GetCameraManager();
			if (m_fParkingActionAt >= 0 && t - m_fParkingActionAt < HANDBRAKE_LEAN_SECONDS)
				m_DriverView.Restart();
			else if (t - m_fClientSeatedAt >= 2 && cameras && cameras.CurrentCamera())
			{
				float before = m_DriverView.MostJump;
				m_DriverView.Sample(m_Driven.Body, t, cameras.CurrentCamera());
				if (m_DriverView.MostJump > before)
					m_sCameraJumpStage = m_sPlayerStage;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void MeasureAirbornePlayback(float t)
	{
		if (!m_Flown || !m_Flown.Body)
			return;
		float height = m_Boat.CoordToLocal(m_Flown.Body.GetOrigin())[1];
		if (!m_bFlightGroundKnown)
		{
			m_fFlightGroundHeight = height;
			m_bFlightGroundKnown = true;
		}
		// A remote proxy's native contact cache is not a reliable airborne measurement.
		if (height - m_fFlightGroundHeight < FLIGHT_METRES * 0.5)
		{
			m_fAirborneFrom = -1;
			return;
		}
		if (m_fAirborneFrom < 0)
			m_fAirborneFrom = t;
		float unsupported = t - m_fAirborneFrom;
		m_fAirborneCovered = Math.Max(m_fAirborneCovered, unsupported);
		if (unsupported > 3 && m_Deck.CBMC_HasDeckPlayback(m_Flown.Body))
			m_fPlaybackWhileAirborne = Math.Max(m_fPlaybackWhileAirborne, unsupported);
	}

	protected void JudgeAirbornePlayback(string peer)
	{
		if (!m_Flown)
			return;
		Case("airborne_leaves_deck_playback_on_" + peer, m_fAirborneCovered >= 5 && m_fPlaybackWhileAirborne == 0, string.Format("continuous_airborne_s=%1 still_published_after_airborne_s=%2 release_limit_s=3", m_fAirborneCovered.ToString(-1, 2), m_fPlaybackWhileAirborne.ToString(-1, 2)));
	}

	protected void Measure(CBMC_DeckBotVehicle vehicle, float t)
	{
		float previousFrame = vehicle.MostJump;
		float previousSpeed = vehicle.MostSpeedJump;
		t = vehicle.Sample(m_Boat, t);
		if (vehicle.MostJump > previousFrame)
			vehicle.FrameJumpStage = MeasurementStage();
		if (vehicle.MostSpeedJump > previousSpeed)
			vehicle.SpeedJumpStage = MeasurementStage();
		float slip = Slip(vehicle);
		vehicle.MostSlip = Math.Max(vehicle.MostSlip, slip);
		if (slip > SKID_SLIP)
		{
			if (vehicle.SquealFrames == 0)
			{
				vehicle.FirstSquealAt = t;
				float seated = -1;
				if (m_fClientSeatedAt >= 0)
					seated = m_World.GetWorldTime() / 1000 - m_fBegin - m_fClientSeatedAt;
				VehicleWheeledSimulation wheels = VehicleWheeledSimulation.Cast(vehicle.Body.FindComponent(VehicleWheeledSimulation));
				RplComponent replication = RplComponent.Cast(vehicle.Body.FindComponent(RplComponent));
				Log(string.Format("event=first_tyre_squeal check=deck-bots vehicle=%1 at_t=%2 since_client_seated_s=%3 slip=%4 throttle=%5 brake=%6 handbrake=%7 client_owned=%8", vehicle.Situation, t.ToString(-1, 3), seated.ToString(-1, 3), slip, wheels.GetThrottle(), wheels.GetBrake(), wheels.IsHandbrakeOn(), replication && replication.IsOwner()));
			}
			vehicle.SquealFrames++;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The largest tyre slip, lateral or along the wheel, of any wheel.
	protected float Slip(CBMC_DeckBotVehicle vehicle)
	{
		float slip;
		foreach (int signal : vehicle.Slips)
		{
			slip = Math.Max(slip, Math.AbsFloat(vehicle.Signals.GetSignalValue(signal)));
		}
		return slip;
	}

	//------------------------------------------------------------------------------------------------
	protected string MeasurementStage()
	{
		if (m_fClientSeatedAt < 0)
			return "bot";
		return m_sPlayerStage;
	}

	protected void Judge(CBMC_DeckBotVehicle vehicle)
	{
		string situation = vehicle.Situation;
		if (vehicle == m_Driven)
			Case("no_speed_jump_client_driver_on_client", vehicle.VelocityPassed(), vehicle.VelocityDetails() + " stage=" + vehicle.VelocityJumpStage);
		Case("no_frame_jump_" + situation + "_on_client", vehicle.Frames > 2 && vehicle.MostJump < CBMC_DeckVehicleWatch.FRAME_JUMP_METRES, string.Format("frames=%1 most_jump_m=%2 at_t=%3 limit_m=%4 stage=%5", vehicle.Frames, vehicle.MostJump.ToString(-1, 3), vehicle.JumpAt.ToString(-1, 2), CBMC_DeckVehicleWatch.FRAME_JUMP_METRES, vehicle.FrameJumpStage));
		Case("no_speedometer_jump_" + situation + "_on_client", vehicle.Speedometer >= 0 && vehicle.Frames > 2 && vehicle.MostSpeedJump < CBMC_DeckVehicleWatch.SPEEDOMETER_JUMP, string.Format("signal_found=%1 reading=%2..%3 most_jump=%4 at_t=%5 limit=%6 stage=%7", vehicle.Speedometer >= 0, vehicle.SpeedLow.ToString(-1, 2), vehicle.SpeedHigh.ToString(-1, 2), vehicle.MostSpeedJump.ToString(-1, 2), vehicle.SpeedJumpAt.ToString(-1, 2), CBMC_DeckVehicleWatch.SPEEDOMETER_JUMP, vehicle.SpeedJumpStage));
		if (!vehicle.Heli)
			Case("no_tyre_squeal_" + situation + "_on_client", vehicle.Frames > 2 && !vehicle.Slips.IsEmpty() && vehicle.SquealFrames == 0, string.Format("slip_signals=%1 most_slip=%2 frames_over_skid_sound=%3 skid_sound_slip=%4 first_at_t=%5", vehicle.Slips.Count(), vehicle.MostSlip.ToString(-1, 3), vehicle.SquealFrames, SKID_SLIP, vehicle.FirstSquealAt.ToString(-1, 3)));
	}

	//------------------------------------------------------------------------------------------------
	protected float ShipSpeed()
	{
		vector ship[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		return vector.Dot(m_Boat.GetPhysics().GetVelocity(), ship[2]);
	}

	//------------------------------------------------------------------------------------------------
	//! How fast the body rises against the deck under it, along the ship's up.
	protected float ClimbSpeed(IEntity body)
	{
		Physics physics = body.GetPhysics();
		vector pose[4];
		physics.GetDirectWorldTransform(pose);
		vector relative = physics.GetVelocity() - m_Boat.GetPhysics().GetVelocityAt(pose[3]);
		return vector.Dot(relative, m_Boat.GetTransformAxis(1));
	}

	//------------------------------------------------------------------------------------------------
	//! The body's centre of mass in the ship's model frame, from both physics poses of the last step.
	protected vector BodyLocal(IEntity body)
	{
		vector ship[4];
		vector pose[4];
		Physics shipPhysics = m_Boat.GetPhysics();
		shipPhysics.GetDirectWorldTransform(ship);
		body.GetPhysics().GetDirectWorldTransform(pose);
		vector offset = pose[3] - ship[3];
		return Vector(vector.Dot(offset, ship[0]), vector.Dot(offset, ship[1]), vector.Dot(offset, ship[2])) + shipPhysics.GetCenterOfMass();
	}

	//------------------------------------------------------------------------------------------------
	//! However the server ends, the client judges what it measured and ends too.
	override protected void End()
	{
		if (!Replication.IsClient() && m_Helm)
			m_Helm.CBMC_SetCheckPhase(3);
		m_fPlayerThrottle = 0;
		m_fPlayerBrake = 0;
		if (Replication.IsClient() && m_fClientSeatedAt >= 0)
		{
			InputManager input = GetGame().GetInputManager();
			input.SetActionValue("CarThrust", 0);
			input.SetActionValue("CarBrake", 0);
			input.SetActionValue("CarHandBrake", 0);
		}
		s_aActive.RemoveItem(this);
		super.End();
	}
}

//! Read membership without changing carry, physics or the publication stream.
modded class CBM_FlightDeckComponent
{
	bool CBMC_HasDeckPlayback(IEntity body)
	{
		RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
		return replication && m_aHeldIds.Contains(replication.Id());
	}
}

//! Core orders this system before vehicle simulation; the slow car's pedals use that point.
modded class FuelConsumptionSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		super.OnUpdatePoint(args);
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
			CBMC_DeckBotsCheck.BeforeVehicleSystems(GetWorld());
	}
}

//! The client measures each frame once the deck presentation has placed it.
modded class FireDamageSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
		{
			CBMC_DeckBotsCheck.RecordNativeMotion(args.GetTimeSliceSeconds());
			CBMC_DeckMpCheck.RecordNativeMotion(args.GetTimeSliceSeconds());
		}

		if (args.GetPoint() == WorldSystemPoint.FrameStart || args.GetPoint() == WorldSystemPoint.BeforeFixedFrame)
			CBMC_DeckBotsCheck.ApplyPlayerControls();
		super.OnUpdatePoint(args);
		if (args.GetPoint() == WorldSystemPoint.PostFrame)
			CBMC_DeckBotsCheck.RecordMotion();
	}
}
