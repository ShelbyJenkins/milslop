// Presentation-only interception of the vanilla deploy/role-selection entry.
// It is inert unless the current game mode contains an enabled Salt Line
// faction integration adapter. Authority remains enforced independently by
// SL_PlayerFactionAffiliationExtension.
modded class SCR_FactionRequestUIComponent
{
	protected Widget m_wSLFactionEntryRoot;

	override void HandlerAttached(Widget w)
	{
		m_wSLFactionEntryRoot = w;
		super.HandlerAttached(w);
		SL_ApplyFactionEntryPolicy();
	}

	override void ShowAvailableFactions()
	{
		super.ShowAvailableFactions();
		SL_ApplyFactionEntryPolicy();
	}

	override SCR_FactionButton GetFirstValidFactionButton()
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (integration
			&& integration.IsEnabled()
			&& integration.GetUIEntryPolicy() == SL_FactionUIEntryPolicy.SL_FACTION_UI_HIDE)
		{
			return null;
		}

		return super.GetFirstValidFactionButton();
	}

	override protected void RequestPlayerFaction(SCR_FactionButton factionBtn)
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (integration && integration.IsEnabled())
		{
			if (integration.GetUIEntryPolicy() == SL_FactionUIEntryPolicy.SL_FACTION_UI_REDIRECT)
				integration.OpenSelectionScreen();
			return;
		}

		super.RequestPlayerFaction(factionBtn);
	}

	override protected void OnButtonClicked(SCR_FactionButton factionBtn)
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (integration && integration.IsEnabled())
		{
			if (integration.GetUIEntryPolicy() == SL_FactionUIEntryPolicy.SL_FACTION_UI_REDIRECT)
				integration.OpenSelectionScreen();
			return;
		}

		super.OnButtonClicked(factionBtn);
	}

	override void RequestRandomFaction()
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (integration && integration.IsEnabled())
		{
			if (integration.GetUIEntryPolicy() == SL_FactionUIEntryPolicy.SL_FACTION_UI_REDIRECT)
				integration.OpenSelectionScreen();
			return;
		}

		super.RequestRandomFaction();
	}

	protected void SL_ApplyFactionEntryPolicy()
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (!integration || !integration.IsEnabled() || !m_wSLFactionEntryRoot)
			return;

		if (integration.GetUIEntryPolicy() != SL_FactionUIEntryPolicy.SL_FACTION_UI_HIDE)
			return;

		foreach (SCR_DeployButtonBase button : m_aButtons)
		{
			if (!button)
				continue;
			button.SetEnabled(false);
			button.SetVisible(false, false);
		}
		m_aActiveFactionButtons.Clear();
		m_wSLFactionEntryRoot.SetEnabled(false);
		m_wSLFactionEntryRoot.SetVisible(false);
	}
}
