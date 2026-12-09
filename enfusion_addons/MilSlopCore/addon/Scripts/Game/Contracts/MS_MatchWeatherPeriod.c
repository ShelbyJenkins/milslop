[BaseContainerProps()]
class MS_MatchWeatherTransition : JsonApiStruct
{
	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Weather from warm-up until the first period starts.", "conf class=WeatherVariant")]
	ResourceName m_rStartingWeatherConfig;

	[Attribute("1", UIWidgets.EditBox, "Relative chance of drawing this schedule for Random transitions.", "1 1000 1")]
	int m_iWeight;

	[Attribute("", UIWidgets.Object, "Weather changes in order of Start Seconds from the start of live play.")]
	ref array<ref MS_MatchWeatherPeriod> m_aPeriods;

	void MS_MatchWeatherTransition()
	{
		RegV("m_rStartingWeatherConfig");
		RegV("m_iWeight");
		RegV("m_aPeriods");
	}

	bool IsValid(int matchSeconds, out string reason)
	{
		if (MS_MatchWeatherPresets.StateId(m_rStartingWeatherConfig).IsEmpty())
		{
			reason = "starting weather config is required";
			return false;
		}
		return MS_MatchWeatherPeriod.Validate(m_aPeriods, matchSeconds, reason);
	}
}

[BaseContainerProps()]
class MS_MatchWeatherPeriod : JsonApiStruct
{
	[Attribute("0", UIWidgets.EditBox, "Seconds after live match start. The initial weather holds until the first period starts. List later starts in increasing order.", "0 7200 1")]
	int m_iStartSeconds;
	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Native WeatherVariant config to reach and hold. After selecting a custom file, use Plugins > Mil Slop Weather > Refresh Weather Catalog, wait for completion and save the world.", "conf")]
	ResourceName m_rConfig;
	[Attribute("0", UIWidgets.EditBox, "Real seconds to reach the target. Zero changes immediately. A blend must finish by the next start or match end and last at least ceil(0.167 * Day Duration / 24) seconds (51 at 12x clock speed, 602 at 1x). Frozen clocks keep the manager's Day Duration.", "0 7200 1")]
	int m_iTransitionSeconds;

	void MS_MatchWeatherPeriod()
	{
		RegV("m_iStartSeconds");
		RegV("m_rConfig");
		RegV("m_iTransitionSeconds");
	}

	MS_MatchWeatherPeriod Copy()
	{
		MS_MatchWeatherPeriod copy = new MS_MatchWeatherPeriod();
		copy.m_iStartSeconds = m_iStartSeconds;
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
		int end = matchSeconds;
		string boundary = "match end";
		for (int index = periods.Count() - 1; index >= 0; index--)
		{
			reason = string.Format("weather period %1: ", index + 1);
			MS_MatchWeatherPeriod period = periods[index];
			if (!period)
			{
				reason += "missing rule";
				return false;
			}
			if (period.m_iStartSeconds < 0 || period.m_iStartSeconds > 7200)
			{
				reason += "start must be between 0 and 7200 seconds";
				return false;
			}
			if (end >= 0 && period.m_iStartSeconds >= end)
			{
				reason += string.Format("start must be before %1 at %2 seconds", boundary, end);
				return false;
			}
			if (period.m_rConfig.IsEmpty() || period.m_iTransitionSeconds < 0 || period.m_iTransitionSeconds > 7200)
			{
				reason += "config is required and transition seconds must be 0 to 7200";
				return false;
			}
			int finish = period.m_iStartSeconds + period.m_iTransitionSeconds;
			if (end >= 0 && finish > end)
			{
				reason += string.Format("transition finishes at %1 seconds, past %2 at %3 seconds", finish, boundary, end);
				return false;
			}
			end = period.m_iStartSeconds;
			boundary = "the next period's start";
		}
		reason = "";
		return true;
	}
}
