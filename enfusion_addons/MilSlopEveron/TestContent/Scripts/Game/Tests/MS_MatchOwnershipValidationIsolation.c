// Ordered after MS_MatchOwnershipLiveValidation, whose existing replicated
// generation tells us when each peer has entered the observed live session.
modded class MS_HostComponent
{
	protected int m_MS_IsolationReportedGeneration;

	override protected void MS_ObserveOwnership()
	{
		super.MS_ObserveOwnership();
		if (!MS_ArenaIsolationValidation.Requested() || m_MS_OwnershipGeneration == 0
			|| m_MS_IsolationReportedGeneration == m_MS_OwnershipGeneration)
			return;
		m_MS_IsolationReportedGeneration = m_MS_OwnershipGeneration;
		bool passed = MS_ArenaIsolationValidation.CheckOriginals(GetGame().GetWorld(), "live", true);
		PrintFormat("MS_ISOLATION event=live generation=%1 client=%2 passed=%3",
			m_MS_OwnershipGeneration, m_bIsProxy, passed);
	}
}
