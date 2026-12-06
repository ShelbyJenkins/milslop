// End-to-end match-environment fixtures. Each case starts from the values a
// designer types into the world root and the AL playlist entries,
// compiles them exactly as the assembly does, drives the real Core host
// through complete match cycles, and asserts the time of day and weather
// handed to the engine calls. Only those calls are substituted; a loaded world
// is not required.

class MS_EveronMatchEnvironmentRecord
{
	string m_sArenaId;
	int m_iMinuteOfDay = -1;
	MS_EMatchEnvironmentSource m_eTimeSource;
	float m_fAppliedHours24 = -1;
	bool m_bTimeApplied;
	MS_EMatchEnvironmentSource m_eWeatherSource;
	bool m_bWeatherLooping;
	string m_sAppliedStateId;
	bool m_bWeatherCallMade;
}

class MS_EveronTestMatchEnvironment : MS_ScenarioMatchEnvironment
{
	// The states the shipped Everon weather preset publishes.
	ref array<string> m_aAvailableStates = {};
	int m_iTimeApplications;
	float m_fLastHours24 = -1;
	bool m_bFailTimeApplication;

	int m_iWeatherApplications;
	bool m_bLastWeatherLooping;
	string m_sLastStateId = "";
	bool m_bFailWeatherStateLookup;

	void MS_EveronTestMatchEnvironment()
	{
		m_aAvailableStates.Insert("MS_4FE0EFC864294BD2");
		m_aAvailableStates.Insert("MS_B4F45051A2424601");
		m_aAvailableStates.Insert("MS_216F4BEB17304212");
		m_aAvailableStates.Insert("MS_FD587AF8D15B4636");
	}

	override protected bool SetWorldTimeOfDay(
		float hours24,
		out string failureReason,
		int warmupSeconds)
	{
		failureReason = "";
		m_iTimeApplications++;
		m_fLastHours24 = hours24;
		if (m_bFailTimeApplication)
		{
			failureReason = "fixture engine rejection";
			return false;
		}
		return true;
	}

	override protected bool SetWorldWeather(
		bool looping,
		string stateId,
		out string failureReason)
	{
		failureReason = "";
		m_iWeatherApplications++;
		m_bLastWeatherLooping = looping;
		m_sLastStateId = stateId;
		return true;
	}

	override protected bool CollectWeatherStates(
		notnull array<string> outStateIds,
		out string failureReason)
	{
		outStateIds.Clear();
		failureReason = "";
		if (m_bFailWeatherStateLookup)
		{
			failureReason = "world has no time and weather manager";
			return false;
		}
		foreach (string stateId : m_aAvailableStates)
			outStateIds.Insert(stateId);
		return true;
	}

	// The fixture world reports whatever was last applied: the clock that
	// was set (or 06:00 when none was) and the pinned state (or Clear).
	override protected MS_ScenarioWorldEnvironmentReading ReadWorldEnvironment()
	{
		MS_ScenarioWorldEnvironmentReading reading =
			new MS_ScenarioWorldEnvironmentReading();
		if (m_bFailWeatherStateLookup)
		{
			reading.m_sFailureReason = "world has no time and weather manager";
			return reading;
		}
		reading.m_bAvailable = true;
		reading.m_iHour = 6;
		reading.m_iMinute = 0;
		if (m_fLastHours24 >= 0)
		{
			reading.m_iHour = m_fLastHours24;
			reading.m_iMinute = Math.Round(
				(m_fLastHours24 - reading.m_iHour)
				* MS_MatchEnvironmentResolver.MINUTES_PER_HOUR
			);
		}
		reading.m_sWeatherStateId = "MS_4FE0EFC864294BD2";
		if (!m_sLastStateId.IsEmpty())
			reading.m_sWeatherStateId = m_sLastStateId;
		return reading;
	}
}

// Stands in for MS_ScenarioArenaBinding, which needs a loaded RainbowVeil
// runtime. It performs the same one job this suite covers: hand the activating
// match context to the shared match environment.
class MS_EveronTestArenaBinding : MS_ArenaBinding
{
	protected string m_sArenaId;
	protected ref MS_EveronTestMatchEnvironment m_Environment;
	protected ref array<ref MS_EveronMatchEnvironmentRecord> m_aRecords;

	void MS_EveronTestArenaBinding(
		string arenaId,
		MS_EveronTestMatchEnvironment environment,
		array<ref MS_EveronMatchEnvironmentRecord> records)
	{
		m_sArenaId = arenaId;
		m_Environment = environment;
		m_aRecords = records;
	}

	override bool Activate(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		if (!context || context.m_sArenaId != m_sArenaId)
		{
			failureReason = "fixture binding received a mismatched context";
			return false;
		}

		int timeCallsBefore = m_Environment.m_iTimeApplications;
		int weatherCallsBefore = m_Environment.m_iWeatherApplications;
		string applyFailure;
		m_Environment.ApplyForMatch(context, applyFailure);

		MS_EveronMatchEnvironmentRecord record =
			new MS_EveronMatchEnvironmentRecord();
		record.m_sArenaId = context.m_sArenaId;
		record.m_bTimeApplied =
			m_Environment.m_iTimeApplications > timeCallsBefore;
		if (record.m_bTimeApplied)
			record.m_fAppliedHours24 = m_Environment.m_fLastHours24;
		record.m_bWeatherCallMade =
			m_Environment.m_iWeatherApplications > weatherCallsBefore;
		if (record.m_bWeatherCallMade)
		{
			record.m_bWeatherLooping = m_Environment.m_bLastWeatherLooping;
			record.m_sAppliedStateId = m_Environment.m_sLastStateId;
		}
		if (context.m_Environment)
		{
			MS_ResolvedMatchTime resolvedTime =
				context.m_Environment.GetTime();
			if (resolvedTime)
			{
				record.m_iMinuteOfDay = resolvedTime.GetMinuteOfDay();
				record.m_eTimeSource = resolvedTime.GetSource();
			}
			MS_ResolvedMatchWeather resolvedWeather =
				context.m_Environment.GetWeather();
			if (resolvedWeather)
				record.m_eWeatherSource = resolvedWeather.GetSource();
		}
		m_aRecords.Insert(record);
		return true;
	}
}

class MS_EveronTestModeModule : MS_ModeModule
{
	protected ref MS_MatchContext m_Context;

	override MS_EOperationStatus BeginPrepare(
		MS_MatchContext context,
		out string failureReason)
	{
		failureReason = "";
		m_Context = context;
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollPrepare(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollStart(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollMatch(
		out MS_MatchResult result,
		out string failureReason)
	{
		failureReason = "";
		result = new MS_MatchResult();
		result.m_iMatchSequence = m_Context.m_iMatchSequence;
		result.m_iGeneration = m_Context.m_iGeneration;
		result.m_sPlaylistEntryId = m_Context.m_sPlaylistEntryId;
		result.m_sWorldId = m_Context.m_sWorldId;
		result.m_sArenaId = m_Context.m_sArenaId;
		result.m_sModeId = m_Context.m_sModeId;
		result.m_sRulesetId = m_Context.m_sRulesetId;
		result.m_eCompletionReason = MS_EMatchCompletionReason.TIME_LIMIT;
		return MS_EOperationStatus.SUCCEEDED;
	}
}

// Stands in for the shipped AL mode, whose module needs a loaded game mode.
class MS_EveronTestModeFactory : MS_ModeFactory
{
	override MS_ModeModule CreateMode(MS_MatchContext context)
	{
		return new MS_EveronTestModeModule();
	}
}

class MS_EveronMatchEnvironmentFixture
{
	static const string WORLD_ID = "everon";
	static const int MAXIMUM_PLAYERS = 30;
	static const int PLAYER_COUNT = 8;
	static const int MAX_TICKS_PER_MATCH = 32;

	ref MS_HostPolicy m_Policy;
	ref MS_Playlist m_Playlist;
	ref MS_ModeFactory m_Mode = new MS_EveronTestModeFactory();
	ref MS_ArenaCatalog m_Arenas;
	ref MS_HostCoordinator m_Host;
	ref MS_EveronTestMatchEnvironment m_Environment;
	ref array<ref MS_EveronMatchEnvironmentRecord> m_aRecords = {};

	void MS_EveronMatchEnvironmentFixture(
		MS_MatchEnvironmentSpec worldDefault)
	{
		m_Policy = new MS_HostPolicy();
		m_Policy.m_iPrepareTimeoutMs = 1000;
		m_Policy.m_iStartTimeoutMs = 1000;
		m_Policy.m_iCompleteDurationMs = 0;
		m_Policy.m_iTeardownTimeoutMs = 1000;
		m_Policy.m_iSelectionHistoryLimit = 16;
		m_Policy.m_DefaultEnvironment = worldDefault;
		m_Playlist = new MS_Playlist();
		m_Arenas = new MS_ArenaCatalog();
		m_Host = new MS_HostCoordinator();
		m_Host.SetPlaylistSelector(new MS_TestOrderedPlaylistSelector());
		m_Environment = new MS_EveronTestMatchEnvironment();
	}

	// Mirrors what MS_ScenarioAssemblyCompiler produces for one AL arena and
	// its single enabled playlist entry.
	bool AddArena(
		string arenaId,
		int rotationOrder,
		MS_MatchEnvironmentSpec entryEnvironment,
		out string rejectionReason)
	{
		rejectionReason = "";
		MS_ArenaDefinition arena = new MS_ArenaDefinition();
		arena.m_sArenaId = arenaId;
		arena.m_sWorldId = WORLD_ID;
		arena.m_sDisplayName = arenaId;
		arena.m_iMinimumPlayers = 1;
		arena.m_iMaximumPlayers = MAXIMUM_PLAYERS;
		if (!m_Arenas.Register(
			arena,
			new MS_EveronTestArenaBinding(
				arenaId,
				m_Environment,
				m_aRecords
			),
			rejectionReason
		))
		{
			return false;
		}

		MS_PlaylistEntry entry;
		if (!MS_ScenarioAssemblyCompiler.CompilePlaylistIdentity(
			WORLD_ID,
			MS_AggressiveLoiteringModeFactory.MODE_ID,
			arenaId,
			"timed-team-deathmatch",
			"environment-" + arenaId,
			rotationOrder,
			entry,
			rejectionReason
		))
		{
			return false;
		}
		entry.m_Mode = m_Mode;
		entry.m_iMaximumPlayers = MAXIMUM_PLAYERS;
		entry.m_iCooldownMatches = 1;
		entry.m_Environment = entryEnvironment;
		if (!entry.IsValid(rejectionReason))
			return false;
		m_Playlist.Add(entry);
		return true;
	}

	bool Configure(out string rejectionReason)
	{
		return m_Host.Configure(
			WORLD_ID,
			m_Policy,
			m_Playlist,
			m_Arenas,
			rejectionReason
		);
	}

	// Follow completed lifecycle cycles rather than assuming startup takes a
	// single tick. Keep a finite budget so a stuck phase still fails the test.
	bool RunMatches(int matchCount)
	{
		string rejectionReason;
		WorldTimestamp start;
		if (!m_Host.Start(start, PLAYER_COUNT, rejectionReason))
			return false;
		int completed;
		bool sawComplete;
		int ticks = matchCount * MAX_TICKS_PER_MATCH;
		for (int tick = 0; tick < ticks; tick++)
		{
			m_Host.Tick(start.PlusMilliseconds(tick), PLAYER_COUNT);
			if (m_Host.GetPhase() == MS_EHostPhase.COMPLETE)
				sawComplete = true;
			if (sawComplete && m_Host.GetPhase() == MS_EHostPhase.SELECTING)
			{
				completed++;
				sawComplete = false;
				if (completed == matchCount)
					return true;
			}
		}
		return false;
	}

	MS_EveronMatchEnvironmentRecord GetRecord(int index)
	{
		if (index < 0 || index >= m_aRecords.Count())
			return null;
		return m_aRecords[index];
	}
}

class MS_EveronMatchEnvironmentIntegrationTestSuite
{
	static bool RunAll()
	{
		int passed;
		int failed;
		TestAuthoredWorldTimeDefaultCompiles(passed, failed);
		TestAuthoredWorldWeatherDefaultCompiles(passed, failed);
		TestAuthoredPlaylistTimeOverrideCompiles(passed, failed);
		TestAuthoredPlaylistWeatherOverrideCompiles(passed, failed);
		TestShippedRotationAppliesAuthoredEnvironment(passed, failed);
		TestEntryOverridesOneAxisOnly(passed, failed);
		TestInheritedAutomaticWeather(passed, failed);
		TestUnknownWeatherStateDoesNotAbortTheMatch(passed, failed);
		TestEngineRejectionDoesNotAbortTheMatch(passed, failed);
		TestMatchLinesCarryConfiguredAndActualEnvironment(passed, failed);

		LogLevel level = LogLevel.NORMAL;
		if (failed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"MS_TEST event=everon_match_environment_complete passed=%1 failed=%2",
			passed,
			failed,
			level: level
		);
		return failed == 0;
	}

	// The shipped world root authors Fixed time at 18:00. The other
	// two behaviors and every out-of-range value are covered here because a
	// designer reaches them from the same combo box.
	protected static void TestAuthoredWorldTimeDefaultCompiles(
		inout int passed,
		inout int failed)
	{
		MS_MatchTimeSpec spec;
		string rejectionReason;
		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompileWorldTimeDefault(
				MS_ETimeConfigurationBehavior.FIXED_TIME,
				"18:00",
				"06:00",
				"18:00",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.m_eBehavior == MS_EMatchTimeBehavior.FIXED_TIME
				&& spec.GetFixedMinuteOfDay() == 1080,
			"authored global fixed time compiles to a Core time spec",
			passed,
			failed
		);

		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompileWorldTimeDefault(
				MS_ETimeConfigurationBehavior.RANDOM_TIME,
				"12:00",
				"06:00",
				"18:00",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.m_eBehavior == MS_EMatchTimeBehavior.RANDOM_TIME
				&& spec.GetRandomEarliestMinuteOfDay() == 360
				&& spec.GetRandomSpanMinutes() == 721,
			"authored global random window compiles to its inclusive span",
			passed,
			failed
		);

		spec = null;
		Check(
			!MS_ScenarioMatchEnvironmentAuthoring.CompileWorldTimeDefault(
				MS_ETimeConfigurationBehavior.INHERIT_LOWER_LEVEL,
				"12:00",
				"06:00",
				"18:00",
				spec,
				rejectionReason
			)
				&& !spec
				&& rejectionReason == "global time behavior is invalid",
			"the lowest configurator level may not inherit its time",
			passed,
			failed
		);

		spec = null;
		Check(
			!MS_ScenarioMatchEnvironmentAuthoring.CompileWorldTimeDefault(
				MS_ETimeConfigurationBehavior.FIXED_TIME,
				"24:00",
				"06:00",
				"18:00",
				spec,
				rejectionReason
			)
				&& !spec
				&& rejectionReason == "global fixed time \"24:00\" is not a valid HH:MM time",
			"an out-of-range global fixed hour fails the world closed",
			passed,
			failed
		);
	}

	protected static void TestAuthoredWorldWeatherDefaultCompiles(
		inout int passed,
		inout int failed)
	{
		MS_MatchWeatherSpec spec;
		string rejectionReason;

		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompileWorldWeatherDefault(
				MS_EWeatherConfigurationBehavior.AUTOMATIC_WEATHER,
				"",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.m_eBehavior
					== MS_EMatchWeatherBehavior.AUTOMATIC_WEATHER,
			"authored global automatic weather compiles without a state",
			passed,
			failed
		);

		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompileWorldWeatherDefault(
				MS_EWeatherConfigurationBehavior.FIXED_STATE,
				"MS_216F4BEB17304212",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.m_eBehavior == MS_EMatchWeatherBehavior.FIXED_STATE
				&& spec.m_sStateId == "MS_216F4BEB17304212",
			"authored global fixed weather compiles to that state",
			passed,
			failed
		);

		spec = null;
		Check(
			!MS_ScenarioMatchEnvironmentAuthoring.CompileWorldWeatherDefault(
				MS_EWeatherConfigurationBehavior.FIXED_STATE,
				"",
				spec,
				rejectionReason
			)
				&& !spec
				&& rejectionReason == "global fixed weather state is empty",
			"a blank global fixed weather state fails the world closed",
			passed,
			failed
		);
	}

	// The shipped islanded in a stream of stars entry authors Fixed time at 17:00; Vanilla
	// and Pils leave the override at Inherit.
	protected static void TestAuthoredPlaylistTimeOverrideCompiles(
		inout int passed,
		inout int failed)
	{
		MS_MatchTimeSpec spec;
		string rejectionReason;
		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
				MS_EPlaylistTimeOverride.INHERIT,
				"12:00",
				"06:00",
				"18:00",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.IsInherit(),
			"an unset entry time override compiles to inherit",
			passed,
			failed
		);

		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
				MS_EPlaylistTimeOverride.FIXED_TIME,
				"17:00",
				"06:00",
				"18:00",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.GetFixedMinuteOfDay() == 1020,
			"an authored entry fixed time compiles to that clock value",
			passed,
			failed
		);

		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
				MS_EPlaylistTimeOverride.RANDOM_TIME,
				"12:00",
				"21:30",
				"03:00",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.GetRandomEarliestMinuteOfDay() == 1290
				&& spec.GetRandomSpanMinutes() == 331,
			"an authored entry random window keeps its authored endpoints",
			passed,
			failed
		);

		spec = null;
		Check(
			!MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
				MS_EPlaylistTimeOverride.FIXED_TIME,
				"24:00",
				"06:00",
				"18:00",
				spec,
				rejectionReason
			)
				&& !spec
				&& rejectionReason == "entry fixed time \"24:00\" is not a valid HH:MM time",
			"an out-of-range entry fixed hour fails the world closed",
			passed,
			failed
		);
	}

	protected static void TestAuthoredPlaylistWeatherOverrideCompiles(
		inout int passed,
		inout int failed)
	{
		MS_MatchWeatherSpec spec;
		string rejectionReason;
		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistWeatherOverride(
				MS_EPlaylistWeatherOverride.INHERIT,
				"",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.IsInherit(),
			"an unset entry weather override compiles to inherit",
			passed,
			failed
		);


		Check(
			MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistWeatherOverride(
				MS_EPlaylistWeatherOverride.FIXED_STATE,
				"MS_FD587AF8D15B4636",
				spec,
				rejectionReason
			)
				&& spec
				&& spec.m_sStateId == "MS_FD587AF8D15B4636",
			"an authored entry fixed weather compiles to that state",
			passed,
			failed
		);

		spec = null;
		Check(
			!MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistWeatherOverride(
				MS_EPlaylistWeatherOverride.FIXED_STATE,
				"",
				spec,
				rejectionReason
			)
				&& !spec
				&& rejectionReason == "entry fixed weather state is empty",
			"a blank entry fixed weather state fails the world closed",
			passed,
			failed
		);
	}

	// The shipped rotation: a world default of 18:00, islanded in a stream of stars
	// overriding to 17:00, and Vanilla and Pils inheriting. Weather is added
	// here as a pinned global default to prove both axes travel together.
	protected static void TestShippedRotationAppliesAuthoredEnvironment(
		inout int passed,
		inout int failed)
	{
		string rejectionReason;
		MS_EveronMatchEnvironmentFixture fixture =
			new MS_EveronMatchEnvironmentFixture(
				CompileWorldDefault(
					MS_ETimeConfigurationBehavior.FIXED_TIME,
					18,
					MS_EWeatherConfigurationBehavior.FIXED_STATE,
					"MS_216F4BEB17304212"
				)
			);

		bool located = fixture.AddArena(
			"vanilla",
			0,
			CompileEntryOverride(
				MS_EPlaylistTimeOverride.INHERIT,
				12,
				MS_EPlaylistWeatherOverride.INHERIT,
				""
			),
			rejectionReason
		);
		located = located && fixture.AddArena(
			"islanded-in-a-stream-of-stars",
			1,
			CompileEntryOverride(
				MS_EPlaylistTimeOverride.FIXED_TIME,
				17,
				MS_EPlaylistWeatherOverride.INHERIT,
				""
			),
			rejectionReason
		);
		located = located && fixture.AddArena(
			"pils",
			2,
			CompileEntryOverride(
				MS_EPlaylistTimeOverride.INHERIT,
				12,
				MS_EPlaylistWeatherOverride.INHERIT,
				""
			),
			rejectionReason
		);
		Check(
			located && fixture.Configure(rejectionReason),
			"the authored world and its three arenas configure the host",
			passed,
			failed
		);

		Check(fixture.RunMatches(3), "environment rotation completes three matches", passed, failed);
		Check(
			fixture.m_aRecords.Count() == 3,
			"three complete match cycles activate three arenas",
			passed,
			failed
		);

		MS_EveronMatchEnvironmentRecord vanillaRecord = fixture.GetRecord(0);
		Check(
			vanillaRecord
				&& vanillaRecord.m_sArenaId == "vanilla"
				&& vanillaRecord.m_bTimeApplied
				&& vanillaRecord.m_iMinuteOfDay == 1080
				&& vanillaRecord.m_eTimeSource
					== MS_EMatchEnvironmentSource.WORLD_DEFAULT
				&& Math.AbsFloat(vanillaRecord.m_fAppliedHours24 - 18.0) < 0.001
				&& !vanillaRecord.m_bWeatherLooping
				&& vanillaRecord.m_sAppliedStateId == "MS_216F4BEB17304212",
			"an inheriting arena runs at the authored 18:00 and Overcast",
			passed,
			failed
		);

		MS_EveronMatchEnvironmentRecord islandedRecord = fixture.GetRecord(1);
		Check(
			islandedRecord
				&& islandedRecord.m_sArenaId == "islanded-in-a-stream-of-stars"
				&& islandedRecord.m_iMinuteOfDay == 1020
				&& islandedRecord.m_eTimeSource
					== MS_EMatchEnvironmentSource.PLAYLIST_ENTRY
				&& Math.AbsFloat(islandedRecord.m_fAppliedHours24 - 17.0)
					< 0.001
				&& islandedRecord.m_sAppliedStateId == "MS_216F4BEB17304212"
				&& islandedRecord.m_eWeatherSource
					== MS_EMatchEnvironmentSource.WORLD_DEFAULT,
			"the overriding arena keeps world weather at its own 17:00",
			passed,
			failed
		);

		MS_EveronMatchEnvironmentRecord pils = fixture.GetRecord(2);
		Check(
			pils
				&& pils.m_sArenaId == "pils"
				&& pils.m_iMinuteOfDay == 1080
				&& pils.m_sAppliedStateId == "MS_216F4BEB17304212",
			"a later inheriting arena is not left at the override time",
			passed,
			failed
		);

		Check(
			fixture.m_Environment.m_iTimeApplications == 3
				&& fixture.m_Environment.m_iWeatherApplications == 3,
			"each match applies both environment axes exactly once",
			passed,
			failed
		);
	}

	protected static void TestEntryOverridesOneAxisOnly(
		inout int passed,
		inout int failed)
	{
		string rejectionReason;
		MS_EveronMatchEnvironmentFixture fixture =
			new MS_EveronMatchEnvironmentFixture(
				CompileWorldDefault(
					MS_ETimeConfigurationBehavior.FIXED_TIME,
					18,
					MS_EWeatherConfigurationBehavior.FIXED_STATE,
					"MS_4FE0EFC864294BD2"
				)
			);
		fixture.AddArena(
			"vanilla",
			0,
			CompileEntryOverride(
				MS_EPlaylistTimeOverride.INHERIT,
				12,
				MS_EPlaylistWeatherOverride.FIXED_STATE,
				"MS_FD587AF8D15B4636"
			),
			rejectionReason
		);
		fixture.Configure(rejectionReason);
		Check(fixture.RunMatches(1), "entry override match completes", passed, failed);

		MS_EveronMatchEnvironmentRecord record = fixture.GetRecord(0);
		Check(
			record
				&& record.m_iMinuteOfDay == 1080
				&& record.m_eTimeSource
					== MS_EMatchEnvironmentSource.WORLD_DEFAULT
				&& record.m_sAppliedStateId == "MS_FD587AF8D15B4636"
				&& record.m_eWeatherSource
					== MS_EMatchEnvironmentSource.PLAYLIST_ENTRY,
			"an entry pinning only weather still runs at the world time",
			passed,
			failed
		);
	}

	// Inheriting automatic weather releases any condition pinned by a prior match.
	protected static void TestInheritedAutomaticWeather(
		inout int passed,
		inout int failed)
	{
		string rejectionReason;
		MS_EveronMatchEnvironmentFixture automaticFixture =
			new MS_EveronMatchEnvironmentFixture(
				CompileWorldDefault(
					MS_ETimeConfigurationBehavior.FIXED_TIME,
					18,
					MS_EWeatherConfigurationBehavior.AUTOMATIC_WEATHER,
					""
				)
			);
		automaticFixture.AddArena(
			"vanilla",
			0,
			CompileEntryOverride(
				MS_EPlaylistTimeOverride.INHERIT,
				12,
				MS_EPlaylistWeatherOverride.INHERIT,
				""
			),
			rejectionReason
		);
		automaticFixture.Configure(rejectionReason);
		Check(automaticFixture.RunMatches(1), "automatic weather match completes", passed, failed);
		MS_EveronMatchEnvironmentRecord released =
			automaticFixture.GetRecord(0);
		Check(
			released
				&& released.m_bWeatherCallMade
				&& released.m_bWeatherLooping
				&& released.m_sAppliedStateId == "",
			"inheriting global automatic weather releases the pin",
			passed,
			failed
		);
	}

	// The published state list is loaded-world data, so a typo can only be
	// caught here. It must be reported without failing the heat.
	protected static void TestUnknownWeatherStateDoesNotAbortTheMatch(
		inout int passed,
		inout int failed)
	{
		string rejectionReason;
		MS_EveronMatchEnvironmentFixture fixture =
			new MS_EveronMatchEnvironmentFixture(
				CompileWorldDefault(
					MS_ETimeConfigurationBehavior.FIXED_TIME,
					18,
					MS_EWeatherConfigurationBehavior.FIXED_STATE,
					"Blizzard"
				)
			);
		fixture.AddArena(
			"vanilla",
			0,
			CompileEntryOverride(
				MS_EPlaylistTimeOverride.INHERIT,
				12,
				MS_EPlaylistWeatherOverride.INHERIT,
				""
			),
			rejectionReason
		);
		fixture.Configure(rejectionReason);
		Check(fixture.RunMatches(1), "unknown weather match still completes", passed, failed);

		MS_HostSnapshot snapshot = fixture.m_Host.BuildSnapshot();
		MS_EveronMatchEnvironmentRecord record = fixture.GetRecord(0);
		Check(
			record
				&& !record.m_bWeatherCallMade
				&& record.m_bTimeApplied
				&& snapshot.m_eLastFailure == MS_EHostFailure.NONE,
			"an unknown weather state is refused without ending the heat",
			passed,
			failed
		);
	}

	protected static void TestEngineRejectionDoesNotAbortTheMatch(
		inout int passed,
		inout int failed)
	{
		string rejectionReason;
		MS_EveronMatchEnvironmentFixture fixture =
			new MS_EveronMatchEnvironmentFixture(
				CompileWorldDefault(
					MS_ETimeConfigurationBehavior.FIXED_TIME,
					18,
					MS_EWeatherConfigurationBehavior.FIXED_STATE,
					"MS_4FE0EFC864294BD2"
				)
			);
		fixture.m_Environment.m_bFailTimeApplication = true;
		fixture.AddArena(
			"vanilla",
			0,
			CompileEntryOverride(
				MS_EPlaylistTimeOverride.INHERIT,
				12,
				MS_EPlaylistWeatherOverride.INHERIT,
				""
			),
			rejectionReason
		);
		fixture.Configure(rejectionReason);
		Check(fixture.RunMatches(1), "engine rejection match still completes", passed, failed);

		MS_HostSnapshot snapshot = fixture.m_Host.BuildSnapshot();
		Check(
			fixture.m_Environment.m_iTimeApplications == 1
				&& fixture.m_Environment.m_iWeatherApplications == 1
				&& snapshot.m_eLastFailure == MS_EHostFailure.NONE,
			"a refused clock change still applies weather and keeps the heat",
			passed,
			failed
		);
	}

	// The activation and match-start lines share one payload that names the
	// resolved configuration and the world's own reading side by side, so a
	// log reader never has to guess which number came from authoring.
	protected static void TestMatchLinesCarryConfiguredAndActualEnvironment(
		inout int passed,
		inout int failed)
	{
		MS_MatchContext context = new MS_MatchContext();
		context.m_sArenaId = "vanilla";
		context.m_sPlaylistEntryId = "vanilla-timed-team-deathmatch";
		context.m_iGeneration = 3;
		context.m_Environment = MS_ResolvedMatchEnvironment.Create(
			MS_ResolvedMatchTime.CreateAt(
				MS_EMatchEnvironmentSource.PLAYLIST_ENTRY,
				MS_EMatchTimeBehavior.FIXED_TIME,
				18 * MS_MatchEnvironmentResolver.MINUTES_PER_HOUR
			),
			MS_ResolvedMatchWeather.Create(
				MS_EMatchEnvironmentSource.WORLD_DEFAULT,
				MS_EMatchWeatherBehavior.CONTINUE_CURRENT_WEATHER,
				""
			)
		);
		MS_ScenarioWorldEnvironmentReading reading =
			new MS_ScenarioWorldEnvironmentReading();
		reading.m_bAvailable = true;
		reading.m_iHour = 18;
		reading.m_iMinute = 7;
		reading.m_sWeatherStateId = "MS_216F4BEB17304212";
		reading.m_sNextWeatherStateId = "MS_FD587AF8D15B4636";

		string payload = MS_ScenarioMatchEnvironment.DescribeMatchEnvironment(
			context,
			reading
		);
		Check(
			payload.Contains("timeSource=PLAYLIST_ENTRY timeOfDay=18:00 actualTime=18:07:00")
				&& payload.Contains("weatherSource=WORLD_DEFAULT weather=continue actualWeather=MS_216F4BEB17304212 nextWeather=MS_FD587AF8D15B4636")
				&& payload.Contains("arenaId=vanilla entry=vanilla-timed-team-deathmatch generation=3"),
			"the environment payload names configured and actual values per axis",
			passed,
			failed
		);

		MS_ScenarioWorldEnvironmentReading unavailable =
			new MS_ScenarioWorldEnvironmentReading();
		unavailable.m_sFailureReason = "world has no time and weather manager";
		string unavailablePayload =
			MS_ScenarioMatchEnvironment.DescribeMatchEnvironment(
				context,
				unavailable
			);
		Check(
			unavailablePayload.Contains("actualTime=unavailable")
				&& unavailablePayload.Contains("actualWeather=unavailable nextWeather=none"),
			"a missing weather manager reads as unavailable, not as a value",
			passed,
			failed
		);
		Check(
			MS_ScenarioMatchEnvironment.DescribeMatchEnvironment(null, reading)
				.Contains("arenaId= entry= generation=0 timeSource=NONE timeOfDay=continue actualTime=18:07:00"),
			"a missing context still reports the world reading",
			passed,
			failed
		);
	}

	protected static MS_MatchEnvironmentSpec CompileWorldDefault(
		MS_ETimeConfigurationBehavior timeBehavior,
		int fixedHour,
		MS_EWeatherConfigurationBehavior weatherBehavior,
		string weatherStateId)
	{
		string rejectionReason;
		MS_MatchTimeSpec time;
		MS_ScenarioMatchEnvironmentAuthoring.CompileWorldTimeDefault(
			timeBehavior,
			fixedHour.ToString() + ":00",
			"06:00",
			"18:00",
			time,
			rejectionReason
		);
		MS_MatchWeatherSpec weather;
		MS_ScenarioMatchEnvironmentAuthoring.CompileWorldWeatherDefault(
			weatherBehavior,
			weatherStateId,
			weather,
			rejectionReason
		);
		return MS_MatchEnvironmentSpec.Create(time, weather);
	}

	protected static MS_MatchEnvironmentSpec CompileEntryOverride(
		MS_EPlaylistTimeOverride timeOverride,
		int hour,
		MS_EPlaylistWeatherOverride weatherOverride,
		string weatherStateId)
	{
		string rejectionReason;
		MS_MatchTimeSpec time;
		MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
			timeOverride,
			hour.ToString() + ":00",
			"06:00",
			"18:00",
			time,
			rejectionReason
		);
		MS_MatchWeatherSpec weather;
		MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistWeatherOverride(
			weatherOverride,
			weatherStateId,
			weather,
			rejectionReason
		);
		return MS_MatchEnvironmentSpec.Create(time, weather);
	}

	protected static void Check(
		bool condition,
		string caseName,
		inout int passed,
		inout int failed)
	{
		if (condition)
		{
			passed++;
			return;
		}
		failed++;
		PrintFormat(
			"MS_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}
