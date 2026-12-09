// Shared 360-sample HSV rainbow used by both the static-smoke fixture and the
// particle-free palette-editor acceptance view. Keeping this conversion in one
// place prevents the visual proxy from drifting away from the smoke test.
class TW_RainbowColor
{
	static const int SAMPLE_COUNT = 360;
	protected static const float DEGREES_PER_SECTOR = 60.0;

	static void GetRgb255(int sampleIndex, float saturation, float value,
		out int red, out int green, out int blue)
	{
		int wrapped = sampleIndex % SAMPLE_COUNT;
		if (wrapped < 0)
			wrapped += SAMPLE_COUNT;
		GetRgb255ForHue(wrapped, saturation, value, red, green, blue);
	}

	// Continuous hue entry point shared by palette generation. Integer hue
	// degrees produce exactly the same RGB values as GetRgb255, while arbitrary
	// degrees let a palette distribute any validated hue count over the circle.
	static void GetRgb255ForHue(float hueDegrees, float saturation, float value,
		out int red, out int green, out int blue)
	{
		float wrapped = hueDegrees - Math.Floor(hueDegrees / SAMPLE_COUNT)
			* SAMPLE_COUNT;
		if (wrapped < 0)
			wrapped += SAMPLE_COUNT;

		int sector = Math.Floor(wrapped / DEGREES_PER_SECTOR);
		float sectorOffset = wrapped - sector * DEGREES_PER_SECTOR;
		int blend = Math.Round(sectorOffset * 255.0 / DEGREES_PER_SECTOR);
		int inverse = 255 - blend;

		switch (sector)
		{
		case 0:
			red = 255;
			green = blend;
			blue = 0;
			break;
		case 1:
			red = inverse;
			green = 255;
			blue = 0;
			break;
		case 2:
			red = 0;
			green = 255;
			blue = blend;
			break;
		case 3:
			red = 0;
			green = inverse;
			blue = 255;
			break;
		case 4:
			red = blend;
			green = 0;
			blue = 255;
			break;
		default:
			red = 255;
			green = 0;
			blue = inverse;
			break;
		}

		float safeSaturation = Math.Clamp(saturation, 0, 1);
		red = Math.Round(255 + (red - 255) * safeSaturation);
		green = Math.Round(255 + (green - 255) * safeSaturation);
		blue = Math.Round(255 + (blue - 255) * safeSaturation);

		float safeValue = Math.Clamp(value, 0, 1);
		red = Math.Round(red * safeValue);
		green = Math.Round(green * safeValue);
		blue = Math.Round(blue * safeValue);
	}
}
