// Native clouds, fog and wind plus Mil Slop's native snow-renderer intensity.
[BaseContainerProps()]
class MS_SnowWeatherVariant : MS_WeatherVariant
{
	[Attribute("0", UIWidgets.EditBox, "Native snowfall density. Zero disables snow; rain remains independently configured.", "0 1 0.01")]
	float m_fSnowDensity;
	[Attribute("1", UIWidgets.EditBox, "Snowfall speed in the native renderer.", "0.1 10 0.1")]
	float m_fSnowSpeed;
}
