// The authority identifies the acknowledging peer by its owned controller.
modded class SCR_PlayerController
{
	void MS_ReportRetirement(int generation, int revision)
	{
		Rpc(MS_RpcAskRetirement, generation, revision);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void MS_RpcAskRetirement(int generation, int revision)
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return;
		MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
		if (host)
			host.AcknowledgeRetirement(this, generation, revision);
	}
}
