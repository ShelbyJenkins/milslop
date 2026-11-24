// Quantized HSV helpers for the player-facing smoke grenade.
//
// Hue has 180 two-degree positions. Saturation and value retain eleven
// positions from zero through ten. RGB30 is the smallest integer-channel grid
// that can encode every full-saturation hue without collapsing adjacent picker
// positions, so preview, replication, and the public RGB API stay identical.

class TW_SmokeColorMath
{
	static const int HUE_STEP_COUNT = 180;
	static const int HUE_SECTOR_STEP_COUNT = 30;
	static const int SATURATION_UNIT_COUNT = 10;
	static const int VALUE_UNIT_COUNT = 10;
	static const int RGB_UNIT_COUNT = 30;
	static const float HUE_STEP_DEGREES = 2.0;

	static int NormalizeHueStep(int hueStep)
	{
		int normalized = hueStep % HUE_STEP_COUNT;
		if (normalized < 0)
			normalized += HUE_STEP_COUNT;
		return normalized;
	}

	static float GetHueDegrees(int hueStep)
	{
		return NormalizeHueStep(hueStep) * HUE_STEP_DEGREES;
	}

	static int GetHueStep(float hueDegrees)
	{
		return NormalizeHueStep(
			(int)Math.Round(hueDegrees / HUE_STEP_DEGREES)
		);
	}

	static int ClampSaturationStep(int saturationStep)
	{
		return Math.Clamp(
			saturationStep,
			0,
			SATURATION_UNIT_COUNT
		);
	}

	static int ClampValueStep(int valueStep)
	{
		return Math.Clamp(valueStep, 0, VALUE_UNIT_COUNT);
	}

	static bool IsQuantizedRGBValid(int red, int green, int blue)
	{
		return red >= 0 && red <= RGB_UNIT_COUNT
			&& green >= 0 && green <= RGB_UNIT_COUNT
			&& blue >= 0 && blue <= RGB_UNIT_COUNT;
	}

	// Integer HSV conversion. Hue sectors are thirty steps wide. Rounding occurs
	// only while resolving the intermediate X channel, so the visible preview
	// and committed TastyWax request always agree.
	static void ResolveQuantizedRGB(
		int hueStep,
		int saturationStep,
		int valueStep,
		out int red,
		out int green,
		out int blue,
		int minimumQuantizedValue = 0)
	{
		int normalizedHue = NormalizeHueStep(hueStep);
		int saturation = ClampSaturationStep(saturationStep);
		int value = ClampValueStep(valueStep);
		int quantizedValue = (value * RGB_UNIT_COUNT + VALUE_UNIT_COUNT / 2)
			/ VALUE_UNIT_COUNT;
		quantizedValue = Math.Max(quantizedValue, minimumQuantizedValue);
		int chroma = (quantizedValue * saturation + SATURATION_UNIT_COUNT / 2)
			/ SATURATION_UNIT_COUNT;
		int minimum = quantizedValue - chroma;
		int sector = normalizedHue / HUE_SECTOR_STEP_COUNT;
		int withinSector = normalizedHue % HUE_SECTOR_STEP_COUNT;
		int intermediate;

		if ((sector % 2) == 0)
		{
			intermediate = (chroma * withinSector
				+ HUE_SECTOR_STEP_COUNT / 2) / HUE_SECTOR_STEP_COUNT;
		}
		else
		{
			intermediate = (chroma
				* (HUE_SECTOR_STEP_COUNT - withinSector)
				+ HUE_SECTOR_STEP_COUNT / 2) / HUE_SECTOR_STEP_COUNT;
		}

		int redChroma;
		int greenChroma;
		int blueChroma;
		switch (sector)
		{
			case 0:
			{
				redChroma = chroma;
				greenChroma = intermediate;
				blueChroma = 0;
				break;
			}
			case 1:
			{
				redChroma = intermediate;
				greenChroma = chroma;
				blueChroma = 0;
				break;
			}
			case 2:
			{
				redChroma = 0;
				greenChroma = chroma;
				blueChroma = intermediate;
				break;
			}
			case 3:
			{
				redChroma = 0;
				greenChroma = intermediate;
				blueChroma = chroma;
				break;
			}
			case 4:
			{
				redChroma = intermediate;
				greenChroma = 0;
				blueChroma = chroma;
				break;
			}
			default:
			{
				redChroma = chroma;
				greenChroma = 0;
				blueChroma = intermediate;
				break;
			}
		}

		red = redChroma + minimum;
		green = greenChroma + minimum;
		blue = blueChroma + minimum;
	}

	// RGB30 grid to 8-bit conversion. This exact rounding is the replication
	// contract shared with the committed grenade state, kept self-contained so
	// the wheel does not depend on runtime static-resource resolution.
	static int ResolveRGB255Channel(int quantizedChannel)
	{
		int safeChannel = Math.Clamp(
			quantizedChannel,
			0,
			RGB_UNIT_COUNT
		);
		return (safeChannel * 255 + RGB_UNIT_COUNT / 2)
			/ RGB_UNIT_COUNT;
	}

	static void ResolveRGB255(
		int redQuantized,
		int greenQuantized,
		int blueQuantized,
		out int red,
		out int green,
		out int blue)
	{
		red = ResolveRGB255Channel(redQuantized);
		green = ResolveRGB255Channel(greenQuantized);
		blue = ResolveRGB255Channel(blueQuantized);
	}

	// Used when local grenade controls begin, to initialize them from the
	// physical grenade's replicated RGB state. Value is the largest RGB channel,
	// so only the 1,980 hue/saturation candidates at that value need comparison.
	// This is an input convenience; it does not select a smoke resource.
	static void FindClosestHueSaturationValue(
		int redQuantized,
		int greenQuantized,
		int blueQuantized,
		out int hueStep,
		out int saturationStep,
		out int valueStep,
		int minimumQuantizedValue = 0)
	{
		int targetRed = Math.Clamp(redQuantized, 0, RGB_UNIT_COUNT);
		int targetGreen = Math.Clamp(greenQuantized, 0, RGB_UNIT_COUNT);
		int targetBlue = Math.Clamp(blueQuantized, 0, RGB_UNIT_COUNT);
		int targetMaximum = Math.Max(
			targetRed,
			Math.Max(targetGreen, targetBlue)
		);
		int targetValue = (targetMaximum * VALUE_UNIT_COUNT
			+ RGB_UNIT_COUNT / 2) / RGB_UNIT_COUNT;
		// ResolveQuantizedRGB raises every value step at or below this floor
		// to the floor itself; step 0 is the one the forward conversion uses.
		if (targetMaximum <= minimumQuantizedValue)
			targetValue = 0;
		int bestDistance = -1;
		int bestHue = 0;
		int bestSaturation = SATURATION_UNIT_COUNT;

		for (int saturationIndex = 0; saturationIndex <= SATURATION_UNIT_COUNT; saturationIndex++)
		{
			for (int hue = 0; hue < HUE_STEP_COUNT; hue++)
			{
				int candidateRed;
				int candidateGreen;
				int candidateBlue;
				ResolveQuantizedRGB(
					hue,
					saturationIndex,
					targetValue,
					candidateRed,
					candidateGreen,
					candidateBlue,
					minimumQuantizedValue
				);

				int deltaRed = candidateRed - targetRed;
				int deltaGreen = candidateGreen - targetGreen;
				int deltaBlue = candidateBlue - targetBlue;
				int distance = deltaRed * deltaRed
					+ deltaGreen * deltaGreen
					+ deltaBlue * deltaBlue;
				if (bestDistance >= 0 && distance >= bestDistance)
					continue;

				bestDistance = distance;
				bestHue = hue;
				bestSaturation = saturationIndex;
				if (distance == 0)
				{
					hueStep = bestHue;
					saturationStep = bestSaturation;
					valueStep = targetValue;
					return;
				}
			}
		}

		hueStep = bestHue;
		saturationStep = bestSaturation;
		valueStep = targetValue;
	}
}
