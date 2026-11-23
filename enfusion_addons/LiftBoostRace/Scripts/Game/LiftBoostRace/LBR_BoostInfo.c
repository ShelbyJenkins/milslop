[BaseContainerProps()]
class LBR_BoostInfo : SCR_InfoDisplayExtended
{
	protected LBR_BoostComponent m_Boost;
	protected ProgressBarWidget m_wCharge;

	override protected bool DisplayStartDrawInit(IEntity owner)
	{
		m_Boost = LBR_BoostComponent.Cast(owner.FindComponent(LBR_BoostComponent));
		if (!m_Boost)
			PrintFormat("LBR_BoostInfo: %1 has no boost component", owner, level: LogLevel.ERROR);
		return m_Boost != null;
	}

	override protected void DisplayStartDraw(IEntity owner)
	{
		if (m_wRoot)
			m_wCharge = ProgressBarWidget.Cast(m_wRoot.FindAnyWidget("BoostCharge"));
	}

	override protected void DisplayUpdate(IEntity owner, float timeSlice)
	{
		bool driver = m_Boost && m_Boost.IsDrivenBy(m_PlayerController);
		if (driver != m_bShown)
			Show(driver);
		if (driver && m_wCharge)
			m_wCharge.SetCurrent(m_Boost.GetSupplyFraction());
	}
}
