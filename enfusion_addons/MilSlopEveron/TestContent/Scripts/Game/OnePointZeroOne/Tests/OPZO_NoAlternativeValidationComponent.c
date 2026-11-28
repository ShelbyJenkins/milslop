[ComponentEditorProps(category: "GameScripted/OnePointZeroOne/Testing", description: "Validates fail-safe reset behavior when no eligible identity alternative exists.")]
class OPZO_NoAlternativeValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class OPZO_NoAlternativeValidationComponent : SCR_BaseGameModeComponent
{
	protected static const int WAIT_INTERVAL_MS = 500;
	protected static const int MAX_WAIT_ATTEMPTS = 120;
	protected static const string OFFLINE_TEST_ID =
		"22222222-2222-4222-8222-222222222222";

	protected bool m_bFinished;
	protected int m_iWaitAttempts;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!Replication.IsServer())
			return;

		GetGame().GetCallqueue().CallLater(BeginValidation, 1000, false);
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		if (Replication.IsServer() && GetGame())
			GetGame().GetCallqueue().Remove(BeginValidation);

		super.OnGameModeEnd(data);
	}

	protected void BeginValidation()
	{
		if (m_bFinished)
			return;

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		if (!service || !service.IsReady())
		{
			RetryOrFail("identity service did not become ready");
			return;
		}

		if (service.GetMenProfileCount() != 1
			|| service.GetWomenProfileCount() != 1
			|| service.GetMenShare() != 0
			|| service.GetWomenShare() <= 0)
		{
			Fail("fixture must expose exactly one profile per gender and force WOMEN");
			return;
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		int playerId = ResolveLivePlayerId(playerManager);
		string stableBiIdentityId = "";
		IEntity controlledEntity;
		if (playerManager && playerId > 0)
			controlledEntity = playerManager.GetPlayerControlledEntity(playerId);

		OPZO_PlayerIdentityState liveBefore;
		if (!stableBiIdentityId.IsEmpty())
			liveBefore = service.GetIdentity(stableBiIdentityId);

		OPZO_TestBodyIdentityComponent testService =
			OPZO_TestBodyIdentityComponent.Cast(service);
		if (controlledEntity && !liveBefore && testService)
		{
			string reboundStableBiIdentityId;
			if (testService.ResolveConnectionIdentityForTesting(
				playerId,
				controlledEntity,
				reboundStableBiIdentityId
			))
			{
				stableBiIdentityId = reboundStableBiIdentityId;
				liveBefore = service.GetIdentity(stableBiIdentityId);
			}
		}

		if (!controlledEntity || !liveBefore)
		{
			RetryOrFail("a live player identity binding was not available");
			return;
		}

		if (!service.EnsureIdentity(OFFLINE_TEST_ID))
		{
			Fail("offline identity could not be created through the production API");
			return;
		}

		OPZO_PlayerIdentityState offlineBefore = service.GetIdentity(OFFLINE_TEST_ID);
		if (!offlineBefore)
		{
			Fail("offline identity state was not retained");
			return;
		}

		if (service.ResetIdentity(stableBiIdentityId) != OPZO_IdentityResetResult.NO_ALTERNATIVE
			|| !SameState(liveBefore, service.GetIdentity(stableBiIdentityId)))
		{
			Fail("individual NEXT_RESPAWN did not preserve state on NO_ALTERNATIVE");
			return;
		}

		OPZO_IdentityResetReport queuedAll = service.ResetAllIdentities();
		if (!IsNoAlternativeReport(queuedAll, 2)
			|| !SameState(liveBefore, service.GetIdentity(stableBiIdentityId))
			|| !SameState(offlineBefore, service.GetIdentity(OFFLINE_TEST_ID)))
		{
			Fail("reset-all NEXT_RESPAWN did not preserve every state on NO_ALTERNATIVE");
			return;
		}

		array<string> errors;
		if (!service.ValidateIdentityStateForTesting(errors)
			|| !service.ValidateAppliedIdentityForTesting(
				stableBiIdentityId,
				controlledEntity,
				errors
			))
		{
			FailWithErrors("read-only validation failed after NO_ALTERNATIVE", errors);
			return;
		}

		m_bFinished = true;
		Print(
			"OnePointZeroOne NoAlternative Validation: PASS individualNextRespawn=1 resetAllNextRespawn=1 unchangedStateAndPending=1"
		);
	}

	protected int ResolveLivePlayerId(PlayerManager playerManager)
	{
		if (!playerManager)
			return 0;

		ref array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		if (playerIds.IsEmpty())
			return 0;

		return playerIds[0];
	}

	protected bool SameState(
		OPZO_PlayerIdentityState expected,
		OPZO_PlayerIdentityState actual)
	{
		return expected
			&& actual
			&& expected.m_sStableBiIdentityId == actual.m_sStableBiIdentityId
			&& expected.m_eGender == actual.m_eGender
			&& expected.m_sProfileId == actual.m_sProfileId
			&& expected.m_sDisplayName == actual.m_sDisplayName
			&& expected.m_rHead == actual.m_rHead
			&& expected.m_rBody == actual.m_rBody
			&& expected.m_bResetPending == actual.m_bResetPending
			&& expected.m_bDeathObserved == actual.m_bDeathObserved;
	}

	protected bool IsNoAlternativeReport(
		OPZO_IdentityResetReport report,
		int minimumRequested)
	{
		return report
			&& report.m_iRequested >= minimumRequested
			&& report.m_iNoAlternative == report.m_iRequested
			&& report.m_iQueued == 0
			&& report.m_iInvalid == 0
			&& !report.IsCompleteSuccess();
	}

	protected void RetryOrFail(string reason)
	{
		m_iWaitAttempts++;
		if (m_iWaitAttempts < MAX_WAIT_ATTEMPTS)
		{
			GetGame().GetCallqueue().CallLater(
				BeginValidation,
				WAIT_INTERVAL_MS,
				false
			);
			return;
		}

		Fail(reason + " before timeout");
	}

	protected void FailWithErrors(string reason, array<string> errors)
	{
		if (errors)
		{
			foreach (string error : errors)
			{
				PrintFormat(
					"OnePointZeroOne NoAlternative Validation: detail='%1'",
					error,
					level: LogLevel.ERROR
				);
			}
		}

		Fail(reason);
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		PrintFormat(
			"OnePointZeroOne NoAlternative Validation: FAIL reason='%1'",
			reason,
			level: LogLevel.ERROR
		);
	}
}
