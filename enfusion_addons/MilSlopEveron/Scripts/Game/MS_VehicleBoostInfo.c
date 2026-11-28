[BaseContainerProps()]
class MS_VehicleBoostInfo : SCR_InfoDisplayExtended
{
	protected MS_BoatBoostComponent m_Boost;
	protected ProgressBarWidget m_wCharge;

	override protected bool DisplayStartDrawInit(IEntity owner)
	{
		m_Boost = MS_BoatBoostComponent.Cast(owner.FindComponent(MS_BoatBoostComponent));
		if (!m_Boost)
			PrintFormat("MS vehicle boost info: %1 has no boost component", owner, level: LogLevel.ERROR);
		return m_Boost != null;
	}

	override protected void DisplayStartDraw(IEntity owner)
	{
		if (m_wRoot)
			m_wCharge = ProgressBarWidget.Cast(m_wRoot.FindAnyWidget("BoostCharge"));
	}

	override protected void DisplayUpdate(IEntity owner, float timeSlice)
	{
		bool driver = m_PlayerController && MS_BoatBoostComponent.FindForDriver(m_PlayerController.GetControlledEntity()) == m_Boost;
		if (driver != m_bShown)
			Show(driver);
		if (driver && m_wCharge)
			m_wCharge.SetCurrent(m_Boost.GetSupplyFraction());
	}
}
