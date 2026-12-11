enum ACS_CessnaPitchMode
{
	AUTOMATIC,
	NORMAL,
	STICKY
}

class ACS_CessnaFlightControllerClass : C172_FlightControllerClass {}

class ACS_CessnaFlightController : C172_FlightController
{
	protected ACS_CessnaPitchMode m_ePitchMode;
	protected bool m_bKeyboardStickyPitch;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_bKeyboardStickyPitch = m_bPersistentPitch;
	}

	protected bool WantsStickyPitch()
	{
		if (m_ePitchMode == ACS_CessnaPitchMode.AUTOMATIC)
			return m_bKeyboardStickyPitch && m_InputMgr.IsUsingMouseAndKeyboard();

		return m_ePitchMode == ACS_CessnaPitchMode.STICKY;
	}

	override bool IsMouseFlightActive()
	{
		// PollInput classifies the shared pitch axis just before this hook, then
		// consults both flags to choose between holding and recentering the yoke.
		if (m_bLocalPilotActive && m_InputMgr)
		{
			m_bPersistentPitch = WantsStickyPitch();
			if (m_bPersistentPitch)
				m_bPitchInputAnalog = false;
		}

		return super.IsMouseFlightActive();
	}

	override void UpdateMouseFlight(float timeSlice)
	{
		if (!m_bLocalPilotActive || !m_InputMgr || !LocalIsPiloting())
			m_ePitchMode = ACS_CessnaPitchMode.AUTOMATIC;
		else
		{
			MenuManager menus = GetGame().GetMenuManager();
			SCR_MapEntity mapEntity = SCR_MapEntity.GetMapInstance();
			if (!menus.IsAnyMenuOpen() && !menus.IsAnyDialogOpen() && (!mapEntity || !mapEntity.IsOpen()))
			{
				m_InputMgr.ActivateContext("ACS_CessnaPilotContext");
				if (m_InputMgr.GetActionTriggered("ACS_ToggleStickyPitch"))
					TogglePitchMode();
			}
		}
		super.UpdateMouseFlight(timeSlice);
	}

	protected void TogglePitchMode()
	{
		bool sticky = !WantsStickyPitch();
		if (sticky)
			m_ePitchMode = ACS_CessnaPitchMode.STICKY;
		else
			m_ePitchMode = ACS_CessnaPitchMode.NORMAL;

		if (IsMouseFlightActive())
		{
			// Carry the current elevator position into the newly selected yoke.
			m_fMouseStickPitch = 0;
			m_fKeySpringPitch = 0;
			if (sticky)
				m_fMouseStickPitch = m_fPitchInput;
			else
				m_fKeySpringPitch = m_fPitchInput;
		}

		SCR_PopUpNotification popup = SCR_PopUpNotification.GetInstance();
		if (popup)
		{
			if (sticky)
				popup.PopupMsg("Sticky pitch", duration: 2);
			else
				popup.PopupMsg("Normal pitch", duration: 2);
		}
	}
}
