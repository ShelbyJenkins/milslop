// Shared match-environment resolver. The world root authors one
// global clock, calendar, time scale and weather defaults; each playlist entry may
// override them independently. This file translates both authoring surfaces into the
// Core match-environment contract and owns the engine calls that apply the
// resolved value.

class MS_ScenarioMatchEnvironmentAuthoring
{
	// The world default is the lowest authoring level, so it must name a
	// concrete behavior. Inheriting there has nothing left to inherit from.
	static bool CompileWorldTimeDefault(
		MS_ETimeConfigurationBehavior behavior,
		string fixedTime,
		string randomEarliestStart,
		string randomLatestStart,
		out MS_MatchTimeSpec spec,
		out string rejectionReason)
	{
		spec = null;
		rejectionReason = "";
		if (behavior == MS_ETimeConfigurationBehavior.CONTINUE_CURRENT_TIME)
		{
			spec = MS_MatchTimeSpec.CreateContinue();
			return true;
		}
		if (behavior == MS_ETimeConfigurationBehavior.FIXED_TIME)
			return CompileFixedTime(fixedTime, "global", spec, rejectionReason);
		if (behavior == MS_ETimeConfigurationBehavior.RANDOM_TIME)
			return CompileRandomTime(randomEarliestStart, randomLatestStart, "global", spec, rejectionReason);

		rejectionReason = "global time behavior is invalid";
		return false;
	}

	protected static bool CompileFixedTime(
		string fixedTime,
		string level,
		out MS_MatchTimeSpec spec,
		out string rejectionReason)
	{
		int hour;
		int minute;
		if (!MS_MatchEnvironmentResolver.TryParseClockTime(fixedTime, hour, minute))
		{
			rejectionReason = string.Format("%1 fixed time \"%2\" is not a valid HH:MM time", level, fixedTime);
			return false;
		}
		spec = MS_MatchTimeSpec.CreateFixed(hour, minute);
		return true;
	}

	protected static bool CompileRandomTime(
		string earliestStart,
		string latestStart,
		string level,
		out MS_MatchTimeSpec spec,
		out string rejectionReason)
	{
		int earliestHour;
		int earliestMinute;
		int latestHour;
		int latestMinute;
		if (!MS_MatchEnvironmentResolver.TryParseClockTime(earliestStart, earliestHour, earliestMinute))
			rejectionReason = string.Format("%1 random earliest start \"%2\" requires HH:MM (for example 07:00)", level, earliestStart);
		if (!MS_MatchEnvironmentResolver.TryParseClockTime(latestStart, latestHour, latestMinute))
		{
			if (!rejectionReason.IsEmpty())
				rejectionReason += ". ";
			rejectionReason += string.Format("%1 random latest start \"%2\" requires HH:MM (for example 19:00)", level, latestStart);
		}
		if (!rejectionReason.IsEmpty())
			return false;
		spec = MS_MatchTimeSpec.CreateRandom(earliestHour, earliestMinute, latestHour, latestMinute);
		return true;
	}

	static bool CompileWorldWeatherDefault(
		MS_EWeatherConfigurationBehavior behavior,
		string stateId,
		out MS_MatchWeatherSpec spec,
		out string rejectionReason,
		array<ref MS_MatchWeatherCandidate> candidates = null)
	{
		spec = null;
		rejectionReason = "";
		if (behavior == MS_EWeatherConfigurationBehavior.AUTOMATIC_WEATHER)
		{
			spec = MS_MatchWeatherSpec.CreateAutomatic();
			return true;
		}
		if (behavior == MS_EWeatherConfigurationBehavior.FIXED_STATE)
		{
			if (stateId.IsEmpty())
			{
				rejectionReason = "global fixed weather state is empty";
				return false;
			}
			spec = MS_MatchWeatherSpec.CreateFixed(stateId);
			return spec.IsValid(rejectionReason);
		}
		if (behavior == MS_EWeatherConfigurationBehavior.RANDOM_STATE)
		{
			spec = MS_MatchWeatherSpec.CreateRandom(candidates);
			return spec.IsValid(rejectionReason);
		}
		rejectionReason = "global weather behavior is invalid";
		return false;
	}

	static bool CompilePlaylistTimeOverride(
		MS_EPlaylistTimeOverride timeOverride,
		string fixedTime,
		string randomEarliestStart,
		string randomLatestStart,
		out MS_MatchTimeSpec spec,
		out string rejectionReason)
	{
		spec = null;
		rejectionReason = "";
		if (timeOverride == MS_EPlaylistTimeOverride.INHERIT)
		{
			spec = MS_MatchTimeSpec.CreateInherit();
			return true;
		}
		if (timeOverride == MS_EPlaylistTimeOverride.CONTINUE_CURRENT_TIME)
		{
			spec = MS_MatchTimeSpec.CreateContinue();
			return true;
		}
		if (timeOverride == MS_EPlaylistTimeOverride.FIXED_TIME)
			return CompileFixedTime(fixedTime, "entry", spec, rejectionReason);
		if (timeOverride == MS_EPlaylistTimeOverride.RANDOM_TIME)
			return CompileRandomTime(randomEarliestStart, randomLatestStart, "entry", spec, rejectionReason);

		rejectionReason = "entry time behavior is invalid";
		return false;
	}

	static bool CompilePlaylistWeatherOverride(
		MS_EPlaylistWeatherOverride weatherOverride,
		string stateId,
		out MS_MatchWeatherSpec spec,
		out string rejectionReason,
		array<ref MS_MatchWeatherTransition> transitions = null,
		array<ref MS_MatchWeatherCandidate> candidates = null)
	{
		spec = null;
		rejectionReason = "";
		if (weatherOverride == MS_EPlaylistWeatherOverride.INHERIT)
		{
			spec = MS_MatchWeatherSpec.CreateInherit();
			return true;
		}
		if (weatherOverride == MS_EPlaylistWeatherOverride.FIXED_STATE)
		{
			if (stateId.IsEmpty())
			{
				rejectionReason = "entry fixed weather state is empty";
				return false;
			}
			spec = MS_MatchWeatherSpec.CreateFixed(stateId);
			return spec.IsValid(rejectionReason);
		}
		if (weatherOverride == MS_EPlaylistWeatherOverride.TRANSITIONS || weatherOverride == MS_EPlaylistWeatherOverride.RANDOM_TRANSITIONS)
		{
			spec = new MS_MatchWeatherSpec();
			spec.m_iWindDirection = -1;
			spec.m_eBehavior = MS_EMatchWeatherBehavior.TRANSITIONS;
			if (weatherOverride == MS_EPlaylistWeatherOverride.RANDOM_TRANSITIONS)
				spec.m_eBehavior = MS_EMatchWeatherBehavior.RANDOM_TRANSITIONS;
			spec.m_aWeatherTransitions = transitions;
			return spec.IsValid(rejectionReason);
		}
		if (weatherOverride == MS_EPlaylistWeatherOverride.RANDOM_STATE)
		{
			spec = MS_MatchWeatherSpec.CreateRandom(candidates);
			return spec.IsValid(rejectionReason);
		}
		rejectionReason = "entry weather behavior is invalid";
		return false;
	}

}

// What the loaded world actually reports, as opposed to what the match
// resolved. Both are logged together so a log reader can tell an authoring
// value from an engine value without a second lookup.
class MS_ScenarioWorldEnvironmentReading
{
	bool m_bAvailable;
	int m_iYear;
	int m_iMonth;
	int m_iDay;
	int m_iHour = -1;
	int m_iMinute = -1;
	int m_iSecond;
	float m_fTimeScale = -1;
	string m_sWeatherStateId = "";
	string m_sNextWeatherStateId = "";
	string m_sFailureReason = "";

	string DescribeDate()
	{
		if (!m_bAvailable)
			return "unavailable";
		return m_iYear.ToString() + "-"
			+ MS_MatchEnvironmentResolver.FormatMonthDay(m_iMonth, m_iDay);
	}

	string DescribeTimeScale()
	{
		if (!m_bAvailable || m_fTimeScale < 0)
			return "unavailable";
		return m_fTimeScale.ToString();
	}

	// HH:MM:SS. The engine keeps the clock as a float, so a clock set to
	// 09:05:00 reads back 09:04:59 a moment later; the seconds are what let
	// a reader see that as the same instant rather than a lost minute.
	string DescribeTime()
	{
		if (!m_bAvailable || m_iHour < 0 || m_iMinute < 0)
			return "unavailable";
		return MS_MatchEnvironmentResolver.FormatMinuteOfDay(
				m_iHour * MS_MatchEnvironmentResolver.MINUTES_PER_HOUR + m_iMinute
			)
			+ ":"
			+ FormatSeconds(m_iSecond);
	}

	protected static string FormatSeconds(int seconds)
	{
		if (seconds < 0)
			seconds = 0;
		if (seconds < 10)
			return "0" + seconds.ToString();
		return seconds.ToString();
	}

	string DescribeWeather()
	{
		if (!m_bAvailable)
			return "unavailable";
		if (m_sWeatherStateId.IsEmpty())
			return "none";
		return m_sWeatherStateId;
	}

	string DescribeNextWeather()
	{
		if (!m_bAvailable || m_sNextWeatherStateId.IsEmpty())
			return "none";
		return m_sNextWeatherStateId;
	}
}

class MS_ScenarioMatchEnvironment
{
	protected static const int REAL_SECONDS_PER_DAY = 86400;
	protected int m_iMatchYear, m_iMatchMonth, m_iMatchDay;

	// The in-game hours vanilla passes when it pins a weather state. A zero
	// transition makes the change a cut rather than a multi-hour dissolve,
	// which is what a match start wants.
	protected static const float PINNED_STATE_DURATION_HOURS = 0.001;
	protected static const float IMMEDIATE_TRANSITION_HOURS = 0;

	bool ApplyForMatch(MS_MatchContext context, out string failureReason, int warmupSeconds = 0)
	{
		string dateFailure;
		string timeFailure;
		string timeScaleFailure;
		string weatherFailure;
		// Snapshot before a matchup changes the clock or replaces automatic weather.
		if (context && context.m_Environment && context.m_Environment.GetWeather()
			&& context.m_Environment.GetWeather().PinsState())
		{
			TimeAndWeatherManagerEntity manager;
			string reason;
			MS_ScenarioWeatherComponent controller = MS_ScenarioWeatherComponent.Resolve(reason);
			if (controller && ResolveWeatherManager(manager, reason)) controller.SaveAutomaticWeather(manager);
		}
		m_iMatchYear = 0;
		bool dateApplied = ApplyMatchDate(context, dateFailure);
		bool timeScaleApplied = ApplyMatchTimeScale(context, timeScaleFailure);
		bool weatherApplied = ApplyMatchWeather(context, weatherFailure);
		// Apply the clock last because forcing native weather can advance it.
		bool timeApplied = ApplyMatchTime(context, timeFailure, warmupSeconds);
		LogLevel level = LogLevel.DEBUG;
		bool applied = dateApplied && timeApplied && timeScaleApplied && weatherApplied;
		if (!applied)
			level = LogLevel.ERROR;

		MS_ScenarioWorldEnvironmentReading reading = ReadWorldEnvironment();
		string reason = dateFailure;
		if (!reason.IsEmpty() && !timeFailure.IsEmpty())
			reason += "; ";
		reason += timeFailure;
		if (!reason.IsEmpty() && !timeScaleFailure.IsEmpty())
			reason += "; ";
		reason += timeScaleFailure;
		if (!reason.IsEmpty() && !weatherFailure.IsEmpty())
			reason += "; ";
		reason += weatherFailure;
		// string.Format resolves only %1-%9; this checkpoint concatenates.
		string checkpoint = "MS_SCENARIO event=match_environment "
			+ DescribeMatchEnvironment(context, reading)
			+ string.Format(
				" timeApplied=%1 weatherApplied=%2 dateApplied=%3 timeScaleApplied=%4 reason=%5",
				timeApplied,
				weatherApplied,
				dateApplied,
				timeScaleApplied,
				reason
			);
		PrintFormat("%1", checkpoint, level: level);
		failureReason = reason;
		return applied;
	}

	void LogMatchStart(MS_MatchContext context)
	{
		MS_ScenarioWorldEnvironmentReading reading = ReadWorldEnvironment();
		LogLevel level = LogLevel.DEBUG;
		if (!reading.m_bAvailable)
			level = LogLevel.WARNING;
		string checkpoint = "MS_SCENARIO event=match_started_environment "
			+ DescribeMatchEnvironment(context, reading);
		if (!reading.m_bAvailable)
			checkpoint += " reason=" + reading.m_sFailureReason;
		PrintFormat("%1", checkpoint, level: level);
	}

	// One key=value payload shared by the activation and match-start lines:
	// the resolved configuration (source + value per axis) and the world's
	// actual clock and weather state read at the same moment.
	static string DescribeMatchEnvironment(
		MS_MatchContext context,
		notnull MS_ScenarioWorldEnvironmentReading reading)
	{
		string arenaId = "";
		string entryId = "";
		int generation = 0;
		string timeSource = "NONE";
		string timeOfDay = "continue";
		string dateSource = "NONE";
		string date = "continue";
		string timeScaleSource = "NONE";
		string timeScale = "continue";
		string weatherSource = "NONE";
		string weather = "continue";
		if (context)
		{
			arenaId = context.m_sArenaId;
			entryId = context.m_sPlaylistEntryId;
			generation = context.m_iGeneration;
			if (context.m_Environment)
			{
				MS_ResolvedMatchTime resolvedTime =
					context.m_Environment.GetTime();
				if (resolvedTime)
				{
					timeSource = typename.EnumToString(
						MS_EMatchEnvironmentSource,
						resolvedTime.GetSource()
					);
					timeOfDay = resolvedTime.Describe();
					dateSource = typename.EnumToString(
						MS_EMatchEnvironmentSource, resolvedTime.GetDateSource());
					date = resolvedTime.DescribeDate();
					timeScaleSource = typename.EnumToString(
						MS_EMatchEnvironmentSource, resolvedTime.GetTimeScaleSource());
					timeScale = resolvedTime.DescribeTimeScale();
				}
				MS_ResolvedMatchWeather resolvedWeather =
					context.m_Environment.GetWeather();
				if (resolvedWeather)
				{
					weatherSource = typename.EnumToString(
						MS_EMatchEnvironmentSource,
						resolvedWeather.GetSource()
					);
					weather = resolvedWeather.Describe();
				}
			}
		}

		return string.Format(
			"arenaId=%1 entry=%2 generation=%3 timeSource=%4 timeOfDay=%5 actualTime=%6",
			arenaId,
			entryId,
			generation,
			timeSource,
			timeOfDay,
			reading.DescribeTime()
		) + string.Format(
			" weatherSource=%1 weather=%2 actualWeather=%3 nextWeather=%4",
			weatherSource,
			weather,
			reading.DescribeWeather(),
			reading.DescribeNextWeather()
		) + string.Format(
			" dateSource=%1 date=%2 actualDate=%3",
			dateSource,
			date,
			reading.DescribeDate()
		) + string.Format(
			" timeScaleSource=%1 timeScale=%2 actualTimeScale=%3",
			timeScaleSource,
			timeScale,
			reading.DescribeTimeScale()
		);
	}

	bool ApplyMatchDate(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		if (!context)
		{
			failureReason = "match context is missing";
			return false;
		}
		if (!context.m_Environment)
			return true;
		MS_ResolvedMatchTime matchTime = context.m_Environment.GetTime();
		if (!matchTime || !matchTime.AppliesDate())
			return true;
		return SetWorldDate(matchTime.GetMonth(), matchTime.GetDay(), failureReason);
	}

	bool ApplyMatchTime(MS_MatchContext context, out string failureReason, int warmupSeconds = 0)
	{
		failureReason = "";
		if (!context)
		{
			failureReason = "match context is missing";
			return false;
		}
		if (!context.m_Environment)
			return true;

		MS_ResolvedMatchTime matchTime = context.m_Environment.GetTime();
		if (!matchTime || !matchTime.AppliesTimeOfDay())
			return true;

		return SetWorldTimeOfDay(matchTime.GetMinuteOfDay(), failureReason, warmupSeconds);
	}

	bool ApplyMatchTimeScale(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		if (!context)
		{
			failureReason = "match context is missing";
			return false;
		}
		if (!context.m_Environment)
			return true;
		MS_ResolvedMatchTime matchTime = context.m_Environment.GetTime();
		if (!matchTime || !matchTime.AppliesTimeScale())
			return true;
		return SetWorldTimeScale(matchTime.GetTimeScale(), failureReason);
	}

	bool ApplyMatchWeather(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		if (!context)
		{
			failureReason = "match context is missing";
			return false;
		}
		if (!context.m_Environment)
			return true;

		MS_ResolvedMatchWeather weather = context.m_Environment.GetWeather();
		if (!weather)
			return true;

		if (weather.ReleasesToAutomatic())
			return SetWorldWeather(true, "", failureReason);

		if (!weather.PinsState())
			return true;

		// The published state list is loaded-world data, so an authored id can
		// only be checked here. Name what the world does publish; a typo is
		// otherwise invisible.
		array<string> availableStates = {};
		if (!CollectWeatherStates(availableStates, failureReason))
			return false;
		if (!availableStates.Contains(weather.GetStateId()))
		{
			failureReason = "world publishes no weather state "
				+ weather.GetStateId()
				+ "; available: "
				+ JoinStates(availableStates);
			return false;
		}

		return SetWorldWeather(false, weather.GetStateId(), failureReason);
	}

	protected string JoinStates(notnull array<string> stateIds)
	{
		string joined = "";
		foreach (string stateId : stateIds)
		{
			if (!joined.IsEmpty())
				joined += ",";
			joined += stateId;
		}
		if (joined.IsEmpty())
			return "none";
		return joined;
	}

	// The engine reads and writes below are the only ones in the match
	// environment path. A fixture overrides them to record what was requested
	// without a loaded world.
	protected bool SetWorldDate(int month, int day, out string failureReason)
	{
		TimeAndWeatherManagerEntity manager;
		if (!ResolveWeatherManager(manager, failureReason))
			return false;
		int year = manager.GetYear();
		if (!manager.CheckValidDate(year, month, day))
		{
			failureReason = string.Format(
				"requested date does not exist in world year: %1-%2", year,
				MS_MatchEnvironmentResolver.FormatMonthDay(month, day));
			return false;
		}
		if ((month != manager.GetMonth() || day != manager.GetDay()) && !manager.SetDate(year, month, day, true))
		{
			failureReason = "engine rejected the requested calendar date";
			return false;
		}
		return true;
	}

	protected bool SetWorldTimeOfDay(int minuteOfDay, out string failureReason, int warmupSeconds)
	{
		TimeAndWeatherManagerEntity manager;
		if (!ResolveWeatherManager(manager, failureReason))
			return false;
		// Keep the live date even if warm-up or deployment crosses midnight.
		if (!m_iMatchYear)
			manager.GetDate(m_iMatchYear, m_iMatchMonth, m_iMatchDay);
		int year = m_iMatchYear, month = m_iMatchMonth, day = m_iMatchDay;
		int seconds = minuteOfDay * 60;
		float dayDuration = manager.GetDayDuration();
		if (warmupSeconds > 0 && manager.GetIsDayAutoAdvanced() && dayDuration > 0)
			seconds -= Math.Round(warmupSeconds * (REAL_SECONDS_PER_DAY / dayDuration));
		while (seconds < 0)
		{
			seconds += REAL_SECONDS_PER_DAY;
			day--;
			if (day > 0) continue;
			month--;
			if (month == 0)
			{
				year--;
				month = 12;
			}
			day = SCR_DateTimeHelper.GetMaxDayFromMonth(month, year);
		}
		if ((year != manager.GetYear() || month != manager.GetMonth() || day != manager.GetDay())
			&& !manager.SetDate(year, month, day, true))
		{
			failureReason = "engine rejected the match clock date";
			return false;
		}
		// Native HH:MM:SS truncates float hours. Keep the value inside the intended second.
		if (!manager.SetTimeOfTheDay((seconds + 0.01) / 3600.0))
		{
			failureReason = "engine rejected the requested time of day";
			return false;
		}
		return true;
	}

	protected bool SetWorldTimeScale(float timeScale, out string failureReason)
	{
		failureReason = "";
		if (!MS_MatchEnvironmentResolver.IsTimeScaleValid(timeScale))
		{
			failureReason = "match time scale must be between 0 and 12";
			return false;
		}
		TimeAndWeatherManagerEntity manager;
		if (!ResolveWeatherManager(manager, failureReason))
			return false;

		// The native manager replicates these changes. Only the world clock is
		// scaled; engine time, physics and AL phase deadlines keep their rate.
		// Zero pauses advancement without passing a zero duration or dividing by it.
		if (timeScale > 0
			&& !manager.SetDayDuration(REAL_SECONDS_PER_DAY / timeScale))
		{
			failureReason = "engine rejected the requested day duration";
			return false;
		}
		if (!manager.SetIsDayAutoAdvanced(timeScale > 0))
		{
			failureReason = "engine rejected the requested clock advancement";
			return false;
		}
		return true;
	}

	protected bool SetWorldWeather(
		bool looping,
		string stateId,
		out string failureReason)
	{
		TimeAndWeatherManagerEntity manager;
		if (!ResolveWeatherManager(manager, failureReason))
			return false;
		MS_ScenarioWeatherComponent controller = MS_ScenarioWeatherComponent.Resolve(failureReason);
		if (!controller) return false;
		array<string> allowed;
		if (looping && !controller.ValidateAutomaticCatalog(manager, allowed, failureReason)) return false;
		if (looping && controller.HasSavedAutomaticWeather())
			return controller.ResumeAutomaticWeather(manager, allowed, failureReason);
		if (!looping) controller.SaveAutomaticWeather(manager);
		float holdHours = PINNED_STATE_DURATION_HOURS;
		if (looping)
		{
			// Keep an already automatic cycle running across match boundaries.
			WeatherStateTransitionNode active = manager.GetTransitionManager().GetCurrentStateTransitionNode();
			WeatherState current = manager.GetCurrentWeatherState();
			if (active && !active.IsLooping() && current && allowed.Contains(current.GetStateName())) return true;
			if (current && !allowed.Contains(current.GetStateName()))
			{
				stateId = allowed[0];
				array<ref WeatherState> states = {};
				manager.GetWeatherStatesList(states);
				foreach (WeatherState candidate : states)
					if (candidate.GetStateName() == stateId) current = candidate;
			}
			if (current) holdHours = Math.RandomFloat(current.GetDurationMin(), current.GetDurationMax());
		}
		// Native looping repeats the selected state. Our adapter argument means
		// automatic progression, so invert it at the engine boundary.
		manager.ForceWeatherTo(
			!looping,
			stateId,
			IMMEDIATE_TRANSITION_HOURS,
			holdHours
		);
		WeatherState applied = manager.GetCurrentWeatherState();
		if (!looping && (!applied || applied.GetStateName() != stateId))
		{
			failureReason = "native weather state was not applied: " + stateId;
			return false;
		}
		return true;
	}

	// The world's clock and weather as the engine reports them now. Never
	// fails the match: an unavailable manager yields an unavailable reading.
	protected MS_ScenarioWorldEnvironmentReading ReadWorldEnvironment()
	{
		MS_ScenarioWorldEnvironmentReading reading =
			new MS_ScenarioWorldEnvironmentReading();
		TimeAndWeatherManagerEntity manager;
		if (!ResolveWeatherManager(manager, reading.m_sFailureReason))
			return reading;

		manager.GetDate(reading.m_iYear, reading.m_iMonth, reading.m_iDay);
		if (!manager.GetIsDayAutoAdvanced())
			reading.m_fTimeScale = 0;
		else
		{
			float dayDuration = manager.GetDayDuration();
			if (dayDuration > 0)
				reading.m_fTimeScale = REAL_SECONDS_PER_DAY / dayDuration;
		}
		manager.GetHoursMinutesSeconds(
			reading.m_iHour,
			reading.m_iMinute,
			reading.m_iSecond
		);
		WeatherState current = manager.GetCurrentWeatherState();
		if (current)
			reading.m_sWeatherStateId = current.GetStateName();
		BaseWeatherStateTransitionManager transitions =
			manager.GetTransitionManager();
		if (transitions)
		{
			WeatherState next = transitions.GetNextState();
			if (next && next.GetStateName() != reading.m_sWeatherStateId)
				reading.m_sNextWeatherStateId = next.GetStateName();
		}
		reading.m_bAvailable = true;
		return reading;
	}

	protected bool CollectWeatherStates(
		notnull array<string> outStateIds,
		out string failureReason)
	{
		outStateIds.Clear();
		TimeAndWeatherManagerEntity manager;
		if (!ResolveWeatherManager(manager, failureReason))
			return false;

		array<ref WeatherState> states = {};
		manager.GetWeatherStatesList(states);
		foreach (WeatherState state : states)
		{
			if (state)
				outStateIds.Insert(state.GetStateName());
		}
		return true;
	}

	protected bool ResolveWeatherManager(
		out TimeAndWeatherManagerEntity manager,
		out string failureReason)
	{
		manager = null;
		failureReason = "";
		if (!GetGame())
		{
			failureReason = "game is unavailable";
			return false;
		}

		ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
		if (!world)
		{
			failureReason = "loaded world is not a ChimeraWorld";
			return false;
		}

		manager = world.GetTimeAndWeatherManager();
		if (!manager)
		{
			failureReason = "world has no time and weather manager";
			return false;
		}
		return true;
	}
}
