// Immutable, lazily built view of one validated color definition.
class TW_StaticSmokePaletteCatalog
{
	protected static const float SRGB_LINEAR_THRESHOLD = 0.04045;
	protected static const float SRGB_LINEAR_DIVISOR = 12.92;
	protected static const float SRGB_GAMMA_OFFSET = 0.055;
	protected static const float SRGB_GAMMA_DIVISOR = 1.055;
	protected static const float SRGB_GAMMA_EXPONENT = 2.4;
	protected static const float ONE_THIRD = 0.3333333333;

	protected ref TW_StaticSmokePaletteDefinition m_Definition;
	protected bool m_bCatalogAttempted;
	protected bool m_bCatalogBuilding;
	protected ref array<int> m_aPackedRgb = {};
	protected ref array<string> m_aNames = {};
	protected ref array<int> m_aSaturationPercent = {};
	protected ref array<int> m_aValuePercent = {};
	protected ref array<float> m_aOklabLightness = {};
	protected ref array<float> m_aOklabGreenRed = {};
	protected ref array<float> m_aOklabBlueYellow = {};

	protected ResourceName m_rDefinitionResource;

	void TW_StaticSmokePaletteCatalog(ResourceName definitionResource)
	{
		m_rDefinitionResource = definitionResource;
	}

	ResourceName GetDefinitionResource() { return m_rDefinitionResource; }

	TW_StaticSmokePaletteDefinition GetDefinition()
	{
		EnsureCatalog();
		return m_Definition;
	}

	int GetHueCount()
	{
		if (!EnsureCatalog())
			return 0;
		return m_Definition.GetHueCount();
	}

	int GetSaturationCount()
	{
		if (!EnsureCatalog())
			return 0;
		return m_Definition.GetSaturationStepCount();
	}

	int GetColorsPerHue()
	{
		if (!EnsureCatalog())
			return 0;
		// Compatibility name from the former rectangular model. This is now
		// the number of authored S/V variants; each variant owns its hue count.
		return m_Definition.GetVariantCount();
	}

	int GetResourceCount()
	{
		if (!EnsureCatalog())
			return 0;
		return m_aPackedRgb.Count();
	}

	bool IsValidIndex(int resourceIndex)
	{
		return EnsureCatalog() && resourceIndex >= 0
			&& resourceIndex < m_aPackedRgb.Count();
	}

	TW_StaticSmokeSelection SelectClosest(int red, int green, int blue)
	{
		if (!EnsureCatalog())
			return null;
		int requestedRed = Math.Clamp(red, 0, 255);
		int requestedGreen = Math.Clamp(green, 0, 255);
		int requestedBlue = Math.Clamp(blue, 0, 255);
		float requestedLightness;
		float requestedGreenRed;
		float requestedBlueYellow;
		Rgb255ToOklab(requestedRed, requestedGreen, requestedBlue,
			requestedLightness, requestedGreenRed, requestedBlueYellow);

		int bestIndex = -1;
		float bestDistance = 1000.0;
		for (int index = 0; index < m_aPackedRgb.Count(); index++)
		{
			float deltaLightness = requestedLightness - m_aOklabLightness[index];
			float deltaGreenRed = requestedGreenRed - m_aOklabGreenRed[index];
			float deltaBlueYellow = requestedBlueYellow - m_aOklabBlueYellow[index];
			float distance = deltaLightness * deltaLightness
				+ deltaGreenRed * deltaGreenRed
				+ deltaBlueYellow * deltaBlueYellow;
			if (distance >= bestDistance)
				continue;
			bestIndex = index;
			bestDistance = distance;
		}
		if (bestIndex < 0)
			return null;

		int packedRgb = m_aPackedRgb[bestIndex];
		int bestRed = (packedRgb >> 16) & 0xFF;
		int bestGreen = (packedRgb >> 8) & 0xFF;
		int bestBlue = packedRgb & 0xFF;
		int deltaRed = requestedRed - bestRed;
		int deltaGreen = requestedGreen - bestGreen;
		int deltaBlue = requestedBlue - bestBlue;
		return new TW_StaticSmokeSelection(bestIndex, requestedRed, requestedGreen,
			requestedBlue, bestRed, bestGreen, bestBlue,
			deltaRed * deltaRed + deltaGreen * deltaGreen + deltaBlue * deltaBlue,
			bestDistance, this);
	}

	// Selects the one palette variant whose evenly spaced hue ring best matches
	// a continuous HSV ring of `pointCount` samples at the requested saturation
	// and value, minimizing total squared OKLab error over the whole ring.
	//
	// Committing the entire ring to a single variant is the point. Resolving each
	// sample independently through SelectClosest lets neighbouring points land on
	// tiers of different hue density, which reads as blotching rather than as a
	// gradient, and it collapses long stretches of the ring onto one color. The
	// achromatic ramp competes here as a one-color ring, so a request no
	// chromatic tier represents resolves to an honest gray rather than to a
	// rainbow at the wrong saturation.
	TW_StaticSmokeHueRing SelectHueRing(float saturation, float value,
		int pointCount)
	{
		if (!EnsureCatalog() || pointCount < 1)
			return null;

		float safeSaturation = Math.Clamp(saturation, 0, 1);
		float safeValue = Math.Clamp(value, 0, 1);
		ref array<float> requestedLightness = {};
		ref array<float> requestedGreenRed = {};
		ref array<float> requestedBlueYellow = {};
		for (int point = 0; point < pointCount; point++)
		{
			int red;
			int green;
			int blue;
			TW_RainbowColor.GetRgb255ForHue(
				point * 360.0 / pointCount,
				safeSaturation,
				safeValue,
				red,
				green,
				blue
			);
			float lightness;
			float greenRed;
			float blueYellow;
			Rgb255ToOklab(red, green, blue, lightness, greenRed, blueYellow);
			requestedLightness.Insert(lightness);
			requestedGreenRed.Insert(greenRed);
			requestedBlueYellow.Insert(blueYellow);
		}

		int bestVariantIndex = -1;
		int bestHueCount;
		int bestNeutralIndex = -1;
		float bestError = float.MAX;

		int variantCount = m_Definition.GetVariantCount();
		for (int variant = 0; variant < variantCount; variant++)
		{
			int hueCount = m_Definition.GetVariantHueCount(variant);
			if (hueCount < 1)
				continue;

			float error;
			bool usable = true;
			for (int point = 0; point < pointCount; point++)
			{
				int resourceIndex = m_Definition.GetResourceIndex(
					variant,
					point * hueCount / pointCount
				);
				if (!IsValidIndex(resourceIndex))
				{
					usable = false;
					break;
				}
				error += SquaredOklabError(
					resourceIndex,
					requestedLightness[point],
					requestedGreenRed[point],
					requestedBlueYellow[point]
				);
			}
			if (!usable || error >= bestError)
				continue;
			bestVariantIndex = variant;
			bestHueCount = hueCount;
			bestNeutralIndex = -1;
			bestError = error;
		}

		int chromaticCount = m_Definition.GetChromaticResourceCount();
		int neutralCount = m_Definition.GetNeutralCount();
		for (int neutral = 0; neutral < neutralCount; neutral++)
		{
			int resourceIndex = chromaticCount + neutral;
			if (!IsValidIndex(resourceIndex))
				continue;

			float error;
			for (int point = 0; point < pointCount; point++)
			{
				error += SquaredOklabError(
					resourceIndex,
					requestedLightness[point],
					requestedGreenRed[point],
					requestedBlueYellow[point]
				);
			}
			if (error >= bestError)
				continue;
			bestVariantIndex = -1;
			bestHueCount = 0;
			bestNeutralIndex = resourceIndex;
			bestError = error;
		}

		if (bestVariantIndex < 0 && bestNeutralIndex < 0)
			return null;

		return new TW_StaticSmokeHueRing(
			pointCount,
			bestVariantIndex,
			bestHueCount,
			bestNeutralIndex,
			this
		);
	}

	// Resource index of one hue within one variant, for callers that walk a
	// variant's ring instead of resolving an arbitrary color.
	int GetVariantResourceIndex(int variantIndex, int hueIndex)
	{
		if (!EnsureCatalog())
			return -1;
		return m_Definition.GetResourceIndex(variantIndex, hueIndex);
	}

	protected float SquaredOklabError(int resourceIndex, float lightness,
		float greenRed, float blueYellow)
	{
		float deltaLightness = lightness - m_aOklabLightness[resourceIndex];
		float deltaGreenRed = greenRed - m_aOklabGreenRed[resourceIndex];
		float deltaBlueYellow = blueYellow - m_aOklabBlueYellow[resourceIndex];
		return deltaLightness * deltaLightness
			+ deltaGreenRed * deltaGreenRed
			+ deltaBlueYellow * deltaBlueYellow;
	}

	int GetHueIndex(int resourceIndex)
	{
		if (!IsValidIndex(resourceIndex))
			return -1;
		return m_Definition.GetHueIndexForResource(resourceIndex);
	}

	bool IsNeutralIndex(int resourceIndex)
	{
		return IsValidIndex(resourceIndex)
			&& m_Definition.IsNeutralResourceIndex(resourceIndex);
	}

	float GetHueDegreesFloat(int resourceIndex)
	{
		if (!IsValidIndex(resourceIndex) || IsNeutralIndex(resourceIndex))
			return -1;
		float hueDegrees;
		int saturation;
		int value;
		if (!m_Definition.GetResourceHsv(resourceIndex, hueDegrees,
			saturation, value))
		{
			return -1;
		}
		return hueDegrees;
	}

	int GetHueDegrees(int resourceIndex)
	{
		float degrees = GetHueDegreesFloat(resourceIndex);
		if (degrees < 0)
			return -1;
		return Math.Round(degrees);
	}

	int GetSaturationPercent(int resourceIndex)
	{
		if (!IsValidIndex(resourceIndex))
			return -1;
		return m_aSaturationPercent[resourceIndex];
	}

	int GetValuePercent(int resourceIndex)
	{
		if (!IsValidIndex(resourceIndex))
			return -1;
		return m_aValuePercent[resourceIndex];
	}

	void GetRGB255(int resourceIndex, out int red, out int green, out int blue)
	{
		red = 0;
		green = 0;
		blue = 0;
		if (!IsValidIndex(resourceIndex))
			return;
		int packedRgb = m_aPackedRgb[resourceIndex];
		red = (packedRgb >> 16) & 0xFF;
		green = (packedRgb >> 8) & 0xFF;
		blue = packedRgb & 0xFF;
	}

	string GetName(int resourceIndex)
	{
		if (!IsValidIndex(resourceIndex))
			return "INVALID";
		return m_aNames[resourceIndex];
	}

	static string FormatName(float hueDegrees, int saturationPercent,
		int valuePercent)
	{
		return "H" + Format3(Math.Round(hueDegrees))
			+ "_S" + Format3(saturationPercent)
			+ "_V" + Format3(valuePercent);
	}

	static string FormatNeutralName(int valuePercent)
	{
		return "NEUTRAL_V" + Format3(valuePercent);
	}

	static void CalculateRgb255(float hueDegrees, int saturationPercent,
		int valuePercent, out int red, out int green, out int blue)
	{
		TW_RainbowColor.GetRgb255ForHue(hueDegrees,
			Math.Clamp(saturationPercent, 0, 100) / 100.0,
			Math.Clamp(valuePercent, 0, 100) / 100.0,
			red, green, blue);
	}

	// Public measurement seam for authoring/test views. Runtime selection and
	// palette acceptance metrics must use the same OKLab conversion.
	static void ConvertRgb255ToOklab(int red, int green, int blue,
		out float lightness, out float greenRedAxis, out float blueYellowAxis)
	{
		Rgb255ToOklab(Math.Clamp(red, 0, 255), Math.Clamp(green, 0, 255),
			Math.Clamp(blue, 0, 255), lightness, greenRedAxis, blueYellowAxis);
	}

	static float CalculateOklabDistance100(int firstRed, int firstGreen,
		int firstBlue, int secondRed, int secondGreen, int secondBlue)
	{
		float firstLightness;
		float firstGreenRed;
		float firstBlueYellow;
		float secondLightness;
		float secondGreenRed;
		float secondBlueYellow;
		ConvertRgb255ToOklab(firstRed, firstGreen, firstBlue, firstLightness,
			firstGreenRed, firstBlueYellow);
		ConvertRgb255ToOklab(secondRed, secondGreen, secondBlue,
			secondLightness, secondGreenRed, secondBlueYellow);
		float deltaLightness = firstLightness - secondLightness;
		float deltaGreenRed = firstGreenRed - secondGreenRed;
		float deltaBlueYellow = firstBlueYellow - secondBlueYellow;
		return Math.Sqrt(deltaLightness * deltaLightness
			+ deltaGreenRed * deltaGreenRed
			+ deltaBlueYellow * deltaBlueYellow) * 100.0;
	}

	protected bool EnsureCatalog()
	{
		if (m_Definition)
			return true;

		if (m_bCatalogBuilding)
		{
			Print("TW_STATIC_PALETTE event=build_failed reason=reentrant_build",
				LogLevel.ERROR);
			return false;
		}

		if (m_bCatalogAttempted)
			return false;

		m_bCatalogBuilding = true;
		string reason;
		TW_StaticSmokePaletteDefinition loadedDefinition =
			TW_StaticSmokePaletteDefinition.Load(
			m_rDefinitionResource,
			reason
		);
		if (!loadedDefinition)
		{
			PrintFormat("TW_STATIC_PALETTE event=load_failed resource=%1 reason=%2",
				m_rDefinitionResource, reason, level: LogLevel.ERROR);
			m_bCatalogBuilding = false;
			m_bCatalogAttempted = true;
			return false;
		}

		// The definition is validated. Walk its variants in resource order
		// instead of searching for the variant of every swatch.
		int variantCount = loadedDefinition.GetVariantCount();
		for (int variantIndex = 0; variantIndex < variantCount; variantIndex++)
		{
			int saturation;
			int value;
			loadedDefinition.GetVariant(variantIndex, saturation, value);
			int hueCount = loadedDefinition.GetVariantHueCount(variantIndex);
			for (int hueIndex = 0; hueIndex < hueCount; hueIndex++)
			{
				float hueDegrees = TW_StaticSmokePaletteDefinition.CalculateHueDegrees(
					hueIndex, hueCount);
				AddSwatch(hueDegrees, saturation, value, FormatName(hueDegrees, saturation, value));
			}
		}
		for (int neutralIndex = 0; neutralIndex < loadedDefinition.GetNeutralCount(); neutralIndex++)
		{
			int value = loadedDefinition.GetNeutralValuePercent(neutralIndex);
			AddSwatch(0, 0, value, FormatNeutralName(value));
		}

		m_Definition = loadedDefinition;
		m_bCatalogBuilding = false;
		return true;
	}

	protected void AddSwatch(float hueDegrees, int saturation, int value, string name)
	{
		int red;
		int green;
		int blue;
		CalculateRgb255(hueDegrees, saturation, value, red, green, blue);
		float lightness;
		float greenRed;
		float blueYellow;
		Rgb255ToOklab(red, green, blue, lightness, greenRed, blueYellow);
		m_aPackedRgb.Insert((red << 16) | (green << 8) | blue);
		m_aNames.Insert(name);
		m_aSaturationPercent.Insert(saturation);
		m_aValuePercent.Insert(value);
		m_aOklabLightness.Insert(lightness);
		m_aOklabGreenRed.Insert(greenRed);
		m_aOklabBlueYellow.Insert(blueYellow);
	}

	protected static string Format3(int value)
	{
		string result = value.ToString();
		while (result.Length() < 3)
			result = "0" + result;
		return result;
	}

	protected static void Rgb255ToOklab(int red, int green, int blue,
		out float lightness, out float greenRedAxis, out float blueYellowAxis)
	{
		float linearRed = SrgbChannelToLinear(red / 255.0);
		float linearGreen = SrgbChannelToLinear(green / 255.0);
		float linearBlue = SrgbChannelToLinear(blue / 255.0);
		float longWave = 0.4122214708 * linearRed + 0.5363325363 * linearGreen
			+ 0.0514459929 * linearBlue;
		float mediumWave = 0.2119034982 * linearRed + 0.6806995451 * linearGreen
			+ 0.1073969566 * linearBlue;
		float shortWave = 0.0883024619 * linearRed + 0.2817188376 * linearGreen
			+ 0.6299787005 * linearBlue;
		float longRoot = SignedCubeRoot(longWave);
		float mediumRoot = SignedCubeRoot(mediumWave);
		float shortRoot = SignedCubeRoot(shortWave);
		lightness = 0.2104542553 * longRoot + 0.7936177850 * mediumRoot
			- 0.0040720468 * shortRoot;
		greenRedAxis = 1.9779984951 * longRoot - 2.4285922050 * mediumRoot
			+ 0.4505937099 * shortRoot;
		blueYellowAxis = 0.0259040371 * longRoot + 0.7827717662 * mediumRoot
			- 0.8086757660 * shortRoot;
	}

	protected static float SrgbChannelToLinear(float value)
	{
		if (value <= SRGB_LINEAR_THRESHOLD)
			return value / SRGB_LINEAR_DIVISOR;
		return Math.Pow((value + SRGB_GAMMA_OFFSET) / SRGB_GAMMA_DIVISOR,
			SRGB_GAMMA_EXPONENT);
	}

	protected static float SignedCubeRoot(float value)
	{
		if (value < 0)
			return -Math.Pow(-value, ONE_THIRD);
		return Math.Pow(value, ONE_THIRD);
	}
}
