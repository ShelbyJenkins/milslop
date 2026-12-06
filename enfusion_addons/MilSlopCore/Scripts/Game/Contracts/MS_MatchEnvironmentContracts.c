// Match environment policy: the clock, calendar and weather a match runs at.
// Every Mil Slop world authors one world-wide default and each playlist
// entry may override clock time, calendar date, time scale and weather independently.
// Core owns precedence and arithmetic; a concrete world translates its own
// authoring types and owns the engine calls that apply the result.

enum MS_EMatchTimeBehavior
{
	INHERIT_LOWER_LEVEL = 0,
	CONTINUE_CURRENT_TIME = 1,
	FIXED_TIME = 2,
	RANDOM_TIME = 3
}

enum MS_EMatchDateBehavior
{
	INHERIT_LOWER_LEVEL = 0,
	CONTINUE_CURRENT_DATE = 1,
	FIXED_DATE = 2
}

// CONTINUE leaves whatever the previous match left in place. AUTOMATIC hands
// the engine's own weather state machine back its freedom, which is a
// different thing: a pinned state stays pinned until something releases it.
enum MS_EMatchWeatherBehavior
{
	INHERIT_LOWER_LEVEL = 0,
	CONTINUE_CURRENT_WEATHER = 1,
	AUTOMATIC_WEATHER = 2,
	FIXED_STATE = 3,
	RANDOM_STATE = 4,
	TRANSITIONS = 5,
	RANDOM_TRANSITIONS = 6
}

// Which configurator level produced an applied value. NONE means no level
// configured that axis, so it is left exactly as the match found it.
enum MS_EMatchEnvironmentSource
{
	NONE = 0,
	WORLD_DEFAULT,
	PLAYLIST_ENTRY
}

[BaseContainerProps()]
class MS_MatchTimeSpec : JsonApiStruct
{
	[Attribute("0", UIWidgets.ComboBox, "How this level selects the match time of day.", "", ParamEnumArray.FromEnum(MS_EMatchTimeBehavior), category: "Mil Slop/Match Environment")]
	MS_EMatchTimeBehavior m_eBehavior;

	[Attribute("12", UIWidgets.EditBox, "Hour applied when the behavior is Fixed time.", "0 23 1", category: "Mil Slop/Match Environment")]
	int m_iFixedHour;

	[Attribute("0", UIWidgets.EditBox, "Minute applied when the behavior is Fixed time.", "0 59 1", category: "Mil Slop/Match Environment")]
	int m_iFixedMinute;

	[Attribute("6", UIWidgets.EditBox, "Earliest hour included when the behavior is Random time.", "0 23 1", category: "Mil Slop/Match Environment")]
	int m_iRandomEarliestHour;

	[Attribute("0", UIWidgets.EditBox, "Earliest minute included when the behavior is Random time.", "0 59 1", category: "Mil Slop/Match Environment")]
	int m_iRandomEarliestMinute;

	[Attribute("18", UIWidgets.EditBox, "Latest hour included when the behavior is Random time.", "0 23 1", category: "Mil Slop/Match Environment")]
	int m_iRandomLatestHour;

	[Attribute("0", UIWidgets.EditBox, "Latest minute included when the behavior is Random time.", "0 59 1", category: "Mil Slop/Match Environment")]
	int m_iRandomLatestMinute;

	[Attribute("0", UIWidgets.ComboBox, "Calendar date selection, independent of clock time. Fixed date keeps the world's year.", "", ParamEnumArray.FromEnum(MS_EMatchDateBehavior), category: "Mil Slop/Match Environment")]
	MS_EMatchDateBehavior m_eDateBehavior;

	[Attribute("6", UIWidgets.EditBox, "Month for Fixed date.", "1 12 1", category: "Mil Slop/Match Environment")]
	int m_iMonth;

	[Attribute("1", UIWidgets.EditBox, "Day of month for Fixed date.", "1 31 1", category: "Mil Slop/Match Environment")]
	int m_iDay;

	[Attribute("0", UIWidgets.CheckBox, "Use this level's time scale; otherwise inherit the next lower level independently of clock time and date.", category: "Mil Slop/Match Environment")]
	bool m_bOverrideTimeScale;

	[Attribute("1", UIWidgets.EditBox, "World clock speed: 0 freezes time, 0.5 is half speed, 1 is real time, and 12 is twelve times real time. Match countdowns are unaffected.", "0 12 0.1", category: "Mil Slop/Match Environment")]
	float m_fTimeScale;

	void MS_MatchTimeSpec()
	{
		RegV("m_eBehavior");
		RegV("m_iFixedHour");
		RegV("m_iFixedMinute");
		RegV("m_iRandomEarliestHour");
		RegV("m_iRandomEarliestMinute");
		RegV("m_iRandomLatestHour");
		RegV("m_iRandomLatestMinute");
		RegV("m_eDateBehavior");
		RegV("m_iMonth");
		RegV("m_iDay");
		RegV("m_bOverrideTimeScale");
		RegV("m_fTimeScale");
	}

	static MS_MatchTimeSpec CreateInherit()
	{
		MS_MatchTimeSpec spec = new MS_MatchTimeSpec();
		spec.m_eBehavior = MS_EMatchTimeBehavior.INHERIT_LOWER_LEVEL;
		return spec;
	}

	static MS_MatchTimeSpec CreateContinue()
	{
		MS_MatchTimeSpec spec = new MS_MatchTimeSpec();
		spec.m_eBehavior = MS_EMatchTimeBehavior.CONTINUE_CURRENT_TIME;
		return spec;
	}

	static MS_MatchTimeSpec CreateFixed(int hour, int minute)
	{
		MS_MatchTimeSpec spec = new MS_MatchTimeSpec();
		spec.m_eBehavior = MS_EMatchTimeBehavior.FIXED_TIME;
		spec.m_iFixedHour = hour;
		spec.m_iFixedMinute = minute;
		return spec;
	}

	static MS_MatchTimeSpec CreateRandom(
		int earliestHour,
		int earliestMinute,
		int latestHour,
		int latestMinute)
	{
		MS_MatchTimeSpec spec = new MS_MatchTimeSpec();
		spec.m_eBehavior = MS_EMatchTimeBehavior.RANDOM_TIME;
		spec.m_iRandomEarliestHour = earliestHour;
		spec.m_iRandomEarliestMinute = earliestMinute;
		spec.m_iRandomLatestHour = latestHour;
		spec.m_iRandomLatestMinute = latestMinute;
		return spec;
	}

	bool IsInherit()
	{
		return m_eBehavior == MS_EMatchTimeBehavior.INHERIT_LOWER_LEVEL;
	}

	// Only the fields the selected behavior actually reads are validated, so
	// an unused clock field left at any value never rejects a world.
	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_eBehavior < MS_EMatchTimeBehavior.INHERIT_LOWER_LEVEL
			|| m_eBehavior > MS_EMatchTimeBehavior.RANDOM_TIME)
		{
			rejectionReason = "match time behavior is invalid";
			return false;
		}

		if (!MS_MatchEnvironmentResolver.IsDateSpecValid(
			m_eDateBehavior, m_iMonth, m_iDay))
		{
			rejectionReason = "match calendar date is invalid";
			return false;
		}

		if (m_bOverrideTimeScale
			&& !MS_MatchEnvironmentResolver.IsTimeScaleValid(m_fTimeScale))
		{
			rejectionReason = "match time scale must be between 0 and 12";
			return false;
		}

		if (m_eBehavior == MS_EMatchTimeBehavior.FIXED_TIME
			&& !MS_MatchEnvironmentResolver.IsClockTimeValid(
				m_iFixedHour,
				m_iFixedMinute
			))
		{
			rejectionReason = "match fixed time is invalid";
			return false;
		}

		if (m_eBehavior == MS_EMatchTimeBehavior.RANDOM_TIME
			&& (!MS_MatchEnvironmentResolver.IsClockTimeValid(
					m_iRandomEarliestHour,
					m_iRandomEarliestMinute
				)
				|| !MS_MatchEnvironmentResolver.IsClockTimeValid(
					m_iRandomLatestHour,
					m_iRandomLatestMinute
				)))
		{
			rejectionReason = "match random time range is invalid";
			return false;
		}

		return true;
	}

	int GetFixedMinuteOfDay()
	{
		return MS_MatchEnvironmentResolver.ToMinuteOfDay(
			m_iFixedHour,
			m_iFixedMinute
		);
	}

	int GetRandomEarliestMinuteOfDay()
	{
		return MS_MatchEnvironmentResolver.ToMinuteOfDay(
			m_iRandomEarliestHour,
			m_iRandomEarliestMinute
		);
	}

	// Count of selectable minutes with both endpoints included. A latest time
	// before the earliest time is a window that wraps past midnight, which is
	// the only way to author a night window.
	int GetRandomSpanMinutes()
	{
		int earliest = GetRandomEarliestMinuteOfDay();
		int latest = MS_MatchEnvironmentResolver.ToMinuteOfDay(
			m_iRandomLatestHour,
			m_iRandomLatestMinute
		);
		int width = latest - earliest;
		while (width < 0)
			width += MS_MatchEnvironmentResolver.MINUTES_PER_DAY;
		return width + 1;
	}
}

[BaseContainerProps()]
class MS_MatchWeatherCandidate : JsonApiStruct
{
	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Native weather preset for Random state. New custom files require Refresh Weather Catalog, then save the world.", "conf")]
	ResourceName m_rConfig;
	[Attribute("1", UIWidgets.EditBox, "Relative share of matches that draw this preset.", "1 1000 1")]
	int m_iWeight;

	void MS_MatchWeatherCandidate()
	{
		RegV("m_rConfig");
		RegV("m_iWeight");
	}
}

[BaseContainerProps()]
class MS_MatchWeatherSpec : JsonApiStruct
{
	[Attribute("0", UIWidgets.ComboBox, "How this level selects the match weather.", "", ParamEnumArray.FromEnum(MS_EMatchWeatherBehavior), category: "Mil Slop/Match Environment")]
	MS_EMatchWeatherBehavior m_eBehavior;

	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Weather held through warm-up and play for Fixed state.", "conf class=WeatherVariant", category: "Mil Slop/Match Environment")]
	ResourceName m_rFixedWeatherConfig;

	string m_sStateId;

	[Attribute("", UIWidgets.Object, "Configure one schedule for Transitions. For Random transitions, the host draws one schedule per match by Weight.", category: "Mil Slop/Match Environment")]
	ref array<ref MS_MatchWeatherTransition> m_aWeatherTransitions;

	[Attribute("", UIWidgets.Object, "Weighted presets drawn once per match for Random state.", category: "Mil Slop/Match Environment")]
	ref array<ref MS_MatchWeatherCandidate> m_aCandidates;

	string GetStateId()
	{
		if (!m_rFixedWeatherConfig.IsEmpty())
			return MS_MatchWeatherPresets.StateId(m_rFixedWeatherConfig);
		return m_sStateId;
	}

	[Attribute("-1", UIWidgets.EditBox, "Wind FROM compass degrees: 0 North, 90 East, 180 South, 270 West, held for the whole round. -1 takes the weather config's direction at round start. Wind speed remains weather-driven.", "-1 359 1")]
	int m_iWindDirection;

	void MS_MatchWeatherSpec()
	{
		RegV("m_iWindDirection");
		RegV("m_rFixedWeatherConfig");
		RegV("m_aWeatherTransitions");
		RegV("m_aCandidates");
		RegV("m_eBehavior");
		RegV("m_sStateId");
	}

	static MS_MatchWeatherSpec CreateInherit()
	{
		MS_MatchWeatherSpec spec = new MS_MatchWeatherSpec();
		spec.m_iWindDirection = -1;
		spec.m_eBehavior = MS_EMatchWeatherBehavior.INHERIT_LOWER_LEVEL;
		return spec;
	}

	static MS_MatchWeatherSpec CreateContinue()
	{
		MS_MatchWeatherSpec spec = new MS_MatchWeatherSpec();
		spec.m_iWindDirection = -1;
		spec.m_eBehavior = MS_EMatchWeatherBehavior.CONTINUE_CURRENT_WEATHER;
		return spec;
	}

	static MS_MatchWeatherSpec CreateAutomatic()
	{
		MS_MatchWeatherSpec spec = new MS_MatchWeatherSpec();
		spec.m_iWindDirection = -1;
		spec.m_eBehavior = MS_EMatchWeatherBehavior.AUTOMATIC_WEATHER;
		return spec;
	}

	static MS_MatchWeatherSpec CreateFixed(string stateId)
	{
		MS_MatchWeatherSpec spec = new MS_MatchWeatherSpec();
		spec.m_iWindDirection = -1;
		spec.m_eBehavior = MS_EMatchWeatherBehavior.FIXED_STATE;
		spec.m_rFixedWeatherConfig = "";
		spec.m_sStateId = stateId;
		return spec;
	}

	static MS_MatchWeatherSpec CreateRandom(array<ref MS_MatchWeatherCandidate> candidates)
	{
		MS_MatchWeatherSpec spec = new MS_MatchWeatherSpec();
		spec.m_iWindDirection = -1;
		spec.m_eBehavior = MS_EMatchWeatherBehavior.RANDOM_STATE;
		spec.m_aCandidates = candidates;
		return spec;
	}

	bool IsInherit()
	{
		return m_eBehavior == MS_EMatchWeatherBehavior.INHERIT_LOWER_LEVEL;
	}

	bool UsesTransitions()
	{
		return m_eBehavior == MS_EMatchWeatherBehavior.TRANSITIONS || m_eBehavior == MS_EMatchWeatherBehavior.RANDOM_TRANSITIONS;
	}

	bool IsValid(out string rejectionReason, int matchSeconds = -1)
	{
		rejectionReason = "";
		if (m_iWindDirection < -1 || m_iWindDirection > 359)
		{
			rejectionReason = "wind direction must be -1 or 0 to 359 degrees";
			return false;
		}
		if (m_eBehavior < MS_EMatchWeatherBehavior.INHERIT_LOWER_LEVEL
			|| m_eBehavior > MS_EMatchWeatherBehavior.RANDOM_TRANSITIONS)
		{
			rejectionReason = "match weather behavior is invalid";
			return false;
		}

		if (m_eBehavior == MS_EMatchWeatherBehavior.FIXED_STATE && GetStateId().IsEmpty())
		{
			rejectionReason = "match fixed weather state is empty";
			return false;
		}

		if (UsesTransitions())
		{
			if (!m_aWeatherTransitions || m_aWeatherTransitions.IsEmpty())
			{
				rejectionReason = "weather transitions require at least one schedule";
				return false;
			}
			if (m_eBehavior == MS_EMatchWeatherBehavior.TRANSITIONS && m_aWeatherTransitions.Count() != 1)
			{
				rejectionReason = "Transitions requires one schedule. Choose Random transitions for multiple schedules";
				return false;
			}
			foreach (int index, MS_MatchWeatherTransition transition : m_aWeatherTransitions)
			{
				if (!transition)
				{
					rejectionReason = string.Format("weather schedule %1 is missing", index + 1);
					return false;
				}
				if (!transition.IsValid(matchSeconds, rejectionReason))
				{
					rejectionReason = string.Format("weather schedule %1: %2", index + 1, rejectionReason);
					return false;
				}
				if (m_eBehavior == MS_EMatchWeatherBehavior.RANDOM_TRANSITIONS && (transition.m_iWeight < 1 || transition.m_iWeight > 1000))
				{
					rejectionReason = string.Format("weather schedule %1: weight must be from 1 to 1000", index + 1);
					return false;
				}
			}
		}
		if (m_eBehavior == MS_EMatchWeatherBehavior.RANDOM_STATE)
		{
			if (!m_aCandidates || m_aCandidates.IsEmpty())
			{
				rejectionReason = "match random weather set is empty";
				return false;
			}
			foreach (MS_MatchWeatherCandidate candidate : m_aCandidates)
			{
				if (!candidate || MS_MatchWeatherPresets.StateId(candidate.m_rConfig).IsEmpty()
					|| candidate.m_iWeight < 1 || candidate.m_iWeight > 1000)
				{
					rejectionReason = "random weather requires a preset and weight from 1 to 1000 for every candidate";
					return false;
				}
			}
		}
		return true;
	}
}

// Clock time, calendar date, time scale and weather inherit independently.
[BaseContainerProps()]
class MS_MatchEnvironmentSpec : JsonApiStruct
{
	[Attribute("", UIWidgets.Object, "Clock time, calendar date and time scale for this level; each inherits independently from the next lower level.", category: "Mil Slop/Match Environment")]
	ref MS_MatchTimeSpec m_Time;

	[Attribute("", UIWidgets.Object, "Weather for this level; inherit defers to the next lower level.", category: "Mil Slop/Match Environment")]
	ref MS_MatchWeatherSpec m_Weather;

	[Attribute("", UIWidgets.Object, "Sea conditions inherit independently of weather.", category: "Mil Slop/Match Environment")]
	ref MS_MatchSeaSpec m_Sea;

	void MS_MatchEnvironmentSpec()
	{
		RegV("m_Time");
		RegV("m_Weather");
		RegV("m_Sea");
	}

	static MS_MatchEnvironmentSpec Create(
		MS_MatchTimeSpec time,
		MS_MatchWeatherSpec weather)
	{
		MS_MatchEnvironmentSpec spec = new MS_MatchEnvironmentSpec();
		spec.m_Time = time;
		spec.m_Weather = weather;
		return spec;
	}

	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_Time && !m_Time.IsValid(rejectionReason))
			return false;
		if (m_Weather && !m_Weather.IsValid(rejectionReason))
			return false;
		if (m_Sea && !m_Sea.IsValid(rejectionReason))
			return false;
		return true;
	}
}

class MS_ResolvedMatchTime
{
	protected MS_EMatchEnvironmentSource m_eSource;
	protected MS_EMatchTimeBehavior m_eBehavior;
	protected int m_iMinuteOfDay = -1;
	protected MS_EMatchEnvironmentSource m_eDateSource;
	protected int m_iMonth;
	protected int m_iDay;
	protected MS_EMatchEnvironmentSource m_eTimeScaleSource;
	protected float m_fTimeScale = -1;

	void SetTimeScale(MS_EMatchEnvironmentSource source, float timeScale)
	{
		m_eTimeScaleSource = source;
		m_fTimeScale = timeScale;
	}

	bool AppliesTimeScale() { return m_fTimeScale >= 0; }
	MS_EMatchEnvironmentSource GetTimeScaleSource() { return m_eTimeScaleSource; }
	float GetTimeScale() { return m_fTimeScale; }

	string DescribeTimeScale()
	{
		if (!AppliesTimeScale())
			return "continue";
		return m_fTimeScale.ToString();
	}

	void SetDate(MS_EMatchEnvironmentSource source, int month = 0, int day = 0)
	{
		m_eDateSource = source;
		m_iMonth = month;
		m_iDay = day;
	}

	bool AppliesDate() { return m_iMonth > 0 && m_iDay > 0; }
	MS_EMatchEnvironmentSource GetDateSource() { return m_eDateSource; }
	int GetMonth() { return m_iMonth; }
	int GetDay() { return m_iDay; }

	string DescribeDate()
	{
		if (!AppliesDate())
			return "continue";
		return MS_MatchEnvironmentResolver.FormatMonthDay(m_iMonth, m_iDay);
	}

	static MS_ResolvedMatchTime CreateContinue(
		MS_EMatchEnvironmentSource source)
	{
		MS_ResolvedMatchTime resolved = new MS_ResolvedMatchTime();
		resolved.m_eSource = source;
		resolved.m_eBehavior = MS_EMatchTimeBehavior.CONTINUE_CURRENT_TIME;
		resolved.m_iMinuteOfDay = -1;
		return resolved;
	}

	static MS_ResolvedMatchTime CreateAt(
		MS_EMatchEnvironmentSource source,
		MS_EMatchTimeBehavior behavior,
		int minuteOfDay)
	{
		MS_ResolvedMatchTime resolved = new MS_ResolvedMatchTime();
		resolved.m_eSource = source;
		resolved.m_eBehavior = behavior;
		resolved.m_iMinuteOfDay = minuteOfDay;
		return resolved;
	}

	bool AppliesTimeOfDay()
	{
		return m_iMinuteOfDay >= 0
			&& m_iMinuteOfDay < MS_MatchEnvironmentResolver.MINUTES_PER_DAY;
	}

	MS_EMatchEnvironmentSource GetSource()
	{
		return m_eSource;
	}

	MS_EMatchTimeBehavior GetBehavior()
	{
		return m_eBehavior;
	}

	int GetMinuteOfDay()
	{
		return m_iMinuteOfDay;
	}

	int GetHour()
	{
		if (!AppliesTimeOfDay())
			return -1;
		return m_iMinuteOfDay / MS_MatchEnvironmentResolver.MINUTES_PER_HOUR;
	}

	int GetMinute()
	{
		if (!AppliesTimeOfDay())
			return -1;
		return m_iMinuteOfDay % MS_MatchEnvironmentResolver.MINUTES_PER_HOUR;
	}

	// The engine takes the time of day as hours in [0, 24). The widening
	// assignment keeps this a float division rather than a truncating one.
	float GetHours24()
	{
		if (!AppliesTimeOfDay())
			return -1;
		float minuteOfDay = m_iMinuteOfDay;
		return minuteOfDay / MS_MatchEnvironmentResolver.MINUTES_PER_HOUR;
	}

	string Describe()
	{
		if (!AppliesTimeOfDay())
			return "continue";
		return MS_MatchEnvironmentResolver.FormatMinuteOfDay(m_iMinuteOfDay);
	}
}

class MS_ResolvedMatchWeather
{
	protected int m_iWindDirection = -1;
	int GetWindDirection() { return m_iWindDirection; }
	void SetWindDirection(int direction) { m_iWindDirection = direction; }
	protected MS_EMatchEnvironmentSource m_eSource;
	protected MS_EMatchWeatherBehavior m_eBehavior;
	protected string m_sStateId;
	protected ref array<ref MS_MatchWeatherPeriod> m_aPeriods;

	array<ref MS_MatchWeatherPeriod> GetPeriods() { return m_aPeriods; }
	bool RunsTransitions() { return m_aPeriods != null; }
	void CopyPeriods(array<ref MS_MatchWeatherPeriod> periods)
	{
		m_aPeriods = {};
		foreach (MS_MatchWeatherPeriod period : periods)
			m_aPeriods.Insert(period.Copy());
	}

	static MS_ResolvedMatchWeather Create(
		MS_EMatchEnvironmentSource source,
		MS_EMatchWeatherBehavior behavior,
		string stateId)
	{
		MS_ResolvedMatchWeather resolved = new MS_ResolvedMatchWeather();
		resolved.m_eSource = source;
		resolved.m_eBehavior = behavior;
		resolved.m_sStateId = stateId;
		return resolved;
	}

	bool PinsState()
	{
		return (m_eBehavior == MS_EMatchWeatherBehavior.FIXED_STATE
				|| m_eBehavior == MS_EMatchWeatherBehavior.RANDOM_STATE
				|| RunsTransitions())
			&& !m_sStateId.IsEmpty();
	}

	// True when the match wants the engine's own weather progression back.
	bool ReleasesToAutomatic()
	{
		return m_eBehavior == MS_EMatchWeatherBehavior.AUTOMATIC_WEATHER;
	}

	MS_EMatchEnvironmentSource GetSource()
	{
		return m_eSource;
	}

	MS_EMatchWeatherBehavior GetBehavior()
	{
		return m_eBehavior;
	}

	string GetStateId()
	{
		return m_sStateId;
	}

	string Describe()
	{
		if (PinsState())
			return m_sStateId;
		if (ReleasesToAutomatic())
			return "automatic";
		return "continue";
	}
}

class MS_ResolvedMatchEnvironment
{
	protected ref MS_ResolvedMatchTime m_Time;
	protected ref MS_ResolvedMatchWeather m_Weather;
	protected ref MS_MatchSeaSpec m_Sea;

	void SetSea(MS_MatchSeaSpec sea) { m_Sea = sea; }
	MS_MatchSeaSpec GetSea() { return m_Sea; }

	static MS_ResolvedMatchEnvironment Create(
		MS_ResolvedMatchTime time,
		MS_ResolvedMatchWeather weather)
	{
		MS_ResolvedMatchEnvironment resolved = new MS_ResolvedMatchEnvironment();
		resolved.m_Time = time;
		resolved.m_Weather = weather;
		return resolved;
	}

	MS_ResolvedMatchTime GetTime()
	{
		return m_Time;
	}

	MS_ResolvedMatchWeather GetWeather()
	{
		return m_Weather;
	}

	string Describe()
	{
		string timeText = "continue";
		string weatherText = "continue";
		if (m_Time)
			timeText = m_Time.Describe();
		if (m_Weather)
			weatherText = m_Weather.Describe();
		return timeText + "/" + weatherText;
	}
}

// Seam for the nondeterministic inputs in environment resolution. A fixture
// substitutes recorded draws so a random time window or weather set resolves to a
// known value.
class MS_MatchEnvironmentRandomSource
{
	int NextMinuteOffset(int spanMinutes)
	{
		if (spanMinutes <= 1)
			return 0;
		return Math.RandomInt(0, spanMinutes);
	}

	int NextWeightDraw(int totalWeight)
	{
		if (totalWeight <= 1) return 0;
		return Math.RandomInt(0, totalWeight);
	}

	int DrawWeightedIndex(array<int> weights)
	{
		int totalWeight;
		foreach (int weight : weights)
			totalWeight += weight;
		int draw = NextWeightDraw(totalWeight);
		if (draw < 0) return -1;
		foreach (int index, int weight : weights)
		{
			if (draw < weight) return index;
			draw -= weight;
		}
		return -1;
	}
}

class MS_MatchEnvironmentResolver
{
	static const int MINUTES_PER_HOUR = 60;
	static const int MINUTES_PER_DAY = 1440;

	// Each axis resolves on its own ladder: a playlist entry override wins over
	// the world default, and inheriting at both levels leaves that axis exactly
	// as the match found it. An invalid spec fails closed rather than silently
	// continuing.
	static bool Resolve(
		MS_MatchEnvironmentSpec entrySpec,
		MS_MatchEnvironmentSpec worldDefault,
		MS_MatchEnvironmentRandomSource randomSource,
		out MS_ResolvedMatchEnvironment resolved,
		out string rejectionReason)
	{
		resolved = null;
		rejectionReason = "";
		MS_MatchEnvironmentRandomSource random = randomSource;
		if (!random)
			random = new MS_MatchEnvironmentRandomSource();

		MS_MatchTimeSpec entryTime;
		MS_MatchWeatherSpec entryWeather;
		if (entrySpec)
		{
			entryTime = entrySpec.m_Time;
			entryWeather = entrySpec.m_Weather;
		}
		MS_MatchTimeSpec defaultTime;
		MS_MatchWeatherSpec defaultWeather;
		if (worldDefault)
		{
			defaultTime = worldDefault.m_Time;
			defaultWeather = worldDefault.m_Weather;
		}

		MS_ResolvedMatchTime time;
		if (!ResolveTime(entryTime, defaultTime, random, time, rejectionReason))
			return false;

		MS_ResolvedMatchWeather weather;
		if (!ResolveWeather(
			entryWeather,
			defaultWeather,
			weather,
			rejectionReason,
			random))
		{
			return false;
		}

		MS_MatchSeaSpec entrySea;
		MS_MatchSeaSpec defaultSea;
		MS_MatchSeaSpec sea;
		if (entrySpec)
			entrySea = entrySpec.m_Sea;
		if (worldDefault)
			defaultSea = worldDefault.m_Sea;
		if (!MS_MatchSeaSpec.Resolve(entrySea, defaultSea, sea, rejectionReason))
			return false;
		resolved = MS_ResolvedMatchEnvironment.Create(time, weather);
		resolved.SetSea(sea);
		return true;
	}

	static bool ResolveTime(
		MS_MatchTimeSpec entrySpec,
		MS_MatchTimeSpec worldDefault,
		MS_MatchEnvironmentRandomSource randomSource,
		out MS_ResolvedMatchTime resolved,
		out string rejectionReason)
	{
		if (!ResolveTimeOfDay(entrySpec, worldDefault, randomSource, resolved, rejectionReason))
			return false;

		if (!ResolveDate(entrySpec, worldDefault, resolved, rejectionReason)
			|| !ResolveTimeScale(entrySpec, worldDefault, resolved, rejectionReason))
		{
			resolved = null;
			return false;
		}
		return true;
	}

	protected static bool ResolveDate(
		MS_MatchTimeSpec entrySpec,
		MS_MatchTimeSpec worldDefault,
		MS_ResolvedMatchTime resolved,
		out string rejectionReason)
	{
		rejectionReason = "";
		MS_EMatchEnvironmentSource level = MS_EMatchEnvironmentSource.NONE;
		MS_MatchTimeSpec effective;
		if (entrySpec && entrySpec.m_eDateBehavior != MS_EMatchDateBehavior.INHERIT_LOWER_LEVEL)
		{
			effective = entrySpec;
			level = MS_EMatchEnvironmentSource.PLAYLIST_ENTRY;
		}
		else if (worldDefault && worldDefault.m_eDateBehavior != MS_EMatchDateBehavior.INHERIT_LOWER_LEVEL)
		{
			effective = worldDefault;
			level = MS_EMatchEnvironmentSource.WORLD_DEFAULT;
		}
		if (!effective)
			return true;
		if (!IsDateSpecValid(effective.m_eDateBehavior, effective.m_iMonth, effective.m_iDay))
		{
			rejectionReason = "match calendar date is invalid";
			return false;
		}
		if (effective.m_eDateBehavior == MS_EMatchDateBehavior.FIXED_DATE)
			resolved.SetDate(level, effective.m_iMonth, effective.m_iDay);
		else
			resolved.SetDate(level);
		return true;
	}

	protected static bool ResolveTimeScale(
		MS_MatchTimeSpec entrySpec,
		MS_MatchTimeSpec worldDefault,
		MS_ResolvedMatchTime resolved,
		out string rejectionReason)
	{
		rejectionReason = "";
		MS_EMatchEnvironmentSource level = MS_EMatchEnvironmentSource.NONE;
		MS_MatchTimeSpec effective;
		if (entrySpec && entrySpec.m_bOverrideTimeScale)
		{
			effective = entrySpec;
			level = MS_EMatchEnvironmentSource.PLAYLIST_ENTRY;
		}
		else if (worldDefault && worldDefault.m_bOverrideTimeScale)
		{
			effective = worldDefault;
			level = MS_EMatchEnvironmentSource.WORLD_DEFAULT;
		}
		if (!effective)
			return true;
		if (!IsTimeScaleValid(effective.m_fTimeScale))
		{
			rejectionReason = "match time scale must be between 0 and 12";
			return false;
		}
		resolved.SetTimeScale(level, effective.m_fTimeScale);
		return true;
	}

	protected static bool ResolveTimeOfDay(
		MS_MatchTimeSpec entrySpec,
		MS_MatchTimeSpec worldDefault,
		MS_MatchEnvironmentRandomSource randomSource,
		out MS_ResolvedMatchTime resolved,
		out string rejectionReason)
	{
		resolved = null;
		rejectionReason = "";
		MS_EMatchEnvironmentSource level = MS_EMatchEnvironmentSource.NONE;
		MS_MatchTimeSpec effective;
		if (entrySpec && !entrySpec.IsInherit())
		{
			effective = entrySpec;
			level = MS_EMatchEnvironmentSource.PLAYLIST_ENTRY;
		}
		else if (worldDefault && !worldDefault.IsInherit())
		{
			effective = worldDefault;
			level = MS_EMatchEnvironmentSource.WORLD_DEFAULT;
		}

		if (!effective)
		{
			resolved = MS_ResolvedMatchTime.CreateContinue(
				MS_EMatchEnvironmentSource.NONE
			);
			return true;
		}
		if (!effective.IsValid(rejectionReason))
			return false;

		if (effective.m_eBehavior
			== MS_EMatchTimeBehavior.CONTINUE_CURRENT_TIME)
		{
			resolved = MS_ResolvedMatchTime.CreateContinue(level);
			return true;
		}

		if (effective.m_eBehavior == MS_EMatchTimeBehavior.FIXED_TIME)
		{
			resolved = MS_ResolvedMatchTime.CreateAt(
				level,
				MS_EMatchTimeBehavior.FIXED_TIME,
				effective.GetFixedMinuteOfDay()
			);
			return true;
		}

		MS_MatchEnvironmentRandomSource random = randomSource;
		if (!random)
			random = new MS_MatchEnvironmentRandomSource();
		int span = effective.GetRandomSpanMinutes();
		int offset = 0;
		if (span > 1)
		{
			offset = random.NextMinuteOffset(span);
			if (offset < 0)
				offset = -offset;
			offset = offset % span;
		}
		int minuteOfDay =
			(effective.GetRandomEarliestMinuteOfDay() + offset)
				% MINUTES_PER_DAY;
		resolved = MS_ResolvedMatchTime.CreateAt(
			level,
			MS_EMatchTimeBehavior.RANDOM_TIME,
			minuteOfDay
		);
		return true;
	}

	static bool ResolveWeather(
		MS_MatchWeatherSpec entrySpec,
		MS_MatchWeatherSpec worldDefault,
		out MS_ResolvedMatchWeather resolved,
		out string rejectionReason,
		MS_MatchEnvironmentRandomSource randomSource = null)
	{
		resolved = null;
		rejectionReason = "";
		MS_EMatchEnvironmentSource level = MS_EMatchEnvironmentSource.NONE;
		MS_MatchWeatherSpec effective;
		if (entrySpec && !entrySpec.IsInherit())
		{
			effective = entrySpec;
			level = MS_EMatchEnvironmentSource.PLAYLIST_ENTRY;
		}
		else if (worldDefault && !worldDefault.IsInherit())
		{
			effective = worldDefault;
			level = MS_EMatchEnvironmentSource.WORLD_DEFAULT;
		}

		int windDirection = -1;
		if (effective) windDirection = effective.m_iWindDirection;
		if (entrySpec && entrySpec.m_iWindDirection != -1)
		{
			if (entrySpec.m_iWindDirection < 0 || entrySpec.m_iWindDirection > 359)
			{
				rejectionReason = "wind direction must be -1 or 0 to 359 degrees";
				return false;
			}
			windDirection = entrySpec.m_iWindDirection;
		}

		if (!effective)
		{
			resolved = MS_ResolvedMatchWeather.Create(
				MS_EMatchEnvironmentSource.NONE,
				MS_EMatchWeatherBehavior.CONTINUE_CURRENT_WEATHER,
				""
			);
			resolved.SetWindDirection(windDirection);
			return true;
		}
		if (!effective.IsValid(rejectionReason))
			return false;

		if (effective.m_eBehavior
			== MS_EMatchWeatherBehavior.CONTINUE_CURRENT_WEATHER
			|| effective.m_eBehavior
				== MS_EMatchWeatherBehavior.AUTOMATIC_WEATHER)
		{
			resolved = MS_ResolvedMatchWeather.Create(
				level,
				effective.m_eBehavior,
				""
			);
			resolved.SetWindDirection(windDirection);
			return true;
		}

		if (effective.m_eBehavior == MS_EMatchWeatherBehavior.FIXED_STATE)
		{
			resolved = MS_ResolvedMatchWeather.Create(
				level,
				effective.m_eBehavior,
				effective.GetStateId()
			);
			resolved.SetWindDirection(windDirection);
			return true;
		}

		MS_MatchEnvironmentRandomSource random = randomSource;
		if (!random) random = new MS_MatchEnvironmentRandomSource();
		array<int> weights = {};
		int index;
		if (effective.UsesTransitions())
		{
			if (effective.m_aWeatherTransitions.Count() > 1)
			{
				foreach (MS_MatchWeatherTransition schedule : effective.m_aWeatherTransitions)
					weights.Insert(schedule.m_iWeight);
				index = random.DrawWeightedIndex(weights);
			}
			if (index < 0)
			{
				rejectionReason = "random weather draw is outside the transition schedules";
				return false;
			}
			MS_MatchWeatherTransition transition = effective.m_aWeatherTransitions[index];
			resolved = MS_ResolvedMatchWeather.Create(level, effective.m_eBehavior,
				MS_MatchWeatherPresets.StateId(transition.m_rStartingWeatherConfig));
			resolved.CopyPeriods(transition.m_aPeriods);
			resolved.SetWindDirection(windDirection);
			return true;
		}

		foreach (MS_MatchWeatherCandidate candidate : effective.m_aCandidates)
			weights.Insert(candidate.m_iWeight);
		index = random.DrawWeightedIndex(weights);
		if (index < 0)
		{
			rejectionReason = "random weather draw is outside the candidate weights";
			return false;
		}
		resolved = MS_ResolvedMatchWeather.Create(level, MS_EMatchWeatherBehavior.RANDOM_STATE,
			MS_MatchWeatherPresets.StateId(effective.m_aCandidates[index].m_rConfig));
		resolved.SetWindDirection(windDirection);
		return true;
	}

	static bool IsClockTimeValid(int hour, int minute)
	{
		return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
	}

	// Reads an authored "HH:MM" clock time.
	static bool TryParseClockTime(string text, out int hour, out int minute)
	{
		int colon = text.IndexOf(":");
		int hourDigits;
		int minuteDigits;
		hour = text.ToInt(-1, 0, hourDigits);
		minute = text.ToInt(-1, colon + 1, minuteDigits);
		return colon > 0 && hourDigits == colon && minuteDigits == 2
			&& text.Length() == colon + 3 && IsClockTimeValid(hour, minute);
	}

	static bool IsTimeScaleValid(float timeScale)
	{
		return timeScale >= 0 && timeScale <= 12;
	}

	static bool IsDateSpecValid(MS_EMatchDateBehavior behavior, int month, int day)
	{
		if (behavior < MS_EMatchDateBehavior.INHERIT_LOWER_LEVEL
			|| behavior > MS_EMatchDateBehavior.FIXED_DATE)
			return false;
		if (behavior != MS_EMatchDateBehavior.FIXED_DATE)
			return true;
		if (month < 1 || month > 12 || day < 1)
			return false;
		int maximumDay = 31;
		if (month == 4 || month == 6 || month == 9 || month == 11)
			maximumDay = 30;
		// The current world year is checked by the engine before applying;
		// a year-free authoring contract allows February 29 for leap years.
		else if (month == 2)
			maximumDay = 29;
		return day <= maximumDay;
	}

	static string FormatMonthDay(int month, int day)
	{
		return FormatClockField(month) + "-" + FormatClockField(day);
	}

	static int ToMinuteOfDay(int hour, int minute)
	{
		return hour * MINUTES_PER_HOUR + minute;
	}

	static string FormatMinuteOfDay(int minuteOfDay)
	{
		if (minuteOfDay < 0 || minuteOfDay >= MINUTES_PER_DAY)
			return "continue";
		return FormatClockField(minuteOfDay / MINUTES_PER_HOUR)
			+ ":"
			+ FormatClockField(minuteOfDay % MINUTES_PER_HOUR);
	}

	protected static string FormatClockField(int value)
	{
		if (value < 10)
			return "0" + value.ToString();
		return value.ToString();
	}
}
