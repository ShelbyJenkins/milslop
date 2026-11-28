enum OPZO_AuthenticatedReconnectValidationStage
{
	INITIALISING = 0,
	WAITING_FOR_FIRST_CONNECTION = 1,
	CAPTURING_FIRST_CONNECTION = 2,
	FIRST_CONNECTION_READY = 3,
	VALIDATING_DISCONNECT = 4,
	WAITING_FOR_RECONNECT = 5,
	VALIDATING_RECONNECT = 6,
	PASSED = 7,
	FAILED = 8
}

[ComponentEditorProps(category: "GameScripted/OnePointZeroOne/Testing", description: "Dedicated-server validation of authority-supplied identity retention across a real disconnect and reconnect.")]
class OPZO_AuthenticatedReconnectValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

// A test-only identity adapter serves this fixture. The backend case
// requires the adapter to supply a non-placeholder identity; the local
// transport surrogate supplies one explicit local-session UUID. Core receives
// both as opaque IDs. Both fixtures must run in a fresh server OS process and
// receive two separate connections from the same graphical client.
class OPZO_AuthenticatedReconnectValidationComponent : SCR_BaseGameModeComponent
{
	protected static const int RETRY_INTERVAL_MS = 500;
	protected static const int MAX_RETRY_ATTEMPTS = 120;

	[Attribute("1", UIWidgets.CheckBox, "Require the test authority adapter to supply a non-placeholder backend identity. Disable only in the local transport surrogate.", category: "OnePointZeroOne Validation")]
	protected bool m_bRequireBackendIdentity;

	protected OPZO_AuthenticatedReconnectValidationStage m_eStage =
		OPZO_AuthenticatedReconnectValidationStage.INITIALISING;
	protected int m_iRetryAttempts;
	protected int m_iCandidatePlayerId;
	protected int m_iFirstPlayerId;
	protected string m_sStableBiIdentityId;
	protected string m_sProfileId;
	protected ResourceName m_rHead;
	protected ResourceName m_rBody;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!Replication.IsServer())
			return;

		GetGame().GetCallqueue().CallLater(
			ValidateFreshProcessStart,
			RETRY_INTERVAL_MS,
			false
		);
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		if (Replication.IsServer() && GetGame())
		{
			GetGame().GetCallqueue().Remove(ValidateFreshProcessStart);
			GetGame().GetCallqueue().Remove(CaptureFirstConnection);
			GetGame().GetCallqueue().Remove(ValidateDisconnectedState);
			GetGame().GetCallqueue().Remove(ValidateReconnect);
		}

		super.OnGameModeEnd(data);
	}

	override void OnPlayerAuditSuccess(int playerId)
	{
		super.OnPlayerAuditSuccess(playerId);
		if (Replication.IsServer())
			ObserveConnectionCandidate(playerId);
	}

	override void OnPlayerAuditRevived(int playerId)
	{
		super.OnPlayerAuditRevived(playerId);
		if (Replication.IsServer())
			ObserveConnectionCandidate(playerId);
	}

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		if (Replication.IsServer()
			&& m_eStage
				== OPZO_AuthenticatedReconnectValidationStage.FIRST_CONNECTION_READY
			&& playerId == m_iFirstPlayerId)
		{
			m_eStage =
				OPZO_AuthenticatedReconnectValidationStage.VALIDATING_DISCONNECT;
			m_iRetryAttempts = 0;
			GetGame().GetCallqueue().CallLater(
				ValidateDisconnectedState,
				RETRY_INTERVAL_MS,
				false
			);
		}

		super.OnPlayerDisconnected(playerId, cause, timeout);
	}

	protected void ValidateFreshProcessStart()
	{
		if (IsTerminal())
			return;

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		if (!service || !service.IsReady())
		{
			if (CanRetryOrFail("OPZO cosmetic service did not become ready"))
			{
				GetGame().GetCallqueue().CallLater(
					ValidateFreshProcessStart,
					RETRY_INTERVAL_MS,
					false
				);
			}
			return;
		}

		int retainedCount = service.GetRetainedIdentityCount();
		if (retainedCount != 0)
		{
			Fail(string.Format(
				"fresh dedicated-server process inherited %1 runtime identity mappings",
				retainedCount
			));
			return;
		}

		m_iRetryAttempts = 0;
		m_eStage =
			OPZO_AuthenticatedReconnectValidationStage.WAITING_FOR_FIRST_CONNECTION;
		Print(
			"OnePointZeroOne Runtime Restart Validation: PASS freshProcessEmpty=1 retained=0"
		);

		// An exceptionally fast client can connect before the delayed clean-start
		// assertion. Preserve that transport callback without treating its numeric
		// player ID as identity state.
		if (m_iCandidatePlayerId > 0)
			ObserveConnectionCandidate(m_iCandidatePlayerId);
	}

	protected void ObserveConnectionCandidate(int playerId)
	{
		if (IsTerminal() || playerId <= 0)
			return;

		if (m_eStage == OPZO_AuthenticatedReconnectValidationStage.INITIALISING)
		{
			m_iCandidatePlayerId = playerId;
			return;
		}

		if (m_eStage
			== OPZO_AuthenticatedReconnectValidationStage.WAITING_FOR_FIRST_CONNECTION)
		{
			m_iCandidatePlayerId = playerId;
			m_eStage =
				OPZO_AuthenticatedReconnectValidationStage.CAPTURING_FIRST_CONNECTION;
			m_iRetryAttempts = 0;
			GetGame().GetCallqueue().CallLater(
				CaptureFirstConnection,
				RETRY_INTERVAL_MS,
				false
			);
			return;
		}

		if (m_eStage
			== OPZO_AuthenticatedReconnectValidationStage.WAITING_FOR_RECONNECT)
		{
			m_iCandidatePlayerId = playerId;
			m_eStage =
				OPZO_AuthenticatedReconnectValidationStage.VALIDATING_RECONNECT;
			m_iRetryAttempts = 0;
			GetGame().GetCallqueue().CallLater(
				ValidateReconnect,
				RETRY_INTERVAL_MS,
				false
			);
		}
	}

	protected void CaptureFirstConnection()
	{
		if (IsTerminal()
			|| m_eStage
				!= OPZO_AuthenticatedReconnectValidationStage.CAPTURING_FIRST_CONNECTION)
		{
			return;
		}

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		string stableBiIdentityId =
			ResolveAuthorityIdentityId(m_iCandidatePlayerId);
		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity character;
		if (playerManager)
			character =
				playerManager.GetPlayerControlledEntity(m_iCandidatePlayerId);

		OPZO_PlayerIdentityState state;
		if (service && !stableBiIdentityId.IsEmpty())
			state = service.GetIdentity(stableBiIdentityId);

		array<string> errors;
		if (!service
			|| stableBiIdentityId.IsEmpty()
			|| !state
			|| !character
			|| !service.ValidateAppliedIdentityForTesting(
				stableBiIdentityId,
				character,
				errors
			))
		{
			if (CanRetryOrFail(
					"first authority-bound connection did not acquire an applied cosmetic identity"
				))
			{
				GetGame().GetCallqueue().CallLater(
					CaptureFirstConnection,
					RETRY_INTERVAL_MS,
					false
				);
			}
			return;
		}

		if (state.m_bResetPending || state.m_bDeathObserved)
		{
			Fail("new authority-bound mapping began with lifecycle flags set");
			return;
		}

		if (service.ResetIdentity(stableBiIdentityId) != OPZO_IdentityResetResult.QUEUED)
		{
			Fail("could not queue NEXT_RESPAWN for the authority-bound mapping");
			return;
		}

		state = service.GetIdentity(stableBiIdentityId);
		if (!state || !state.m_bResetPending || state.m_bDeathObserved)
		{
			Fail("queued authority-bound mapping did not retain the expected living state");
			return;
		}

		m_sStableBiIdentityId = stableBiIdentityId;
		m_sProfileId = state.m_sProfileId;
		m_rHead = state.m_rHead;
		m_rBody = state.m_rBody;
		m_iFirstPlayerId = m_iCandidatePlayerId;
		m_eStage =
			OPZO_AuthenticatedReconnectValidationStage.FIRST_CONNECTION_READY;
		PrintFormat(
			"OnePointZeroOne Reconnect Validation: FIRST_CONNECTION_READY backendRequired=%1 stableIdHash=%2 playerId=%3 profileId='%4' resetPending=1 retained=%5",
			m_bRequireBackendIdentity,
			m_sStableBiIdentityId.Hash(),
			m_iFirstPlayerId,
			m_sProfileId,
			service.GetRetainedIdentityCount()
		);
		PrintFormat(
			"OnePointZeroOne Visual Checkpoint: id='OPZO-VIS-005-first-connection' serverProcessToken=1 connectionToken=1 entityToken=1 stableIdHash=%1 playerId=%2 entityName='%3' profileId='%4' head='%5' body='%6' resetPending=1 deathObserved=0 references='test-men-white-09,test-men-black-02,test-women-natasha,test-women-mara'",
			m_sStableBiIdentityId.Hash(),
			m_iFirstPlayerId,
			character.GetName(),
			m_sProfileId,
			m_rHead,
			m_rBody
		);
	}

	protected void ValidateDisconnectedState()
	{
		if (IsTerminal()
			|| m_eStage
				!= OPZO_AuthenticatedReconnectValidationStage.VALIDATING_DISCONNECT)
		{
			return;
		}

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		OPZO_PlayerIdentityState state;
		if (service)
			state = service.GetIdentity(m_sStableBiIdentityId);

		if (!service || !state)
		{
			if (CanRetryOrFail(
					"authority-bound identity mapping disappeared after disconnect"
				))
			{
				GetGame().GetCallqueue().CallLater(
					ValidateDisconnectedState,
					RETRY_INTERVAL_MS,
					false
				);
			}
			return;
		}

		if (state.m_sStableBiIdentityId != m_sStableBiIdentityId
			|| state.m_sProfileId != m_sProfileId
			|| state.m_rHead != m_rHead
			|| state.m_rBody != m_rBody
			|| !state.m_bResetPending
			|| state.m_bDeathObserved)
		{
			Fail("living disconnect changed the retained identity or consumed its queued reset");
			return;
		}

		array<string> errors;
		if (!service.ValidateIdentityStateForTesting(errors))
		{
			Fail("retained identity invariants failed after disconnect");
			return;
		}

		m_iRetryAttempts = 0;
		m_iCandidatePlayerId = 0;
		m_eStage =
			OPZO_AuthenticatedReconnectValidationStage.WAITING_FOR_RECONNECT;
		PrintFormat(
			"OnePointZeroOne Reconnect Validation: DISCONNECTED_STATE_RETAINED backendRequired=%1 stableIdHash=%2 profileId='%3' resetPending=1 retained=%4",
			m_bRequireBackendIdentity,
			m_sStableBiIdentityId.Hash(),
			m_sProfileId,
			service.GetRetainedIdentityCount()
		);
	}

	protected void ValidateReconnect()
	{
		if (IsTerminal()
			|| m_eStage
				!= OPZO_AuthenticatedReconnectValidationStage.VALIDATING_RECONNECT)
		{
			return;
		}

		string reconnectedStableBiIdentityId =
			ResolveAuthorityIdentityId(m_iCandidatePlayerId);
		if (!reconnectedStableBiIdentityId.IsEmpty()
			&& reconnectedStableBiIdentityId != m_sStableBiIdentityId)
		{
			Fail("reconnected client received a different authority identity");
			return;
		}

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		OPZO_PlayerIdentityState state;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity character;
		if (service && !reconnectedStableBiIdentityId.IsEmpty())
			state = service.GetIdentity(reconnectedStableBiIdentityId);
		if (playerManager)
			character =
				playerManager.GetPlayerControlledEntity(m_iCandidatePlayerId);

		array<string> errors;
		if (reconnectedStableBiIdentityId.IsEmpty()
			|| !service
			|| !state
			|| !character
			|| !service.ValidateAppliedIdentityForTesting(
				reconnectedStableBiIdentityId,
				character,
				errors
			))
		{
			if (CanRetryOrFail(
					"reconnected authority-bound client did not reacquire its applied identity"
				))
			{
				GetGame().GetCallqueue().CallLater(
					ValidateReconnect,
					RETRY_INTERVAL_MS,
					false
				);
			}
			return;
		}

		if (state.m_sStableBiIdentityId != m_sStableBiIdentityId
			|| state.m_sProfileId != m_sProfileId
			|| state.m_rHead != m_rHead
			|| state.m_rBody != m_rBody
			|| !state.m_bResetPending
			|| state.m_bDeathObserved)
		{
			Fail("reconnect changed the identity mapping or consumed the queued reset");
			return;
		}

		if (!service.ValidateIdentityStateForTesting(errors))
		{
			Fail("runtime identity invariants failed after reconnect");
			return;
		}

		bool numericPlayerIdChanged = m_iCandidatePlayerId != m_iFirstPlayerId;
		bool nonPlaceholder =
			!IsLocalSessionIdentityId(reconnectedStableBiIdentityId);
		PrintFormat(
			"OnePointZeroOne Visual Checkpoint: id='OPZO-VIS-005-reconnected' serverProcessToken=1 connectionToken=2 entityToken=2 stableIdHash=%1 playerId=%2 entityName='%3' profileId='%4' head='%5' body='%6' resetPending=1 deathObserved=0 references='test-men-white-09,test-men-black-02,test-women-natasha,test-women-mara'",
			m_sStableBiIdentityId.Hash(),
			m_iCandidatePlayerId,
			character.GetName(),
			m_sProfileId,
			m_rHead,
			m_rBody
		);
		m_eStage = OPZO_AuthenticatedReconnectValidationStage.PASSED;
		PrintFormat(
			"OnePointZeroOne Reconnect Validation: PASS backendRequired=%1 stableIdentity=1 nonPlaceholder=%2 exactIdentityMapping=1 pendingReset=1 livingDisconnect=1 numericPlayerIdChanged=%3 firstPlayerId=%4 reconnectPlayerId=%5 stableIdHash=%6 profileId='%7'",
			m_bRequireBackendIdentity,
			nonPlaceholder,
			numericPlayerIdChanged,
			m_iFirstPlayerId,
			m_iCandidatePlayerId,
			m_sStableBiIdentityId.Hash(),
			m_sProfileId
		);
	}

	protected string ResolveAuthorityIdentityId(int playerId)
	{
		if (playerId <= 0)
			return "";

		OPZO_TestBodyIdentityComponent testService =
			OPZO_TestBodyIdentityComponent.Cast(
				OPZO_BodyIdentityComponent.GetInstance()
			);
		if (!testService)
			return "";

		string result;
		if (!testService.ResolveConnectionIdentityForTesting(
			playerId,
			null,
			result
		))
		{
			return "";
		}

		if (m_bRequireBackendIdentity
			&& IsLocalSessionIdentityId(result))
			return "";

		return result;
	}

	protected bool IsLocalSessionIdentityId(string stableBiIdentityId)
	{
		return stableBiIdentityId.Length() >= 9
			&& stableBiIdentityId.Substring(0, 9) == "00bbbddd-";
	}

	protected bool CanRetryOrFail(string timeoutReason)
	{
		m_iRetryAttempts++;
		if (m_iRetryAttempts >= MAX_RETRY_ATTEMPTS)
		{
			Fail(timeoutReason);
			return false;
		}

		return true;
	}

	protected bool IsTerminal()
	{
		return m_eStage == OPZO_AuthenticatedReconnectValidationStage.PASSED
			|| m_eStage == OPZO_AuthenticatedReconnectValidationStage.FAILED;
	}

	protected void Fail(string reason)
	{
		if (IsTerminal())
			return;

		m_eStage = OPZO_AuthenticatedReconnectValidationStage.FAILED;
		PrintFormat(
			"OnePointZeroOne Reconnect Validation: FAIL backendRequired=%1 reason='%2'",
			m_bRequireBackendIdentity,
			reason,
			level: LogLevel.ERROR
		);
	}
}
