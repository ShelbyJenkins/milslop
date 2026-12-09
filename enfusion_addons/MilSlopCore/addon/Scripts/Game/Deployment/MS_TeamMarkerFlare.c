// One authority-owned, native mortar illumination event per marker.
// The event owns its flare's descent and expiry. Once it expires, the next
// presentation update orders another drop at the marker's current position.
class MS_TeamMarkerFlare
{
	protected static const float MS_TEAM_MARKER_FLARE_DEPLOY_HEIGHT_M = 100;

	protected IEntity m_Drop;
	protected vector m_vPosition;
	protected int m_iColor;
	protected float m_fRetryAtMs;

	void Update(vector position, int color, float nowMs, float deployHeight = MS_TEAM_MARKER_FLARE_DEPLOY_HEIGHT_M)
	{
		if (Replication.IsClient())
			return;

		if (position != m_vPosition || color != m_iColor)
			Clear();
		m_vPosition = position;
		m_iColor = color;
		if (m_Drop && !m_Drop.IsDeleted())
			return;
		if (nowMs < m_fRetryAtMs)
			return;

		// A missing resource must not cause a spawn attempt at the poll rate.
		m_fRetryAtMs = nowMs + 5000;
		int red = (color >> 16) & 255;
		int green = (color >> 8) & 255;
		int blue = color & 255;
		TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Drop(
			position, red, green, blue, deployHeight);
		if (drop)
			m_Drop = drop.GetOwner();
	}

	void Clear()
	{
		if (m_Drop && !m_Drop.IsDeleted() && !Replication.IsClient())
		{
			// Cancel the native deployment delay as well as removing any flare
			// already in flight. All of these entities belong to this marker.
			TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Cast(
				m_Drop.FindComponent(TW_MortarFlareDropComponent));
			if (drop)
				drop.CancelModuleServer();
			SCR_EntityHelper.DeleteEntityAndChildren(m_Drop);
		}
		m_Drop = null;
		m_fRetryAtMs = 0;
	}
}
