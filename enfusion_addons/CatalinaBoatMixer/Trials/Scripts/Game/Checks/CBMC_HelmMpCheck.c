//! Catalina Boat Mixer - Helm multiplayer check
//! ===========================
//!
//! A connected captain takes the helm, starts the engine and sets Helm Hold throttle and rudder
//! through the real input actions. Each client reports its helm mode and held throttle and rudder,
//! which the server compares with its own. The captain reports, steps out of the seat and leaves the
//! game first, because local clients share one identity and the server drops a second connected one;
//! the server then opens a late-join window. The late client is the one that finds the check past
//! PHASE_LATE when it begins.
class CBMC_HelmMpCheck : CBMC_Check
{
	static const int PHASE_CAPTAIN = 1;
	static const int PHASE_SET = 2;
	static const int PHASE_LATE = 3;
	static const int PHASE_DONE = 4;
	//! Held positions the captain sets: 20% ahead and 25% starboard rudder.
	static const float THROTTLE = 0.2;
	static const float RUDDER = 0.25;
	static const int RELEASE_MS = 1000;
	static const int LATE_SETTLE_MS = 5000;
	static const float VALUE_TOLERANCE = 0.001;
	static const int TIMEOUT_MS = 300000;

	protected static CBMC_HelmMpCheck s_Server;
	//! The captain's held keys, applied by the helm's frame hook just before it reads its listeners.
	static bool s_bInject;
	static float s_fThrust;
	static float s_fSteering;

	protected CarControllerComponent m_Controller;
	protected int m_iPhase;
	protected float m_fPhaseAt;
	protected bool m_bPresentJudged;
	protected bool m_bLateJudged;
	protected bool m_bLateWindowOpen;

	protected bool m_bLate;
	protected int m_iStartedAt;
	protected bool m_bEntryRequested;
	protected bool m_bOwned;
	protected int m_iNextStartAt;
	protected int m_iSetStep;
	protected int m_iReleasedAt = -1;
	protected bool m_bReported;
	protected bool m_bExitRequested;

	override bool RunsOnThisClient() { return true; }
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient()) return 2;
		return super.GetCalmSeconds();
	}

	override protected void Begin()
	{
		m_Controller = CarControllerComponent.Cast(m_Boat.FindComponent(CarControllerComponent));
		if (!GetPilotSlot())
		{
			Fail("requires_pilot_seat");
			return;
		}
		m_iStartedAt = System.GetTickCount();
		if (Replication.IsClient())
		{
			m_bLate = m_Helm.CBMC_GetCheckPhase() >= PHASE_LATE;
			return;
		}
		s_Server = this;
		SetPhase(PHASE_CAPTAIN, 0);
		Log("event=ready check=helm-mp");
	}

	override protected void Update(float t, float timeSlice)
	{
		if (System.GetTickCount() - m_iStartedAt > TIMEOUT_MS)
		{
			Fail(string.Format("timeout phase=%1 late=%2", m_Helm.CBMC_GetCheckPhase(), m_bLate));
			return;
		}
		if (Replication.IsClient())
		{
			UpdateClient();
			return;
		}
		switch (m_iPhase)
		{
			case PHASE_CAPTAIN:
				BaseCompartmentSlot pilot = GetPilotSlot();
				IEntity occupant;
				if (pilot)
					occupant = pilot.GetOccupant();
				bool playerPilot = occupant && GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(occupant) > 0;
				if (playerPilot && m_Controller.IsEngineOn() && m_Helm.m_iCBMCClientPhase >= PHASE_CAPTAIN)
					SetPhase(PHASE_SET, t);
				break;
			case PHASE_SET:
				if (m_Helm.m_iCBMCClientPhase < PHASE_SET)
					break;
				SetPhase(PHASE_LATE, t);
				break;
			case PHASE_LATE:
				if (!m_bLateWindowOpen && m_bPresentJudged && GetGame().GetPlayerManager().GetPlayerCount() == 0)
				{
					m_bLateWindowOpen = true;
					Log("event=late_join_window check=helm-mp");
				}
				if (m_bPresentJudged && m_bLateJudged)
					SetPhase(PHASE_DONE, t);
				break;
			case PHASE_DONE:
				// Leave the clients time to see the last phase before the server's own done line.
				if (t - m_fPhaseAt >= 2)
					Finish();
				break;
		}
	}

	protected void SetPhase(int phase, float t)
	{
		m_iPhase = phase;
		m_fPhaseAt = t;
		m_Helm.CBMC_SetCheckPhase(phase);
	}

	//! Called by the report RPC on the server.
	static void Receive(bool late, bool hold, float throttle, float rudder)
	{
		if (s_Server && !s_Server.m_bFinished)
			s_Server.Judge(late, hold, throttle, rudder);
	}

	protected void Judge(bool late, bool hold, float throttle, float rudder)
	{
		string role = "present";
		if (late)
		{
			role = "late";
			m_bLateJudged = true;
		}
		else
		{
			m_bPresentJudged = true;
		}
		float heldThrottle = m_Helm.GetHeldThrottle();
		float heldRudder = m_Helm.GetHeldRudder();
		string values = string.Format("client_hold=%1 client_throttle=%2 client_rudder=%3 %4", hold, throttle, rudder, Describe());
		Case(role + "_sees_helm_hold", hold && m_Helm.IsHelmHoldEnabled(), values);
		Case(role + "_sees_held_throttle", heldThrottle >= THROTTLE && Math.AbsFloat(throttle - heldThrottle) <= VALUE_TOLERANCE, values);
		Case(role + "_sees_held_rudder", heldRudder >= RUDDER && Math.AbsFloat(rudder - heldRudder) <= VALUE_TOLERANCE, values);
	}

	protected void UpdateClient()
	{
		int phase = m_Helm.CBMC_GetCheckPhase();
		if (phase >= PHASE_DONE)
		{
			Finish();
			return;
		}
		if (m_bLate)
		{
			if (!m_bReported && System.GetTickCount() - m_iStartedAt >= LATE_SETTLE_MS)
				Report();
			return;
		}
		if (!m_bOwned)
		{
			Board();
			return;
		}
		if (phase == PHASE_SET && m_iSetStep < 3)
		{
			SetHeldControls();
			return;
		}
		if (phase >= PHASE_LATE && !m_bReported && System.GetTickCount() - m_iReleasedAt >= RELEASE_MS)
		{
			Report();
			return;
		}
		if (m_bReported)
			StepOutAndLeave();
	}

	//! The captain leaves the seat, which keeps the held positions, before leaving the game: a
	//! character removed from the pilot seat stops the engine, which clears them.
	protected void StepOutAndLeave()
	{
		ChimeraCharacter captain = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (captain && captain.IsInVehicle())
		{
			if (!m_bExitRequested)
			{
				SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(captain.GetCompartmentAccessComponent());
				m_bExitRequested = access && access.GetOutVehicle(EGetOutType.ANIMATED, -1, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			}
			return;
		}
		Finish();
		GetGame().GetCallqueue().CallLater(Leave, 2000);
	}

	protected void Leave()
	{
		GetGame().RequestClose();
	}

	//! The captain teleports into the pilot seat on its own machine, takes ownership and starts the
	//! engine there.
	protected void Board()
	{
		ChimeraCharacter captain = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		BaseCompartmentSlot pilot = GetPilotSlot();
		if (!captain || !pilot)
			return;
		if (!m_bEntryRequested)
		{
			m_bEntryRequested = true;
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(captain.GetCompartmentAccessComponent());
			int door = pilot.PickDoorIndexForPoint(captain.GetOrigin());
			bool accepted = access && access.GetInVehicle(m_Boat, pilot, true, door, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			Log(string.Format("event=entry check=helm-mp accepted=%1 door=%2", accepted, door));
			return;
		}
		RplComponent rpl = RplComponent.Cast(m_Boat.FindComponent(RplComponent));
		if (pilot.GetOccupant() != captain || !rpl || !rpl.IsOwnerProxy())
			return;
		if (!m_Controller.IsEngineOn())
		{
			if (System.GetTickCount() >= m_iNextStartAt)
			{
				m_iNextStartAt = System.GetTickCount() + 250;
				m_Controller.TryStartEngine();
			}
			return;
		}
		m_bOwned = true;
		ReportClientPhase(PHASE_CAPTAIN);
	}

	//! Releases the controls, holds W until the throttle reaches THROTTLE, then D until the rudder
	//! reaches RUDDER, and releases again. The helm itself turns the actions into held positions.
	protected void SetHeldControls()
	{
		float thrust;
		float steering;
		if (m_iSetStep == 0 && m_iReleasedAt < 0)
			m_iReleasedAt = System.GetTickCount();
		else if (m_iSetStep == 0 && System.GetTickCount() - m_iReleasedAt >= RELEASE_MS)
			m_iSetStep = 1;
		if (m_iSetStep == 1)
		{
			if (m_Helm.GetHeldThrottle() >= THROTTLE)
				m_iSetStep = 2;
			else
				thrust = 1;
		}
		if (m_iSetStep == 2)
		{
			// CarSteering is positive to port; starboard rudder is negative steering.
			if (m_Helm.GetHeldRudder() >= RUDDER)
			{
				m_iSetStep = 3;
				m_iReleasedAt = System.GetTickCount();
				ReportClientPhase(PHASE_SET);
			}
			else
			{
				steering = -1;
			}
		}
		s_bInject = true;
		s_fThrust = thrust;
		s_fSteering = steering;
	}

	protected void Report()
	{
		m_bReported = true;
		s_bInject = false;
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (player)
			player.CBMC_ReportHelmMp(m_bLate, m_Helm.IsHelmHoldEnabled(), m_Helm.GetHeldThrottle(), m_Helm.GetHeldRudder());
		Case("client_reported", player != null, Describe());
	}

	protected string Describe()
	{
		return string.Format("hold=%1 throttle=%2 rudder=%3 engine_on=%4", m_Helm.IsHelmHoldEnabled(), m_Helm.GetHeldThrottle(), m_Helm.GetHeldRudder(), m_Controller.IsEngineOn());
	}
}

modded class CBM_HelmComponent
{
	// Device input fires the driving listeners at the start of a frame, so an action set later
	// in the frame is overwritten before the helm reads it. The listeners run as soon as an action
	// is set, as the helm's own native feed shows, so the keys are set here.
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (CBMC_HelmMpCheck.s_bInject)
		{
			InputManager input = GetGame().GetInputManager();
			input.ActivateContext("CarContext");
			input.SetActionValue("CarThrust", CBMC_HelmMpCheck.s_fThrust);
			input.SetActionValue("CarBrake", 0);
			input.SetActionValue("CarSteering", CBMC_HelmMpCheck.s_fSteering);
		}
		super.EOnFrame(owner, timeSlice);
	}
}

modded class SCR_PlayerController
{
	void CBMC_ReportHelmMp(bool late, bool hold, float throttle, float rudder)
	{
		Rpc(CBMC_RpcReportHelmMp, late, hold, throttle, rudder);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBMC_RpcReportHelmMp(bool late, bool hold, float throttle, float rudder)
	{
		CBMC_HelmMpCheck.Receive(late, hold, throttle, rudder);
	}
}
