enum SL_FactionUIEntryPolicy
{
	SL_FACTION_UI_HIDE = 0,
	SL_FACTION_UI_REDIRECT = 1
}

void SL_CommittedAssignmentInvokerMethod(
	int playerId,
	string teamKey,
	string resolutionStep,
	int requestId
);
typedef func SL_CommittedAssignmentInvokerMethod;
typedef ScriptInvokerBase<SL_CommittedAssignmentInvokerMethod> SL_CommittedAssignmentInvoker;

[ComponentEditorProps(category: "GameScripted/SaltLine/Adapters", description: "Optional consumer-configured faction mapping, faction and player-group lockdown, and lifecycle reconciliation adapter.")]
class SL_FactionIntegrationComponentClass : SCR_BaseGameModeComponentClass
{
}

class SL_FactionIntegrationComponent : SCR_BaseGameModeComponent
{
	protected static const int SL_MIN_RECONCILIATION_INTERVAL_MS = 250;
	protected static const int SL_MIN_SELECTION_INTERVAL_MS = 100;
	protected static const int SL_FACTION_REJECTION_COALESCE_MS = 1000;

	protected static SL_FactionIntegrationComponent s_Instance;

	[Attribute("1", UIWidgets.CheckBox, "Enable the consumer-owned faction integration.", category: "SaltLine/Faction Integration")]
	protected bool m_bEnabled;

	[Attribute("0", UIWidgets.ComboBox, "Vanilla faction-selection presentation policy.", enumType: SL_FactionUIEntryPolicy, category: "SaltLine/Faction Integration")]
	protected SL_FactionUIEntryPolicy m_eUIEntryPolicy;

	[Attribute("0", UIWidgets.CheckBox, "Use Salt Line's team-assignment screen when Redirect is selected. A consumer can leave this disabled and invoke its own screen.", category: "SaltLine/Faction Integration")]
	protected bool m_bUseDefaultSelectionScreen;

	[Attribute("0", UIWidgets.CheckBox, "Disable base-game playable-group menus and player-initiated group management. Consumer-owned AI groups remain available.", category: "SaltLine/Player Groups")]
	protected bool m_bDisablePlayerGroupManagement;

	[Attribute("1", UIWidgets.CheckBox, "Accept authoritative team-assignment requests while the selection window is open.", category: "SaltLine/Faction Integration")]
	protected bool m_bSelectionWindowOpen;

	[Attribute("250", UIWidgets.EditBox, "Minimum milliseconds between new team-assignment requests from one player.", "100 10000 50", category: "SaltLine/Faction Integration")]
	protected int m_iMinimumSelectionRequestIntervalMs;

	[Attribute("15000", UIWidgets.EditBox, "Default team-selection screen timeout. Timeout or close requests Auto-assign and waits for approval.", "1000 120000 500", category: "SaltLine/Faction Integration")]
	protected int m_iSelectionScreenTimeoutMs;

	[Attribute("2000", UIWidgets.EditBox, "Bounded authoritative reconciliation interval in milliseconds.", "250 30000 250", category: "SaltLine/Faction Integration")]
	protected int m_iReconciliationIntervalMs;

	protected bool m_bIsProxy;
	protected bool m_bConfigurationReady;
	protected ref map<int, SCR_PlayerFactionAffiliationComponent> m_mBoundAffiliations = new map<int, SCR_PlayerFactionAffiliationComponent>();
	protected ref map<int, WorldTimestamp> m_mLastSelectionRequest = new map<int, WorldTimestamp>();
	protected ref map<int, ref SL_TeamAssignmentResult> m_mLastSelectionResults = new map<int, ref SL_TeamAssignmentResult>();
	protected ref map<int, WorldTimestamp> m_mLastFactionRejectionLog = new map<int, WorldTimestamp>();
	protected ref map<int, int> m_mSuppressedFactionRejections = new map<int, int>();
	protected ref array<int> m_aPendingFactionRepairs = {};
	protected ref SL_CommittedAssignmentInvoker m_OnCommittedAssignment;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
		s_Instance = this;
		if (GetGameMode())
			GetGameMode().GetOnPlayerSpawned().Insert(OnPlayerSpawned);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!m_bEnabled || m_bIsProxy)
			return;

		GetGame().GetCallqueue().CallLater(InitializeAuthority, 0, false);
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		Shutdown();
		super.OnGameModeEnd(data);
	}

	override void OnPlayerConnected(int playerId)
	{
		super.OnPlayerConnected(playerId);
		if (m_bEnabled && !m_bIsProxy)
			GetGame().GetCallqueue().CallLater(BindPlayerAffiliation, 0, false, playerId);
	}

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		if (!m_bIsProxy)
		{
			FlushFactionRejectionSuppression(playerId, "disconnect");
			UnbindPlayerAffiliation(playerId);
			m_mLastSelectionRequest.Remove(playerId);
			m_mLastSelectionResults.Remove(playerId);
		}

		super.OnPlayerDisconnected(playerId, cause, timeout);
	}

	// The native faction manager runs before game-mode component disconnects.
	// Unsubscribe before clearing so the committed assignment is not repaired.
	void ClearPlayerFactionOnDisconnect(int playerId)
	{
		if (!m_bEnabled || m_bIsProxy)
			return;

		UnbindPlayerAffiliation(playerId);
		PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(playerId);
		if (!controller)
			return;

		SCR_PlayerFactionAffiliationComponent affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
			controller.FindComponent(SCR_PlayerFactionAffiliationComponent));
		if (affiliation && affiliation.GetAffiliatedFaction())
			affiliation.SetFaction_S(null);
	}

	override void OnDelete(IEntity owner)
	{
		Shutdown();
		if (GetGameMode())
			GetGameMode().GetOnPlayerSpawned().Remove(OnPlayerSpawned);
		if (s_Instance == this)
			s_Instance = null;

		super.OnDelete(owner);
	}

	static SL_FactionIntegrationComponent GetInstance()
	{
		return s_Instance;
	}

	bool IsEnabled()
	{
		return m_bEnabled;
	}

	bool IsPlayerGroupManagementDisabled()
	{
		return m_bEnabled && m_bDisablePlayerGroupManagement;
	}

	bool IsConfigurationReady()
	{
		return m_bConfigurationReady;
	}

	SL_FactionUIEntryPolicy GetUIEntryPolicy()
	{
		return m_eUIEntryPolicy;
	}

	int GetSelectionScreenTimeoutMs()
	{
		return Math.Max(m_iSelectionScreenTimeoutMs, 1000);
	}

	bool SetSelectionWindowOpen(bool isOpen)
	{
		if (!m_bEnabled || m_bIsProxy)
			return false;

		m_bSelectionWindowOpen = isOpen;
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (saltLine && saltLine.IsServerAuthoritative())
			saltLine.SetSelectionWindowOpen(isOpen && m_bConfigurationReady);
		return true;
	}

	SL_CommittedAssignmentInvoker GetOnCommittedAssignment()
	{
		if (!m_OnCommittedAssignment)
			m_OnCommittedAssignment = new SL_CommittedAssignmentInvoker();

		return m_OnCommittedAssignment;
	}

	bool OpenSelectionScreen()
	{
		if (!m_bEnabled || m_eUIEntryPolicy != SL_FactionUIEntryPolicy.SL_FACTION_UI_REDIRECT)
			return false;

		if (!m_bUseDefaultSelectionScreen)
		{
			Print("SaltLine Faction UI: redirect requested but the consumer has not enabled the default screen", LogLevel.ERROR);
			return false;
		}

		return SL_TeamSelectionScreen.Open();
	}

	// Called only from the RPC hosted by the requesting player's own affiliation
	// component. playerId is derived from component ownership and is never part
	// of the client payload.
	void HandleTeamAssignmentRequest(int playerId, string requestedTeamKey, int requestId)
	{
		SCR_PlayerFactionAffiliationComponent affiliation = BindPlayerAffiliation(playerId);
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		SL_TeamAssignmentResult cached;
		if (m_mLastSelectionResults.Find(playerId, cached) && cached)
		{
			if (requestId == cached.requestId
				&& requestedTeamKey == cached.requestedTeamKey)
			{
				SendTeamAssignmentResult(affiliation, cached);
				return;
			}
			if (requestId <= cached.requestId)
			{
				SendUncachedRejection(
					affiliation,
					requestId,
					requestedTeamKey,
					SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INVALID_REQUEST,
					saltLine
				);
				return;
			}
		}

		int decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INVALID_REQUEST;
		SL_RosterEntry entry;
		int beforeHuman;
		int hardLimit;
		bool wasAlreadyAssigned;
		if (saltLine && !requestedTeamKey.IsEmpty())
		{
			beforeHuman = saltLine.GetAssignedHumanCount(requestedTeamKey);
			array<ref SL_TeamDefinition> teams = saltLine.GetActiveTeamConfig();
			SL_TeamDefinition requestedTeam = SL_TeamMath.FindTeam(teams, requestedTeamKey);
			if (requestedTeam)
				hardLimit = requestedTeam.hardLimit;
			wasAlreadyAssigned = !saltLine.GetAssignedTeam(playerId).IsEmpty();
		}

		if (requestId <= 0)
		{
			decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INVALID_REQUEST;
		}
		else if (!m_bEnabled || m_bIsProxy || !m_bConfigurationReady)
		{
			decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INTEGRATION;
		}
		else if (!m_bSelectionWindowOpen)
		{
			decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_SELECTION_CLOSED;
		}
		else if (!saltLine || !saltLine.IsServerAuthoritative())
		{
			decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INTEGRATION;
		}
		else if (!saltLine.HasConnector(playerId) || !saltLine.IsConnectorEligible(playerId))
		{
			decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INELIGIBLE;
		}
		else
		{
			WorldTimestamp now = GetOperationTimestamp();
			int minimumInterval = Math.Max(
				m_iMinimumSelectionRequestIntervalMs,
				SL_MIN_SELECTION_INTERVAL_MS
			);
			if (m_mLastSelectionRequest.Contains(playerId)
				&& now.DiffMilliseconds(m_mLastSelectionRequest.Get(playerId)) < minimumInterval)
			{
				decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_RATE_LIMIT;
			}
			else if (!CanApplyTeamAssignment(playerId, requestedTeamKey))
			{
				decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INTEGRATION;
			}
			else
			{
				m_mLastSelectionRequest.Set(playerId, now);
				if (requestedTeamKey == SL_TeamKey.UNASSIGNED)
					entry = saltLine.AssignSingle(playerId);
				else
					entry = saltLine.AssignSingleExact(playerId, requestedTeamKey);

				decision = GetDecisionForRosterEntry(entry, requestedTeamKey);
				bool acceptedEntry = decision == SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_ACCEPTED_EXACT
					|| decision == SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_ACCEPTED_AUTO;
				bool existingExactAssignment = entry
					&& entry.resolutionStep == "explicit-selection-existing";
				if (acceptedEntry && entry && !existingExactAssignment)
				{
					bool assignmentApplied = ApplyCommittedAssignment(
						playerId,
						"selection-request"
					);
					if (!assignmentApplied)
					{
						if (!wasAlreadyAssigned)
							saltLine.RollbackSingleAssignment(
								playerId,
								entry.teamKey,
								entry.resolutionStep
							);
						entry = null;
						decision = SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INTEGRATION;
					}
					else
					{
						if (m_OnCommittedAssignment)
						{
							m_OnCommittedAssignment.Invoke(
								playerId,
								entry.teamKey,
								entry.resolutionStep,
								requestId
							);
						}
						saltLine.FinalizeSingleAssignment(playerId, entry.teamKey);
					}
				}
				else if (acceptedEntry && existingExactAssignment)
				{
					saltLine.FinalizeSingleAssignment(playerId, entry.teamKey);
				}
			}
		}

		string assignedTeamKey = SL_TeamKey.UNASSIGNED;
		if (entry && !entry.teamKey.IsEmpty())
			assignedTeamKey = entry.teamKey;
		bool accepted = decision == SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_ACCEPTED_EXACT
			|| decision == SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_ACCEPTED_AUTO;
		int displayRevision;
		int afterHuman = beforeHuman;
		if (saltLine)
		{
			displayRevision = saltLine.GetTeamDisplayRevision();
			if (!requestedTeamKey.IsEmpty())
				afterHuman = saltLine.GetAssignedHumanCount(requestedTeamKey);
		}

		SL_TeamAssignmentResult result = new SL_TeamAssignmentResult();
		result.Set(
			requestId,
			accepted,
			requestedTeamKey,
			assignedTeamKey,
			decision,
			displayRevision
		);
		if (requestId > 0)
			m_mLastSelectionResults.Set(playerId, result.CreateRuntimeCopy());

		PrintFormat(
			"SL_SELECTION event=decision playerId=%1 requestId=%2 accepted=%3 assignedTeamKey=%4 reason=%5 beforeHuman=%6 afterHuman=%7 hardLimit=%8 displayRevision=%9",
			playerId,
			requestId,
			accepted,
			assignedTeamKey,
			decision,
			beforeHuman,
			afterHuman,
			hardLimit,
			displayRevision,
			level: LogLevel.DEBUG
		);
		SendTeamAssignmentResult(affiliation, result);
	}

	bool ApplyCommittedAssignment(
		int playerId,
		string trigger = "assignment-commit",
		bool applyControlledCharacter = true)
	{
		if (!m_bEnabled || m_bIsProxy || !m_bConfigurationReady)
			return false;

		return ApplyCommittedAssignmentTransaction(
			playerId,
			trigger,
			applyControlledCharacter
		);
	}

	protected bool CanApplyTeamAssignment(int playerId, string requestedTeamKey)
	{
		if (!BindPlayerAffiliation(playerId))
			return false;

		if (requestedTeamKey == SL_TeamKey.UNASSIGNED)
			return true;

		FactionKey expectedKey = GetFactionKeyForTeam(requestedTeamKey);
		FactionManager factionManager = GetGame().GetFactionManager();
		if (expectedKey.IsEmpty() || !factionManager)
			return false;

		return factionManager.GetFactionByKey(expectedKey) != null;
	}

	protected int GetDecisionForRosterEntry(SL_RosterEntry entry, string requestedTeamKey)
	{
		if (!entry)
			return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INTEGRATION;
		if (entry.resolutionStep == "already-assigned")
			return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_ALREADY_ASSIGNED;

		if (!entry.teamKey.IsEmpty())
		{
			if (requestedTeamKey == SL_TeamKey.UNASSIGNED)
				return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_ACCEPTED_AUTO;
			if (entry.teamKey == requestedTeamKey)
				return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_ACCEPTED_EXACT;
			return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INVALID_REQUEST;
		}

		if (entry.resolutionStep == "requested-team-full")
			return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_FULL;
		if (entry.resolutionStep == "ineligible" || entry.resolutionStep == "connector-missing")
			return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INELIGIBLE;
		return SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_INVALID_REQUEST;
	}

	protected void SendUncachedRejection(
		SCR_PlayerFactionAffiliationComponent affiliation,
		int requestId,
		string requestedTeamKey,
		int decision,
		SL_TeamSelectionComponent saltLine)
	{
		int displayRevision;
		if (saltLine)
			displayRevision = saltLine.GetTeamDisplayRevision();

		SL_TeamAssignmentResult result = new SL_TeamAssignmentResult();
		result.Set(
			requestId,
			false,
			requestedTeamKey,
			SL_TeamKey.UNASSIGNED,
			decision,
			displayRevision
		);
		SendTeamAssignmentResult(affiliation, result);
	}

	protected void SendTeamAssignmentResult(
		SCR_PlayerFactionAffiliationComponent affiliation,
		SL_TeamAssignmentResult result)
	{
		if (!affiliation || !result)
		{
			Print("SL_SELECTION event=result-send reason=affiliation-unavailable", LogLevel.ERROR);
			return;
		}

		affiliation.SL_SendTeamAssignmentResult(
			result.requestId,
			result.accepted,
			result.requestedTeamKey,
			result.assignedTeamKey,
			result.decisionReason,
			result.displayRevision
		);
	}

	protected bool ApplyCommittedAssignmentTransaction(
		int playerId,
		string trigger,
		bool applyControlledCharacter)
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine)
			return false;

		string teamKey = saltLine.GetAssignedTeam(playerId);
		FactionKey expectedKey = GetFactionKeyForTeam(teamKey);
		FactionManager factionManager = GetGame().GetFactionManager();
		Faction expectedFaction;
		if (factionManager)
			expectedFaction = factionManager.GetFactionByKey(expectedKey);
		SCR_PlayerFactionAffiliationComponent controllerAffiliation = BindPlayerAffiliation(playerId);
		if (teamKey.IsEmpty()
			|| !expectedFaction
			|| !controllerAffiliation)
		{
			return false;
		}

		Faction priorControllerFaction = controllerAffiliation.GetAffiliatedFaction();
		bool controllerChanged = priorControllerFaction != expectedFaction;
		if (controllerChanged)
		{
			bool controllerApplied = controllerAffiliation.SetFaction_S(expectedFaction)
				&& controllerAffiliation.GetAffiliatedFaction() == expectedFaction;
			LogInitialApplication(
				playerId,
				teamKey,
				expectedKey,
				GetFactionKey(priorControllerFaction),
				"controller",
				trigger,
				controllerApplied
			);
			if (!controllerApplied)
			{
				if (priorControllerFaction)
					controllerAffiliation.SetFaction_S(priorControllerFaction);
				return false;
			}
		}
		// Some consumers deliberately replace the current body immediately after
		// committing a new roster. Character prefabs cannot reliably change faction
		// while controlled, so let that consumer commit the controller first and
		// validate the replacement body's authored faction before gameplay begins.
		if (!applyControlledCharacter)
			return true;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity character;
		if (playerManager)
			character = playerManager.GetPlayerControlledEntity(playerId);
		if (!character || character.IsDeleted())
			return true;

		FactionAffiliationComponent characterAffiliation = FactionAffiliationComponent.Cast(
			character.FindComponent(FactionAffiliationComponent)
		);
		if (!characterAffiliation)
		{
			if (controllerChanged && priorControllerFaction)
				controllerAffiliation.SetFaction_S(priorControllerFaction);
			return false;
		}

		Faction priorCharacterFaction = characterAffiliation.GetAffiliatedFaction();
		if (priorCharacterFaction == expectedFaction)
			return true;

		SCR_FactionAffiliationComponent.SetFaction(character, expectedFaction);
		bool characterApplied = characterAffiliation.GetAffiliatedFaction() == expectedFaction;
		LogInitialApplication(
			playerId,
			teamKey,
			expectedKey,
			GetFactionKey(priorCharacterFaction),
			"character",
			trigger,
			characterApplied
		);
		if (characterApplied)
			return true;

		if (priorCharacterFaction)
			SCR_FactionAffiliationComponent.SetFaction(character, priorCharacterFaction);
		if (controllerChanged && priorControllerFaction)
			controllerAffiliation.SetFaction_S(priorControllerFaction);
		return false;
	}

	// Used by the modded vanilla request boundary before CanRequestFaction_S can
	// mutate controller state. Legitimate consumer application calls
	// SetFaction_S directly and never enters this path.
	bool RejectClientFactionRequest(
		SCR_PlayerFactionAffiliationComponent affiliation,
		Faction requestedFaction)
	{
		if (!m_bEnabled || m_bIsProxy || !affiliation)
			return false;

		int playerId = affiliation.GetPlayerId();
		int requestedIndex = -1;
		FactionManager factionManager = GetGame().GetFactionManager();
		if (factionManager && requestedFaction)
			requestedIndex = factionManager.GetFactionIndex(requestedFaction);

		string requestedKey = "<invalid>";
		if (requestedFaction)
			requestedKey = requestedFaction.GetFactionKey();

		string currentKey = GetFactionKey(affiliation.GetAffiliatedFaction());
		string expectedKey = GetExpectedFactionKey(playerId);
		WorldTimestamp now = GetOperationTimestamp();
		if (m_mLastFactionRejectionLog.Contains(playerId)
			&& now.DiffMilliseconds(m_mLastFactionRejectionLog.Get(playerId)) < SL_FACTION_REJECTION_COALESCE_MS)
		{
			int suppressed;
			if (m_mSuppressedFactionRejections.Contains(playerId))
				suppressed = m_mSuppressedFactionRejections.Get(playerId);
			m_mSuppressedFactionRejections.Set(playerId, suppressed + 1);
			return true;
		}

		int suppressedCount;
		if (m_mSuppressedFactionRejections.Contains(playerId))
			suppressedCount = m_mSuppressedFactionRejections.Get(playerId);
		m_mSuppressedFactionRejections.Set(playerId, 0);
		m_mLastFactionRejectionLog.Set(playerId, now);
		PrintFormat(
			"SaltLine Faction Lockdown: rejected client faction request playerId=%1 requestedFactionKey=%2 requestedFactionIndex=%3 currentFactionKey=%4 expectedFactionKey=%5 phase=%6 reason=SaltLine-authoritative-assignment suppressedSinceLast=%7",
			playerId,
			requestedKey,
			requestedIndex,
			currentKey,
			expectedKey,
			GetPhaseDescription(),
			suppressedCount,
			level: LogLevel.ERROR
		);
		return true;
	}

	protected void InitializeAuthority()
	{
		if (!m_bEnabled || m_bIsProxy)
			return;

		string rejectionReason;
		if (!ValidateConfiguration(rejectionReason))
		{
			PrintFormat("SaltLine Faction Integration: configuration rejected reason=%1", rejectionReason, level: LogLevel.ERROR);
			return;
		}

		m_bConfigurationReady = true;
		SL_TeamSelectionComponent.GetInstance().SetSelectionWindowOpen(m_bSelectionWindowOpen);
		ReconcileAllPlayers();
		int interval = Math.Max(m_iReconciliationIntervalMs, SL_MIN_RECONCILIATION_INTERVAL_MS);
		GetGame().GetCallqueue().CallLater(ReconcileAllPlayers, interval, true);
	}

	protected bool ValidateConfiguration(out string rejectionReason)
	{
		rejectionReason = "";
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine || !saltLine.IsServerAuthoritative())
		{
			rejectionReason = "authoritative Salt Line service is unavailable";
			return false;
		}
		array<ref SL_TeamDefinition> teams = saltLine.GetActiveTeamConfig();
		FactionManager factionManager = GetGame().GetFactionManager();
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || !team.enabled)
				continue;
			if (team.teamKey.IsEmpty())
			{
				rejectionReason = "every enabled team requires a faction key";
				return false;
			}
			if (!factionManager || !factionManager.GetFactionByKey(team.teamKey))
			{
				rejectionReason = string.Format("team key references unknown faction key %1", team.teamKey);
				return false;
			}
		}

		return true;
	}

	protected void ReconcileAllPlayers()
	{
		if (!m_bConfigurationReady || m_bIsProxy)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			BindPlayerAffiliation(playerId);
			ReconcilePlayer(playerId, "bounded-reconciliation", false);
		}
	}

	protected bool ReconcilePlayer(int playerId, string trigger, bool firstApplication)
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine)
			return false;

		string teamKey = saltLine.GetAssignedTeam(playerId);
		if (teamKey.IsEmpty())
			return false;

		FactionKey expectedKey = GetFactionKeyForTeam(teamKey);
		Faction expectedFaction = GetGame().GetFactionManager().GetFactionByKey(expectedKey);
		if (!expectedFaction)
		{
			LogRepair(playerId, teamKey, expectedKey, "<missing>", "mapping", trigger, false, "expected faction is unavailable");
			return false;
		}

		bool success = true;
		SCR_PlayerFactionAffiliationComponent controllerAffiliation = BindPlayerAffiliation(playerId);
		if (!controllerAffiliation)
		{
			LogRepair(playerId, teamKey, expectedKey, "<missing>", "controller", trigger, false, "player controller affiliation is unavailable");
			success = false;
		}
		else if (controllerAffiliation.GetAffiliatedFaction() != expectedFaction)
		{
			FactionKey observedKey = GetFactionKey(
				controllerAffiliation.GetAffiliatedFaction()
			);
			bool applied = controllerAffiliation.SetFaction_S(expectedFaction);
			applied = applied && controllerAffiliation.GetAffiliatedFaction() == expectedFaction;
			if (firstApplication)
				LogInitialApplication(playerId, teamKey, expectedKey, observedKey, "controller", trigger, applied);
			else
				LogRepair(playerId, teamKey, expectedKey, observedKey, "controller", trigger, applied, "controller faction diverged from committed assignment");
			success = success && applied;
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		IEntity character;
		if (playerManager)
			character = playerManager.GetPlayerControlledEntity(playerId);
		if (!character || character.IsDeleted())
			return success;

		FactionAffiliationComponent characterAffiliation = FactionAffiliationComponent.Cast(
			character.FindComponent(FactionAffiliationComponent)
		);
		if (!characterAffiliation)
		{
			LogRepair(playerId, teamKey, expectedKey, "<missing>", "character", trigger, false, "character faction affiliation is unavailable");
			return false;
		}

		Faction observedFaction = characterAffiliation.GetAffiliatedFaction();
		if (observedFaction == expectedFaction)
			return success;

		FactionKey observedCharacterKey = GetFactionKey(observedFaction);
		SCR_FactionAffiliationComponent.SetFaction(character, expectedFaction);
		bool characterApplied = characterAffiliation.GetAffiliatedFaction() == expectedFaction;
		if (firstApplication)
			LogInitialApplication(playerId, teamKey, expectedKey, observedCharacterKey, "character", trigger, characterApplied);
		else
			LogRepair(playerId, teamKey, expectedKey, observedCharacterKey, "character", trigger, characterApplied, "character faction diverged from committed assignment");

		return success && characterApplied;
	}

	protected SCR_PlayerFactionAffiliationComponent BindPlayerAffiliation(int playerId)
	{
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return null;

		PlayerController controller = playerManager.GetPlayerController(playerId);
		SCR_PlayerFactionAffiliationComponent affiliation;
		if (controller)
		{
			affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				controller.FindComponent(SCR_PlayerFactionAffiliationComponent)
			);
		}

		SCR_PlayerFactionAffiliationComponent existing;
		if (m_mBoundAffiliations.Find(playerId, existing) && existing == affiliation)
			return affiliation;
		if (existing)
			existing.GetOnPlayerFactionChangedInvoker().Remove(OnObservedPlayerFactionChanged);

		m_mBoundAffiliations.Remove(playerId);
		if (affiliation)
		{
			affiliation.GetOnPlayerFactionChangedInvoker().Insert(OnObservedPlayerFactionChanged);
			m_mBoundAffiliations.Set(playerId, affiliation);
		}

		return affiliation;
	}

	protected void UnbindPlayerAffiliation(int playerId)
	{
		SCR_PlayerFactionAffiliationComponent affiliation;
		if (m_mBoundAffiliations.Find(playerId, affiliation) && affiliation)
			affiliation.GetOnPlayerFactionChangedInvoker().Remove(OnObservedPlayerFactionChanged);
		m_mBoundAffiliations.Remove(playerId);
	}

	protected void OnObservedPlayerFactionChanged(
		SCR_PlayerFactionAffiliationComponent affiliation,
		Faction previous,
		Faction current)
	{
		if (!affiliation || m_bIsProxy || !m_bConfigurationReady)
			return;

		FactionKey expectedKey = GetExpectedFactionKey(affiliation.GetPlayerId());
		if (expectedKey.IsEmpty() || GetFactionKey(current) == expectedKey)
			return;

		int playerId = affiliation.GetPlayerId();
		if (m_aPendingFactionRepairs.Contains(playerId))
			return;

		// ScriptInvoker forbids recursively invoking the same faction-change
		// invoker. Defer the repair until the observed change has unwound.
		m_aPendingFactionRepairs.Insert(playerId);
		GetGame().GetCallqueue().CallLater(
			ReconcileObservedFactionChange,
			0,
			false,
			playerId
		);
	}

	protected void ReconcileObservedFactionChange(int playerId)
	{
		m_aPendingFactionRepairs.RemoveItem(playerId);
		ReconcilePlayer(playerId, "faction-affiliation-change", false);
	}

	protected void OnPlayerSpawned(int playerId, IEntity player)
	{
		if (m_bIsProxy || !m_bConfigurationReady)
			return;

		BindPlayerAffiliation(playerId);
		ReconcilePlayer(playerId, "spawn-or-respawn", true);
	}

	protected FactionKey GetFactionKeyForTeam(string teamKey)
	{
		return teamKey;
	}

	protected FactionKey GetExpectedFactionKey(int playerId)
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine)
			return "";

		string teamKey = saltLine.GetAssignedTeam(playerId);
		if (teamKey.IsEmpty())
			return "";

		return GetFactionKeyForTeam(teamKey);
	}

	protected FactionKey GetFactionKey(Faction faction)
	{
		if (!faction)
			return "<none>";

		return faction.GetFactionKey();
	}

	protected void LogInitialApplication(
		int playerId,
		string teamKey,
		FactionKey expectedKey,
		FactionKey observedKey,
		string objectType,
		string trigger,
		bool succeeded)
	{
		LogLevel level = LogLevel.DEBUG;
		if (!succeeded)
			level = LogLevel.ERROR;
		PrintFormat(
			"SaltLine Faction Integration: assignment application playerId=%1 teamKey=%2 expectedFactionKey=%3 observedFactionKey=%4 objectType=%5 trigger=%6 succeeded=%7",
			playerId,
			teamKey,
			expectedKey,
			observedKey,
			objectType,
			trigger,
			succeeded,
			level: level
		);
	}

	protected void LogRepair(
		int playerId,
		string teamKey,
		FactionKey expectedKey,
		FactionKey observedKey,
		string objectType,
		string trigger,
		bool succeeded,
		string reason)
	{
		PrintFormat(
			"SaltLine Faction Repair: playerId=%1 teamKey=%2 expectedFactionKey=%3 observedFactionKey=%4 objectType=%5 trigger=%6 succeeded=%7 reason=%8",
			playerId,
			teamKey,
			expectedKey,
			observedKey,
			objectType,
			trigger,
			succeeded,
			reason,
			level: LogLevel.ERROR
		);
	}

	protected string GetPhaseDescription()
	{
		string state = "unknown";
		if (GetGameMode())
			state = typename.EnumToString(SCR_EGameModeState, GetGameMode().GetState());

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		bool rosterLocked;
		if (saltLine)
			rosterLocked = saltLine.IsRosterLocked();
		return string.Format("%1/rosterLocked=%2", state, rosterLocked);
	}

	protected WorldTimestamp GetOperationTimestamp()
	{
		BaseWorld world = GetGame().GetWorld();
		if (world)
			return world.GetTimestamp();
		WorldTimestamp zero;
		return zero;
	}

	protected void FlushFactionRejectionSuppression(int playerId, string trigger)
	{
		if (!m_mSuppressedFactionRejections.Contains(playerId))
			return;

		int suppressed = m_mSuppressedFactionRejections.Get(playerId);
		if (suppressed > 0)
		{
			PrintFormat(
				"SaltLine Faction Lockdown: suppressed request summary playerId=%1 suppressed=%2 trigger=%3",
				playerId,
				suppressed,
				trigger,
				level: LogLevel.ERROR
			);
		}
		m_mSuppressedFactionRejections.Remove(playerId);
		m_mLastFactionRejectionLog.Remove(playerId);
	}

	protected void Shutdown()
	{
		if (!GetGame())
			return;

		GetGame().GetCallqueue().Remove(InitializeAuthority);
		GetGame().GetCallqueue().Remove(BindPlayerAffiliation);
		GetGame().GetCallqueue().Remove(ReconcileAllPlayers);
		GetGame().GetCallqueue().Remove(ReconcileObservedFactionChange);
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (saltLine && saltLine.IsServerAuthoritative())
			saltLine.SetSelectionWindowOpen(false);
		m_aPendingFactionRepairs.Clear();
		m_mLastSelectionRequest.Clear();
		m_mLastSelectionResults.Clear();
		array<int> playerIds = {};
		foreach (int playerId, SCR_PlayerFactionAffiliationComponent affiliation : m_mBoundAffiliations)
			playerIds.Insert(playerId);
		foreach (int playerId : playerIds)
		{
			FlushFactionRejectionSuppression(playerId, "shutdown");
			UnbindPlayerAffiliation(playerId);
		}
		m_bConfigurationReady = false;
	}
}
