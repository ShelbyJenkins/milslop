// Selections and hue rings retain the catalog that gave their indices meaning.
// Replacing a cached definition never mutates an existing selection snapshot.

class TW_StaticSmokeSelection
{
	protected ref TW_StaticSmokePaletteCatalog m_Catalog;
	protected int m_iResourceIndex = -1;
	protected int m_iRequestedRed;
	protected int m_iRequestedGreen;
	protected int m_iRequestedBlue;
	protected int m_iResolvedRed;
	protected int m_iResolvedGreen;
	protected int m_iResolvedBlue;
	protected int m_iDistanceSquared;
	protected float m_fPerceptualDistanceSquared;

	void TW_StaticSmokeSelection(int resourceIndex, int requestedRed, int requestedGreen,
		int requestedBlue, int resolvedRed, int resolvedGreen, int resolvedBlue,
		int distanceSquared, float perceptualDistanceSquared, TW_StaticSmokePaletteCatalog catalog = null)
	{
		m_Catalog = catalog;
		if (!m_Catalog)
			m_Catalog = TW_StaticSmokePalette.GetCatalog();
		m_iResourceIndex = resourceIndex;
		m_iRequestedRed = requestedRed;
		m_iRequestedGreen = requestedGreen;
		m_iRequestedBlue = requestedBlue;
		m_iResolvedRed = resolvedRed;
		m_iResolvedGreen = resolvedGreen;
		m_iResolvedBlue = resolvedBlue;
		m_iDistanceSquared = distanceSquared;
		m_fPerceptualDistanceSquared = perceptualDistanceSquared;
	}

	TW_StaticSmokePaletteCatalog GetCatalog() { return m_Catalog; }
	bool IsValid() { return m_Catalog && m_Catalog.IsValidIndex(m_iResourceIndex); }
	int GetResourceIndex() { return m_iResourceIndex; }
	int GetDistanceSquared() { return m_iDistanceSquared; }
	float GetPerceptualDistanceSquared() { return m_fPerceptualDistanceSquared; }

	void GetRequestedRGB(out int red, out int green, out int blue)
	{
		red = m_iRequestedRed;
		green = m_iRequestedGreen;
		blue = m_iRequestedBlue;
	}

	void GetResolvedRGB(out int red, out int green, out int blue)
	{
		red = m_iResolvedRed;
		green = m_iResolvedGreen;
		blue = m_iResolvedBlue;
	}
}

// One palette variant presented as an evenly spaced hue ring. Point index maps
// to hue index by proportion, so a ring carrying more points than the variant
// has hues repeats each color in an even run rather than banding.
class TW_StaticSmokeHueRing
{
	protected ref TW_StaticSmokePaletteCatalog m_Catalog;
	protected int m_iPointCount;
	// Negative selects the achromatic ramp entry in m_iNeutralResourceIndex.
	protected int m_iVariantIndex = -1;
	protected int m_iHueCount;
	protected int m_iNeutralResourceIndex = -1;

	void TW_StaticSmokeHueRing(int pointCount, int variantIndex, int hueCount,
		int neutralResourceIndex, TW_StaticSmokePaletteCatalog catalog = null)
	{
		m_Catalog = catalog;
		if (!m_Catalog)
			m_Catalog = TW_StaticSmokePalette.GetCatalog();
		m_iPointCount = pointCount;
		m_iVariantIndex = variantIndex;
		m_iHueCount = hueCount;
		m_iNeutralResourceIndex = neutralResourceIndex;
	}

	TW_StaticSmokePaletteCatalog GetCatalog() { return m_Catalog; }

	bool IsValid()
	{
		if (!m_Catalog || m_iPointCount < 1)
			return false;
		if (m_iVariantIndex < 0)
			return m_Catalog.IsValidIndex(m_iNeutralResourceIndex);
		return m_iHueCount > 0;
	}

	int GetPointCount() { return m_iPointCount; }
	bool IsNeutral() { return m_iVariantIndex < 0; }
	int GetVariantIndex() { return m_iVariantIndex; }

	// Distinct colors this ring can produce, which is one for the neutral ramp.
	int GetHueCount()
	{
		if (!IsValid())
			return 0;
		if (m_iVariantIndex < 0)
			return 1;
		return m_iHueCount;
	}

	int GetResourceIndex(int pointIndex)
	{
		if (!IsValid())
			return -1;
		if (m_iVariantIndex < 0)
			return m_iNeutralResourceIndex;

		int wrapped = pointIndex % m_iPointCount;
		if (wrapped < 0)
			wrapped += m_iPointCount;
		return m_Catalog.GetVariantResourceIndex(
			m_iVariantIndex,
			wrapped * m_iHueCount / m_iPointCount
		);
	}

	// Spatial callers supply turns around the hue wheel independently of their
	// occurrence count. Whole turns wrap, including negative phases. The same
	// selected S/V variant supplies every color, preserving palette continuity.
	void GetRGB255AtPhase(float phase, out int red, out int green, out int blue)
	{
		red = 0;
		green = 0;
		blue = 0;
		if (!IsValid())
			return;
		int resourceIndex = m_iNeutralResourceIndex;
		if (m_iVariantIndex >= 0)
		{
			int hueIndex = Math.Round((phase - Math.Floor(phase)) * m_iHueCount);
			resourceIndex = m_Catalog.GetVariantResourceIndex(m_iVariantIndex, hueIndex % m_iHueCount);
		}
		m_Catalog.GetRGB255(resourceIndex, red, green, blue);
	}

	// Every ring color is a palette member, so this RGB round-trips through
	// SelectClosest exactly; no palette entry shares another's RGB.
	void GetRGB255(int pointIndex, out int red, out int green, out int blue)
	{
		m_Catalog.GetRGB255(
			GetResourceIndex(pointIndex),
			red,
			green,
			blue
		);
	}

	string GetName()
	{
		if (!IsValid())
			return "INVALID";
		if (m_iVariantIndex < 0)
			return m_Catalog.GetName(m_iNeutralResourceIndex);
		return "S" + m_Catalog.GetSaturationPercent(
				GetResourceIndex(0)
			)
			+ "_V" + m_Catalog.GetValuePercent(GetResourceIndex(0))
			+ "_H" + m_iHueCount;
	}
}

// Cached catalogs are keyed by definition GUID. Empty assignments retain the
// original default. Existing static callers remain source-compatible.
class TW_StaticSmokePalette
{
	static const ResourceName DEFINITION_RESOURCE =
		"{C662000000000001}Configs/TW_StaticSmokePalette.conf";
	protected static ref map<string, ref TW_StaticSmokePaletteCatalog> s_mCatalogs =
		new map<string, ref TW_StaticSmokePaletteCatalog>();

	static ResourceName NormalizeDefinition(ResourceName definitionResource)
	{
		if (definitionResource.IsEmpty())
			return DEFINITION_RESOURCE;
		return definitionResource;
	}

	static string DefinitionKey(ResourceName definitionResource)
	{
		string key = NormalizeDefinition(definitionResource);
		if (key.Length() >= 18 && key.Substring(0, 1) == "{"
			&& key.Substring(17, 1) == "}")
			key = key.Substring(1, 16);
		key.ToUpper();
		return key;
	}

	static bool IsDefaultDefinition(ResourceName definitionResource)
	{
		return DefinitionKey(definitionResource) == DefinitionKey(DEFINITION_RESOURCE);
	}

	static TW_StaticSmokePaletteCatalog GetCatalog(ResourceName definitionResource = "")
	{
		string key = DefinitionKey(definitionResource);
		TW_StaticSmokePaletteCatalog catalog = s_mCatalogs.Get(key);
		if (!catalog)
		{
			catalog = new TW_StaticSmokePaletteCatalog(NormalizeDefinition(definitionResource));
			s_mCatalogs.Insert(key, catalog);
		}
		return catalog;
	}

	static void ResetCatalog(ResourceName definitionResource = "")
	{
		// Existing users retain their snapshot; future users load the new one.
		s_mCatalogs.Remove(DefinitionKey(definitionResource));
	}

	static TW_StaticSmokePaletteDefinition GetDefinition(ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetDefinition();
	}

	static int GetHueCount(ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetHueCount();
	}

	static int GetSaturationCount(ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetSaturationCount();
	}

	static int GetColorsPerHue(ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetColorsPerHue();
	}

	static int GetResourceCount(ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetResourceCount();
	}

	static bool IsValidIndex(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).IsValidIndex(resourceIndex);
	}

	static TW_StaticSmokeSelection SelectClosest(int red, int green, int blue, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).SelectClosest(red, green, blue);
	}

	static TW_StaticSmokeHueRing SelectHueRing(float saturation, float value,
		int pointCount, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).SelectHueRing(saturation, value, pointCount);
	}

	static int GetVariantResourceIndex(int variantIndex, int hueIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetVariantResourceIndex(variantIndex, hueIndex);
	}

	static int GetHueIndex(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetHueIndex(resourceIndex);
	}

	static bool IsNeutralIndex(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).IsNeutralIndex(resourceIndex);
	}

	static float GetHueDegreesFloat(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetHueDegreesFloat(resourceIndex);
	}

	static int GetHueDegrees(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetHueDegrees(resourceIndex);
	}

	static int GetSaturationPercent(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetSaturationPercent(resourceIndex);
	}

	static int GetValuePercent(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetValuePercent(resourceIndex);
	}

	static void GetRGB255(int resourceIndex, out int red, out int green, out int blue, ResourceName definitionResource = "")
	{
		GetCatalog(definitionResource).GetRGB255(resourceIndex, red, green, blue);
	}

	static string GetName(int resourceIndex, ResourceName definitionResource = "")
	{
		return GetCatalog(definitionResource).GetName(resourceIndex);
	}

	static string FormatName(float hueDegrees, int saturationPercent,
		int valuePercent)
	{
		return TW_StaticSmokePaletteCatalog.FormatName(hueDegrees, saturationPercent, valuePercent);
	}

	static string FormatNeutralName(int valuePercent)
	{
		return TW_StaticSmokePaletteCatalog.FormatNeutralName(valuePercent);
	}

	static void CalculateRgb255(float hueDegrees, int saturationPercent,
		int valuePercent, out int red, out int green, out int blue)
	{
		TW_StaticSmokePaletteCatalog.CalculateRgb255(hueDegrees, saturationPercent, valuePercent, red, green, blue);
	}

	static void ConvertRgb255ToOklab(int red, int green, int blue,
		out float lightness, out float greenRedAxis, out float blueYellowAxis)
	{
		TW_StaticSmokePaletteCatalog.ConvertRgb255ToOklab(red, green, blue, lightness, greenRedAxis, blueYellowAxis);
	}

	static float CalculateOklabDistance100(int firstRed, int firstGreen,
		int firstBlue, int secondRed, int secondGreen, int secondBlue)
	{
		return TW_StaticSmokePaletteCatalog.CalculateOklabDistance100(firstRed, firstGreen, firstBlue, secondRed, secondGreen, secondBlue);
	}
}
