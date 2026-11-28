[ComponentEditorProps(category: "GameScripted/OnePointZeroOne/Testing", description: "Authoritative lifecycle/reset validation using only production APIs and read-only test checks.")]
class OPZO_BodyIdentityValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class OPZO_BodyIdentityValidationComponent : SCR_BaseGameModeComponent
{
	protected static const int WAIT_INTERVAL_MS = 500;
	protected static const int MAX_WAIT_ATTEMPTS = 120;
	protected static const string OFFLINE_TEST_ID =
		"11111111-1111-4111-8111-111111111111";
	protected static const string MISSING_TEST_ID =
		"22222222-2222-4222-8222-222222222222";
	protected static const string BOT_SLOT_A = "test:bot:slot-a";
	protected static const string BOT_SLOT_B = "test:bot:slot-b";
	protected static const string RETIRED_BOT_SLOT = "test:bot:retired-slot";
	protected static const string TEST_POLICY_MEN = "test.men";
	protected static const string TEST_POLICY_WOMEN = "test.women";
	protected static const string MISSING_POLICY = "test.missing";

	[Attribute("OPZO_ValidationCharacter_Replacement", UIWidgets.EditBox, "Character used for the real possession-boundary check.", category: "OnePointZeroOne Validation")]
	protected string m_sReplacementCharacterName;

	[Attribute("1100", UIWidgets.EditBox, "Delay proving that removed periodic repair does not run.", "600 5000 50", category: "OnePointZeroOne Validation")]
	protected int m_iNoRepairDelayMs;

	[Attribute("0", UIWidgets.CheckBox, "Run the test-only held visual-evidence phase after the deterministic runtime suite.", category: "OnePointZeroOne Validation")]
	protected bool m_bRunVisualEvidence;

	[Attribute("8000", UIWidgets.EditBox, "Milliseconds to hold every labelled visual checkpoint for observer capture.", "3000 30000 500", category: "OnePointZeroOne Validation")]
	protected int m_iVisualCheckpointHoldMs;

	protected bool m_bSelectorValidated;
	protected bool m_bFinished;
	protected int m_iLivePlayerId;
	protected int m_iWaitAttempts;
	protected string m_sStableBiIdentityId;
	protected string m_sSelectorSummary;
	protected string m_sQueuedProfileId;
	protected SCR_PossessingManagerComponent m_PossessingManager;
	protected IEntity m_ExpectedPrePossessionTarget;
	protected bool m_bPrePossessionObserved;
	protected bool m_bPrePossessionApplied;
	protected IEntity m_OriginalControlledEntity;
	protected IEntity m_ReplacementEntity;
	protected IEntity m_PreRespawnEntity;
	protected SCR_RespawnComponent m_ValidationRespawnComponent;
	protected bool m_bRespawnResponseReceived;
	protected SCR_ESpawnResult m_eRespawnResponse;
	protected int m_iVisualStage;
	protected int m_iVisualEntityToken;
	protected int m_iVisualConnectionToken;
	protected int m_iVisualWaitAttempts;
	protected IEntity m_VisualEntityBeforeRespawn;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!Replication.IsServer())
			return;

		m_PossessingManager = SCR_PossessingManagerComponent.GetInstance();
		if (m_PossessingManager)
			m_PossessingManager.GetOnPossessed().Insert(OnPrePossessionForValidation);

		GetGame().GetCallqueue().CallLater(BeginValidation, 1000, false);
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		if (!Replication.IsServer())
		{
			super.OnGameModeEnd(data);
			return;
		}

		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(BeginValidation);
			GetGame().GetCallqueue().Remove(ValidateNoPeriodicRepair);
			GetGame().GetCallqueue().Remove(ValidatePossessionApplication);
			GetGame().GetCallqueue().Remove(ValidatePossessionReturn);
			GetGame().GetCallqueue().Remove(WaitForDeathBoundaryThenRequest);
			GetGame().GetCallqueue().Remove(RequestRespawnForValidation);
			GetGame().GetCallqueue().Remove(WaitForRespawn);
			GetGame().GetCallqueue().Remove(AdvanceVisualEvidence);
			GetGame().GetCallqueue().Remove(WaitForVisualDeath);
			GetGame().GetCallqueue().Remove(WaitForVisualRespawn);
			GetGame().GetCallqueue().Remove(VerifyVisualNoRepair);
			GetGame().GetCallqueue().Remove(VerifyVisualPossession);
			GetGame().GetCallqueue().Remove(VerifyVisualReturn);
		}

		if (m_PossessingManager)
			m_PossessingManager.GetOnPossessed().Remove(OnPrePossessionForValidation);

		if (m_ValidationRespawnComponent)
		{
			m_ValidationRespawnComponent
				.GetOnRespawnResponseInvoker_S()
				.Remove(OnRespawnResponseForValidation);
		}

		m_PossessingManager = null;
		m_ValidationRespawnComponent = null;
		super.OnGameModeEnd(data);
	}

	protected void BeginValidation()
	{
		if (m_bFinished)
			return;

		if (!m_bSelectorValidated)
		{
			if (!OPZO_BodyIdentityTestSuite.Run(m_sSelectorSummary))
			{
				Fail("selector='" + m_sSelectorSummary + "'");
				return;
			}
			m_bSelectorValidated = true;
		}

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		if (!service || !service.IsReady())
		{
			RetryOrFail("identity service did not become ready");
			return;
		}

		if (!ValidateSelectionPolicyApi(service))
			return;

		if (service.GetMenProfileCount() < 2 || service.GetWomenProfileCount() < 2)
		{
			Fail("test catalog must provide at least two profiles for each gender");
			return;
		}

		m_iLivePlayerId = ResolveLivePlayerId();
		m_sStableBiIdentityId = "";
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (m_iLivePlayerId <= 0
			|| !playerManager)
		{
			RetryOrFail("a live player connection was not available");
			return;
		}

		m_OriginalControlledEntity =
			playerManager.GetPlayerControlledEntity(m_iLivePlayerId);
		OPZO_TestBodyIdentityComponent testService =
			OPZO_TestBodyIdentityComponent.Cast(service);
		OPZO_PlayerIdentityState initial =
			service.GetIdentity(m_sStableBiIdentityId);
		if (m_OriginalControlledEntity && !initial && testService)
		{
			string reconciledStableBiIdentityId;
			if (testService.ResolveConnectionIdentityForTesting(
					m_iLivePlayerId,
					m_OriginalControlledEntity,
					reconciledStableBiIdentityId
				))
			{
				m_sStableBiIdentityId = reconciledStableBiIdentityId;
				initial = service.GetIdentity(m_sStableBiIdentityId);
			}
		}

		if (!m_OriginalControlledEntity || !initial)
		{
			RetryOrFail(string.Format("the live player's initial state was unavailable playerId=%1 stableIdHash=%2 entityAvailable=%3 identityAvailable=%4 retained=%5",
				m_iLivePlayerId, m_sStableBiIdentityId.Hash(), m_OriginalControlledEntity != null, initial != null, service.GetRetainedIdentityCount()));
			return;
		}

		if (!testService
			|| !testService.WasFinalizeMismatchInjectedForTesting()
			|| testService.DidFinalizeMismatchRemainForTesting())
		{
			Fail("spawn finalization did not idempotently reconcile the injected mismatch");
			return;
		}

		if (!service.ApplyIdentity(
				m_sStableBiIdentityId,
				m_OriginalControlledEntity
			))
		{
			Fail("production ApplyIdentity could not restore the finalization probe");
			return;
		}

		if (!ExpectedGenderMatchesShares(service, initial.m_eGender))
		{
			Fail("forced-share fixture selected the wrong gender");
			return;
		}

		array<string> errors;
		if (!service.ValidateIdentityStateForTesting(errors)
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				m_OriginalControlledEntity,
				errors
			))
		{
			FailWithErrors("initial read-only validation failed", errors);
			return;
		}

		OPZO_PlayerIdentityState defensiveCopy =
			service.GetIdentity(m_sStableBiIdentityId);
		defensiveCopy.m_sProfileId = "mutated-test-copy";
		if (service.GetIdentity(m_sStableBiIdentityId).m_sProfileId != initial.m_sProfileId)
		{
			Fail("GetIdentity did not return a defensive copy");
			return;
		}

		BaseWorld world = GetGame().GetWorld();
		m_ReplacementEntity = world.FindEntityByName(m_sReplacementCharacterName);
		if (!m_ReplacementEntity)
		{
			Fail("possession validation character was not found");
			return;
		}
		PlaceOnSurface(m_ReplacementEntity);
		if (!ValidateConnectionBindingStateMachine(
			service,
			m_ReplacementEntity
		))
		{
			return;
		}

		IEntity botInitialActor = world.FindEntityByName(
			"OPZO_ValidationCharacter_Primary"
		);
		if (!ValidateBotIdentityLifecycle(
				service,
				botInitialActor,
				m_ReplacementEntity
			))
		{
			return;
		}

		if (!OverwriteWithOppositeGender(m_OriginalControlledEntity, initial.m_eGender))
		{
			Fail("no-repair overwrite precondition failed");
			return;
		}

		if (service.ValidateAppliedIdentityForTesting(
			m_sStableBiIdentityId,
			m_OriginalControlledEntity,
			errors
		))
		{
			Fail("read-only applied-state check did not detect the overwrite");
			return;
		}

		GetGame().GetCallqueue().CallLater(
			ValidateNoPeriodicRepair,
			Math.Max(600, m_iNoRepairDelayMs),
			false
		);
	}

	protected void ValidateNoPeriodicRepair()
	{
		if (m_bFinished)
			return;

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		array<string> errors;
		if (!service
			|| service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				m_OriginalControlledEntity,
				errors
			))
		{
			Fail("a recurring repair changed the deliberately overwritten character");
			return;
		}

		if (!service.ApplyIdentity(m_sStableBiIdentityId, m_OriginalControlledEntity))
		{
			Fail("production ApplyIdentity could not restore the test character");
			return;
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		SCR_PlayerController playerController = SCR_PlayerController.Cast(
			playerManager.GetPlayerController(m_iLivePlayerId)
		);
		if (!playerController)
		{
			Fail("player controller was unavailable for possession validation");
			return;
		}

		// This is the real possession API. OPZO's manager subscription runs
		// before SetControlledEntity inside SCR_PlayerController.
		BeginPrePossessionExpectation(m_ReplacementEntity);
		playerController.SetPossessedEntity(m_ReplacementEntity);
		if (!m_bPrePossessionObserved || !m_bPrePossessionApplied)
		{
			Fail("identity was not applied inside the pre-possession boundary");
			return;
		}

		GetGame().GetCallqueue().CallLater(
			ValidatePossessionApplication,
			WAIT_INTERVAL_MS,
			false
		);
	}

	protected void ValidatePossessionApplication()
	{
		if (m_bFinished)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		SCR_PlayerController playerController = SCR_PlayerController.Cast(
			playerManager.GetPlayerController(m_iLivePlayerId)
		);
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		array<string> errors;
		if (!playerController
			|| playerController.GetControlledEntity() != m_ReplacementEntity
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				m_ReplacementEntity,
				errors
			))
		{
			FailWithErrors("pre-possession identity application failed", errors);
			return;
		}

		BeginPrePossessionExpectation(m_OriginalControlledEntity);
		playerController.SetPossessedEntity(null);
		if (!m_bPrePossessionObserved || !m_bPrePossessionApplied)
		{
			Fail("identity was not applied inside the possession-return boundary");
			return;
		}

		GetGame().GetCallqueue().CallLater(
			ValidatePossessionReturn,
			WAIT_INTERVAL_MS,
			false
		);
	}

	protected void ValidatePossessionReturn()
	{
		if (m_bFinished)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity controlledEntity =
			playerManager.GetPlayerControlledEntity(m_iLivePlayerId);
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		array<string> errors;
		if (controlledEntity != m_OriginalControlledEntity
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				controlledEntity,
				errors
			))
		{
			FailWithErrors("identity was not applied before possession returned", errors);
			return;
		}

		if (!service.EnsureIdentityForPolicy(
			OFFLINE_TEST_ID,
			TEST_POLICY_MEN
		))
		{
			Fail("disconnected policy-scoped identity could not be created through the production API");
			return;
		}

		OPZO_PlayerIdentityState offlinePolicyState =
			service.GetIdentity(OFFLINE_TEST_ID);
		if (!offlinePolicyState
			|| offlinePolicyState.m_eGender != OPZO_BodyIdentityGender.MEN
			|| offlinePolicyState.m_sSelectionPolicyKey != TEST_POLICY_MEN
			|| offlinePolicyState.m_iMenShareAtSelection != 1
			|| offlinePolicyState.m_iWomenShareAtSelection != 0
			|| !service.EnsureIdentityForPolicy(
				OFFLINE_TEST_ID,
				TEST_POLICY_WOMEN
			)
			|| service.GetIdentity(OFFLINE_TEST_ID).m_sProfileId
				!= offlinePolicyState.m_sProfileId
			|| service.EnsureIdentityForPolicy(MISSING_TEST_ID, MISSING_POLICY))
		{
			Fail("policy-scoped player selection was not deterministic and idempotent");
			return;
		}

		if (service.ResetIdentity("") != OPZO_IdentityResetResult.INVALID_ARGUMENT
			|| service.ResetIdentity(MISSING_TEST_ID) != OPZO_IdentityResetResult.NOT_FOUND)
		{
			Fail("individual reset did not report invalid and missing opaque identities exactly");
			return;
		}

		OPZO_PlayerIdentityState beforeQueue = service.GetIdentity(m_sStableBiIdentityId);
		if (!beforeQueue || beforeQueue.m_bResetPending || beforeQueue.m_bDeathObserved
			|| service.ResetIdentity(m_sStableBiIdentityId) != OPZO_IdentityResetResult.QUEUED)
		{
			Fail("individual reset did not queue for a living player");
			return;
		}

		OPZO_PlayerIdentityState queuedLive = service.GetIdentity(m_sStableBiIdentityId);
		if (!SameSelectedIdentity(beforeQueue, queuedLive) || !queuedLive.m_bResetPending
			|| queuedLive.m_bDeathObserved || service.GetIdentity(OFFLINE_TEST_ID).m_bResetPending
			|| !service.ValidateAppliedIdentityForTesting(m_sStableBiIdentityId, controlledEntity, errors))
		{
			FailWithErrors("individual reset changed the living player or another mapping", errors);
			return;
		}

		OPZO_IdentityResetReport queuedAll = service.ResetAllIdentities();
		OPZO_PlayerIdentityState queuedOffline = service.GetIdentity(OFFLINE_TEST_ID);
		queuedLive = service.GetIdentity(m_sStableBiIdentityId);
		if (!queuedAll.IsCompleteSuccess() || queuedAll.m_iRequested < 2
			|| !SameSelectedIdentity(beforeQueue, queuedLive) || !queuedLive.m_bResetPending
			|| queuedLive.m_bDeathObserved || !SameSelectedIdentity(offlinePolicyState, queuedOffline)
			|| !queuedOffline.m_bResetPending || queuedOffline.m_bDeathObserved)
		{
			Fail("bulk reset did not preserve both profiles and queue both identities");
			return;
		}

		m_sQueuedProfileId = queuedLive.m_sProfileId;
		if (!service.ApplyIdentity(m_sStableBiIdentityId, controlledEntity)
			|| service.GetIdentity(m_sStableBiIdentityId).m_sProfileId != m_sQueuedProfileId
			|| !service.GetIdentity(m_sStableBiIdentityId).m_bResetPending)
		{
			Fail("reset was consumed without a death and respawn");
			return;
		}

		m_PreRespawnEntity = controlledEntity;
		SCR_CharacterControllerComponent characterController =
			SCR_CharacterControllerComponent.Cast(
				controlledEntity.FindComponent(SCR_CharacterControllerComponent)
			);
		if (!characterController)
		{
			Fail("live character controller was unavailable for respawn validation");
			return;
		}

		characterController.ForceDeath();
		m_iWaitAttempts = 0;
		GetGame().GetCallqueue().CallLater(
			WaitForDeathBoundaryThenRequest,
			WAIT_INTERVAL_MS,
			false
		);
	}

	protected void WaitForDeathBoundaryThenRequest()
	{
		if (m_bFinished)
			return;

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		OPZO_PlayerIdentityState state;
		if (service)
			state = service.GetIdentity(m_sStableBiIdentityId);

		if (!state)
		{
			Fail("queued identity disappeared before the death boundary");
			return;
		}
		if (!state.m_bResetPending)
		{
			// Plain game mode can complete its automatic production respawn in
			// the same frame as the death callback. Accept that race only when
			// OPZO consumed the queue into a genuinely different profile; the
			// normal respawn verifier still requires a new correctly styled body.
			if (state.m_sProfileId == m_sQueuedProfileId)
			{
				Fail("queued reset cleared without selecting a different profile");
				return;
			}

			Print(
				"OnePointZeroOne Validation: AUTO_RESPAWN_RACE queueConsumed=1 profileChanged=1"
			);
			m_iWaitAttempts = 0;
			WaitForRespawn();
			return;
		}

		if (state.m_bDeathObserved)
		{
			RequestRespawnForValidation();
			return;
		}

		m_iWaitAttempts++;
		if (m_iWaitAttempts < 20)
		{
			GetGame().GetCallqueue().CallLater(
				WaitForDeathBoundaryThenRequest,
				WAIT_INTERVAL_MS,
				false
			);
			return;
		}

		Fail("engine death lifecycle callback was not observed before timeout");
	}

	protected void RequestRespawnForValidation()
	{
		if (m_bFinished)
			return;

		SCR_RespawnComponent respawnComponent =
			SCR_RespawnComponent.SGetPlayerRespawnComponent(m_iLivePlayerId);
		// Keep the test visual subject free of a loadout so the retained
		// head and body can be compared directly with the labelled references.
		ResourceName characterPrefab =
			"{37578B1666981FCE}Prefabs/Characters/Core/Character_Base.et";
		vector spawnPosition = m_PreRespawnEntity.GetOrigin();
		spawnPosition[0] = spawnPosition[0] + 2;
		SCR_FreeSpawnData spawnData =
			new SCR_FreeSpawnData(characterPrefab, spawnPosition);
		spawnData.SetSkipPreload(true);

		if (!respawnComponent || characterPrefab.IsEmpty())
		{
			Fail("fixture could not construct the production respawn request");
			return;
		}

		m_ValidationRespawnComponent = respawnComponent;
		m_bRespawnResponseReceived = false;
		m_ValidationRespawnComponent
			.GetOnRespawnResponseInvoker_S()
			.Insert(OnRespawnResponseForValidation);

		if (!respawnComponent.RequestSpawn(spawnData))
		{
			Fail("fixture could not issue the production respawn request");
			return;
		}

		if (m_bFinished)
			return;

		m_iWaitAttempts = 0;
		GetGame().GetCallqueue().CallLater(WaitForRespawn, WAIT_INTERVAL_MS, false);
	}

	protected void OnRespawnResponseForValidation(
		SCR_SpawnRequestComponent requestComponent,
		SCR_ESpawnResult response)
	{
		if (m_ValidationRespawnComponent)
		{
			m_ValidationRespawnComponent
				.GetOnRespawnResponseInvoker_S()
				.Remove(OnRespawnResponseForValidation);
		}

		m_bRespawnResponseReceived = true;
		m_eRespawnResponse = response;

		if (response != SCR_ESpawnResult.OK)
		{
			Fail(
				"production respawn request was denied with "
				+ typename.EnumToString(SCR_ESpawnResult, response)
			);
		}
	}

	protected void WaitForRespawn()
	{
		if (m_bFinished)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity controlledEntity =
			playerManager.GetPlayerControlledEntity(m_iLivePlayerId);
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		OPZO_PlayerIdentityState state =
			service.GetIdentity(m_sStableBiIdentityId);

		if (!controlledEntity
			|| controlledEntity == m_PreRespawnEntity
			|| !state
			|| state.m_bResetPending)
		{
			m_iWaitAttempts++;
			if (m_iWaitAttempts < MAX_WAIT_ATTEMPTS)
			{
				GetGame().GetCallqueue().CallLater(
					WaitForRespawn,
					WAIT_INTERVAL_MS,
					false
				);
				return;
			}

			if (!m_bRespawnResponseReceived)
			{
				Fail("production respawn request produced no authority response");
				return;
			}

			Fail(
				"respawn completed with "
				+ typename.EnumToString(SCR_ESpawnResult, m_eRespawnResponse)
				+ " but did not consume the queued reset before timeout"
			);
			return;
		}

		array<string> errors;
		if (state.m_sProfileId == m_sQueuedProfileId || !ExpectedGenderMatchesShares(service, state.m_eGender)
			|| !service.GetIdentity(OFFLINE_TEST_ID).m_bResetPending
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				controlledEntity,
				errors
			)
			|| !service.ValidateIdentityStateForTesting(errors))
		{
			FailWithErrors("queued reset did not produce a valid different respawn identity", errors);
			return;
		}

		if (m_bRunVisualEvidence)
		{
			BeginVisualEvidenceValidation();
			return;
		}

		CompleteValidation();
	}

	protected void BeginVisualEvidenceValidation()
	{
		PlayerManager playerManager = GetGame().GetPlayerManager();
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		IEntity controlledEntity;
		if (playerManager)
			controlledEntity = playerManager.GetPlayerControlledEntity(m_iLivePlayerId);

		array<string> errors;
		if (!service || !controlledEntity
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				controlledEntity,
				errors
			))
		{
			FailWithErrors("visual-evidence phase did not begin with an applied identity", errors);
			return;
		}

		if (!ValidateVisualReferences())
			return;

		IEntity primaryFixture =
			GetGame().GetWorld().FindEntityByName("OPZO_ValidationCharacter_Primary");
		StageVisualSpare(primaryFixture);
		StageVisualSpare(m_ReplacementEntity);
		if (m_OriginalControlledEntity != controlledEntity)
			StageVisualSpare(m_OriginalControlledEntity);
		PrepareVisualSubject(controlledEntity);
		m_iVisualStage = 0;
		m_iVisualEntityToken = 1;
		m_iVisualConnectionToken = 1;
		EmitVisualCheckpoint("OPZO-VIS-002-initial-applied", controlledEntity);
		HoldVisualCheckpoint();
	}

	protected bool ValidateVisualReferences()
	{
		bool valid =
			VisualReferenceMatches(
				"OPZO_Reference_Men_White_09",
				"{24644218743CDFBD}Prefabs/Characters/Heads/Head_White_09.et",
				"{0023F898C0FF18AA}Prefabs/Characters/Basebody/CharacterBasebody.et"
			)
			&& VisualReferenceMatches(
				"OPZO_Reference_Men_Black_02",
				"{04F4D8CBA36A534B}Prefabs/Characters/Heads/Head_Black_02.et",
				"{6253161EEAB88EAB}Prefabs/Characters/Basebody/CharacterBasebody_Black_02.et"
			)
			&& VisualReferenceMatches(
				"OPZO_Reference_Women_Natasha",
				"{96A45241F33F5918}Prefabs/Characters/Heads/OPZO_Head_Natasha.et",
				"{2C6A624FB6425F25}Prefabs/Characters/Basebody/OPZO_Basebody_Natasha.et"
			)
			&& VisualReferenceMatches(
				"OPZO_Reference_Women_Mara",
				"{1974736D290D5879}Prefabs/Characters/Heads/OPZO_Head_Mara.et",
				"{D5129E711E7057B8}Prefabs/Characters/Basebody/OPZO_Basebody_Mara.et"
			);
		if (!valid)
		{
			Fail("a labelled visual reference did not match its test catalog profile");
			return false;
		}

		Print("OnePointZeroOne Visual References: PASS test-men-white-09=Head_White_09/CharacterBasebody test-men-black-02=Head_Black_02/CharacterBasebody_Black_02 test-women-natasha=OPZO_Head_Natasha/OPZO_Basebody_Natasha test-women-mara=OPZO_Head_Mara/OPZO_Basebody_Mara");
		return true;
	}

	protected bool VisualReferenceMatches(
		string entityName,
		ResourceName expectedHead,
		ResourceName expectedBody)
	{
		IEntity referenceEntity = GetGame().GetWorld().FindEntityByName(entityName);
		if (!referenceEntity)
			return false;

		SCR_CharacterIdentityComponent component = SCR_CharacterIdentityComponent.Cast(
			referenceEntity.FindComponent(SCR_CharacterIdentityComponent)
		);
		if (!component)
			return false;

		Identity identity = component.GetIdentity();
		if (!identity)
			return false;

		VisualIdentity visual = identity.GetVisualIdentity();
		return visual && visual.GetHead() == expectedHead
			&& visual.GetBody() == expectedBody;
	}

	protected void HoldVisualCheckpoint()
	{
		GetGame().GetCallqueue().CallLater(
			AdvanceVisualEvidence,
			Math.Max(3000, m_iVisualCheckpointHoldMs),
			false
		);
	}

	protected void AdvanceVisualEvidence()
	{
		if (m_bFinished)
			return;

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity controlledEntity;
		if (playerManager)
			controlledEntity = playerManager.GetPlayerControlledEntity(m_iLivePlayerId);

		if (!service || !controlledEntity)
		{
			Fail("visual-evidence phase lost the controlled character");
			return;
		}

		OPZO_PlayerIdentityState beforeQueue;
		OPZO_PlayerIdentityState queued;
		OPZO_PlayerIdentityState appliedState;
		SCR_CharacterControllerComponent characterController;
		SCR_PlayerController playerController;
		SCR_PlayerController returnController;
		switch (m_iVisualStage)
		{
			case 0:
				EmitVisualCheckpoint("OPZO-VIS-004-before-queue", controlledEntity);
				m_iVisualStage = 1;
				HoldVisualCheckpoint();
				return;

			case 1:
				beforeQueue = service.GetIdentity(m_sStableBiIdentityId);
				if (!beforeQueue || service.ResetIdentity(m_sStableBiIdentityId) != OPZO_IdentityResetResult.QUEUED)
				{
					Fail("visual NEXT_RESPAWN reset was not queued");
					return;
				}

				queued = service.GetIdentity(m_sStableBiIdentityId);
				if (!SameSelectedIdentity(beforeQueue, queued)
					|| !queued.m_bResetPending || queued.m_bDeathObserved)
				{
					Fail("visual NEXT_RESPAWN queue changed identity before death");
					return;
				}

				m_sQueuedProfileId = queued.m_sProfileId;
				EmitVisualCheckpoint("OPZO-VIS-004-queued-while-living", controlledEntity);
				m_iVisualStage = 2;
				HoldVisualCheckpoint();
				return;

			case 2:
				m_VisualEntityBeforeRespawn = controlledEntity;
				characterController =
					SCR_CharacterControllerComponent.Cast(
						controlledEntity.FindComponent(SCR_CharacterControllerComponent)
					);
				if (!characterController)
				{
					Fail("visual NEXT_RESPAWN character controller was unavailable");
					return;
				}

				characterController.ForceDeath();
				m_iVisualWaitAttempts = 0;
				GetGame().GetCallqueue().CallLater(
					WaitForVisualDeath,
					WAIT_INTERVAL_MS,
					false
				);
				return;

			case 3:
				appliedState = service.GetIdentity(m_sStableBiIdentityId);
				if (!appliedState
					|| !OverwriteWithOppositeGender(
						controlledEntity,
						appliedState.m_eGender
					))
				{
					Fail("visual no-repair overwrite precondition failed");
					return;
				}

				GetGame().GetCallqueue().CallLater(
					VerifyVisualNoRepair,
					Math.Max(1100, m_iNoRepairDelayMs),
					false
				);
				return;

			case 4:
				playerController = SCR_PlayerController.Cast(
					playerManager.GetPlayerController(m_iLivePlayerId)
				);
				if (!playerController || !m_ReplacementEntity)
				{
					Fail("visual possession controller or replacement was unavailable");
					return;
				}

				PrepareVisualSubject(m_ReplacementEntity);
				StageVisualSpare(controlledEntity);
				BeginPrePossessionExpectation(m_ReplacementEntity);
				playerController.SetPossessedEntity(m_ReplacementEntity);
				GetGame().GetCallqueue().CallLater(
					VerifyVisualPossession,
					WAIT_INTERVAL_MS,
					false
				);
				return;

			case 5:
				returnController = SCR_PlayerController.Cast(
					playerManager.GetPlayerController(m_iLivePlayerId)
				);
				if (!returnController)
				{
					Fail("visual possession-return controller was unavailable");
					return;
				}

				StageVisualSpare(m_ReplacementEntity);
				PrepareVisualSubject(m_VisualEntityBeforeRespawn);
				BeginPrePossessionExpectation(m_VisualEntityBeforeRespawn);
				returnController.SetPossessedEntity(null);
				GetGame().GetCallqueue().CallLater(
					VerifyVisualReturn,
					WAIT_INTERVAL_MS,
					false
				);
				return;

			case 6:
				Print("OnePointZeroOne Visual Validation: PASS forcedProfile=1 nextRespawn=1 noPeriodicRepair=1 possession=1");
				CompleteValidation();
				return;
		}
	}

	protected void WaitForVisualDeath()
	{
		if (m_bFinished)
			return;

		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		OPZO_PlayerIdentityState state;
		if (service)
			state = service.GetIdentity(m_sStableBiIdentityId);

		if (!state)
		{
			Fail("visual NEXT_RESPAWN queue was lost before death");
			return;
		}
		if (!state.m_bResetPending)
		{
			// Automatic respawn can consume the queue before this death poll.
			// Still require a different profile and a new, correctly styled body.
			if (state.m_sProfileId == m_sQueuedProfileId)
			{
				Fail("visual NEXT_RESPAWN queue cleared without selecting a different profile");
				return;
			}

			m_iVisualWaitAttempts = 0;
			WaitForVisualRespawn();
			return;
		}

		if (!state.m_bDeathObserved)
		{
			m_iVisualWaitAttempts++;
			if (m_iVisualWaitAttempts < 20)
			{
				GetGame().GetCallqueue().CallLater(WaitForVisualDeath, WAIT_INTERVAL_MS, false);
				return;
			}

			Fail("visual NEXT_RESPAWN death callback was not observed");
			return;
		}

		PrintFormat(
			"OnePointZeroOne Visual Checkpoint: id='OPZO-VIS-004-death-observed' stableIdHash=%1 resetPending=1 deathObserved=1 oldEntityToken=%2",
			m_sStableBiIdentityId.Hash(),
			m_iVisualEntityToken
		);
		RequestVisualRespawn();
		m_iVisualWaitAttempts = 0;
		GetGame().GetCallqueue().CallLater(WaitForVisualRespawn, WAIT_INTERVAL_MS, false);
	}

	protected void RequestVisualRespawn()
	{
		SCR_RespawnComponent respawnComponent =
			SCR_RespawnComponent.SGetPlayerRespawnComponent(m_iLivePlayerId);
		// Preserve the same unobscured presentation across the visual respawn.
		ResourceName characterPrefab =
			"{37578B1666981FCE}Prefabs/Characters/Core/Character_Base.et";
		vector spawnPosition = m_VisualEntityBeforeRespawn.GetOrigin();
		spawnPosition[0] = spawnPosition[0] + 2;
		SCR_FreeSpawnData spawnData =
			new SCR_FreeSpawnData(characterPrefab, spawnPosition);
		spawnData.SetSkipPreload(true);

		if (!respawnComponent || characterPrefab.IsEmpty())
		{
			Fail("visual NEXT_RESPAWN could not construct the production respawn request");
			return;
		}

		m_ValidationRespawnComponent = respawnComponent;
		m_bRespawnResponseReceived = false;
		m_ValidationRespawnComponent
			.GetOnRespawnResponseInvoker_S()
			.Insert(OnRespawnResponseForValidation);

		if (!respawnComponent.RequestSpawn(spawnData))
			Fail("visual NEXT_RESPAWN could not issue the production respawn request");
	}

	protected void WaitForVisualRespawn()
	{
		if (m_bFinished)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		IEntity controlledEntity;
		if (playerManager)
			controlledEntity = playerManager.GetPlayerControlledEntity(m_iLivePlayerId);
		OPZO_PlayerIdentityState state;
		if (service)
			state = service.GetIdentity(m_sStableBiIdentityId);

		array<string> errors;
		if (!controlledEntity || controlledEntity == m_VisualEntityBeforeRespawn
			|| !state || state.m_bResetPending)
		{
			m_iVisualWaitAttempts++;
			if (m_iVisualWaitAttempts < MAX_WAIT_ATTEMPTS)
			{
				GetGame().GetCallqueue().CallLater(WaitForVisualRespawn, WAIT_INTERVAL_MS, false);
				return;
			}

			Fail("visual NEXT_RESPAWN did not finish a production respawn");
			return;
		}

		if (state.m_sProfileId == m_sQueuedProfileId
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				controlledEntity,
				errors
			))
		{
			FailWithErrors("visual NEXT_RESPAWN did not apply an alternative profile", errors);
			return;
		}

		m_VisualEntityBeforeRespawn = controlledEntity;
		PrepareVisualSubject(controlledEntity);
		m_iVisualEntityToken++;
		EmitVisualCheckpoint("OPZO-VIS-004-after-respawn", controlledEntity);
		m_iVisualStage = 3;
		HoldVisualCheckpoint();
	}

	protected void VerifyVisualNoRepair()
	{
		if (m_bFinished)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		IEntity controlledEntity;
		if (playerManager)
			controlledEntity = playerManager.GetPlayerControlledEntity(m_iLivePlayerId);
		array<string> errors;
		if (!service || !controlledEntity
			|| service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				controlledEntity,
				errors
			))
		{
			Fail("visual no-repair probe was repaired without a lifecycle boundary");
			return;
		}

		EmitVisualCheckpoint("OPZO-VIS-006-mismatch-after-interval", controlledEntity);
		m_iVisualStage = 4;
		HoldVisualCheckpoint();
	}

	protected void VerifyVisualPossession()
	{
		if (m_bFinished)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		SCR_PlayerController playerController;
		if (playerManager)
			playerController = SCR_PlayerController.Cast(playerManager.GetPlayerController(m_iLivePlayerId));
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		array<string> errors;
		if (!playerController || !service || playerController.GetControlledEntity() != m_ReplacementEntity
			|| !m_bPrePossessionObserved || !m_bPrePossessionApplied
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				m_ReplacementEntity,
				errors
			))
		{
			FailWithErrors("visual possession did not apply inside pre-possession", errors);
			return;
		}

		m_iVisualEntityToken++;
		EmitVisualCheckpoint("OPZO-VIS-006-possessed-replacement", m_ReplacementEntity);
		m_iVisualStage = 5;
		HoldVisualCheckpoint();
	}

	protected void VerifyVisualReturn()
	{
		if (m_bFinished)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity controlledEntity;
		if (playerManager)
			controlledEntity = playerManager.GetPlayerControlledEntity(m_iLivePlayerId);
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		array<string> errors;
		if (!service || !controlledEntity || controlledEntity != m_VisualEntityBeforeRespawn
			|| !m_bPrePossessionObserved || !m_bPrePossessionApplied
			|| !service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				controlledEntity,
				errors
			))
		{
			FailWithErrors("visual possession return did not apply inside pre-possession", errors);
			return;
		}

		m_iVisualEntityToken++;
		EmitVisualCheckpoint("OPZO-VIS-006-returned-main", controlledEntity);
		m_iVisualStage = 6;
		HoldVisualCheckpoint();
	}

	protected void EmitVisualCheckpoint(string checkpointId, IEntity entity)
	{
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		OPZO_PlayerIdentityState state = service.GetIdentity(m_sStableBiIdentityId);
		if (!state)
		{
			Fail("visual checkpoint had no retained identity");
			return;
		}

		PrintFormat(
			"OnePointZeroOne Visual Checkpoint: id='%1' stage=%2 stableIdHash=%3 playerId=%4 connectionToken=%5 entityToken=%6 entityName='%7' gender='%8'",
			checkpointId,
			m_iVisualStage,
			m_sStableBiIdentityId.Hash(),
			m_iLivePlayerId,
			m_iVisualConnectionToken,
			m_iVisualEntityToken,
			entity.GetName(),
			typename.EnumToString(OPZO_BodyIdentityGender, state.m_eGender)
		);
		PrintFormat(
			"OnePointZeroOne Visual Checkpoint State: id='%1' profileId='%2' head='%3' body='%4' resetPending=%5 deathObserved=%6 references='test-men-white-09,test-men-black-02,test-women-natasha,test-women-mara'",
			checkpointId,
			state.m_sProfileId,
			state.m_rHead,
			state.m_rBody,
			state.m_bResetPending,
			state.m_bDeathObserved
		);
	}

	protected void CompleteValidation()
	{
		m_bFinished = true;
		PrintFormat(
			"OnePointZeroOne Validation: PASS selector='%1' integerShares=1 opaqueIdentityState=1 connectionBinding=1 botIdentity=1 botReplacement=1 separateBotStore=1 defensiveCopies=1 finalizeReconciled=1 noPeriodicRepair=1 prePossession=1 resetResultBranches=1 resetAllConnectedAndDisconnected=1 queuedResetPreservesIdentity=1 individualNextRespawn=1 nextRespawnDeathGate=1 readOnlyChecks=1 runtimeOnly=1",
			m_sSelectorSummary
		);
	}

	protected int ResolveLivePlayerId()
	{
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return 0;

		ref array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		if (playerIds.IsEmpty())
			return 0;

		return playerIds[0];
	}

	protected string ResolveBoundPlayerIdentityForTesting(int playerId)
	{
		OPZO_TestBodyIdentityComponent testService =
			OPZO_TestBodyIdentityComponent.Cast(
				OPZO_BodyIdentityComponent.GetInstance()
			);
		if (!testService)
			return "";

		string playerIdentityId;
		if (!testService.ResolveConnectionIdentityForTesting(
			playerId,
			null,
			playerIdentityId
		))
		{
			return "";
		}

		return playerIdentityId;
	}

	protected bool IsLocalSessionIdentityId(string stableBiIdentityId)
	{
		return stableBiIdentityId.Length() >= 9
			&& stableBiIdentityId.Substring(0, 9) == "00bbbddd-";
	}

	protected bool ExpectedGenderMatchesShares(
		OPZO_BodyIdentityComponent service,
		OPZO_BodyIdentityGender gender)
	{
		if (service.GetMenShare() == 0 && service.GetWomenShare() > 0)
			return gender == OPZO_BodyIdentityGender.WOMEN;

		if (service.GetWomenShare() == 0 && service.GetMenShare() > 0)
			return gender == OPZO_BodyIdentityGender.MEN;

		return true;
	}

	protected bool SameSelectedIdentity(
		OPZO_PlayerIdentityState expected,
		OPZO_PlayerIdentityState actual)
	{
		if (!expected || !actual)
			return false;

		if (expected.m_sStableBiIdentityId != actual.m_sStableBiIdentityId
			|| expected.m_eGender != actual.m_eGender
			|| expected.m_sProfileId != actual.m_sProfileId
			|| expected.m_sDisplayName != actual.m_sDisplayName)
		{
			return false;
		}

		if (expected.m_rHead != actual.m_rHead
			|| expected.m_rBody != actual.m_rBody
			|| expected.m_sSelectionPolicyKey
				!= actual.m_sSelectionPolicyKey)
		{
			return false;
		}

		return expected.m_iMenShareAtSelection
				== actual.m_iMenShareAtSelection
			&& expected.m_iWomenShareAtSelection
				== actual.m_iWomenShareAtSelection;
	}

	protected bool ValidateSelectionPolicyApi(
		OPZO_BodyIdentityComponent service)
	{
		if (!service
			|| !service.HasSelectionPolicy(
				OPZO_BodyIdentityComponent.GetDefaultSelectionPolicyKey()
			)
			|| !service.HasSelectionPolicy(TEST_POLICY_MEN)
			|| !service.HasSelectionPolicy(TEST_POLICY_WOMEN)
			|| service.HasSelectionPolicy(MISSING_POLICY))
		{
			Fail("selection policy discovery did not match the authored policies");
			return false;
		}

		OPZO_BodyIdentitySelectionPolicy menPolicy =
			service.GetSelectionPolicy(TEST_POLICY_MEN);
		OPZO_BodyIdentitySelectionPolicy womenPolicy =
			service.GetSelectionPolicy(TEST_POLICY_WOMEN);
		if (!menPolicy
			|| menPolicy.MenShare != 1
			|| menPolicy.WomenShare != 0
			|| !womenPolicy
			|| womenPolicy.MenShare != 0
			|| womenPolicy.WomenShare != 1
			|| service.GetSelectionPolicy(MISSING_POLICY))
		{
			Fail("selection policy getters returned incorrect shares");
			return false;
		}

		menPolicy.MenShare = 0;
		if (service.GetSelectionPolicy(TEST_POLICY_MEN).MenShare != 1)
		{
			Fail("GetSelectionPolicy did not return a defensive copy");
			return false;
		}

		return true;
	}

	protected bool ValidateConnectionBindingStateMachine(
		OPZO_BodyIdentityComponent service,
		IEntity pendingEntity)
	{
		const int transitionPlayerId = 9101;
		const int entityFirstPlayerId = 9102;
		const int firstGeneration = 7001;
		const int reusedGeneration = 7002;
		const int entityFirstGeneration = 7101;
		const string localIdentityId =
			"00bbbddd-0000-4000-8000-000000009101";
		const string backendIdentityId =
			"91000000-0000-4000-8000-000000009101";
		const string entityFirstIdentityId = "opzo-order-independent-entity-first";

		if (!service || !pendingEntity
			|| !service.EnsureIdentityForPolicy(backendIdentityId, TEST_POLICY_MEN)
			|| !service.BeginPlayerConnection(
				transitionPlayerId,
				firstGeneration
			)
			|| !service.SetConnectionSelectionPolicy(transitionPlayerId, TEST_POLICY_WOMEN)
			|| service.SetConnectionSelectionPolicy(transitionPlayerId, MISSING_POLICY)
			|| service.GetConnectionSelectionPolicyKey(transitionPlayerId) != TEST_POLICY_WOMEN
			|| !service.BindPlayerIdentity(
				transitionPlayerId,
				firstGeneration,
				1,
				localIdentityId
			))
		{
			Fail("identity-first connection binding precondition failed");
			return false;
		}

		OPZO_PlayerConnectionState identityFirstConnection =
			service.GetPlayerConnectionState(transitionPlayerId);
		OPZO_PlayerIdentityState localState = service.GetIdentity(localIdentityId);
		if (!identityFirstConnection
			|| identityFirstConnection.m_Entity
			|| identityFirstConnection.m_sPlayerIdentityId != localIdentityId
			|| !localState || localState.m_sSelectionPolicyKey != TEST_POLICY_WOMEN)
		{
			Fail("identity-first binding did not remain pending without an entity");
			return false;
		}

		OPZO_PlayerIdentityState backendSeedState = service.GetIdentity(backendIdentityId);
		if (!backendSeedState || backendSeedState.m_sProfileId == localState.m_sProfileId)
		{
			Fail("returning-account fixture requires distinct local and saved profiles");
			return false;
		}

		if (!service.RebindPlayerIdentity(
				transitionPlayerId,
				firstGeneration,
				2,
				localIdentityId,
				backendIdentityId
			)
			|| !service.RebindPlayerIdentity(
				transitionPlayerId,
				firstGeneration,
				2,
				localIdentityId,
				backendIdentityId
			)
			|| service.RebindPlayerIdentity(
				transitionPlayerId,
				firstGeneration,
				1,
				localIdentityId,
				backendIdentityId
			))
		{
			Fail("trusted rebind idempotence or revision rejection was incorrect");
			return false;
		}

		OPZO_PlayerIdentityState migratedState =
			service.GetIdentity(backendIdentityId);
		if (!migratedState
			|| service.GetIdentity(localIdentityId)
			|| migratedState.m_sPlayerIdentityId != backendIdentityId
			|| migratedState.m_sProfileId != backendSeedState.m_sProfileId
			|| migratedState.m_eGender != backendSeedState.m_eGender
			|| migratedState.m_rHead != backendSeedState.m_rHead
			|| migratedState.m_rBody != backendSeedState.m_rBody
			|| migratedState.m_sProfileId == localState.m_sProfileId)
		{
			Fail("local-to-backend transition did not restore the retained backend profile");
			return false;
		}

		if (!service.UnbindPlayerConnection(
				transitionPlayerId,
				firstGeneration
			)
			|| !service.BeginPlayerConnection(
				transitionPlayerId,
				reusedGeneration
			)
			|| service.BindPlayerIdentity(
				transitionPlayerId,
				firstGeneration,
				3,
				backendIdentityId
			)
			|| !service.BindPlayerIdentity(
				transitionPlayerId,
				reusedGeneration,
				1,
				backendIdentityId
			)
			|| !service.UnbindPlayerConnection(
				transitionPlayerId,
				reusedGeneration
			))
		{
			Fail("connection generation reuse protection was incorrect");
			return false;
		}

		if (!service.BeginPlayerConnection(
				entityFirstPlayerId,
				entityFirstGeneration
			)
			|| !service.BindPlayerEntity(
				entityFirstPlayerId,
				entityFirstGeneration,
				pendingEntity,
				true
			))
		{
			Fail("entity-first pending binding precondition failed");
			return false;
		}
		OPZO_PlayerConnectionState entityFirstConnection =
			service.GetPlayerConnectionState(entityFirstPlayerId);
		if (!entityFirstConnection
			|| entityFirstConnection.m_sPlayerIdentityId != ""
			|| entityFirstConnection.m_Entity != pendingEntity
			|| !service.BindPlayerIdentity(
				entityFirstPlayerId,
				entityFirstGeneration,
				1,
				entityFirstIdentityId
			))
		{
			Fail("entity-first binding did not reconcile when identity arrived");
			return false;
		}

		array<string> errors;
		if (!service.ValidateAppliedIdentityForTesting(
				entityFirstIdentityId,
				pendingEntity,
				errors
			)
			|| !service.UnbindPlayerConnection(
				entityFirstPlayerId,
				entityFirstGeneration
			)
			|| service.BindPlayerIdentity(
				entityFirstPlayerId,
				entityFirstGeneration,
				2,
				entityFirstIdentityId
			))
		{
			FailWithErrors(
				"entity-first application or disconnect invalidation failed",
				errors
			);
			return false;
		}

		// First-time upgrade: no profile exists under the backend key yet, so
		// the local-session roll is rekeyed unchanged rather than rerolled.
		const int firstUpgradePlayerId = 9103;
		const int firstUpgradeGeneration = 7201;
		const string firstUpgradeLocalIdentityId =
			"00bbbddd-0000-4000-8000-000000009103";
		const string firstUpgradeBackendIdentityId =
			"91000000-0000-4000-8000-000000009103";
		if (!service.BeginPlayerConnection(
				firstUpgradePlayerId,
				firstUpgradeGeneration
			)
			|| !service.BindPlayerIdentity(
				firstUpgradePlayerId,
				firstUpgradeGeneration,
				1,
				firstUpgradeLocalIdentityId
			))
		{
			Fail("first-time upgrade connection precondition failed");
			return false;
		}
		OPZO_PlayerIdentityState firstUpgradeLocalState =
			service.GetIdentity(firstUpgradeLocalIdentityId);
		if (!firstUpgradeLocalState
			|| service.GetIdentity(firstUpgradeBackendIdentityId))
		{
			Fail("first-time upgrade must start with no retained backend profile");
			return false;
		}
		if (!service.RebindPlayerIdentity(
				firstUpgradePlayerId,
				firstUpgradeGeneration,
				2,
				firstUpgradeLocalIdentityId,
				firstUpgradeBackendIdentityId
			))
		{
			Fail("first-time upgrade rebind failed");
			return false;
		}
		OPZO_PlayerIdentityState firstUpgradeState =
			service.GetIdentity(firstUpgradeBackendIdentityId);
		if (!firstUpgradeState
			|| service.GetIdentity(firstUpgradeLocalIdentityId)
			|| firstUpgradeState.m_sPlayerIdentityId
				!= firstUpgradeBackendIdentityId
			|| firstUpgradeState.m_sProfileId
				!= firstUpgradeLocalState.m_sProfileId
			|| firstUpgradeState.m_eGender != firstUpgradeLocalState.m_eGender
			|| firstUpgradeState.m_rHead != firstUpgradeLocalState.m_rHead
			|| firstUpgradeState.m_rBody != firstUpgradeLocalState.m_rBody)
		{
			Fail("first-time upgrade rerolled instead of rekeying the local profile");
			return false;
		}
		if (!service.UnbindPlayerConnection(
				firstUpgradePlayerId,
				firstUpgradeGeneration
			))
		{
			Fail("first-time upgrade cleanup failed");
			return false;
		}

		Print(
			"OnePointZeroOne Connection Binding Validation: PASS identityFirst=1 entityFirst=1 backendProfileRestored=1 firstUpgradeRekeyed=1 staleGenerationRejected=1 staleRevisionRejected=1 duplicateEventIdempotent=1"
		);
		return true;
	}

	protected bool ValidateBotIdentityLifecycle(
		OPZO_BodyIdentityComponent service,
		IEntity initialActor,
		IEntity replacementActor)
	{
		if (!service || !initialActor || !replacementActor)
		{
			Fail("bot identity fixtures were unavailable");
			return false;
		}

		int playerIdentityCountBefore = service.GetRetainedIdentityCount();
		if (service.EnsureBotIdentity("")
			|| service.EnsureBotIdentity("unscoped-bot-key")
			|| service.EnsureBotIdentity(OFFLINE_TEST_ID)
			|| !service.EnsureIdentity(BOT_SLOT_A)
			|| service.EnsureBotIdentityForPolicy(BOT_SLOT_A, MISSING_POLICY))
		{
			Fail("opaque player or logical bot key validation was incorrect");
			return false;
		}
		int playerIdentityCountAfterOpaqueProbe =
			service.GetRetainedIdentityCount();
		if (playerIdentityCountAfterOpaqueProbe != playerIdentityCountBefore + 1)
		{
			Fail("opaque player identity was not retained independently of the bot store");
			return false;
		}

		if (!service.EnsureBotIdentityForPolicy(BOT_SLOT_A, TEST_POLICY_MEN)
			|| !service.EnsureBotIdentityForPolicy(
				BOT_SLOT_B,
				TEST_POLICY_WOMEN
			)
			|| service.GetRetainedIdentityCount()
				!= playerIdentityCountAfterOpaqueProbe)
		{
			Fail("bot identity registration did not remain separate from player state");
			return false;
		}

		OPZO_BotIdentityState initialState = service.GetBotIdentity(BOT_SLOT_A);
		OPZO_BotIdentityState womenState = service.GetBotIdentity(BOT_SLOT_B);
		if (!initialState
			|| initialState.m_eGender != OPZO_BodyIdentityGender.MEN
			|| initialState.m_sSelectionPolicyKey != TEST_POLICY_MEN
			|| initialState.m_iMenShareAtSelection != 1
			|| initialState.m_iWomenShareAtSelection != 0
			|| !womenState
			|| womenState.m_eGender != OPZO_BodyIdentityGender.WOMEN
			|| womenState.m_sSelectionPolicyKey != TEST_POLICY_WOMEN
			|| womenState.m_iMenShareAtSelection != 0
			|| womenState.m_iWomenShareAtSelection != 1)
		{
			Fail("policy-scoped bot identities did not use deterministic team shares");
			return false;
		}

		if (!service.EnsureBotIdentityForPolicy(
				BOT_SLOT_A,
				TEST_POLICY_WOMEN
			)
			|| !SameBotIdentity(initialState, service.GetBotIdentity(BOT_SLOT_A)))
		{
			Fail("an existing bot identity was rerolled by a later policy request");
			return false;
		}

		OPZO_BotIdentityState defensiveCopy = service.GetBotIdentity(BOT_SLOT_A);
		defensiveCopy.m_sProfileId = "mutated-test-copy";
		if (service.GetBotIdentity(BOT_SLOT_A).m_sProfileId != initialState.m_sProfileId)
		{
			Fail("GetBotIdentity did not return a defensive copy");
			return false;
		}

		array<string> errors;
		if (!service.ApplyBotIdentity(BOT_SLOT_A, initialActor)
			|| !service.ValidateAppliedBotIdentityForTesting(
				BOT_SLOT_A,
				initialActor,
				errors
			))
		{
			FailWithErrors("bot identity did not apply to its initial actor", errors);
			return false;
		}

		errors = {};
		if (!service.ApplyBotIdentity(BOT_SLOT_A, replacementActor)
			|| !service.ValidateAppliedBotIdentityForTesting(
				BOT_SLOT_A,
				replacementActor,
				errors
			)
			|| !SameBotIdentity(initialState, service.GetBotIdentity(BOT_SLOT_A)))
		{
			FailWithErrors("bot replacement did not reuse its retained identity", errors);
			return false;
		}

		if (!service.EnsureBotIdentity(RETIRED_BOT_SLOT)
			|| !service.RetireBotIdentity(RETIRED_BOT_SLOT)
			|| service.GetBotIdentity(RETIRED_BOT_SLOT)
			|| service.RetireBotIdentity(RETIRED_BOT_SLOT))
		{
			Fail("bot identity retirement did not remove only the requested bot mapping");
			return false;
		}

		errors = {};
		if (!service.ValidateIdentityStateForTesting(errors)
			|| !service.ValidateBotIdentityStateForTesting(errors))
		{
			FailWithErrors("bot identity invariant validation failed", errors);
			return false;
		}

		return true;
	}

	protected bool SameBotIdentity(
		OPZO_BotIdentityState expected,
		OPZO_BotIdentityState actual)
	{
		if (!expected || !actual)
			return false;

		if (expected.m_sBotKey != actual.m_sBotKey
			|| expected.m_eGender != actual.m_eGender
			|| expected.m_sProfileId != actual.m_sProfileId
			|| expected.m_sDisplayName != actual.m_sDisplayName)
		{
			return false;
		}

		if (expected.m_rHead != actual.m_rHead
			|| expected.m_rBody != actual.m_rBody
			|| expected.m_sSelectionPolicyKey
				!= actual.m_sSelectionPolicyKey)
		{
			return false;
		}

		return expected.m_iMenShareAtSelection
				== actual.m_iMenShareAtSelection
			&& expected.m_iWomenShareAtSelection
				== actual.m_iWomenShareAtSelection;
	}

	protected bool OverwriteWithOppositeGender(
		IEntity character,
		OPZO_BodyIdentityGender selectedGender)
	{
		ResourceName head;
		ResourceName body;
		if (selectedGender == OPZO_BodyIdentityGender.WOMEN)
		{
			head = "{24644218743CDFBD}Prefabs/Characters/Heads/Head_White_09.et";
			body = "{0023F898C0FF18AA}Prefabs/Characters/Basebody/CharacterBasebody.et";
		}
		else
		{
			head = "{96A45241F33F5918}Prefabs/Characters/Heads/OPZO_Head_Natasha.et";
			body = "{2C6A624FB6425F25}Prefabs/Characters/Basebody/OPZO_Basebody_Natasha.et";
		}

		SCR_CharacterIdentityComponent component = SCR_CharacterIdentityComponent.Cast(
			character.FindComponent(SCR_CharacterIdentityComponent)
		);
		if (!component)
			return false;

		Identity identity = component.GetIdentity();
		if (!identity)
			return false;

		VisualIdentity visual = identity.GetVisualIdentity();
		if (!visual)
			return false;

		visual.SetHead(head);
		visual.SetBody(body);
		identity.SetVisualIdentity(visual);
		component.SetIdentity(identity);
		component.CommitChanges();
		return true;
	}

	protected void BeginPrePossessionExpectation(IEntity expectedTarget)
	{
		m_ExpectedPrePossessionTarget = expectedTarget;
		m_bPrePossessionObserved = false;
		m_bPrePossessionApplied = false;
	}

	protected void OnPrePossessionForValidation(
		int playerId,
		IEntity controlledEntity,
		IEntity mainEntity,
		bool isPossessing)
	{
		IEntity target = controlledEntity;
		if (!isPossessing)
			target = mainEntity;

		if (playerId != m_iLivePlayerId
			|| !m_ExpectedPrePossessionTarget
			|| target != m_ExpectedPrePossessionTarget)
			return;

		m_bPrePossessionObserved = true;
		OPZO_BodyIdentityComponent service = OPZO_BodyIdentityComponent.GetInstance();
		string currentStableBiIdentityId =
			ResolveBoundPlayerIdentityForTesting(playerId);
		if (service
			&& !currentStableBiIdentityId.IsEmpty()
			&& (currentStableBiIdentityId == m_sStableBiIdentityId
				|| IsLocalSessionIdentityId(m_sStableBiIdentityId))
			&& service.GetIdentity(currentStableBiIdentityId))
		{
			m_sStableBiIdentityId = currentStableBiIdentityId;
		}

		array<string> errors;
		m_bPrePossessionApplied = service
			&& service.ValidateAppliedIdentityForTesting(
				m_sStableBiIdentityId,
				target,
				errors
			);

		if (!m_bPrePossessionApplied && errors)
		{
			foreach (string error : errors)
				PrintFormat("OnePointZeroOne Validation: detail='%1'", error, level: LogLevel.ERROR);
		}

		m_ExpectedPrePossessionTarget = null;
	}

	protected void PlaceOnSurface(IEntity character)
	{
		BaseWorld world = GetGame().GetWorld();
		vector origin = character.GetOrigin();
		origin[1] = world.GetSurfaceY(origin[0], origin[2]) + 0.05;
		character.SetOrigin(origin);
	}

	protected void PrepareVisualSubject(IEntity character)
	{
		BaseWorld world = GetGame().GetWorld();
		vector origin = "129 0 130";
		origin[1] = world.GetSurfaceY(origin[0], origin[2]) + 0.05;
		character.SetOrigin(origin);
		character.SetYawPitchRoll("180 0 0");
	}

	protected void StageVisualSpare(IEntity character)
	{
		if (!character)
			return;

		BaseWorld world = GetGame().GetWorld();
		// Park inactive fixture bodies far beyond every evidence-camera frame.
		vector origin = "192 0 192";
		origin[1] = world.GetSurfaceY(origin[0], origin[2]) + 0.05;
		character.SetOrigin(origin);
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
				PrintFormat("OnePointZeroOne Validation: detail='%1'", error, level: LogLevel.ERROR);
		}

		Fail(reason);
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		PrintFormat(
			"OnePointZeroOne Validation: FAIL reason='%1'",
			reason,
			level: LogLevel.ERROR
		);
	}
}
