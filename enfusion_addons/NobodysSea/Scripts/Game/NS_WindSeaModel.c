//! Weather wind to a fractional WMO sea state: 0 when calm, 3 at the preset maximum wind, 8 at the storm wind, linear between.
class NS_WindSeaModel
{
	static const float PRESET_STATE = 3;
	static const float STORM_STATE = 8;

	static float SeaStateForWeatherWind(float windMetresPerSecond, float presetMaximumWind, float stormWind)
	{
		float wind = Math.Max(0, windMetresPerSecond);
		if (presetMaximumWind <= 0 || stormWind <= presetMaximumWind)
			return 0;
		if (wind <= presetMaximumWind)
			return Interpolate(wind, 0, 0, presetMaximumWind, PRESET_STATE);
		if (wind >= stormWind)
			return STORM_STATE;
		return Interpolate(wind, presetMaximumWind, PRESET_STATE, stormWind, STORM_STATE);
	}

	//! A fractional state reports the nearest code; a midpoint belongs to the upper code.
	static int CodeForSeaState(float seaState)
	{
		return Math.ClampInt(Math.Round(seaState), 0, 9);
	}

	protected static float Interpolate(float input, float inputA, float outputA, float inputB, float outputB)
	{
		float phase = (input - inputA) / (inputB - inputA);
		return Math.Lerp(outputA, outputB, phase);
	}
}
