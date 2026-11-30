// State-level exits are separate from the native variant's internal transitions.
[BaseContainerProps()]
class MS_WeatherStateExit
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Next weather config in automatic weather. Refresh Weather Catalog after editing exits.", "conf")]
	ResourceName m_rConfig;
	[Attribute("1", UIWidgets.EditBox, "Relative probability of this exit.", "0.01 100 0.01")]
	float m_fWeight;
	[Attribute("2", UIWidgets.EditBox, "Minimum blend duration in game hours.", "0.167 24 0.1")]
	float m_fMinimumHours;
	[Attribute("4", UIWidgets.EditBox, "Maximum blend duration in game hours.", "0.167 24 0.1")]
	float m_fMaximumHours;
}

[BaseContainerProps()]
class MS_WeatherVariant : WeatherVariant
{
	[Attribute("", UIWidgets.EditBox, "Preset name shown in Game Master and weather forecasts. Refresh Weather Catalog after editing.")]
	LocalizedString m_sDisplayName;
	[Attribute("{E72405E0209CB3CC}UI/Textures/Editor/Attributes/Weather/Attribute_Weather_Overcast.edds", UIWidgets.ResourceNamePicker, "Preset icon shown in Game Master and weather forecasts. Refresh Weather Catalog after editing.", "edds")]
	ResourceName m_rIcon;
	[Attribute("", UIWidgets.Object, "Optional automatic transition weights and blend durations. Every other allowed preset is reachable; destinations without an override use weight 1 and a 2-4 game-hour blend. Fixed weather and match timelines ignore these.")]
	ref array<ref MS_WeatherStateExit> m_aAutomaticTransitions;
	[Attribute("1", UIWidgets.EditBox, "Relative chance of entering this preset in automatic weather. Multiplied by the source route weight. Refresh Weather Catalog after editing.", "0.01 100 0.01")]
	float m_fAutomaticSelectionWeight;
	[Attribute("6", UIWidgets.EditBox, "Minimum automatic hold in game hours. Refresh Weather Catalog after editing.", "0.001 inf 0.1")]
	float m_fAutomaticHoldMinimumHours;
	[Attribute("10", UIWidgets.EditBox, "Maximum automatic hold in game hours. Must be at least the minimum.", "0.001 inf 0.1")]
	float m_fAutomaticHoldMaximumHours;
}
