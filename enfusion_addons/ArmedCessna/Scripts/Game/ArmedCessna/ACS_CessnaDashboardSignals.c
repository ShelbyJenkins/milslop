// Flight Core's air data signals are replicated, so the engine writes them wherever they are received.
// Burn-ins have read NaN from them on a client and on a server, which asserts in the reading script.
// The instruments apply Flight Core's formulas to the aircraft's own transform instead.
modded class C172_DashboardSignals
{
	protected int m_iACS_DashboardPitch = -1;
	protected int m_iACS_DashboardRoll = -1;
	protected int m_iACS_DashboardYaw = -1;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_iACS_DashboardPitch = m_iSigPitchAngle;
		m_iACS_DashboardRoll = m_iSigRollAngle;
		m_iACS_DashboardYaw = m_iSigYawAngle;
		m_iSigPitchAngle = -1;
		m_iSigRollAngle = -1;
		m_iSigYawAngle = -1;
		// Signal names ignore case, so these copied Flight Core's airspeed, altitude and climbRate onto themselves.
		m_iSigAirSpeed = -1;
		m_iSigAltitude = -1;
		m_iSigClimbRate = -1;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		if (!m_SignalsMgr || m_iACS_DashboardYaw < 0)
			return;

		vector axes[4];
		owner.GetTransform(axes);
		if (!PFC_FlightModel.IsFiniteVec(axes[0]) || !PFC_FlightModel.IsFiniteVec(axes[1]) || !PFC_FlightModel.IsFiniteVec(axes[2]))
			return;

		vector right = axes[0];
		vector up = axes[1];
		vector forward = axes[2];
		m_SignalsMgr.SetSignalValue(m_iACS_DashboardPitch, Math.Asin(Math.Clamp(forward[1], -1, 1)) * Math.RAD2DEG);
		// Hold bank and heading while the nose points straight up or down.
		if (Math.AbsFloat(right[1]) + Math.AbsFloat(up[1]) > 0.001)
			m_SignalsMgr.SetSignalValue(m_iACS_DashboardRoll, Math.Atan2(-right[1], up[1]) * Math.RAD2DEG);
		if (Math.AbsFloat(forward[0]) + Math.AbsFloat(forward[2]) > 0.001)
			m_SignalsMgr.SetSignalValue(m_iACS_DashboardYaw, Math.Atan2(forward[0], forward[2]) * Math.RAD2DEG);
	}
}
