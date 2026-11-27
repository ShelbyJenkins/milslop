//! Dedicated-server/client regression for a driven vehicle on the deck: native interactions and motion.
//! A client enters, starts, drives and exits a car during a sustained turn; cargo then slides and recovers.
//! Both peers judge each phase. The helicopter variant retains its native takeoff and landing sequence.
class CBMC_DeckMpCheck : CBMC_Check
{
	static const float CLIENT_CALM_SECONDS = 2;
	static const float SEAT_TIMEOUT_SECONDS = 150;
	static const float SEATED_SETTLE_SECONDS = 8;
	//! The cruise counts once the ship has held this speed ahead for CRUISE_SETTLE_SECONDS.
	static const float CRUISE_SPEED = 2.5;
	static const float CRUISE_SETTLE_SECONDS = 5;
	static const float CRUISE_TIMEOUT_SECONDS = 90;
	static const float WINDOW_SECONDS = 30;
	//! How far from its config spot a vehicle is looked for.
	static const float FIND_METRES = 5;
	//! The client's copy on the deck: how far from its mean place it may stand through the window, and
	//! the most it may move between two frames. A remote proxy follows its server in network updates
	//! with a few centimetres of wobble.
	static const float CLIENT_PLACE_METRES = 0.15;
	static const float CLIENT_JUMP_METRES = 0.1;
	//! The share of the window's frames in which the deck's track must place the vehicle on the client.
	static const float HELD_SHARE = 0.99;
	//! How long the seated driver leaves the controls alone, for the deck to hold the car again.
	static const float IDLE_SECONDS = 4;
	//! How long the landed helicopter is watched after its engine stops.
	static const float LANDED_SECONDS = 10;
	//! The drive along the deck: throttle, then brake, then a stand. The throttle is a keyboard's,
	//! well past the deck's rolling hold, which a lighter throttle may not overcome.
	static const float DRIVE_THROTTLE = 0.8;
	static const float DRIVE_SECONDS = 2;
	static const float BRAKE_SECONDS = 1;
	static const float ENGINE_START_SECONDS = 15;
	static const float STAND_SECONDS = 3;
	//! The start of a drive is measured apart from the steady drive; both must stay within the jump limit.
	static const float HAND_OVER_SECONDS = 0.5;
	//! The helicopter's flight: how long its rotor takes to spin up once its engine is on (about 25 s
	//! for the UH-1H), the height above its place it climbs to, the hover, and the time a stage may
	//! take.
	static const float SPIN_UP_SECONDS = 40;
	static const float SPIN_UP_TIMEOUT_SECONDS = 90;
	static const float FLIGHT_METRES = 1.5;
	static const float HOVER_SECONDS = 5;
	static const float FLIGHT_STAGE_SECONDS = 40;
	//! A copy that has just become a remote proxy catches up with the server's over this long.
	static const float CATCH_UP_SECONDS = 1;

	protected static ref array<CBMC_DeckMpCheck> s_aActive = {};

	protected bool m_bHeli;
	protected int m_iPoweredOwnerLossFrames;
	protected vector m_vSpot;
	protected CBM_FlightDeckComponent m_Deck;
	protected CBM_DeckHierarchyBoatDriveComponent m_Drive;
	protected float m_fEntrySpeed;
	protected ref CBMC_ManeuverWatch m_Motion = new CBMC_ManeuverWatch();
	protected bool m_bTurning;
	protected ChimeraCharacter m_Pilot;
	protected bool m_bEngineSeen;
	protected bool m_bEngineStopped;
	//! Server: the longest it owned the car while a player sat at its wheel.
	protected float m_fServerOwnedSeated;
	protected float m_fServerOwnedSeatedMost;
	protected bool m_bInteractionsJudged;
	protected bool m_bExitJudged;
	protected int m_iCargoPhase;
	protected float m_fCargoPhaseAt;
	protected bool m_bCargoReleased;
	protected float m_fCargoRelockedAt = -1;
	protected vector m_vCargoRecoveryStart;
	protected float m_fCargoForward;
	protected float m_fCargoBacktrack;
	protected float m_fCargoKickRemaining;
	protected Vehicle m_Vehicle;
	protected IEntity m_Cargo;
	protected bool m_bCargoSeen;
	protected vector m_vCargoStart;
	protected float m_fCargoSpread;
	protected RplComponent m_Replication;
	protected VehicleHelicopterSimulation m_HeliSimulation;
	protected ref CBMC_DeckInteraction m_Interaction = new CBMC_DeckInteraction();
	protected int m_iUiExitStage, m_iUiExits;
	protected float m_fUiStageAt = -1;
	protected float m_fUiClosest = 100;
	protected float m_fUiContactMin, m_fUiContactMax;
	protected float m_fUiWalkFrom, m_fUiWalkAway;
	protected ref FileHandle m_Data;

	protected float m_fSeatedAt = -1;
	protected bool m_bEntryRequested;
	protected float m_fCruiseSpeedFrom = -1;
	protected float m_fCruiseLow;
	protected float m_fCruiseHigh;
	protected float m_fWindowFrom = -1;
	protected bool m_bWindowDone;

	//! Parked-window frames on the deck's track, mean place, largest frame movement and spread.
	protected int m_iFrames;
	protected int m_iKeptFrames;
	protected vector m_vSumX;
	protected vector m_vOrigin;
	protected float m_fMostJump;
	protected bool m_bHasLast;
	protected vector m_vLast;
	protected ref array<vector> m_aPlaces = {};

	//! The car's interactions on the client: their stage and when it began.
	protected string m_sHandBack = "waiting";
	protected float m_fHandBackFrom;
	//! Client frames from seating to the exit order in which the driver's machine did not own the car.
	protected int m_iSeatedOwnerLossFrames;
	//! The drive along the deck: its start, the farthest it went, the largest step off its line and how
	//! many steps were over 3 cm, both while the client drives it, and the largest step in a hand-over.
	protected vector m_vDriveStart;
	protected float m_fDriveDistance;
	protected float m_fDriveJump;
	protected int m_iDriveJumps;
	protected int m_iDriveFrames;
	protected float m_fHandOverJump;
	protected float m_fHandOverFrom;
	protected float m_fDriveLastAt;
	protected float m_fDriveBeforeAt;
	protected bool m_bDriveMine;
	protected bool m_bHasBeforeLast;
	protected bool m_bEngineAsked;
	protected SCR_EngineAction m_EngineAction;
	protected bool m_bStartupInterrupted;
	protected int m_iEntryDoor;
	protected float m_fAtDoor = -1;
	protected bool m_bExitRequested;
	protected bool m_bExitRagdoll;
	protected float m_fExitedAt = -1;
	protected float m_fExitSpeed;
	protected float m_fExitSampleAt;
	protected float m_fExitDistance;
	protected vector m_vExitLast;
	protected float m_fInteractionMinimumSpeed = 1000;
	protected float m_fCarThrottle;
	protected float m_fCarHandbrake;
	protected vector m_vBeforeLast;

	//! The helicopter's flight on the client: its stage, the pilot's controls and its place.
	protected string m_sStage = "parked";
	protected float m_fStageFrom;
	protected vector m_vPlace;
	protected vector m_vFlightLast;
	protected vector m_vFlightVelocity;
	protected float m_fHeight;
	protected float m_fCollective = -1;
	protected float m_fHoverCollective = -0.3;
	protected float m_fCyclicForward;
	protected float m_fCyclicAside;
	protected float m_fAntiTorque;
	protected int m_iControlCalls;
	protected float m_fEngineStartedAt = -1;
	protected float m_fEngineOnAt = -1;
	protected float m_fSpunUpAt = -1;
	protected float m_fTookOffAt = -1;
	protected float m_fLandedAt = -1;
	protected float m_fShutDownAt = -1;
	protected int m_iLandedOwnerLossFrames;
	protected float m_fLandedJump;
	protected float m_fTouchdownJump;
	protected ref CBMC_DeckVehicleWatch m_FlightView;
	protected ref CBMC_DeckVehicleWatch m_LandingView;
	protected string m_sLandingJumpStage;
	protected string m_sLandingJumpState;
	protected string m_sFlightJumpStage;
	protected string m_sFlightSpeedStage;
	protected string m_sFlightVelocityStage;
	protected bool m_bFlightJudged;
	//! The helicopter's flight as the server sees its copy.
	protected float m_fFreedAt = -1;
	protected string m_sFreedReason;
	protected string m_sFreedDetails;
	protected float m_fRelockedAt = -1;
	protected bool m_bServerFlown;
	protected bool m_bServerAirborne;
	protected int m_iAirborneFrames;
	protected int m_iAirborneHeldFrames;
	protected float m_fFirstAirborneHoldAt = -1;

	//------------------------------------------------------------------------------------------------
	override bool RunsOnClients() { return true; }

	//! Beside the helicopter group, the second client drives the car once its jeep drive is done.
	override bool RunsOnThisClient()
	{
		if (m_Settings && m_Settings.m_eCheck == CBM_DeckAcceptance.CAR)
			return !CBM_DeckViewRecorderComponent.IsActor();
		return super.RunsOnThisClient();
	}

	protected void Activate()
	{
		if (!s_aActive.Contains(this))
			s_aActive.Insert(this);
	}

	//! The server waits longer for that client, which comes from its jeep drive.
	protected float SeatTimeout()
	{
		if (m_Settings && !m_bHeli)
			return 2 * SEAT_TIMEOUT_SECONDS;
		return SEAT_TIMEOUT_SECONDS;
	}

	//! Two groups in one session each keep their own data file.
	protected string DataPath()
	{
		if (m_Settings && !m_bHeli)
			return "$profile:deck-mp-car.csv";
		return "$profile:deck-mp.csv";
	}

	//------------------------------------------------------------------------------------------------
	static string MachineName()
	{
		if (Replication.IsClient())
			return "client";

		return "server";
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
		if (!settings || (settings.m_eCheck != CBM_DeckAcceptance.CAR && settings.m_eCheck != CBM_DeckAcceptance.HELICOPTER))
		{
			Fail("select_car_or_helicopter_on_deck_test_in_workbench");
			return false;
		}
		m_bHeli = settings.m_eCheck == CBM_DeckAcceptance.HELICOPTER;
		m_vSpot = settings.m_vCarSpot;
		if (m_bHeli)
			m_vSpot = settings.m_vHelicopterSpot;
		return true;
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
		Activate();

		if (Replication.IsClient())
		{
			m_Data = FileIO.OpenFile(DataPath(), FileMode.WRITE);
			if (m_Data)
				m_Data.WriteLine("t,ship_speed,owned,carried,local_x,local_y,local_z,stage,hand_back,collective,rpm,cargo_x,cargo_z");

			Log(string.Format("event=deck_mp_setup machine=client vehicle=%1 spot=%2", VehicleKind(), m_vSpot));
			return;
		}

		m_Drive = CBM_DeckHierarchyBoatDriveComponent.Cast(m_Boat.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
		if (!m_Drive || Math.AbsFloat(m_Drive.GetMultiplayerCheckRudder()) < 0.5)
		{
			Fail("drive_missing");
			return;
		}
		m_Drive.SetCruiseSpeed(m_Drive.GetMultiplayerCheckSpeed());
		m_Drive.SetPaused(true);
		m_Helm.CBMC_SetCheckPhase(0);

		// The check's own start is the drive's full order at once.
		m_Drive.SetAcceleration(0);
		if (!FindVehicle())
		{
			Fail("vehicle_missing kind=" + VehicleKind());
			return;
		}

		m_Data = FileIO.OpenFile(DataPath(), FileMode.WRITE);
		if (m_Data)
			m_Data.WriteLine("t,ship_speed,locked,carried,owned,local_x,local_y,local_z,engine,rpm,cargo_x,cargo_z");

		Log(string.Format("event=deck_mp_setup machine=server vehicle=%1 name=%2 spot=%3 cruise_target=%4", VehicleKind(), m_Vehicle.GetName(), m_vSpot, m_Drive.GetCruiseSpeed()));
		Log(string.Format("event=ready check=%1", m_sName));
	}

	//------------------------------------------------------------------------------------------------
	//! Measure the container's deck-relative drift through the parked window.
	protected void SampleCargo()
	{
		if (!m_Cargo || !m_Cargo.GetPhysics())
			return;

		vector cargo = BodyLocal(m_Cargo);
		vector place = Vector(cargo[0], 0, cargo[2]);
		if (!m_bCargoSeen)
		{
			m_bCargoSeen = true;
			m_vCargoStart = place;
		}

		m_fCargoSpread = Math.Max(m_fCargoSpread, vector.Distance(place, m_vCargoStart));
	}

	//------------------------------------------------------------------------------------------------
	//! The deck world's cargo container's place on the deck, for the CSV.
	protected string CargoColumns()
	{
		if (!m_Cargo)
			m_Cargo = m_World.FindEntityByName(GetDeckSettings().m_sCargoName);

		if (!m_Cargo || !m_Cargo.GetPhysics())
			return ",,";

		vector cargo = BodyLocal(m_Cargo);
		return string.Format(",%1,%2", cargo[0].ToString(-1, 3), cargo[2].ToString(-1, 3));
	}

	//------------------------------------------------------------------------------------------------
	protected string VehicleKind()
	{
		if (m_bHeli)
			return "heli";

		return "car";
	}

	//------------------------------------------------------------------------------------------------
	//! The config's vehicle near its spot on the deck. A client cannot find a replicated vehicle of
	//! the world's layer by name, so both machines look for it by place.
	protected bool FindVehicle()
	{
		m_Vehicle = null;
		m_World.QueryEntitiesBySphere(m_Boat.CoordToParent(m_vSpot), FIND_METRES, AddVehicle, null, EQueryEntitiesFlags.ALL);
		if (!m_Vehicle)
			return false;

		m_Replication = RplComponent.Cast(m_Vehicle.FindComponent(RplComponent));
		m_HeliSimulation = VehicleHelicopterSimulation.Cast(m_Vehicle.FindComponent(VehicleHelicopterSimulation));
		if (m_bHeli)
		{
			m_FlightView = new CBMC_DeckVehicleWatch();
			m_FlightView.Body = m_Vehicle;
			m_LandingView = new CBMC_DeckVehicleWatch();
			m_LandingView.Body = m_Vehicle;
			m_FlightView.Signals = SignalsManagerComponent.Cast(m_Vehicle.FindComponent(SignalsManagerComponent));
			if (m_FlightView.Signals)
				m_FlightView.Speedometer = m_FlightView.Signals.FindSignal("airspeed");
		}
		return m_Replication != null;
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddVehicle(IEntity entity)
	{
		Vehicle vehicle = Vehicle.Cast(entity);
		if (!vehicle || vehicle == m_Boat)
			return true;

		bool kind = vehicle.FindComponent(VehicleWheeledSimulation) != null;
		if (m_bHeli)
			kind = vehicle.FindComponent(VehicleHelicopterSimulation) != null;

		if (kind)
		{
			m_Vehicle = vehicle;
			return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (!Replication.IsClient())
		{
			m_Helm.StartEngine();
			m_Helm.SetThrottle(Math.Clamp((m_Drive.GetMultiplayerCheckSpeed() - ShipSpeed()) * 0.35, 0, 1));
			m_bTurning = m_bTurning || ShipSpeed() >= 9;
			if (m_bTurning)
				m_Helm.SetRudder(m_Drive.GetMultiplayerCheckRudder());
			m_Helm.CBMC_SetSteady(CruiseIsSteady(t, ShipSpeed()));
		}
		if (!m_bHeli && m_Helm.CBMC_GetCheckPhase() >= 2)
		{
			RecoverCargo(t);
			return;
		}
		if (Replication.IsClient())
			UpdateClient(t, timeSlice);
		else
			UpdateServer(t);
	}

	//------------------------------------------------------------------------------------------------
	protected float ShipSpeed()
	{
		vector ship[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		return vector.Dot(m_Boat.GetPhysics().GetVelocity(), ship[2]);
	}

	//------------------------------------------------------------------------------------------------
	protected float RequiredCruiseSpeed()
	{
		return Math.Max(CRUISE_SPEED, m_fEntrySpeed * 0.9);
	}

	//! The server judges the plateau on its own ship. Clients read its answer: the speed of their
	//! copy wobbles with every frame hitch.
	protected bool CruiseIsSteady(float t, float speed)
	{
		if (Replication.IsClient())
			return m_Helm.CBMC_IsSteady();
		if (speed < CRUISE_SPEED || speed < m_fCruiseLow || speed > m_fCruiseHigh)
		{
			m_fCruiseSpeedFrom = t;
			m_fCruiseLow = speed - 0.05;
			m_fCruiseHigh = speed + 0.05;
			return false;
		}
		return m_fCruiseSpeedFrom >= 0 && t - m_fCruiseSpeedFrom >= CRUISE_SETTLE_SECONDS;
	}

	//! Both peers require sustained cruise; the proportional autopilot can settle below its target.
	protected void TrackCruise(float t, float speed)
	{
		if (m_fWindowFrom < 0 && CruiseIsSteady(t, speed))
		{
			m_fWindowFrom = t;
			Log(string.Format("event=deck_mp_phase machine=%1 phase=window t=%2 ship_speed=%3", MachineName(), t.ToString(-1, 2), speed.ToString(-1, 2)));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Adds a frame of the window: the place on the deck, and whether the vehicle was held.
	protected void Sample(vector local, bool kept)
	{
		vector place = Vector(local[0], 0, local[2]);
		if (m_iFrames == 0)
			m_vOrigin = place;

		vector offset = place - m_vOrigin;
		m_iFrames++;
		if (kept)
			m_iKeptFrames++;

		m_vSumX = m_vSumX + offset;
		m_aPlaces.Insert(place);
		if (m_bHasLast)
			m_fMostJump = Math.Max(m_fMostJump, vector.Distance(place, m_vLast));

		m_vLast = place;
		m_bHasLast = true;
	}

	//------------------------------------------------------------------------------------------------
	//! The farthest frame of the window from its mean place.
	protected float WindowSpread()
	{
		if (m_iFrames == 0)
			return 0;

		float frames = m_iFrames;
		vector mean = m_vOrigin + m_vSumX * (1 / frames);
		float spread;
		foreach (vector place : m_aPlaces)
		{
			spread = Math.Max(spread, vector.Distance(place, mean));
		}

		return spread;
	}

	//------------------------------------------------------------------------------------------------
	//! The server: waits for the client's player in the vehicle's driver or pilot seat, runs the ship
	//! up and judges its own copy through the window; with the helicopter, also its flight.
	protected void UpdateServer(float t)
	{
		if (!m_Vehicle)
			return;

		float speed = ShipSpeed();
		vector local = BodyLocal(m_Vehicle);
		bool locked = m_Deck.IsLocked(m_Vehicle);
		if (m_Data)
		{
			float rpm;
			bool engine = m_Vehicle.GetVehicleController().IsEngineOn();
			if (m_HeliSimulation)
			{
				rpm = m_HeliSimulation.RotorGetRPM(0);
				engine = m_HeliSimulation.EngineIsOn();
			}

			m_Data.WriteLine(string.Format("%1,%2,%3,%4,%5,%6,%7,%8,%9", t.ToString(-1, 3), speed.ToString(-1, 3), locked, m_Deck.IsCarrying(m_Vehicle), m_Replication.IsOwner(), local[0].ToString(-1, 4), local[1].ToString(-1, 4), local[2].ToString(-1, 4), engine) + "," + rpm.ToString(-1, 0) + CargoColumns());
		}

		if (m_fSeatedAt < 0)
		{
			BaseCompartmentSlot slot = m_Vehicle.GetVehicleController().GetPilotCompartmentSlot();
			if (slot && slot.GetOccupant())
			{
				m_Pilot = ChimeraCharacter.Cast(slot.GetOccupant());
				m_fEntrySpeed = speed;
				m_fSeatedAt = t;
				Case("seated", true, string.Format("after_s=%1", t.ToString(-1, 1)));
				return;
			}

			if (t >= SeatTimeout() || m_Helm.m_bCBMCClientEnded)
			{
				Case("seated", false, string.Format("waited_s=%1 client_ended=%2", t.ToString(-1, 1), m_Helm.m_bCBMCClientEnded));
				Finish();
			}

			return;
		}
		m_Motion.Sample(m_Boat);

		if (t - m_fSeatedAt >= SEATED_SETTLE_SECONDS)
			TrackCruise(t, speed);

		if (m_fWindowFrom < 0)
		{
			if (t - m_fSeatedAt > SEATED_SETTLE_SECONDS + CRUISE_TIMEOUT_SECONDS)
			{
				Case("reaches_cruise", false, string.Format("ship_speed=%1", speed.ToString(-1, 2)));
				Finish();
			}

			return;
		}

		if (!m_bWindowDone)
		{
			Sample(local, locked);
			if (t - m_fWindowFrom < WINDOW_SECONDS)
				return;

			m_bWindowDone = true;
			m_vPlace = local;
			Case("held_with_its_player_aboard", m_iFrames > 0 && m_iKeptFrames == m_iFrames, string.Format("frames=%1 held=%2", m_iFrames, m_iKeptFrames));
			Case("held_within_spring_travel_on_server", WindowSpread() < CBM_FlightDeckComponent.CARGO_SPRING_METRES, string.Format("spread_cm=%1 limit_cm=%2", (WindowSpread() * 100).ToString(-1, 2), CBM_FlightDeckComponent.CARGO_SPRING_METRES * 100));
			m_Helm.CBMC_SetCheckPhase(1);
		}
		if (!m_bHeli)
		{
			ObserveCar(t, local);
			return;
		}

		// The helicopter's flight, as the server's copy shows it: freed in the climb, held again once
		// it has landed.
		if (m_fFreedAt < 0 && !locked)
		{
			m_fFreedAt = t;
			m_sFreedReason = m_Deck.GetLastRelease(m_Vehicle);
			m_sFreedDetails = m_Deck.GetLastReleaseDetails(m_Vehicle);
			Log(string.Format("event=deck_mp_phase machine=server phase=freed t=%1 reason=%2 local=%3 %4", t.ToString(-1, 2), m_sFreedReason, local, m_sFreedDetails));
		}

		float height = local[1] - m_vPlace[1];
		bool landed = height < 0.15 && m_HeliSimulation.HasAnyGroundContact();
		if (height > 0.3)
			m_bServerAirborne = true;
		else if (landed)
			m_bServerAirborne = false;
		if (m_bServerAirborne)
		{
			m_iAirborneFrames++;
			if (locked)
			{
				m_iAirborneHeldFrames++;
				if (m_fFirstAirborneHoldAt < 0)
				{
					m_fFirstAirborneHoldAt = t;
					Log(string.Format("event=deck_mp_phase machine=server phase=held_airborne t=%1 height_m=%2 reason=%3", t.ToString(-1, 3), height.ToString(-1, 3), m_Deck.GetLastRelease(m_Vehicle)));
				}
			}
		}
		if (m_fFreedAt >= 0 && height > FLIGHT_METRES * 0.8)
			m_bServerFlown = true;

		if (m_fFreedAt >= 0 && m_bServerFlown && m_fRelockedAt < 0 && locked && landed)
		{
			m_fRelockedAt = t;
			Log(string.Format("event=deck_mp_phase machine=server phase=relocked t=%1 local=%2", t.ToString(-1, 2), local));
		}

		if (m_Helm.m_iCBMCClientPhase != 2 && !m_Helm.m_bCBMCClientEnded && t - m_fWindowFrom < WINDOW_SECONDS + SPIN_UP_TIMEOUT_SECONDS + 6 * FLIGHT_STAGE_SECONDS)
			return;

		Case("takes_off_free_on_server", m_fFreedAt >= 0 && (m_sFreedReason == "rise" || m_sFreedReason == "broken") && m_bServerFlown, string.Format("freed_t=%1 reason=%2 flown=%3 %4", m_fFreedAt.ToString(-1, 2), m_sFreedReason, m_bServerFlown, m_sFreedDetails));
		Case("stays_free_while_airborne_on_server", m_iAirborneFrames > 0 && m_iAirborneHeldFrames == 0, string.Format("airborne_frames=%1 held_frames=%2 first_held_t=%3", m_iAirborneFrames, m_iAirborneHeldFrames, m_fFirstAirborneHoldAt.ToString(-1, 3)));
		Case("lands_and_locks_on_server", m_fRelockedAt >= 0, string.Format("relocked_t=%1", m_fRelockedAt.ToString(-1, 2)));
		Case("ship_turning_through_flight", m_Motion.Passed(RequiredCruiseSpeed() - 0.15), m_Motion.Describe());
		CBMC_CharacterState exited = CBMC_CharacterState.Read(m_Pilot, m_Boat);
		Case("helicopter_exit_replicated_alive", exited.IsAlive() && exited.m_fHealth >= 99.9 && exited.m_bLinked && !exited.m_bSeated && !exited.m_bRagdoll, exited.Describe());
		Case("no_speed_jump_flight_on_server", m_FlightView.VelocityPassed(), m_FlightView.VelocityDetails());
		Finish();
	}

	//------------------------------------------------------------------------------------------------
	//! The client: seats its player as the vehicle's driver or pilot and judges its copy on the deck
	//! through the window; then gives the car throttle, or flies the helicopter.
	protected void UpdateClient(float t, float timeSlice)
	{
		if (!m_Vehicle)
		{
			if (!FindVehicle())
			{
				if (t >= SEAT_TIMEOUT_SECONDS)
				{
					Case("seated_on_client", false, "vehicle_not_found");
					Finish();
				}

				return;
			}
		}

		if (m_fAtDoor < 0) m_Motion.Sample(m_Boat);
		bool turning = Math.AbsFloat(m_Motion.Degrees) >= 10;
		if (m_fAtDoor < 0 && (!CruiseIsSteady(t, ShipSpeed()) || !turning))
		{
			if (t >= CRUISE_TIMEOUT_SECONDS)
			{
				Case("ship_underway_before_entry", false, string.Format("speed_mps=%1 turned_deg=%2", ShipSpeed(), m_Motion.Degrees));
				Finish();
			}
			return;
		}
		if (m_fAtDoor < 0)
		{
			m_fEntrySpeed = ShipSpeed();
			m_Motion = new CBMC_ManeuverWatch();
		}
		m_Motion.Sample(m_Boat);
		m_fInteractionMinimumSpeed = Math.Min(m_fInteractionMinimumSpeed, ShipSpeed());
		if (m_fSeatedAt < 0 && !Seat(t))
			return;

		float speed = ShipSpeed();
		bool mine = m_Replication.IsOwner();
		vector local = BodyLocal(m_Vehicle);
		if (m_Data)
		{
			float rpm;
			if (m_HeliSimulation)
				rpm = m_HeliSimulation.RotorGetRPM(0);

			m_Data.WriteLine(string.Format("%1,%2,%3,%4,%5,%6,%7,%8,%9", t.ToString(-1, 3), speed.ToString(-1, 3), mine, m_Deck.IsCarrying(m_Vehicle), local[0].ToString(-1, 4), local[1].ToString(-1, 4), local[2].ToString(-1, 4), m_sStage, m_sHandBack) + string.Format(",%1,%2", m_fCollective.ToString(-1, 3), rpm.ToString(-1, 0)) + CargoColumns());
		}

		if (m_bHeli)
		{
			Fly(t, timeSlice, local, mine);
			// Also set each frame, should the controller's own hook not run for this pilot.
			HelicopterControllerComponent controller = HelicopterControllerComponent.Cast(m_Vehicle.GetVehicleController());
			if (controller)
				ApplyHelicopterControls(controller);
		}

		if (t - m_fSeatedAt >= SEATED_SETTLE_SECONDS)
			TrackCruise(t, speed);
		if (m_fWindowFrom < 0)
		{
			if (t - m_fSeatedAt > SEATED_SETTLE_SECONDS + CRUISE_TIMEOUT_SECONDS + 20)
			{
				Case("reaches_cruise", false, string.Format("ship_speed=%1", speed.ToString(-1, 2)));
				Finish();
			}

			return;
		}

		if (!m_bWindowDone)
		{
			SampleCargo();
			Sample(local, m_Deck.CBMC_HasDeckPlayback(m_Vehicle));
			if (t - m_fWindowFrom < WINDOW_SECONDS)
				return;

			m_bWindowDone = true;
			float kept = m_iKeptFrames;
			float share;
			if (m_iFrames > 0)
				share = kept / m_iFrames;

			if (!m_bHeli)
				Case("deck_holds_it_on_client", share >= HELD_SHARE, string.Format("frames=%1 on_deck_track=%2 share=%3", m_iFrames, m_iKeptFrames, share.ToString(-1, 3)));
			Case("keeps_place_on_client", m_iFrames > 0 && WindowSpread() < CLIENT_PLACE_METRES, string.Format("spread_m=%1 limit_m=%2", WindowSpread().ToString(-1, 3), CLIENT_PLACE_METRES));
			Case("no_jump_on_client", m_iFrames > 1 && m_fMostJump < CLIENT_JUMP_METRES, string.Format("most_jump_m=%1 limit_m=%2", m_fMostJump.ToString(-1, 3), CLIENT_JUMP_METRES));
			Case("cargo_keeps_place_on_client", m_bCargoSeen && m_fCargoSpread < CLIENT_PLACE_METRES, string.Format("seen=%1 spread_m=%2 limit_m=%3", m_bCargoSeen, m_fCargoSpread.ToString(-1, 3), CLIENT_PLACE_METRES));
			m_fHandBackFrom = t;
			m_bHasLast = false;
		}

		if (m_bHeli)
		{
			if (m_sStage == "done" || m_sStage == "failed" || (m_sStage != "parked" && t - m_fStageFrom > FLIGHT_STAGE_SECONDS) || (m_sStage == "parked" && m_fSpunUpAt < 0 && t - m_fWindowFrom > WINDOW_SECONDS + SPIN_UP_TIMEOUT_SECONDS))
				JudgeFlight(t);

			return;
		}

		if (m_Helm.CBMC_GetCheckPhase() == 1 && !m_bInteractionsJudged)
			HandBack(t, timeSlice, mine, local);
	}

	//------------------------------------------------------------------------------------------------
	//! Seats the client's player in the vehicle's driver or pilot seat; true once seated.
	protected bool Seat(float t)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!character)
		{
			if (t >= SEAT_TIMEOUT_SECONDS)
			{
				Case("seated_on_client", false, "no_player_character");
				Finish();
			}

			return false;
		}

		BaseCompartmentSlot slot = m_Vehicle.GetVehicleController().GetPilotCompartmentSlot();
		if (!m_bEntryRequested)
		{
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(character.GetCompartmentAccessComponent());
			m_iEntryDoor = slot.PickDoorIndexForPoint(character.GetOrigin());
			// A player still seated elsewhere, as after the jeep drive, gets out first.
			BaseCompartmentSlot seated = access.GetCompartment();
			if (seated && seated != slot)
			{
				if (!access.IsGettingOut())
					access.GetOutVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.LEAVE_OPEN, false);
				return false;
			}
			if (m_fAtDoor < 0)
			{
				BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(slot.GetOwner().FindComponent(BaseCompartmentManagerComponent));
				CompartmentDoorInfo door;
				if (manager)
					door = manager.GetDoorInfo(m_iEntryDoor);
				if (!door || !door.GetEntryPointInfo())
				{
					Fail("vehicle_entry_point_missing");
					return false;
				}
				vector entry[4];
				door.GetEntryPointInfo().GetWorldTransform(entry);
				character.Teleport(entry);
				m_Pilot = character;
				m_fAtDoor = t;
				return false;
			}
			if (t - m_fAtDoor < 1)
				return false;
			bool accepted;
			if (m_bHeli)
			{
				if (t - m_fAtDoor > 30) { Fail("helicopter_ui_entry_timeout"); return false; }
				if (slot.GetOccupant() != character || access.IsGettingIn())
				{
					m_Interaction.Select(m_Vehicle, character, slot.GetGetInAction(), t);
					return false;
				}
				m_Interaction.Release();
				accepted = true;
			}
			else
			{
				SCR_CompartmentUserAction enter = SCR_CompartmentUserAction.Cast(slot.GetGetInAction());
				if (enter)
				{
					enter.SetCompartmentDoorInfoIndex(m_iEntryDoor);
					accepted = enter.CanBePerformed(character);
					if (accepted)
						enter.PerformAction(slot.GetOwner(), character);
					enter.SetCompartmentDoorInfoIndex(-1);
				}
			}
			m_bEntryRequested = true;
			Log(string.Format("event=deck_mp_entry machine=client accepted=%1 door=%2 player_local=%3", accepted, m_iEntryDoor, m_Boat.CoordToLocal(character.GetOrigin())));
			return false;
		}

		if (slot.GetOccupant() != character || character.GetCompartmentAccessComponent().IsGettingIn())
		{
			if (t >= SEAT_TIMEOUT_SECONDS)
			{
				Case("seated_on_client", false, "not_in_seat");
				Finish();
			}

			return false;
		}

		m_fSeatedAt = t;
		Activate();
		Case("seated_on_client", true, string.Format("after_s=%1 owned=%2", t.ToString(-1, 1), m_Replication.IsOwner()));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Exercise cockpit start, an idle spell, throttle, braking and native exit while underway. The
	//! car stays the seated driver's to simulate throughout.
	protected void HandBack(float t, float timeSlice, bool mine, vector local)
	{
		if (m_bEngineSeen && m_Vehicle.GetVehicleController().GetPilotCompartmentSlot().GetOccupant())
			m_bEngineStopped = m_bEngineStopped || !m_Vehicle.GetVehicleController().IsEngineOn();
		if (!mine && !m_bExitRequested)
			m_iSeatedOwnerLossFrames++;
		m_fCarThrottle = 0;
		m_fCarHandbrake = 0;
		float inStage = t - m_fHandBackFrom;
		if (m_sHandBack == "waiting")
		{
			m_fEngineStartedAt = t;
			EnterHandBack("start_engine", t);
		}
		else if (m_sHandBack == "start_engine")
		{
			if (!mine)
				m_bStartupInterrupted = true;

			// Local startup can be rolled back before the server accepts the starter input.
			if (mine && m_Helm.m_bCBMCCarEngineRunning && m_Vehicle.GetVehicleController().IsEngineOn())
			{
				if (m_fEngineOnAt < 0)
					m_fEngineOnAt = t;
				if (t - m_fEngineOnAt >= 0.25)
				{
					m_bEngineSeen = true;
					ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity()).DoCancelObjectAction(m_EngineAction);
					EnterHandBack("idle", t);
				}
			}
			else
				m_fEngineOnAt = -1;
			if (inStage > ENGINE_START_SECONDS)
				EnterHandBack("failed", t);
		}
		else if (m_sHandBack == "idle")
		{
			if (inStage >= IDLE_SECONDS)
			{
				m_bHasLast = false;
				m_bHasBeforeLast = false;
				m_bDriveMine = true;
				m_fHandOverFrom = t;
				EnterHandBack("drive", t);
			}
		}
		else if (m_sHandBack == "drive")
		{
			if (inStage < DRIVE_SECONDS)
				m_fCarThrottle = DRIVE_THROTTLE;
			else if (inStage < DRIVE_SECONDS + BRAKE_SECONDS)
				m_fCarHandbrake = 1;

			if (inStage >= DRIVE_SECONDS + BRAKE_SECONDS + STAND_SECONDS)
				EnterHandBack("left_alone", t);
		}
		else if (m_sHandBack == "left_alone")
		{
			if (inStage >= IDLE_SECONDS)
				EnterHandBack("exit", t);
		}
		else if (m_sHandBack == "exit")
		{
			ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(character.GetCompartmentAccessComponent());
			if (!m_bExitRequested)
			{
				BaseCompartmentSlot slot = access.GetCompartment();
				CompartmentUserAction leave;
				if (slot)
					leave = slot.GetGetOutAction();
				if (leave && leave.CanBePerformed(character))
				{
					leave.PerformAction(slot.GetOwner(), character);
					m_bExitRequested = true;
				}
			}
			if (ObserveExit(t, character))
				EnterHandBack("done", t);
			if (inStage > 15)
				EnterHandBack("failed", t);
		}

		ApplyCarControls();
		if (m_sHandBack != "done" && m_sHandBack != "failed")
			return;

		Case("starts_engine_while_held", m_bEngineAsked && m_bEngineSeen && !m_bStartupInterrupted, string.Format("engine_asked=%1 started=%2 startup_interrupted=%3", m_bEngineAsked, m_bEngineSeen, m_bStartupInterrupted));
		Case("driver_keeps_car_while_seated", m_iSeatedOwnerLossFrames == 0, string.Format("frames_without_owner=%1", m_iSeatedOwnerLossFrames));
		Case("drives_without_jumps_on_client", m_fDriveDistance > 1 && m_fDriveJump < CLIENT_JUMP_METRES && m_fHandOverJump < CLIENT_JUMP_METRES, string.Format("distance_m=%1 most_jump_m=%2 jumps_over_3cm=%3 frames=%4 hand_over_jump_m=%5", m_fDriveDistance.ToString(-1, 2), m_fDriveJump.ToString(-1, 3), m_iDriveJumps, m_iDriveFrames, m_fHandOverJump.ToString(-1, 3)));
		Case("completed_native_exit", m_sHandBack == "done" && m_bExitRequested && m_fExitedAt >= 0, string.Format("exited_at=%1", m_fExitedAt));
		Case("engine_kept_running_until_exit", m_bEngineSeen && !m_bEngineStopped, string.Format("started=%1 stopped_while_seated=%2", m_bEngineSeen, m_bEngineStopped));
		Case("ship_underway_through_interactions", m_fInteractionMinimumSpeed >= RequiredCruiseSpeed() - 0.15, string.Format("minimum_speed_mps=%1 required_mps=%2", m_fInteractionMinimumSpeed, RequiredCruiseSpeed() - 0.15));
		Case("ship_turning_through_interactions", m_Motion.Passed(RequiredCruiseSpeed() - 0.15), m_Motion.Describe());
		m_bInteractionsJudged = true;
		ReportClientPhase(1);
	}

	protected bool ObserveExit(float t, ChimeraCharacter character)
	{
		if (m_bExitJudged) return true;
		CBMC_CharacterState state = CBMC_CharacterState.Read(character, m_Boat);
		m_bExitRagdoll = m_bExitRagdoll || state.m_bRagdoll || !state.IsAlive() || state.m_fHealth < 99.9;
		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		if (access.IsInCompartment() || access.IsGettingOut()) return false;
		if (m_fExitedAt < 0) m_fExitedAt = t;
		vector place = state.m_vLocal;
		if (t - m_fExitedAt < 0.5)
		{
			m_fExitSampleAt = t;
			m_vExitLast = place;
		}
		else if (t - m_fExitSampleAt >= 0.25)
		{
			m_fExitSpeed = Math.Max(m_fExitSpeed, vector.Distance(place, m_vExitLast) / (t - m_fExitSampleAt));
			m_fExitSampleAt = t;
			m_vExitLast = place;
		}
		m_fExitDistance = Math.Max(m_fExitDistance, vector.Distance(place, m_Boat.CoordToLocal(m_Vehicle.GetOrigin())));
		if (t - m_fExitedAt < 5) return false;
		Case("exits_alive_on_deck", state.IsAlive() && state.m_fHealth >= 99.9 && state.m_bLinked && !m_bExitRagdoll && m_fExitSpeed < 5 && m_fExitDistance < 5, string.Format("max_relative_speed=%1 max_distance_from_vehicle=%2 ragdolled=%3 %4", m_fExitSpeed, m_fExitDistance, m_bExitRagdoll, state.Describe()));
		m_bExitJudged = true;
		return true;
	}

	protected void ObserveCar(float t, vector local)
	{
		bool engine = m_Vehicle.GetVehicleController().IsEngineOn();
		m_Helm.CBMC_SetCarEngineRunning(engine);
		// A manual car left in gear can stall when the driver leaves in 1.9.
		if (m_Vehicle.GetVehicleController().GetPilotCompartmentSlot().GetOccupant())
			m_bEngineStopped = m_bEngineStopped || (m_bEngineSeen && !engine);
		m_bEngineSeen = m_bEngineSeen || engine;
		// The game hands a car to its driver as they sit down; the deck never takes it back from them.
		if (m_Replication.IsOwner() && GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(m_Vehicle.GetVehicleController().GetPilotCompartmentSlot().GetOccupant()) > 0)
			m_fServerOwnedSeated += m_World.GetTimeSlice();
		else
			m_fServerOwnedSeated = 0;
		m_fServerOwnedSeatedMost = Math.Max(m_fServerOwnedSeatedMost, m_fServerOwnedSeated);
		m_fDriveDistance = Math.Max(m_fDriveDistance, vector.Distance(local, m_vPlace));
		bool exited = ObserveExit(t, m_Pilot);
		if (m_Helm.m_iCBMCClientPhase != 1 || !exited)
		{
			if (m_Helm.m_bCBMCClientEnded) Fail("client_ended_before_exit");
			else if (t - m_fWindowFrom > WINDOW_SECONDS + 90) Fail("server_interaction_timeout");
			return;
		}
		Case("engine_kept_running_until_exit_on_server", m_bEngineSeen && !m_bEngineStopped, string.Format("started=%1 stopped_while_seated=%2", m_bEngineSeen, m_bEngineStopped));
		Case("driver_keeps_car_while_seated_on_server", m_fServerOwnedSeatedMost < 1, string.Format("longest_server_owned_s=%1", m_fServerOwnedSeatedMost.ToString(-1, 2)));
		Case("vehicle_driven_on_server", m_fDriveDistance > 1, string.Format("distance_m=%1", m_fDriveDistance));
		vector velocity = m_Vehicle.GetPhysics().GetVelocity() + m_Deck.GetAppliedShift(m_Vehicle) - m_Deck.DeckVelocityAt(m_Vehicle.GetOrigin());
		Case("vehicle_stopped_on_deck_on_server", velocity.Length() < 0.5 && m_Deck.IsLocked(m_Vehicle), string.Format("relative_speed=%1 locked=%2", velocity.Length(), m_Deck.IsLocked(m_Vehicle)));
		Case("ship_turning_through_interactions", m_Motion.Passed(RequiredCruiseSpeed() - 0.15), m_Motion.Describe());
		m_Cargo = m_World.FindEntityByName(GetDeckSettings().m_sCargoName);
		if (!m_Cargo) { Fail("cargo_missing"); return; }
		m_Helm.m_fCBMCCargoKick = m_Drive.GetMultiplayerCargoKick();
		m_Helm.CBMC_SetReference(m_Boat.CoordToLocal(m_Cargo.GetOrigin()));
		m_Helm.CBMC_SetCheckPhase(2);
	}

	//! Apply deck-lock's impulse procedure to the existing container and judge recovery on both peers.
	protected void RecoverCargo(float t)
	{
		int phase = m_Helm.CBMC_GetCheckPhase();
		if (!m_Cargo) m_Cargo = m_World.FindEntityByName(GetDeckSettings().m_sCargoName);
		if (!m_Cargo) { Fail("cargo_missing"); return; }
		bool client = Replication.IsClient();
		if (m_iCargoPhase != phase)
		{
			m_iCargoPhase = phase;
			m_fCargoPhaseAt = t;
			Log(string.Format("event=deck_mp_phase machine=%1 phase=cargo_%2 t=%3", MachineName(), phase, t));
			if (phase == 2)
			{
				m_vCargoRecoveryStart = m_Helm.m_vCBMCReference;
				m_Motion = new CBMC_ManeuverWatch();
				m_bHasLast = false;
				m_bHasBeforeLast = false;
				m_fDriveJump = 0;
				m_iDriveFrames = 0;
				m_fCargoKickRemaining = m_Helm.m_fCBMCCargoKick;
				if (client) ReportClientPhase(2);
			}
			if (phase == 4) m_fCargoKickRemaining = 0;
		}
		m_Motion.Sample(m_Boat);
		vector place = m_Boat.CoordToLocal(m_Cargo.GetOrigin());
		float moved = place[2] - m_vCargoRecoveryStart[2];
		m_fCargoForward = Math.Max(m_fCargoForward, moved);
		m_fCargoBacktrack = Math.Max(m_fCargoBacktrack, m_fCargoForward - moved);
		if (t - m_fCargoPhaseAt > 30) { Fail("cargo_recovery_timeout phase=" + phase); return; }
		if (!client && phase == 2 && m_Helm.m_iCBMCClientPhase == 2)
		{
			if (!m_Deck.IsLocked(m_Cargo)) { Fail("cargo_not_held_before_impulse"); return; }
			Physics physics = m_Cargo.GetPhysics();
			vector centre[4];
			physics.GetDirectWorldTransform(centre);
			physics.ApplyImpulseAt(centre[3], m_Boat.GetTransformAxis(2) * (physics.GetMass() * m_Drive.GetMultiplayerCargoKick()));
			m_Helm.CBMC_SetCheckPhase(3);
		}
		else if (!client && phase == 3)
		{
			bool locked = m_Deck.IsLocked(m_Cargo);
			m_bCargoReleased = m_bCargoReleased || !locked;
			if (!locked) m_fCargoRelockedAt = -1;
			else if (m_bCargoReleased && m_fCargoRelockedAt < 0) m_fCargoRelockedAt = t;
			if (m_fCargoRelockedAt >= 0 && t - m_fCargoRelockedAt >= 3)
			{
				Case("cargo_released_and_relocked_on_server", m_bCargoReleased && moved > 0.25, string.Format("released=%1 forward_metres=%2", m_bCargoReleased, moved));
				m_Helm.CBMC_SetReference(place);
				m_Helm.CBMC_SetCheckPhase(4);
			}
		}
		else if (phase == 4 && t - m_fCargoPhaseAt >= 3 && (!client || m_iDriveFrames > 60))
		{
			if (client || m_Helm.m_iCBMCClientPhase == 4)
			{
				float error = vector.Distance(place, m_Helm.m_vCBMCReference);
				Case("cargo_keeps_new_place", moved > 0.25 && error < 0.05 && m_fCargoBacktrack < 0.1, string.Format("forward_metres=%1 endpoint_error=%2 backtrack=%3", moved, error, m_fCargoBacktrack));
				Case("cargo_no_snap_during_release_recovery", m_iDriveFrames > 60 && m_fDriveJump < CLIENT_JUMP_METRES, string.Format("frames=%1 largest_correction_m=%2", m_iDriveFrames, m_fDriveJump));
				Case("cargo_recovered_while_moving_and_turning", m_Motion.Passed(RequiredCruiseSpeed() - 0.15), m_Motion.Describe());
				if (client) ReportClientPhase(4);
				Finish();
			}
		}
	}

	//! Exercise the continuous starter interaction instead of bypassing it with StartEngine().
	protected void HoldEngineAction(float timeSlice)
	{
		ChimeraCharacter user = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!user || !m_Vehicle)
			return;
		if (!m_EngineAction)
		{
			ActionsManagerComponent manager = ActionsManagerComponent.Cast(m_Vehicle.FindComponent(ActionsManagerComponent));
			if (!manager)
				return;
			array<BaseUserAction> actions = {};
			manager.GetActionsList(actions);
			foreach (BaseUserAction action : actions)
			{
				SCR_EngineAction engine = SCR_EngineAction.Cast(action);
				if (engine && engine.CanBeShownScript(user))
				{
					m_EngineAction = engine;
					user.DoStartObjectAction(m_EngineAction);
					m_bEngineAsked = true;
					break;
				}
			}
		}
		if (m_EngineAction)
			user.DoPerformContinuousObjectAction(m_EngineAction, timeSlice);
	}

	//------------------------------------------------------------------------------------------------
	//! A driven copy's place on the deck against the straight line through its last two frames: a
	//! correction from the server shows as a step off that line, smooth driving as no more than a
	//! millimetre. A step outside the client's steady drive counts as the hand-over's.
	protected void TrackDriveJump(float t, vector local, bool steady)
	{
		vector place = Vector(local[0], 0, local[2]);
		if (m_bHasLast && m_bHasBeforeLast)
		{
			float scale = (t - m_fDriveLastAt) / Math.Max(m_fDriveLastAt - m_fDriveBeforeAt, 0.001);
			vector expected = m_vLast + (m_vLast - m_vBeforeLast) * scale;
			// The commanded forward impulse can arrive across several rendered frames.
			// Account for its velocity change once; retain the correction limit on all residual motion.
			float step = t - m_fDriveLastAt;
			if (m_fCargoKickRemaining > 0 && step > 0)
			{
				float kick = Math.Clamp(place[2] - expected[2], 0, m_fCargoKickRemaining * step);
				expected[2] = expected[2] + kick;
				m_fCargoKickRemaining = Math.Max(0, m_fCargoKickRemaining - kick / step);
			}
			float jump = vector.Distance(place, expected);
			if (!steady)
			{
				m_fHandOverJump = Math.Max(m_fHandOverJump, jump);
			}
			else
			{
				m_fDriveJump = Math.Max(m_fDriveJump, jump);
				if (jump > 0.03)
					m_iDriveJumps++;
			}
		}

		if (m_bHasLast)
			m_fDriveDistance = Math.Max(m_fDriveDistance, vector.Distance(place, m_vDriveStart));
		else
			m_vDriveStart = place;

		m_vBeforeLast = m_vLast;
		m_fDriveBeforeAt = m_fDriveLastAt;
		m_fDriveLastAt = t;
		m_bHasBeforeLast = m_bHasLast;
		m_vLast = place;
		m_bHasLast = true;
		m_iDriveFrames++;
	}

	//! Keep native solver continuity independent of the final displayed body state.
	static void RecordNativeMotion(float timeSlice)
	{
		foreach (CBMC_DeckMpCheck check : s_aActive)
			check.RecordNativeStep(timeSlice);
	}

	protected void RecordNativeStep(float timeSlice)
	{
		if (m_bFinished || !m_bHeli || !m_FlightView || !m_bWindowDone || m_sStage == "done" || m_sStage == "failed") return;
		float t = m_Boat.GetWorld().GetWorldTime() / 1000 - m_fBegin;
		m_FlightView.MeasureNativeStep(t, timeSlice, m_sStage);
	}

	//! Measure rendered motion after native prediction and the deck presentation have finished.
	static void RecordClientMotion()
	{
		foreach (CBMC_DeckMpCheck check : s_aActive)
			check.RecordDrawnMotion();
	}

	protected void RecordDrawnMotion()
	{
		if (m_bFinished)
			return;
		float t = m_Boat.GetWorld().GetWorldTime() / 1000 - m_fBegin;
		if (m_bHeli)
		{
			if (!m_FlightView || !m_bWindowDone || m_sStage == "done" || m_sStage == "failed")
				return;
			float velocityJump = m_FlightView.MostVelocityJump;
			m_FlightView.MeasureVelocity(m_Boat, t);
			if (m_FlightView.MostVelocityJump > velocityJump)
				m_sFlightVelocityStage = m_sStage;
			if (!Replication.IsClient())
				return;
			float jump = m_FlightView.MostJump;
			float speedJump = m_FlightView.MostSpeedJump;
			m_FlightView.Sample(m_Boat, t);
			if (m_FlightView.MostJump > jump)
				m_sFlightJumpStage = m_sStage;
			if (m_FlightView.MostSpeedJump > speedJump)
				m_sFlightSpeedStage = m_sStage;
			if (m_sStage == "descend" || m_sStage == "landed" || m_sStage == "shutdown")
			{
				float landingJump = m_LandingView.MostJump;
				m_LandingView.Sample(m_Boat, t);
				if (m_LandingView.MostJump > landingJump)
				{
					m_sLandingJumpStage = m_sStage;
					m_sLandingJumpState = string.Format(" contact=%1 carried=%2 deck_playback=%3", m_HeliSimulation.HasAnyGroundContact(), m_Deck.IsCarrying(m_Vehicle), m_Deck.CBMC_HasDeckPlayback(m_Vehicle));
				}
			}
			return;
		}
		if (m_iCargoPhase >= 2)
		{
			TrackDriveJump(t, m_Boat.CoordToLocal(m_Cargo.GetOrigin()), true);
			return;
		}
		if (!Replication.IsClient() || m_sHandBack != "drive") return;
		bool mine = m_Replication.IsOwner();
		if (mine != m_bDriveMine)
		{
			m_bDriveMine = mine;
			m_fHandOverFrom = t;
		}
		vector local = m_Boat.CoordToLocal(m_Vehicle.GetOrigin());
		TrackDriveJump(t, local, mine && t - m_fHandOverFrom >= HAND_OVER_SECONDS);
	}

	//------------------------------------------------------------------------------------------------
	protected void EnterHandBack(string stage, float t)
	{
		Log(string.Format("event=deck_mp_phase machine=client phase=%1 t=%2 owned=%3 carried=%4 local=%5", stage, t.ToString(-1, 2), m_Replication.IsOwner(), m_Deck.IsCarrying(m_Vehicle), BodyLocal(m_Vehicle)));
		m_sHandBack = stage;
		m_fHandBackFrom = t;
	}

	//------------------------------------------------------------------------------------------------
	//! The pilot: collective down while the rotor spins up and the window runs, then a climb to
	//! FLIGHT_METRES over the place, a hover, a descent onto the deck, an engine stop and a park. The
	//! helicopter stays its seated pilot's to simulate throughout.
	protected void Fly(float t, float timeSlice, vector local, bool mine)
	{
		if (m_fEngineOnAt >= 0 && m_sStage != "shutdown" && m_sStage != "done" && m_sStage != "failed" && !mine)
			m_iPoweredOwnerLossFrames++;

		if (m_sStage == "parked")
		{
			m_fCollective = -1;
			m_fCyclicForward = 0;
			m_fCyclicAside = 0;
			m_fAntiTorque = 0;
			if (m_fEngineStartedAt < 0 && m_bEngineAsked)
				m_fEngineStartedAt = t;

			// A remote proxy's rotor reads no speed; its controller's engine state does. The rotor is
			// up to speed SPIN_UP_SECONDS after the engine comes on, which the server's own copy shows.
			if (m_fEngineOnAt < 0 && (m_Vehicle.GetVehicleController().IsEngineOn() || m_HeliSimulation.EngineIsOn()))
			{
				m_fEngineOnAt = t;
				ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity()).DoCancelObjectAction(m_EngineAction);
			}

			if (m_fSpunUpAt < 0 && m_fEngineOnAt >= 0 && t - m_fEngineOnAt >= SPIN_UP_SECONDS)
			{
				m_fSpunUpAt = t;
				Log(string.Format("event=deck_mp_phase machine=client phase=spun_up t=%1 engine_on_t=%2 owned=%3", t.ToString(-1, 2), m_fEngineOnAt.ToString(-1, 2), mine));
			}

			if (m_bWindowDone && m_fSpunUpAt >= 0 && m_Helm.CBMC_GetCheckPhase() == 1)
			{
				m_vPlace = local;
				m_vFlightLast = local;
				EnterStage("climb", t);
			}

			return;
		}

		if (m_sStage == "done" || m_sStage == "failed")
		{
			m_fCollective = -1;
			return;
		}

		float height = local[1] - m_vPlace[1];
		m_fHeight = Math.Max(m_fHeight, height);
		if (m_sStage == "climb" && m_fTookOffAt < 0 && height > 0.3)
			m_fTookOffAt = t;

		float targetHeight = FLIGHT_METRES;
		if (m_sStage == "descend")
			targetHeight = -0.5;

		if (m_sStage == "climb" && height >= FLIGHT_METRES * 0.9)
		{
			EnterStage("hover", t);
		}
		else if (m_sStage == "hover" && t - m_fStageFrom >= HOVER_SECONDS)
		{
			EnterStage("descend", t);
		}
		else if (m_sStage == "descend" && height < 0.15 && m_HeliSimulation.HasAnyGroundContact())
		{
			m_fLandedAt = t;
			m_bHasLast = false;
			EnterStage("landed", t);
		}
		else if (m_sStage == "landed" || m_sStage == "shutdown")
		{
			if (m_sStage == "landed" && t - m_fStageFrom > 3)
			{
				Case("powered_landing_keeps_pilot", mine && m_HeliSimulation.HasAnyGroundContact() && m_HeliSimulation.EngineIsOn(), "three_seconds_after_touchdown");
				m_EngineAction = null;
				m_bEngineAsked = false;
				EnterStage("shutdown", t);
			}
			if (m_sStage == "shutdown" && !m_bEngineStopped && !m_Vehicle.GetVehicleController().IsEngineOn())
			{
				m_bEngineStopped = true;
				ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity()).DoCancelObjectAction(m_EngineAction);
			}
			// Judged once the engine has stopped and the deck track has had CATCH_UP_SECONDS to take the
			// landed helicopter on; the moves before that are the touchdown's.
			vector place = Vector(local[0], 0, local[2]);
			if (m_bEngineStopped && m_fShutDownAt < 0)
				m_fShutDownAt = t;
			if (!mine)
				m_iLandedOwnerLossFrames++;

			if (m_bHasLast)
			{
				float jump = vector.Distance(place, m_vLast);
				if (m_fShutDownAt >= 0 && t - m_fShutDownAt > CATCH_UP_SECONDS)
					m_fLandedJump = Math.Max(m_fLandedJump, jump);
				else
					m_fTouchdownJump = Math.Max(m_fTouchdownJump, jump);
			}

			m_vLast = place;
			m_bHasLast = true;

			if (m_fShutDownAt >= 0 && t - m_fShutDownAt > LANDED_SECONDS)
				EnterStage("done", t);
		}

		if (m_sStage == "landed" || m_sStage == "shutdown" || m_sStage == "done")
		{
			m_fCollective = -1;
			m_fCyclicForward = 0;
			m_fCyclicAside = 0;
			m_fAntiTorque = 0;
			return;
		}

		Steer(local, targetHeight, timeSlice);
	}

	//------------------------------------------------------------------------------------------------
	//! The pilot's controls toward the target height over the place: collective on the climb rate
	//! against the deck, cyclic toward the place and against the motion over the deck, pedal to the
	//! ship's heading.
	protected void Steer(vector local, float targetHeight, float timeSlice)
	{
		Physics physics = m_Vehicle.GetPhysics();
		vector ship[4];
		vector heli[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		physics.GetDirectWorldTransform(heli);
		// Rendered owner placement and native velocity use different playback moments.
		vector velocity = (local - m_vFlightLast) / timeSlice;
		m_vFlightLast = local;
		m_vFlightVelocity += (velocity - m_vFlightVelocity) * Math.Min(1, timeSlice / 0.15);
		vector relative = ship[0] * m_vFlightVelocity[0] + ship[1] * m_vFlightVelocity[1] + ship[2] * m_vFlightVelocity[2];
		float climb = vector.Dot(relative, ship[1]);
		float height = local[1] - m_vPlace[1];
		float targetClimb = Math.Clamp((targetHeight - height) * 0.5, -0.5, 0.5);
		float error = targetClimb - climb;
		m_fHoverCollective = Math.Clamp(m_fHoverCollective + error * timeSlice * 0.06, -0.8, 0.8);
		m_fCollective = Math.Clamp(m_fHoverCollective + error * 0.15, -1, 1);
		vector off = ship[0] * (local[0] - m_vPlace[0]) + ship[2] * (local[2] - m_vPlace[2]);
		vector flat = relative - ship[1] * vector.Dot(relative, ship[1]);
		vector desired = off * -0.25 - flat * 0.7;
		vector right = Vector(heli[0][0], 0, heli[0][2]);
		vector forward = Vector(heli[2][0], 0, heli[2][2]);
		right.Normalize();
		forward.Normalize();
		vector spin = physics.GetAngularVelocity();
		vector shipSpin = m_Deck.DeckTurn();
		float pitch = Math.Clamp(vector.Dot(desired, forward) / Physics.STANDARD_GRAVITY, -0.15, 0.15);
		float roll = Math.Clamp(vector.Dot(desired, right) / Physics.STANDARD_GRAVITY, -0.15, 0.15);
		m_fCyclicForward = Math.Clamp((pitch - vector.Dot(heli[1], forward)) * 2 - vector.Dot(spin, right) * 0.6, -0.35, 0.35);
		m_fCyclicAside = Math.Clamp((roll - vector.Dot(heli[1], right)) * 2 + vector.Dot(spin, forward) * 0.6, -0.35, 0.35);
		m_fAntiTorque = Math.Clamp(-vector.Dot(forward, ship[0]) * 0.8 - (spin[1] - shipSpin[1]) * 0.4, -0.5, 0.5);
	}

	//------------------------------------------------------------------------------------------------
	//! Issue cockpit actions after native control collection, which otherwise clears starter input.
	static void ApplyEngineAction(IEntity character, float timeSlice)
	{
		foreach (CBMC_DeckMpCheck check : s_aActive)
			check.HoldEngineActionFor(character, timeSlice);
	}

	protected void HoldEngineActionFor(IEntity character, float timeSlice)
	{
		if (m_bFinished || character != SCR_PlayerController.GetLocalControlledEntity())
			return;
		if (m_sHandBack == "start_engine" || (m_bHeli && ((m_sStage == "parked" && m_fEngineOnAt < 0) || (m_sStage == "shutdown" && !m_bEngineStopped))))
			HoldEngineAction(timeSlice);
	}

	//! Feed the same input actions as a driver before native controls are collected.
	static void ApplyCarControls()
	{
		foreach (CBMC_DeckMpCheck check : s_aActive)
			check.FeedCarControls();
	}

	protected void FeedCarControls()
	{
		if (m_bFinished || m_bHeli || !Replication.IsClient())
			return;
		InputManager inputs = GetGame().GetInputManager();
		inputs.ActivateContext("CarContext", 100);
		inputs.SetActionValue("CarThrust", m_fCarThrottle);
		// Holding the pedal at rest selects reverse; use the native handbrake to stop.
		inputs.SetActionValue("CarHandBrake", m_fCarHandbrake);
	}

	static void ApplyHelicopterControls(HelicopterControllerComponent controller)
	{
		foreach (CBMC_DeckMpCheck check : s_aActive)
			check.FeedHelicopterControls(controller);
	}

	protected void FeedHelicopterControls(HelicopterControllerComponent controller)
	{
		if (m_bFinished || !m_bHeli || !Replication.IsClient() || controller.GetOwner() != m_Vehicle)
			return;

		controller.SetCollectiveMode(CollectiveMode.Direct);
		InputManager inputs = GetGame().GetInputManager();
		inputs.SetActionValue("HelicopterCollectiveIncrease", Math.Max(m_fCollective, 0));
		inputs.SetActionValue("HelicopterCollectiveDecrease", Math.Max(-m_fCollective, 0));
		inputs.SetActionValue("HelicopterCyclicForward", Math.Max(m_fCyclicForward, 0));
		inputs.SetActionValue("HelicopterCyclicBack", Math.Max(-m_fCyclicForward, 0));
		inputs.SetActionValue("HelicopterCyclicRight", Math.Max(m_fCyclicAside, 0));
		inputs.SetActionValue("HelicopterCyclicLeft", Math.Max(-m_fCyclicAside, 0));
		inputs.SetActionValue("HelicopterAntiTorqueRight", Math.Max(m_fAntiTorque, 0));
		inputs.SetActionValue("HelicopterAntiTorqueLeft", Math.Max(-m_fAntiTorque, 0));
		m_iControlCalls++;
	}

	//------------------------------------------------------------------------------------------------
	protected void EnterStage(string stage, float t)
	{
		Log(string.Format("event=deck_mp_phase machine=client phase=%1 t=%2 height_m=%3 owned=%4 carried=%5 collective=%6 control_calls=%7", stage, t.ToString(-1, 2), m_fHeight.ToString(-1, 2), m_Replication.IsOwner(), m_Deck.IsCarrying(m_Vehicle), m_fCollective.ToString(-1, 2), m_iControlCalls));
		m_sStage = stage;
		m_fStageFrom = t;
	}

	//------------------------------------------------------------------------------------------------
	protected void JudgeFlight(float t)
	{
		// Preserve the flight verdict even if a later exit interaction fails.
		if (!m_bFlightJudged)
		{
			m_bFlightJudged = true;
			JudgeFlightMotion();
		}
		if (m_sStage == "done" && !CheckHelicopterExit(t)) return;
		ReportClientPhase(2);
		Finish();
	}

	protected void JudgeFlightMotion()
	{
		Case("ship_underway_through_flight", m_fInteractionMinimumSpeed >= RequiredCruiseSpeed() - 0.15, string.Format("minimum_speed_mps=%1", m_fInteractionMinimumSpeed));
		Case("ship_turning_through_flight", m_Motion.Passed(RequiredCruiseSpeed() - 0.15), m_Motion.Describe());
		Case("spun_up", m_fSpunUpAt >= 0, string.Format("engine_started_t=%1 spun_up_t=%2 control_calls=%3", m_fEngineStartedAt.ToString(-1, 2), m_fSpunUpAt.ToString(-1, 2), m_iControlCalls));
		Case("pilot_keeps_powered_helicopter", m_fSpunUpAt >= 0 && m_iPoweredOwnerLossFrames == 0, string.Format("frames_without_owner=%1", m_iPoweredOwnerLossFrames));
		Case("takes_off_on_client", m_fTookOffAt >= 0 && m_fHeight >= FLIGHT_METRES * 0.8, string.Format("took_off_t=%1 height_m=%2 stage=%3", m_fTookOffAt.ToString(-1, 2), m_fHeight.ToString(-1, 2), m_sStage));
		Case("no_frame_jump_flight_on_client", m_FlightView.Frames > 2 && m_FlightView.MostJump < CBMC_DeckVehicleWatch.FRAME_JUMP_METRES, string.Format("frames=%1 most_jump_m=%2 at_t=%3 stage=%4 limit_m=%5", m_FlightView.Frames, m_FlightView.MostJump.ToString(-1, 3), m_FlightView.JumpAt.ToString(-1, 3), m_sFlightJumpStage, CBMC_DeckVehicleWatch.FRAME_JUMP_METRES));
		Case("no_speedometer_jump_flight_on_client", m_FlightView.Speedometer >= 0 && m_FlightView.Frames > 2 && m_FlightView.MostSpeedJump < CBMC_DeckVehicleWatch.SPEEDOMETER_JUMP, string.Format("signal_found=%1 most_jump=%2 at_t=%3 stage=%4 limit=%5", m_FlightView.Speedometer >= 0, m_FlightView.MostSpeedJump.ToString(-1, 3), m_FlightView.SpeedJumpAt.ToString(-1, 3), m_sFlightSpeedStage, CBMC_DeckVehicleWatch.SPEEDOMETER_JUMP));
		Case("no_speed_jump_flight_on_client", m_FlightView.VelocityPassed(), m_FlightView.VelocityDetails() + " stage=" + m_sFlightVelocityStage);
		Case("lands_and_stays_with_pilot_on_client", m_fLandedAt >= 0 && m_fShutDownAt >= 0 && m_iLandedOwnerLossFrames == 0, string.Format("landed_t=%1 engine_stopped_t=%2 frames_without_owner=%3", m_fLandedAt.ToString(-1, 2), m_fShutDownAt.ToString(-1, 2), m_iLandedOwnerLossFrames));
		Case("no_frame_jump_landing_on_client", m_fLandedAt >= 0 && m_LandingView.Frames > 2 && m_LandingView.MostJump < CBMC_DeckVehicleWatch.FRAME_JUMP_METRES, string.Format("frames=%1 most_jump_m=%2 at_t=%3 stage=%4 limit_m=%5", m_LandingView.Frames, m_LandingView.MostJump.ToString(-1, 3), m_LandingView.JumpAt.ToString(-1, 3), m_sLandingJumpStage, CBMC_DeckVehicleWatch.FRAME_JUMP_METRES) + m_sLandingJumpState);
		Case("native_engine_shutdown", m_bEngineStopped && !m_Vehicle.GetVehicleController().IsEngineOn(), "after_powered_landing");
		Case("no_jump_landed_on_client", m_fShutDownAt >= 0 && m_fLandedJump < CLIENT_JUMP_METRES, string.Format("most_jump_m=%1 around_touchdown_m=%2", m_fLandedJump.ToString(-1, 3), m_fTouchdownJump.ToString(-1, 3)));
	}

	protected bool CheckHelicopterExit(float t)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (character != m_Pilot) { Fail("helicopter_ui_player_replaced"); return false; }
		if (m_fUiStageAt < 0) m_fUiStageAt = t;
		if (t - m_fUiStageAt > 45) { Fail("helicopter_ui_stage_timeout stage=" + m_iUiExitStage); return false; }
		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		BaseCompartmentSlot slot = m_Vehicle.GetVehicleController().GetPilotCompartmentSlot();
		if (m_iUiExitStage == 0)
		{
			if (access.IsInCompartment() || access.IsGettingOut())
			{
				if (!access.IsGettingOut()) m_Interaction.Select(m_Vehicle, character, slot.GetGetOutAction(), t);
				return false;
			}
			m_Interaction.Held = false;
			m_Interaction.WalkFrames = 0;
			m_iUiExitStage = 1;
			m_fUiStageAt = t;
			m_fUiClosest = 100;
			m_fUiContactMin = 100;
			m_fUiContactMax = -100;
			m_fUiWalkFrom = m_Vehicle.CoordToLocal(character.GetOrigin())[0];
			m_fUiWalkAway = 0;
			m_bExitJudged = false;
			m_bExitRagdoll = false;
			m_fExitedAt = -1;
			m_fExitSpeed = 0;
			m_fExitDistance = 0;
		}
		if (m_iUiExitStage == 1)
		{
			CBMC_CharacterState state = CBMC_CharacterState.Read(character, m_Boat);
			m_bExitRagdoll = m_bExitRagdoll || state.m_bRagdoll || !state.IsAlive() || state.m_fHealth < 99.9;
			if (!ObserveExit(t, character)) return false;
			float elapsed = t - m_fUiStageAt;
			m_Interaction.Walk = vector.Zero;
			if (elapsed >= 10 && elapsed < 11) m_Interaction.Walk = m_Vehicle.GetTransformAxis(0);
			if (elapsed >= 11 && elapsed < 14) m_Interaction.Walk = -m_Vehicle.GetTransformAxis(0);
			// The walk counts from where the pilot stands before it, not from the seat.
			float side = m_Vehicle.CoordToLocal(character.GetOrigin())[0];
			if (elapsed < 10) m_fUiWalkFrom = side;
			else if (elapsed < 14) m_fUiWalkAway = Math.Max(m_fUiWalkAway, side - m_fUiWalkFrom);
			if (elapsed >= 20 && elapsed < 22)
			{
				m_Interaction.Walk = -m_Vehicle.GetTransformAxis(0);
				float normal = m_Vehicle.CoordToLocal(character.GetOrigin())[0];
				m_fUiClosest = Math.Min(m_fUiClosest, normal);
				if (elapsed >= 21)
				{
					m_fUiContactMin = Math.Min(m_fUiContactMin, normal);
					m_fUiContactMax = Math.Max(m_fUiContactMax, normal);
				}
			}
			if (elapsed < 30) return false;
			float spread = m_fUiContactMax - m_fUiContactMin;
			Case("helicopter_blocks_walk_" + m_iUiExits, m_fUiWalkAway > 0.5 && m_Interaction.WalkFrames > 10 && m_fUiClosest > 0.5 && m_fUiClosest < 4 && spread >= 0 && spread < 0.1, string.Format("away_m=%1 closest_x=%2 blocked_spread=%3 input_frames=%4", m_fUiWalkAway, m_fUiClosest, spread, m_Interaction.WalkFrames));
			Case("helicopter_exit_stays_safe_" + m_iUiExits, state.IsAlive() && state.m_fHealth >= 99.9 && state.m_bLinked && !state.m_bSeated && !m_bExitRagdoll, state.Describe());
			m_Interaction.Release();
			m_iUiExits++;
			if (m_iUiExits == 2)
			{
				Case("helicopter_native_ui_completed", m_Interaction.Completed >= 4, "completed=" + m_Interaction.Completed);
				return true;
			}
			m_iUiExitStage = 2;
			m_fUiStageAt = t;
		}
		if (m_iUiExitStage == 2)
		{
			if (slot.GetOccupant() != character || access.IsGettingIn())
				m_Interaction.Select(m_Vehicle, character, slot.GetGetInAction(), t);
			else
			{
				m_Interaction.Release();
				m_iUiExitStage = 0;
				m_fUiStageAt = t;
			}
		}
		return false;
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		if (CBMC_DeckInteraction.Active == m_Interaction)
		{
			m_Interaction.Release();
			CBMC_DeckInteraction.Active = null;
		}
		if (m_Data)
		{
			m_Data.Close();
			m_Data = null;
		}

		s_aActive.RemoveItem(this);

		super.End();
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
}

//! The authored drive component exists only on the server; share its impulse with the client judge.
modded class CBM_HelmComponent
{
	[RplProp()]
	float m_fCBMCCargoKick;
	[RplProp()]
	bool m_bCBMCCarEngineRunning;

	void CBMC_SetCarEngineRunning(bool running)
	{
		if (m_bCBMCCarEngineRunning == running) return;
		m_bCBMCCarEngineRunning = running;
		Replication.BumpMe();
	}
}

modded class SCR_CharacterControllerComponent
{
	override void OnPrepareControls(IEntity owner, ActionManager am, float dt, bool player)
	{
		super.OnPrepareControls(owner, am, dt, player);
		if (player)
			CBMC_DeckMpCheck.ApplyEngineAction(owner, dt);
	}
}

//! Inert unless the deck-mp check owns the helicopter.
modded class SCR_HelicopterControllerComponent
{
	override protected event void OnPrepareControls()
	{
		super.OnPrepareControls();
		CBMC_DeckMpCheck.ApplyHelicopterControls(this);
	}
}
