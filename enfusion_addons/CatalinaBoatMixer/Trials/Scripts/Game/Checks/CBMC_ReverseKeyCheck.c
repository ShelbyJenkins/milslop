//! Catalina Boat Mixer - Reverse Key Check
//! ===========================
//!
//! Proves the reverse key held under way revs the engine and pushes the boat astern. It runs in a
//! local game, where the check's captain is the player's own character, so the orders reach the
//! boat through the vehicle controller as a player's do. The captain takes the helm, holds the
//! throttle action until the engine turns its peak-power revs, the boat is given headway, and the
//! captain lets the throttle go and holds the brake action, which is the reverse key.
//! The vehicle controller keeps the gear ahead and reads the key as its brake until the boat has
//! all but stopped. The cases: seated, the captain sat at the helm with the engine running;
//! key_is_brake, with headway the key reached the simulation as its brake in a forward gear;
//! push_astern, from half a second past the propeller's spin-down time after the key went down the
//! push stayed full astern for as long as the key was the brake; revs_follow, over the same time
//! the engine never turned slower than halfway from its idle to its peak-power revs. Releasing
//! the key must clear throttle, brake and propeller order.
class CBMC_ReverseKeyCheck : CBMC_Check
{
	static const float SEAT_SECONDS = 4;
	static const float AHEAD_SECONDS = 12;
	static const float KEY_SECONDS = 15;
	static const float HEADWAY = 6;
	static const float SAMPLE_INTERVAL = 0.25;
	//! Time past the propeller's spin-down for the push astern to begin.
	static const float SETTLE_SECONDS = 0.5;
	//! How far from idle to peak-power revs the engine must stay under the key.
	static const float LEAST_REVS_SHARE = 0.5;

	protected VehicleWheeledSimulation m_Simulation;
	protected IEntity m_Captain;
	//! "seat", "ahead", "key", "release"
	protected string m_sPhase = "seat";
	protected float m_fPhaseStart;
	protected float m_fNextSample;
	protected bool m_bKeyWasBrake;
	//! The lowest revs and the weakest push astern while the key was the brake, from the
	//! propeller's spin-down time after the key went down.
	protected float m_fMinBrakedRpm = float.MAX;
	protected float m_fMaxBrakedShare = -1;
	protected float m_fMinKeyShare;

	//------------------------------------------------------------------------------------------------
	override protected float GetCalmSeconds()
	{
		return FLOAT_WINDOW_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		m_Helm.BeginOriginalThrottle();
		m_Simulation = VehicleWheeledSimulation.Cast(m_Boat.FindComponent(VehicleWheeledSimulation));
		PlayerController player = GetGame().GetPlayerController();
		if (!m_Simulation || !player || System.IsConsoleApp())
		{
			Fail("needs_local_game");
			return;
		}
	}

	protected void SeatCaptain(float t)
	{
		PlayerController player = GetGame().GetPlayerController();
		// Let the world's initial spawn finish before assigning the fixture's local pilot.
		if (!player.GetControlledEntity()) return;
		m_Captain = SpawnCharacter(m_vHelmDoorEntry);
		if (!m_Captain)
			return;

		if (!player.SetControlledEntity(m_Captain))
		{
			Fail("captain_not_possessed");
			return;
		}

		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Captain.FindComponent(SCR_CompartmentAccessComponent));
		Log(string.Format("event=reverse_key_captain requested=%1", access && access.MoveInVehicle(m_Boat, ECompartmentType.PILOT)));
		m_fPhaseStart = t;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		InputManager input = GetGame().GetInputManager();
		float sincePhase = t - m_fPhaseStart;
		if (m_sPhase == "seat")
		{
			if (!m_Captain)
			{
				SeatCaptain(t);
				return;
			}
			if (sincePhase < SEAT_SECONDS)
				return;

			BeginPhase("ahead", t);
			return;
		}

		if (GetGame().GetPlayerController().GetControlledEntity() != m_Captain)
		{
			Fail("captain_not_controlled");
			return;
		}

		if (m_sPhase == "release")
		{
			input.SetActionValue("CarThrust", 0);
			input.SetActionValue("CarBrake", 0);
			if (sincePhase < m_Helm.GetPropellerSpinDownSeconds() + SETTLE_SECONDS) return;
			Case("released", m_Simulation.GetThrottle() <= CBM_HelmComponent.NATIVE_ORDER_THRESHOLD && m_Simulation.GetBrake() <= CBM_HelmComponent.NATIVE_ORDER_THRESHOLD && Math.AbsFloat(m_Helm.GetPushShare()) < 0.01, string.Format("throttle=%1 brake=%2 push=%3", m_Simulation.GetThrottle(), m_Simulation.GetBrake(), m_Helm.GetPushShare()));
			Finish();
			return;
		}

		if (m_sPhase == "ahead")
		{
			input.SetActionValue("CarThrust", 1);
			input.SetActionValue("CarBrake", 0);
			Sample(t, sincePhase);
			if (sincePhase < AHEAD_SECONDS)
				return;

			CBMC_CharacterState seated = CBMC_CharacterState.Read(m_Captain, m_Boat);
			Case("seated", seated.m_bSeated && m_Simulation.EngineIsOn(), string.Format("engine=%1 rpm=%2 %3", m_Simulation.EngineIsOn(), m_Simulation.EngineGetRPM().ToString(-1, 0), seated.Describe()));
			Physics physics = m_Boat.GetPhysics();
			vector transform[4];
			m_Boat.GetTransform(transform);
			if (vector.Dot(physics.GetVelocity(), transform[2]) < HEADWAY)
				physics.SetVelocity(transform[2] * HEADWAY);

			BeginPhase("key", t);
			return;
		}

		input.SetActionValue("CarThrust", 0);
		input.SetActionValue("CarBrake", 1);
		Sample(t, sincePhase);
		int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		if (m_Simulation.GetBrake() > CBM_HelmComponent.NATIVE_ORDER_THRESHOLD && m_Simulation.GetGear() > neutral)
		{
			m_bKeyWasBrake = true;
			if (sincePhase >= m_Helm.GetPropellerSpinDownSeconds() + SETTLE_SECONDS)
			{
				m_fMinBrakedRpm = Math.Min(m_fMinBrakedRpm, m_Simulation.EngineGetRPM());
				m_fMaxBrakedShare = Math.Max(m_fMaxBrakedShare, m_Helm.GetPushShare());
			}
		}

		m_fMinKeyShare = Math.Min(m_fMinKeyShare, m_Helm.GetPushShare());
		if (sincePhase < KEY_SECONDS)
			return;

		float peak = m_Simulation.EngineGetRPMPeakPower();
		Case("key_is_brake", m_bKeyWasBrake, string.Format("gear=%1 neutral=%2 brake=%3", m_Simulation.GetGear(), neutral, m_Simulation.GetBrake().ToString(-1, 2)));
		bool sampled = m_fMinBrakedRpm != float.MAX;
		Case("push_astern", sampled && m_fMaxBrakedShare <= -0.99, string.Format("braked_share_max=%1 key_share_min=%2", m_fMaxBrakedShare.ToString(-1, 2), m_fMinKeyShare.ToString(-1, 2)));
		float idle = m_Simulation.EngineGetRPMIdle();
		float least = idle + (peak - idle) * LEAST_REVS_SHARE;
		Case("revs_follow", sampled && m_fMinBrakedRpm >= least, string.Format("braked_rpm_min=%1 least_rpm=%2 idle_rpm=%3 peak_power_rpm=%4", m_fMinBrakedRpm.ToString(-1, 0), least.ToString(-1, 0), idle.ToString(-1, 0), peak.ToString(-1, 0)));
		input.SetActionValue("CarBrake", 0);
		BeginPhase("release", t);
	}

	//------------------------------------------------------------------------------------------------
	protected void BeginPhase(string phase, float t)
	{
		m_sPhase = phase;
		m_fPhaseStart = t;
		m_fNextSample = t;
		Log(string.Format("event=reverse_key_phase phase=%1 t=%2", phase, t.ToString(-1, 1)));
	}

	//------------------------------------------------------------------------------------------------
	protected void Sample(float t, float sincePhase)
	{
		if (t < m_fNextSample)
			return;

		m_fNextSample = t + SAMPLE_INTERVAL;
		vector transform[4];
		m_Boat.GetTransform(transform);
		float surge = vector.Dot(m_Boat.GetPhysics().GetVelocity(), transform[2]);
		Log(string.Format("event=reverse_key_s phase=%1 t=%2 surge=%3 rpm=%4 gear=%5 sim_throttle=%6 brake=%7 push=%8 engine=%9", m_sPhase, sincePhase.ToString(-1, 2), surge.ToString(-1, 2), m_Simulation.EngineGetRPM().ToString(-1, 0), m_Simulation.GetGear(), m_Simulation.GetThrottle().ToString(-1, 2), m_Simulation.GetBrake().ToString(-1, 2), m_Helm.GetPushShare().ToString(-1, 2), m_Simulation.EngineIsOn()));
	}
}
