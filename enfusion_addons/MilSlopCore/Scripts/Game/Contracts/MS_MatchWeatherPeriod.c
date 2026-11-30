[BaseContainerProps()]
class MS_MatchWeatherPeriod : JsonApiStruct
{
	[Attribute("0", UIWidgets.EditBox, "Seconds after live match start; first starts at zero, later starts meet the previous end.", "0 7200 1")]
	int m_iStartSeconds;
	[Attribute("0", UIWidgets.EditBox, "Exclusive end in live-match seconds. Final period uses zero for match end.", "0 7200 1")]
	int m_iEndSeconds;
	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Native WeatherVariant config to reach and hold. After selecting a custom file, use Plugins > Mil Slop Weather > Refresh Weather Catalog, wait for completion and save the world.", "conf")]
	ResourceName m_rConfig;
	[Attribute("0", UIWidgets.EditBox, "Real seconds to reach the target, then hold it. Defaults to an immediate change, valid at any clock speed. Positive durations must fit the period and the native minimum: ceil(0.167 * Day Duration / 24), e.g. 51 seconds at 12x clock speed or 602 at 1x. Frozen clocks keep the manager's Day Duration.", "0 7200 1")]
	int m_iTransitionSeconds;

	void MS_MatchWeatherPeriod()
	{
		RegV("m_iStartSeconds");
		RegV("m_iEndSeconds");
		RegV("m_rConfig");
		RegV("m_iTransitionSeconds");
	}

	MS_MatchWeatherPeriod Copy()
	{
		MS_MatchWeatherPeriod copy = new MS_MatchWeatherPeriod();
		copy.m_iStartSeconds = m_iStartSeconds;
		copy.m_iEndSeconds = m_iEndSeconds;
		copy.m_rConfig = m_rConfig;
		copy.m_iTransitionSeconds = m_iTransitionSeconds;
		return copy;
	}

	static bool Validate(array<ref MS_MatchWeatherPeriod> periods, int matchSeconds, out string reason)
	{
		if (!periods || periods.IsEmpty())
		{
			reason = "weather transitions require at least one period";
			return false;
		}
		int expectedStart;
		foreach (int index, MS_MatchWeatherPeriod period : periods)
		{
			reason = string.Format("weather period %1: ", index + 1);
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
			if (period.m_rConfig.IsEmpty() || period.m_iTransitionSeconds < 0 || period.m_iTransitionSeconds > 7200)
			{
				reason += "config is required and transition seconds must be 0 to 7200";
				return false;
			}
			int end = period.m_iEndSeconds;
			if (index == periods.Count() - 1)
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
			if ((end >= 0 && end <= period.m_iStartSeconds)
				|| (matchSeconds >= 0 && (period.m_iStartSeconds >= matchSeconds || end > matchSeconds)))
			{
				reason += "period must fit within the live match";
				return false;
			}
			if (end >= 0 && period.m_iTransitionSeconds > end - period.m_iStartSeconds)
			{
				reason += string.Format("transition ends at %1 seconds, beyond the period end at %2; transitions must not overlap the next period or exceed match end", period.m_iStartSeconds + period.m_iTransitionSeconds, end);
				return false;
			}
			expectedStart = end;
		}
		reason = "";
		return true;
	}
}
