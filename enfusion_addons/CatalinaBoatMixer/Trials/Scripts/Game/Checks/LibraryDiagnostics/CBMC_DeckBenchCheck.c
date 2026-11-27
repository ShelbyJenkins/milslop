//! -cbmCheck deck-bench: what the flight deck costs a fully loaded ship, against the same bodies
//! parented to the ship in the hierarchy. The deck world's bodies are joined by the config's
//! deck_lock vehicle and container set down in turn at each clear point of m_aExtraPoints while the
//! ship is at rest. Once the ship has held its cruise for SETTLE_SECONDS, the check measures one
//! window per mode in turn, of the modes -cbmcDeckBenchModes names (deck, hierarchy and carry by
//! default):
//!
//! - deck: the flight deck carries and holds every body with its joints.
//! - hierarchy: every body is parented to the ship with AddChild and kept at rest against it before
//!   each physics step, as the earlier hierarchy lock held vehicles; the deck's carry and lock are
//!   off.
//! - carry: the deck carries the vehicles but holds nothing with joints, for reference: what the
//!   joints cost. With the carry off too the vehicles' own wheel and gear solvers brake them to rest
//!   in the world and the deck runs out from under them.
//! - static, run alone: the flight deck is switched off for the whole run, and every body is parented
//!   to the ship at rest, before the ship moves; no script touches a body after that.
//! - parented: the flight deck is switched off and every body parented to the ship where it stands,
//!   put at rest against it once; as in the static run, nothing touches a body after that.
//!
//! Parenting modes require Hierarchy on each vehicle. The global Vehicle_Base override
//! was removed because it duplicated existing vehicle components. Vehicles without Hierarchy
//! cannot parent; use Trials-owned variants that add it only where missing before comparing modes.
//!
//! Each window settles, then measures MEASURE_SECONDS: the mean frame time and the engine's mean
//! simulation time a frame, and its simulation time per second of game time. The runner runs it
//! without a frame cap, so a frame takes the time its work does. The modes repeat ROUNDS times so that drift on the
//! shared machine falls on each alike; the judge logs each mode's median over the rounds and its cost
//! over each other mode's (event=deck_bench_cost). Frames carry whatever else the machine runs; the
//! runner's summary names the other Reforger processes that took processor time.
//!
//! With -cbmcDeckBenchClient=1 a game client joins, for a run of the deck and parented modes or the
//! static mode alone: the server holds the ship at rest until the client's player has been in the
//! world for CLIENT_SETUP_SECONDS, and the client measures its own frames in windows of the same
//! mode, with its render and GPU time; it starts each window a little after the server and ends its
//! measure CLIENT_LAG_SECONDS early. In the static and parented modes the client switches its own
//! deck off and parents its copies of the bodies the server's parenting has not reached. The server
//! ends once the client has left, or CLIENT_TAIL_SECONDS after its last window.
//!
//! With -cbmcDeckBenchClientModes, for a client run of the deck mode, the server runs the deck
//! throughout and the client cycles its own windows through the modes named, of:
//!
//! - deck: the client draws its copies of the containers on the places the server holds them at,
//!   each frame.
//! - cargo_parented: the client parents its copies of the containers to the ship; its deck, which
//!   leaves a parented body alone, runs on.
//! - deck_off: the containers parented, the client's deck switched off.
//!
//! With -cbmcDeckBenchEmpty=1, for a deck-only run, the server deletes the world's deck bodies and
//! sets down no extras, so that both machines measure the bare ship.
//!
//! With -cbmcDeckBenchWind=<m/s> the ocean's wind is set to that speed for the run, for a seaway.
//!
//! A client's window also passes only if the ship tilts there without a jump
//! (CBM_ShipPlaybackComponent draws it on the exact poses the server sends); a control run switches
//! Exact off on the ship's CBM_ShipPlaybackComponent in Workbench.
//!
//! Every window also logs the deck's own script time on its machine, by part (CBMC_DeckTiming,
//! event=deck_bench_timing).
class CBMC_DeckBenchCheck : CBMC_Check
{
	static const float CRUISE_SPEED = 2.5;
	static const float SETTLE_SECONDS = 10;
	//! Seconds a window settles before it is measured: the deck's mode needs a second's stillness
	//! before it holds the bodies again.
	static const float DECK_SETTLE_SECONDS = 5;
	static const float SETTLE_WINDOW_SECONDS = 3;
	//! Seconds between the deck letting the bodies go and their parenting, so the deck has dropped
	//! its joints first.
	static const float DETACH_SECONDS = 0.5;
	static const float MEASURE_SECONDS = 8;
	//! The flight deck's height in the ship's frame, and how far above it extra bodies are dropped.
	static const float DECK_SURFACE_Y = 16.45;
	static const float DROP_HEIGHT = 0.3;
	static const float DECK_REACH_METRES = 0.25;
	static const int ROUNDS = 3;
	static const int MIN_FRAMES = 100;
	//! Rounds of the deck's trace under each helicopter the cost of a trace is timed over, and how far
	//! below a vehicle the deck looks for itself (CBM_FlightDeckComponent.DECK_TRACE_METRES).
	static const int TRACE_ROUNDS = 400;
	static const float TRACE_METRES = 4;
	//! The static run: seconds the bodies settle on the deck after the drop before they are parented.
	static const float STATIC_PARENT_SECONDS = 5;
	//! With a client: how long the server waits for the client's player, how long the client has
	//! after its player appears before the ship moves, when the client looks for the bodies on the
	//! deck, and how long the server waits for the client to leave after its own last window; a
	//! client cycling its own modes runs more windows than the server.
	static const float CLIENT_WAIT_SECONDS = 240;
	static const float CLIENT_SETUP_SECONDS = 15;
	static const float CLIENT_FIND_SECONDS = 3;
	static const float CLIENT_TAIL_SECONDS = 150;
	static const float CLIENT_LAG_SECONDS = 1;
	//! A body counts as on the deck within this far below the deck's height in the ship's frame; a
	//! client logs the vehicles and containers within this far of the ship that are not on its deck.
	static const float ON_DECK_METRES = 2;
	//! The bodies that bobbed most a window's bob line lists.
	static const int BOB_LISTED = 5;
	//! The jitter line: motion faster than FAST_SECONDS is told from the slower swing of the waves,
	//! frames are tracked at most TRACK_HZ times a second, and the ship is tracked at points
	//! TRACK_REACH_METRES fore and aft on its deck.
	static const float FAST_SECONDS = 0.5;
	static const float TRACK_HZ = 120;
	static const float TRACK_REACH_METRES = 90;
	//! A frame whose move stands further than JUMP_METRES off the mean move of the frames within
	//! FAST_SECONDS about it is a jump.
	static const float JUMP_METRES = 0.01;
	//! Jumps a second the ship's tilt may make on a client, at TRACK_REACH_METRES: under one a window.
	static const float MAX_TILT_JUMPS_PER_SECOND = 0.1;
	static const float STRAY_METRES = 2000;
	protected ref array<string> m_aNames = {"CBM_Deck_Cargo", "CBM_Deck_M151", "CBM_Deck_Huey_01", "CBM_Deck_Huey_02", "CBM_Deck_Huey_03", "CBM_Deck_Huey_04", "CBM_Deck_Huey_05", "CBM_Deck_Huey_06", "CBM_Deck_Huey_07", "CBM_Deck_Mi8_01", "CBM_Deck_Mi8_02", "CBM_Deck_Mi8_03"};
	protected ref array<string> m_aModes = {"deck", "hierarchy", "carry"};
	//! Ship-local points on the flight deck, clear of the world's bodies and the lifts, where extra
	//! bodies are set down; a point where the ship's deck does not lie within DECK_REACH_METRES of
	//! DECK_SURFACE_Y is skipped.
	protected ref array<vector> m_aExtraPoints = {"4 0 -60", "4 0 -40", "4 0 -20", "4 0 20", "0 0 -70", "0 0 -50", "0 0 -30", "0 0 30"};
	protected ref array<IEntity> m_aExtras = {};
	protected IEntity m_TracedBody;
	//! Helicopters the deck held on their gear at the end of the last deck window.
	protected int m_iHeldOnGear;
	protected static CBMC_DeckBenchCheck s_Active;

	protected CBM_FlightDeckComponent m_Deck;
	protected ref array<IEntity> m_aBodies = {};
	protected bool m_bStatic;
	protected bool m_bClient;
	protected bool m_bClientExpected;
	//! The client cycles its own modes while the server runs the deck.
	protected bool m_bClientModes;
	//! The deck is emptied before the run: the ship is measured bare.
	protected bool m_bEmpty;
	protected ResourceName m_sContainer;
	protected CBM_DeckHierarchyBoatDriveComponent m_Drive;
	protected float m_fCruiseTarget;
	protected bool m_bCruiseHeld;
	protected bool m_bParentedAtStart;
	protected bool m_bBodiesFound;
	protected float m_fClientSeenAt = -1;
	protected float m_fWindowsDoneAt = -1;
	//! A client's next window starts when the server's does.
	protected float m_fNextWindowAt = -1;
	protected float m_fCruiseSpeedFrom = -1;
	protected float m_fCruiseFrom = -1;
	protected int m_iWindow = -1;
	protected string m_sMode;
	protected float m_fWindowFrom;
	protected float m_fSettle;
	protected bool m_bParentPending;
	protected bool m_bMeasuring;
	protected float m_fMeasureFrom;
	protected int m_iFrames;
	protected float m_fSimulationMs;
	protected float m_fFrameTimeMs;
	protected float m_fFrameSumMs;
	protected float m_fRenderMs;
	protected float m_fGpuMs;
	protected ref array<float> m_aFrameMs = {};
	//! Each body's place on the ship when the window's measure began.
	protected ref array<vector> m_aWindowLocal = {};
	//! Each body's height on the ship in every frame of the window's measure.
	protected ref array<ref array<float>> m_aHeights = {};
	//! Each body's destruction, null for a body without one, and its damage phase and health when
	//! last looked at.
	protected ref array<SCR_DestructionMultiPhaseComponent> m_aDestruction;
	protected ref array<int> m_aDamagePhase = {};
	protected ref array<float> m_aHealth = {};
	//! Every tracked frame of the window's measure, just before it is drawn: the x, y and z of each
	//! tracked point (TrackNames), the world time of each in seconds, and when the last frame was
	//! tracked.
	protected ref array<ref array<float>> m_aTrack = {};
	protected ref array<float> m_aTrackTimes = {};
	protected float m_fTrackedAt = -1;
	protected static CBMC_DeckBenchCheck s_Tracker;
	//! Each mode's windows: mean simulation milliseconds a frame and per second, mean frame time.
	protected ref map<string, ref array<float>> m_mSimPerFrame = new map<string, ref array<float>>();
	protected ref map<string, ref array<float>> m_mSimPerSecond = new map<string, ref array<float>>();
	protected ref map<string, ref array<float>> m_mFrameMs = new map<string, ref array<float>>();

	//------------------------------------------------------------------------------------------------
	override bool RunsOnClients() { return true; }

	//------------------------------------------------------------------------------------------------
	override protected float GetCalmSeconds()
	{
		return 0;
	}

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		string text;
		if (System.GetCLIParam("cbmcDeckBenchModes", text) && text != string.Empty)
		{
			m_aModes.Clear();
			text.Split(",", m_aModes, true);
		}

		foreach (string mode : m_aModes)
		{
			if (mode != "deck" && mode != "hierarchy" && mode != "carry" && mode != "static" && mode != "parented")
			{
				Fail("unknown_mode mode=" + mode);
				return false;
			}
		}

		m_bStatic = m_aModes.Contains("static");
		if (m_aModes.IsEmpty() || (m_bStatic && m_aModes.Count() > 1))
		{
			Fail("modes=" + ModesText() + " static_runs_alone");
			return false;
		}

		m_bClient = Replication.IsClient();
		m_bClientExpected = System.GetCLIParam("cbmcDeckBenchClient", text) && text == "1";
		if (m_bClientExpected && !m_bStatic)
		{
			foreach (string clientRunMode : m_aModes)
			{
				if (clientRunMode != "deck" && clientRunMode != "parented")
				{
					Fail("modes=" + ModesText() + " client_runs_deck_and_parented_or_static");
					return false;
				}
			}
		}

		m_bEmpty = System.GetCLIParam("cbmcDeckBenchEmpty", text) && text == "1";
		if (m_bEmpty && (m_aModes.Count() != 1 || m_aModes[0] != "deck"))
		{
			Fail("empty modes=" + ModesText() + " need_deck_run");
			return false;
		}

		if (System.GetCLIParam("cbmcDeckBenchClientModes", text) && text != string.Empty)
		{
			if (!m_bClientExpected || m_aModes.Count() != 1 || m_aModes[0] != "deck")
			{
				Fail("client_modes=" + text + " need_client_deck_run");
				return false;
			}

			array<string> clientModes = {};
			text.Split(",", clientModes, true);
			foreach (string clientMode : clientModes)
			{
				if (clientMode != "deck" && clientMode != "cargo_parented" && clientMode != "deck_off")
				{
					Fail("unknown_client_mode mode=" + clientMode);
					return false;
				}
			}

			m_bClientModes = true;
			if (m_bClient)
				m_aModes = clientModes;
		}

		if (!RequireArgument("cbmcDeckLockContainer", text))
			return false;

		m_sContainer = text;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected string ModesText()
	{
		string text;
		foreach (int index, string mode : m_aModes)
		{
			if (index > 0)
				text += ",";

			text += mode;
		}

		return text;
	}

	//------------------------------------------------------------------------------------------------
	protected string MachineName()
	{
		if (m_bClient)
			return "client";

		return "server";
	}

	//------------------------------------------------------------------------------------------------
	override protected void CalmSea()
	{
		// The world keeps its authored sea, as in Workbench Play, unless the run names a wind.
		string text;
		if (!System.GetCLIParam("cbmcDeckBenchWind", text) || text == string.Empty)
			return;

		m_fCalmWindSpeed = text.ToFloat();
		super.CalmSea();
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		m_Deck = CBM_FlightDeckComponent.Cast(m_Boat.FindComponent(CBM_FlightDeckComponent));
		if (!m_Deck)
		{
			Fail("flight_deck_component_missing");
			return;
		}

		if (m_bStatic)
			CBM_FlightDeckComponent.SetDeckDisabled(true);

		CBMC_DeckTiming.Reset();
		CBMC_DeckTiming.s_bOn = true;
		s_Tracker = this;
		foreach (string mode : m_aModes)
		{
			m_mSimPerFrame.Set(mode, {});
			m_mSimPerSecond.Set(mode, {});
			m_mFrameMs.Set(mode, {});
		}

		if (m_bClient)
		{
			Log(string.Format("event=deck_bench_plan machine=client modes=%1 rounds=%2 measure_seconds=%3", ModesText(), ROUNDS, MeasureSeconds()));
			return;
		}

		foreach (string name : m_aNames)
		{
			IEntity body = m_World.FindEntityByName(name);
			if (!body || !body.GetPhysics())
			{
				Fail("deck_body_missing name=" + name);
				return;
			}

			m_aBodies.Insert(body);
		}

		if (m_bEmpty)
		{
			foreach (IEntity emptied : m_aBodies)
			{
				SCR_EntityHelper.DeleteEntityAndChildren(emptied);
			}

			Log(string.Format("event=deck_bench_emptied bodies=%1", m_aBodies.Count()));
			m_aBodies.Clear();
		}
		else if (!SpawnExtras())
		{
			return;
		}

		m_bBodiesFound = true;
		m_Drive = CBM_DeckHierarchyBoatDriveComponent.Cast(m_Boat.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
		if (!m_Drive)
		{
			Fail("drive_missing");
			return;
		}

		// The ship stays at rest until the static run's bodies are parented and the client is in.
		if (m_bStatic || m_bClientExpected)
		{
			m_fCruiseTarget = m_Drive.GetCruiseSpeed();
			// The check's own start is the drive's full order at once.
			m_Drive.SetAcceleration(0);
			m_Drive.SetCruiseSpeed(0);
			m_bCruiseHeld = true;
		}

		// The ship's pre-step event keeps parented bodies at rest (CBMC_HeliLoadCheck.c's modded Vehicle).
		s_Active = this;
		m_Boat.SetEventMask(EntityEvent.SIMULATE);
		Log(string.Format("event=deck_bench_plan machine=server bodies=%1 extra=%2 modes=%3 rounds=%4 measure_seconds=%5 client=%6", m_aBodies.Count(), m_aExtras.Count(), ModesText(), ROUNDS, MEASURE_SECONDS, m_bClientExpected));
		Log(string.Format("event=ready check=%1", m_sName));
	}

	//------------------------------------------------------------------------------------------------
	//! The config's deck_lock vehicle and container in turn at each clear point, facing forward,
	//! dropped onto the deck; each joins the measured bodies.
	protected bool SpawnExtras()
	{
		array<ResourceName> prefabs = {};
		string text;
		if (!RequireArgument("cbmcDeckLockVehicle", text))
			return false;

		prefabs.Insert(text);
		if (!RequireArgument("cbmcDeckLockContainer", text))
			return false;

		prefabs.Insert(text);
		foreach (int index, vector point : m_aExtraPoints)
		{
			vector surface = Vector(point[0], DECK_SURFACE_Y, point[2]);
			TraceParam trace = new TraceParam();
			trace.Start = m_Boat.CoordToParent(surface + Vector(0, DECK_REACH_METRES, 0));
			trace.End = m_Boat.CoordToParent(surface - Vector(0, DECK_REACH_METRES, 0));
			trace.Flags = TraceFlags.ENTS;
			m_World.TraceMove(trace, null);
			if (!trace.TraceEnt || trace.TraceEnt != m_Boat)
			{
				Log(string.Format("event=deck_bench_point_skipped point=%1", point));
				continue;
			}

			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			m_Boat.GetTransform(params.Transform);
			params.Transform[3] = m_Boat.CoordToParent(surface + Vector(0, 3, 0));
			IEntity body = GetGame().SpawnEntityPrefab(Resource.Load(prefabs[index % prefabs.Count()]), m_World, params);
			if (!body || !body.GetPhysics())
			{
				Fail("extra_body_spawn point=" + point.ToString());
				return false;
			}

			vector mins, maxs;
			body.GetBounds(mins, maxs);
			vector target[4];
			m_Boat.GetTransform(target);
			target[3] = m_Boat.CoordToParent(surface + Vector(0, DROP_HEIGHT - mins[1], 0));
			body.SetTransform(target);
			body.GetPhysics().SetVelocity(vector.Zero);
			body.GetPhysics().SetAngularVelocity(vector.Zero);
			body.SetName("CBMC_DeckBench_" + index.ToString());
			m_aExtras.Insert(body);
			m_aBodies.Insert(body);
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The ship's EntityEvent.SIMULATE, before every physics step.
	static void ShipSimulate(IEntity owner, float timeSlice)
	{
		if (s_Active && owner == s_Active.m_Boat && s_Active.m_sMode == "hierarchy")
			s_Active.HoldParented();
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (m_fWindowsDoneAt >= 0)
		{
			if (!m_bClientExpected || GetGame().GetPlayerManager().GetPlayerCount() == 0 || t - m_fWindowsDoneAt >= CLIENT_TAIL_SECONDS)
				Finish();

			return;
		}

		if (m_fNextWindowAt >= 0)
		{
			if (t < m_fNextWindowAt)
				return;

			m_fNextWindowAt = -1;
			StartWindow(m_iWindow + 1, t);
			return;
		}

		if (!m_bBodiesFound)
		{
			if (t < CLIENT_FIND_SECONDS)
				return;

			FindDeckBodies();
			if (m_bFinished)
				return;
		}

		WatchDamage(t);
		if (m_bStatic && !m_bParentedAtStart)
		{
			if (t < STATIC_PARENT_SECONDS)
				return;

			ParentAtRest();
		}

		if (m_bCruiseHeld)
		{
			if (!ClientReady(t))
				return;

			m_Drive.SetCruiseSpeed(m_fCruiseTarget);
			m_bCruiseHeld = false;
			Log(string.Format("event=deck_bench_cruise t=%1 target=%2 ship_speed=%3", t.ToString(-1, 2), m_fCruiseTarget, m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 3)));
		}

		if (m_fCruiseFrom < 0)
		{
			float speed = vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_Boat.GetTransformAxis(2));
			if (m_fCruiseSpeedFrom < 0 && speed > CRUISE_SPEED)
				m_fCruiseSpeedFrom = t;

			if (m_fCruiseSpeedFrom >= 0 && t - m_fCruiseSpeedFrom >= SETTLE_SECONDS)
			{
				m_fCruiseFrom = t;
				StartWindow(0, t);
			}

			return;
		}

		if (m_bParentPending && t - m_fWindowFrom >= DETACH_SECONDS)
		{
			m_bParentPending = false;
			Parent();
		}

		if (t - m_fWindowFrom < m_fSettle)
			return;

		if (!m_bMeasuring)
		{
			m_bMeasuring = true;
			m_fMeasureFrom = t;
			m_iFrames = 0;
			m_fSimulationMs = 0;
			m_fFrameTimeMs = 0;
			m_fFrameSumMs = 0;
			m_fRenderMs = 0;
			m_fGpuMs = 0;
			m_aFrameMs.Clear();
			CBMC_DeckTiming.Reset();
			m_aWindowLocal.Clear();
			m_aHeights.Clear();
			foreach (IEntity body : m_aBodies)
			{
				m_aWindowLocal.Insert(m_Boat.CoordToLocal(body.GetOrigin()));
				m_aHeights.Insert({});
			}

			m_aTrack.Clear();
			m_aTrackTimes.Clear();
			for (int channel = 0; channel < 3 * (6 + 2 * m_aBodies.Count()); channel++)
			{
				m_aTrack.Insert({});
			}

			m_fTrackedAt = -1;

			return;
		}

		m_iFrames++;
		foreach (int bodyIndex, IEntity measured : m_aBodies)
		{
			vector height = m_Boat.CoordToLocal(measured.GetOrigin());
			m_aHeights[bodyIndex].Insert(height[1]);
		}

		m_aFrameMs.Insert(timeSlice * 1000);
		m_fFrameSumMs += timeSlice * 1000;
		ProfileData profile = System.GetProfileData();
		if (profile)
		{
			m_fSimulationMs += profile.SimulationTimeMs;
			m_fFrameTimeMs += profile.FrameTimeMs;
			m_fRenderMs += profile.RenderTimeMs;
			m_fGpuMs += profile.GPUTimeMs;
		}

		if (t - m_fMeasureFrom < MeasureSeconds())
			return;

		EndWindow(t);
	}

	//------------------------------------------------------------------------------------------------
	//! A client sees the ship reach its cruise, and so starts each window, a little after the server:
	//! it ends each measure CLIENT_LAG_SECONDS early, within the server's window of the same mode, and
	//! starts its next window when the server's window would end.
	protected float MeasureSeconds()
	{
		if (m_bClient)
			return MEASURE_SECONDS - CLIENT_LAG_SECONDS;

		return MEASURE_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	//! Puts the bodies into the window's mode: the deck's carry and lock, the hierarchy or free.
	protected void StartWindow(int index, float t)
	{
		string previous = m_sMode;
		m_iWindow = index;
		m_sMode = m_aModes[index % m_aModes.Count()];
		m_fWindowFrom = t;
		m_bMeasuring = false;
		m_fSettle = SETTLE_WINDOW_SECONDS;
		if (previous == "hierarchy" || previous == "parented" || previous == "cargo_parented" || previous == "deck_off")
			Unparent();

		if (previous == "deck_off" || previous == "parented")
			CBM_FlightDeckComponent.SetDeckDisabled(false);

		if (m_sMode == "static")
		{
			// The bodies were parented at rest and the deck switched off at the start.
		}
		else if (m_sMode == "parented")
		{
			CBM_FlightDeckComponent.SetDeckDisabled(true);
			ParentAll();
		}
		else if (m_sMode == "cargo_parented")
		{
			ParentCargo();
		}
		else if (m_sMode == "deck_off")
		{
			ParentCargo();
			CBM_FlightDeckComponent.SetDeckDisabled(true);
		}
		else if (m_sMode == "deck")
		{
			CBM_FlightDeckComponent.SetCarryDisabled(false);
			CBM_FlightDeckComponent.SetLockDisabled(false);
			m_fSettle = DECK_SETTLE_SECONDS;
		}
		else if (m_sMode == "carry")
		{
			CBM_FlightDeckComponent.SetCarryDisabled(false);
			CBM_FlightDeckComponent.SetLockDisabled(true);
		}
		else
		{
			CBM_FlightDeckComponent.SetCarryDisabled(true);
			CBM_FlightDeckComponent.SetLockDisabled(true);
			m_bParentPending = true;
			m_fSettle = DETACH_SECONDS + SETTLE_WINDOW_SECONDS;
		}

		Log(string.Format("event=deck_bench_stage window=%1 mode=%2 t=%3 settle=%4", index, m_sMode, t.ToString(-1, 2), m_fSettle));
	}

	//------------------------------------------------------------------------------------------------
	protected void EndWindow(float t)
	{
		m_aFrameMs.Sort();
		int last = m_aFrameMs.Count() - 1;
		float median = m_aFrameMs[last / 2];
		float slow = m_aFrameMs[(int)(last * 0.95)];
		float frames = Math.Max(m_iFrames, 1);
		float simPerFrame = m_fSimulationMs / frames;
		float simPerSecond = m_fSimulationMs / Math.Max(t - m_fMeasureFrom, 0.001);
		float frameTime = m_fFrameTimeMs / frames;
		float meanFrame = m_fFrameSumMs / frames;
		float moved;
		foreach (int index, IEntity body : m_aBodies)
		{
			if (body && index < m_aWindowLocal.Count())
				moved = Math.Max(moved, vector.Distance(m_Boat.CoordToLocal(body.GetOrigin()), m_aWindowLocal[index]));
		}

		m_mSimPerFrame.Get(m_sMode).Insert(simPerFrame);
		m_mSimPerSecond.Get(m_sMode).Insert(simPerSecond);
		m_mFrameMs.Get(m_sMode).Insert(meanFrame);
		string line = string.Format("event=deck_bench_window machine=%1 window=%2 mode=%3 frames=%4 mean_frame_ms=%5 mean_sim_ms=%6 p50_ms=%7 p95_ms=%8 fps=%9", MachineName(), m_iWindow, m_sMode, m_iFrames, meanFrame.ToString(-1, 3), simPerFrame.ToString(-1, 3), median.ToString(-1, 3), slow.ToString(-1, 3), (1000 / Math.Max(meanFrame, 0.01)).ToString(-1, 0));
		line += string.Format(" sim_ms_per_second=%1 mean_render_ms=%2 mean_gpu_ms=%3 profile_frame_ms=%4 moved_max_m=%5 bodies=%6", simPerSecond.ToString(-1, 1), (m_fRenderMs / frames).ToString(-1, 3), (m_fGpuMs / frames).ToString(-1, 3), frameTime.ToString(-1, 3), moved.ToString(-1, 3), m_aBodies.Count());
		line += string.Format(" held=%1 carried=%2 parented=%3 awake=%4 damaged=%5 ship_speed=%6", CountHeld(), CountCarried(), CountParented(), CountAwake(), CountDamaged(), m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 2));
		Log(line);
		LogTiming(frames);
		LogBob(t - m_fMeasureFrom);
		LogJitter(t - m_fMeasureFrom);
		float tiltJumps = LogJumps(t - m_fMeasureFrom);
		Case(string.Format("measured_%1_%2_%3", MachineName(), m_sMode, m_iWindow / m_aModes.Count()), m_iFrames >= MIN_FRAMES && ModeHolds() && CountDamaged() == 0, line);
		if (m_bClient)
			Case(string.Format("tilt_steady_on_client_%1_%2", m_sMode, m_iWindow / m_aModes.Count()), tiltJumps < MAX_TILT_JUMPS_PER_SECOND, string.Format("tilt_jumps_per_s=%1 limit=%2 exact=%3", tiltJumps.ToString(-1, 2), MAX_TILT_JUMPS_PER_SECOND, IsShipExact()));
		if (m_sMode == "deck")
			m_iHeldOnGear = CountHeldOnGear();
		if (m_iWindow + 1 < ROUNDS * m_aModes.Count())
		{
			// A client waits out the rest of the server's window.
			if (m_bClient)
			{
				m_fNextWindowAt = m_fMeasureFrom + MEASURE_SECONDS;
				return;
			}

			StartWindow(m_iWindow + 1, t);
			return;
		}

		if (m_sMode == "hierarchy" || m_sMode == "parented")
			Unparent();

		if (m_sMode == "parented")
			CBM_FlightDeckComponent.SetDeckDisabled(false);

		if (!m_bStatic)
		{
			CBM_FlightDeckComponent.SetCarryDisabled(false);
			CBM_FlightDeckComponent.SetLockDisabled(false);
		}

		m_sMode = string.Empty;
		for (int first = 0; first < m_aModes.Count(); first++)
		{
			for (int second = first + 1; second < m_aModes.Count(); second++)
			{
				Cost(m_aModes[first], m_aModes[second]);
			}
		}

		if (m_bClient)
		{
			Finish();
			// The server ends once the client has left.
			GetGame().RequestClose();
			return;
		}

		// The burst of traces would fall in one of the client's windows.
		if (m_aModes.Contains("deck") && !m_bClientModes && !m_bEmpty)
			MeasureDeckTrace();

		m_fWindowsDoneAt = t;
	}

	//------------------------------------------------------------------------------------------------
	//! How the bodies bobbed against the ship over the window's measure, as this machine places them
	//! each frame: the peak-to-peak of each one's height on the ship, and how often it swung across
	//! its mean height and back, a swing counted once it passes a quarter of the half span beyond it.
	//! Logs the median and most of the vehicles' and the containers' spans, and the BOB_LISTED bodies
	//! that bobbed most.
	protected void LogBob(float seconds)
	{
		array<float> spans = {};
		array<float> hertz = {};
		array<float> vehicleSpans = {};
		float containerMax;
		foreach (int index, IEntity body : m_aBodies)
		{
			array<float> heights = m_aHeights[index];
			float span;
			float cycles;
			if (!heights.IsEmpty())
			{
				float low = heights[0];
				float high = heights[0];
				float sum;
				foreach (float value : heights)
				{
					low = Math.Min(low, value);
					high = Math.Max(high, value);
					sum += value;
				}

				span = high - low;
				float mean = sum / heights.Count();
				float band = Math.Max(span * 0.125, 0.001);
				int side;
				int crossings;
				foreach (float sample : heights)
				{
					int now = side;
					if (sample > mean + band)
						now = 1;
					else if (sample < mean - band)
						now = -1;

					if (side != 0 && now != side)
						crossings++;

					side = now;
				}

				cycles = crossings * 0.5;
			}

			spans.Insert(span);
			hertz.Insert(cycles / Math.Max(seconds, 0.001));
			if (Vehicle.Cast(body))
				vehicleSpans.Insert(span);
			else
				containerMax = Math.Max(containerMax, span);
		}

		vehicleSpans.Sort();
		float vehicleMedian;
		float vehicleMax;
		if (!vehicleSpans.IsEmpty())
		{
			vehicleMedian = vehicleSpans[(vehicleSpans.Count() - 1) / 2];
			vehicleMax = vehicleSpans[vehicleSpans.Count() - 1];
		}

		string listed;
		array<bool> taken = {};
		foreach (float unused : spans)
		{
			taken.Insert(false);
		}

		for (int rank = 0; rank < Math.Min(BOB_LISTED, spans.Count()); rank++)
		{
			int most = -1;
			foreach (int candidate, float candidateSpan : spans)
			{
				if (!taken[candidate] && (most < 0 || candidateSpan > spans[most]))
					most = candidate;
			}

			taken.Set(most, true);
			if (rank > 0)
				listed += ",";

			listed += string.Format("%1:%2cm@%3hz", Label(most), (spans[most] * 100).ToString(-1, 1), hertz[most].ToString(-1, 1));
		}

		Log(string.Format("event=deck_bench_bob machine=%1 window=%2 mode=%3 vehicles_p2p_cm_median=%4 vehicles_p2p_cm_max=%5 containers_p2p_cm_max=%6 most=%7", MachineName(), m_iWindow, m_sMode, (vehicleMedian * 100).ToString(-1, 1), (vehicleMax * 100).ToString(-1, 1), (containerMax * 100).ToString(-1, 1), listed));
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the ship's CBM_ShipPlaybackComponent has Exact on.
	protected bool IsShipExact()
	{
		CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(m_Boat.FindComponent(CBM_ShipPlaybackComponent));
		return playback && playback.IsExactOn();
	}

	//------------------------------------------------------------------------------------------------
	//! After every frame (CBM_DeckCarryHook.c).
	static void TrackFrame()
	{
		if (s_Tracker)
			s_Tracker.Track();
	}

	//------------------------------------------------------------------------------------------------
	//! While a window measures, at most TRACK_HZ times a second: the world coordinates of the ship's
	//! deck fore and aft, the world and ship coordinates of the camera, the ship's yaw, pitch and roll
	//! as the metres they swing a point TRACK_REACH_METRES off, the ship's origin, and the world and
	//! ship coordinates of every body.
	protected void Track()
	{
		if (!m_bMeasuring || m_aTrack.IsEmpty() || !m_Boat)
			return;

		float now = m_World.GetWorldTime() / 1000;
		if (m_fTrackedAt >= 0 && now - m_fTrackedAt < 1 / TRACK_HZ)
			return;

		m_fTrackedAt = now;
		m_aTrackTimes.Insert(now);
		int channel;
		channel = TrackPoint(channel, m_Boat.CoordToParent(Vector(0, DECK_SURFACE_Y, TRACK_REACH_METRES)));
		channel = TrackPoint(channel, m_Boat.CoordToParent(Vector(0, DECK_SURFACE_Y, -TRACK_REACH_METRES)));
		vector camera;
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras && cameras.CurrentCamera())
			camera = cameras.CurrentCamera().GetOrigin();

		channel = TrackPoint(channel, camera);
		channel = TrackPoint(channel, m_Boat.CoordToLocal(camera));
		channel = TrackPoint(channel, m_Boat.GetYawPitchRoll() * Math.DEG2RAD * TRACK_REACH_METRES);
		channel = TrackPoint(channel, m_Boat.GetOrigin());
		foreach (IEntity body : m_aBodies)
		{
			channel = TrackPoint(channel, body.GetOrigin());
			channel = TrackPoint(channel, m_Boat.CoordToLocal(body.GetOrigin()));
		}
	}

	//------------------------------------------------------------------------------------------------
	protected int TrackPoint(int channel, vector point)
	{
		for (int axis = 0; axis < 3; axis++)
		{
			m_aTrack[channel + axis].Insert(point[axis]);
		}

		return channel + 3;
	}

	//------------------------------------------------------------------------------------------------
	//! The tracked point's motion faster than FAST_SECONDS: on the axis where it is widest, its
	//! peak-to-peak about its mean over FAST_SECONDS, in centimetres, and how often a second it swung
	//! across that mean and back, as "<cm>cm@<hz>hz<axis>".
	protected string FastSwing(int point, float seconds, out float widest)
	{
		widest = 0;
		float widestHertz;
		string widestAxis = "x";
		array<string> axes = {"x", "y", "z"};
		for (int axis = 0; axis < 3; axis++)
		{
			array<float> values = m_aTrack[3 * point + axis];
			int count = values.Count();
			int half = (int)Math.Round(FAST_SECONDS * 0.5 * count / Math.Max(seconds, 0.001));
			if (half < 1 || count < 2 * half + 3)
				continue;

			// Off the straight line from the first value to the last, so that the sums stay small
			// beside the coordinates.
			array<float> offsets = {};
			float first = values[0];
			float rise = (values[count - 1] - first) / (count - 1);
			foreach (int index, float value : values)
			{
				offsets.Insert(value - first - rise * index);
			}

			float sum;
			for (int index = 0; index <= 2 * half; index++)
			{
				sum += offsets[index];
			}

			array<float> residuals = {};
			float low;
			float high;
			for (int centre = half; centre < count - half; centre++)
			{
				if (centre > half)
					sum += offsets[centre + half] - offsets[centre - half - 1];

				float residual = offsets[centre] - sum / (2 * half + 1);
				residuals.Insert(residual);
				if (residuals.Count() == 1 || residual < low)
					low = residual;

				if (residuals.Count() == 1 || residual > high)
					high = residual;
			}

			float span = high - low;
			float band = Math.Max(span * 0.125, 0.001);
			int side;
			int crossings;
			foreach (float sample : residuals)
			{
				int next = side;
				if (sample > band)
					next = 1;
				else if (sample < -band)
					next = -1;

				if (side != 0 && next != side)
					crossings++;

				side = next;
			}

			if (span <= widest)
				continue;

			widest = span;
			widestHertz = crossings * 0.5 / Math.Max(seconds * residuals.Count() / count, 0.001);
			widestAxis = axes[axis];
		}

		return string.Format("%1cm@%2hz%3", (widest * 100).ToString(-1, 1), widestHertz.ToString(-1, 1), widestAxis);
	}

	//------------------------------------------------------------------------------------------------
	//! The tracked point's jumps: frames whose move stands more than JUMP_METRES off the move the mean
	//! velocity of the frames within FAST_SECONDS about it makes over the frame's own time, so that
	//! a frame that only took longer is no jump. On the axis with the most, as
	//! "<per second>/s*<median>cm(<most>cm)<axis>"; rate is how many a second.
	protected string Jumps(int point, float seconds, out float rate)
	{
		rate = 0;
		string text = "0/s";
		array<string> axes = {"x", "y", "z"};
		for (int axis = 0; axis < 3; axis++)
		{
			array<float> values = m_aTrack[3 * point + axis];
			int count = values.Count();
			int half = (int)Math.Round(FAST_SECONDS * 0.5 * count / Math.Max(seconds, 0.001));
			if (half < 1 || count < 2 * half + 4)
				continue;

			array<float> moves = {};
			array<float> times = {};
			for (int index = 1; index < count; index++)
			{
				moves.Insert(values[index] - values[index - 1]);
				times.Insert(m_aTrackTimes[index] - m_aTrackTimes[index - 1]);
			}

			float sum;
			float sumTime;
			for (int index = 0; index <= 2 * half; index++)
			{
				sum += moves[index];
				sumTime += times[index];
			}

			array<float> sizes = {};
			for (int centre = half; centre < moves.Count() - half; centre++)
			{
				if (centre > half)
				{
					sum += moves[centre + half] - moves[centre - half - 1];
					sumTime += times[centre + half] - times[centre - half - 1];
				}

				float off = Math.AbsFloat(moves[centre] - sum * times[centre] / Math.Max(sumTime, 0.0001));
				if (off > JUMP_METRES)
					sizes.Insert(off);
			}

			float axisRate = sizes.Count() / Math.Max(seconds, 0.001);
			if (sizes.IsEmpty() || axisRate <= rate)
				continue;

			rate = axisRate;
			sizes.Sort();
			text = string.Format("%1/s*%2cm(%3cm)%4", axisRate.ToString(-1, 1), (sizes[(sizes.Count() - 1) / 2] * 100).ToString(-1, 1), (sizes[sizes.Count() - 1] * 100).ToString(-1, 1), axes[axis]);
		}

		return text;
	}

	//------------------------------------------------------------------------------------------------
	//! The jumps of the ship's deck, the camera and the bodies over the window's measure, as this
	//! machine drew them (Jumps): fore and aft and the camera in the world, the camera on the ship,
	//! and the bodies on the ship, the vehicles' median and the BOB_LISTED that jumped most often.
	protected float LogJumps(float seconds)
	{
		float rate;
		string bow = Jumps(0, seconds, rate);
		string stern = Jumps(1, seconds, rate);
		string camera = Jumps(2, seconds, rate);
		string cameraShip = Jumps(3, seconds, rate);
		float turnRate;
		string turn = Jumps(4, seconds, turnRate);
		string origin = Jumps(5, seconds, rate);
		array<float> rates = {};
		array<string> texts = {};
		array<float> vehicleRates = {};
		array<float> vehicleWorldRates = {};
		foreach (int index, IEntity body : m_aBodies)
		{
			float worldRate;
			Jumps(6 + 2 * index, seconds, worldRate);
			float shipRate;
			texts.Insert(Jumps(7 + 2 * index, seconds, shipRate));
			rates.Insert(shipRate);
			if (Vehicle.Cast(body))
			{
				vehicleRates.Insert(shipRate);
				vehicleWorldRates.Insert(worldRate);
			}
		}

		vehicleRates.Sort();
		vehicleWorldRates.Sort();
		float vehicleMedian;
		float vehicleWorldMedian;
		if (!vehicleRates.IsEmpty())
		{
			vehicleMedian = vehicleRates[(vehicleRates.Count() - 1) / 2];
			vehicleWorldMedian = vehicleWorldRates[(vehicleWorldRates.Count() - 1) / 2];
		}

		string listed;
		array<bool> taken = {};
		foreach (float unused : rates)
		{
			taken.Insert(false);
		}

		for (int rank = 0; rank < Math.Min(BOB_LISTED, rates.Count()); rank++)
		{
			int most = -1;
			foreach (int candidate, float candidateRate : rates)
			{
				if (!taken[candidate] && (most < 0 || candidateRate > rates[most]))
					most = candidate;
			}

			taken.Set(most, true);
			if (rank > 0)
				listed += ",";

			listed += Label(most) + ":" + texts[most];
		}

		Log(string.Format("event=deck_bench_jumps machine=%1 window=%2 mode=%3 bow=%4 stern=%5 camera=%6 camera_ship=%7 vehicles_ship_per_s_median=%8 vehicles_world_per_s_median=%9", MachineName(), m_iWindow, m_sMode, bow, stern, camera, cameraShip, vehicleMedian.ToString(-1, 1), vehicleWorldMedian.ToString(-1, 1)) + " ship_turn=" + turn + " ship_origin=" + origin + " most_on_ship=" + listed);
		return turnRate;
	}

	//------------------------------------------------------------------------------------------------
	//! How everything moved faster than FAST_SECONDS over the window's measure, as this machine drew
	//! it: the ship's deck fore and aft and the camera in the world, the camera on the ship, the
	//! vehicles' and containers' median and most on the ship and in the world, and the BOB_LISTED
	//! bodies that moved most on the ship.
	protected void LogJitter(float seconds)
	{
		float span;
		string bow = FastSwing(0, seconds, span);
		string stern = FastSwing(1, seconds, span);
		string camera = FastSwing(2, seconds, span);
		string cameraShip = FastSwing(3, seconds, span);
		array<float> shipSpans = {};
		array<string> shipSwings = {};
		array<float> vehicleShip = {};
		array<float> vehicleWorld = {};
		float containerShip;
		float containerWorld;
		foreach (int index, IEntity body : m_aBodies)
		{
			float world;
			FastSwing(6 + 2 * index, seconds, world);
			float onShip;
			shipSwings.Insert(FastSwing(7 + 2 * index, seconds, onShip));
			shipSpans.Insert(onShip);
			if (Vehicle.Cast(body))
			{
				vehicleShip.Insert(onShip);
				vehicleWorld.Insert(world);
			}
			else
			{
				containerShip = Math.Max(containerShip, onShip);
				containerWorld = Math.Max(containerWorld, world);
			}
		}

		vehicleShip.Sort();
		vehicleWorld.Sort();
		string vehicles = "none";
		if (!vehicleShip.IsEmpty())
		{
			int last = vehicleShip.Count() - 1;
			vehicles = string.Format("ship_median=%1 ship_max=%2 world_median=%3 world_max=%4", (vehicleShip[last / 2] * 100).ToString(-1, 1), (vehicleShip[last] * 100).ToString(-1, 1), (vehicleWorld[last / 2] * 100).ToString(-1, 1), (vehicleWorld[last] * 100).ToString(-1, 1));
		}

		string listed;
		array<bool> taken = {};
		foreach (float unused : shipSpans)
		{
			taken.Insert(false);
		}

		for (int rank = 0; rank < Math.Min(BOB_LISTED, shipSpans.Count()); rank++)
		{
			int most = -1;
			foreach (int candidate, float candidateSpan : shipSpans)
			{
				if (!taken[candidate] && (most < 0 || candidateSpan > shipSpans[most]))
					most = candidate;
			}

			taken.Set(most, true);
			if (rank > 0)
				listed += ",";

			listed += Label(most) + ":" + shipSwings[most];
		}

		vector cameraLocal;
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras && cameras.CurrentCamera())
			cameraLocal = m_Boat.CoordToLocal(cameras.CurrentCamera().GetOrigin());

		// The ship's pitch and roll over the window, peak to peak, as the metres they swing a point
		// TRACK_REACH_METRES off.
		vector tiltSpan;
		for (int tiltAxis = 1; tiltAxis < 3; tiltAxis++)
		{
			array<float> tilts = m_aTrack[3 * 4 + tiltAxis];
			if (tilts.IsEmpty())
				continue;

			float lowTilt = tilts[0];
			float highTilt = tilts[0];
			foreach (float tilt : tilts)
			{
				lowTilt = Math.Min(lowTilt, tilt);
				highTilt = Math.Max(highTilt, tilt);
			}

			tiltSpan[tiltAxis] = highTilt - lowTilt;
		}

		Log(string.Format("event=deck_bench_jitter machine=%1 window=%2 mode=%3 tracked=%4 bow=%5 stern=%6 camera=%7 camera_ship=%8 camera_local=%9", MachineName(), m_iWindow, m_sMode, m_aTrack[0].Count(), bow, stern, camera, cameraShip, cameraLocal) + string.Format(" vehicles_cm=[%1] containers_cm=[ship_max=%2 world_max=%3] ship_tilt_p2p_cm=[pitch=%4 roll=%5] most_on_ship=%6", vehicles, (containerShip * 100).ToString(-1, 1), (containerWorld * 100).ToString(-1, 1), (tiltSpan[1] * 100).ToString(-1, 1), (tiltSpan[2] * 100).ToString(-1, 1), listed));
	}

	//------------------------------------------------------------------------------------------------
	//! A body's index among the measured with its name, or its prefab's where it has none.
	protected string Label(int index)
	{
		IEntity body = m_aBodies[index];
		string name = body.GetName();
		if (name == string.Empty && body.GetPrefabData())
		{
			ResourceName prefab = body.GetPrefabData().GetPrefabName();
			name = FilePath.StripExtension(FilePath.StripPath(prefab.GetPath()));
		}

		return string.Format("%1_%2", index, name);
	}

	//------------------------------------------------------------------------------------------------
	//! Logs every change of a body's damage phase or health as it happens on this machine, and each
	//! one's first.
	protected void WatchDamage(float t)
	{
		if (!m_aDestruction)
		{
			m_aDestruction = {};
			foreach (IEntity body : m_aBodies)
			{
				m_aDestruction.Insert(SCR_DestructionMultiPhaseComponent.Cast(body.FindComponent(SCR_DestructionMultiPhaseComponent)));
				m_aDamagePhase.Insert(-1);
				m_aHealth.Insert(-1);
			}
		}

		foreach (int index, SCR_DestructionMultiPhaseComponent destruction : m_aDestruction)
		{
			if (!destruction)
				continue;

			int phase = destruction.GetDamagePhase();
			float health = destruction.GetHealth();
			if (phase == m_aDamagePhase[index] && health == m_aHealth[index])
				continue;

			m_aDamagePhase.Set(index, phase);
			m_aHealth.Set(index, health);
			IEntity body = m_aBodies[index];
			Log(string.Format("event=deck_bench_damage machine=%1 t=%2 mode=%3 body=%4 phase=%5 health=%6 max_health=%7 local=%8 parented=%9", MachineName(), t.ToString(-1, 2), m_sMode, Label(index), phase, health.ToString(-1, 1), destruction.GetMaxHealth().ToString(-1, 1), m_Boat.CoordToLocal(body.GetOrigin()), body.GetParent() == m_Boat));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The deck's own script time this window, in microseconds a frame: each part's summed ticks
	//! (CBMC_DeckTiming), with the ticks and runs they come from. The parts the deck runs at the
	//! systems' points and in the ship's events add up to its total; search, hold and carry run
	//! within its step after the physics, where the ship is simulated or a remote proxy.
	protected void LogTiming(float frames)
	{
		string line = string.Format("event=deck_bench_timing machine=%1 window=%2 mode=%3 frames=%4", MachineName(), m_iWindow, m_sMode, m_iFrames);
		float total;
		for (int part = 0; part < CBMC_DeckTiming.PARTS; part++)
		{
			float us = CBMC_DeckTiming.GetMs(part) * 1000 / frames;
			if (part < CBMC_DeckTiming.NESTED)
				total += us;

			line += string.Format(" %1_us=%2 %1_ticks=%3 %1_runs=%4", CBMC_DeckTiming.NAMES[part], us.ToString(-1, 1), CBMC_DeckTiming.GetMs(part), CBMC_DeckTiming.GetRuns(part));
		}

		Log(line + string.Format(" total_us=%1", total.ToString(-1, 1)));
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the window's mode held: every body held by the deck, or parented, or every vehicle
	//! carried and nothing held.
	protected bool ModeHolds()
	{
		int count = m_aBodies.Count();
		if (m_sMode == "static" || m_sMode == "parented")
			return CountParented() == count && (m_bClient || CountHeld() == 0);

		if (m_sMode == "cargo_parented" || m_sMode == "deck_off")
			return CountParented() == CountContainers();

		// A client sees the server's holds only in where its copies stand.
		if (m_bClient)
			return true;

		if (m_sMode == "deck")
			return CountHeld() == count;

		if (m_sMode == "hierarchy")
			return CountParented() == count && CountHeld() == 0;

		int vehicles;
		foreach (IEntity body : m_aBodies)
		{
			if (Vehicle.Cast(body))
				vehicles++;
		}

		return CountHeld() == 0 && CountParented() == 0 && CountCarried() == vehicles;
	}

	//------------------------------------------------------------------------------------------------
	//! The mode's median over its windows and its cost over the base mode's, as mean frame time and
	//! fps, mean simulation time a frame and simulation time per second of game time.
	protected void Cost(string mode, string base)
	{
		if (!m_mFrameMs.Contains(mode) || !m_mFrameMs.Contains(base))
			return;

		float simSecond = Median(m_mSimPerSecond.Get(mode));
		float baseSimSecond = Median(m_mSimPerSecond.Get(base));
		float simFrame = Median(m_mSimPerFrame.Get(mode));
		float baseSimFrame = Median(m_mSimPerFrame.Get(base));
		float frame = Median(m_mFrameMs.Get(mode));
		float baseFrame = Median(m_mFrameMs.Get(base));
		Log(string.Format("event=deck_bench_cost machine=" + MachineName() + " mode=%1 base=%2 mean_frame_ms=%3 base_mean_frame_ms=%4 frame_cost_ms=%5 mean_sim_ms=%6 base_mean_sim_ms=%7 sim_cost_ms=%8 sim_ms_per_second=%9", mode, base, frame.ToString(-1, 3), baseFrame.ToString(-1, 3), (frame - baseFrame).ToString(-1, 3), simFrame.ToString(-1, 3), baseSimFrame.ToString(-1, 3), (simFrame - baseSimFrame).ToString(-1, 3), simSecond.ToString(-1, 1)) + string.Format(" base_sim_ms_per_second=%1 sim_cost_ms_per_second=%2 fps=%3 base_fps=%4 bodies=%5", baseSimSecond.ToString(-1, 1), (simSecond - baseSimSecond).ToString(-1, 1), (1000 / Math.Max(frame, 0.01)).ToString(-1, 0), (1000 / Math.Max(baseFrame, 0.01)).ToString(-1, 0), m_aBodies.Count()));
	}

	//------------------------------------------------------------------------------------------------
	//! What the trace the deck once made under every carried helicopter each physics step costs, timed
	//! over TRACE_ROUNDS rounds of the same trace under each: a helicopter held on its gear is no
	//! longer traced.
	protected void MeasureDeckTrace()
	{
		vector up = m_Boat.GetTransformAxis(1);
		int traces;
		int from = System.GetTickCount();
		for (int round = 0; round < TRACE_ROUNDS; round++)
		{
			foreach (IEntity body : m_aBodies)
			{
				if (!Vehicle.Cast(body) || body.FindComponent(VehicleWheeledSimulation))
					continue;

				TraceParam trace = new TraceParam();
				trace.Start = body.GetOrigin() + up * 0.5;
				trace.End = body.GetOrigin() - up * TRACE_METRES;
				trace.Flags = TraceFlags.ENTS;
				m_TracedBody = body;
				m_World.TraceMove(trace, ExcludeTracedBody);
				traces++;
			}
		}

		m_TracedBody = null;
		float milliseconds = System.GetTickCount() - from;
		float microseconds = milliseconds * 1000 / Math.Max(traces, 1);
		Log(string.Format("event=deck_bench_trace traces=%1 trace_us=%2 held_on_gear=%3 saved_us_per_step=%4", traces, microseconds.ToString(-1, 2), m_iHeldOnGear, (microseconds * m_iHeldOnGear).ToString(-1, 1)));
	}

	//------------------------------------------------------------------------------------------------
	//! Vehicles without wheels, the helicopters, the deck holds.
	protected int CountHeldOnGear()
	{
		int count;
		foreach (IEntity body : m_aBodies)
		{
			if (Vehicle.Cast(body) && !body.FindComponent(VehicleWheeledSimulation) && m_Deck.IsLocked(body))
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	protected bool ExcludeTracedBody(notnull IEntity entity)
	{
		return entity.GetRootParent() != m_TracedBody;
	}

	//------------------------------------------------------------------------------------------------
	protected static float Median(array<float> values)
	{
		if (!values || values.IsEmpty())
			return 0;

		array<float> sorted = {};
		sorted.Copy(values);
		sorted.Sort();
		return sorted[(sorted.Count() - 1) / 2];
	}

	//------------------------------------------------------------------------------------------------
	//! Every body into the ship's hierarchy where it stands, as the earlier hierarchy lock did.
	protected void Parent()
	{
		foreach (IEntity body : m_aBodies)
		{
			body.GetPhysics().SetActive(ActiveState.ALWAYS_ACTIVE);

			m_Boat.AddChild(body, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			if (body.GetParent() != m_Boat)
				Log(string.Format("event=deck_bench_parent_failed body=%1", body.GetName()));
		}

		HoldParented();
	}

	//------------------------------------------------------------------------------------------------
	//! The static run: every body into the ship's hierarchy where it stands, the ship at rest, as a
	//! native hierarchy would carry them; nothing touches a body after that. A client's copy the
	//! server's parenting has reached is left as it is.
	protected void ParentAtRest()
	{
		m_bParentedAtStart = true;
		int reached;
		int parented;
		foreach (IEntity body : m_aBodies)
		{
			if (body.GetParent() == m_Boat)
			{
				reached++;
				continue;
			}

			m_Boat.AddChild(body, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			if (body.GetParent() == m_Boat)
				parented++;
			else
				Log(string.Format("event=deck_bench_parent_failed machine=%1 body=%2", MachineName(), body));
		}

		Log(string.Format("event=deck_bench_static machine=%1 bodies=%2 parented=%3 already=%4 ship_speed=%5", MachineName(), m_aBodies.Count(), parented, reached, m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 3)));
	}

	//------------------------------------------------------------------------------------------------
	//! The parented mode: every body into the ship's hierarchy where it stands, at rest against the
	//! ship once, as the static run parents them before the ship moves; nothing touches a body after
	//! that.
	protected void ParentAll()
	{
		foreach (IEntity body : m_aBodies)
		{
			if (body.GetParent() != m_Boat)
				m_Boat.AddChild(body, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);

			if (body.GetParent() != m_Boat)
			{
				Log(string.Format("event=deck_bench_parent_failed machine=%1 body=%2", MachineName(), body));
				continue;
			}

			// Inside the hierarchy a body's velocity is its motion against the ship.
			body.GetPhysics().SetVelocity(vector.Zero);
			body.GetPhysics().SetAngularVelocity(vector.Zero);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A client's copies of the containers into the ship's hierarchy where they stand; its vehicles
	//! stay the remote proxies the server moves.
	protected void ParentCargo()
	{
		foreach (IEntity body : m_aBodies)
		{
			if (Vehicle.Cast(body) || body.GetParent() == m_Boat)
				continue;

			m_Boat.AddChild(body, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			if (body.GetParent() != m_Boat)
				Log(string.Format("event=deck_bench_parent_failed machine=%1 body=%2", MachineName(), body));
		}
	}

	//------------------------------------------------------------------------------------------------
	protected int CountContainers()
	{
		int count;
		foreach (IEntity body : m_aBodies)
		{
			if (!Vehicle.Cast(body))
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	//! A client's copies of the bodies on the deck: every vehicle and container standing on it, found
	//! in the ship's bounds.
	protected void FindDeckBodies()
	{
		m_bBodiesFound = true;
		vector mins, maxs;
		m_Boat.GetWorldBounds(mins, maxs);
		m_World.QueryEntitiesByAABB(mins, maxs, AddDeckBody);
		Log(string.Format("event=deck_bench_found machine=%1 bodies=%2", MachineName(), m_aBodies.Count()));
		// Vehicles and containers about the ship that are not on its deck here.
		vector reach = Vector(STRAY_METRES, STRAY_METRES, STRAY_METRES);
		m_World.QueryEntitiesByAABB(mins - reach, maxs + reach, LogStrayBody);
		if (m_bEmpty && !m_aBodies.IsEmpty())
			Fail(string.Format("deck_not_empty machine=%1 bodies=%2", MachineName(), m_aBodies.Count()));
		else if (!m_bEmpty && m_aBodies.IsEmpty())
			Fail("no_deck_bodies machine=" + MachineName());
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddDeckBody(IEntity entity)
	{
		if (entity == m_Boat || !entity.GetPhysics() || m_aBodies.Contains(entity))
			return true;

		if (entity.GetParent() && entity.GetParent() != m_Boat)
			return true;

		EntityPrefabData data = entity.GetPrefabData();
		bool container = data && data.GetPrefabName() == m_sContainer;
		if (!Vehicle.Cast(entity) && !container)
			return true;

		vector local = m_Boat.CoordToLocal(entity.GetOrigin());
		if (local[1] < DECK_SURFACE_Y - ON_DECK_METRES)
			return true;

		m_aBodies.Insert(entity);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected bool LogStrayBody(IEntity entity)
	{
		if (entity == m_Boat || m_aBodies.Contains(entity))
			return true;

		EntityPrefabData data = entity.GetPrefabData();
		bool container = data && data.GetPrefabName() == m_sContainer;
		if (!Vehicle.Cast(entity) && !container)
			return true;

		string prefab;
		if (data)
			prefab = data.GetPrefabName();

		Log(string.Format("event=deck_bench_stray machine=%1 body=%2 world=%3 local=%4 parent=%5 physics=%6", MachineName(), prefab, entity.GetOrigin(), m_Boat.CoordToLocal(entity.GetOrigin()), entity.GetParent(), entity.GetPhysics() != null));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the ship may run up: with a client, once its player has been in the world for
	//! CLIENT_SETUP_SECONDS.
	protected bool ClientReady(float t)
	{
		if (!m_bClientExpected)
			return true;

		if (m_fClientSeenAt >= 0)
			return t - m_fClientSeenAt >= CLIENT_SETUP_SECONDS;

		PlayerManager players = GetGame().GetPlayerManager();
		array<int> ids = {};
		players.GetPlayers(ids);
		foreach (int id : ids)
		{
			if (players.GetPlayerControlledEntity(id))
			{
				m_fClientSeenAt = t;
				Log(string.Format("event=deck_bench_client_in t=%1 player=%2", t.ToString(-1, 2), id));
				return false;
			}
		}

		if (t >= CLIENT_WAIT_SECONDS)
			Fail("client_missing");

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Inside the hierarchy a body's velocity is its motion against the ship: it is kept at rest.
	protected void HoldParented()
	{
		foreach (IEntity body : m_aBodies)
		{
			if (body.GetParent() != m_Boat)
				continue;

			body.GetPhysics().SetVelocity(vector.Zero);
			body.GetPhysics().SetAngularVelocity(vector.Zero);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Every body out of the hierarchy where it stands, moving with the deck under it.
	protected void Unparent()
	{
		if (!m_Boat)
			return;

		Physics ship = m_Boat.GetPhysics();
		foreach (IEntity body : m_aBodies)
		{
			if (body.GetParent() != m_Boat)
				continue;

			m_Boat.RemoveChild(body, true);
			Physics physics = body.GetPhysics();

			vector pose[4];
			physics.GetDirectWorldTransform(pose);
			physics.SetVelocity(ship.GetVelocityAt(pose[3]));
			physics.SetAngularVelocity(ship.GetAngularVelocity());
			physics.SetActive(ActiveState.ACTIVE);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected int CountHeld()
	{
		int count;
		foreach (IEntity body : m_aBodies)
		{
			if (m_Deck.IsLocked(body))
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	protected int CountCarried()
	{
		int count;
		foreach (IEntity body : m_aBodies)
		{
			if (m_Deck.IsCarrying(body))
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	//! Bodies below their full health or past their first damage phase: a measure of damaged bodies
	//! measures their wrecks.
	protected int CountDamaged()
	{
		int count;
		if (!m_aDestruction)
			return count;

		foreach (SCR_DestructionMultiPhaseComponent destruction : m_aDestruction)
		{
			if (destruction && (destruction.GetDamagePhase() != 0 || destruction.GetHealth() < destruction.GetMaxHealth()))
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	//! Bodies the physics has awake, not asleep.
	protected int CountAwake()
	{
		int count;
		foreach (IEntity body : m_aBodies)
		{
			if (body.GetPhysics() && body.GetPhysics().IsActive())
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	protected int CountParented()
	{
		int count;
		foreach (IEntity body : m_aBodies)
		{
			if (body.GetParent() == m_Boat)
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		s_Active = null;
		CBMC_DeckTiming.s_bOn = false;
		s_Tracker = null;
		if (m_sMode == "hierarchy" || m_sMode == "parented" || m_bStatic || m_bClientModes)
			Unparent();

		foreach (IEntity extra : m_aExtras)
		{
			if (extra)
				SCR_EntityHelper.DeleteEntityAndChildren(extra);
		}

		m_aExtras.Clear();

		CBM_FlightDeckComponent.SetCarryDisabled(false);
		CBM_FlightDeckComponent.SetLockDisabled(false);
		if (m_bStatic || m_bClientModes || m_aModes.Contains("parented"))
			CBM_FlightDeckComponent.SetDeckDisabled(false);

		super.End();
	}
}

//! The deck bench's timer of the flight deck's script on this machine, on while a deck-bench check
//! runs: each part's System.GetTickCount ticks, summed, and its runs. A tick is a millisecond, far
//! longer than one run of any part, but a run starts at any point within a tick, so a tick falls
//! within it as often as its length is of the tick: summed over thousands of runs, the ticks read
//! the parts' true time.
class CBMC_DeckTiming
{
	//! The parts at the systems' points (CBM_DeckCarryHook.c) and in the ship's step events: PLACE draws
	//! the ships and their held bodies at the start of each frame, SEND sends their poses and places
	//! after it; the parts from NESTED on run within the step's parts.
	static const int TAKE_SHIFTS = 0;
	static const int RESTORE = 1;
	static const int STEP_PROXY = 2;
	static const int PLACE = 3;
	static const int SIMULATE = 4;
	static const int POST_SIMULATE = 5;
	static const int SEND = 6;
	static const int NESTED = 7;
	static const int SEARCH = 7;
	static const int HOLD = 8;
	static const int CARRY = 9;
	static const int PARTS = 10;
	static const ref array<string> NAMES = {"take_shifts", "restore", "step_proxy", "place", "simulate", "post_simulate", "send", "search", "hold", "carry"};
	static bool s_bOn;
	protected static ref array<int> s_aTicks;
	protected static ref array<int> s_aRuns;

	//------------------------------------------------------------------------------------------------
	static void Reset()
	{
		s_aTicks = {};
		s_aRuns = {};
		for (int part = 0; part < PARTS; part++)
		{
			s_aTicks.Insert(0);
			s_aRuns.Insert(0);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A run of the part that began at the tick given.
	static void Add(int part, int from)
	{
		if (!s_aTicks)
			return;

		s_aTicks.Set(part, s_aTicks[part] + System.GetTickCount() - from);
		s_aRuns.Set(part, s_aRuns[part] + 1);
	}

	//------------------------------------------------------------------------------------------------
	static int GetMs(int part)
	{
		if (!s_aTicks)
			return 0;

		return s_aTicks[part];
	}

	//------------------------------------------------------------------------------------------------
	static int GetRuns(int part)
	{
		if (!s_aRuns)
			return 0;

		return s_aRuns[part];
	}
}

//! Times the deck's points in each physics step (CBM_DeckCarryHook.c).
modded class FuelConsumptionSystem
{
	//------------------------------------------------------------------------------------------------
	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		int part = -1;
		if (CBMC_DeckTiming.s_bOn)
		{
			if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
				part = CBMC_DeckTiming.TAKE_SHIFTS;
			else if (args.GetPoint() == WorldSystemPoint.PostSimulatePhysics)
				part = CBMC_DeckTiming.STEP_PROXY;
		}

		int from = System.GetTickCount();
		super.OnUpdatePoint(args);
		if (part >= 0)
			CBMC_DeckTiming.Add(part, from);
	}
}

//! Times the deck's point in each physics step and at the start and end of each frame
//! (CBM_DeckCarryHook.c).
modded class FireDamageSystem
{
	//------------------------------------------------------------------------------------------------
	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		int part = -1;
		if (CBMC_DeckTiming.s_bOn)
		{
			if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
				part = CBMC_DeckTiming.RESTORE;
			else if (args.GetPoint() == WorldSystemPoint.FrameStart)
				part = CBMC_DeckTiming.PLACE;
			else if (args.GetPoint() == WorldSystemPoint.PostFrame)
				part = CBMC_DeckTiming.SEND;
		}

		int from = System.GetTickCount();
		super.OnUpdatePoint(args);
		if (part >= 0)
			CBMC_DeckTiming.Add(part, from);

		if (args.GetPoint() == WorldSystemPoint.PostFrame)
			CBMC_DeckBenchCheck.TrackFrame();
	}
}

//! Times the deck's step events, where the ship is simulated, and the search, hold and carry within
//! every step.
modded class CBM_FlightDeckComponent
{
	//------------------------------------------------------------------------------------------------
	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		int from = System.GetTickCount();
		super.EOnSimulate(owner, timeSlice);
		if (CBMC_DeckTiming.s_bOn)
			CBMC_DeckTiming.Add(CBMC_DeckTiming.SIMULATE, from);
	}

	//------------------------------------------------------------------------------------------------
	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		int from = System.GetTickCount();
		super.EOnPostSimulate(owner, timeSlice);
		if (CBMC_DeckTiming.s_bOn)
			CBMC_DeckTiming.Add(CBMC_DeckTiming.POST_SIMULATE, from);
	}

	//------------------------------------------------------------------------------------------------
	override protected void SearchCandidates(IEntity owner)
	{
		int from = System.GetTickCount();
		super.SearchCandidates(owner);
		if (CBMC_DeckTiming.s_bOn)
			CBMC_DeckTiming.Add(CBMC_DeckTiming.SEARCH, from);
	}

	//------------------------------------------------------------------------------------------------
	override protected void HoldCargo(IEntity owner, Physics ship, float timeSlice)
	{
		int from = System.GetTickCount();
		super.HoldCargo(owner, ship, timeSlice);
		if (CBMC_DeckTiming.s_bOn)
			CBMC_DeckTiming.Add(CBMC_DeckTiming.HOLD, from);
	}

	//------------------------------------------------------------------------------------------------
	override protected void CarryVehicles(IEntity owner, Physics ship, float timeSlice)
	{
		int from = System.GetTickCount();
		super.CarryVehicles(owner, ship, timeSlice);
		if (CBMC_DeckTiming.s_bOn)
			CBMC_DeckTiming.Add(CBMC_DeckTiming.CARRY, from);
	}
}

//! Whether the ship is drawn on the exact poses the server sends, for the client's case line.
modded class CBM_ShipPlaybackComponent
{
	//------------------------------------------------------------------------------------------------
	bool IsExactOn()
	{
		return m_bExact;
	}
}
