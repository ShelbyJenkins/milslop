// Presentation layer for the optional strict player-group policy. The
// authoritative guards live in SL_PlayerGroupPolicyExtensions.
modded class SCR_GroupRequestUIComponent
{
	override void HandlerAttached(Widget w)
	{
		super.HandlerAttached(w);
		SL_ApplyPlayerGroupPolicy();
	}

	override bool IsEnabled()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.IsEnabled();
	}

	override void ShowAvailableGroups(notnull Faction faction)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
		{
			SL_ApplyPlayerGroupPolicy();
			return;
		}

		super.ShowAvailableGroups(faction);
	}

	override void ShowGroupSelector(bool show)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
		{
			SL_ApplyPlayerGroupPolicy();
			return;
		}

		super.ShowGroupSelector(show);
	}

	override void JoinGroupAutomatically()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.JoinGroupAutomatically();
	}

	override protected void RequestNewGroup()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.RequestNewGroup();
	}

	override protected void RequestJoinGroup(notnull SCR_GroupButton groupBtn)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.RequestJoinGroup(groupBtn);
	}

	protected void SL_ApplyPlayerGroupPolicy()
	{
		if (!SL_PlayerGroupPolicy.IsDisabled())
			return;

		m_bEnabled = false;
		foreach (SCR_DeployButtonBase button : m_aButtons)
		{
			if (!button)
				continue;

			button.SetEnabled(false);
			button.SetVisible(false, false);
		}

		if (m_wRoot)
		{
			m_wRoot.SetEnabled(false);
			m_wRoot.SetVisible(false);
		}
	}
}

// Keep the Players menu for mute/report/profile actions, but remove its one
// playable-group action and guard the callback independently.
modded class SCR_PlayerListMenu
{
	override void OnMenuOpen()
	{
		super.OnMenuOpen();
		SL_ApplyPlayerGroupPolicy();
	}

	override void OnEntryFocused(notnull Widget w)
	{
		super.OnEntryFocused(w);
		SL_ApplyPlayerGroupPolicy();
	}

	override void OnInvite()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.OnInvite();
	}

	protected void SL_ApplyPlayerGroupPolicy()
	{
		if (!SL_PlayerGroupPolicy.IsDisabled() || !m_Invite)
			return;

		m_Invite.SetEnabled(false);
		m_Invite.SetVisible(false, false);
	}
}
