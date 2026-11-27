//! Each case drives input actions and declares observable positions, without writing helm state.
class CBM_HelmInputCase
{
	string Name;
	float Seconds;
	float Ahead, Astern, Steering;
	bool Fast, Precise, Space;
	bool Hold = true;
	bool Engine = true;
	bool Seated = true;
	float Throttle, Rudder;
	bool Relative;
	bool Capture;
	string Operation;
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer/Testing", description: "Local in-engine helm integration test. Injects W/S, A/D, Shift, Ctrl and Space actions; checks held orders and real vehicle simulation. Requires default helm rates. Watch CBM_HELM_INTEGRATION in the script log.")]
class CBM_ThrottleRegressionComponentClass : ScriptComponentClass {}

class CBM_ThrottleRegressionComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Run once in a local game with the Trials addon. Use default helm rates and no other vehicle sequence. Spawn a player, then leave the controls alone. The test ends with the engine stopped.")]
	protected bool m_bEnabled;
	[Attribute("1", UIWidgets.CheckBox, "Move the local player's character into this boat and start its engine for the test. Off waits for the player to enter and start at neutral.")]
	protected bool m_bAutoSeat;

	protected CBM_HelmComponent m_Helm;
	protected CarControllerComponent m_Controller;
	protected VehicleWheeledSimulation m_Simulation;
	protected IEntity m_Captain;
	protected ref array<ref CBM_HelmInputCase> m_aCases = {};
	protected bool m_bRunning, m_bFinished, m_bCaseStarted;
	protected bool m_bEngineRequested;
	protected int m_iCase, m_iFrames, m_iSimulationSamples;
	protected float m_fSetupSeconds, m_fElapsed, m_fWallSeconds;
	protected float m_fStartThrottle, m_fStartRudder;
	protected bool m_bOriginallyLocked;
	protected bool m_bOriginalHandBrake;

	protected CBM_HelmInputCase Add(string name, float seconds, float ahead, float astern, float steering, float throttle, float rudder)
	{
		CBM_HelmInputCase test = new CBM_HelmInputCase();
		test.Name = name;
		test.Seconds = seconds;
		test.Ahead = ahead;
		test.Astern = astern;
		test.Steering = steering;
		test.Throttle = throttle;
		test.Rudder = rudder;
		m_aCases.Insert(test);
		return test;
	}

	protected void BuildCases()
	{
		CBM_HelmInputCase test;
		Add("neutral", 0.5, 0, 0, 0, 0, 0);
		test = Add("normal_rates_both_axes", 1, 1, 0, -1, 0.2, 0.5); test.Relative = true;
		test = Add("release_holds_both_axes", 0.5, 0, 0, 0, 0, 0); test.Relative = true;
		test = Add("shift_rates", 0.25, 1, 0, 1, 0.15, -0.25); test.Relative = true; test.Fast = true;
		test = Add("ctrl_over_shift_rates", 0.5, 1, 0, -1, 0.01, 0.025); test.Relative = true; test.Fast = true; test.Precise = true;
		test = Add("opposing_keys_cancel", 0.5, 1, 1, 0, 0, 0); test.Relative = true;
		test = Add("ahead_starboard_limits", 3, 1, 0, -1, 1, 1); test.Fast = true;
		test = Add("limits_remain_clamped", 0.5, 1, 0, -1, 1, 1); test.Fast = true;
		test = Add("stop_at_neutral_and_centre", 2, 0, 1, 1, 0, 0); test.Fast = true;
		Add("held_keys_cannot_cross_zero", 0.5, 0, 1, 1, 0, 0);
		Add("release_at_zero", 0.25, 0, 0, 0, 0, 0);
		test = Add("new_press_crosses_zero", 0.5, 0, 1, 1, -0.1, -0.25); test.Relative = true;
		test = Add("astern_port_limits", 3, 0, 1, 1, -1, -1); test.Fast = true;
		test = Add("stop_at_zero_from_negative", 2, 1, 0, -1, 0, 0); test.Fast = true;
		Add("held_positive_cannot_cross_zero", 0.5, 1, 0, -1, 0, 0);
		Add("release_positive", 0.25, 0, 0, 0, 0, 0);
		test = Add("positive_press_after_release", 0.5, 1, 0, -1, 0.1, 0.25); test.Relative = true;
		test = Add("locked_controls_ignore_keys_and_space", 0.5, 1, 0, -1, 0, 0); test.Relative = true; test.Space = true; test.Operation = "lock";
		test = Add("unlock_requires_release", 0.5, 1, 0, -1, 0, 0); test.Relative = true; test.Space = true; test.Operation = "unlock";
		test = Add("release_after_unlock", 0.25, 0, 0, 0, 0, 0); test.Relative = true;
		test = Add("rejected_direct_restores_held_orders", 0.5, 1, 0, -1, 0, 0); test.Relative = true; test.Space = true; test.Operation = "lock_on_request";
		test = Add("rejected_direct_unlock_requires_release", 0.25, 1, 0, -1, 0, 0); test.Relative = true; test.Space = true; test.Operation = "unlock";
		test = Add("release_after_rejected_direct", 0.25, 0, 0, 0, 0, 0); test.Relative = true;
		test = Add("adjust_after_rejected_direct", 0.25, 1, 0, -1, 0.05, 0.125); test.Relative = true;
		test = Add("hold_to_direct_released", 0.5, 0, 0, 0, 0, 0); test.Space = true; test.Hold = false;
		test = Add("holding_space_toggles_once", 0.5, 0, 0, 0, 0, 0); test.Space = true; test.Hold = false;
		test = Add("release_space_direct", 0.25, 0, 0, 0, 0, 0); test.Hold = false;
		test = Add("rejected_hold_restores_direct", 0.5, 0, 0, 0, 0, 0); test.Hold = false; test.Space = true; test.Operation = "lock_on_request";
		test = Add("rejected_hold_unlock_keeps_direct", 0.25, 0, 0, 0, 0, 0); test.Hold = false; test.Space = true; test.Operation = "unlock";
		test = Add("release_after_rejected_hold", 0.25, 0, 0, 0, 0, 0); test.Hold = false;
		test = Add("tap_to_hold", 0.15, 0, 0, 0, 0, 0); test.Space = true;
		test = Add("old_correction_cannot_undo_new_switch", 0.25, 0, 0, 0, 0, 0); test.Space = true; test.Operation = "replay_correction";
		Add("release_between_taps", 0.15, 0, 0, 0, 0, 0);
		test = Add("tap_back_to_direct", 0.15, 0, 0, 0, 0, 0); test.Space = true; test.Hold = false;
		test = Add("direct_ahead_starboard", 2, 1, 0, -1, 0, 0); test.Hold = false;
		test = Add("direct_release_returns_to_zero", 1, 0, 0, 0, 0, 0); test.Hold = false;
		test = Add("direct_ahead_before_capture", 1, 1, 0, -1, 0, 0); test.Hold = false;
		test = Add("capture_ahead_with_keys_held", 0.5, 1, 0, -1, 0, 0); test.Space = true; test.Capture = true;
		test = Add("captured_orders_survive_release", 0.5, 0, 0, 0, 0, 0); test.Relative = true;
		test = Add("direct_reverse_port_takeover", 2, 0, 1, 1, 0, 0); test.Space = true; test.Hold = false;
		test = Add("release_toggle_keep_reverse", 0.25, 0, 1, 1, 0, 0); test.Hold = false;
		test = Add("capture_reverse_with_keys_held", 0.5, 0, 1, 1, 0, 0); test.Space = true; test.Capture = true;
		test = Add("reverse_capture_survives_release", 0.5, 0, 0, 0, 0, 0); test.Relative = true;
		test = Add("shutdown_resets_both", 0.5, 0, 0, 0, 0, 0); test.Engine = false; test.Operation = "stop";
		test = Add("switch_to_direct_engine_off", 0.25, 0, 0, 0, 0, 0); test.Engine = false; test.Space = true; test.Hold = false;
		test = Add("release_space_engine_off", 0.25, 0, 0, 0, 0, 0); test.Engine = false; test.Hold = false;
		test = Add("switch_to_hold_engine_off", 0.25, 0, 0, 0, 0, 0); test.Engine = false; test.Space = true;
		test = Add("restart_at_neutral", 0.5, 0, 0, 0, 0, 0); test.Operation = "start";
		test = Add("orders_before_exit", 1, 1, 0, -1, 0.2, 0.5); test.Relative = true;
		test = Add("release_before_exit", 0.25, 0, 0, 0, 0, 0); test.Relative = true;
		test = Add("exit_retains_orders", 1, 0, 0, 0, 0, 0); test.Relative = true; test.Seated = false; test.Operation = "exit";
		test = Add("unseated_inputs_cannot_change_boat", 0.5, 1, 0, -1, 0, 0); test.Relative = true; test.Seated = false; test.Space = true;
		test = Add("reentry_held_keys_require_release", 0.5, 1, 0, -1, 0, 0); test.Relative = true; test.Space = true; test.Operation = "enter";
		test = Add("release_after_reentry", 0.25, 0, 0, 0, 0, 0); test.Relative = true;
		test = Add("adjust_after_reentry", 0.5, 1, 0, -1, 0.1, 0.25); test.Relative = true;
		test = Add("exit_for_script", 1, 0, 0, 0, 0, 0); test.Relative = true; test.Seated = false; test.Operation = "exit";
		test = Add("script_takes_empty_helm", 0.5, 0, 0, 0, 0, 0); test.Relative = true; test.Seated = false; test.Operation = "script";
		test = Add("script_release_clears_orders", 0.5, 0, 0, 0, 0, 0); test.Seated = false; test.Operation = "release_script";
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!m_bEnabled || SCR_Global.IsEditMode()) return;
		m_Helm = CBM_HelmComponent.Find(owner);
		m_Controller = CarControllerComponent.Cast(owner.FindComponent(CarControllerComponent));
		if (m_Controller) m_Simulation = m_Controller.GetSimulation();
		BuildCases();
		owner.SetFlags(EntityFlags.ACTIVE, true);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	//! Independent watchdog also catches a missing production frame hook.
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || m_bFinished) return;
		m_fWallSeconds += timeSlice;
		if (m_fWallSeconds > 180) Finish(false, "watchdog_timeout");
	}

	void BeforeHelm(float timeSlice)
	{
		if (!m_bEnabled || m_bFinished) return;
		if (!m_bRunning)
		{
			m_fSetupSeconds += timeSlice;
			if (!m_Helm || !m_Controller || Replication.IsClient() || System.IsConsoleApp())
			{
				Finish(false, string.Format("requires_local_host_and_vehicle_simulation helm=%1 controller=%2 client=%3 console=%4", m_Helm != null, m_Controller != null, Replication.IsClient(), System.IsConsoleApp()));
				return;
			}
			m_Simulation = m_Controller.GetSimulation();
			if (!m_Simulation)
			{
				if (m_fSetupSeconds > 10) Finish(false, "setup_timeout_vehicle_simulation");
				return;
			}
			PlayerController player = GetGame().GetPlayerController();
			if (player) m_Captain = player.GetControlledEntity();
			if (m_bAutoSeat && m_Captain && !m_Helm.IsThrottlePilot(m_Captain))
			{
				SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Captain.FindComponent(SCR_CompartmentAccessComponent));
				if (access && !access.IsGettingIn()) access.MoveInVehicle(GetOwner(), ECompartmentType.PILOT);
			}
			if (!m_Captain || !m_Helm.IsThrottlePilot(m_Captain) || !m_Simulation.IsValid())
			{
				if (m_fSetupSeconds > 60) Finish(false, "setup_timeout_spawn_local_player");
				return;
			}
			if (m_bAutoSeat && !m_bEngineRequested)
			{
				m_bEngineRequested = true;
				m_Controller.ForceStartEngine();
			}
			if (!m_Controller.IsEngineOn())
			{
				if (m_fSetupSeconds > 60) Finish(false, "setup_timeout_start_engine");
				return;
			}
			if (!m_Helm.IsHelmHoldEnabled() || m_Helm.GetHeldThrottle() != 0 || m_Helm.GetHeldRudder() != 0 || m_Controller.ArePilotControlsLocked())
			{
				Finish(false, "setup_requires_helm_hold_neutral_centred_unlocked");
				return;
			}
			m_bOriginallyLocked = m_Controller.ArePilotControlsLocked();
			m_bOriginalHandBrake = m_Controller.GetPersistentHandBrake();
			m_bRunning = true;
		}
		if (m_bCaseStarted && m_fElapsed >= m_aCases[m_iCase].Seconds && m_iSimulationSamples >= 2)
		{
			if (!CheckCase()) return;
			m_iCase++;
			m_bCaseStarted = false;
			if (m_iCase == m_aCases.Count())
			{
				Finish(true, "input_actions_and_vehicle_simulation");
				return;
			}
		}
		if (!m_bCaseStarted) BeginCase();
		if (!m_bFinished) ApplyInputs();
	}

	protected void BeginCase()
	{
		CBM_HelmInputCase test = m_aCases[m_iCase];
		m_bCaseStarted = true;
		m_fElapsed = 0;
		m_iFrames = 0;
		m_iSimulationSamples = 0;
		m_fStartThrottle = m_Helm.GetHeldThrottle();
		m_fStartRudder = m_Helm.GetHeldRudder();
		if (test.Capture)
		{
			m_fStartThrottle = SignedNativeThrottle();
			m_fStartRudder = m_Simulation.GetSteering();
		}
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Captain.FindComponent(SCR_CompartmentAccessComponent));
		switch (test.Operation)
		{
			case "lock_on_request": m_Helm.TestLockNextHeldRequest(); break;
			case "replay_correction": m_Helm.TestReplayHeldCorrection(); break;
			case "lock": m_Controller.LockPilotControls(true); break;
			case "unlock": m_Controller.LockPilotControls(false); break;
			case "stop": m_Controller.StopEngine(false); break;
			case "start": m_Controller.ForceStartEngine(); break;
			case "exit":
				if (!access || !access.GetOutVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.LEAVE_OPEN, false)) Finish(false, "seat_exit_rejected");
				break;
			case "enter":
				if (!access || !access.MoveInVehicle(GetOwner(), ECompartmentType.PILOT)) Finish(false, "seat_entry_rejected");
				break;
			case "script": m_Helm.SetThrottle(0.25); m_Helm.SetRudder(-0.3); break;
			case "release_script": m_Helm.ReleaseHelm(); break;
		}
	}

	void AfterHelm(float timeSlice)
	{
		if (!m_bRunning || m_bFinished || !m_bCaseStarted) return;
		m_fElapsed += timeSlice;
		m_iFrames++;
		CBM_HelmInputCase test = m_aCases[m_iCase];
		if (m_Helm.IsHelmHoldEnabled() != test.Hold)
			Finish(false, "unexpected_mode name=" + test.Name);
		else if (test.Capture || (test.Relative && test.Throttle == 0 && test.Rudder == 0))
		{
			// Check every frame so a transient change cannot disappear before the case ends.
			if (Math.AbsFloat(m_Helm.GetHeldThrottle() - m_fStartThrottle) > 0.002 || Math.AbsFloat(m_Helm.GetHeldRudder() - m_fStartRudder) > 0.002)
				Finish(false, "held_position_changed name=" + test.Name);
		}
	}

	protected float SignedNativeThrottle()
	{
		if (!m_Controller.IsEngineOn()) return 0;
		if (m_Simulation.GetBrake() > 0.04) return -m_Simulation.GetBrake();
		float throttle = m_Simulation.GetThrottle();
		int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		if (m_Simulation.GetGear() < neutral) throttle = -throttle;
		return throttle;
	}

	protected bool CheckCase()
	{
		CBM_HelmInputCase test = m_aCases[m_iCase];
		float throttle = test.Throttle;
		float rudder = test.Rudder;
		if (test.Relative)
		{
			// Use time actually fed to the production frame, not component callback ordering.
			throttle = m_fStartThrottle + test.Throttle * m_fElapsed / test.Seconds;
			rudder = m_fStartRudder + test.Rudder * m_fElapsed / test.Seconds;
		}
		if (test.Capture)
		{
			throttle = m_fStartThrottle;
			rudder = m_fStartRudder;
		}
		bool pass = m_iFrames > 0 && m_iSimulationSamples >= 2;
		pass = pass && m_Helm.TestHeldControlsMatchAuthority();
		if (test.Operation == "lock_on_request") pass = pass && m_Helm.TestPredictedSwitchWasRejected();
		pass = pass && m_Helm.IsThrottlePilot(m_Captain) == test.Seated && m_Controller.IsEngineOn() == test.Engine;
		pass = pass && Math.AbsFloat(m_Helm.GetHeldThrottle() - throttle) <= 0.002 && Math.AbsFloat(m_Helm.GetHeldRudder() - rudder) <= 0.002;
		if (!test.Hold && test.Engine)
		{
			float nativeThrottle = SignedNativeThrottle();
			float nativeRudder = m_Simulation.GetSteering();
			if (test.Ahead > 0) pass = pass && nativeThrottle > 0.04;
			else if (test.Astern > 0) pass = pass && nativeThrottle < -0.04;
			else pass = pass && Math.AbsFloat(nativeThrottle) < 0.01;
			if (test.Steering == 0) pass = pass && Math.AbsFloat(nativeRudder) < 0.01;
			else pass = pass && nativeRudder * test.Steering < -0.01;
		}
		string detail = string.Format("name=%1 throttle=%2 expected=%3 rudder=%4 expected=%5 frames=%6 physics_samples=%7", test.Name, m_Helm.GetHeldThrottle(), throttle, m_Helm.GetHeldRudder(), rudder, m_iFrames, m_iSimulationSamples);
		if (!pass)
		{
			Finish(false, detail + string.Format(" native_throttle=%1 native_rudder=%2 engine=%3 seated=%4", SignedNativeThrottle(), m_Simulation.GetSteering(), m_Controller.IsEngineOn(), m_Helm.IsThrottlePilot(m_Captain)));
			return false;
		}
		Print("CBM_HELM_INTEGRATION event=case result=PASS " + detail);
		return true;
	}

	//! Called after ContributeMotion, where the production helm actually writes the simulation.
	void CheckSimulation()
	{
		if (!m_bRunning || m_bFinished || !m_bCaseStarted || m_iFrames == 0) return;
		m_iSimulationSamples++;
		CBM_HelmInputCase test = m_aCases[m_iCase];
		if (!test.Hold) return;
		float throttle = m_Helm.GetHeldThrottle();
		float rudder = m_Helm.GetHeldRudder();
		if (test.Operation == "script")
		{
			throttle = 0.25;
			rudder = -0.3;
		}
		if (!m_Controller.IsEngineOn())
		{
			throttle = 0;
			rudder = 0;
		}
		int gear = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		if (throttle > 0) gear++;
		else if (throttle < 0) gear--;
		if (Math.AbsFloat(m_Simulation.GetThrottle() - Math.AbsFloat(throttle)) > 0.002 || Math.AbsFloat(m_Simulation.GetSteering() - rudder) > 0.002 || m_Simulation.GetGear() != gear || m_Simulation.GetBrake() > 0.001)
			Finish(false, string.Format("simulation_mismatch name=%1 throttle=%2 expected=%3 rudder=%4 expected=%5 gear=%6 expected=%7 brake=%8", test.Name, m_Simulation.GetThrottle(), throttle, m_Simulation.GetSteering(), rudder, m_Simulation.GetGear(), gear, m_Simulation.GetBrake()));
	}

	protected void ApplyInputs()
	{
		CBM_HelmInputCase test = m_aCases[m_iCase];
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext("CarContext");
		input.SetActionValue("CarThrust", test.Ahead);
		input.SetActionValue("CarBrake", test.Astern);
		input.SetActionValue("CarSteering", test.Steering);
		input.SetActionValue("CBM_ThrottleFast", test.Fast);
		input.SetActionValue("CBM_ThrottlePrecise", test.Precise);
		input.SetActionValue("CBM_ToggleHelmHold", test.Space);
		// Shift and Space also reach these native car actions through the normal bindings.
		input.SetActionValue("CarTurbo", test.Fast);
		input.SetActionValue("CarHandBrake", test.Space);
		float doubleTap;
		if (test.Name == "tap_back_to_direct" && m_iFrames == 0) doubleTap = 1;
		input.SetActionValue("CarHandBrakePersistent", doubleTap);
	}

	protected void ReleaseInputs()
	{
		InputManager input = GetGame().GetInputManager();
		input.SetActionValue("CarThrust", 0);
		input.SetActionValue("CarBrake", 0);
		input.SetActionValue("CarSteering", 0);
		input.SetActionValue("CBM_ThrottleFast", 0);
		input.SetActionValue("CBM_ThrottlePrecise", 0);
		input.SetActionValue("CBM_ToggleHelmHold", 0);
		input.SetActionValue("CarTurbo", 0);
		input.SetActionValue("CarHandBrake", 0);
		input.SetActionValue("CarHandBrakePersistent", 0);
	}

	protected void Finish(bool passed, string detail)
	{
		if (m_bFinished) return;
		if (m_bRunning)
		{
			ReleaseInputs();
			m_Controller.LockPilotControls(m_bOriginallyLocked);
			m_Controller.SetPersistentHandBrake(m_bOriginalHandBrake);
			m_Controller.StopEngine(false);
		}
		m_bRunning = false;
		m_bFinished = true;
		string result = "FAIL";
		if (passed) result = "PASS";
		Print(string.Format("CBM_HELM_INTEGRATION result=%1 completed=%2 total=%3 %4", result, m_iCase, m_aCases.Count(), detail));
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_bRunning && GetGame()) Finish(false, "test_entity_deleted");
		super.OnDelete(owner);
	}
}

modded class CBM_HelmComponent
{
	protected bool m_bTestLockNextHeldRequest;
	protected bool m_bTestPredictedSwitchRejected;
	protected int m_iTestRejectedRequest, m_iTestRejectedEpoch;
	protected bool m_bTestRejectedHold;
	protected float m_fTestRejectedThrottle, m_fTestRejectedRudder;

	void TestLockNextHeldRequest()
	{
		m_bTestLockNextHeldRequest = true;
		m_bTestPredictedSwitchRejected = false;
	}

	//! Inject the lock at server delivery, after Space has already predicted a new mode.
	override bool ReceiveHeldControls(IEntity character, bool hold, float throttle, float rudder, int engineEpoch)
	{
		if (!m_bTestLockNextHeldRequest) return super.ReceiveHeldControls(character, hold, throttle, rudder, engineEpoch);
		m_bTestLockNextHeldRequest = false;
		bool predictedSwitch = IsHelmHoldEnabled() == hold && hold != m_bHelmHold;
		m_Controller.LockPilotControls(true);
		bool accepted = super.ReceiveHeldControls(character, hold, throttle, rudder, engineEpoch);
		m_bTestPredictedSwitchRejected = predictedSwitch && !accepted;
		m_iTestRejectedRequest = m_iHeldControlRequest;
		m_iTestRejectedEpoch = m_iThrottleEngineEpoch;
		m_bTestRejectedHold = m_bHelmHold;
		m_fTestRejectedThrottle = m_fHeldThrottle;
		m_fTestRejectedRudder = m_fHeldRudder;
		return accepted;
	}

	bool TestPredictedSwitchWasRejected() { return m_bTestPredictedSwitchRejected; }

	bool TestHeldControlsMatchAuthority()
	{
		return IsHelmHoldEnabled() == m_bHelmHold && Math.AbsFloat(GetHeldThrottle() - m_fHeldThrottle) <= 0.002 && Math.AbsFloat(GetHeldRudder() - m_fHeldRudder) <= 0.002;
	}

	void TestReplayHeldCorrection()
	{
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		player.CBM_CorrectHeldControls(GetOwner(), m_iTestRejectedRequest, m_bTestRejectedHold, m_fTestRejectedThrottle, m_fTestRejectedRudder, m_iTestRejectedEpoch);
	}

	override void ContributeMotion(CBM_VesselStep step)
	{
		super.ContributeMotion(step);
		CBM_ThrottleRegressionComponent regression = CBM_ThrottleRegressionComponent.Cast(GetOwner().FindComponent(CBM_ThrottleRegressionComponent));
		if (regression) regression.CheckSimulation();
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		CBM_ThrottleRegressionComponent regression = CBM_ThrottleRegressionComponent.Cast(owner.FindComponent(CBM_ThrottleRegressionComponent));
		if (regression) regression.BeforeHelm(timeSlice);
		super.EOnFrame(owner, timeSlice);
		if (regression) regression.AfterHelm(timeSlice);
	}
}
