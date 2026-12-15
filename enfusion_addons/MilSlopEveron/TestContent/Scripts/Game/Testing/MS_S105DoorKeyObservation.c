enum MS_S105DoorKeyPhase
{
	SETTLING,
	READY,
	DOWN,
	RELEASED
}

class MS_S105DoorKeyObservation
{
	protected static const string ACTION = "VehicleDoorToggle";
	protected static const string PRONE = "CharacterProne";
	protected InputManager m_Input;
	protected bool m_bDoorEdge;
	protected bool m_bProneEdge;
	protected BaseCompartmentSlot m_Seat;
	protected ChimeraCharacter m_Player;
	protected string m_sSeatName;
	protected int m_iDoor;
	protected int m_iBefore;
	protected int m_iLast;
	protected int m_iPoseBefore;
	protected int m_iPoseLast;
	protected int m_iIntermediateBefore;
	protected int m_iChanged;
	protected int m_iLastKeyState;
	protected bool m_bMapped;
	protected bool m_bProne;
	protected bool m_bAnnounce;
	protected float m_fSince;
	protected MS_S105DoorKeyPhase m_Phase;

	void Tick(IEntity car, ChimeraCharacter localPlayer)
	{
		BaseCompartmentSlot seat = SettledSeat(car, localPlayer);
		MenuManager menus = GetGame().GetMenuManager();
		bool menuOpen = menus.IsAnyMenuOpen() || menus.IsAnyDialogOpen();
		float now = GetGame().GetWorld().GetWorldTime();
		if (!seat || seat != m_Seat || localPlayer != m_Player || menuOpen)
		{
			if (m_Phase >= MS_S105DoorKeyPhase.DOWN)
			{
				string reason = "Rider left the seat";
				if (menuOpen) reason = "A menu interrupted the tap";
				Result(false, reason);
			}
			m_Phase = MS_S105DoorKeyPhase.SETTLING;
			StopListening();
			m_Seat = null;
			m_Player = null;
			if (!seat || menuOpen) return;

			m_Seat = seat;
			m_Player = localPlayer;
			m_sSeatName = seat.GetCompartmentName();
			m_iDoor = MS_S105SeatDoorTest.DoorForSeat(seat);
			if (m_iDoor < 0) return;
			for (int i = 0; i < 4; i++)
			{
				if (seat.GetManager().GetDoorInfo(i) && !seat.GetManager().IsDoorFake(i)) continue;
				m_iDoor = -1;
				Result(false, "S105 door " + i + " is missing");
				return;
			}
			m_fSince = now;
			m_bAnnounce = true;
			m_Input = GetGame().GetInputManager();
			m_Input.AddActionListener(ACTION, EActionTrigger.DOWN, OnDoorAction);
			m_Input.AddActionListener(PRONE, EActionTrigger.DOWN, OnProneAction);
		}
		if (m_iDoor < 0) return;

		// Workbench returns the keyboard device's byte-sized state for this call.
		int raw = Debug.KeyState(KeyCode.KC_Z);
		bool down = raw != 0;
		bool mapped = m_bDoorEdge;
		bool prone = m_bProneEdge;
		m_bDoorEdge = false;
		m_bProneEdge = false;
		if (m_Phase != MS_S105DoorKeyPhase.SETTLING && (raw != m_iLastKeyState || mapped || prone))
			PrintFormat("MS_S105_KEY_SAMPLE seat=%1 raw=%2 previous=%3 doorAction=%4 prone=%5", m_sSeatName, raw, m_iLastKeyState, mapped, prone);
		m_iLastKeyState = raw;
		int doors = MS_S105SeatDoorTest.DoorMask(seat.GetManager());
		m_iLast = doors;
		int intermediate;
		m_iPoseLast = MS_S105DoorGeometry.Read(car, intermediate);
		if (m_iPoseLast < 0)
		{
			Result(false, "Could not read all four door handles on the S105 model");
			m_iDoor = -1;
			m_Phase = MS_S105DoorKeyPhase.SETTLING;
			StopListening();
			return;
		}
		if (m_Phase == MS_S105DoorKeyPhase.SETTLING)
		{
			if (down || mapped || doors != m_iBefore || m_iPoseLast != m_iPoseBefore || intermediate != m_iIntermediateBefore) m_fSince = now;
			m_iBefore = doors;
			m_iPoseBefore = m_iPoseLast;
			m_iIntermediateBefore = intermediate;
			if (now - m_fSince < 500) return;
			m_Phase = MS_S105DoorKeyPhase.READY;
			if (m_bAnnounce)
			{
				PrintFormat("MS_S105_PHYSICAL_Z READY seat=%1 door=%2 doors=%3 model=%4 raw=%5 binding=%6", m_sSeatName, m_iDoor, doors, m_iPoseLast, raw, KeyboardBinding(ACTION));
				SCR_HintManagerComponent.ShowCustomHint("Tap Z once in " + m_sSeatName + " and wait for the door result.", "S105 door check", 5, true);
				m_bAnnounce = false;
			}
			return;
		}
		if (m_Phase == MS_S105DoorKeyPhase.READY)
		{
			if (!down)
			{
				if (mapped || prone)
				{
					PrintFormat("MS_S105_KEY_MAPPED_ONLY seat=%1 doorAction=%2 binding=%3 prone=%4 proneBinding=%5 keyboardMouse=%6", m_sSeatName, mapped, KeyboardBinding(ACTION), prone, KeyboardBinding(PRONE), m_Input.IsUsingMouseAndKeyboard());
					SCR_HintManagerComponent.ShowCustomHint("Input action received without a raw Z press. Hold Z briefly and release to retry.", "S105 door check", 5, true);
				}
				if (m_iPoseLast != m_iPoseBefore || intermediate != m_iIntermediateBefore)
				{
					m_Phase = MS_S105DoorKeyPhase.SETTLING;
					m_fSince = now;
				}
				m_iBefore = doors;
				m_iPoseBefore = m_iPoseLast;
				m_iIntermediateBefore = intermediate;
				return;
			}
			m_Phase = MS_S105DoorKeyPhase.DOWN;
			m_iChanged = 0;
			m_bMapped = false;
			m_bProne = false;
		}
		m_iChanged |= (doors ^ m_iBefore) | (m_iPoseLast ^ m_iPoseBefore) | intermediate;
		if (!down || m_Phase == MS_S105DoorKeyPhase.DOWN)
			m_bProne = m_bProne || prone;
		if (m_Phase == MS_S105DoorKeyPhase.DOWN)
		{
			m_bMapped = m_bMapped || mapped;
			if (down) return;
			m_Phase = MS_S105DoorKeyPhase.RELEASED;
			m_fSince = now;
		}
		float elapsed = now - m_fSince;
		if (!down && elapsed <= 300) m_bMapped = m_bMapped || mapped;
		int adjacent = 1 << m_iDoor;
		if (down) Result(false, "Another Z press arrived before the door settled");
		else if (elapsed < 1500) return;
		else if ((m_iChanged & ~adjacent) != 0) Result(false, "A different door moved");
		else if (!m_bMapped) Result(false, "Z was tapped but VehicleDoorToggle did not trigger");
		else if (m_iIntermediateBefore != 0 || m_iPoseBefore != m_iBefore) Result(false, "The starting door state and model pose disagreed");
		else if (doors == (m_iBefore ^ adjacent) && doors == m_iPoseLast && intermediate == 0)
		{
			if ((doors & adjacent) != 0) Result(true, "Door opened");
			else Result(true, "Door closed");
		}
		else if (elapsed < 4500) return;
		else if (doors == (m_iBefore ^ adjacent)) Result(false, "Door state toggled but the adjacent door model did not reach that pose");
		else Result(false, "VehicleDoorToggle triggered but the adjacent door did not change state");
		m_iBefore = doors;
		m_iPoseBefore = m_iPoseLast;
		m_iIntermediateBefore = intermediate;
		m_fSince = now;
		m_Phase = MS_S105DoorKeyPhase.SETTLING;
	}

	protected BaseCompartmentSlot SettledSeat(IEntity car, ChimeraCharacter player)
	{
		if (!car || !player || player.GetCharacterController().IsDead()) return null;
		CompartmentAccessComponent access = player.GetCompartmentAccessComponent();
		if (!access || access.IsGettingIn() || access.IsGettingOut()) return null;
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(player);
		if (seat)
		{
			if (seat.GetVehicle() != car || seat.GetRider() != player || !seat.GetSlot() || seat.GetSlot().GetAttachedEntity() != player) return null;
			return seat.GetCompartment();
		}
		BaseCompartmentSlot driver = access.GetCompartment();
		if (!driver || driver.GetOwner() != car || driver.GetOccupant() != player || MS_S105SeatDoorTest.DoorForSeat(driver) != 0) return null;
		return driver;
	}

	protected void OnDoorAction()
	{
		m_bDoorEdge = true;
	}

	protected void OnProneAction()
	{
		m_bProneEdge = true;
	}

	protected void StopListening()
	{
		if (!m_Input) return;
		m_Input.RemoveActionListener(ACTION, EActionTrigger.DOWN, OnDoorAction);
		m_Input.RemoveActionListener(PRONE, EActionTrigger.DOWN, OnProneAction);
		m_Input = null;
		m_bDoorEdge = false;
		m_bProneEdge = false;
	}

	void ~MS_S105DoorKeyObservation()
	{
		StopListening();
	}

	protected string KeyboardBinding(string action)
	{
		array<string> keys = {};
		array<BaseContainer> filters = {};
		if (GetGame().GetInputManager().GetActionKeybinding(action, keys, filters, EInputDeviceType.KEYBOARD) && !keys.IsEmpty())
			return string.Join(" ", keys, false);
		return "unbound";
	}

	protected void Result(bool pass, string reason)
	{
		string verdict = "PASS";
		if (!pass)
		{
			verdict = "FAIL";
			reason += ". Keyboard binding: " + KeyboardBinding(ACTION);
			if (m_bProne) reason += ". CharacterProne also triggered";
		}
		PrintFormat("MS_S105_PHYSICAL_Z %1 seat=%2 door=%3 before=%4 after=%5 modelBefore=%6 modelAfter=%7 mapped=%8 %9", verdict, m_sSeatName, m_iDoor, m_iBefore, m_iLast, m_iPoseBefore, m_iPoseLast, m_bMapped, reason);
		SCR_HintManagerComponent.ShowCustomHint(m_sSeatName + " - " + reason, "S105 door check " + verdict, 6, true);
	}
}
