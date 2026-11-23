[BaseContainerProps()]
class DKM_BoostInfo : SCR_InfoDisplayExtended
{
	protected DKM_JumpBoostComponent m_Boost;
	protected ProgressBarWidget m_wCharge;

	override protected bool DisplayStartDrawInit(IEntity owner)
	{
		m_Boost = DKM_JumpBoostComponent.Cast(owner.FindComponent(DKM_JumpBoostComponent));
		if (!m_Boost)
			PrintFormat("DKM boost info: %1 has no jump boost component", owner, level: LogLevel.ERROR);
		return m_Boost != null;
	}

	override protected void DisplayStartDraw(IEntity owner)
	{
		if (m_wRoot)
			m_wCharge = ProgressBarWidget.Cast(m_wRoot.FindAnyWidget("BoostCharge"));
	}

	override protected void DisplayUpdate(IEntity owner, float timeSlice)
	{
		bool driver = m_PlayerController && DKM_JumpBoostComponent.FindForDriver(m_PlayerController.GetControlledEntity()) == m_Boost;
		if (driver != m_bShown)
			Show(driver);
		if (driver && m_wCharge)
			m_wCharge.SetCurrent(m_Boost.GetSupplyFraction());
	}
}
