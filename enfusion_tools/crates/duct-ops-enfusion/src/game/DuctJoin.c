modded class SCR_IntroSplashScreen2Component
{
	override protected void HandlerAttached(Widget w)
	{
		super.HandlerAttached(w);
		string address;
		if (System.GetCLIParam("ductJoin", address))
			GetGame().GetCallqueue().CallLater(OnInput, 7000);
	}

	override void OnInput()
	{
		GetGame().GetCallqueue().Remove(OnInput);
		super.OnInput();
	}
}

modded class MainMenuUI
{
	override protected void OnMenuOpened()
	{
		super.OnMenuOpened();
		string address;
		if (!System.GetCLIParam("ductJoin", address) || GameSessionStorage.s_Data.Contains("DuctJoin"))
			return;

		GameSessionStorage.s_Data["DuctJoin"] = address;
		GetGame().GetCallqueue().CallLater(DuctOpenBrowser, 1000);
	}

	protected void DuctOpenBrowser()
	{
		if (GameSessionStorage.s_Data["DuctJoin"].IsEmpty())
			return;

		if (GetGame().GetMenuManager().GetTopMenu() == this && SCR_ServicesStatusHelper.IsAuthenticated())
			ServerBrowserMenuUI.TryOpenServerBrowser();
		else
			GetGame().GetCallqueue().CallLater(DuctOpenBrowser, 1000);
	}
}

modded class ServerBrowserMenuUI
{
	protected bool m_bDuctJoining;

	override void OnMenuOpened()
	{
		super.OnMenuOpened();
		string address = GameSessionStorage.s_Data["DuctJoin"];
		if (address.IsEmpty())
			return;

		GameSessionStorage.s_Data["DuctJoin"] = string.Empty;
		m_bDuctJoining = true;
		JoinActions_DirectJoin(address, EDirectJoinFormats.IP_PORT, true);
	}

	override protected void JoinProcess_CleanFindCallback()
	{
		super.JoinProcess_CleanFindCallback();
		if (!m_bDuctJoining)
			return;

		m_bDuctJoining = false;
		if (m_JoinProcessTargetRoom)
			Print("DuctJoin joining");
		else
			Print("DuctJoin failed: expected one registered server at this address");
	}
}
