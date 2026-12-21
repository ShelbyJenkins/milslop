enum MS_EMatchSeaBehavior
{
	INHERIT = 0,
	WEATHER_DRIVEN = 1,
	STATIC = 2,
	TRANSITIONS = 3,
	// The world's sea states are off: every match holds its state.
	SEA_STATES_OFF = 4
}

enum MS_EGlobalSeaBehavior
{
	WEATHER_DRIVEN = 1,
	STATIC = 2
}

[BaseContainerProps()]
class MS_GlobalSeaSpec
{
	[Attribute("0", UIWidgets.CheckBox, "Off holds Initial State from host start through every match, in that state's own wave direction. Global Behavior and matchup seas stay authored but unused.")]
	bool m_bSeaStates;

	[Attribute("1", UIWidgets.ComboBox, "Global sea mode. Follow weather wind, or hold an authored sea state. Ocean direction always follows weather wind.", enums: {
		ParamEnum("Weather / wind driven", "1"),
		ParamEnum("Authored static condition", "2")
	})]
	MS_EGlobalSeaBehavior m_eGlobalBehavior;

	[Attribute("1", UIWidgets.EditBox, "Sea state held by Authored static condition and while Sea States is off, from glassy 0 to very high 8.", "0 8 1")]
	int m_iInitialState;

	bool Compile(bool seaStates, out MS_MatchSeaSpec resolved, out string reason)
	{
		resolved = new MS_MatchSeaSpec();
		resolved.m_fOceanWindDirection = -1;
		resolved.m_iInitialState = m_iInitialState;
		if (!seaStates)
			resolved.m_eBehavior = MS_EMatchSeaBehavior.SEA_STATES_OFF;
		else if (m_eGlobalBehavior == MS_EGlobalSeaBehavior.WEATHER_DRIVEN)
			resolved.m_eBehavior = MS_EMatchSeaBehavior.WEATHER_DRIVEN;
		else if (m_eGlobalBehavior == MS_EGlobalSeaBehavior.STATIC)
			resolved.m_eBehavior = MS_EMatchSeaBehavior.STATIC;
		else
		{
			reason = "global sea behavior is invalid";
			return false;
		}
		return resolved.IsValid(reason);
	}
}

[BaseContainerProps()]
class MS_MatchSeaPeriod : JsonApiStruct
{
	[Attribute("0", UIWidgets.EditBox, "Seconds after live match start. The first period must start at zero; later periods must start at the previous end.", "0 7200 1")]
	int m_iStartSeconds;

	[Attribute("0", UIWidgets.EditBox, "Exclusive end in elapsed live-match seconds. Only the final period uses zero, meaning match end.", "0 7200 1")]
	int m_iEndSeconds;

	[Attribute("1", UIWidgets.EditBox, "Nobody's Sea target state, from glassy 0 to very high 8.", "0 8 1")]
	int m_iSeaState;

	[Attribute("30", UIWidgets.EditBox, "Seconds to reach the target from the previous condition, then hold it. Zero changes immediately. Must fit entirely within this period.", "0 7200 1")]
	int m_iTransitionSeconds;

	void MS_MatchSeaPeriod()
	{
		RegV("m_iStartSeconds");
		RegV("m_iEndSeconds");
		RegV("m_iSeaState");
		RegV("m_iTransitionSeconds");
	}
}

[BaseContainerProps()]
class MS_MatchSeaSpec : JsonApiStruct
{
	[Attribute("0", UIWidgets.ComboBox, "Inherit takes the global sea mode and state. Static holds one state; Transitions runs periods from live match start, excluding warm-up.", enums: {
		ParamEnum("Inherit", "0"),
		ParamEnum("Authored static condition", "2"),
		ParamEnum("Authored transitions", "3")
	})]
	MS_EMatchSeaBehavior m_eBehavior;

	[Attribute("1", UIWidgets.EditBox, "State held for Static, or the initial condition held through warm-up before Transitions starts.", "0 8 1")]
	int m_iInitialState;

	[Attribute("-1", UIWidgets.EditBox, "Ocean material wind angle for Static and Transitions: -1 takes the round's weather wind direction; 0 to 359 holds an authored angle through warm-up and the match. Zero is a valid angle. Uses the Nobody's Sea preview angle convention.", "-1 359 1")]
	float m_fOceanWindDirection;

	[Attribute("", UIWidgets.Object, "Ordered, contiguous periods covering the live match. Final End seconds must be zero (match end). Invalid rules prevent host startup.")]
	ref array<ref MS_MatchSeaPeriod> m_aPeriods;

	void MS_MatchSeaSpec()
	{
		RegV("m_eBehavior");
		RegV("m_iInitialState");
		RegV("m_fOceanWindDirection");
		RegV("m_aPeriods");
	}

	bool IsValid(out string reason, int matchSeconds = -1)
	{
		reason = "";
		if (m_eBehavior < MS_EMatchSeaBehavior.INHERIT || m_eBehavior > MS_EMatchSeaBehavior.SEA_STATES_OFF)
		{
			reason = "sea behavior is invalid";
			return false;
		}
		if (m_eBehavior == MS_EMatchSeaBehavior.INHERIT || m_eBehavior == MS_EMatchSeaBehavior.WEATHER_DRIVEN)
			return true;
		if (m_fOceanWindDirection != -1 && !(m_fOceanWindDirection >= 0 && m_fOceanWindDirection <= 359))
		{
			reason = "sea wind direction must be -1 to follow weather or an ocean angle from 0 to 359 degrees";
			return false;
		}
		if (m_iInitialState < 0 || m_iInitialState > 8)
		{
			reason = "initial sea state must be between 0 and 8";
			return false;
		}
		if (m_eBehavior == MS_EMatchSeaBehavior.STATIC || m_eBehavior == MS_EMatchSeaBehavior.SEA_STATES_OFF)
			return true;
		if (!m_aPeriods || m_aPeriods.IsEmpty())
		{
			reason = "sea transitions require at least one period";
			return false;
		}
		int expectedStart;
		foreach (int index, MS_MatchSeaPeriod period : m_aPeriods)
		{
			reason = string.Format("sea period %1: ", index + 1);
			if (!period)
			{
				reason += "missing rule";
				return false;
			}
			if (period.m_iStartSeconds != expectedStart || period.m_iStartSeconds < 0 || period.m_iStartSeconds > 7200)
			{
				reason += "periods must start at zero and meet without gaps or overlaps";
				return false;
			}
			if (period.m_iSeaState < 0 || period.m_iSeaState > 8 || period.m_iTransitionSeconds < 0 || period.m_iTransitionSeconds > 7200)
			{
				reason += "state must be 0 to 8 and transition seconds 0 to 7200";
				return false;
			}
			int end = period.m_iEndSeconds;
			if (index == m_aPeriods.Count() - 1)
			{
				if (end != 0)
				{
					reason += "final end must be zero (match end)";
					return false;
				}
				end = matchSeconds;
			}
			else if (end <= period.m_iStartSeconds || end > 7200)
			{
				reason += "end must follow start and be at most 7200 seconds";
				return false;
			}
			if ((end >= 0 && (end <= period.m_iStartSeconds || period.m_iTransitionSeconds > end - period.m_iStartSeconds))
				|| (matchSeconds >= 0 && (period.m_iStartSeconds >= matchSeconds || end > matchSeconds)))
			{
				reason += "period and transition must fit within the live match";
				return false;
			}
			expectedStart = end;
		}
		reason = "";
		return true;
	}

	// Freeze the selected rules on the match context, just like resolved weather.
	MS_MatchSeaSpec Copy()
	{
		MS_MatchSeaSpec copy = new MS_MatchSeaSpec();
		copy.m_eBehavior = m_eBehavior;
		copy.m_iInitialState = m_iInitialState;
		copy.m_fOceanWindDirection = m_fOceanWindDirection;
		copy.m_aPeriods = {};
		if (m_eBehavior == MS_EMatchSeaBehavior.TRANSITIONS && m_aPeriods)
		{
			foreach (MS_MatchSeaPeriod period : m_aPeriods)
			{
				MS_MatchSeaPeriod cloned = new MS_MatchSeaPeriod();
				cloned.m_iStartSeconds = period.m_iStartSeconds;
				cloned.m_iEndSeconds = period.m_iEndSeconds;
				cloned.m_iSeaState = period.m_iSeaState;
				cloned.m_iTransitionSeconds = period.m_iTransitionSeconds;
				copy.m_aPeriods.Insert(cloned);
			}
		}
		return copy;
	}

	static bool Resolve(MS_MatchSeaSpec entry, MS_MatchSeaSpec worldDefault, out MS_MatchSeaSpec resolved, out string reason)
	{
		resolved = null;
		if (entry && !entry.IsValid(reason))
			return false;
		if (worldDefault && !worldDefault.IsValid(reason))
			return false;
		MS_MatchSeaSpec selected = entry;
		if (!selected || selected.m_eBehavior == MS_EMatchSeaBehavior.INHERIT
			|| (worldDefault && worldDefault.m_eBehavior == MS_EMatchSeaBehavior.SEA_STATES_OFF))
			selected = worldDefault;
		if (selected && selected.m_eBehavior != MS_EMatchSeaBehavior.INHERIT)
			resolved = selected.Copy();
		else
		{
			resolved = new MS_MatchSeaSpec();
			resolved.m_eBehavior = MS_EMatchSeaBehavior.STATIC;
			resolved.m_iInitialState = 1;
		}
		reason = "";
		return true;
	}
}
