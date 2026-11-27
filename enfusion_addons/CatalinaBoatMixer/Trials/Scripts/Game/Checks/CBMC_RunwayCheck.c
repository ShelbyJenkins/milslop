//! Catalina Boat Mixer - Runway Check
//! ===========================
//!
//! Proves a boat on dry, flat ground cannot drive itself. The boat is set down on the runway the
//! config names, facing along it, and left to settle with its engine off; then the script helm
//! starts the engine and gives full ahead for the drive time, then full astern for as long. The
//! phantom wheels hang at the boat's origin, low enough to stand in the water while the boat
//! floats, where they report it for the boat's water effects. Their ground ray is cast for no
//! layer, so on the runway they touch nothing and cannot drive the boat as a car's wheels would.
//! The cases: engine_runs, the engine ran through both orders; wheels_wet, afloat before the boat
//! is set down every wheel reported water; wheels_clear, no wheel touched the runway; holds_ahead
//! and holds_astern, the boat moved no farther across the ground than the config's limit under
//! each order.
class CBMC_RunwayCheck : CBMC_Check
{
	static const float SETTLE_SECONDS = 3;
	//! How long the check keeps asking the engine to start, as a start can fail by chance.
	static const float START_SECONDS = 5;
	//! Height of the hull's lowest point above the terrain when it is set down, clear of a paved
	//! runway's road mesh, which lies a little above the terrain.
	static const float DROP_HEIGHT = 0.5;
	static const float SAMPLE_INTERVAL = 0.5;

	protected vector m_vStart;
	protected float m_fHeading;
	protected float m_fDriveSeconds;
	protected float m_fMaxMove;

	protected VehicleWheeledSimulation m_Simulation;
	protected vector m_vDirection;
	//! "settle", "start", "ahead", "astern"
	protected string m_sPhase = "settle";
	protected float m_fPhaseStart;
	protected float m_fNextSample;
	protected vector m_vPhaseOrigin;
	protected bool m_bStarted;
	protected bool m_bEngineOnAhead;
	protected bool m_bEngineOnAstern;
	protected float m_fMaxRpm;
	//! The wheels that reported water while the boat floated, before it was set down.
	protected int m_iWetWheels;
	protected int m_iSamples;
	protected int m_iMaxContacts;
	protected float m_fAheadMove;
	protected float m_fAheadAlong;

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		string text;
		if (!RequireArgument("cbmcRunwayStart", text))
			return false;

		vector start = ParseVector(text);
		m_vStart = Vector(start[0], 0, start[1]);
		if (!RequireArgument("cbmcRunwayHeading", text))
			return false;

		m_fHeading = text.ToFloat();
		if (!RequireArgument("cbmcRunwayDriveSeconds", text))
			return false;

		m_fDriveSeconds = text.ToFloat();
		if (!RequireArgument("cbmcRunwayMaxMove", text))
			return false;

		m_fMaxMove = text.ToFloat();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The boat is lifted out of the sea, so the sea need not fall flat first.
	override protected float GetCalmSeconds()
	{
		return FLOAT_WINDOW_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	//! Sets the boat down on the runway, level and facing along it, its lowest point DROP_HEIGHT up.
	override protected void Begin()
	{
		m_Simulation = VehicleWheeledSimulation.Cast(m_Boat.FindComponent(VehicleWheeledSimulation));
		Physics physics = m_Boat.GetPhysics();
		if (!m_Simulation || !physics)
		{
			Fail("no_simulation");
			return;
		}

		for (int wheel = 0; wheel < m_Simulation.WheelCount(); wheel++)
		{
			if (m_Simulation.WheelGetContactLiquidState(wheel) != EWheelContactLiquidState.NO_CONTACT)
				m_iWetWheels++;
		}

		Log(string.Format("event=runway_afloat wheels=%1 wet=%2", m_Simulation.WheelCount(), m_iWetWheels));
		vector rotation[3];
		Math3D.AnglesToMatrix(Vector(m_fHeading, 0, 0), rotation);
		m_vDirection = rotation[2];

		vector mins, maxs;
		m_Boat.GetBounds(mins, maxs);
		float ground = m_World.GetSurfaceY(m_vStart[0], m_vStart[2]);
		vector target[4];
		target[0] = rotation[0];
		target[1] = rotation[1];
		target[2] = rotation[2];
		target[3] = Vector(m_vStart[0], ground - mins[1] + DROP_HEIGHT, m_vStart[2]);

		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		m_Boat.SetTransform(target);
		physics.SetActive(ActiveState.ACTIVE);
		Log(string.Format("event=runway_placed start=%1 heading=%2 ground=%3 origin=%4 wheels=%5 drive=%6 max_move=%7", m_vStart, m_fHeading, ground, target[3], m_Simulation.WheelCount(), m_fDriveSeconds, m_fMaxMove));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (m_sPhase == "settle")
		{
			if (t < SETTLE_SECONDS)
				return;

			m_sPhase = "start";
			m_fPhaseStart = t;
		}

		if (m_sPhase == "start")
		{
			if (!m_bStarted)
				m_bStarted = m_Helm.StartEngine();

			if (!m_bStarted)
			{
				if (t - m_fPhaseStart >= START_SECONDS)
				{
					Case("engine_runs", false, "started=0");
					Finish();
				}

				return;
			}

			BeginPhase("ahead", t, 1);
			return;
		}

		if (t >= m_fNextSample)
		{
			m_fNextSample = t + SAMPLE_INTERVAL;
			Sample(t);
		}

		if (t - m_fPhaseStart < m_fDriveSeconds)
			return;

		float along;
		float move = Moved(along);
		if (m_sPhase == "ahead")
		{
			m_bEngineOnAhead = m_Simulation.EngineIsOn();
			m_fAheadMove = move;
			m_fAheadAlong = along;
			BeginPhase("astern", t, -1);
			return;
		}

		m_bEngineOnAstern = m_Simulation.EngineIsOn();
		Case("engine_runs", m_bEngineOnAhead && m_bEngineOnAstern, string.Format("ahead=%1 astern=%2 max_rpm=%3 idle_rpm=%4", m_bEngineOnAhead, m_bEngineOnAstern, m_fMaxRpm.ToString(-1, 0), m_Simulation.EngineGetRPMIdle().ToString(-1, 0)));
		Case("wheels_wet", m_iWetWheels > 0 && m_iWetWheels == m_Simulation.WheelCount(), string.Format("wet=%1 wheels=%2", m_iWetWheels, m_Simulation.WheelCount()));
		Case("wheels_clear", m_iSamples > 0 && m_iMaxContacts == 0, string.Format("max_contacts=%1 wheels=%2 samples=%3", m_iMaxContacts, m_Simulation.WheelCount(), m_iSamples));
		Case("holds_ahead", m_fAheadMove <= m_fMaxMove, string.Format("moved=%1 along=%2 limit=%3", m_fAheadMove.ToString(-1, 2), m_fAheadAlong.ToString(-1, 2), m_fMaxMove));
		Case("holds_astern", move <= m_fMaxMove, string.Format("moved=%1 along=%2 limit=%3", move.ToString(-1, 2), along.ToString(-1, 2), m_fMaxMove));
		Finish();
	}

	//------------------------------------------------------------------------------------------------
	//! Gives the helm its order for the phase and marks where the boat stands as the phase starts.
	protected void BeginPhase(string phase, float t, float throttle)
	{
		m_sPhase = phase;
		m_fPhaseStart = t;
		m_fNextSample = t;
		m_vPhaseOrigin = m_Boat.GetOrigin();
		m_Helm.SetThrottle(throttle);
		Log(string.Format("event=runway_phase phase=%1 t=%2 throttle=%3 origin=%4", phase, t.ToString(-1, 1), throttle, m_vPhaseOrigin));
	}

	//------------------------------------------------------------------------------------------------
	//! How far the boat has moved across the ground since the phase began, and how much of that was
	//! along the runway's heading.
	protected float Moved(out float along)
	{
		vector offset = m_Boat.GetOrigin() - m_vPhaseOrigin;
		offset[1] = 0;
		along = vector.Dot(offset, m_vDirection);
		return offset.Length();
	}

	//------------------------------------------------------------------------------------------------
	protected void Sample(float t)
	{
		int contacts;
		for (int w = 0; w < m_Simulation.WheelCount(); w++)
		{
			if (m_Simulation.WheelHasContact(w))
				contacts++;
		}

		m_iMaxContacts = Math.Max(m_iMaxContacts, contacts);
		m_iSamples++;
		float rpm = m_Simulation.EngineGetRPM();
		m_fMaxRpm = Math.Max(m_fMaxRpm, rpm);
		float along;
		float move = Moved(along);
		float speed = m_Boat.GetPhysics().GetVelocity().Length();
		Log(string.Format("event=runway_s phase=%1 t=%2 moved=%3 along=%4 speed=%5 rpm=%6 gear=%7 sim_throttle=%8 wheel_contacts=%9", m_sPhase, t.ToString(-1, 1), move.ToString(-1, 2), along.ToString(-1, 2), speed.ToString(-1, 2), rpm.ToString(-1, 0), m_Simulation.GetGear(), m_Simulation.GetThrottle().ToString(-1, 2), contacts));
	}
}
