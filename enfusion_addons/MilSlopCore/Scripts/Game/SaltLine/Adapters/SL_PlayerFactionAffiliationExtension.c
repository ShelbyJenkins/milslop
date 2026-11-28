void SL_TeamAssignmentResultInvokerMethod(
	int requestId,
	bool accepted,
	string requestedTeamKey,
	string assignedTeamKey,
	int decisionReason,
	int displayRevision
);
typedef func SL_TeamAssignmentResultInvokerMethod;
typedef ScriptInvokerBase<SL_TeamAssignmentResultInvokerMethod> SL_TeamAssignmentResultInvoker;

modded class SCR_FactionManager
{
	override protected void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		// Native cleanup requests a null faction through the client request path.
		// Clear it on authority first, preserving lockdown for actual requests.
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (integration)
			integration.ClearPlayerFactionOnDisconnect(playerId);

		super.OnPlayerDisconnected(playerId, cause, timeout);
	}
}

// Request and result RPCs live on the requesting player's own replicated
// component. Authority derives playerId from ownership; clients send only an
// opaque team key/request ID or the replicated metadata revision they received.
modded class SCR_PlayerFactionAffiliationComponent
{
	protected ref SL_TeamAssignmentResultInvoker m_OnSLTeamAssignmentResult;
	protected int m_iSLAcknowledgedTeamDisplayMetadataRevision;

	SL_TeamAssignmentResultInvoker SL_GetOnTeamAssignmentResult()
	{
		if (!m_OnSLTeamAssignmentResult)
			m_OnSLTeamAssignmentResult = new SL_TeamAssignmentResultInvoker();

		return m_OnSLTeamAssignmentResult;
	}

	void SL_AcknowledgeTeamDisplayMetadata(int revision)
	{
		if (!IsOwner() || revision <= 0
			|| m_iSLAcknowledgedTeamDisplayMetadataRevision == revision)
		{
			return;
		}

		Rpc(SL_RpcAcknowledgeTeamDisplayMetadata_S, revision);
	}

	bool SL_IsTeamDisplayMetadataAcknowledged(int revision)
	{
		return revision > 0
			&& m_iSLAcknowledgedTeamDisplayMetadataRevision == revision;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void SL_RpcAcknowledgeTeamDisplayMetadata_S(int revision)
	{
		if (!GetGame())
			return;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		PlayerController currentController;
		if (playerManager)
			currentController = playerManager.GetPlayerController(GetPlayerId());
		SCR_PlayerFactionAffiliationComponent currentAffiliation;
		if (currentController)
		{
			currentAffiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				currentController.FindComponent(
					SCR_PlayerFactionAffiliationComponent
				)
			);
		}
		if (currentAffiliation != this)
			return;

		SL_TeamSelectionComponent saltLine =
			SL_TeamSelectionComponent.GetInstance();
		if (!saltLine
			|| !saltLine.AcknowledgePlayerTeamDisplayMetadata(
				GetPlayerId(),
				revision
			))
		{
			return;
		}

		Rpc(SL_RpcConfirmTeamDisplayMetadata_O, revision);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void SL_RpcConfirmTeamDisplayMetadata_O(int revision)
	{
		if (revision > m_iSLAcknowledgedTeamDisplayMetadataRevision)
			m_iSLAcknowledgedTeamDisplayMetadataRevision = revision;
	}

	void SL_RequestTeamAssignment(string requestedTeamKey, int requestId)
	{
		if (!IsOwner() || requestId <= 0)
			return;

		Rpc(SL_RpcRequestTeamAssignment_S, requestedTeamKey, requestId);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void SL_RpcRequestTeamAssignment_S(string requestedTeamKey, int requestId)
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (!integration)
		{
			SL_SendTeamAssignmentResult(
				requestId,
				false,
				requestedTeamKey,
				SL_TeamKey.UNASSIGNED,
				SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INTEGRATION,
				0
			);
			return;
		}

		integration.HandleTeamAssignmentRequest(GetPlayerId(), requestedTeamKey, requestId);
	}

	void SL_SendTeamAssignmentResult(
		int requestId,
		bool accepted,
		string requestedTeamKey,
		string assignedTeamKey,
		int decisionReason,
		int displayRevision)
	{
		Rpc(
			SL_RpcTeamAssignmentResult_O,
			requestId,
			accepted,
			requestedTeamKey,
			assignedTeamKey,
			decisionReason,
			displayRevision
		);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void SL_RpcTeamAssignmentResult_O(
		int requestId,
		bool accepted,
		string requestedTeamKey,
		string assignedTeamKey,
		int decisionReason,
		int displayRevision)
	{
		if (m_OnSLTeamAssignmentResult)
		{
			m_OnSLTeamAssignmentResult.Invoke(
				requestId,
				accepted,
				requestedTeamKey,
				assignedTeamKey,
				decisionReason,
				displayRevision
			);
		}
		SL_TeamSelectionScreen.OnAssignmentResult(
			requestId,
			accepted,
			requestedTeamKey,
			assignedTeamKey,
			decisionReason,
			displayRevision
		);
	}

	override protected bool CanRequestFaction_S(Faction faction)
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		if (integration && integration.RejectClientFactionRequest(this, faction))
			return false;

		return super.CanRequestFaction_S(faction);
	}
}
