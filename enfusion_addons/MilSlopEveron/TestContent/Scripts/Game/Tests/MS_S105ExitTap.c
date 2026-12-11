class MS_S105ExitTap
{
	protected InputManager m_Input;
	protected bool m_bPhysical;
	protected bool m_bArmed;
	protected bool m_bInjectedDown;
	protected int m_iGetOut;
	protected int m_iJumpOut;
	protected float m_fStarted;
	protected float m_fPressed;
	protected float m_fReleased;
	protected string m_sBindingError;

	void Begin(bool physical)
	{
		Stop();
		m_Input = GetGame().GetInputManager();
		m_bPhysical = physical;
		m_bArmed = false;
		m_iGetOut = 0;
		m_iJumpOut = 0;
		m_fStarted = GetGame().GetWorld().GetWorldTime();
		m_fPressed = -1;
		m_fReleased = -1;
		m_sBindingError = string.Empty;
		if (!HasXBinding("GetOut", "InputFilterDown")) m_sBindingError = "GetOut_missing_single_X_binding";
		else if (!HasXBinding("JumpOut", "InputFilterDoubleClick")) m_sBindingError = "JumpOut_missing_double_X_binding";
		m_Input.AddActionListener("GetOut", EActionTrigger.DOWN, OnGetOut);
		m_Input.AddActionListener("JumpOut", EActionTrigger.DOWN, OnJumpOut);
	}

	string Tick(out bool complete)
	{
		complete = false;
		if (!m_Input) return "exit_tap_not_started";
		if (!m_sBindingError.IsEmpty()) return m_sBindingError;
		float now = GetGame().GetWorld().GetWorldTime();
		bool down = m_bPhysical && Debug.KeyState(KeyCode.KC_X) != 0;
		if (!m_bArmed)
		{
			if (!m_Input.IsActionActive("GetOut"))
			{
				if (now - m_fStarted >= 1500) return "GetOut_inactive_before_X";
				return string.Empty;
			}
			if (down) return string.Empty;
			m_bArmed = true;
			PrintFormat("MS_S105_EXIT_TAP READY physical=%1 GetOutActive=1 JumpOutActive=%2", m_bPhysical, m_Input.IsActionActive("JumpOut"));
		}
		if (m_iJumpOut > 0) return "single_X_triggered_JumpOut";
		if (m_iGetOut > 1) return "single_X_triggered_GetOut_twice";
		if (m_fPressed < 0)
		{
			if (m_bPhysical && !down)
			{
				if (m_iGetOut > 0) return "GetOut_without_observed_X_down";
				return string.Empty;
			}
			m_fPressed = now;
			if (!m_bPhysical)
			{
				m_bInjectedDown = true;
				m_Input.SetActionValue("GetOut", 1);
			}
		}
		else if (m_fReleased < 0)
		{
			if (down || (!m_bPhysical && now - m_fPressed < 100)) return string.Empty;
			ReleaseInjectedInput();
			m_fReleased = now;
		}
		else if (down) return "second_physical_X";

		if (m_fReleased < 0 || now - m_fReleased < 300) return string.Empty;
		if (m_iGetOut != 1) return "single_X_did_not_trigger_GetOut";
		complete = true;
		return string.Empty;
	}

	protected bool HasXBinding(string action, string filter)
	{
		array<string> keys = {};
		array<BaseContainer> filters = {};
		InputBinding bindings = m_Input.CreateUserBinding();
		int count = bindings.GetBindingsCount(action, EInputDeviceType.KEYBOARD);
		// -1 reads the full mapping. Individual slots allow extra bindings beside plain X.
		for (int i = -1; i < count; i++)
		{
			keys.Clear();
			filters.Clear();
			if (!m_Input.GetActionKeybinding(action, keys, filters, EInputDeviceType.KEYBOARD, string.Empty, i)) continue;
			if (keys.Count() != 1 || (keys[0] != "KC_X" && keys[0] != "keyboard:KC_X")) continue;
			if (filters.Count() == 1 && filters[0] && filters[0].GetClassName() == filter) return true;
		}
		return false;
	}

	protected void OnGetOut()
	{
		if (m_bArmed) m_iGetOut++;
	}

	protected void OnJumpOut()
	{
		if (m_bArmed) m_iJumpOut++;
	}

	protected void ReleaseInjectedInput()
	{
		if (!m_bInjectedDown) return;
		m_bInjectedDown = false;
		m_Input.SetActionValue("GetOut", 0);
	}

	void Stop()
	{
		if (!m_Input) return;
		ReleaseInjectedInput();
		m_Input.RemoveActionListener("GetOut", EActionTrigger.DOWN, OnGetOut);
		m_Input.RemoveActionListener("JumpOut", EActionTrigger.DOWN, OnJumpOut);
		m_Input = null;
	}

	void ~MS_S105ExitTap()
	{
		Stop();
	}
}
