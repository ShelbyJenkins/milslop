// Optional test-world component. Ordinary game modes do not include it.
[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Human respawn and faction integration exercises. Add only to a test game mode.")]
class MS_DeploymentValidationComponentClass : SCR_BaseGameModeComponentClass {}

class MS_DeploymentValidationComponent : SCR_BaseGameModeComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Kill the first deployed human after 30 seconds and verify its respawn.", category: "Deployment validation")]
	protected bool m_bExerciseRespawn;

	[Attribute("0", UIWidgets.CheckBox, "Request an alternate faction, inject a controller mismatch, and verify repair. Requires multiple participating factions.", category: "Deployment validation")]
	protected bool m_bValidateFactionIntegration;

	protected MS_RosterPreparation m_RosterPreparation;
	protected static const int MS_RESPAWN_VALIDATION_KILL_DELAY_MS = 30000;
	protected static const int MS_FACTION_VALIDATION_RETRY_MS = 250;
	protected static const int MS_FACTION_VALIDATION_MAX_ATTEMPTS = 80;
	protected int m_iFactionIntegrationValidationWaitAttempts;
	protected bool m_bRespawnValidationKillScheduled;
	protected bool m_bRespawnValidationKillIssued;
	protected bool m_bFactionIntegrationValidationScheduled;
	protected int m_iRespawnValidationPlayerId;
	protected PlayerController m_RespawnValidationController;
	protected int m_iFactionValidationPlayerId;
	protected PlayerController m_FactionValidationController;

	void Initialize(MS_RosterPreparation rosterPreparation)
	{
		m_RosterPreparation = rosterPreparation;
	}

	bool ExercisesRespawn() { return m_bExerciseRespawn; }

	void CancelAll()
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(IssueHumanRespawnValidationKill);
			GetGame().GetCallqueue().Remove(RunSaltLineFactionRequestValidation);
			GetGame().GetCallqueue().Remove(VerifySaltLineFactionRequestRejected);
			GetGame().GetCallqueue().Remove(VerifySaltLineFactionRepair);
		}
		m_bRespawnValidationKillScheduled = false;
		m_bRespawnValidationKillIssued = false;
		m_iRespawnValidationPlayerId = 0;
		m_RespawnValidationController = null;
		m_iFactionIntegrationValidationWaitAttempts = 0;
		m_bFactionIntegrationValidationScheduled = false;
		m_iFactionValidationPlayerId = 0;
		m_FactionValidationController = null;
	}

	override void OnGameEnd()
	{
		CancelAll();
		super.OnGameEnd();
	}

	void OnHumanMaterialized(int playerId, IEntity character, FactionKey factionKey, VDEP_SpawnResult result, int spawnCount)
	{
		if (m_bExerciseRespawn
			&& spawnCount == 1
			&& !m_bRespawnValidationKillScheduled)
		{
			m_bRespawnValidationKillScheduled = true;
			m_iRespawnValidationPlayerId = playerId;
			m_RespawnValidationController = GetGame().GetPlayerManager().GetPlayerController(playerId);
			PrintFormat(
				"MS_RESPAWN_VALIDATION checkpoint=human_subject_selected result=PASS playerId=%1 faction=%2 position=%3 killDelayMs=%4",
				playerId,
				factionKey,
				result.m_vPosition,
				MS_RESPAWN_VALIDATION_KILL_DELAY_MS
			);
			GetGame().GetCallqueue().CallLater(
				IssueHumanRespawnValidationKill,
				MS_RESPAWN_VALIDATION_KILL_DELAY_MS,
				false,
				playerId,
				character,
				m_RespawnValidationController
			);
		}
		else if (m_bExerciseRespawn
			&& m_bRespawnValidationKillIssued
			&& playerId == m_iRespawnValidationPlayerId
			&& IsCurrentCallbackPlayer(playerId, m_RespawnValidationController)
			&& spawnCount > 1)
		{
			PrintFormat(
				"MS_RESPAWN_VALIDATION checkpoint=human_respawned result=PASS playerId=%1 faction=%2 spawnCount=%3 position=%4 enemySafety=%5 positionSource=%6 playZoneInside=%7",
				playerId,
				factionKey,
				spawnCount,
				result.m_vPosition,
				typename.EnumToString(VDEP_EEnemySafetyTier, result.m_eEnemySafety),
				typename.EnumToString(VDEP_ESpawnPositionSource, result.m_ePositionSource),
				true
			);
		}
	}

	void OnHumanPlacementVerified(int playerId, int spawnCount, bool placed, vector expectedPosition, vector actualPosition, float horizontalError, bool inside, LogLevel logLevel)
	{
		if (m_bExerciseRespawn
			&& m_bRespawnValidationKillIssued
			&& playerId == m_iRespawnValidationPlayerId
			&& IsCurrentCallbackPlayer(playerId, m_RespawnValidationController)
			&& spawnCount > 1)
		{
			PrintFormat(
				"MS_RESPAWN_VALIDATION checkpoint=human_respawn_verified result=%1 playerId=%2 spawnCount=%3 expected=%4 actual=%5 horizontalError=%6 playZoneInside=%7",
				placed,
				playerId,
				spawnCount,
				expectedPosition,
				actualPosition,
				horizontalError,
				inside,
				level: logLevel
			);
		}
	}

	protected bool IsCurrentCallbackPlayer(int playerId, PlayerController controller)
	{
		return playerId > 0 && controller && GetGame()
			&& GetGame().GetPlayerManager()
			&& GetGame().GetPlayerManager().GetPlayerController(playerId) == controller;
	}

	protected void IssueHumanRespawnValidationKill(
		int playerId,
		IEntity entity,
		PlayerController controller)
	{
		if (playerId != m_iRespawnValidationPlayerId
			|| controller != m_RespawnValidationController
			|| !IsCurrentCallbackPlayer(playerId, controller))
		{
			return;
		}
		IEntity scheduledEntity = entity;
		if ((!entity || entity.IsDeleted()) && GetGame())
		{
			PlayerManager playerManager = GetGame().GetPlayerManager();
			if (playerManager)
				entity = playerManager.GetPlayerControlledEntity(playerId);
		}

		if (!entity || entity.IsDeleted())
		{
			PrintFormat(
				"MS_RESPAWN_VALIDATION checkpoint=human_kill_command result=FAIL reason=entity_missing playerId=%1 scheduledEntity=%2",
				playerId,
				scheduledEntity,
				level: LogLevel.ERROR
			);
			return;
		}

		if (entity != scheduledEntity)
		{
			PrintFormat(
				"MS_RESPAWN_VALIDATION checkpoint=human_kill_target result=PASS playerId=%1 scheduledEntity=%2 currentEntity=%3 reason=round_start_body_replaced",
				playerId,
				scheduledEntity,
				entity
			);
		}

		SCR_CharacterDamageManagerComponent damageManager =
			SCR_CharacterDamageManagerComponent.Cast(
				SCR_DamageManagerComponent.GetDamageManager(entity)
			);
		HitZone defaultHitZone;
		if (damageManager)
			defaultHitZone = damageManager.GetDefaultHitZone();

		if (!defaultHitZone || defaultHitZone.IsProxy())
		{
			Print(
				"MS_RESPAWN_VALIDATION checkpoint=human_kill_command result=FAIL reason=no_authority_hit_zone",
				LogLevel.ERROR
			);
			return;
		}

		m_bRespawnValidationKillIssued = true;
		PrintFormat(
			"MS_RESPAWN_VALIDATION checkpoint=human_kill_command result=ISSUED command=defaultHitZone.SetHealth(0) playerId=%1 position=%2 healthBefore=%3",
			playerId,
			entity.GetOrigin(),
			defaultHitZone.GetHealth()
		);
		defaultHitZone.SetHealth(0);
	}

	protected bool IsCurrentFactionValidationSubject(int playerId, PlayerController controller)
	{
		return playerId == m_iFactionValidationPlayerId
			&& controller == m_FactionValidationController
			&& IsCurrentCallbackPlayer(playerId, controller);
	}

	protected void RunSaltLineFactionRequestValidation(
		int playerId,
		PlayerController controller,
		FactionKey expectedFactionKey)
	{
		if (!IsCurrentFactionValidationSubject(playerId, controller))
			return;
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		string teamKey = SL_TeamKey.UNASSIGNED;
		if (saltLine)
			teamKey = saltLine.GetAssignedTeam(playerId);

		if (!saltLine || teamKey.IsEmpty())
		{
			m_iFactionIntegrationValidationWaitAttempts++;
			if (GetGame()
				&& m_iFactionIntegrationValidationWaitAttempts
					< MS_FACTION_VALIDATION_MAX_ATTEMPTS)
			{
				GetGame().GetCallqueue().CallLater(
					RunSaltLineFactionRequestValidation,
					MS_FACTION_VALIDATION_RETRY_MS,
					false,
					playerId,
					controller,
					expectedFactionKey
				);
				return;
			}

			PrintFormat(
				"MS_FACTION_INTEGRATION_VALIDATION checkpoint=request result=FAIL playerId=%1 reason=committed_assignment_unavailable attempts=%2",
				playerId,
				m_iFactionIntegrationValidationWaitAttempts,
				level: LogLevel.ERROR
			);
			return;
		}

		expectedFactionKey = m_RosterPreparation.GetFactionKeyForSaltLineTeam(teamKey);
		if (expectedFactionKey.IsEmpty())
		{
			PrintFormat(
				"MS_FACTION_INTEGRATION_VALIDATION checkpoint=request result=FAIL playerId=%1 teamKey=%2 reason=committed_faction_unavailable",
				playerId,
				teamKey,
				level: LogLevel.ERROR
			);
			return;
		}
		m_iFactionIntegrationValidationWaitAttempts = 0;

		SCR_PlayerFactionAffiliationComponent affiliation;
		if (controller)
		{
			affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				controller.FindComponent(SCR_PlayerFactionAffiliationComponent)
			);
		}

		FactionKey alternateFactionKey;
		foreach (SL_TeamDefinition candidate : saltLine.GetActiveTeamConfig())
		{
			if (candidate && candidate.enabled && candidate.teamKey != expectedFactionKey)
			{
				alternateFactionKey = candidate.teamKey;
				break;
			}
		}
		Faction alternateFaction = GetGame().GetFactionManager().GetFactionByKey(
			alternateFactionKey
		);
		if (!affiliation || !alternateFaction)
		{
			PrintFormat(
				"MS_FACTION_INTEGRATION_VALIDATION checkpoint=request result=FAIL playerId=%1 expected=%2 alternate=%3 reason=fixture_unavailable",
				playerId,
				expectedFactionKey,
				alternateFactionKey,
				level: LogLevel.ERROR
			);
			return;
		}

		SL_FactionIntegrationComponent integration =
			SL_FactionIntegrationComponent.GetInstance();
		bool serverBoundaryRejected = integration
			&& integration.RejectClientFactionRequest(affiliation, alternateFaction);
		affiliation.RequestFaction(alternateFaction);
		PrintFormat(
			"MS_FACTION_INTEGRATION_VALIDATION checkpoint=request result=ISSUED playerId=%1 expected=%2 requested=%3 serverBoundaryRejected=%4",
			playerId,
			expectedFactionKey,
			alternateFactionKey,
			serverBoundaryRejected
		);
		GetGame().GetCallqueue().CallLater(
			VerifySaltLineFactionRequestRejected,
			250,
			false,
			playerId,
			controller,
			expectedFactionKey,
			alternateFactionKey
		);
	}

	protected void VerifySaltLineFactionRequestRejected(
		int playerId,
		PlayerController controller,
		FactionKey expectedFactionKey,
		FactionKey alternateFactionKey)
	{
		if (!IsCurrentFactionValidationSubject(playerId, controller))
			return;
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		SCR_PlayerFactionAffiliationComponent affiliation;
		if (controller)
		{
			affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				controller.FindComponent(SCR_PlayerFactionAffiliationComponent)
			);
		}

		string teamKey;
		if (saltLine)
			teamKey = saltLine.GetAssignedTeam(playerId);
		FactionKey actualFactionKey = "<none>";
		if (affiliation)
			actualFactionKey = affiliation.GetAffiliatedFactionKey();
		bool requestRejected = affiliation
			&& actualFactionKey == expectedFactionKey
			&& m_RosterPreparation.GetFactionKeyForSaltLineTeam(teamKey) == expectedFactionKey;
		LogLevel resultLevel = LogLevel.NORMAL;
		if (!requestRejected)
			resultLevel = LogLevel.ERROR;
		PrintFormat(
			"MS_FACTION_INTEGRATION_VALIDATION checkpoint=request_rejected result=%1 playerId=%2 teamKey=%3 expected=%4 requested=%5 actual=%6",
			requestRejected,
			playerId,
			teamKey,
			expectedFactionKey,
			alternateFactionKey,
			actualFactionKey,
			level: resultLevel
		);
		if (!requestRejected)
			return;

		Faction alternateFaction = GetGame().GetFactionManager().GetFactionByKey(
			alternateFactionKey
		);
		bool mismatchInjected = affiliation.SetFaction_S(alternateFaction);
		PrintFormat(
			"MS_FACTION_INTEGRATION_VALIDATION checkpoint=controller_mismatch result=ISSUED playerId=%1 expected=%2 injected=%3 setterAccepted=%4",
			playerId,
			expectedFactionKey,
			alternateFactionKey,
			mismatchInjected
		);
		GetGame().GetCallqueue().CallLater(
			VerifySaltLineFactionRepair,
			250,
			false,
			playerId,
			controller,
			expectedFactionKey,
			alternateFactionKey
		);
	}

	protected void VerifySaltLineFactionRepair(
		int playerId,
		PlayerController controller,
		FactionKey expectedFactionKey,
		FactionKey injectedFactionKey)
	{
		if (!IsCurrentFactionValidationSubject(playerId, controller))
			return;
		SCR_PlayerFactionAffiliationComponent affiliation;
		if (controller)
		{
			affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				controller.FindComponent(SCR_PlayerFactionAffiliationComponent)
			);
		}

		bool repaired = affiliation
			&& affiliation.GetAffiliatedFactionKey() == expectedFactionKey;
		FactionKey actualFactionKey = "<none>";
		if (affiliation)
			actualFactionKey = affiliation.GetAffiliatedFactionKey();
		LogLevel resultLevel = LogLevel.NORMAL;
		if (!repaired)
			resultLevel = LogLevel.ERROR;
		PrintFormat(
			"MS_FACTION_INTEGRATION_VALIDATION checkpoint=controller_repair result=%1 playerId=%2 expected=%3 injected=%4 actual=%5",
			repaired,
			playerId,
			expectedFactionKey,
			injectedFactionKey,
			actualFactionKey,
			level: resultLevel
		);
	}

	void CancelPlayerValidationCallbacks(int playerId)
	{
		if (playerId == m_iRespawnValidationPlayerId)
		{
			m_iRespawnValidationPlayerId = 0;
			m_RespawnValidationController = null;
			m_bRespawnValidationKillScheduled = false;
			m_bRespawnValidationKillIssued = false;
			if (GetGame())
				GetGame().GetCallqueue().Remove(IssueHumanRespawnValidationKill);
		}
		if (playerId == m_iFactionValidationPlayerId)
		{
			m_iFactionValidationPlayerId = 0;
			m_FactionValidationController = null;
			m_bFactionIntegrationValidationScheduled = false;
			m_iFactionIntegrationValidationWaitAttempts = 0;
			if (GetGame())
			{
				GetGame().GetCallqueue().Remove(RunSaltLineFactionRequestValidation);
				GetGame().GetCallqueue().Remove(VerifySaltLineFactionRequestRejected);
				GetGame().GetCallqueue().Remove(VerifySaltLineFactionRepair);
			}
		}
	}

	void ScheduleFactionIntegrationValidation(int playerId, FactionKey factionKey)
	{
		if (m_bValidateFactionIntegration
			&& !m_bFactionIntegrationValidationScheduled)
		{
			m_bFactionIntegrationValidationScheduled = true;
			m_iFactionIntegrationValidationWaitAttempts = 0;
			m_iFactionValidationPlayerId = playerId;
			m_FactionValidationController = GetGame().GetPlayerManager().GetPlayerController(playerId);
			GetGame().GetCallqueue().CallLater(
				RunSaltLineFactionRequestValidation,
				1500,
				false,
				playerId,
				m_FactionValidationController,
				factionKey
			);
		}
	}
}
