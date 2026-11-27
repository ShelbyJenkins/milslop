class ACS_CessnaTrialPilotClass : C172_FlightControllerClass {}

class ACS_CessnaTrialPilot : C172_FlightController
{
	[Attribute("100", UIWidgets.EditBox, "Test airspeed in knots true.")]
	protected float m_fEntryKnots;

	protected float m_fElapsed, m_fWarmup, m_fNextSample;
	protected float m_fStartHeight, m_fLevelTrim;
	protected vector m_vLastVelocity;
	protected int m_iRPM = -1;

	protected bool AtPower(Physics body, float timeSlice, bool takeoffRating)
	{
		if (m_fWarmup == 0)
		{
			m_C172Engine.RequestToggleBattery();
			m_C172Engine.RequestToggleEngine();
			SetThrottleLocal(1);
		}
		body.SetActive(ActiveState.ACTIVE);
		body.SetVelocity("0 0 1");
		m_fWarmup += timeSlice;
		if (m_iRPM < 0)
			m_iRPM = m_SignalsMgr.FindSignal("EngineRPM_1");
		if (m_C172Engine.IsEngineOn() && m_iRPM >= 0 && m_SignalsMgr.GetSignalValue(m_iRPM) >= 0.99)
		{
			if (!takeoffRating)
				SetThrottleLocal(ACS_CessnaFlightModel.CONTINUOUS_POWER);
			return true;
		}
		if (m_fWarmup > 10)
		{
			PrintFormat("ACS_FLIGHT failed plane=%1 reason=engine_rpm", GetOwner().GetName(), level: LogLevel.ERROR);
			m_fElapsed = float.MAX;
		}
		return false;
	}

	protected void HoldClimbRate(float rateError, float pitchRate, float timeSlice)
	{
		m_fLevelTrim = Math.Clamp(m_fLevelTrim + 0.06 * rateError * timeSlice, -1, 1);
		float target = Math.Clamp(m_fLevelTrim + 0.18 * rateError - 0.55 * pitchRate, -1, 1);
		m_fPitchInput = MoveTowards(m_fPitchInput, target, GetPitchSlewRate(m_fPitchInput, target) * timeSlice);
	}
}
