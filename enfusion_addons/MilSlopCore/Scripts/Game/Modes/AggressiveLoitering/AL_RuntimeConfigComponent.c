class AL_MatchServerConfig : JsonApiStruct
{
	int startDelaySeconds;
	int timeLimitSeconds;
	int eliminationBonus;
	int respawnDelaySeconds;
	int respawnBatchWindowMs;

	void AL_MatchServerConfig()
	{
		startDelaySeconds = -1;
		timeLimitSeconds = -1;
		eliminationBonus = -1;
		respawnDelaySeconds = -1;
		respawnBatchWindowMs = -1;
		RegV("startDelaySeconds");
		RegV("timeLimitSeconds");
		RegV("eliminationBonus");
		RegV("respawnDelaySeconds");
		RegV("respawnBatchWindowMs");
	}
}

class AL_BotServerConfig : JsonApiStruct
{
	int refillDelayMs;
	int spawnIntervalMs;
	int reconcileIntervalMs;
	int diagnosticIntervalMs;
	float waypointRadius;
	float combatWaypointSpread;

	void AL_BotServerConfig()
	{
		refillDelayMs = -1;
		spawnIntervalMs = -1;
		reconcileIntervalMs = -1;
		diagnosticIntervalMs = -1;
		waypointRadius = -1;
		combatWaypointSpread = -1;
		RegV("refillDelayMs");
		RegV("spawnIntervalMs");
		RegV("reconcileIntervalMs");
		RegV("diagnosticIntervalMs");
		RegV("waypointRadius");
		RegV("combatWaypointSpread");
	}
}

// Complete, versioned mode policy. Playlist, world, arena, and post-match
// transition policy belong to the Mil Slop host.
class AL_ServerConfig : JsonApiStruct
{
	static const string SCHEMA_VERSION = "8";
	static const string DEFAULT_CONFIG_ID = "aggressive-loitering-defaults";

	string version;
	string configId;
	ref AL_MatchServerConfig match;
	ref AL_BotServerConfig bots;

	void AL_ServerConfig()
	{
		match = new AL_MatchServerConfig();
		bots = new AL_BotServerConfig();
		RegV("version");
		RegV("configId");
		RegV("match");
		RegV("bots");
	}

	static AL_ServerConfig CreateDefaults()
	{
		AL_ServerConfig config = new AL_ServerConfig();
		config.version = SCHEMA_VERSION;
		config.configId = DEFAULT_CONFIG_ID;
		config.match.startDelaySeconds = 5;
		config.match.timeLimitSeconds = 600;
		config.match.eliminationBonus = 25;
		config.match.respawnDelaySeconds = 0;
		config.match.respawnBatchWindowMs = 3000;


		config.bots.refillDelayMs = 10000;
		config.bots.spawnIntervalMs = 100;
		config.bots.reconcileIntervalMs = 500;
		config.bots.diagnosticIntervalMs = 30000;
		config.bots.waypointRadius = 20;
		config.bots.combatWaypointSpread = 10;
		return config;
	}

}

// A consuming host owns the total human capacity. Teams author fractions of
// the connected-player pool; hard limits are apportioned from the host
// maximum by largest remainder, so their sum always equals it exactly and no
// divisibility constraint is imposed on the host maximum.
[ComponentEditorProps(category: "GameScripted/AggressiveLoitering", description: "Loads and applies Aggressive Loitering's authoritative server-profile configuration.")]
class AL_RuntimeConfigComponentClass : SCR_BaseGameModeComponentClass
{
}

class AL_RuntimeConfigComponent : SCR_BaseGameModeComponent
{
	static const string DEFAULT_PROFILE_DIRECTORY = "$profile:AggressiveLoitering";
	static const string DEFAULT_PROFILE_CONFIG_PATH =
		"$profile:AggressiveLoitering/runtime-config.json";
	protected static const int AL_MAX_PROFILE_CONFIG_BYTES = 65536;
	protected static const int AL_STARTUP_APPLY_RETRY_MS = 100;
	protected static const int AL_STARTUP_APPLY_SLOW_RETRY_MS = 1000;
	protected static const int AL_STARTUP_APPLY_FAST_ATTEMPTS = 120;

	[Attribute("1", UIWidgets.CheckBox, "Load the Aggressive Loitering server-profile JSON when it exists.", category: "Aggressive Loitering Server Configuration")]
	protected bool m_bLoadProfileConfig;

	[Attribute("1", UIWidgets.CheckBox, "Write a complete default JSON document on first launch when the standard profile path is absent.", category: "Aggressive Loitering Server Configuration")]
	protected bool m_bWriteDefaultConfig;

	[Attribute("$profile:AggressiveLoitering/runtime-config.json", UIWidgets.EditBox, "Default server-profile JSON path. -alRuntimeConfig can select another path for this process.", category: "Aggressive Loitering Server Configuration")]
	protected string m_sProfileConfigPath;

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	protected bool m_bRunning;
	protected bool m_bGameplayActive;
	protected bool m_bReady;
	protected bool m_bTeamPolicyApplied;
	protected bool m_bConfigurationLoaded;
	protected int m_iStartupApplyAttempts;
	protected string m_sStartupPendingReason;
	protected string m_sStartupFailureReason;
	protected string m_sConfigSource;
	protected string m_sResolvedConfigPath;
	protected ref AL_ServerConfig m_Config;
	// The consuming host is the sole configuration entry point. Startup stays
	// pending until ConfigureFromHost supplies policy or FailHostConfiguration
	// records a terminal rejection.
	protected bool m_bAuthoritativeCapacitySet;
	protected MS_ScenarioWorldRootEntity m_WorldRoot;
	protected int m_iAuthoritativeMaximumPlayers;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected AL_TeamScoreComponent m_TeamScore;
	protected AL_BotPopulationComponent m_BotPopulation;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryApplyStartupConfiguration);

		super.OnDelete(owner);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		m_bRunning = true;
	}
	void ActivateGameplay()
	{
		m_bGameplayActive = true;
		TryApplyStartupConfiguration();
	}
	void DeactivateGameplay()
	{
		m_bGameplayActive = false;
		if (GetGame()) GetGame().GetCallqueue().Remove(TryApplyStartupConfiguration);
	}

	override void OnGameEnd()
	{
		m_bRunning = false;
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryApplyStartupConfiguration);
		super.OnGameEnd();
	}

	bool IsReady()
	{
		return !m_bIsProxy && m_bReady;
	}

	bool HasStartupFailed()
	{
		return !m_sStartupFailureReason.IsEmpty();
	}

	string GetStartupFailureReason()
	{
		return m_sStartupFailureReason;
	}

	// The host may reject before our start callback or after supplying AL's
	// configuration. Preserve its first failure until this component is deleted;
	// a late handoff must not revive a session whose host has already aborted.
	void FailHostConfiguration(string reason)
	{
		if (m_bIsProxy || HasStartupFailed())
			return;
		if (reason.IsEmpty())
			reason = "authoritative host configuration failed";
		m_sStartupFailureReason = reason;
		m_bReady = false;
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryApplyStartupConfiguration);
		PrintFormat("AL_CONFIG event=apply_failed reason=%1 action=restart_session", reason, level: LogLevel.ERROR);
		SCR_RespawnSystemComponent respawnSystem = SCR_RespawnSystemComponent.Cast(
			m_Owner.FindComponent(SCR_RespawnSystemComponent));
		if (respawnSystem)
		{
			MS_SpawnLogic spawnLogic = MS_SpawnLogic.Cast(respawnSystem.GetSpawnLogic());
			if (spawnLogic)
				spawnLogic.OnHostConfigurationFailed();
		}
	}

	string GetConfigId()
	{
		if (!m_Config)
			return "unloaded";
		return m_Config.configId;
	}

	string GetConfigSource()
	{
		return m_sConfigSource;
	}

	string GetResolvedConfigPath()
	{
		return m_sResolvedConfigPath;
	}

	int GetRespawnDelaySeconds()
	{
		if (!m_bReady || !m_Config || !m_Config.match)
			return 0;
		return Math.Max(m_Config.match.respawnDelaySeconds, 0);
	}

	int GetStartDelaySeconds()
	{
		if (!m_Config || !m_Config.match)
			return 0;
		return m_Config.match.startDelaySeconds;
	}

	int GetTimeLimitSeconds()
	{
		if (!m_Config || !m_Config.match)
			return 0;
		return m_Config.match.timeLimitSeconds;
	}

	// False once a profile or validation preset has replaced the authored values.
	bool UsesAuthoredRules()
	{
		return m_sConfigSource == "world";
	}

	// Applies the selected match's rules over the world's server pacing: those of
	// its team deathmatch matchup, or of the mode that hosts its teams here.
	void SelectMatchup(AL_MatchupEntity matchup, AL_Ruleset rules)
	{
		if (!UsesAuthoredRules())
			return;
		m_Config = m_WorldRoot.CreateTeamMatchConfiguration();
		if (matchup)
			matchup.ApplyRules(m_Config);
		rules.ApplyRules(m_Config);
		m_TeamScore.ApplyServerConfiguration(m_Config.match);
		if (m_BotPopulation)
			m_BotPopulation.ApplyServerConfiguration(m_Config.bots);
	}

	// Maximum time an ordinary live-match respawn waits to be batched with
	// later compatible respawns. Zero still batches peers already queued.
	int GetRespawnBatchWindowMs()
	{
		if (!m_bReady || !m_Config || !m_Config.match)
			return 0;
		return Math.Max(m_Config.match.respawnBatchWindowMs, 0);
	}

	// The single host entry point: supplies the world root's server pacing and
	// the authoritative player capacity, then performs the one startup load.
	// TryApplyStartupConfiguration waits for this to succeed, so host compile
	// order cannot race the apply.
	bool ConfigureFromHost(
		MS_ScenarioWorldRootEntity worldRoot,
		int maximumPlayers,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (m_bIsProxy)
		{
			rejectionReason = "AL runtime configuration is authority-only";
			return false;
		}
		if (HasStartupFailed())
		{
			rejectionReason = m_sStartupFailureReason;
			return false;
		}
		if (!worldRoot)
		{
			rejectionReason = "host did not supply its world root";
			return false;
		}
		if (maximumPlayers < 1 || maximumPlayers > 128)
		{
			rejectionReason = string.Format(
				"host maximum is out of range:%1",
				maximumPlayers
			);
			return false;
		}

		m_iAuthoritativeMaximumPlayers = maximumPlayers;
		m_WorldRoot = worldRoot;
		if (!m_bConfigurationLoaded && !LoadStartupConfiguration(rejectionReason))
		{
			FailHostConfiguration(rejectionReason);
			return false;
		}
		m_bTeamPolicyApplied = false;
		m_bAuthoritativeCapacitySet = true;
		return true;
	}

	// Any configuration the server was given but cannot use stops the server
	// rather than running a different configuration than the one requested.
	protected bool LoadStartupConfiguration(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_bConfigurationLoaded)
			return true;

		m_bConfigurationLoaded = true;
		UseBuiltInDefaults("built-in-defaults");
		m_sResolvedConfigPath = m_sProfileConfigPath;
		if (m_sResolvedConfigPath.IsEmpty())
			m_sResolvedConfigPath = DEFAULT_PROFILE_CONFIG_PATH;

		bool cliConfigRequested;
		string cliPath;
		if (System.GetCLIParam("alRuntimeConfig", cliPath))
		{
			if (cliPath.IsEmpty())
			{
				Print("AL_CONFIG event=cli_path_rejected reason=empty_value", LogLevel.ERROR);
				rejectionReason = "-alRuntimeConfig was given without a path";
				return false;
			}
			cliConfigRequested = true;
			m_sResolvedConfigPath = cliPath;
		}

		// The lifecycle validator is a canonical production-default fixture. It
		// still installs its separate accelerated timing preset in TeamScore.
		if (System.IsCLIParam("alValidateMatchLifecycle"))
		{
			UseBuiltInDefaults("validation-defaults");
			PrintFormat(
				"AL_CONFIG event=loaded source=%1 id=%2 profileIgnored=1",
				m_sConfigSource,
				m_Config.configId
			);
			return true;
		}

		if (m_WorldRoot)
		{
			AL_ServerConfig worldConfiguration = m_WorldRoot.CreateTeamMatchConfiguration();
			string worldRejectionReason;
			if (!ValidateConfiguration(worldConfiguration, worldRejectionReason))
			{
				PrintFormat(
					"AL_CONFIG event=world_rejected reason=%1",
					worldRejectionReason,
					level: LogLevel.ERROR
				);
				rejectionReason = "AL world configuration is invalid: " + worldRejectionReason;
				return false;
			}
			m_Config = worldConfiguration;
			m_sConfigSource = "world";
			m_bTeamPolicyApplied = false;
			if (!m_WorldRoot.AllowsProfileOverride() && !cliConfigRequested)
			{
				PrintFormat(
					"AL_CONFIG event=loaded source=world id=%1 profileLoading=0",
					m_Config.configId
				);
				return true;
			}
		}

		if (!m_bLoadProfileConfig && !cliConfigRequested)
		{
			PrintFormat(
				"AL_CONFIG event=loaded source=%1 id=%2 profileLoading=0",
				m_sConfigSource,
				m_Config.configId
			);
			return true;
		}

		if (!FileIO.FileExists(m_sResolvedConfigPath))
		{
			if (cliConfigRequested)
			{
				rejectionReason = "-alRuntimeConfig names a file that does not exist: " + m_sResolvedConfigPath;
				return false;
			}
			WriteDefaultConfigurationIfRequested();
			PrintFormat(
				"AL_CONFIG event=loaded source=%1 id=%2 path=%3 reason=profile_missing",
				m_sConfigSource,
				m_Config.configId,
				m_sResolvedConfigPath
			);
			return true;
		}

		FileHandle file = FileIO.OpenFile(m_sResolvedConfigPath, FileMode.READ);
		if (!file)
			return RejectProfileConfiguration("file could not be opened", rejectionReason);

		int length = file.GetLength();
		file.Close();
		if (length <= 0 || length > AL_MAX_PROFILE_CONFIG_BYTES)
		{
			return RejectProfileConfiguration(string.Format(
				"file size is invalid (%1 bytes)",
				length
			), rejectionReason);
		}

		AL_ServerConfig loaded = new AL_ServerConfig();
		if (!loaded.LoadFromFile(m_sResolvedConfigPath))
			return RejectProfileConfiguration("JSON is invalid", rejectionReason);

		string profileRejectionReason;
		if (!ValidateConfiguration(loaded, profileRejectionReason))
			return RejectProfileConfiguration(profileRejectionReason, rejectionReason);

		m_Config = loaded;
		m_sConfigSource = "profile";
		PrintFormat(
			"AL_CONFIG event=loaded source=profile id=%1 path=%2 bytes=%3",
			m_Config.configId,
			m_sResolvedConfigPath,
			length
		);
		return true;
	}

	protected void WriteDefaultConfigurationIfRequested()
	{
		if (!m_bWriteDefaultConfig
			|| m_sResolvedConfigPath != DEFAULT_PROFILE_CONFIG_PATH
			|| !m_Config)
		{
			return;
		}

		FileIO.MakeDirectory(DEFAULT_PROFILE_DIRECTORY);
		if (m_Config.PackToFile(DEFAULT_PROFILE_CONFIG_PATH))
		{
			PrintFormat(
				"AL_CONFIG event=default_written path=%1 id=%2 restartRequiredAfterEdit=1",
				DEFAULT_PROFILE_CONFIG_PATH,
				m_Config.configId
			);
			return;
		}

		PrintFormat(
			"AL_CONFIG event=default_write_failed path=%1",
			DEFAULT_PROFILE_CONFIG_PATH,
			level: LogLevel.WARNING
		);
	}

	protected bool RejectProfileConfiguration(string reason, out string rejectionReason)
	{
		PrintFormat(
			"AL_CONFIG event=profile_rejected path=%1 reason=%2",
			m_sResolvedConfigPath,
			reason,
			level: LogLevel.ERROR
		);
		rejectionReason = "AL profile configuration " + m_sResolvedConfigPath + " is invalid: " + reason;
		return false;
	}

	protected void UseBuiltInDefaults(string source)
	{
		m_Config = AL_ServerConfig.CreateDefaults();
		m_sConfigSource = source;
		m_bTeamPolicyApplied = false;
	}

	static bool ValidateConfiguration(
		AL_ServerConfig config,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!config || config.version != AL_ServerConfig.SCHEMA_VERSION)
		{
			rejectionReason = string.Format(
				"schema version must be %1",
				AL_ServerConfig.SCHEMA_VERSION
			);
			return false;
		}
		if (config.configId.IsEmpty())
		{
			rejectionReason = "configId is required";
			return false;
		}
		if (!ValidateMatch(config.match, rejectionReason))
			return false;
		return ValidateBots(config.bots, rejectionReason);
	}

	protected static bool ValidateMatch(
		AL_MatchServerConfig match,
		out string rejectionReason)
	{
		if (!match)
		{
			rejectionReason = "match configuration is missing";
			return false;
		}
		if (match.startDelaySeconds < 0 || match.startDelaySeconds > 60)
			rejectionReason = "match.startDelaySeconds must be between 0 and 60";
		else if (match.timeLimitSeconds < 1 || match.timeLimitSeconds > 7200)
			rejectionReason = "match.timeLimitSeconds must be between 1 and 7200";
		else if (match.eliminationBonus < 0 || match.eliminationBonus > 1000)
			rejectionReason = "match.eliminationBonus must be between 0 and 1000";
		else if (match.respawnDelaySeconds < 0
			|| match.respawnDelaySeconds > 300)
		{
			rejectionReason =
				"match.respawnDelaySeconds must be between 0 and 300";
		}
		else if (match.respawnBatchWindowMs < 0
			|| match.respawnBatchWindowMs > 30000)
		{
			rejectionReason =
				"match.respawnBatchWindowMs must be between 0 and 30000";
		}

		return rejectionReason.IsEmpty();
	}



	protected static bool ValidateBots(
		AL_BotServerConfig bots,
		out string rejectionReason)
	{
		if (!bots)
		{
			rejectionReason = "bots configuration is missing";
			return false;
		}
		if (bots.refillDelayMs < 0 || bots.refillDelayMs > 60000)
			rejectionReason = "bots.refillDelayMs must be between 0 and 60000";
		else if (bots.spawnIntervalMs < 10 || bots.spawnIntervalMs > 2000)
			rejectionReason = "bots.spawnIntervalMs must be between 10 and 2000";
		else if (bots.reconcileIntervalMs < 100 || bots.reconcileIntervalMs > 5000)
			rejectionReason = "bots.reconcileIntervalMs must be between 100 and 5000";
		else if (bots.diagnosticIntervalMs < 1000
			|| bots.diagnosticIntervalMs > 120000)
		{
			rejectionReason = "bots.diagnosticIntervalMs must be between 1000 and 120000";
		}
		else if (bots.waypointRadius < 5 || bots.waypointRadius > 100)
			rejectionReason = "bots.waypointRadius must be between 5 and 100";
		else if (bots.combatWaypointSpread < 0
			|| bots.combatWaypointSpread > 50)
		{
			rejectionReason = "bots.combatWaypointSpread must be between 0 and 50";
		}

		return rejectionReason.IsEmpty();
	}

	protected void TryApplyStartupConfiguration()
	{
		if (!m_bRunning || !m_bGameplayActive || m_bIsProxy || m_bReady || HasStartupFailed())
			return;

		if (!m_bAuthoritativeCapacitySet || !m_Config)
		{
			QueueStartupRetry("authoritative host configuration is not set");
			return;
		}

		ResolveConsumers();
		if (!m_SaltLine || !m_TeamScore)
		{
			QueueStartupRetry("configuration consumers are not ready");
			return;
		}

		if (!m_bTeamPolicyApplied)
		{
			string teamReason;
			if (!ApplyTeamPolicy(teamReason))
			{
				QueueStartupRetry(teamReason);
				return;
			}
			m_bTeamPolicyApplied = true;
		}

		bool botConfigurationApplied = true;
		if (m_BotPopulation)
		{
			botConfigurationApplied =
				m_BotPopulation.ApplyServerConfiguration(m_Config.bots);
		}
		if (!m_TeamScore.ApplyServerConfiguration(m_Config.match)
			|| !botConfigurationApplied)
		{
			QueueStartupRetry("match or bot consumer rejected validated settings");
			return;
		}

		m_bReady = true;
	}

	protected void ResolveConsumers()
	{
		if (!m_SaltLine)
			m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		if (!m_Owner)
			return;
		if (!m_TeamScore)
		{
			m_TeamScore = AL_TeamScoreComponent.Cast(
				m_Owner.FindComponent(AL_TeamScoreComponent)
			);
		}
		if (!m_BotPopulation)
		{
			m_BotPopulation = AL_BotPopulationComponent.Cast(
				m_Owner.FindComponent(AL_BotPopulationComponent)
			);
		}
	}

	// Startup validates the available roster and applies only global policy.
	// Participation and capacity belong to the host-selected playlist entry,
	// including the first match; the catalog need not seat every team at once.
	protected bool ApplyTeamPolicy(out string rejectionReason)
	{
		rejectionReason = "";
		if (!m_SaltLine.IsServerAuthoritative())
		{
			rejectionReason = "SaltLine authority is not ready";
			return false;
		}

		array<ref SL_TeamDefinition> activeTeams =
			m_SaltLine.GetActiveTeamConfig();
		if (!activeTeams || activeTeams.IsEmpty())
		{
			rejectionReason = "SaltLine authored teams are not ready";
			return false;
		}

		if (!AL_TeamScorePolicy.ValidateSupportedRoster(activeTeams, rejectionReason))
			return false;

		return true;
	}

	string GetStartupPendingReason()
	{
		return m_sStartupPendingReason;
	}

	protected void QueueStartupRetry(string reason)
	{
		m_sStartupPendingReason = reason;
		m_iStartupApplyAttempts++;
		if (m_iStartupApplyAttempts == 1
			|| m_iStartupApplyAttempts == AL_STARTUP_APPLY_FAST_ATTEMPTS)
		{
			PrintFormat(
				"AL_CONFIG event=apply_waiting attempts=%1 reason=%2",
				m_iStartupApplyAttempts,
				reason,
				level: LogLevel.WARNING
			);
		}

		int delay = AL_STARTUP_APPLY_RETRY_MS;
		if (m_iStartupApplyAttempts >= AL_STARTUP_APPLY_FAST_ATTEMPTS)
			delay = AL_STARTUP_APPLY_SLOW_RETRY_MS;
		GetGame().GetCallqueue().CallLater(
			TryApplyStartupConfiguration,
			delay,
			false
		);
	}
}
