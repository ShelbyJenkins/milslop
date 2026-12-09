// Route the acknowledgement through the client's owned controller. The
// authority derives player identity from that controller, never an RPC id.
modded class SCR_PlayerController
{
	void MS_ReportWarmupRetirement(int generation, int revision)
	{
		Rpc(MS_RpcAskWarmupRetirement, generation, revision);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void MS_RpcAskWarmupRetirement(int generation, int revision)
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return;
		MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
		if (host)
			host.AcknowledgeWarmupRetirement(this, generation, revision);
	}
}
