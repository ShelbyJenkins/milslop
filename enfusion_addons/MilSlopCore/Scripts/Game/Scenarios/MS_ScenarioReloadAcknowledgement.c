modded class SCR_PlayerController
{
	[RplProp(condition: RplCondition.OwnerOnly)]
	protected int m_iMS_ScenarioReadyEpoch;
	protected string m_sMS_ScenarioPeerToken;

	int MS_GetScenarioReadyEpoch() { return m_iMS_ScenarioReadyEpoch; }
	string MS_GetScenarioPeerToken() { return m_sMS_ScenarioPeerToken; }

	void MS_ConfirmScenarioReady(int epoch, string token)
	{
		m_sMS_ScenarioPeerToken = token;
		if (m_iMS_ScenarioReadyEpoch == epoch) return;
		m_iMS_ScenarioReadyEpoch = epoch;
		Replication.BumpMe();
	}

	void MS_ReportScenarioReady(int epoch, string token)
	{
		Rpc(MS_RpcAskScenarioReady, epoch, token);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void MS_RpcAskScenarioReady(int epoch, string token)
	{
		if (!GetGame() || !GetGame().GetGameMode()) return;
		MS_ScenarioHostComponent host = MS_ScenarioHostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_ScenarioHostComponent));
		if (host) host.AcknowledgeScenarioReady(this, epoch, token);
	}
}
