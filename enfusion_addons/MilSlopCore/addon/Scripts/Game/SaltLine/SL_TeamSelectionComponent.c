[ComponentEditorProps(category: "GameScripted/SaltLine", description: "Standalone server-authoritative generic automatic and geographic team-selection service.")]
class SL_TeamSelectionComponentClass : SCR_BaseGameModeComponentClass
{
}

class SL_TeamSelectionComponent : SCR_BaseGameModeComponent
{
	protected static const int SL_DEFAULT_MAX_TEAMS = 6;
	protected static const int SL_MAX_PROFILE_CONFIG_BYTES = 32768;
	protected static const int SL_MAX_SAMPLES_PER_CONNECTOR = 128;
	protected static const int SL_DEFAULT_MAX_HISTORY_ENTRIES = 16;
	protected static const int SL_MAX_HISTORY_ENTRIES = 128;
	protected static const int SL_MAX_DISPLAY_TEAMS = 6;
	protected static const float SL_GEOGRAPHIC_TIE_EPSILON = 0.001;
	protected static const int SL_IDENTITY_RETRY_INTERVAL_MS = 100;
	protected static const int SL_MAX_IDENTITY_RETRY_ATTEMPTS = 50;
	protected static const int SL_DISPLAY_METADATA_ACK_RETRY_MS = 250;

	protected static SL_TeamSelectionComponent s_Instance;
	protected static int s_iNextConnectionGeneration = 1;

	[Attribute("6", UIWidgets.EditBox, "Maximum configured teams accepted by this selector instance.", "1 6 1", category: "SaltLine Team Selection")]
	protected int MaximumTeams;

	[Attribute("1", UIWidgets.CheckBox, "Load a whole-document startup override from the server profile when present.", category: "SaltLine Team Selection")]
	protected bool UseProfileConfigOverride;

	[Attribute("$profile:SaltLine/runtime-config.json", UIWidgets.EditBox, "Server profile JSON path for the optional startup override.", category: "SaltLine Team Selection")]
	protected string ProfileConfigPath;

	[Attribute("1", UIWidgets.CheckBox, "Restore an identity-matched player to its active-match team after reconnect. Requires a SaltLine-resolved player identity ID.", category: "SaltLine Team History")]
	protected bool RestoreActiveRejoinTeam;

	[Attribute("1", UIWidgets.CheckBox, "Reserve a disconnected identified player's active-match team slot until the next warmup so restoration cannot be displaced by a late join.", category: "SaltLine Team History")]
	protected bool ReserveActiveRejoinSlot;

	[Attribute("0", UIWidgets.CheckBox, "Prefer a different historical team only when another team still has a positive target deficit.", category: "SaltLine Team History")]
	protected bool PreferDifferentTeamFromHistory;

	[Attribute("0", UIWidgets.CheckBox, "Randomize automatic batch connector order while retaining balanced targets. The server seed and final order are retained in roster diagnostics.", category: "SaltLine Team Selection")]
	protected bool RandomizeAutoAssignmentOrder;

	[Attribute("16", UIWidgets.EditBox, "Maximum in-memory assignment records retained per stable player identity for this game-mode instance.", "1 128 1", category: "SaltLine Team History")]
	protected int MaximumHistoryEntries;

	[Attribute("0", UIWidgets.ComboBox, "Use authored custom definitions or SaltLine's lightweight US/USSR/FIA defaults.", enumType: SL_TeamDefinitionPreset, category: "SaltLine Authored Teams")]
	protected SL_TeamDefinitionPreset TeamDefinitionPreset;

	[Attribute("", UIWidgets.Object, "Enabled team definitions in deterministic declaration order. Used only when Team Definition Preset is Custom.", category: "SaltLine Authored Teams")]
	protected ref array<ref SL_TeamDefinition> Teams;

	// Fixed replicated slots keep the client read model narrow and avoid
	// replicating mutable SL_TeamDefinition instances or connector state.
	[RplProp()]
	protected int m_iDisplayTeamCount;

	[RplProp()]
	protected bool m_bDisplayRosterLocked;

	[RplProp()]
	protected bool m_bDisplaySelectionWindowOpen;

	[RplProp()] protected string m_sDisplayTeam0Key;
	[RplProp()] protected LocalizedString m_sDisplayTeam0Name;
	[RplProp()] protected LocalizedString m_sDisplayTeam0Tagline;
	[RplProp()] protected int m_iDisplayTeam0Color;
	[RplProp()] protected string m_sDisplayTeam0ColorName;
	[RplProp()] protected string m_sDisplayTeam0SelectionSmokeEffect;
	[RplProp()] protected int m_iDisplayTeam0LogoKind;
	[RplProp()] protected string m_sDisplayTeam0LogoValue;
	[RplProp()] protected LocalizedString m_sDisplayTeam0LogoAltText;
	[RplProp()] protected bool m_bDisplayTeam0Selectable;
	[RplProp()] protected int m_iDisplayTeam0HumanCount;
	[RplProp()] protected int m_iDisplayTeam0BotCount;
	[RplProp()] protected int m_iDisplayTeam0TotalCount;
	[RplProp()] protected int m_iDisplayTeam0MaxCount;
	[RplProp()] protected int m_iDisplayTeam0UnavailableReason;

	[RplProp()] protected string m_sDisplayTeam1Key;
	[RplProp()] protected LocalizedString m_sDisplayTeam1Name;
	[RplProp()] protected LocalizedString m_sDisplayTeam1Tagline;
	[RplProp()] protected int m_iDisplayTeam1Color;
	[RplProp()] protected string m_sDisplayTeam1ColorName;
	[RplProp()] protected string m_sDisplayTeam1SelectionSmokeEffect;
	[RplProp()] protected int m_iDisplayTeam1LogoKind;
	[RplProp()] protected string m_sDisplayTeam1LogoValue;
	[RplProp()] protected LocalizedString m_sDisplayTeam1LogoAltText;
	[RplProp()] protected bool m_bDisplayTeam1Selectable;
	[RplProp()] protected int m_iDisplayTeam1HumanCount;
	[RplProp()] protected int m_iDisplayTeam1BotCount;
	[RplProp()] protected int m_iDisplayTeam1TotalCount;
	[RplProp()] protected int m_iDisplayTeam1MaxCount;
	[RplProp()] protected int m_iDisplayTeam1UnavailableReason;

	[RplProp()] protected string m_sDisplayTeam2Key;
	[RplProp()] protected LocalizedString m_sDisplayTeam2Name;
	[RplProp()] protected LocalizedString m_sDisplayTeam2Tagline;
	[RplProp()] protected int m_iDisplayTeam2Color;
	[RplProp()] protected string m_sDisplayTeam2ColorName;
	[RplProp()] protected string m_sDisplayTeam2SelectionSmokeEffect;
	[RplProp()] protected int m_iDisplayTeam2LogoKind;
	[RplProp()] protected string m_sDisplayTeam2LogoValue;
	[RplProp()] protected LocalizedString m_sDisplayTeam2LogoAltText;
	[RplProp()] protected bool m_bDisplayTeam2Selectable;
	[RplProp()] protected int m_iDisplayTeam2HumanCount;
	[RplProp()] protected int m_iDisplayTeam2BotCount;
	[RplProp()] protected int m_iDisplayTeam2TotalCount;
	[RplProp()] protected int m_iDisplayTeam2MaxCount;
	[RplProp()] protected int m_iDisplayTeam2UnavailableReason;

	[RplProp()] protected string m_sDisplayTeam3Key;
	[RplProp()] protected LocalizedString m_sDisplayTeam3Name;
	[RplProp()] protected LocalizedString m_sDisplayTeam3Tagline;
	[RplProp()] protected int m_iDisplayTeam3Color;
	[RplProp()] protected string m_sDisplayTeam3ColorName;
	[RplProp()] protected string m_sDisplayTeam3SelectionSmokeEffect;
	[RplProp()] protected int m_iDisplayTeam3LogoKind;
	[RplProp()] protected string m_sDisplayTeam3LogoValue;
	[RplProp()] protected LocalizedString m_sDisplayTeam3LogoAltText;
	[RplProp()] protected bool m_bDisplayTeam3Selectable;
	[RplProp()] protected int m_iDisplayTeam3HumanCount;
	[RplProp()] protected int m_iDisplayTeam3BotCount;
	[RplProp()] protected int m_iDisplayTeam3TotalCount;
	[RplProp()] protected int m_iDisplayTeam3MaxCount;
	[RplProp()] protected int m_iDisplayTeam3UnavailableReason;

	[RplProp()] protected string m_sDisplayTeam4Key;
	[RplProp()] protected LocalizedString m_sDisplayTeam4Name;
	[RplProp()] protected LocalizedString m_sDisplayTeam4Tagline;
	[RplProp()] protected int m_iDisplayTeam4Color;
	[RplProp()] protected string m_sDisplayTeam4ColorName;
	[RplProp()] protected string m_sDisplayTeam4SelectionSmokeEffect;
	[RplProp()] protected int m_iDisplayTeam4LogoKind;
	[RplProp()] protected string m_sDisplayTeam4LogoValue;
	[RplProp()] protected LocalizedString m_sDisplayTeam4LogoAltText;
	[RplProp()] protected bool m_bDisplayTeam4Selectable;
	[RplProp()] protected int m_iDisplayTeam4HumanCount;
	[RplProp()] protected int m_iDisplayTeam4BotCount;
	[RplProp()] protected int m_iDisplayTeam4TotalCount;
	[RplProp()] protected int m_iDisplayTeam4MaxCount;
	[RplProp()] protected int m_iDisplayTeam4UnavailableReason;

	[RplProp()] protected string m_sDisplayTeam5Key;
	[RplProp()] protected LocalizedString m_sDisplayTeam5Name;
	[RplProp()] protected LocalizedString m_sDisplayTeam5Tagline;
	[RplProp()] protected int m_iDisplayTeam5Color;
	[RplProp()] protected string m_sDisplayTeam5ColorName;
	[RplProp()] protected string m_sDisplayTeam5SelectionSmokeEffect;
	[RplProp()] protected int m_iDisplayTeam5LogoKind;
	[RplProp()] protected string m_sDisplayTeam5LogoValue;
	[RplProp()] protected LocalizedString m_sDisplayTeam5LogoAltText;
	[RplProp()] protected bool m_bDisplayTeam5Selectable;
	[RplProp()] protected int m_iDisplayTeam5HumanCount;
	[RplProp()] protected int m_iDisplayTeam5BotCount;
	[RplProp()] protected int m_iDisplayTeam5TotalCount;
	[RplProp()] protected int m_iDisplayTeam5MaxCount;
	[RplProp()] protected int m_iDisplayTeam5UnavailableReason;

	// Stable metadata changes less often than population and availability state.
	// Clients acknowledge this revision before metadata-dependent gameplay is
	// allowed to materialize their player.
	[RplProp()]
	protected int m_iDisplayMetadataRevision;

	// This is the transaction completion marker for the complete replicated
	// display snapshot. Keep it after every display field and metadata revision so
	// its callback never exposes fields from the preceding snapshot.
	[RplProp(onRplName: "OnTeamDisplayStateReplicated")]
	protected int m_iDisplayRevision;

	protected bool m_bIsProxy;
	protected bool m_bGameModeRunning;
	protected bool m_bLocalDisplayMetadataAckRetryScheduled;
	protected bool m_bRosterLocked;
	protected bool m_bStartupConfigurationLoaded;
	protected bool m_bUsingBuiltInTeamDefinitions;
	protected bool m_bSelectionWindowOpen;
	protected bool m_bHasPendingConfiguration;
	protected string m_sLastConfigurationRejectionReason;
	protected int m_iMatchSequence;
	protected ref array<ref SL_TeamDefinition> m_aActiveTeams = {};
	protected ref array<ref SL_TeamDefinition> m_aPendingTeams = {};
	protected ref array<int> m_aConnectorIds = {};
	protected ref map<int, ref SL_Connector> m_mConnectors = new map<int, ref SL_Connector>();
	protected ref map<int, string> m_mAssignments = new map<int, string>();
	protected ref array<string> m_aBotSlotKeys = {};
	protected int m_iDesiredBotSlotCount;
	protected ref map<string, ref SL_BotSlot> m_mBotSlots = new map<string, ref SL_BotSlot>();
	protected ref map<string, ref SL_PlayerMatchHistory> m_mPlayerMatchHistory = new map<string, ref SL_PlayerMatchHistory>();
	protected ref map<string, string> m_mActiveRejoinReservations = new map<string, string>();
	protected ref map<int, string> m_mRollbackRejoinReservations = new map<int, string>();
	protected ref map<int, int> m_mIdentityResolutionGenerations = new map<int, int>();
	protected ref map<int, int> m_mIdentityResolutionAttempts = new map<int, int>();
	protected ref SL_ConnectorRegisteredInvoker m_OnConnectorRegistered;
	protected ref SL_ConnectorIdentityChangedInvoker m_OnConnectorIdentityChanged;
	protected ref SL_ConnectorUnregisteredInvoker m_OnConnectorUnregistered;
	protected ref array<ref SL_TeamPoint> m_aConfiguredGeographicPoints = {};
	protected ref array<ref SL_TeamPoint> m_aLockedGeographicPoints = {};
	protected string m_sLastGeographicValidationReason;
	protected ref SL_TeamRoster m_LastRosterDiagnostics;
	protected ref SL_TeamRoster m_LockedRosterDiagnostics;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
		s_Instance = this;
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		m_bGameModeRunning = true;
		TryAcknowledgeLocalTeamDisplayMetadata();
		if (m_bIsProxy)
			return;

		LoadStartupConfiguration();
		ReconcileConnectedPlayers();
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(RetryConnectorIdentityResolution);
			GetGame().GetCallqueue().Remove(
				RetryAcknowledgeLocalTeamDisplayMetadata
			);
		}
		m_bGameModeRunning = false;
		m_bLocalDisplayMetadataAckRetryScheduled = false;
		m_mIdentityResolutionGenerations.Clear();
		m_mIdentityResolutionAttempts.Clear();
		ResetForWarmup();
		if (s_Instance == this)
			s_Instance = null;

		super.OnGameModeEnd(data);
	}

	override void OnPlayerConnected(int playerId)
	{
		super.OnPlayerConnected(playerId);
		if (!m_bIsProxy)
			RegisterConnector(playerId);
	}

	override void OnPlayerAuditSuccess(int playerId)
	{
		super.OnPlayerAuditSuccess(playerId);
		if (!m_bIsProxy)
			ScheduleConnectorIdentityResolution(playerId);
	}

	override void OnPlayerAuditRevived(int playerId)
	{
		super.OnPlayerAuditRevived(playerId);
		if (!m_bIsProxy)
			ScheduleConnectorIdentityResolution(playerId);
	}

	override void OnPlayerAuditFail(int playerId)
	{
		super.OnPlayerAuditFail(playerId);
		if (!m_bIsProxy)
			StopConnectorIdentityResolution(playerId);
	}

	override void OnPlayerAuditTimeouted(int playerId)
	{
		super.OnPlayerAuditTimeouted(playerId);
		if (!m_bIsProxy)
			StopConnectorIdentityResolution(playerId);
	}

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		super.OnPlayerDisconnected(playerId, cause, timeout);
		if (!m_bIsProxy)
			UnregisterConnector(playerId);
	}

	static SL_TeamSelectionComponent GetInstance()
	{
		return s_Instance;
	}

	SL_ConnectorRegisteredInvoker GetOnConnectorRegistered()
	{
		if (!m_OnConnectorRegistered)
			m_OnConnectorRegistered = new SL_ConnectorRegisteredInvoker();

		return m_OnConnectorRegistered;
	}

	SL_ConnectorIdentityChangedInvoker GetOnConnectorIdentityChanged()
	{
		if (!m_OnConnectorIdentityChanged)
			m_OnConnectorIdentityChanged = new SL_ConnectorIdentityChangedInvoker();

		return m_OnConnectorIdentityChanged;
	}

	SL_ConnectorUnregisteredInvoker GetOnConnectorUnregistered()
	{
		if (!m_OnConnectorUnregistered)
			m_OnConnectorUnregistered = new SL_ConnectorUnregisteredInvoker();

		return m_OnConnectorUnregistered;
	}

	bool IsServerAuthoritative()
	{
		return !m_bIsProxy;
	}

	bool UsesProfileConfigOverride()
	{
		return UseProfileConfigOverride;
	}

	bool SetAutoAssignmentOrderRandomized(bool randomized)
	{
		if (m_bIsProxy || m_bRosterLocked)
			return false;

		RandomizeAutoAssignmentOrder = randomized;
		return true;
	}

	bool IsAutoAssignmentOrderRandomized()
	{
		return RandomizeAutoAssignmentOrder;
	}

	bool ConfigureTeams(array<ref SL_TeamDefinition> teams)
	{
		string rejectionReason;
		bool configured = ApplyTeamConfiguration(teams, rejectionReason);
		m_sLastConfigurationRejectionReason = rejectionReason;
		if (!configured)
		{
			PrintFormat("SaltLine: team configuration rejected reason=%1", rejectionReason, level: LogLevel.ERROR);
		}
		else
		{
			m_bUsingBuiltInTeamDefinitions = false;
		}

		return configured;
	}

	bool ApplyRuntimeConfig(SL_RuntimeConfig config, int caller)
	{
		m_sLastConfigurationRejectionReason = "";
		if (m_bIsProxy)
		{
			m_sLastConfigurationRejectionReason = "proxy or client calls are not authorized";
			return false;
		}

		if (caller != SL_ConfigCaller.SL_CONFIG_CALLER_STARTUP)
		{
			m_sLastConfigurationRejectionReason = "only server startup configuration is available in Phase 1";
			return false;
		}

		if (!config || config.version != SL_RuntimeConfig.SCHEMA_VERSION)
		{
			m_sLastConfigurationRejectionReason = "configuration schema version is invalid";
			return false;
		}

		string rejectionReason;
		bool configured = ApplyTeamConfiguration(config.GetTeamDefinitions(), rejectionReason);
		m_sLastConfigurationRejectionReason = rejectionReason;
		if (!configured)
			return false;

		m_bUsingBuiltInTeamDefinitions = false;
		return true;
	}

	array<ref SL_TeamDefinition> GetActiveTeamConfig()
	{
		return CopyTeamDefinitions(m_aActiveTeams);
	}

	SL_TeamDefinitionPreset GetTeamDefinitionPreset()
	{
		return TeamDefinitionPreset;
	}

	bool IsUsingBuiltInTeamDefinitions()
	{
		return m_bUsingBuiltInTeamDefinitions;
	}

	// Returns fresh display-only values on both authority and proxies. The
	// mutable authored/runtime definitions never cross this boundary.
	array<ref SL_TeamDisplayInfo> GetTeamDisplayInfo()
	{
		array<ref SL_TeamDisplayInfo> result = {};
		int count = Math.Clamp(m_iDisplayTeamCount, 0, SL_MAX_DISPLAY_TEAMS);
		for (int index = 0; index < count; index++)
		{
			SL_TeamDisplayInfo displayInfo = GetDisplayTeamSlot(index);
			if (displayInfo && !displayInfo.teamKey.IsEmpty())
				result.Insert(displayInfo);
		}

		return result;
	}

	// Consumers that require presentation metadata must wait for this contract
	// instead of interpreting an empty or partially replicated snapshot.
	bool IsTeamDisplayStateReady()
	{
		if (m_iDisplayRevision <= 0 || m_iDisplayMetadataRevision <= 0
			|| m_iDisplayTeamCount <= 0)
			return false;

		array<ref SL_TeamDisplayInfo> teams = GetTeamDisplayInfo();
		if (teams.Count() != m_iDisplayTeamCount)
			return false;

		foreach (SL_TeamDisplayInfo team : teams)
		{
			if (!team
				|| team.teamKey.IsEmpty()
				|| team.displayName.IsEmpty())
			{
				return false;
			}
		}

		return true;
	}

	int GetTeamDisplayMetadataRevision()
	{
		return m_iDisplayMetadataRevision;
	}

	bool AcknowledgePlayerTeamDisplayMetadata(int playerId, int revision)
	{
		if (m_bIsProxy || revision <= 0
			|| revision != m_iDisplayMetadataRevision
			|| !IsTeamDisplayStateReady()
			|| !m_mConnectors.Contains(playerId))
		{
			return false;
		}

		SL_Connector connector = m_mConnectors.Get(playerId);
		if (!connector)
			return false;
		if (connector.acknowledgedDisplayMetadataRevision == revision)
			return true;

		connector.acknowledgedDisplayMetadataRevision = revision;
		return true;
	}

	bool IsPlayerTeamDisplayMetadataReady(int playerId)
	{
		if (m_bIsProxy || playerId <= 0 || m_iDisplayMetadataRevision <= 0
			|| !m_mConnectors.Contains(playerId))
		{
			return false;
		}

		SL_Connector connector = m_mConnectors.Get(playerId);
		return connector
			&& connector.acknowledgedDisplayMetadataRevision
				== m_iDisplayMetadataRevision;
	}

	// Presentation consumers can resolve the same replicated color used by the
	// included selector without receiving a mutable team definition. This works
	// on authority and proxies and keeps world markers free of duplicate color
	// authoring.
	bool TryGetTeamDisplayColor(string teamKey, out int packedColor)
	{
		packedColor = 0;
		if (teamKey.IsEmpty())
			return false;

		int count = Math.Clamp(m_iDisplayTeamCount, 0, SL_MAX_DISPLAY_TEAMS);
		for (int index = 0; index < count; index++)
		{
			SL_TeamDisplayInfo displayInfo = GetDisplayTeamSlot(index);
			if (!displayInfo || displayInfo.teamKey != teamKey)
				continue;

			packedColor = displayInfo.displayColor;
			return true;
		}

		return false;
	}

	bool TryGetTeamSelectionSmokeEffect(
		string teamKey,
		out ResourceName smokeEffect)
	{
		smokeEffect = "";
		if (teamKey.IsEmpty())
			return false;

		int count = Math.Clamp(m_iDisplayTeamCount, 0, SL_MAX_DISPLAY_TEAMS);
		for (int index = 0; index < count; index++)
		{
			SL_TeamDisplayInfo displayInfo = GetDisplayTeamSlot(index);
			if (!displayInfo || displayInfo.teamKey != teamKey)
				continue;

			smokeEffect = displayInfo.selectionSmokeEffect;
			return !smokeEffect.IsEmpty();
		}

		return false;
	}

	bool IsTeamDisplayRosterLocked()
	{
		return m_bDisplayRosterLocked;
	}

	int GetTeamDisplayRevision()
	{
		return m_iDisplayRevision;
	}

	bool IsTeamDisplaySelectionWindowOpen()
	{
		return m_bDisplaySelectionWindowOpen;
	}

	void SetSelectionWindowOpen(bool isOpen)
	{
		if (m_bIsProxy || m_bSelectionWindowOpen == isOpen)
			return;

		m_bSelectionWindowOpen = isOpen;
		PublishTeamDisplayStateIfChanged();
	}

	bool HasConnector(int playerId)
	{
		return m_mConnectors.Contains(playerId);
	}

	bool IsConnectorEligible(int playerId)
	{
		return m_mConnectors.Contains(playerId) && m_mConnectors.Get(playerId).eligible;
	}

	// Consumers call this during game-mode initialization, after team
	// configuration and before accepting connectors for geographic lock.
	// Invalid or incomplete signals clear the prior configuration so a stale
	// map cannot silently remain active.
	bool ConfigureGeographicSignals(array<ref SL_TeamPoint> points)
	{
		m_sLastGeographicValidationReason = "";
		if (m_bIsProxy)
		{
			m_sLastGeographicValidationReason = "proxy or client calls are not authorized";
			return false;
		}

		if (m_bRosterLocked)
		{
			m_sLastGeographicValidationReason = "geographic signals cannot change while a roster is locked";
			return false;
		}

		string rejectionReason;
		if (!ValidateGeographicSignals(points, rejectionReason))
		{
			m_aConfiguredGeographicPoints.Clear();
			m_sLastGeographicValidationReason = rejectionReason;
			return false;
		}

		m_aConfiguredGeographicPoints = CopyTeamPoints(points);
		return true;
	}

	bool ValidateGeographicSignals(
		array<ref SL_TeamPoint> points,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (m_aActiveTeams.IsEmpty())
		{
			rejectionReason = "team configuration must be initialized before geographic signals";
			return false;
		}

		if (!points || points.IsEmpty())
		{
			rejectionReason = "geographic signals are missing";
			return false;
		}

		foreach (SL_TeamPoint point : points)
		{
			if (!point || !point.enabled)
				continue;

			if (!SL_TeamMath.FindTeam(m_aActiveTeams, point.teamKey))
			{
				rejectionReason = string.Format(
					"enabled geographic signal references unknown team key %1",
					point.teamKey
				);
				return false;
			}
		}

		foreach (SL_TeamDefinition team : m_aActiveTeams)
		{
			if (!team || !team.enabled)
				continue;

			array<vector> signals = {};
			BuildTeamSignals(team.teamKey, points, signals);
			if (signals.IsEmpty())
			{
				rejectionReason = string.Format(
					"team key %1 requires at least one enabled geographic signal point",
					team.teamKey
				);
				return false;
			}
		}

		return true;
	}

	// Compatibility aliases for consumers compiled against the original
	// polygon-oriented API. Geographic assignment itself is point-signal based.
	bool ConfigureGeographicBounds(array<ref SL_TeamPoint> points)
	{
		return ConfigureGeographicSignals(points);
	}

	bool ValidateGeographicBounds(
		array<ref SL_TeamPoint> points,
		out string rejectionReason)
	{
		return ValidateGeographicSignals(points, rejectionReason);
	}

	string GetLastGeographicValidationReason()
	{
		return m_sLastGeographicValidationReason;
	}

	array<ref SL_TeamPoint> GetConfiguredGeographicSignals()
	{
		return CopyTeamPoints(m_aConfiguredGeographicPoints);
	}

	array<ref SL_TeamPoint> GetConfiguredGeographicBounds()
	{
		return GetConfiguredGeographicSignals();
	}

	string GetLastConfigurationRejectionReason()
	{
		return m_sLastConfigurationRejectionReason;
	}

	bool RegisterConnector(int playerId)
	{
		if (m_bIsProxy || playerId <= 0)
			return false;

		if (m_mConnectors.Contains(playerId))
		{
			SL_Connector existingConnector = m_mConnectors.Get(playerId);
			if (!existingConnector)
				return false;

			existingConnector.eligible = true;
			RefreshConnectorPlayerName(existingConnector);
			if (existingConnector.identityScope
				!= SL_ConnectorIdentityScope.BACKEND_GAME_IDENTITY)
			{
				ScheduleConnectorIdentityResolution(playerId);
			}
			return true;
		}

		SL_Connector connector = new SL_Connector(playerId);
		connector.SetConnectionGeneration(AllocateConnectionGeneration());
		RefreshConnectorPlayerName(connector);
		m_mConnectors.Set(playerId, connector);
		m_aConnectorIds.Insert(playerId);
		if (m_OnConnectorRegistered)
		{
			m_OnConnectorRegistered.Invoke(
				playerId,
				connector.connectionGeneration
			);
		}
		ScheduleConnectorIdentityResolution(playerId);
		return true;
	}

	// Test seam and trusted server-integration seam. Production connectors are
	// normally resolved directly by SaltLine through the engine identity API.
	// The same transition rules are enforced here: unresolved may bind once,
	// and only a local-session identity may upgrade to a backend identity.
	bool SetConnectorIdentity(int playerId, string playerIdentityId)
	{
		if (m_bIsProxy || !m_mConnectors.Contains(playerId))
			return false;

		SL_ConnectorIdentityScope scope;
		string normalizedIdentityId = NormalizeConnectorIdentity(
			playerIdentityId,
			scope
		);
		if (normalizedIdentityId.IsEmpty())
			return false;

		return CommitConnectorIdentity(playerId, normalizedIdentityId, scope);
	}

	bool TryGetConnectorIdentity(
		int playerId,
		out int connectionGeneration,
		out int identityRevision,
		out string playerIdentityId,
		out SL_ConnectorIdentityScope identityScope)
	{
		connectionGeneration = 0;
		identityRevision = 0;
		playerIdentityId = "";
		identityScope = SL_ConnectorIdentityScope.UNRESOLVED;
		if (m_bIsProxy || !m_mConnectors.Contains(playerId))
			return false;

		SL_Connector connector = m_mConnectors.Get(playerId);
		if (!connector)
			return false;

		connectionGeneration = connector.connectionGeneration;
		identityRevision = connector.identityRevision;
		playerIdentityId = connector.playerIdentityId;
		identityScope = connector.identityScope;
		return !playerIdentityId.IsEmpty()
			&& identityScope != SL_ConnectorIdentityScope.UNRESOLVED;
	}

	int GetConnectorConnectionGeneration(int playerId)
	{
		if (!m_mConnectors.Contains(playerId) || !m_mConnectors.Get(playerId))
			return 0;

		return m_mConnectors.Get(playerId).connectionGeneration;
	}

	int GetConnectorIdentityRevision(int playerId)
	{
		if (!m_mConnectors.Contains(playerId) || !m_mConnectors.Get(playerId))
			return 0;

		return m_mConnectors.Get(playerId).identityRevision;
	}

	SL_ConnectorIdentityScope GetConnectorIdentityScope(int playerId)
	{
		if (!m_mConnectors.Contains(playerId) || !m_mConnectors.Get(playerId))
			return SL_ConnectorIdentityScope.UNRESOLVED;

		return m_mConnectors.Get(playerId).identityScope;
	}

	// Optional server-side display-name override for log/diagnostic metadata.
	// Normal live connectors refresh this value from PlayerManager automatically.
	bool SetConnectorPlayerName(int playerId, string playerName)
	{
		if (m_bIsProxy || !m_mConnectors.Contains(playerId))
			return false;

		SL_Connector connector = m_mConnectors.Get(playerId);
		connector.SetPlayerName(playerName);
		UpdateHistoryPlayerName(connector);
		RefreshLockedRosterEntryMetadata(playerId);
		return true;
	}

	void UnregisterConnector(int playerId)
	{
		if (m_bIsProxy || !m_mConnectors.Contains(playerId))
			return;

		SL_Connector connector = m_mConnectors.Get(playerId);
		int connectionGeneration = connector.connectionGeneration;
		StopConnectorIdentityResolution(playerId);
		string assignedTeamKey = GetAssignedTeam(playerId);
		ReserveActiveRejoinTeam(connector, assignedTeamKey);
		m_mConnectors.Remove(playerId);
		m_mAssignments.Remove(playerId);
		m_mRollbackRejoinReservations.Remove(playerId);
		for (int index = 0; index < m_aConnectorIds.Count(); index++)
		{
			if (m_aConnectorIds[index] != playerId)
				continue;

			m_aConnectorIds.Remove(index);
			break;
		}

		RemoveLockedRosterEntry(playerId);
		RefreshBotSlotTargets();
		if (m_OnConnectorUnregistered)
			m_OnConnectorUnregistered.Invoke(playerId, connectionGeneration);
	}

	bool SetConnectorEligible(int playerId, bool eligible)
	{
		if (m_bIsProxy || !m_mConnectors.Contains(playerId))
			return false;

		SL_Connector connector = m_mConnectors.Get(playerId);
		connector.eligible = eligible;
		if (!eligible)
		{
			ClearActiveRejoinReservation(connector.playerIdentityId);
			ClearActiveMatchTeam(connector.playerIdentityId);
			m_mAssignments.Remove(playerId);
			m_mRollbackRejoinReservations.Remove(playerId);
			RemoveLockedRosterEntry(playerId);
			RefreshBotSlotTargets();
		}
		return true;
	}

	void SampleConnectorPosition(int playerId, vector position, float timestampMs)
	{
		if (m_bIsProxy || !m_mConnectors.Contains(playerId))
			return;

		m_mConnectors.Get(playerId).AddSample(position, timestampMs, SL_MAX_SAMPLES_PER_CONNECTOR);
	}

	// Consumers retiring staging bodies can supply their fallback only for
	// late connectors, without overwriting an existing geographic choice.
	bool HasConnectorPositionSample(int playerId)
	{
		return !m_bIsProxy && m_mConnectors.Contains(playerId)
			&& m_mConnectors.Get(playerId).HasPositionSample();
	}

	SL_TeamRoster RequestRoster(int mode, array<ref SL_TeamPoint> points)
	{
		SL_TeamRoster roster = CreateRoster(mode);
		array<int> eligiblePlayerIds = GetEligibleConnectorIds();
		roster.eligibleCount = eligiblePlayerIds.Count();
		roster.activeRejoinReservationCount = GetActiveRejoinReservationCount();

		if (m_bIsProxy)
		{
			AddUnresolvedEntries(roster, eligiblePlayerIds, "unauthorized");
			return roster;
		}

		if (mode != SL_SelectionMode.SL_MODE_AUTO_ASSIGN
			&& mode != SL_SelectionMode.SL_MODE_GEOGRAPHIC)
		{
			AddUnresolvedEntries(roster, eligiblePlayerIds, "unsupported-mode");
			m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
			PrintFormat("SaltLine: roster request rejected unsupported mode=%1", mode, level: LogLevel.WARNING);
			return roster;
		}

		if (m_bRosterLocked && m_LockedRosterDiagnostics)
			return m_LockedRosterDiagnostics.CreateRuntimeCopy();

		if (m_aActiveTeams.IsEmpty())
		{
			AddUnresolvedEntries(roster, eligiblePlayerIds, "invalid-configuration");
			m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
			return roster;
		}

		array<ref SL_TeamPoint> geographicPoints;
		if (mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC)
		{
			if (points && !points.IsEmpty())
			{
				AddUnresolvedEntries(roster, eligiblePlayerIds, "invalid-geographic-configuration");
				m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
				m_sLastGeographicValidationReason = "signals must be configured during initialization, not supplied at roster lock";
				Print("SaltLine: geographic roster rejected; signals must be configured during initialization, not supplied at roster lock", LogLevel.ERROR);
				return roster;
			}

			string geographicRejectionReason;
			if (!ValidateGeographicSignals(m_aConfiguredGeographicPoints, geographicRejectionReason))
			{
				AddUnresolvedEntries(roster, eligiblePlayerIds, "invalid-geographic-configuration");
				m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
				m_sLastGeographicValidationReason = geographicRejectionReason;
				PrintFormat(
					"SaltLine: geographic roster rejected reason=%1",
					geographicRejectionReason,
					level: LogLevel.ERROR
				);
				return roster;
			}

			if (!AllConnectorsHaveGeographicSamples(eligiblePlayerIds))
			{
				AddUnresolvedEntries(roster, eligiblePlayerIds, "incomplete-geographic-samples");
				m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
				m_sLastGeographicValidationReason = "every eligible connector requires a server-owned position sample";
				Print("SaltLine: geographic roster rejected; every eligible connector requires a server-owned position sample", LogLevel.ERROR);
				return roster;
			}

			geographicPoints = m_aConfiguredGeographicPoints;
			m_sLastGeographicValidationReason = "";
		}

		SL_TeamMath.SortPlayerIds(eligiblePlayerIds);
		map<string, int> targets;
		if (!SL_TeamMath.BuildTargets(m_aActiveTeams, roster.eligibleCount, targets))
		{
			AddUnresolvedEntries(roster, eligiblePlayerIds, "invalid-configuration");
			m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
			return roster;
		}
		roster.resolvedTargets = targets;
		map<string, int> seatLimits;
		if (mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC)
		{
			roster.geographicPoints = CopyTeamPoints(geographicPoints);
			CaptureGeographicLockPositions(eligiblePlayerIds);
			SortConnectorsByGeographicAffinity(eligiblePlayerIds, geographicPoints);
			seatLimits = SL_TeamMath.BuildGeographicSeatLimits(m_aActiveTeams, targets);
		}
		else if (mode == SL_SelectionMode.SL_MODE_AUTO_ASSIGN
			&& RandomizeAutoAssignmentOrder)
		{
			roster.randomizedAssignmentOrder = true;
			roster.randomizationSeed = SL_TeamMath.CreateShuffleSeed();
			SL_TeamMath.ShufflePlayerIds(
				eligiblePlayerIds,
				roster.randomizationSeed
			);
		}
		foreach (int orderedPlayerId : eligiblePlayerIds)
			roster.assignmentOrder.Insert(orderedPlayerId);
		m_iMatchSequence++;
		roster.matchSequence = m_iMatchSequence;

		map<string, int> plannedCounts = CreateEmptyTeamCounts();
		map<int, string> plannedAssignments = new map<int, string>();
		foreach (int playerId : eligiblePlayerIds)
		{
			SL_Connector connector = m_mConnectors.Get(playerId);
			SL_RosterEntry entry;
			if (mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC)
				entry = ResolveGeographicAssignment(connector, geographicPoints, plannedCounts, seatLimits);
			else
			{
				entry = ResolveAutoAssignment(
					playerId,
					connector.playerIdentityId,
					plannedCounts,
					targets
				);
			}
			PopulateRosterEntryLogMetadata(entry, connector);
			RecordAssignmentForConnector(connector, entry, true);
			roster.entries.Insert(entry);
			plannedAssignments.Set(playerId, entry.teamKey);
			if (plannedCounts.Contains(entry.teamKey))
				plannedCounts.Set(entry.teamKey, plannedCounts.Get(entry.teamKey) + 1);
		}

		m_mAssignments = plannedAssignments;
		m_bRosterLocked = true;
		PublishTeamDisplayState();
		if (mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC)
			m_aLockedGeographicPoints = CopyTeamPoints(geographicPoints);
		else
			m_aLockedGeographicPoints.Clear();
		RefreshBotSlotTargets();
		PopulateBotPopulationDiagnostics(roster);
		m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
		m_LockedRosterDiagnostics = roster.CreateRuntimeCopy();
		PrintFormat(
			"SaltLine: roster locked mode=%1 eligible=%2 assigned=%3 noCapacity=%4 randomizedOrder=%5 randomizationSeed=%6 assignmentOrder=%7",
			mode,
			roster.eligibleCount,
			CountAssignedEntries(roster),
			roster.eligibleCount - CountAssignedEntries(roster),
			roster.randomizedAssignmentOrder,
			roster.randomizationSeed,
			FormatPlayerIdOrder(roster.assignmentOrder),
			level: LogLevel.DEBUG
		);
		return roster;
	}

	SL_RosterEntry AssignSingle(int playerId)
	{
		SL_RosterEntry entry = new SL_RosterEntry();
		entry.playerId = playerId;
		if (m_bIsProxy || playerId <= 0)
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "unauthorized", 0.0);
			PopulateRosterEntryLogMetadata(entry, null);
			return entry;
		}

		SL_Connector connector;
		if (m_mConnectors.Contains(playerId))
			connector = m_mConnectors.Get(playerId);

		if (m_aActiveTeams.IsEmpty())
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "invalid-configuration", 0.0);
			PopulateRosterEntryLogMetadata(entry, connector);
			return entry;
		}

		if (!m_mConnectors.Contains(playerId))
			RegisterConnector(playerId);

		connector = m_mConnectors.Get(playerId);
		RefreshConnectorPlayerName(connector);
		if (!connector.eligible)
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "ineligible", 0.0);
			PopulateRosterEntryLogMetadata(entry, connector);
			return entry;
		}

		if (m_mAssignments.Contains(playerId)
			&& m_mAssignments.Get(playerId) != SL_TeamKey.UNASSIGNED)
		{
			entry.Set(playerId, m_mAssignments.Get(playerId), "already-assigned", 0.0);
			PopulateRosterEntryLogMetadata(entry, connector);
			return entry;
		}

		string restoredTeamKey = ClaimActiveRejoinTeam(connector);
		if (!restoredTeamKey.IsEmpty())
		{
			entry.Set(playerId, restoredTeamKey, "active-rejoin-history", 0.0);
			map<string, int> restoredTargets;
			SL_TeamMath.BuildTargets(m_aActiveTeams, GetEffectiveEligibleCount(), restoredTargets);
			return CommitSingleAssignment(
				entry,
				connector,
				restoredTargets,
				SL_SelectionMode.SL_MODE_AUTO_ASSIGN,
				false
			);
		}

		map<string, int> counts = GetTeamCounts();
		int effectiveEligibleCount = GetEffectiveEligibleCount();
		map<string, int> targets;
		if (!SL_TeamMath.BuildTargets(m_aActiveTeams, effectiveEligibleCount, targets))
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "invalid-configuration", 0.0);
			PopulateRosterEntryLogMetadata(entry, connector);
			return entry;
		}

		bool geographicLateJoin = m_bRosterLocked
			&& m_LockedRosterDiagnostics
			&& m_LockedRosterDiagnostics.mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC;
		if (geographicLateJoin)
		{
			connector.CaptureLockPosition();
			entry = ResolveGeographicAssignment(
				connector,
				m_aLockedGeographicPoints,
				counts,
				targets
			);
		}
		else
		{
			entry = ResolveAutoAssignment(
				playerId,
				connector.playerIdentityId,
				counts,
				targets
			);
		}
		int rosterMode = SL_SelectionMode.SL_MODE_AUTO_ASSIGN;
		if (geographicLateJoin)
			rosterMode = SL_SelectionMode.SL_MODE_GEOGRAPHIC;

		if (entry.teamKey.IsEmpty())
		{
			PopulateRosterEntryLogMetadata(entry, connector);
			m_mAssignments.Set(playerId, entry.teamKey);
			PublishTeamDisplayStateIfChanged();
			return entry;
		}

		return CommitSingleAssignment(entry, connector, targets, rosterMode, geographicLateJoin);
	}

	// Exact UI assignment is intentionally separate from ratio-balanced
	// assignment. A positive requested team is either committed
	// as requested or rejected without falling through to another team.
	SL_RosterEntry AssignSingleExact(int playerId, string requestedTeamKey)
	{
		SL_RosterEntry entry = new SL_RosterEntry();
		entry.playerId = playerId;
		if (m_bIsProxy || playerId <= 0 || requestedTeamKey.IsEmpty())
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "invalid-request", 0.0);
			PopulateRosterEntryLogMetadata(entry, null);
			return entry;
		}

		if (!m_mConnectors.Contains(playerId))
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "connector-missing", 0.0);
			PopulateRosterEntryLogMetadata(entry, null);
			return entry;
		}

		SL_Connector connector = m_mConnectors.Get(playerId);
		RefreshConnectorPlayerName(connector);
		if (!connector.eligible)
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "ineligible", 0.0);
			PopulateRosterEntryLogMetadata(entry, connector);
			return entry;
		}

		string existingTeamKey = GetAssignedTeam(playerId);
		if (!existingTeamKey.IsEmpty())
		{
			if (existingTeamKey == requestedTeamKey)
				entry.Set(playerId, existingTeamKey, "explicit-selection-existing", 0.0);
			else
				entry.Set(playerId, SL_TeamKey.UNASSIGNED, "already-assigned", 0.0);

			PopulateRosterEntryLogMetadata(entry, connector);
			return entry;
		}

		SL_TeamDefinition requestedTeam = SL_TeamMath.FindTeam(m_aActiveTeams, requestedTeamKey);
		if (!requestedTeam || !requestedTeam.enabled)
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "invalid-requested-team", 0.0);
			PopulateRosterEntryLogMetadata(entry, connector);
			return entry;
		}

		map<string, int> capacityCounts = GetTeamCounts();
		int usedHumanSeats = SL_TeamMath.GetTeamCount(capacityCounts, requestedTeamKey);
		bool ownsRequestedReservation = !connector.playerIdentityId.IsEmpty()
			&& m_mActiveRejoinReservations.Contains(connector.playerIdentityId)
			&& m_mActiveRejoinReservations.Get(connector.playerIdentityId) == requestedTeamKey;
		if (ownsRequestedReservation)
			usedHumanSeats--;

		if (usedHumanSeats >= requestedTeam.hardLimit)
		{
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, "requested-team-full", 0.0);
			PopulateRosterEntryLogMetadata(entry, connector);
			PublishTeamDisplayStateIfChanged();
			return entry;
		}

		if (ownsRequestedReservation)
		{
			m_mRollbackRejoinReservations.Set(playerId, requestedTeamKey);
			ClearActiveRejoinReservation(connector.playerIdentityId);
		}

		entry.Set(playerId, requestedTeamKey, "explicit-selection", usedHumanSeats);
		map<string, int> targets;
		SL_TeamMath.BuildTargets(m_aActiveTeams, GetEffectiveEligibleCount(), targets);
		return CommitSingleAssignment(
			entry,
			connector,
			targets,
			SL_SelectionMode.SL_MODE_AUTO_ASSIGN,
			false
		);
	}

	// Guarded rollback for a synchronous integration failure in the same request.
	// It cannot move a player between teams and refuses to touch changed state.
	bool RollbackSingleAssignment(int playerId, string expectedTeamKey, string resolutionStep)
	{
		if (m_bIsProxy
			|| !m_mAssignments.Contains(playerId)
			|| m_mAssignments.Get(playerId) != expectedTeamKey)
		{
			return false;
		}

		m_mAssignments.Remove(playerId);
		if (m_mConnectors.Contains(playerId))
		{
			SL_Connector connector = m_mConnectors.Get(playerId);
			if (!connector.playerIdentityId.IsEmpty()
				&& m_mPlayerMatchHistory.Contains(connector.playerIdentityId))
			{
				SL_PlayerMatchHistory history = m_mPlayerMatchHistory.Get(connector.playerIdentityId);
				history.RollbackLatestAssignment(
					m_iMatchSequence,
					playerId,
					expectedTeamKey,
					resolutionStep
				);
				if (m_mRollbackRejoinReservations.Contains(playerId)
					&& m_mRollbackRejoinReservations.Get(playerId) == expectedTeamKey)
				{
					m_mActiveRejoinReservations.Set(connector.playerIdentityId, expectedTeamKey);
					history.MarkActiveRejoinReserved();
				}
			}
		}
		m_mRollbackRejoinReservations.Remove(playerId);

		RemoveLockedRosterEntry(playerId);
		RefreshBotSlotTargets();
		PublishTeamDisplayStateIfChanged();
		return true;
	}

	bool FinalizeSingleAssignment(int playerId, string expectedTeamKey)
	{
		if (m_bIsProxy
			|| !m_mAssignments.Contains(playerId)
			|| m_mAssignments.Get(playerId) != expectedTeamKey)
		{
			return false;
		}

		m_mRollbackRejoinReservations.Remove(playerId);
		return true;
	}

	protected SL_RosterEntry CommitSingleAssignment(
		SL_RosterEntry entry,
		SL_Connector connector,
		map<string, int> targets,
		int rosterMode,
		bool geographicLateJoin)
	{
		PopulateRosterEntryLogMetadata(entry, connector);
		m_mAssignments.Set(entry.playerId, entry.teamKey);
		RefreshBotSlotTargets();
		RecordAssignmentForConnector(connector, entry, m_bRosterLocked);

		SL_TeamRoster roster = CreateRoster(rosterMode);
		roster.eligibleCount = GetEligibleConnectorIds().Count();
		roster.activeRejoinReservationCount = GetActiveRejoinReservationCount();
		if (targets)
			roster.resolvedTargets = targets;
		if (geographicLateJoin)
			roster.geographicPoints = CopyTeamPoints(m_aLockedGeographicPoints);
		roster.entries.Insert(entry.CreateRuntimeCopy());
		if (m_bRosterLocked)
		{
			UpdateLockedRosterEntry(entry);
			m_LastRosterDiagnostics = m_LockedRosterDiagnostics.CreateRuntimeCopy();
		}
		else
		{
			m_LastRosterDiagnostics = roster;
		}

		PublishTeamDisplayStateIfChanged();
		return entry;
	}

	bool IsRosterLocked()
	{
		return m_bRosterLocked;
	}

	string GetAssignedTeam(int playerId)
	{
		if (!m_mAssignments.Contains(playerId))
			return SL_TeamKey.UNASSIGNED;

		return m_mAssignments.Get(playerId);
	}

	map<string, int> GetTeamCounts()
	{
		map<string, int> counts = CreateEmptyTeamCounts();
		foreach (int playerId, string teamKey : m_mAssignments)
		{
			if (counts.Contains(teamKey))
				counts.Set(teamKey, counts.Get(teamKey) + 1);
		}

		foreach (string playerIdentityId, string teamKey : m_mActiveRejoinReservations)
		{
			if (counts.Contains(teamKey))
				counts.Set(teamKey, counts.Get(teamKey) + 1);
		}

		return counts;
	}

	int GetAssignedHumanCount(string teamKey)
	{
		map<string, int> counts = GetAssignedHumanTeamCounts();
		return SL_TeamMath.GetTeamCount(counts, teamKey);
	}

	// Existing team counts remain human-only (including active rejoin
	// reservations). Bots must not affect a later player's balance decision.
	array<ref SL_TeamBotPopulation> GetBotPopulation()
	{
		return BuildBotPopulationDiagnostics();
	}

	// These aggregate queries let consumers implement soft retirement without
	// owning Salt Line's slot arithmetic. A positive retirement debt means live
	// actors should leave through gameplay without replacement. A positive
	// missing count means the consumer may spawn that many desired actors.
	int GetBotRetirementDebt(string teamKey)
	{
		SL_TeamBotPopulation population = FindBotPopulation(teamKey);
		if (!population)
			return 0;

		return population.retirementPendingBotCount;
	}

	int GetMissingDesiredBotActorCount(string teamKey)
	{
		SL_TeamBotPopulation population = FindBotPopulation(teamKey);
		if (!population)
			return 0;

		return population.missingDesiredBotActorCount;
	}

	// Pass an empty team key to return every stable logical bot slot.
	array<ref SL_BotSlot> GetBotSlots(string teamKey = SL_TeamKey.UNASSIGNED)
	{
		array<ref SL_BotSlot> slots = {};
		foreach (string botKey : m_aBotSlotKeys)
		{
			if (!m_mBotSlots.Contains(botKey))
				continue;

			SL_BotSlot slot = m_mBotSlots.Get(botKey);
			if (!teamKey.IsEmpty() && slot.teamKey != teamKey)
				continue;

			slots.Insert(slot.CreateRuntimeCopy());
		}

		return slots;
	}

	int GetDesiredBotSlotCount()
	{
		return m_iDesiredBotSlotCount;
	}

	array<ref SL_BotSlot> GetDesiredBotSlots()
	{
		array<ref SL_BotSlot> slots = {};
		foreach (string botKey : m_aBotSlotKeys)
		{
			if (!m_mBotSlots.Contains(botKey))
				continue;

			SL_BotSlot slot = m_mBotSlots.Get(botKey);
			if (slot.desired)
				slots.Insert(slot.CreateRuntimeCopy());
		}

		return slots;
	}

	SL_BotSlot GetBotSlot(string botKey)
	{
		if (botKey.IsEmpty() || !m_mBotSlots.Contains(botKey))
			return null;

		return m_mBotSlots.Get(botKey).CreateRuntimeCopy();
	}

	// Consumers report actor lifecycle without handing Salt Line an IEntity.
	// Reporting a destroyed actor keeps its slot and team ready for replacement.
	// A living actor may remain present after its slot becomes dormant; consumers
	// retire that actor through normal gameplay instead of deleting it.
	bool SetBotActorPresent(string botKey, bool actorPresent)
	{
		if (m_bIsProxy || botKey.IsEmpty() || !m_mBotSlots.Contains(botKey))
			return false;

		SL_BotSlot slot = m_mBotSlots.Get(botKey);
		if (actorPresent && !slot.desired && !slot.actorPresent)
		{
			PrintFormat("SaltLine: rejected actor bind for dormant botKey=%1", botKey, level: LogLevel.WARNING);
			return false;
		}

		slot.actorPresent = actorPresent;
		RefreshBotPopulationDiagnosticsInSnapshots();
		return true;
	}

	// A human took over this bot's actor. Its slot moves behind its team's
	// others, so it is the dormant one and the last to return.
	void DisplaceBot(string botKey)
	{
		if (m_bIsProxy || !m_mBotSlots.Contains(botKey))
			return;

		SL_BotSlot displaced = m_mBotSlots.Get(botKey);
		displaced.actorPresent = false;
		int lastIndex = displaced.slotIndex;
		foreach (SL_BotSlot slot : m_mBotSlots)
		{
			if (slot.teamKey != displaced.teamKey || slot.slotIndex <= displaced.slotIndex)
				continue;

			slot.slotIndex--;
			lastIndex++;
		}
		displaced.slotIndex = lastIndex;
		RefreshBotSlotTargets();
	}

	int GetActiveRejoinReservationCount()
	{
		return m_mActiveRejoinReservations.Count();
	}

	SL_PlayerMatchHistory GetPlayerMatchHistory(string playerIdentityId)
	{
		if (playerIdentityId.IsEmpty() || !m_mPlayerMatchHistory.Contains(playerIdentityId))
			return null;

		return m_mPlayerMatchHistory.Get(playerIdentityId).CreateRuntimeCopy();
	}

	SL_TeamRoster GetLastRosterDiagnostics()
	{
		if (!m_LastRosterDiagnostics)
			return CreateRoster(SL_SelectionMode.SL_MODE_AUTO_ASSIGN);

		return m_LastRosterDiagnostics.CreateRuntimeCopy();
	}

	void ResetForWarmup()
	{
		if (m_bIsProxy)
			return;

		ActivatePendingConfiguration();
		m_bRosterLocked = false;
		foreach (int playerId : m_aConnectorIds)
		{
			if (m_mConnectors.Contains(playerId))
				m_mConnectors.Get(playerId).ResetForWarmup();
		}
		foreach (string playerIdentityId, SL_PlayerMatchHistory history : m_mPlayerMatchHistory)
		{
			if (history)
				history.ClearActiveMatchState();
		}
		m_mActiveRejoinReservations.Clear();
		m_mRollbackRejoinReservations.Clear();
		m_mAssignments.Clear();
		m_aLockedGeographicPoints.Clear();
		RefreshBotSlotTargets();
		m_LastRosterDiagnostics = null;
		m_LockedRosterDiagnostics = null;
		PublishTeamDisplayState();
	}

	protected void LoadStartupConfiguration()
	{
		if (m_bStartupConfigurationLoaded)
			return;

		m_bStartupConfigurationLoaded = true;
		bool useBuiltInPreset = TeamDefinitionPreset != SL_TeamDefinitionPreset.SL_TEAM_PRESET_CUSTOM;
		array<ref SL_TeamDefinition> startupTeams = Teams;
		if (useBuiltInPreset)
			startupTeams = SL_TeamDefinitionPresetFactory.Create(TeamDefinitionPreset);

		if (!ConfigureTeams(startupTeams))
		{
			PrintFormat(
				"SaltLine: startup team configuration is invalid preset=%1 reason=%2",
				typename.EnumToString(SL_TeamDefinitionPreset, TeamDefinitionPreset),
				m_sLastConfigurationRejectionReason,
				level: LogLevel.ERROR
			);
			return;
		}
		m_bUsingBuiltInTeamDefinitions = useBuiltInPreset;

		PrintFormat(
			"SaltLine: startup team source preset=%1 teams=%2",
			typename.EnumToString(SL_TeamDefinitionPreset, TeamDefinitionPreset),
			startupTeams.Count(),
			level: LogLevel.DEBUG
		);

		if (!UseProfileConfigOverride || ProfileConfigPath.IsEmpty() || !FileIO.FileExists(ProfileConfigPath))
			return;

		FileHandle file = FileIO.OpenFile(ProfileConfigPath, FileMode.READ);
		if (!file)
		{
			PrintFormat("SaltLine: startup override could not be opened path=%1; authored config remains active", ProfileConfigPath, level: LogLevel.ERROR);
			return;
		}

		int length = file.GetLength();
		file.Close();
		if (length <= 0 || length > SL_MAX_PROFILE_CONFIG_BYTES)
		{
			PrintFormat("SaltLine: startup override has invalid size path=%1 bytes=%2; authored config remains active", ProfileConfigPath, length, level: LogLevel.ERROR);
			return;
		}

		SL_RuntimeConfig config = new SL_RuntimeConfig();
		if (!config.LoadFromFile(ProfileConfigPath))
		{
			PrintFormat("SaltLine: startup override JSON is invalid path=%1; authored config remains active", ProfileConfigPath, level: LogLevel.ERROR);
			return;
		}

		if (!ApplyRuntimeConfig(config, SL_ConfigCaller.SL_CONFIG_CALLER_STARTUP))
		{
			PrintFormat("SaltLine: startup override rejected path=%1 reason=%2; authored config remains active", ProfileConfigPath, m_sLastConfigurationRejectionReason, level: LogLevel.ERROR);
		}
	}

	protected bool ApplyTeamConfiguration(array<ref SL_TeamDefinition> teams, out string rejectionReason)
	{
		rejectionReason = "";
		if (m_bIsProxy)
		{
			rejectionReason = "proxy or client calls are not authorized";
			return false;
		}

		array<ref SL_TeamDefinition> copies;
		if (!ValidateAndCopyTeams(teams, MaximumTeams, copies, rejectionReason))
			return false;

		if (m_bRosterLocked)
		{
			m_aPendingTeams = copies;
			m_bHasPendingConfiguration = true;
			Print("SaltLine: team configuration queued for the next WARMUP boundary", LogLevel.DEBUG);
			return true;
		}

		m_aActiveTeams = copies;
		m_aPendingTeams.Clear();
		m_bHasPendingConfiguration = false;
		m_aConfiguredGeographicPoints.Clear();
		m_aLockedGeographicPoints.Clear();
		SynchronizeBotSlots();
		PublishTeamDisplayState();
		return true;
	}

	// Applies the same rules as ConfigureTeams without changing any state, so
	// a server can reject at startup a configuration a match would apply later.
	static bool ValidateTeamConfiguration(array<ref SL_TeamDefinition> teams, int maximumTeams, out string rejectionReason)
	{
		array<ref SL_TeamDefinition> copies;
		return ValidateAndCopyTeams(teams, maximumTeams, copies, rejectionReason);
	}

	protected static bool ValidateAndCopyTeams(
		array<ref SL_TeamDefinition> teams,
		int maximumTeams,
		out array<ref SL_TeamDefinition> copies,
		out string rejectionReason)
	{
		copies = {};
		rejectionReason = "";
		if (!teams)
		{
			rejectionReason = "team configuration is missing";
			return false;
		}

		if (maximumTeams < 1)
			maximumTeams = 1;
		else if (maximumTeams > SL_DEFAULT_MAX_TEAMS)
			maximumTeams = SL_DEFAULT_MAX_TEAMS;
		int enabledTeamCount;
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team)
				continue;

			if (team.teamKey.IsEmpty())
			{
				rejectionReason = "team keys must be non-empty";
				return false;
			}

			if (team.ratio <= 0.0)
			{
				rejectionReason = "every enabled team requires a positive ratio";
				return false;
			}

			Color teamColor = Color.FromInt(team.GetResolvedDisplayColor());
			if (!teamColor || teamColor.A() <= 0)
			{
				rejectionReason = "every team requires an opaque or translucent display color";
				return false;
			}

			if (team.softLimit < 0 || team.hardLimit < 0 || team.softLimit > team.hardLimit)
			{
				rejectionReason = "team soft and hard limits are invalid";
				return false;
			}

			if (team.replacementBotCount < 0 || team.replacementBotCount > team.hardLimit)
			{
				rejectionReason = "replacement bot count must be between zero and the human seat limit";
				return false;
			}

			foreach (SL_TeamDefinition prior : copies)
			{
				if (prior.teamKey == team.teamKey)
				{
					rejectionReason = "team keys must be unique";
					return false;
				}
			}

			SL_TeamDefinition copy = team.CreateRuntimeCopy();
			copy.declarationIndex = copies.Count();
			copy.explicitTargetOverride = -1;
			if (copy.botKeyNamespace.IsEmpty())
				copy.botKeyNamespace = "saltline";
			copies.Insert(copy);
			if (copy.enabled)
				enabledTeamCount++;
		}

		if (enabledTeamCount <= 0)
		{
			rejectionReason = "at least one enabled team is required";
			return false;
		}

		if (copies.Count() > maximumTeams)
		{
			rejectionReason = string.Format("configured team count exceeds configured maximum %1", maximumTeams);
			return false;
		}

		return true;
	}

	protected void ActivatePendingConfiguration()
	{
		if (!m_bHasPendingConfiguration)
			return;

		m_aActiveTeams = CopyTeamDefinitions(m_aPendingTeams);
		m_aPendingTeams.Clear();
		m_bHasPendingConfiguration = false;
		m_aConfiguredGeographicPoints.Clear();
		m_aLockedGeographicPoints.Clear();
		SynchronizeBotSlots();
		PublishTeamDisplayState();
		PrintFormat("SaltLine: queued team configuration activated teams=%1", m_aActiveTeams.Count(), level: LogLevel.DEBUG);
	}

	protected bool AllConnectorsHaveGeographicSamples(array<int> playerIds)
	{
		if (!playerIds)
			return false;

		foreach (int playerId : playerIds)
		{
			if (!m_mConnectors.Contains(playerId)
				|| !m_mConnectors.Get(playerId).HasPositionSample())
			{
				return false;
			}
		}

		return true;
	}

	protected void BuildTeamSignals(
		string teamKey,
		array<ref SL_TeamPoint> points,
		out array<vector> signals)
	{
		signals = {};
		if (!points)
			return;

		foreach (SL_TeamPoint point : points)
		{
			if (point && point.enabled && point.teamKey == teamKey)
				signals.Insert(point.position);
		}
	}

	protected void CaptureGeographicLockPositions(array<int> playerIds)
	{
		if (!playerIds)
			return;

		foreach (int playerId : playerIds)
		{
			if (m_mConnectors.Contains(playerId))
				m_mConnectors.Get(playerId).CaptureLockPosition();
		}
	}

	// Order server-owned spatial candidates before consuming exact team quotas.
	// Distance to the nearest configured signal wins; ascending player ID owns
	// an exact tie.
	protected void SortConnectorsByGeographicAffinity(
		array<int> playerIds,
		array<ref SL_TeamPoint> points)
	{
		if (!playerIds)
			return;

		for (int index = 0; index < playerIds.Count(); index++)
		{
			int bestIndex = index;
			for (int candidateIndex = index + 1; candidateIndex < playerIds.Count(); candidateIndex++)
			{
				if (IsGeographicConnectorBefore(
					playerIds[candidateIndex],
					playerIds[bestIndex],
					points
				))
				{
					bestIndex = candidateIndex;
				}
			}

			if (bestIndex == index)
				continue;

			int swap = playerIds[index];
			playerIds[index] = playerIds[bestIndex];
			playerIds[bestIndex] = swap;
		}
	}

	protected bool IsGeographicConnectorBefore(
		int candidatePlayerId,
		int currentPlayerId,
		array<ref SL_TeamPoint> points)
	{
		SL_Connector candidate;
		SL_Connector current;
		if (m_mConnectors.Contains(candidatePlayerId))
			candidate = m_mConnectors.Get(candidatePlayerId);
		if (m_mConnectors.Contains(currentPlayerId))
			current = m_mConnectors.Get(currentPlayerId);

		float candidateDistance;
		float currentDistance;
		bool candidateHasGeometry = TryGetBestGeographicDistance(candidate, points, candidateDistance);
		bool currentHasGeometry = TryGetBestGeographicDistance(current, points, currentDistance);
		if (candidateHasGeometry != currentHasGeometry)
			return candidateHasGeometry;

		if (candidateHasGeometry)
		{
			if (candidateDistance < currentDistance - SL_GEOGRAPHIC_TIE_EPSILON)
				return true;
			if (candidateDistance > currentDistance + SL_GEOGRAPHIC_TIE_EPSILON)
				return false;
		}

		return candidatePlayerId < currentPlayerId;
	}

	protected bool TryGetBestGeographicDistance(
		SL_Connector connector,
		array<ref SL_TeamPoint> points,
		out float bestDistance)
	{
		bestDistance = 0;
		if (!connector || !connector.HasPositionSample())
			return false;

		bool found = false;
		foreach (SL_TeamDefinition team : m_aActiveTeams)
		{
			if (!team || !team.enabled)
				continue;

			float distance;
			if (!TryGetNearestPointDistance(team.teamKey, connector.lockPosition, points, distance))
				continue;

			if (!found || distance < bestDistance)
			{
				found = true;
				bestDistance = distance;
			}
		}

		return found;
	}

	protected bool TryGetNearestPointDistance(
		string teamKey,
		vector position,
		array<ref SL_TeamPoint> points,
		out float nearestDistance)
	{
		nearestDistance = 0;
		if (!points || !SL_TeamMath.FindTeam(m_aActiveTeams, teamKey))
			return false;

		array<vector> signals;
		BuildTeamSignals(teamKey, points, signals);
		if (!signals || signals.IsEmpty())
			return false;

		bool found = false;
		foreach (vector signal : signals)
		{
			float distance = vector.DistanceXZ(position, signal);
			if (!found || distance < nearestDistance)
			{
				found = true;
				nearestDistance = distance;
			}
		}

		return found;
	}

	protected SL_RosterEntry ResolveGeographicAssignment(
		SL_Connector connector,
		array<ref SL_TeamPoint> points,
		map<string, int> counts,
		map<string, int> targets)
	{
		SL_RosterEntry entry = new SL_RosterEntry();
		if (!connector)
		{
			entry.Set(0, SL_TeamKey.UNASSIGNED, "invalid-connector", 0.0);
			return entry;
		}

		bool hasPosition = connector.HasPositionSample();
		if (!hasPosition)
		{
			entry.Set(
				connector.playerId,
				SL_TeamKey.UNASSIGNED,
				"missing-geographic-sample",
				0.0
			);
			entry.SetGeographicDiagnostics(connector.lockPosition, false, -1);
			return entry;
		}

		string selectedTeamKey;
		float selectedDistance;
		int selectedRank;
		if (FindBestAvailableGeographicTeam(
			connector,
			points,
			counts,
			targets,
			selectedTeamKey,
			selectedDistance,
			selectedRank
		))
		{
			string resolutionStep = "geographic-nearest";
			if (selectedRank > 0)
				resolutionStep = "geographic-target-fallthrough";

			entry.Set(connector.playerId, selectedTeamKey, resolutionStep, -selectedDistance);
			entry.SetGeographicDiagnostics(connector.lockPosition, true, selectedRank);
			return entry;
		}

		entry.Set(connector.playerId, SL_TeamKey.UNASSIGNED, "no-capacity", 0.0);
		entry.SetGeographicDiagnostics(connector.lockPosition, true, -1);
		return entry;
	}

	protected bool FindBestAvailableGeographicTeam(
		SL_Connector connector,
		array<ref SL_TeamPoint> points,
		map<string, int> counts,
		map<string, int> targets,
		out string selectedTeamKey,
		out float selectedDistance,
		out int selectedRank)
	{
		selectedTeamKey = SL_TeamKey.UNASSIGNED;
		selectedDistance = 0;
		selectedRank = -1;
		if (!connector || !targets)
			return false;

		SL_TeamDefinition selectedTeam;
		foreach (SL_TeamDefinition team : m_aActiveTeams)
		{
			if (!team || !team.enabled)
				continue;

			int currentCount = SL_TeamMath.GetTeamCount(counts, team.teamKey);
			int targetCount = SL_TeamMath.GetTeamCount(targets, team.teamKey);
			if (currentCount >= targetCount || currentCount >= team.hardLimit)
				continue;

			float distance;
			if (!TryGetNearestPointDistance(team.teamKey, connector.lockPosition, points, distance))
				continue;

			if (!selectedTeam || IsGeographicTeamBefore(team, distance, selectedTeam, selectedDistance))
			{
				selectedTeam = team;
				selectedDistance = distance;
			}
		}

		if (!selectedTeam)
			return false;

		selectedTeamKey = selectedTeam.teamKey;
		selectedRank = 0;
		foreach (SL_TeamDefinition rankedTeam : m_aActiveTeams)
		{
			if (!rankedTeam || !rankedTeam.enabled || rankedTeam.teamKey == selectedTeam.teamKey)
				continue;

			float rankedDistance;
			if (!TryGetNearestPointDistance(
				rankedTeam.teamKey,
				connector.lockPosition,
				points,
				rankedDistance
			))
			{
				continue;
			}

			if (IsGeographicTeamBefore(
				rankedTeam,
				rankedDistance,
				selectedTeam,
				selectedDistance
			))
			{
				selectedRank++;
			}
		}

		return true;
	}

	protected bool IsGeographicTeamBefore(
		SL_TeamDefinition candidate,
		float candidateDistance,
		SL_TeamDefinition current,
		float currentDistance)
	{
		if (candidateDistance < currentDistance - SL_GEOGRAPHIC_TIE_EPSILON)
			return true;
		if (candidateDistance > currentDistance + SL_GEOGRAPHIC_TIE_EPSILON)
			return false;

		if (candidate.declarationIndex != current.declarationIndex)
			return candidate.declarationIndex < current.declarationIndex;

		return candidate.teamKey.Compare(current.teamKey) < 0;
	}

	protected SL_RosterEntry ResolveAutoAssignment(
		int playerId,
		string playerIdentityId,
		map<string, int> counts,
		map<string, int> targets)
	{
		SL_RosterEntry entry = new SL_RosterEntry();
		if (PreferDifferentTeamFromHistory)
		{
			string previousTeamKey = GetLastHistoricalTeamKey(playerIdentityId);
			string historicalAlternativeTeamKey;
			float historicalAlternativeDeficit;
			if (!previousTeamKey.IsEmpty()
				&& SL_TeamMath.FindBestTargetDeficitTeam(
					m_aActiveTeams,
					counts,
					targets,
					previousTeamKey,
					historicalAlternativeTeamKey,
					historicalAlternativeDeficit
				)
				&& historicalAlternativeDeficit > 0.0)
			{
				entry.Set(playerId, historicalAlternativeTeamKey, "history-alternate", historicalAlternativeDeficit);
				return entry;
			}
		}

		string selectedTeamKey;
		float selectedDeficit;
		if (SL_TeamMath.FindBestTargetDeficitTeam(
			m_aActiveTeams,
			counts,
			targets,
			SL_TeamKey.UNASSIGNED,
			selectedTeamKey,
			selectedDeficit
		))
		{
			entry.Set(playerId, selectedTeamKey, "ratio-deficit", selectedDeficit);
			return entry;
		}

		entry.Set(playerId, SL_TeamKey.UNASSIGNED, "no-capacity", 0.0);
		return entry;
	}

	protected int AllocateConnectionGeneration()
	{
		int generation = s_iNextConnectionGeneration;
		s_iNextConnectionGeneration++;
		if (s_iNextConnectionGeneration <= 0)
			s_iNextConnectionGeneration = 1;

		return generation;
	}

	protected void ReconcileConnectedPlayers()
	{
		if (!GetGame())
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		SL_TeamMath.SortPlayerIds(playerIds);
		foreach (int playerId : playerIds)
		{
			if (playerId > 0)
				RegisterConnector(playerId);
		}
	}

	protected void ScheduleConnectorIdentityResolution(int playerId)
	{
		if (m_bIsProxy || playerId <= 0)
			return;

		if (!m_mConnectors.Contains(playerId))
		{
			RegisterConnector(playerId);
			return;
		}

		SL_Connector connector = m_mConnectors.Get(playerId);
		if (!connector)
			return;

		ResolveConnectorIdentityNow(playerId, connector.connectionGeneration);
		if (!m_mConnectors.Contains(playerId))
			return;

		connector = m_mConnectors.Get(playerId);
		if (!connector
			|| connector.identityScope
				== SL_ConnectorIdentityScope.BACKEND_GAME_IDENTITY)
		{
			StopConnectorIdentityResolution(playerId);
			return;
		}

		if (m_mIdentityResolutionGenerations.Contains(playerId)
			&& m_mIdentityResolutionGenerations.Get(playerId)
				== connector.connectionGeneration)
		{
			return;
		}

		m_mIdentityResolutionGenerations.Set(
			playerId,
			connector.connectionGeneration
		);
		m_mIdentityResolutionAttempts.Set(playerId, 0);
		GetGame().GetCallqueue().CallLater(
			RetryConnectorIdentityResolution,
			SL_IDENTITY_RETRY_INTERVAL_MS,
			false,
			playerId,
			connector.connectionGeneration
		);
	}

	protected void RetryConnectorIdentityResolution(
		int playerId,
		int connectionGeneration)
	{
		if (m_bIsProxy
			|| !m_mIdentityResolutionGenerations.Contains(playerId)
			|| m_mIdentityResolutionGenerations.Get(playerId)
				!= connectionGeneration
			|| !m_mConnectors.Contains(playerId))
		{
			return;
		}

		SL_Connector connector = m_mConnectors.Get(playerId);
		if (!connector || connector.connectionGeneration != connectionGeneration)
			return;

		ResolveConnectorIdentityNow(playerId, connectionGeneration);
		if (!m_mConnectors.Contains(playerId))
			return;

		connector = m_mConnectors.Get(playerId);
		if (connector.identityScope
			== SL_ConnectorIdentityScope.BACKEND_GAME_IDENTITY)
		{
			StopConnectorIdentityResolution(playerId);
			return;
		}

		int attempts = m_mIdentityResolutionAttempts.Get(playerId) + 1;
		if (attempts >= SL_MAX_IDENTITY_RETRY_ATTEMPTS)
		{
			// Spawning needs an identity, and a dedicated server without
			// backend access never gets one. A later backend one replaces this.
			if (connector.identityScope == SL_ConnectorIdentityScope.UNRESOLVED)
			{
				CommitConnectorIdentity(
					playerId,
					"00bbbddd-0000-4000-8001-" + connectionGeneration.ToString(12, true),
					SL_ConnectorIdentityScope.LOCAL_SESSION
				);
			}
			PrintFormat(
				"SaltLine: identity resolution window ended playerId=%1 generation=%2 scope=%3",
				playerId,
				connectionGeneration,
				typename.EnumToString(
					SL_ConnectorIdentityScope,
					connector.identityScope
				),
				level: LogLevel.DEBUG
			);
			StopConnectorIdentityResolution(playerId);
			return;
		}

		m_mIdentityResolutionAttempts.Set(playerId, attempts);
		GetGame().GetCallqueue().CallLater(
			RetryConnectorIdentityResolution,
			SL_IDENTITY_RETRY_INTERVAL_MS,
			false,
			playerId,
			connectionGeneration
		);
	}

	protected void StopConnectorIdentityResolution(int playerId)
	{
		m_mIdentityResolutionGenerations.Remove(playerId);
		m_mIdentityResolutionAttempts.Remove(playerId);
	}

	protected bool ResolveConnectorIdentityNow(
		int playerId,
		int connectionGeneration)
	{
		if (!m_mConnectors.Contains(playerId))
			return false;

		SL_Connector connector = m_mConnectors.Get(playerId);
		if (!connector
			|| connector.connectionGeneration != connectionGeneration
			|| connector.identityScope
				== SL_ConnectorIdentityScope.BACKEND_GAME_IDENTITY)
		{
			return false;
		}

		string identityId;
		SL_ConnectorIdentityScope identityScope;
		if (!TryResolveEngineConnectorIdentity(
			playerId,
			identityId,
			identityScope
		))
		{
			return false;
		}

		return CommitConnectorIdentity(playerId, identityId, identityScope);
	}

	protected bool TryResolveEngineConnectorIdentity(
		int playerId,
		out string playerIdentityId,
		out SL_ConnectorIdentityScope identityScope)
	{
		playerIdentityId = "";
		identityScope = SL_ConnectorIdentityScope.UNRESOLVED;
		if (playerId <= 0 || !Replication.IsServer())
			return false;

		// SCR_PlayerIdentityUtils throws when given a positive ID that is not an
		// engine-managed connection. SaltLine also accepts trusted server-owned
		// connectors (including deterministic fixture subjects), so prove the ID
		// belongs to the live PlayerManager set before crossing that engine API.
		if (!GetGame())
			return false;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;
		array<int> enginePlayerIds = {};
		playerManager.GetPlayers(enginePlayerIds);
		if (enginePlayerIds.Find(playerId) < 0)
			return false;

		UUID engineIdentityId = SCR_PlayerIdentityUtils.GetPlayerIdentityId(playerId);
		if (engineIdentityId.IsNull())
			return false;

		string rawIdentityId = engineIdentityId;
		playerIdentityId = NormalizeConnectorIdentity(
			rawIdentityId,
			identityScope
		);
		return !playerIdentityId.IsEmpty();
	}

	protected static string NormalizeConnectorIdentity(
		string playerIdentityId,
		out SL_ConnectorIdentityScope identityScope)
	{
		identityScope = SL_ConnectorIdentityScope.UNRESOLVED;
		if (!UUID.IsUUID(playerIdentityId))
			return "";

		UUID parsedIdentityId = playerIdentityId;
		if (parsedIdentityId.IsNull())
			return "";

		playerIdentityId.ToLower();
		identityScope = SL_ConnectorIdentityScope.BACKEND_GAME_IDENTITY;
		if (playerIdentityId.Length() >= 9
			&& playerIdentityId.Substring(0, 9) == "00bbbddd-")
		{
			identityScope = SL_ConnectorIdentityScope.LOCAL_SESSION;
		}

		return playerIdentityId;
	}

	protected bool CommitConnectorIdentity(
		int playerId,
		string playerIdentityId,
		SL_ConnectorIdentityScope identityScope)
	{
		if (!m_mConnectors.Contains(playerId)
			|| playerIdentityId.IsEmpty()
			|| identityScope == SL_ConnectorIdentityScope.UNRESOLVED)
		{
			return false;
		}

		SL_Connector connector = m_mConnectors.Get(playerId);
		if (!connector)
			return false;

		if (connector.playerIdentityId == playerIdentityId)
			return connector.identityScope == identityScope;

		bool isInitialBinding = connector.identityScope
			== SL_ConnectorIdentityScope.UNRESOLVED
			&& connector.playerIdentityId.IsEmpty();
		bool isTrustedUpgrade = connector.identityScope
			== SL_ConnectorIdentityScope.LOCAL_SESSION
			&& identityScope
				== SL_ConnectorIdentityScope.BACKEND_GAME_IDENTITY;
		if (!isInitialBinding && !isTrustedUpgrade)
		{
			PrintFormat(
				"SaltLine: rejected identity transition playerId=%1 generation=%2 previousScope=%3 currentScope=%4",
				playerId,
				connector.connectionGeneration,
				typename.EnumToString(
					SL_ConnectorIdentityScope,
					connector.identityScope
				),
				typename.EnumToString(
					SL_ConnectorIdentityScope,
					identityScope
				),
				level: LogLevel.WARNING
			);
			return false;
		}

		if (IsIdentityConnectedElsewhere(playerId, playerIdentityId))
		{
			PrintFormat(
				"SaltLine: rejected duplicate player identity playerId=%1 identityHash=%2",
				playerId,
				playerIdentityId.Hash(),
				level: LogLevel.WARNING
			);
			return false;
		}

		string previousIdentityId = connector.playerIdentityId;
		SL_ConnectorIdentityScope previousScope = connector.identityScope;
		if (isTrustedUpgrade
			&& !MigrateTrustedConnectorIdentityState(
				previousIdentityId,
				playerIdentityId
			))
		{
			PrintFormat(
				"SaltLine: rejected local-to-backend identity migration playerId=%1 previousHash=%2 currentHash=%3",
				playerId,
				previousIdentityId.Hash(),
				playerIdentityId.Hash(),
				level: LogLevel.WARNING
			);
			return false;
		}

		connector.CommitPlayerIdentity(playerIdentityId, identityScope);
		if (identityScope
			== SL_ConnectorIdentityScope.BACKEND_GAME_IDENTITY)
		{
			StopConnectorIdentityResolution(playerId);
		}
		RefreshConnectorPlayerName(connector);
		if (isInitialBinding)
			RecordExistingAssignmentForIdentity(connector);
		RefreshLockedRosterEntryMetadata(playerId);

		if (m_OnConnectorIdentityChanged)
		{
			m_OnConnectorIdentityChanged.Invoke(
				playerId,
				connector.connectionGeneration,
				connector.identityRevision,
				previousIdentityId,
				connector.playerIdentityId,
				previousScope,
				connector.identityScope
			);
		}

		PrintFormat(
			"SaltLine: connector identity committed playerId=%1 generation=%2 revision=%3 scope=%4 identityHash=%5",
			playerId,
			connector.connectionGeneration,
			connector.identityRevision,
			typename.EnumToString(
				SL_ConnectorIdentityScope,
				connector.identityScope
			),
			connector.playerIdentityId.Hash(),
			level: LogLevel.DEBUG
		);
		return true;
	}

	protected bool MigrateTrustedConnectorIdentityState(
		string previousIdentityId,
		string currentIdentityId)
	{
		if (previousIdentityId.IsEmpty()
			|| currentIdentityId.IsEmpty()
			|| previousIdentityId == currentIdentityId)
		{
			return false;
		}

		SL_PlayerMatchHistory previousHistory;
		if (m_mPlayerMatchHistory.Contains(previousIdentityId))
			previousHistory = m_mPlayerMatchHistory.Get(previousIdentityId);
		SL_PlayerMatchHistory currentHistory;
		if (m_mPlayerMatchHistory.Contains(currentIdentityId))
			currentHistory = m_mPlayerMatchHistory.Get(currentIdentityId);

		if (previousHistory
			&& currentHistory
			&& previousHistory.HasActiveTeamForMatch(m_iMatchSequence)
			&& currentHistory.HasActiveTeamForMatch(m_iMatchSequence)
			&& previousHistory.activeTeamKey != currentHistory.activeTeamKey)
		{
			return false;
		}

		bool hasPreviousReservation =
			m_mActiveRejoinReservations.Contains(previousIdentityId);
		bool hasCurrentReservation =
			m_mActiveRejoinReservations.Contains(currentIdentityId);
		if (hasPreviousReservation
			&& hasCurrentReservation
			&& m_mActiveRejoinReservations.Get(previousIdentityId)
				!= m_mActiveRejoinReservations.Get(currentIdentityId))
		{
			return false;
		}

		SL_PlayerMatchHistory migratedHistory = BuildMigratedPlayerHistory(
			previousHistory,
			currentHistory,
			currentIdentityId
		);

		// All checks are complete. The remaining operations are deterministic and
		// are committed before connector metadata or consumer events change.
		if (migratedHistory)
			m_mPlayerMatchHistory.Set(currentIdentityId, migratedHistory);
		if (m_mPlayerMatchHistory.Contains(previousIdentityId))
			m_mPlayerMatchHistory.Remove(previousIdentityId);

		if (hasPreviousReservation)
		{
			m_mActiveRejoinReservations.Set(
				currentIdentityId,
				m_mActiveRejoinReservations.Get(previousIdentityId)
			);
			m_mActiveRejoinReservations.Remove(previousIdentityId);
		}

		return true;
	}

	protected SL_PlayerMatchHistory BuildMigratedPlayerHistory(
		SL_PlayerMatchHistory previousHistory,
		SL_PlayerMatchHistory currentHistory,
		string currentIdentityId)
	{
		if (!previousHistory && !currentHistory)
			return null;

		SL_PlayerMatchHistory migrated =
			new SL_PlayerMatchHistory(currentIdentityId);
		if (currentHistory)
		{
			migrated.latestPlayerName = currentHistory.latestPlayerName;
			migrated.activeMatchSequence = currentHistory.activeMatchSequence;
			migrated.activeTeamKey = currentHistory.activeTeamKey;
			migrated.activeRejoinReserved = currentHistory.activeRejoinReserved;
			InsertMigratedHistoryEntries(
				migrated,
				currentHistory,
				currentIdentityId
			);
		}

		if (previousHistory)
		{
			if (!previousHistory.latestPlayerName.IsEmpty())
				migrated.latestPlayerName = previousHistory.latestPlayerName;
			if (previousHistory.HasActiveTeamForMatch(m_iMatchSequence)
				|| !currentHistory
				|| !currentHistory.HasActiveTeamForMatch(m_iMatchSequence))
			{
				migrated.activeMatchSequence = previousHistory.activeMatchSequence;
				migrated.activeTeamKey = previousHistory.activeTeamKey;
				migrated.activeRejoinReserved =
					previousHistory.activeRejoinReserved;
			}
			migrated.activeRejoinReserved = migrated.activeRejoinReserved
				|| previousHistory.activeRejoinReserved;
			InsertMigratedHistoryEntries(
				migrated,
				previousHistory,
				currentIdentityId
			);
		}

		while (migrated.assignments.Count() > GetHistoryEntryLimit())
			migrated.assignments.Remove(0);
		migrated.RekeyIdentity(currentIdentityId);
		return migrated;
	}

	protected void InsertMigratedHistoryEntries(
		SL_PlayerMatchHistory destination,
		SL_PlayerMatchHistory source,
		string currentIdentityId)
	{
		if (!destination || !source)
			return;

		foreach (SL_AssignmentHistoryEntry sourceEntry : source.assignments)
		{
			if (!sourceEntry)
				continue;

			SL_AssignmentHistoryEntry entry = sourceEntry.CreateRuntimeCopy();
			entry.playerIdentityId = currentIdentityId;
			int insertAt = destination.assignments.Count();
			for (int index = 0; index < destination.assignments.Count(); index++)
			{
				SL_AssignmentHistoryEntry existing =
					destination.assignments[index];
				if (existing && entry.timestampMs < existing.timestampMs)
				{
					insertAt = index;
					break;
				}
			}
			destination.assignments.InsertAt(entry, insertAt);
		}
	}

	protected void RefreshConnectorPlayerName(SL_Connector connector)
	{
		if (!connector)
			return;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;

		string observedName = playerManager.GetPlayerName(connector.playerId);
		if (!observedName.IsEmpty())
			connector.SetPlayerName(observedName);
	}

	protected bool IsIdentityConnectedElsewhere(int playerId, string playerIdentityId)
	{
		foreach (int connectedPlayerId : m_aConnectorIds)
		{
			if (connectedPlayerId == playerId || !m_mConnectors.Contains(connectedPlayerId))
				continue;

			if (m_mConnectors.Get(connectedPlayerId).playerIdentityId == playerIdentityId)
				return true;
		}

		return false;
	}

	protected SL_PlayerMatchHistory GetOrCreatePlayerMatchHistory(string playerIdentityId)
	{
		if (playerIdentityId.IsEmpty())
			return null;

		if (!m_mPlayerMatchHistory.Contains(playerIdentityId))
			m_mPlayerMatchHistory.Set(playerIdentityId, new SL_PlayerMatchHistory(playerIdentityId));

		return m_mPlayerMatchHistory.Get(playerIdentityId);
	}

	protected void UpdateHistoryPlayerName(SL_Connector connector)
	{
		if (!connector || connector.playerIdentityId.IsEmpty())
			return;

		if (m_mPlayerMatchHistory.Contains(connector.playerIdentityId))
			m_mPlayerMatchHistory.Get(connector.playerIdentityId).SetLatestPlayerName(connector.playerName);
	}

	protected int GetHistoryEntryLimit()
	{
		int maximumEntries = MaximumHistoryEntries;
		if (maximumEntries < 1)
			return SL_DEFAULT_MAX_HISTORY_ENTRIES;

		if (maximumEntries > SL_MAX_HISTORY_ENTRIES)
			return SL_MAX_HISTORY_ENTRIES;

		return maximumEntries;
	}

	protected string GetLastHistoricalTeamKey(string playerIdentityId)
	{
		if (playerIdentityId.IsEmpty() || !m_mPlayerMatchHistory.Contains(playerIdentityId))
			return SL_TeamKey.UNASSIGNED;

		return m_mPlayerMatchHistory.Get(playerIdentityId).GetLastAssignedTeamKey();
	}

	protected void RecordAssignmentForConnector(
		SL_Connector connector,
		SL_RosterEntry entry,
		bool isActiveMatchAssignment)
	{
		if (!connector || !entry || !isActiveMatchAssignment
			|| entry.teamKey.IsEmpty()
			|| connector.playerIdentityId.IsEmpty())
		{
			return;
		}

		SL_PlayerMatchHistory history = GetOrCreatePlayerMatchHistory(connector.playerIdentityId);
		history.RecordAssignment(
			m_iMatchSequence,
			entry.playerId,
			entry.playerName,
			entry.teamKey,
			entry.teamName,
			GetOperationTimestampMs(),
			entry.resolutionStep,
			GetHistoryEntryLimit(),
			true
		);
	}

	protected void RecordExistingAssignmentForIdentity(SL_Connector connector)
	{
		if (!connector || !m_bRosterLocked || connector.playerIdentityId.IsEmpty()
			|| !m_mAssignments.Contains(connector.playerId))
		{
			return;
		}

		string teamKey = m_mAssignments.Get(connector.playerId);
		if (teamKey.IsEmpty())
			return;

		SL_RosterEntry entry = new SL_RosterEntry();
		entry.Set(connector.playerId, teamKey, "identity-backfill", 0.0);
		PopulateRosterEntryLogMetadata(entry, connector);
		RecordAssignmentForConnector(connector, entry, true);
	}

	protected void ReserveActiveRejoinTeam(SL_Connector connector, string teamKey)
	{
		if (!m_bRosterLocked || !RestoreActiveRejoinTeam || !connector
			|| connector.playerIdentityId.IsEmpty()
			|| teamKey.IsEmpty())
		{
			return;
		}

		SL_PlayerMatchHistory history = GetOrCreatePlayerMatchHistory(connector.playerIdentityId);
		if (!history.HasActiveTeamForMatch(m_iMatchSequence))
			return;

		if (ReserveActiveRejoinSlot)
		{
			m_mActiveRejoinReservations.Set(connector.playerIdentityId, teamKey);
			history.MarkActiveRejoinReserved();
		}
	}

	protected void ClearActiveRejoinReservation(string playerIdentityId)
	{
		if (playerIdentityId.IsEmpty())
			return;

		if (m_mActiveRejoinReservations.Contains(playerIdentityId))
			m_mActiveRejoinReservations.Remove(playerIdentityId);

		if (m_mPlayerMatchHistory.Contains(playerIdentityId))
			m_mPlayerMatchHistory.Get(playerIdentityId).ClaimActiveRejoin();
	}

	protected void ClearActiveMatchTeam(string playerIdentityId)
	{
		if (playerIdentityId.IsEmpty())
			return;

		ClearActiveRejoinReservation(playerIdentityId);
		if (m_mPlayerMatchHistory.Contains(playerIdentityId))
			m_mPlayerMatchHistory.Get(playerIdentityId).ClearActiveMatchState();
	}

	protected string ClaimActiveRejoinTeam(SL_Connector connector)
	{
		if (!m_bRosterLocked || !RestoreActiveRejoinTeam || !connector
			|| connector.playerIdentityId.IsEmpty()
			|| !m_mPlayerMatchHistory.Contains(connector.playerIdentityId))
		{
			return SL_TeamKey.UNASSIGNED;
		}

		SL_PlayerMatchHistory history = m_mPlayerMatchHistory.Get(connector.playerIdentityId);
		if (!history.HasActiveTeamForMatch(m_iMatchSequence))
			return SL_TeamKey.UNASSIGNED;

		string teamKey = history.activeTeamKey;
		SL_TeamDefinition team = SL_TeamMath.FindTeam(m_aActiveTeams, teamKey);
		if (!team)
		{
			ClearActiveMatchTeam(connector.playerIdentityId);
			return SL_TeamKey.UNASSIGNED;
		}

		if (m_mActiveRejoinReservations.Contains(connector.playerIdentityId))
		{
			m_mRollbackRejoinReservations.Set(connector.playerId, teamKey);
			m_mActiveRejoinReservations.Remove(connector.playerIdentityId);
			history.ClaimActiveRejoin();
			return teamKey;
		}

		map<string, int> counts = GetTeamCounts();
		if (SL_TeamMath.GetTeamCount(counts, teamKey) >= team.hardLimit)
			return SL_TeamKey.UNASSIGNED;

		history.ClaimActiveRejoin();
		return teamKey;
	}

	protected int GetEffectiveEligibleCount()
	{
		return GetEligibleConnectorIds().Count() + GetActiveRejoinReservationCount();
	}

	protected void PopulateRosterEntryLogMetadata(SL_RosterEntry entry, SL_Connector connector)
	{
		if (!entry)
			return;

		if (!connector && m_mConnectors.Contains(entry.playerId))
			connector = m_mConnectors.Get(entry.playerId);

		string playerName = "";
		string playerIdentityId = "";
		if (connector)
		{
			RefreshConnectorPlayerName(connector);
			playerName = connector.playerName;
			playerIdentityId = connector.playerIdentityId;
		}

		string teamName = "";
		SL_TeamDefinition team = SL_TeamMath.FindTeam(m_aActiveTeams, entry.teamKey);
		if (team)
			teamName = team.name;

		entry.SetLoggingMetadata(playerName, playerIdentityId, teamName);
	}

	protected array<int> GetEligibleConnectorIds()
	{
		array<int> eligibleIds = {};
		foreach (int playerId : m_aConnectorIds)
		{
			if (m_mConnectors.Contains(playerId) && m_mConnectors.Get(playerId).eligible)
				eligibleIds.Insert(playerId);
		}
		return eligibleIds;
	}

	// This intentionally excludes rejoin reservations. A player who is absent
	// has yielded only a soft replacement-bot slot; a reconnect immediately
	// lowers the desired replacement target again before its actor is spawned.
	protected map<string, int> GetAssignedHumanTeamCounts()
	{
		map<string, int> counts = CreateEmptyTeamCounts();
		foreach (int playerId, string teamKey : m_mAssignments)
		{
			if (counts.Contains(teamKey))
				counts.Set(teamKey, counts.Get(teamKey) + 1);
		}

		return counts;
	}

	protected void SynchronizeBotSlots()
	{
		array<string> slotKeys = {};
		map<string, ref SL_BotSlot> slots = new map<string, ref SL_BotSlot>();
		foreach (SL_TeamDefinition team : m_aActiveTeams)
		{
			if (!team || !team.enabled)
				continue;

			for (int index = 0; index < team.replacementBotCount; index++)
				SynchronizeBotSlot(slots, slotKeys, team, index);
		}

		m_mBotSlots = slots;
		m_aBotSlotKeys = slotKeys;
		RefreshBotSlotTargets();
	}

	protected void SynchronizeBotSlot(
		map<string, ref SL_BotSlot> slots,
		array<string> slotKeys,
		SL_TeamDefinition team,
		int slotIndex)
	{
		string botKey = string.Format("%1:%2:replacement:%3", team.botKeyNamespace, team.teamKey, slotIndex);
		SL_BotSlot slot;
		if (m_mBotSlots.Contains(botKey))
			slot = m_mBotSlots.Get(botKey);
		else
			slot = new SL_BotSlot();

		slot.botKey = botKey;
		slot.teamKey = team.teamKey;
		slot.teamName = team.name;
		slot.slotIndex = slotIndex;
		slots.Set(botKey, slot);
		slotKeys.Insert(botKey);
	}

	protected void RefreshBotSlotTargets()
	{
		m_iDesiredBotSlotCount = 0;
		map<string, int> humanCounts = GetAssignedHumanTeamCounts();
		foreach (SL_TeamDefinition team : m_aActiveTeams)
		{
			if (!team || !team.enabled)
				continue;

			int assignedHumanCount = SL_TeamMath.GetTeamCount(humanCounts, team.teamKey);
			int desiredReplacementCount = SL_TeamMath.GetDesiredReplacementBotCount(
				team.softLimit,
				team.replacementBotCount,
				assignedHumanCount
			);

			foreach (string botKey : m_aBotSlotKeys)
			{
				if (!m_mBotSlots.Contains(botKey))
					continue;

				SL_BotSlot slot = m_mBotSlots.Get(botKey);
				if (slot.teamKey != team.teamKey)
					continue;

				slot.desired = slot.slotIndex < desiredReplacementCount;
				if (slot.desired)
					m_iDesiredBotSlotCount++;
			}
		}

		RefreshBotPopulationDiagnosticsInSnapshots();
	}

	protected void RefreshBotPopulationDiagnosticsInSnapshots()
	{
		if (m_bRosterLocked && m_LockedRosterDiagnostics)
		{
			SL_TeamRoster roster = m_LockedRosterDiagnostics.CreateRuntimeCopy();
			RefreshLockedRosterSnapshot(roster);
			m_LockedRosterDiagnostics = roster;
			m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
			PublishTeamDisplayStateIfChanged();
			return;
		}

		if (m_LastRosterDiagnostics)
			PopulateBotPopulationDiagnostics(m_LastRosterDiagnostics);

		PublishTeamDisplayStateIfChanged();
	}

	protected array<ref SL_TeamBotPopulation> BuildBotPopulationDiagnostics()
	{
		array<ref SL_TeamBotPopulation> populations = {};
		map<string, int> humanCounts = GetAssignedHumanTeamCounts();
		foreach (SL_TeamDefinition team : m_aActiveTeams)
		{
			if (!team || !team.enabled)
				continue;

			SL_TeamBotPopulation population = new SL_TeamBotPopulation();
			population.teamKey = team.teamKey;
			population.teamName = team.name;
			population.hardLimit = team.hardLimit;
			population.assignedHumanCount = SL_TeamMath.GetTeamCount(humanCounts, team.teamKey);
			population.replacementBotCount = team.replacementBotCount;

			foreach (string botKey : m_aBotSlotKeys)
			{
				if (!m_mBotSlots.Contains(botKey))
					continue;

				SL_BotSlot slot = m_mBotSlots.Get(botKey);
				if (slot.teamKey != team.teamKey)
					continue;

				if (slot.desired)
					population.desiredReplacementBotCount++;
				if (slot.actorPresent)
					population.presentReplacementBotCount++;
			}

			population.retirementPendingBotCount = Math.Max(
				population.presentReplacementBotCount
					- population.desiredReplacementBotCount,
				0
			);
			population.missingDesiredBotActorCount = Math.Max(
				population.desiredReplacementBotCount
					- population.presentReplacementBotCount,
				0
			);
			populations.Insert(population);
		}

		return populations;
	}

	protected SL_TeamBotPopulation FindBotPopulation(string teamKey)
	{
		array<ref SL_TeamBotPopulation> populations = BuildBotPopulationDiagnostics();
		foreach (SL_TeamBotPopulation population : populations)
		{
			if (population && population.teamKey == teamKey)
				return population;
		}

		return null;
	}

	protected map<string, int> CreateEmptyTeamCounts()
	{
		map<string, int> counts = new map<string, int>();
		foreach (SL_TeamDefinition team : m_aActiveTeams)
		{
			if (team && team.enabled)
				counts.Set(team.teamKey, 0);
		}
		return counts;
	}

	protected int CountAssignedEntries(SL_TeamRoster roster)
	{
		if (!roster)
			return 0;

		int count = 0;
		foreach (SL_RosterEntry entry : roster.entries)
		{
			if (entry && !entry.teamKey.IsEmpty())
				count++;
		}
		return count;
	}

	protected SL_TeamRoster CreateRoster(int mode)
	{
		SL_TeamRoster roster = new SL_TeamRoster();
		roster.mode = mode;
		roster.activeRejoinReservationCount = GetActiveRejoinReservationCount();
		roster.matchSequence = m_iMatchSequence;
		PopulateBotPopulationDiagnostics(roster);
		roster.operationTimestampMs = GetOperationTimestampMs();
		return roster;
	}

	protected void PopulateBotPopulationDiagnostics(SL_TeamRoster roster)
	{
		if (!roster)
			return;

		roster.botPopulations = BuildBotPopulationDiagnostics();
	}

	protected float GetOperationTimestampMs()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return 0;

		return world.GetWorldTime();
	}

	protected void AddUnresolvedEntries(SL_TeamRoster roster, array<int> playerIds, string reason)
	{
		foreach (int playerId : playerIds)
		{
			SL_RosterEntry entry = new SL_RosterEntry();
			entry.Set(playerId, SL_TeamKey.UNASSIGNED, reason, 0.0);
			SL_Connector connector;
			if (m_mConnectors.Contains(playerId))
				connector = m_mConnectors.Get(playerId);
			PopulateRosterEntryLogMetadata(entry, connector);
			roster.entries.Insert(entry);
		}
	}

	protected void RefreshLockedRosterEntryMetadata(int playerId)
	{
		if (!m_bRosterLocked || !m_LockedRosterDiagnostics || !m_mConnectors.Contains(playerId))
			return;

		SL_TeamRoster roster = m_LockedRosterDiagnostics.CreateRuntimeCopy();
		foreach (SL_RosterEntry entry : roster.entries)
		{
			if (!entry || entry.playerId != playerId)
				continue;

			PopulateRosterEntryLogMetadata(entry, m_mConnectors.Get(playerId));
			RefreshLockedRosterSnapshot(roster);
			m_LockedRosterDiagnostics = roster;
			m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
			return;
		}
	}

	protected void UpdateLockedRosterEntry(SL_RosterEntry entry)
	{
		if (!m_bRosterLocked || !entry)
			return;

		SL_TeamRoster roster;
		if (m_LockedRosterDiagnostics)
			roster = m_LockedRosterDiagnostics.CreateRuntimeCopy();
		else
			roster = CreateRoster(SL_SelectionMode.SL_MODE_AUTO_ASSIGN);

		bool replaced = false;
		for (int index = 0; index < roster.entries.Count(); index++)
		{
			if (roster.entries[index].playerId != entry.playerId)
				continue;

			roster.entries[index] = entry.CreateRuntimeCopy();
			replaced = true;
			break;
		}

		if (!replaced)
		{
			roster.entries.Insert(entry.CreateRuntimeCopy());
			if (!roster.assignmentOrder.Contains(entry.playerId))
				roster.assignmentOrder.Insert(entry.playerId);
		}

		RefreshLockedRosterSnapshot(roster);
		m_LockedRosterDiagnostics = roster;
	}

	protected void RemoveLockedRosterEntry(int playerId)
	{
		if (!m_bRosterLocked || !m_LockedRosterDiagnostics)
			return;

		SL_TeamRoster roster = m_LockedRosterDiagnostics.CreateRuntimeCopy();
		for (int index = 0; index < roster.entries.Count(); index++)
		{
			if (roster.entries[index].playerId != playerId)
				continue;

			roster.entries.Remove(index);
			break;
		}
		roster.assignmentOrder.RemoveItem(playerId);

		RefreshLockedRosterSnapshot(roster);
		m_LockedRosterDiagnostics = roster;
		m_LastRosterDiagnostics = roster.CreateRuntimeCopy();
	}

	protected void RefreshLockedRosterSnapshot(SL_TeamRoster roster)
	{
		if (!roster)
			return;

		roster.eligibleCount = GetEligibleConnectorIds().Count();
		roster.activeRejoinReservationCount = GetActiveRejoinReservationCount();
		roster.matchSequence = m_iMatchSequence;
		map<string, int> targets;
		if (SL_TeamMath.BuildTargets(m_aActiveTeams, GetEffectiveEligibleCount(), targets))
			roster.resolvedTargets = targets;
		else
			roster.resolvedTargets = new map<string, int>();

		PopulateBotPopulationDiagnostics(roster);
		roster.operationTimestampMs = GetOperationTimestampMs();
	}

	protected string FormatPlayerIdOrder(array<int> playerIds)
	{
		string result = "";
		if (!playerIds)
			return result;

		foreach (int index, int playerId : playerIds)
		{
			if (index >= 0)
				result += ",";
			result += playerId.ToString();
		}

		return result;
	}

	protected array<ref SL_TeamDefinition> CopyTeamDefinitions(array<ref SL_TeamDefinition> teams)
	{
		array<ref SL_TeamDefinition> copies = {};
		if (!teams)
			return copies;

		foreach (SL_TeamDefinition team : teams)
		{
			if (team)
				copies.Insert(team.CreateRuntimeCopy());
		}
		return copies;
	}

	protected array<ref SL_TeamPoint> CopyTeamPoints(array<ref SL_TeamPoint> points)
	{
		array<ref SL_TeamPoint> copies = {};
		if (!points)
			return copies;

		foreach (SL_TeamPoint point : points)
		{
			if (point)
				copies.Insert(point.CreateRuntimeCopy());
		}

		return copies;
	}

	protected void PublishTeamDisplayState()
	{
		PublishTeamDisplayStateIfChanged();
	}

	protected void PublishTeamDisplayStateIfChanged()
	{
		if (m_bIsProxy)
			return;

		array<ref SL_TeamDisplayInfo> snapshot = BuildTeamDisplaySnapshot();
		int count = Math.Min(m_aActiveTeams.Count(), SL_MAX_DISPLAY_TEAMS);
		if (IsTeamDisplaySnapshotEqual(snapshot, count))
			return;
		bool metadataChanged = !IsTeamDisplayMetadataSnapshotEqual(
			snapshot,
			count
		);

		for (int clearIndex = 0; clearIndex < SL_MAX_DISPLAY_TEAMS; clearIndex++)
			SetDisplayTeamSlot(clearIndex, null);
		for (int index = 0; index < snapshot.Count(); index++)
			SetDisplayTeamSlot(index, snapshot[index]);

		m_iDisplayTeamCount = count;
		m_bDisplayRosterLocked = m_bRosterLocked;
		m_bDisplaySelectionWindowOpen = m_bSelectionWindowOpen;
		if (metadataChanged)
			m_iDisplayMetadataRevision++;
		m_iDisplayRevision++;
		Replication.BumpMe();
		// Replication callbacks refresh remote clients. A listen server owns the
		// authoritative component locally, so it also needs an immediate refresh
		// notification for its open selector.
		OnTeamDisplayStateReplicated();
	}

	protected array<ref SL_TeamDisplayInfo> BuildTeamDisplaySnapshot()
	{
		array<ref SL_TeamDisplayInfo> snapshot = {};
		map<string, int> humanCounts = GetAssignedHumanTeamCounts();
		map<string, int> capacityCounts = GetTeamCounts();
		array<ref SL_TeamBotPopulation> botPopulations = BuildBotPopulationDiagnostics();
		int count = Math.Min(m_aActiveTeams.Count(), SL_MAX_DISPLAY_TEAMS);
		for (int index = 0; index < count; index++)
		{
			SL_TeamDefinition team = m_aActiveTeams[index];
			if (!team)
				continue;

			LocalizedString resolvedName = team.displayName;
			if (resolvedName.IsEmpty())
				resolvedName = string.Format("Team %1", team.teamKey);

			int resolvedColor = team.GetResolvedDisplayColor();
			Color color = Color.FromInt(resolvedColor);
			if (!color || color.A() <= 0)
				resolvedColor = Color.GRAY;

			string resolvedColorName = team.colorName;
			if (resolvedColorName.IsEmpty())
				resolvedColorName = "unspecified";

			int humans = SL_TeamMath.GetTeamCount(humanCounts, team.teamKey);
			int bots;
			SL_TeamBotPopulation population = FindBotPopulationIn(botPopulations, team.teamKey);
			if (population)
				bots = population.presentReplacementBotCount;

			int reason = SL_TeamAvailabilityReason.SL_TEAM_AVAILABLE;
			if (!team.enabled)
				reason = SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_DISABLED;
			else if (!m_bSelectionWindowOpen)
				reason = SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_SELECTION_CLOSED;
			else if (SL_TeamMath.GetTeamCount(capacityCounts, team.teamKey) >= team.hardLimit)
				reason = SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_FULL;

			SL_TeamDisplayInfo displayInfo = new SL_TeamDisplayInfo();
			displayInfo.Set(
				team.teamKey,
				resolvedName,
				team.tagline,
				resolvedColor,
				resolvedColorName,
				reason == SL_TeamAvailabilityReason.SL_TEAM_AVAILABLE,
				team.logoFavicon,
				team.logoImage,
				team.logoAltText,
				humans,
				bots,
				humans + bots,
				team.hardLimit,
				reason
			);
			displayInfo.SetSelectionSmokeEffect(team.selectionSmokeEffect);
			snapshot.Insert(displayInfo);
		}
		return snapshot;
	}

	protected SL_TeamBotPopulation FindBotPopulationIn(
		array<ref SL_TeamBotPopulation> populations,
		string teamKey)
	{
		foreach (SL_TeamBotPopulation population : populations)
		{
			if (population && population.teamKey == teamKey)
				return population;
		}
		return null;
	}

	protected bool IsTeamDisplaySnapshotEqual(
		array<ref SL_TeamDisplayInfo> snapshot,
		int count)
	{
		if (m_iDisplayTeamCount != count
			|| m_bDisplayRosterLocked != m_bRosterLocked
			|| m_bDisplaySelectionWindowOpen != m_bSelectionWindowOpen
			|| snapshot.Count() != count)
		{
			return false;
		}

		for (int index = 0; index < count; index++)
		{
			if (!IsTeamDisplayInfoEqual(snapshot[index], GetDisplayTeamSlot(index)))
				return false;
		}
		return true;
	}

	protected bool IsTeamDisplayMetadataSnapshotEqual(
		array<ref SL_TeamDisplayInfo> snapshot,
		int count)
	{
		if (m_iDisplayTeamCount != count || snapshot.Count() != count)
			return false;

		for (int index = 0; index < count; index++)
		{
			SL_TeamDisplayInfo left = snapshot[index];
			SL_TeamDisplayInfo right = GetDisplayTeamSlot(index);
			if (!left || !right
				|| left.teamKey != right.teamKey
				|| left.displayName != right.displayName
				|| left.tagline != right.tagline
				|| left.displayColor != right.displayColor
				|| left.colorName != right.colorName
				|| left.selectionSmokeEffect != right.selectionSmokeEffect
				|| left.GetLogoKind() != right.GetLogoKind()
				|| left.GetLogoValue() != right.GetLogoValue()
				|| left.logoAltText != right.logoAltText
				|| left.maxPlayerCount != right.maxPlayerCount)
			{
				return false;
			}
		}

		return true;
	}

	protected bool IsTeamDisplayInfoEqual(SL_TeamDisplayInfo left, SL_TeamDisplayInfo right)
	{
		if (!left || !right)
			return false;
		if (left.teamKey != right.teamKey
			|| left.displayName != right.displayName
			|| left.tagline != right.tagline
			|| left.displayColor != right.displayColor
			|| left.colorName != right.colorName
			|| left.selectionSmokeEffect != right.selectionSmokeEffect)
		{
			return false;
		}
		if (left.GetLogoKind() != right.GetLogoKind()
			|| left.GetLogoValue() != right.GetLogoValue()
			|| left.logoAltText != right.logoAltText)
		{
			return false;
		}
		if (left.humanPlayerCount != right.humanPlayerCount
			|| left.botPlayerCount != right.botPlayerCount
			|| left.totalPlayerCount != right.totalPlayerCount
			|| left.maxPlayerCount != right.maxPlayerCount)
		{
			return false;
		}

		return left.selectable == right.selectable
			&& left.unavailableReason == right.unavailableReason;
	}

	protected void OnTeamDisplayStateReplicated()
	{
		SL_TeamSelectionScreen.OnDisplayStateChanged();
		TryAcknowledgeLocalTeamDisplayMetadata();
	}

	protected void TryAcknowledgeLocalTeamDisplayMetadata()
	{
		if (!m_bGameModeRunning || System.IsConsoleApp()
			|| !IsTeamDisplayStateReady() || !GetGame())
		{
			return;
		}

		PlayerController controller = GetGame().GetPlayerController();
		SCR_PlayerFactionAffiliationComponent affiliation;
		if (controller)
		{
			affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				controller.FindComponent(SCR_PlayerFactionAffiliationComponent)
			);
		}
		if (affiliation
			&& affiliation.SL_IsTeamDisplayMetadataAcknowledged(
				m_iDisplayMetadataRevision))
		{
			m_bLocalDisplayMetadataAckRetryScheduled = false;
			return;
		}

		if (affiliation)
		{
			affiliation.SL_AcknowledgeTeamDisplayMetadata(
				m_iDisplayMetadataRevision
			);
		}
		ScheduleLocalTeamDisplayMetadataAcknowledgement();
	}

	protected void ScheduleLocalTeamDisplayMetadataAcknowledgement()
	{
		if (m_bLocalDisplayMetadataAckRetryScheduled || !GetGame())
			return;

		m_bLocalDisplayMetadataAckRetryScheduled = true;
		GetGame().GetCallqueue().CallLater(
			RetryAcknowledgeLocalTeamDisplayMetadata,
			SL_DISPLAY_METADATA_ACK_RETRY_MS,
			false
		);
	}

	protected void RetryAcknowledgeLocalTeamDisplayMetadata()
	{
		m_bLocalDisplayMetadataAckRetryScheduled = false;
		TryAcknowledgeLocalTeamDisplayMetadata();
	}

	protected void SetDisplayTeamSlot(int index, SL_TeamDisplayInfo displayInfo)
	{
		string teamKey;
		LocalizedString teamName;
		LocalizedString teamTagline;
		int teamColor = Color.GRAY;
		string teamColorName;
		ResourceName teamSelectionSmokeEffect;
		int teamLogoKind;
		string teamLogoValue;
		LocalizedString teamLogoAltText;
		bool selectable;
		int humanCount;
		int botCount;
		int totalCount;
		int maxCount;
		int unavailableReason;
		if (displayInfo)
		{
			teamKey = displayInfo.teamKey;
			teamName = displayInfo.displayName;
			teamTagline = displayInfo.tagline;
			teamColor = displayInfo.displayColor;
			teamColorName = displayInfo.colorName;
			teamSelectionSmokeEffect = displayInfo.selectionSmokeEffect;
			teamLogoKind = displayInfo.GetLogoKind();
			teamLogoValue = displayInfo.GetLogoValue();
			teamLogoAltText = displayInfo.logoAltText;
			selectable = displayInfo.selectable;
			humanCount = displayInfo.humanPlayerCount;
			botCount = displayInfo.botPlayerCount;
			totalCount = displayInfo.totalPlayerCount;
			maxCount = displayInfo.maxPlayerCount;
			unavailableReason = displayInfo.unavailableReason;
		}

		switch (index)
		{
			case 0:
				m_sDisplayTeam0Key = teamKey;
				m_sDisplayTeam0Name = teamName;
				m_sDisplayTeam0Tagline = teamTagline;
				m_iDisplayTeam0Color = teamColor;
				m_sDisplayTeam0ColorName = teamColorName;
				m_sDisplayTeam0SelectionSmokeEffect = teamSelectionSmokeEffect;
				m_iDisplayTeam0LogoKind = teamLogoKind;
				m_sDisplayTeam0LogoValue = teamLogoValue;
				m_sDisplayTeam0LogoAltText = teamLogoAltText;
				m_bDisplayTeam0Selectable = selectable;
				m_iDisplayTeam0HumanCount = humanCount;
				m_iDisplayTeam0BotCount = botCount;
				m_iDisplayTeam0TotalCount = totalCount;
				m_iDisplayTeam0MaxCount = maxCount;
				m_iDisplayTeam0UnavailableReason = unavailableReason;
				break;
			case 1:
				m_sDisplayTeam1Key = teamKey;
				m_sDisplayTeam1Name = teamName;
				m_sDisplayTeam1Tagline = teamTagline;
				m_iDisplayTeam1Color = teamColor;
				m_sDisplayTeam1ColorName = teamColorName;
				m_sDisplayTeam1SelectionSmokeEffect = teamSelectionSmokeEffect;
				m_iDisplayTeam1LogoKind = teamLogoKind;
				m_sDisplayTeam1LogoValue = teamLogoValue;
				m_sDisplayTeam1LogoAltText = teamLogoAltText;
				m_bDisplayTeam1Selectable = selectable;
				m_iDisplayTeam1HumanCount = humanCount;
				m_iDisplayTeam1BotCount = botCount;
				m_iDisplayTeam1TotalCount = totalCount;
				m_iDisplayTeam1MaxCount = maxCount;
				m_iDisplayTeam1UnavailableReason = unavailableReason;
				break;
			case 2:
				m_sDisplayTeam2Key = teamKey;
				m_sDisplayTeam2Name = teamName;
				m_sDisplayTeam2Tagline = teamTagline;
				m_iDisplayTeam2Color = teamColor;
				m_sDisplayTeam2ColorName = teamColorName;
				m_sDisplayTeam2SelectionSmokeEffect = teamSelectionSmokeEffect;
				m_iDisplayTeam2LogoKind = teamLogoKind;
				m_sDisplayTeam2LogoValue = teamLogoValue;
				m_sDisplayTeam2LogoAltText = teamLogoAltText;
				m_bDisplayTeam2Selectable = selectable;
				m_iDisplayTeam2HumanCount = humanCount;
				m_iDisplayTeam2BotCount = botCount;
				m_iDisplayTeam2TotalCount = totalCount;
				m_iDisplayTeam2MaxCount = maxCount;
				m_iDisplayTeam2UnavailableReason = unavailableReason;
				break;
			case 3:
				m_sDisplayTeam3Key = teamKey;
				m_sDisplayTeam3Name = teamName;
				m_sDisplayTeam3Tagline = teamTagline;
				m_iDisplayTeam3Color = teamColor;
				m_sDisplayTeam3ColorName = teamColorName;
				m_sDisplayTeam3SelectionSmokeEffect = teamSelectionSmokeEffect;
				m_iDisplayTeam3LogoKind = teamLogoKind;
				m_sDisplayTeam3LogoValue = teamLogoValue;
				m_sDisplayTeam3LogoAltText = teamLogoAltText;
				m_bDisplayTeam3Selectable = selectable;
				m_iDisplayTeam3HumanCount = humanCount;
				m_iDisplayTeam3BotCount = botCount;
				m_iDisplayTeam3TotalCount = totalCount;
				m_iDisplayTeam3MaxCount = maxCount;
				m_iDisplayTeam3UnavailableReason = unavailableReason;
				break;
			case 4:
				m_sDisplayTeam4Key = teamKey;
				m_sDisplayTeam4Name = teamName;
				m_sDisplayTeam4Tagline = teamTagline;
				m_iDisplayTeam4Color = teamColor;
				m_sDisplayTeam4ColorName = teamColorName;
				m_sDisplayTeam4SelectionSmokeEffect = teamSelectionSmokeEffect;
				m_iDisplayTeam4LogoKind = teamLogoKind;
				m_sDisplayTeam4LogoValue = teamLogoValue;
				m_sDisplayTeam4LogoAltText = teamLogoAltText;
				m_bDisplayTeam4Selectable = selectable;
				m_iDisplayTeam4HumanCount = humanCount;
				m_iDisplayTeam4BotCount = botCount;
				m_iDisplayTeam4TotalCount = totalCount;
				m_iDisplayTeam4MaxCount = maxCount;
				m_iDisplayTeam4UnavailableReason = unavailableReason;
				break;
			case 5:
				m_sDisplayTeam5Key = teamKey;
				m_sDisplayTeam5Name = teamName;
				m_sDisplayTeam5Tagline = teamTagline;
				m_iDisplayTeam5Color = teamColor;
				m_sDisplayTeam5ColorName = teamColorName;
				m_sDisplayTeam5SelectionSmokeEffect = teamSelectionSmokeEffect;
				m_iDisplayTeam5LogoKind = teamLogoKind;
				m_sDisplayTeam5LogoValue = teamLogoValue;
				m_sDisplayTeam5LogoAltText = teamLogoAltText;
				m_bDisplayTeam5Selectable = selectable;
				m_iDisplayTeam5HumanCount = humanCount;
				m_iDisplayTeam5BotCount = botCount;
				m_iDisplayTeam5TotalCount = totalCount;
				m_iDisplayTeam5MaxCount = maxCount;
				m_iDisplayTeam5UnavailableReason = unavailableReason;
				break;
		}
	}

	protected SL_TeamDisplayInfo GetDisplayTeamSlot(int index)
	{
		SL_TeamDisplayInfo displayInfo = new SL_TeamDisplayInfo();
		switch (index)
		{
			case 0:
				displayInfo.Set(m_sDisplayTeam0Key, m_sDisplayTeam0Name, m_sDisplayTeam0Tagline, m_iDisplayTeam0Color, m_sDisplayTeam0ColorName, m_bDisplayTeam0Selectable);
				displayInfo.SetSelectionSmokeEffect(m_sDisplayTeam0SelectionSmokeEffect);
				displayInfo.SetNormalizedLogo(m_iDisplayTeam0LogoKind, m_sDisplayTeam0LogoValue, m_sDisplayTeam0LogoAltText);
				displayInfo.SetPopulation(m_iDisplayTeam0HumanCount, m_iDisplayTeam0BotCount, m_iDisplayTeam0TotalCount, m_iDisplayTeam0MaxCount, m_iDisplayTeam0UnavailableReason);
				break;
			case 1:
				displayInfo.Set(m_sDisplayTeam1Key, m_sDisplayTeam1Name, m_sDisplayTeam1Tagline, m_iDisplayTeam1Color, m_sDisplayTeam1ColorName, m_bDisplayTeam1Selectable);
				displayInfo.SetSelectionSmokeEffect(m_sDisplayTeam1SelectionSmokeEffect);
				displayInfo.SetNormalizedLogo(m_iDisplayTeam1LogoKind, m_sDisplayTeam1LogoValue, m_sDisplayTeam1LogoAltText);
				displayInfo.SetPopulation(m_iDisplayTeam1HumanCount, m_iDisplayTeam1BotCount, m_iDisplayTeam1TotalCount, m_iDisplayTeam1MaxCount, m_iDisplayTeam1UnavailableReason);
				break;
			case 2:
				displayInfo.Set(m_sDisplayTeam2Key, m_sDisplayTeam2Name, m_sDisplayTeam2Tagline, m_iDisplayTeam2Color, m_sDisplayTeam2ColorName, m_bDisplayTeam2Selectable);
				displayInfo.SetSelectionSmokeEffect(m_sDisplayTeam2SelectionSmokeEffect);
				displayInfo.SetNormalizedLogo(m_iDisplayTeam2LogoKind, m_sDisplayTeam2LogoValue, m_sDisplayTeam2LogoAltText);
				displayInfo.SetPopulation(m_iDisplayTeam2HumanCount, m_iDisplayTeam2BotCount, m_iDisplayTeam2TotalCount, m_iDisplayTeam2MaxCount, m_iDisplayTeam2UnavailableReason);
				break;
			case 3:
				displayInfo.Set(m_sDisplayTeam3Key, m_sDisplayTeam3Name, m_sDisplayTeam3Tagline, m_iDisplayTeam3Color, m_sDisplayTeam3ColorName, m_bDisplayTeam3Selectable);
				displayInfo.SetSelectionSmokeEffect(m_sDisplayTeam3SelectionSmokeEffect);
				displayInfo.SetNormalizedLogo(m_iDisplayTeam3LogoKind, m_sDisplayTeam3LogoValue, m_sDisplayTeam3LogoAltText);
				displayInfo.SetPopulation(m_iDisplayTeam3HumanCount, m_iDisplayTeam3BotCount, m_iDisplayTeam3TotalCount, m_iDisplayTeam3MaxCount, m_iDisplayTeam3UnavailableReason);
				break;
			case 4:
				displayInfo.Set(m_sDisplayTeam4Key, m_sDisplayTeam4Name, m_sDisplayTeam4Tagline, m_iDisplayTeam4Color, m_sDisplayTeam4ColorName, m_bDisplayTeam4Selectable);
				displayInfo.SetSelectionSmokeEffect(m_sDisplayTeam4SelectionSmokeEffect);
				displayInfo.SetNormalizedLogo(m_iDisplayTeam4LogoKind, m_sDisplayTeam4LogoValue, m_sDisplayTeam4LogoAltText);
				displayInfo.SetPopulation(m_iDisplayTeam4HumanCount, m_iDisplayTeam4BotCount, m_iDisplayTeam4TotalCount, m_iDisplayTeam4MaxCount, m_iDisplayTeam4UnavailableReason);
				break;
			case 5:
				displayInfo.Set(m_sDisplayTeam5Key, m_sDisplayTeam5Name, m_sDisplayTeam5Tagline, m_iDisplayTeam5Color, m_sDisplayTeam5ColorName, m_bDisplayTeam5Selectable);
				displayInfo.SetSelectionSmokeEffect(m_sDisplayTeam5SelectionSmokeEffect);
				displayInfo.SetNormalizedLogo(m_iDisplayTeam5LogoKind, m_sDisplayTeam5LogoValue, m_sDisplayTeam5LogoAltText);
				displayInfo.SetPopulation(m_iDisplayTeam5HumanCount, m_iDisplayTeam5BotCount, m_iDisplayTeam5TotalCount, m_iDisplayTeam5MaxCount, m_iDisplayTeam5UnavailableReason);
				break;
			default:
				return null;
		}

		return displayInfo;
	}
}
