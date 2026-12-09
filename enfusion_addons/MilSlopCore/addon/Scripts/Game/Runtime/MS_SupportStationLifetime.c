// A joining client can receive retirement of an authored prop before its
// queued support-station initialization runs. Native teardown assumes that
// initialization populated its dependencies and installed its subscriptions.
modded class SCR_BaseSupportStationComponent
{
	protected bool m_MS_SupportStationInitStarted;

	override protected void DelayedInit(IEntity owner)
	{
		if (!owner || owner.IsDeleted())
			return;
		m_MS_SupportStationInitStarted = true;
		super.DelayedInit(owner);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(DelayedInit);
		if (m_MS_SupportStationInitStarted)
			super.OnDelete(owner);
	}
}
