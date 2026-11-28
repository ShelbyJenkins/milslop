// Shared Mil Slop scenario root and its world-wide host settings.
enum MS_ETimeConfigurationBehavior
{
	INHERIT_LOWER_LEVEL = 0,
	CONTINUE_CURRENT_TIME = 1,
	FIXED_TIME = 2,
	RANDOM_TIME = 3
}

enum MS_EWeatherConfigurationBehavior
{
	AUTOMATIC_WEATHER = 2,
	FIXED_STATE = 3,
	RANDOM_STATE = 4
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Scenario", description: "Shared Mil Slop world root with host timing, server pacing and environment defaults.", color: "90 190 255 255", style: "box")]
class MS_ScenarioWorldRootEntityClass : MS_WorldRootEntityClass
{
}

class MS_ScenarioWorldRootEntity : MS_WorldRootEntity
{
	[Attribute("360000", UIWidgets.EditBox, "Maximum time allowed for a mode to prepare, in milliseconds.", "1 600000 1000", category: "Mil Slop/Host Timing")]
	protected int m_iPrepareTimeoutMs;

	[Attribute("120000", UIWidgets.EditBox, "Maximum time allowed for a mode to start, in milliseconds.", "1 600000 1000", category: "Mil Slop/Host Timing")]
	protected int m_iStartTimeoutMs;

	[Attribute("10000", UIWidgets.EditBox, "How long the completed-match result remains visible before teardown, in milliseconds.", "0 600000 1000", category: "Mil Slop/Host Timing")]
	protected int m_iCompleteDurationMs;

	[Attribute("30000", UIWidgets.EditBox, "Maximum time allowed for mode and arena teardown, in milliseconds.", "1 600000 1000", category: "Mil Slop/Host Timing")]
	protected int m_iTeardownTimeoutMs;

	[Attribute("16", UIWidgets.EditBox, "Minimum recent selections retained. Automatically increased to cover the longest entry cooldown.", "1 256 1", category: "Mil Slop/Rotation")]
	protected int m_iSelectionHistoryLimit;

	[Attribute("1", UIWidgets.CheckBox, "Shuffle compatible matchups each cycle. Disable to follow Rotation Order, then Matchup ID, without cooldown reordering.", category: "Mil Slop/Rotation")]
	protected bool m_bShufflePlaylist;

	[Attribute("1", UIWidgets.ComboBox, "Reload the scenario after match cleanup, keeping players connected and retaining rotation history.", enums: {
		ParamEnum("Disabled", "0"),
		ParamEnum("After each cycle", "1"),
		ParamEnum("After N completed matches", "2")
	}, category: "Mil Slop/Rotation")]
	protected MS_EScenarioReloadPolicy m_eScenarioReloadPolicy;

	[Attribute("10", UIWidgets.EditBox, "Completed and fully retired matches between reloads when using After N completed matches. Failed starts do not count.", "1 10000 1", category: "Mil Slop/Rotation")]
	protected int m_iScenarioReloadMatches;

	[Attribute("1", UIWidgets.CheckBox, "Write a compact MS_HEALTH line to the server log. Uses engine counters and bounded timing samples.", category: "Mil Slop/Server Health")]
	protected bool m_bHealthLoggingEnabled;

	[Attribute("10", UIWidgets.EditBox, "Seconds between server health lines.", "1 3600 1", category: "Mil Slop/Server Health")]
	protected int m_iHealthLogIntervalSeconds;

	[Attribute("50", UIWidgets.EditBox, "Percentage of newly assigned OnePointZeroOne identities that use WOMEN profiles. MEN receives the remaining percentage. Existing retained identities are never rerolled.", "0 100 1", category: "Mil Slop/Server Identity")]
	protected int m_iOPZOWomenPercentage;

	[Attribute("30", UIWidgets.EditBox, "Base native-garbage lifetime assigned to dead characters, in seconds. Reforger may extend it through its proximity safeguards.", "1 604800 1", category: "Mil Slop/Garbage")]
	protected float m_fCorpseLifetimeSeconds;

	[Attribute("300", UIWidgets.EditBox, "Base native-garbage lifetime assigned to ordinary loose inventory items, in seconds. Reforger may extend it through its proximity safeguards.", "1 604800 1", category: "Mil Slop/Garbage")]
	protected float m_fLooseItemLifetimeSeconds;

	[Attribute("1200", UIWidgets.EditBox, "Base native-garbage lifetime assigned to eligible vehicles, in seconds. Reforger may extend it through its proximity and supply safeguards.", "1 604800 1", category: "Mil Slop/Garbage")]
	protected float m_fVehicleLifetimeSeconds;

	[Attribute("0", UIWidgets.CheckBox, "Let the server-profile JSON replace the team match values authored in this world and on its matchups. An explicit -alRuntimeConfig always does.", category: "Mil Slop/Team Matches")]
	protected bool m_bAllowProfileOverride;

	[Attribute("3000", UIWidgets.EditBox, "Maximum time an ordinary live-match respawn waits to be batched with later compatible respawns, in milliseconds. Zero still batches peers already queued but never waits for future ones.", "0 30000 100", category: "Mil Slop/Team Matches")]
	protected int m_iRespawnBatchWindowMs;

	[Attribute("100", UIWidgets.EditBox, "Delay between individual bot spawns, in milliseconds.", "10 2000 10", category: "Mil Slop/Team Matches")]
	protected int m_iBotSpawnIntervalMs;

	[Attribute("500", UIWidgets.EditBox, "Bot roster reconciliation interval, in milliseconds.", "100 5000 100", category: "Mil Slop/Team Matches")]
	protected int m_iBotReconcileIntervalMs;

	[Attribute("30000", UIWidgets.EditBox, "Interval between bot diagnostic snapshots, in milliseconds.", "1000 120000 1000", category: "Mil Slop/Team Matches")]
	protected int m_iBotDiagnosticIntervalMs;

	bool AllowsProfileOverride() { return m_bAllowProfileOverride; }

	// Server pacing for team matches. Each matchup's own rules are applied when it is selected.
	AL_ServerConfig CreateTeamMatchConfiguration()
	{
		AL_ServerConfig config = AL_ServerConfig.CreateDefaults();
		config.configId = MS_AggressiveLoiteringModeFactory.MODE_ID;
		config.match.respawnBatchWindowMs = m_iRespawnBatchWindowMs;
		config.bots.spawnIntervalMs = m_iBotSpawnIntervalMs;
		config.bots.reconcileIntervalMs = m_iBotReconcileIntervalMs;
		config.bots.diagnosticIntervalMs = m_iBotDiagnosticIntervalMs;
		return config;
	}

	// World-wide time-of-day default. Every selected match resolves against it
	// unless the chosen playlist entry authors its own override; the resolved
	// value is applied when that match's arena activates.
	[Attribute("1", UIWidgets.ComboBox, "Global time-of-day default applied to every match whose playlist entry inherits.", enums: {
		ParamEnum("Continue current time", "1"),
		ParamEnum("Fixed time", "2"),
		ParamEnum("Random time", "3")
	}, category: "Mil Slop/Time/Global Default")]
	protected MS_ETimeConfigurationBehavior m_eGlobalTimeBehavior;

	[Attribute("12:00", UIWidgets.EditBox, "Clock time, as HH:MM, when the global behavior is Fixed time.", category: "Mil Slop/Time/Global Default")]
	protected string m_sGlobalFixedTime;

	[Attribute("06:00", UIWidgets.EditBox, "Earliest start, as HH:MM, when the global behavior is Random time.", category: "Mil Slop/Time/Global Default")]
	protected string m_sGlobalRandomEarliestStart;

	[Attribute("18:00", UIWidgets.EditBox, "Latest start, as HH:MM, when the global behavior is Random time. A latest start before the earliest wraps past midnight.", category: "Mil Slop/Time/Global Default")]
	protected string m_sGlobalRandomLatestStart;

	[Attribute("1", UIWidgets.ComboBox, "Global calendar date, independent of clock time. Fixed date sets month/day while preserving the world's year.", enums: {
		ParamEnum("Continue current date", "1"),
		ParamEnum("Fixed date", "2")
	}, category: "Mil Slop/Time/Global Default")]
	protected MS_EMatchDateBehavior m_eGlobalDateBehavior;

	[Attribute("6", UIWidgets.EditBox, "Month used for Fixed date (January = 1, December = 12).", "1 12 1", category: "Mil Slop/Time/Global Default")]
	protected int m_iGlobalMonth;

	[Attribute("1", UIWidgets.EditBox, "Day used for Fixed date. Must exist in the selected month and the world's year.", "1 31 1", category: "Mil Slop/Time/Global Default")]
	protected int m_iGlobalDay;

	[Attribute("1", UIWidgets.EditBox, "Global world clock speed: 0 freezes time, 0.5 is half speed, 1 is real time, and 12 is twelve times real time. Match countdowns are unaffected.", "0 12 0.1", category: "Mil Slop/Time/Global Default")]
	protected float m_fGlobalTimeScale;

	// World-wide weather default. It resolves on its own ladder, so an entry
	// that overrides only the time of day still uses this weather.
	[Attribute("2", UIWidgets.ComboBox, "Global weather for inheriting matchups. Random draws one weighted preset per match and holds it through warm-up and play.", enums: {
		ParamEnum("Automatic weather", "2"),
		ParamEnum("Fixed state", "3"),
		ParamEnum("Random state", "4")
	}, category: "Mil Slop/Weather/Global Default")]
	protected MS_EWeatherConfigurationBehavior m_eGlobalWeatherBehavior;

	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Native weather config used only for Fixed state. Automatic progresses from the current weather. New custom files require Plugins > Mil Slop Weather > Refresh Weather Catalog, then save. Shared Mil Slop presets are included after the first refresh.", "conf", category: "Mil Slop/Weather/Global Default")]
	protected ResourceName m_rDefaultFixed;

	[Attribute("", UIWidgets.Object, "Weighted presets for Random state. Each match draws again; repeats are possible.", category: "Mil Slop/Weather/Global Default")]
	protected ref array<ref MS_MatchWeatherCandidate> m_aGlobalWeatherCandidates;

	[Attribute("", UIWidgets.ResourceNamePicker, "Presets permitted in automatic weather. Unlisted presets remain available for Fixed state and match transitions. At least one is required for Automatic. Refresh Weather Catalog and save after changing this list.", "conf", category: "Mil Slop/Weather/Global Default")]
	protected ref array<ResourceName> m_aAllowedAutomaticPresets;

	array<ResourceName> GetAllowedAutomaticPresets() { return m_aAllowedAutomaticPresets; }


	[Attribute("", UIWidgets.Object, "Global sea default: weather / wind driven or an authored static state. Ocean direction follows weather wind while Sea States is on.", category: "Mil Slop/Weather/Sea")]
	protected ref MS_GlobalSeaSpec m_Sea;

	MS_HostPolicy CreateHostPolicy()
	{
		MS_HostPolicy policy = new MS_HostPolicy();
		policy.m_iPrepareTimeoutMs = m_iPrepareTimeoutMs;
		policy.m_iStartTimeoutMs = m_iStartTimeoutMs;
		policy.m_iCompleteDurationMs = m_iCompleteDurationMs;
		policy.m_iTeardownTimeoutMs = m_iTeardownTimeoutMs;
		policy.m_iSelectionHistoryLimit = m_iSelectionHistoryLimit;
		policy.m_bShufflePlaylist = m_bShufflePlaylist;
		policy.m_eScenarioReloadPolicy = m_eScenarioReloadPolicy;
		policy.m_iScenarioReloadMatches = m_iScenarioReloadMatches;
		policy.m_bHealthLoggingEnabled = m_bHealthLoggingEnabled;
		policy.m_iHealthLogIntervalSeconds = m_iHealthLogIntervalSeconds;
		policy.m_Garbage = new MS_GarbagePolicy();
		policy.m_Garbage.m_fCorpseLifetimeSeconds =
			m_fCorpseLifetimeSeconds;
		policy.m_Garbage.m_fLooseItemLifetimeSeconds =
			m_fLooseItemLifetimeSeconds;
		policy.m_Garbage.m_fVehicleLifetimeSeconds =
			m_fVehicleLifetimeSeconds;
		// A malformed global default leaves the policy without one, which the
		// host reads as continuing the current environment.
		// IsScenarioConfigurationValid rejects that world before compilation
		// reaches this point.
		MS_MatchEnvironmentSpec environment;
		string rejectionReason;
		if (CompileMatchEnvironmentSpec(environment, rejectionReason))
			policy.m_DefaultEnvironment = environment;
		return policy;
	}

	bool CompileMatchEnvironmentSpec(
		out MS_MatchEnvironmentSpec spec,
		out string rejectionReason)
	{
		spec = null;
		MS_MatchTimeSpec time;
		if (!MS_ScenarioMatchEnvironmentAuthoring.CompileWorldTimeDefault(
			m_eGlobalTimeBehavior,
			m_sGlobalFixedTime,
			m_sGlobalRandomEarliestStart,
			m_sGlobalRandomLatestStart,
			time,
			rejectionReason))
		{
			return false;
		}

		time.m_eDateBehavior = m_eGlobalDateBehavior;
		time.m_iMonth = m_iGlobalMonth;
		time.m_iDay = m_iGlobalDay;
		time.m_bOverrideTimeScale = true;
		time.m_fTimeScale = m_fGlobalTimeScale;
		if (m_eGlobalDateBehavior == MS_EMatchDateBehavior.INHERIT_LOWER_LEVEL)
		{
			rejectionReason = "global date behavior cannot inherit";
			return false;
		}
		if (!time.IsValid(rejectionReason))
			return false;

		if (m_eGlobalWeatherBehavior == MS_EWeatherConfigurationBehavior.AUTOMATIC_WEATHER
			&& !MS_MatchWeatherPresets.ValidateRotation(m_aAllowedAutomaticPresets, rejectionReason))
			return false;
		MS_MatchWeatherSpec weather;
		if (!MS_ScenarioMatchEnvironmentAuthoring.CompileWorldWeatherDefault(
			m_eGlobalWeatherBehavior,
			MS_MatchWeatherPresets.StateId(m_rDefaultFixed),
			weather,
			rejectionReason,
			m_aGlobalWeatherCandidates))
		{
			return false;
		}

		weather.m_rConfig = m_rDefaultFixed;
		spec = MS_MatchEnvironmentSpec.Create(time, weather);
		if (m_Sea && !m_Sea.Compile(spec.m_Sea, rejectionReason))
			return false;
		if (!spec.IsValid(rejectionReason))
			return false;
		return true;
	}

	int GetOPZOWomenPercentage()
	{
		return m_iOPZOWomenPercentage;
	}

	bool IsScenarioConfigurationValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_iOPZOWomenPercentage < 0
			|| m_iOPZOWomenPercentage > 100)
		{
			rejectionReason =
				"OPZO WOMEN percentage must be an integer in [0, 100]";
			return false;
		}
		MS_HostPolicy policy = CreateHostPolicy();
		if (!policy || !policy.IsValid(rejectionReason))
			return false;
		MS_MatchEnvironmentSpec environment;
		if (!CompileMatchEnvironmentSpec(environment, rejectionReason))
			return false;
		return true;
	}
}
