// Rules reference native WeatherVariant resources; the world's native state
// machine must contain those variants before it loads on authority and clients.
class MS_MatchWeatherPresets
{
	static const ResourceName CLEAR = "{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf";
	static const ResourceName CLOUDY = "{B4F45051A2424601}Configs/Weather/MS_VanillaCloudy.conf";
	static const ResourceName OVERCAST = "{216F4BEB17304212}Configs/Weather/MS_VanillaOvercast.conf";
	static const ResourceName RAIN = "{FD587AF8D15B4636}Configs/Weather/MS_VanillaRainy.conf";

	static string StateId(ResourceName config)
	{
		if (config.Length() < 18 || config.Substring(0, 1) != "{" || config.Substring(17, 1) != "}")
			return "";
		return "MS_" + config.Substring(1, 16);
	}

	static array<ResourceName> AllowedTargets(ResourceName preset, array<ResourceName> allowed)
	{
		array<ResourceName> targets = {};
		foreach (ResourceName target : allowed)
			if ((allowed.Count() == 1 || target != preset) && !targets.Contains(target)) targets.Insert(target);
		return targets;
	}

	static bool ValidateRotation(array<ResourceName> allowed, out string reason)
	{
		if (!allowed || allowed.IsEmpty()) { reason = "Choose Allowed Automatic Presets."; return false; }
		foreach (ResourceName preset : allowed)
			if (!Validate(preset, reason)) return false;
		reason = "";
		return true;
	}

	static bool Validate(ResourceName config, out string reason)
	{
		reason = "";
		Resource resource = Resource.Load(config);
		BaseContainer container;
		if (resource && resource.IsValid())
			container = resource.GetResource().ToBaseContainer();
		string variant;
		if (!container || !container.GetClassName().ToType().IsInherited(WeatherVariant)
			|| !container.Get("VariantName", variant) || variant.IsEmpty() || StateId(config).IsEmpty())
		{
			reason = "weather config must be a registered WeatherVariant with a VariantName: " + config;
			return false;
		}
		if (container.GetVarIndex("m_fAutomaticHoldMinimumHours") >= 0)
		{
			float holdMinimum, holdMaximum;
			container.Get("m_fAutomaticHoldMinimumHours", holdMinimum);
			container.Get("m_fAutomaticHoldMaximumHours", holdMaximum);
			if (!(holdMinimum > 0 && holdMaximum >= holdMinimum))
			{ reason = "invalid automatic hold duration on " + config; return false; }
		}
		if (container.GetVarIndex("m_fAutomaticSelectionWeight") >= 0)
		{
			float selectionWeight;
			container.Get("m_fAutomaticSelectionWeight", selectionWeight);
			if (!(selectionWeight > 0 && selectionWeight <= 100))
			{ reason = "automatic selection weight must be greater than 0 and at most 100 on " + config; return false; }
		}
		BaseContainerList exits;
		if (container.GetVarIndex("m_aAutomaticTransitions") >= 0) exits = container.GetObjectArray("m_aAutomaticTransitions");
		if (exits)
		{
			for (int i; i < exits.Count(); i++)
			{
				BaseContainer rule = exits.Get(i);
				ResourceName destination;
				float weight, minimum, maximum;
				rule.Get("m_rConfig", destination);
				rule.Get("m_fWeight", weight);
				rule.Get("m_fMinimumHours", minimum);
				rule.Get("m_fMaximumHours", maximum);
				if (StateId(destination).IsEmpty() || !(weight > 0 && weight <= 100)
					|| !(minimum >= 0.167 && maximum >= minimum && maximum <= 24))
				{ reason = "invalid automatic weather exit on " + config; return false; }
			}
		}
		if (container.GetClassName().ToType().IsInherited(MS_SnowWeatherVariant))
		{
			float density, speed;
			container.Get("m_fSnowDensity", density);
			container.Get("m_fSnowSpeed", speed);
			if (density < 0 || density > 1 || speed < 0.1 || speed > 10)
			{
				reason = "snow density must be 0..1 and speed 0.1..10: " + config;
				return false;
			}
		}
		return true;
	}
}
