//! A body on the deck the deck-world check follows: whether the deck holds it, and the line fitted
//! to its place along and across the deck through each window of steady ship speed.
class CBMC_DeckWorldBody
{
	IEntity Body;
	string Name;
	//! The deck must hold it from this time to the end; -1 until then.
	float HeldFrom = -1;
	float FirstLetGoAt = -1;
	string FirstLetGoReason;
	//! The open window's sums, against its first time and place: frames, time, time squared, and
	//! the place along and across with their products with time.
	bool InWindow;
	bool WindowHeld;
	float WindowFrom;
	vector WindowOrigin;
	float Frames;
	float SumT;
	float SumTT;
	vector SumX;
	vector SumTX;
	//! Every closed window it was held through: the fitted place at its start and end, its slope in
	//! metres a second, the ship's speed and the window's span.
	ref array<vector> WindowStarts = {};
	ref array<vector> WindowEnds = {};
	ref array<vector> WindowSlopes = {};
	ref array<float> WindowSpeeds = {};
	ref array<float> WindowFroms = {};
	ref array<float> WindowTos = {};
	//! The farthest it stood from the end of its last window while the ship's speed changed, and that
	//! shift for each kept window after the first: the give of the change before it.
	float SpeedChangeShift;
	ref array<float> ChangePeaks = {};
}

//! A helicopter the deck-world check flies off the deck under way and lands on it again.
class CBMC_DeckWorldFlight
{
	IEntity Heli;
	VehicleHelicopterSimulation Simulation;
	string Stage = "parked";
	float StageFrom;
	float RotorForce;
	//! Its centre of mass in the ship's frame when the cruise place was taken, and the highest it rose
	//! above it.
	vector Place;
	float Height;
	//! When the deck first freed it in the climb and why, and when it held it again after landing.
	float FreedAt = -1;
	string FreedReason;
	float LandedAt = -1;
	float RelockedAt = -1;
}

//! Records the authored deck world as Workbench Play shows it: the authored sea, the test drive's
//! run-up and cruise, and every named body on the flight deck, writing each body's centre of mass in
//! the ship's frame once a frame. It tells three things apart:
//!
//! - The lock let go: any frame a body is not held from the first time it must be, which for a
//!   parked body is its first lock.
//! - Creep: a body moving along the deck while the ship holds a steady speed. The check finds each
//!   window of steady speed (no more than STEADY_ACCEL for STEADY_SECONDS) and fits a line to each
//!   held body's place through it; the line's slope is the creep.
//! - The ship's acceleration: a body may give a little while the ship speeds up or slows down (a
//!   vehicle's spring along its wheels stretches with the push), but where it stands once the speed
//!   is steady again must be where it stood before, within RETURN_METRES.
//!
//! The ship is held at rest to REST_SECONDS, runs up, cruises, slows to SLOW_SPEED and runs up to its
//! cruise again, giving windows at three speeds and three changes. Meanwhile the check flies the FLOWN helicopters off the
//! deck and lands them on it again: each starts its engine, spins up held on its gear, climbs
//! FLIGHT_METRES on its own rotor and comes down onto the deck. The check is their pilot: it steers
//! the main rotor's force scale to a climb or descent rate against the ship and nudges the
//! helicopter over its place and to the ship's heading, as a pilot holds a hover. The deck must free
//! each one in the climb and hold it again once it has landed; from then it is judged as the others.
class CBMC_DeckWorldCheck : CBMC_Check
{
	static const float SECONDS = 195;
	//! After the world's own settle: steady windows open from this time, and with Disable Holds the
	//! free bodies are judged from it.
	static const float SETTLE_FROM_SECONDS = 5;
	//! The ship is held at rest until this time, so the window at rest is as long as the others.
	static const float REST_SECONDS = 40;
	//! The cruise counts from SETTLE_SECONDS after the ship first passes this speed ahead.
	static const float CRUISE_SPEED = 2.5;
	static const float SETTLE_SECONDS = 5;
	//! Seconds after the cruise starts that the ship is told to slow to SLOW_SPEED, and to run up to
	//! its cruise again.
	static const float SLOW_AT_SECONDS = 45;
	static const float SLOW_SPEED = 1.5;
	static const float FAST_AT_SECONDS = 95;
	//! A window of steady speed opens once the ship's acceleration has stayed within STEADY_ACCEL,
	//! smoothed over ACCEL_SMOOTH_SECONDS, for STEADY_SECONDS. A held body shakes a millimetre or two
	//! with the sea, which over a short window fits a line as steep as creep, so windows shorter than
	//! WINDOW_SECONDS are not judged.
	static const float STEADY_ACCEL = 0.01;
	static const float ACCEL_SMOOTH_SECONDS = 1;
	static const float STEADY_SECONDS = 3;
	static const float WINDOW_SECONDS = 30;
	//! The most a held body may creep while the speed is steady, in centimetres a minute; how far it
	//! may stand from its place across a change of speed; how far over the whole run from its first
	//! steady place.
	static const float CREEP_CM_PER_MINUTE = 0.2;
	static const float RETURN_METRES = 0.005;
	static const float PLACE_METRES = 0.01;
	//! Seconds after the cruise starts that the flights start, the spin-up held on the gear, the
	//! height above the place each climbs to and its climb and descent rates against the ship.
	static const float FLIGHT_DELAY_SECONDS = 5;
	static const float SPIN_UP_SECONDS = 10;
	static const float FLIGHT_METRES = 1.5;
	static const float CLIMB_SPEED = 0.6;
	static const float DESCENT_SPEED = 0.4;
	//! A flight stage that has not ended in this long fails.
	static const float FLIGHT_SECONDS = 30;
	//! Rotor force scale that keeps a spun-up helicopter on its gear, and the most the climb uses.
	static const float HELD_ROTOR_FORCE = 0.5;
	static const float MAX_ROTOR_FORCE = 3;
	//! Rotor force scale added per second for each metre per second the helicopter climbs too slowly.
	static const float ROTOR_FORCE_GAIN = 1;
	//! The hover hold: acceleration toward the place per metre off it and per metre a second of
	//! motion against the deck, at most HOVER_ACCEL, and the share of its turn against the ship's
	//! taken out each second.
	static const float HOVER_PLACE_GAIN = 1;
	static const float HOVER_SPEED_GAIN = 2;
	static const float HOVER_ACCEL = 2;
	static const float HOVER_TURN_DAMPING = 2;
	protected ref array<string> m_aNames = {};
	protected ref array<string> m_aFlownNames = {};

	protected CBM_FlightDeckComponent m_Deck;
	protected CBM_DeckHierarchyBoatDriveComponent m_Drive;
	protected float m_fCruiseTarget;
	protected ref array<ref CBMC_DeckWorldBody> m_aBodies = {};
	protected ref array<ref CBMC_DeckWorldFlight> m_aFlights = {};
	protected ref FileHandle m_Data;
	protected float m_fCruiseSpeedFrom = -1;
	protected float m_fCruiseFrom = -1;
	//! The deck holds nothing: creep is measured on the free bodies, the control the held ones are
	//! judged against.
	protected bool m_bJointsOff;
	protected bool m_bReleased;
	protected bool m_bSlowed;
	protected bool m_bSpedUp;
	protected float m_fLastSpeed;
	protected float m_fAccel;
	protected float m_fSteadyFrom = -1;
	protected bool m_bInWindow;
	protected float m_fWindowSpeedSum;
	protected float m_fWindowFrames;
	protected int m_iWindows;
	protected int m_iSpeedChanges;

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		CBM_DeckTestComponent settings = GetDeckSettings();
		if (!settings || settings.m_eCheck != CBM_DeckAcceptance.LOADED)
		{
			Fail("select_loaded_on_deck_test_in_workbench");
			return false;
		}
		m_aNames.Copy(settings.m_aBodies);
		if (settings.m_aFlownBodies)
			m_aFlownNames.Copy(settings.m_aFlownBodies);
		m_bJointsOff = settings.m_bDisableHolds;
		return true;
	}

	override protected float GetCalmSeconds()
	{
		return 0;
	}

	//------------------------------------------------------------------------------------------------
	override protected void CalmSea()
	{
		// The world keeps its authored sea, as in Workbench Play.
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		m_Deck = CBM_FlightDeckComponent.Cast(m_Boat.FindComponent(CBM_FlightDeckComponent));
		m_Drive = CBM_DeckHierarchyBoatDriveComponent.Cast(m_Boat.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
		if (!m_Deck || !m_Drive)
		{
			Fail("flight_deck_or_drive_missing");
			return;
		}

		m_fCruiseTarget = m_Drive.GetCruiseSpeed();
		// The check's own start is the drive's full order at once.
		m_Drive.SetAcceleration(0);
		m_Drive.SetCruiseSpeed(0);
		CBM_FlightDeckComponent.SetLockDisabled(m_bJointsOff);

		string header = "t,ship_speed,ship_accel,steady,pitch_deg,roll_deg,ship_wx,ship_wy,ship_wz";
		foreach (string name : m_aNames)
		{
			IEntity entity = m_World.FindEntityByName(name);
			if (!entity || !entity.GetPhysics())
			{
				Fail("deck_body_missing name=" + name);
				return;
			}

			CBMC_DeckWorldBody body = new CBMC_DeckWorldBody();
			body.Body = entity;
			body.Name = name;
			if (m_bJointsOff && !m_aFlownNames.Contains(name))
				body.HeldFrom = SETTLE_FROM_SECONDS;

			m_aBodies.Insert(body);
			header += "," + name + "_x," + name + "_y," + name + "_z," + name + "_locked";
		}

		foreach (string flown : m_aFlownNames)
		{
			CBMC_DeckWorldFlight flight = new CBMC_DeckWorldFlight();
			flight.Heli = m_World.FindEntityByName(flown);
			if (flight.Heli)
				flight.Simulation = VehicleHelicopterSimulation.Cast(flight.Heli.FindComponent(VehicleHelicopterSimulation));

			if (!flight.Simulation)
			{
				Fail("flown_helicopter_missing name=" + flown);
				return;
			}

			m_aFlights.Insert(flight);
			header += "," + flown + "_stage," + flown + "_rotor_force";
		}

		m_Data = FileIO.OpenFile("$profile:deck-world.csv", FileMode.WRITE);
		if (!m_Data)
		{
			Fail("measurement_file");
			return;
		}

		m_Data.WriteLine(header);
		Log(string.Format("event=deck_world_setup bodies=%1 flown=%2 seconds=%3 joints=%4 cruise_target=%5", m_aBodies.Count(), m_aFlights.Count(), SECONDS, !m_bJointsOff, m_fCruiseTarget));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		vector ship[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		float speed = vector.Dot(m_Boat.GetPhysics().GetVelocity(), ship[2]);
		if (timeSlice > 0 && t > timeSlice)
			m_fAccel += ((speed - m_fLastSpeed) / timeSlice - m_fAccel) * Math.Min(1, timeSlice / ACCEL_SMOOTH_SECONDS);

		m_fLastSpeed = speed;
		Drive(t, speed);
		foreach (CBMC_DeckWorldFlight flight : m_aFlights)
		{
			Fly(flight, t, timeSlice);
		}

		bool steady = Steady(t);
		string row = string.Format("%1,%2,%3,%4,%5,%6", t.ToString(-1, 3), speed.ToString(-1, 3), m_fAccel.ToString(-1, 4), steady, (Math.Asin(Math.Clamp(ship[2][1], -1, 1)) * Math.RAD2DEG).ToString(-1, 3), (Math.Asin(Math.Clamp(ship[0][1], -1, 1)) * Math.RAD2DEG).ToString(-1, 3));
		vector turn = m_Boat.GetPhysics().GetAngularVelocity();
		row += string.Format(",%1,%2,%3", vector.Dot(turn, ship[0]).ToString(-1, 6), vector.Dot(turn, ship[1]).ToString(-1, 6), vector.Dot(turn, ship[2]).ToString(-1, 6));
		foreach (CBMC_DeckWorldBody body : m_aBodies)
		{
			vector local = BodyLocal(body.Body);
			bool locked = m_Deck.IsLocked(body.Body);
			row += string.Format(",%1,%2,%3,%4", local[0].ToString(-1, 4), local[1].ToString(-1, 4), local[2].ToString(-1, 4), locked);
			Follow(body, t, local, locked, steady);
		}

		foreach (CBMC_DeckWorldFlight flight : m_aFlights)
		{
			row += string.Format(",%1,%2", flight.Stage, flight.RotorForce.ToString(-1, 3));
		}

		m_Data.WriteLine(row);
		if (steady)
		{
			m_fWindowSpeedSum += speed;
			m_fWindowFrames++;
		}

		if (t < SECONDS)
			return;

		if (m_fCruiseFrom < 0)
		{
			Fail(string.Format("cruise_not_reached ship_speed=%1", speed.ToString(-1, 2)));
			return;
		}

		CloseWindow(t);
		Judge(t);
		Finish();
	}

	//------------------------------------------------------------------------------------------------
	//! The ship's run: the cruise starts once it has held CRUISE_SPEED for SETTLE_SECONDS, then it
	//! slows and runs up again.
	protected void Drive(float t, float speed)
	{
		if (!m_bReleased && t >= REST_SECONDS)
		{
			m_bReleased = true;
			m_Drive.SetCruiseSpeed(m_fCruiseTarget);
			Log(string.Format("event=deck_world_speed t=%1 target=%2 ship_speed=%3", t.ToString(-1, 2), m_fCruiseTarget, speed.ToString(-1, 2)));
		}

		if (m_fCruiseFrom < 0)
		{
			if (m_fCruiseSpeedFrom < 0 && speed > CRUISE_SPEED)
				m_fCruiseSpeedFrom = t;

			if (m_fCruiseSpeedFrom >= 0 && t - m_fCruiseSpeedFrom >= SETTLE_SECONDS)
			{
				m_fCruiseFrom = t;
				foreach (CBMC_DeckWorldFlight flight : m_aFlights)
				{
					flight.Place = BodyLocal(flight.Heli);
				}

				Log(string.Format("event=deck_world_cruise t=%1 ship_speed=%2", t.ToString(-1, 2), speed.ToString(-1, 2)));
			}

			return;
		}

		if (!m_bSlowed && t - m_fCruiseFrom >= SLOW_AT_SECONDS)
		{
			m_bSlowed = true;
			m_Drive.SetCruiseSpeed(SLOW_SPEED);
			Log(string.Format("event=deck_world_speed t=%1 target=%2 ship_speed=%3", t.ToString(-1, 2), SLOW_SPEED, speed.ToString(-1, 2)));
		}

		if (!m_bSpedUp && t - m_fCruiseFrom >= FAST_AT_SECONDS)
		{
			m_bSpedUp = true;
			m_Drive.SetCruiseSpeed(m_fCruiseTarget);
			Log(string.Format("event=deck_world_speed t=%1 target=%2 ship_speed=%3", t.ToString(-1, 2), m_fCruiseTarget, speed.ToString(-1, 2)));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Whether this frame lies in a window of steady speed, opening and closing windows.
	protected bool Steady(float t)
	{
		if (t < SETTLE_FROM_SECONDS || Math.AbsFloat(m_fAccel) > STEADY_ACCEL)
		{
			m_fSteadyFrom = -1;
			CloseWindow(t);
			return false;
		}

		if (m_fSteadyFrom < 0)
			m_fSteadyFrom = t;

		if (t - m_fSteadyFrom < STEADY_SECONDS)
			return false;

		if (!m_bInWindow)
		{
			m_bInWindow = true;
			m_fWindowSpeedSum = 0;
			m_fWindowFrames = 0;
			foreach (CBMC_DeckWorldBody body : m_aBodies)
			{
				body.InWindow = false;
			}
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Adds the frame to the body's open window; a body the deck should hold and does not is noted.
	protected void Follow(CBMC_DeckWorldBody body, float t, vector local, bool locked, bool steady)
	{
		// A parked body is judged from its first lock; a flown one from its lock after landing.
		if (body.HeldFrom < 0 && locked && !m_aFlownNames.Contains(body.Name))
			body.HeldFrom = t;

		bool mustHold = body.HeldFrom >= 0 && t >= body.HeldFrom;
		if (mustHold && !locked && body.FirstLetGoAt < 0)
		{
			body.FirstLetGoAt = t;
			body.FirstLetGoReason = m_Deck.GetLastRelease(body.Body);
			Log(string.Format("event=deck_world_let_go body=%1 t=%2 reason=%3 local=%4", body.Name, t.ToString(-1, 2), body.FirstLetGoReason, local));
		}

		vector place = Vector(local[0], 0, local[2]);
		if (!steady)
		{
			// The farthest the body stands from the end of its last window while the speed changes.
			if (mustHold && !body.WindowEnds.IsEmpty())
				body.SpeedChangeShift = Math.Max(body.SpeedChangeShift, vector.Distance(place, body.WindowEnds[body.WindowEnds.Count() - 1]));

			return;
		}

		if (!body.InWindow)
		{
			body.InWindow = true;
			body.WindowHeld = mustHold;
			body.WindowFrom = t;
			body.WindowOrigin = place;
			body.Frames = 0;
			body.SumT = 0;
			body.SumTT = 0;
			body.SumX = vector.Zero;
			body.SumTX = vector.Zero;
		}

		if (!mustHold || (!locked && !m_bJointsOff))
			body.WindowHeld = false;

		float dt = t - body.WindowFrom;
		vector offset = place - body.WindowOrigin;
		body.Frames++;
		body.SumT += dt;
		body.SumTT += dt * dt;
		body.SumX = body.SumX + offset;
		body.SumTX = body.SumTX + offset * dt;
	}

	//------------------------------------------------------------------------------------------------
	//! Fits a line to each body's place through the window just ended; a window too short, or one a
	//! body was not held through, is not kept for it.
	protected void CloseWindow(float t)
	{
		if (!m_bInWindow)
			return;

		m_bInWindow = false;
		float speed = m_fWindowSpeedSum / Math.Max(m_fWindowFrames, 1);
		int kept;
		foreach (CBMC_DeckWorldBody body : m_aBodies)
		{
			if (!body.InWindow)
				continue;

			body.InWindow = false;
			float span = t - body.WindowFrom;
			float denominator = body.Frames * body.SumTT - body.SumT * body.SumT;
			if (!body.WindowHeld || span < WINDOW_SECONDS || denominator <= 0)
				continue;

			vector slope = (body.SumTX * body.Frames - body.SumX * body.SumT) * (1 / denominator);
			vector start = body.WindowOrigin + (body.SumX - slope * body.SumT) * (1 / body.Frames);
			body.WindowStarts.Insert(start);
			body.WindowEnds.Insert(start + slope * span);
			body.WindowSlopes.Insert(slope);
			body.WindowSpeeds.Insert(speed);
			body.WindowFroms.Insert(body.WindowFrom);
			body.WindowTos.Insert(t);
			body.ChangePeaks.Insert(body.SpeedChangeShift);
			body.SpeedChangeShift = 0;
			kept++;
		}

		m_iWindows++;
		Log(string.Format("event=deck_world_window t=%1 index=%2 ship_speed=%3 bodies=%4", t.ToString(-1, 2), m_iWindows, speed.ToString(-1, 2), kept));
	}

	//------------------------------------------------------------------------------------------------
	protected void Judge(float t)
	{
		Case("windows_at_three_speeds", m_iWindows >= 4 && m_bSpedUp, string.Format("windows=%1 slowed=%2 sped_up=%3", m_iWindows, m_bSlowed, m_bSpedUp));
		foreach (CBMC_DeckWorldBody body : m_aBodies)
		{
			string from = "held_from=" + body.HeldFrom.ToString(-1, 2);
			Case("stays_held_" + body.Name, body.HeldFrom >= 0 && body.FirstLetGoAt < 0 && m_Deck.IsLocked(body.Body), string.Format("%1 let_go_t=%2 reason=%3 locked=%4", from, body.FirstLetGoAt.ToString(-1, 2), body.FirstLetGoReason, m_Deck.IsLocked(body.Body)));

			// Creep: the steepest slope through a window of steady speed.
			float creep;
			string slopes;
			foreach (int index, vector slope : body.WindowSlopes)
			{
				float rate = slope.Length() * 6000;
				creep = Math.Max(creep, rate);
				slopes += string.Format(" w%1=%2cm/min@%3", index, rate.ToString(-1, 3), body.WindowSpeeds[index].ToString(-1, 2));
			}

			int windows = body.WindowSlopes.Count();
			Case("no_creep_" + body.Name, windows >= 2 && creep < CREEP_CM_PER_MINUTE, string.Format("windows=%1 creep_cm_per_min=%2%3", windows, creep.ToString(-1, 3), slopes));

			// The ship's acceleration: from the end of each window to the start of the next.
			float returned;
			float drift;
			string shifts;
			for (int index = 1; index < windows; index++)
			{
				float shift = vector.Distance(body.WindowStarts[index], body.WindowEnds[index - 1]);
				returned = Math.Max(returned, shift);
				shifts += string.Format(" %1->%2=%3cm(give_%4cm)", body.WindowSpeeds[index - 1].ToString(-1, 2), body.WindowSpeeds[index].ToString(-1, 2), (shift * 100).ToString(-1, 2), (body.ChangePeaks[index] * 100).ToString(-1, 2));
			}

			float seconds;
			if (windows > 0)
			{
				drift = vector.Distance(body.WindowEnds[windows - 1], body.WindowStarts[0]);
				seconds = body.WindowTos[windows - 1] - body.WindowFroms[0];
			}

			Case("returns_after_speed_change_" + body.Name, windows >= 2 && returned < RETURN_METRES, string.Format("changes=%1 most_cm=%2%3", windows - 1, (returned * 100).ToString(-1, 2), shifts));
			Case("holds_place_" + body.Name, windows >= 2 && drift < PLACE_METRES, string.Format("seconds=%1 drift_cm=%2", seconds.ToString(-1, 1), (drift * 100).ToString(-1, 2)));
		}

		foreach (int flown, CBMC_DeckWorldFlight flight : m_aFlights)
		{
			string name = m_aFlownNames[flown];
			Case("takes_off_free_" + name, flight.FreedAt >= 0 && flight.Height >= FLIGHT_METRES, string.Format("freed_t=%1 reason=%2 height_m=%3", flight.FreedAt.ToString(-1, 2), flight.FreedReason, flight.Height.ToString(-1, 2)));
			Case("lands_and_locks_" + name, flight.RelockedAt >= 0, string.Format("landed_t=%1 relocked_t=%2 stage=%3", flight.LandedAt.ToString(-1, 2), flight.RelockedAt.ToString(-1, 2), flight.Stage));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Steps a flown helicopter through its flight: parked to the flight time, spun up held on its
	//! gear, a climb to FLIGHT_METRES above its place, a descent until the deck carries it again, and
	//! parked held on its gear until the deck holds it, from when it is judged as the others.
	protected void Fly(CBMC_DeckWorldFlight flight, float t, float timeSlice)
	{
		IEntity heli = flight.Heli;
		if (flight.Stage == "parked")
		{
			if (m_fCruiseFrom < 0 || t - m_fCruiseFrom < FLIGHT_DELAY_SECONDS)
				return;

			flight.Simulation.EngineStart();
			flight.RotorForce = HELD_ROTOR_FORCE;
			EnterStage(flight, "spin_up", t);
		}

		flight.Simulation.SetThrottle(1);
		if (flight.Stage == "spin_up")
		{
			if (t - flight.StageFrom >= SPIN_UP_SECONDS)
			{
				Log(string.Format("event=deck_world_spun_up heli=%1 t=%2 locked=%3 rpm=%4 engine=%5", heli.GetName(), t.ToString(-1, 2), m_Deck.IsLocked(heli), flight.Simulation.RotorGetRPM(0).ToString(-1, 0), flight.Simulation.EngineIsOn()));
				EnterStage(flight, "climb", t);
			}
		}
		else if (flight.Stage == "climb" || flight.Stage == "descend")
		{
			vector local = BodyLocal(heli);
			float height = local[1] - flight.Place[1];
			flight.Height = Math.Max(flight.Height, height);
			if (flight.FreedAt < 0 && !m_Deck.IsLocked(heli) && !m_Deck.IsCarrying(heli))
			{
				flight.FreedAt = t;
				flight.FreedReason = m_Deck.GetLastRelease(heli);
				Log(string.Format("event=deck_world_freed heli=%1 t=%2 reason=%3 height_m=%4", heli.GetName(), t.ToString(-1, 2), flight.FreedReason, height.ToString(-1, 2)));
			}

			float target = CLIMB_SPEED;
			if (flight.Stage == "descend")
				target = -DESCENT_SPEED;

			flight.RotorForce = Math.Clamp(flight.RotorForce + ROTOR_FORCE_GAIN * (target - ClimbSpeed(heli)) * timeSlice, 0, MAX_ROTOR_FORCE);
			if (!m_Deck.IsCarrying(heli))
				Hover(flight, local, timeSlice);

			if (flight.Stage == "climb" && height >= FLIGHT_METRES)
			{
				EnterStage(flight, "descend", t);
			}
			else if (flight.Stage == "descend" && m_Deck.IsCarrying(heli))
			{
				flight.LandedAt = t;
				flight.RotorForce = HELD_ROTOR_FORCE;
				EnterStage(flight, "landed", t);
			}
		}
		else if (flight.Stage == "landed" && m_Deck.IsLocked(heli))
		{
			flight.RelockedAt = t;
			EnterStage(flight, "held", t);
			foreach (CBMC_DeckWorldBody body : m_aBodies)
			{
				if (body.Body == heli)
					body.HeldFrom = t;
			}
		}

		if (flight.Stage != "held" && flight.Stage != "failed" && t - flight.StageFrom > FLIGHT_SECONDS)
			EnterStage(flight, "failed", t);

		flight.Simulation.RotorSetForceScaleState(0, flight.RotorForce);
	}

	//------------------------------------------------------------------------------------------------
	//! The pilot's hover hold: pushes the helicopter toward its place over the deck and against its
	//! motion over the deck, and takes out its turn against the ship.
	protected void Hover(CBMC_DeckWorldFlight flight, vector local, float timeSlice)
	{
		Physics physics = flight.Heli.GetPhysics();
		Physics shipPhysics = m_Boat.GetPhysics();
		vector ship[4];
		vector pose[4];
		shipPhysics.GetDirectWorldTransform(ship);
		physics.GetDirectWorldTransform(pose);
		vector off = ship[0] * (local[0] - flight.Place[0]) + ship[2] * (local[2] - flight.Place[2]);
		vector relative = physics.GetVelocity() - shipPhysics.GetVelocityAt(pose[3]);
		relative = relative - ship[1] * vector.Dot(relative, ship[1]);
		vector accel = off * -HOVER_PLACE_GAIN - relative * HOVER_SPEED_GAIN;
		if (accel.Length() > HOVER_ACCEL)
			accel = accel.Normalized() * HOVER_ACCEL;

		physics.ApplyImpulse(accel * (physics.GetMass() * timeSlice));
		vector turn = physics.GetAngularVelocity() - shipPhysics.GetAngularVelocity();
		float yaw = vector.Dot(turn, ship[1]);
		physics.SetAngularVelocity(physics.GetAngularVelocity() - ship[1] * (yaw * Math.Min(1, HOVER_TURN_DAMPING * timeSlice)));
	}

	//------------------------------------------------------------------------------------------------
	protected void EnterStage(CBMC_DeckWorldFlight flight, string stage, float t)
	{
		Log(string.Format("event=deck_world_flight heli=%1 stage=%2 t=%3 local=%4 locked=%5 carried=%6 rotor_force=%7", flight.Heli.GetName(), stage, t.ToString(-1, 2), BodyLocal(flight.Heli), m_Deck.IsLocked(flight.Heli), m_Deck.IsCarrying(flight.Heli), flight.RotorForce.ToString(-1, 2)));
		flight.Stage = stage;
		flight.StageFrom = t;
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
	override protected void End()
	{
		if (m_Data)
		{
			m_Data.Close();
			m_Data = null;
		}

		if (m_Drive && m_fCruiseTarget > 0)
			m_Drive.SetCruiseSpeed(m_fCruiseTarget);

		CBM_FlightDeckComponent.SetLockDisabled(false);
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
