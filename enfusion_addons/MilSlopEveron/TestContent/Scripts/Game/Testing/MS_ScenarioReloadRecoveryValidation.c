// Exercise an early readiness report that the authority cannot accept yet.
modded class MS_ScenarioHostComponent
{
	protected SCR_PlayerController m_ReloadRecoveryPeer;
	protected int m_iReloadRecoveryStarted;
	protected bool m_bReloadRecoveryVerified;

	override void AcknowledgeScenarioReady(SCR_PlayerController controller, int epoch, string token)
	{
		if (!System.IsCLIParam("msValidateScenarioReloadRecovery") || m_bIsProxy
			|| !controller || epoch != m_iScenarioEpoch || !UUID.IsUUID(token))
		{
			super.AcknowledgeScenarioReady(controller, epoch, token);
			return;
		}
		if (!m_ReloadRecoveryPeer)
		{
			m_ReloadRecoveryPeer = controller;
			m_iReloadRecoveryStarted = System.GetTickCount();
			GetGame().GetCallqueue().CallLater(CheckReloadReadinessRecovery, 250, true);
			PrintFormat("MS_RELOAD_RECOVERY event=ignored_first epoch=%1 playerId=%2", epoch, controller.GetPlayerId());
			return;
		}
		if (controller == m_ReloadRecoveryPeer && !m_bReloadRecoveryVerified)
		{
			super.AcknowledgeScenarioReady(controller, epoch - 1, token);
			if (controller.MS_GetScenarioReadyEpoch() != 0 || !controller.MS_GetScenarioPeerToken().IsEmpty())
			{
				Print("MS_RELOAD_RECOVERY event=failed reason=stale_epoch_accepted", LogLevel.ERROR);
				GetGame().RequestClose();
				return;
			}
			super.AcknowledgeScenarioReady(controller, epoch, token);
			m_bReloadRecoveryVerified = controller.MS_GetScenarioReadyEpoch() == epoch && controller.MS_GetScenarioPeerToken() == token;
			if (m_bReloadRecoveryVerified)
			{
				GetGame().GetCallqueue().Remove(CheckReloadReadinessRecovery);
				PrintFormat("MS_RELOAD_RECOVERY event=verified epoch=%1 playerId=%2 stale_rejected=1 retry_ms=%3",
					epoch, controller.GetPlayerId(), System.GetTickCount() - m_iReloadRecoveryStarted);
			}
			return;
		}
		super.AcknowledgeScenarioReady(controller, epoch, token);
	}

	protected void CheckReloadReadinessRecovery()
	{
		if (System.GetTickCount() - m_iReloadRecoveryStarted < 10000) return;
		GetGame().GetCallqueue().Remove(CheckReloadReadinessRecovery);
		Print("MS_RELOAD_RECOVERY event=failed reason=readiness_not_retried", LogLevel.ERROR);
		GetGame().RequestClose();
	}

	override protected void StopHost()
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(CheckReloadReadinessRecovery);
		super.StopHost();
	}
}
