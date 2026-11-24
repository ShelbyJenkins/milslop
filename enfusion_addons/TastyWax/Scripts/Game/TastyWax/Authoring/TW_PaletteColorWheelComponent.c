// Coordinated object views of the chromatic-smoke palette:
// - a 4x4 target-hue atlas with one monotonic value row per saturation step,
//   snapping each sparse variant to its nearest actually-authored hue, plus
//   one non-duplicated achromatic ramp;
// - a single-variant hue strip that isolates the circular hue transition; and
// - a paired 360-sample rainbow ring comparing exact requests with their
//   nearest-palette resolutions.
// The geometry contains no particles. Every swatch owns a mutable material
// instance, so all three projections remain cheap and derive from one definition.

[EntityEditorProps(category: "GameScripted/TastyWax/Authoring", description: "Object-based palette comparison views", color: "96 208 255 255", style: "box")]
class TW_PaletteColorWheelEntityClass : GenericEntityClass
{
}

class TW_PaletteColorWheelEntity : GenericEntity
{
}

[ComponentEditorProps(category: "GameScripted/TastyWax/Authoring", description: "Builds atlas, hue-strip, and wheel views from one palette config")]
class TW_PaletteColorWheelComponentClass : ScriptComponentClass
{
}

class TW_PaletteColorWheelComponent : ScriptComponent
{
	protected static const int INITIALIZE_DELAY_MS = 25;
	protected static const float MAX_ARC_SEGMENT_DEGREES = 5.0;

	[Attribute("1", UIWidgets.CheckBox, "Build the object wheel when graphical Play starts.", category: "Tasty Wax/Palette Editor")]
	protected bool m_bEnabled;

	[Attribute("{C66B000000000001}Configs/Authoring/TW_PaletteEditorDraft.conf", UIWidgets.ResourceNamePicker, "Draft palette shown by this wheel. Saving the draft is preview-only; publish it explicitly when it is ready.", "conf class=TW_StaticSmokePaletteDefinition", category: "Tasty Wax/Palette Editor")]
	protected ResourceName m_rPaletteDefinition;

	[Attribute("{C643000000000108}Prefabs/Authoring/Parts/TW_PaletteSwatch.et", UIWidgets.ResourceNamePicker, "Runtime host used for each material-colored wedge.", "et", category: "Tasty Wax/Palette Editor/Presentation")]
	protected ResourceName m_rSwatchPrefab;

	[Attribute("{C664000000000001}Materials/Palette/TW_PaletteSwatch.emat", UIWidgets.ResourceNamePicker, "Material used by generated wheel geometry.", "emat", category: "Tasty Wax/Palette Editor/Presentation")]
	protected ResourceName m_rSwatchMaterial;

	[Attribute("1", UIWidgets.CheckBox, "Build the 4x4 hue-panel atlas.", category: "Tasty Wax/Palette Editor/Views")]
	protected bool m_bBuildAtlas;

	[Attribute("1", UIWidgets.CheckBox, "Build the representative hue strip, including a repeated first hue at the seam.", category: "Tasty Wax/Palette Editor/Views")]
	protected bool m_bBuildHueStrip;

	[Attribute("1", UIWidgets.CheckBox, "Build the compact color-wheel overview.", category: "Tasty Wax/Palette Editor/Views")]
	protected bool m_bBuildWheel;

	[Attribute("1", UIWidgets.CheckBox, "Build the gapless 360-sample acceptance ring. The inner ring is palette-resolved; the outer rim is the exact HSV request.", category: "Tasty Wax/Palette Editor/Views")]
	protected bool m_bBuildRainbowAcceptance;

	[Attribute("-12.5", UIWidgets.EditBox, "Atlas center offset on the local X axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Atlas")]
	protected float m_fAtlasCenterX;

	[Attribute("-1", UIWidgets.EditBox, "Atlas center offset on the local Z axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Atlas")]
	protected float m_fAtlasCenterZ;

	[Attribute("4", UIWidgets.EditBox, "Number of hue panels per atlas row.", "1 16 1", category: "Tasty Wax/Palette Editor/Atlas")]
	protected int m_iAtlasPanelColumns;

	[Attribute("16", UIWidgets.EditBox, "Maximum evenly spaced hue panels shown in the atlas. This is a preview limit and does not remove palette resources.", "1 64 1", category: "Tasty Wax/Palette Editor/Atlas")]
	protected int m_iAtlasHueSampleCount;

	[Attribute("0.9", UIWidgets.EditBox, "Width and height allocated to one atlas cell.", "0.15 5 0.05", category: "Tasty Wax/Palette Editor/Atlas")]
	protected float m_fAtlasCellSize;

	[Attribute("0.08", UIWidgets.EditBox, "Empty separation between atlas cells.", "0 1 0.01", category: "Tasty Wax/Palette Editor/Atlas")]
	protected float m_fAtlasCellGap;

	[Attribute("0.55", UIWidgets.EditBox, "Empty separation between hue panels.", "0 5 0.05", category: "Tasty Wax/Palette Editor/Atlas")]
	protected float m_fAtlasPanelGap;

	[Attribute("0", UIWidgets.EditBox, "Hue-strip center offset on the local X axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected float m_fHueStripCenterX;

	[Attribute("7.5", UIWidgets.EditBox, "Hue-strip center offset on the local Z axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected float m_fHueStripCenterZ;

	[Attribute("1.15", UIWidgets.EditBox, "Width allocated to one hue-strip cell.", "0.15 5 0.05", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected float m_fHueStripCellWidth;

	[Attribute("1.1", UIWidgets.EditBox, "Height of the hue-strip cells.", "0.15 5 0.05", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected float m_fHueStripCellHeight;

	[Attribute("0.08", UIWidgets.EditBox, "Empty separation between hue-strip cells.", "0 1 0.01", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected float m_fHueStripCellGap;

	[Attribute("60", UIWidgets.EditBox, "Maximum evenly spaced hue samples shown in the strip. The first sample is repeated at the seam.", "3 360 1", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected int m_iHueStripSampleCount;

	[Attribute("100", UIWidgets.EditBox, "Preferred representative HSV saturation for the hue strip. The nearest authored variant is used.", "0 100 1", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected int m_iHueStripSaturation;

	[Attribute("100", UIWidgets.EditBox, "Preferred representative HSV value/brightness for the hue strip. The nearest authored variant is used.", "0 100 1", category: "Tasty Wax/Palette Editor/Hue Strip")]
	protected int m_iHueStripValue;

	[Attribute("12.5", UIWidgets.EditBox, "Wheel center offset on the local X axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Wheel")]
	protected float m_fWheelCenterX;

	[Attribute("-1", UIWidgets.EditBox, "Wheel center offset on the local Z axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Wheel")]
	protected float m_fWheelCenterZ;

	[Attribute("3.4", UIWidgets.EditBox, "Empty radius at the center of the compact wheel.", "0 100 0.1", category: "Tasty Wax/Palette Editor/Wheel")]
	protected float m_fInnerRadius;

	[Attribute("2.4", UIWidgets.EditBox, "Radial width of the single contiguous hue ring.", "0.05 10 0.05", category: "Tasty Wax/Palette Editor/Wheel")]
	protected float m_fRingWidth;

	[Attribute("0.04", UIWidgets.EditBox, "Empty radial separation between adjacent wheel entries.", "0 2 0.01", category: "Tasty Wax/Palette Editor/Wheel")]
	protected float m_fRadialGap;

	[Attribute("0", UIWidgets.EditBox, "Empty angular separation between adjacent wheel hues.", "0 30 0.1", category: "Tasty Wax/Palette Editor/Wheel")]
	protected float m_fAngularGapDegrees;

	[Attribute("12.5", UIWidgets.EditBox, "Acceptance-ring center offset on the local X axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowCenterX;

	[Attribute("-1", UIWidgets.EditBox, "Acceptance-ring center offset on the local Z axis.", "-100 100 0.1", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowCenterZ;

	[Attribute("2.4", UIWidgets.EditBox, "Empty radius inside the palette-resolved ring.", "0 100 0.1", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowInnerRadius;

	[Attribute("2.1", UIWidgets.EditBox, "Radial width of the palette-resolved inner ring.", "0.1 20 0.05", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowResolvedWidth;

	[Attribute("0.14", UIWidgets.EditBox, "Neutral separator between resolved and requested rings.", "0 5 0.01", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowComparisonGap;

	[Attribute("0.65", UIWidgets.EditBox, "Radial width of the exact-request reference rim.", "0.05 10 0.05", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowReferenceWidth;

	[Attribute("1", UIWidgets.Slider, "HSV saturation shared by all 360 acceptance samples; matches the smoke-ring fixture control.", "0 1 0.01", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowSaturation;

	[Attribute("1", UIWidgets.Slider, "HSV value shared by all 360 acceptance samples; matches the smoke-ring fixture control.", "0 1 0.01", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowValue;

	[Attribute("0", UIWidgets.EditBox, "Clockwise rotation before the first red sample, matching the smoke-ring fixture.", "-360 360 1", category: "Tasty Wax/Palette Editor/Rainbow Acceptance")]
	protected float m_fRainbowStartAngleDegrees;

	[Attribute("0.08", UIWidgets.EditBox, "Height of generated color geometry above the floor.", "0.01 100 0.01", category: "Tasty Wax/Palette Editor/Presentation")]
	protected float m_fHeight;

	[Attribute("1", UIWidgets.CheckBox, "Cover the tiled test platform with an opaque white floor.", category: "Tasty Wax/Palette Editor/Floor")]
	protected bool m_bCreateWhiteFloor;

	[Attribute("128", UIWidgets.EditBox, "Half-size of the square floor plane in metres.", "1 1000 1", category: "Tasty Wax/Palette Editor/Floor")]
	protected float m_fFloorHalfExtent;

	[Attribute("0.02", UIWidgets.EditBox, "Height of the floor above the terrain surface and below the palette swatches.", "0.001 1 0.001", category: "Tasty Wax/Palette Editor/Floor")]
	protected float m_fFloorHeight;

	protected IEntity m_Owner;
	protected IEntity m_Floor;
	protected ref Resource m_FloorMesh;
	protected ref array<IEntity> m_aSwatches = {};
	protected ref array<ref Resource> m_aMeshes = {};
	// A hue sector is at most 120 degrees (the validated minimum is three
	// hues), so five-degree arc segmentation needs at most 24 quads.
	// MeshObject requires native fixed arrays rather than dynamic array<>.
	protected vector m_aWedgeVertices[50];
	protected float m_aWedgeTextureCoordinates[100];
	protected int m_aWedgeIndices[288];

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		if (!m_bEnabled || !GetGame())
			return;
		GetGame().GetCallqueue().CallLater(Rebuild, INITIALIZE_DELAY_MS, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Rebuild);
		ClearViews();
		m_Owner = null;
		super.OnDelete(owner);
	}

	// Public authoring seam: callers may update a programmatically-authored palette,
	// reset TW_StaticSmokePalette, then rebuild this geometry in-place.
	void Rebuild()
	{
		ClearViews();
		if (!m_Owner || m_Owner.IsDeleted())
			return;

		string reason;
		TW_StaticSmokePaletteDefinition definition =
			TW_StaticSmokePaletteDefinition.Load(m_rPaletteDefinition, reason);

		if (!definition)
		{
			PrintFormat("TW_PALETTE_VIEWS event=build_failed reason=%1 resource=%2",
				reason, m_rPaletteDefinition, level: LogLevel.ERROR);
			return;
		}

		Resource swatchResource = Resource.Load(m_rSwatchPrefab);
		Resource materialResource = Resource.Load(m_rSwatchMaterial);
		if (!swatchResource || !swatchResource.IsValid()
			|| !materialResource || !materialResource.IsValid())
		{
			PrintFormat("TW_PALETTE_VIEWS event=build_failed reason=presentation_resource swatch=%1 material=%2",
				m_rSwatchPrefab, m_rSwatchMaterial, level: LogLevel.ERROR);
			return;
		}

		int failures;
		if (m_bCreateWhiteFloor && !BuildFloor(swatchResource))
			failures++;

		int atlasColors;
		int atlasEmptyCells;
		int hueStripColors;
		int wheelColors;
		int rainbowResolvedColors;
		int rainbowReferenceColors;
		int rainbowUniqueResources;
		int rainbowLongestBand;
		float rainbowMeanError;
		float rainbowMaxError;
		float rainbowMaxJump;
		float rainbowReferenceMaxJump;
		int stripSaturation = -1;
		int stripValue = -1;
		int wheelSaturation = -1;
		int wheelValue = -1;
		if (m_bBuildAtlas)
		{
			failures += BuildAtlas(definition, swatchResource, atlasColors,
				atlasEmptyCells);
		}
		if (m_bBuildHueStrip)
		{
			failures += BuildHueStrip(definition, swatchResource, hueStripColors,
				stripSaturation, stripValue);
		}
		if (m_bBuildWheel)
		{
			failures += BuildWheel(definition, swatchResource, wheelColors,
				wheelSaturation, wheelValue);
		}
		if (m_bBuildRainbowAcceptance)
		{
			failures += BuildRainbowAcceptance(definition, swatchResource,
				rainbowResolvedColors, rainbowReferenceColors,
				rainbowUniqueResources, rainbowLongestBand, rainbowMeanError,
				rainbowMaxError, rainbowMaxJump, rainbowReferenceMaxJump);
		}

		LogLevel resultLevel = LogLevel.NORMAL;
		if (failures > 0)
			resultLevel = LogLevel.WARNING;
		LogVisibilityCheck();
		PrintFormat("TW_PALETTE_VIEWS event=built baseHues=%1 variants=%2 chromatic=%3 neutrals=%4 atlasColors=%5 atlasEmpty=%6 stripColors=%7 wheelColors=%8 failures=%9",
			definition.GetHueCount(), definition.GetVariantCount(),
			definition.GetChromaticResourceCount(), definition.GetNeutralCount(),
			atlasColors, atlasEmptyCells, hueStripColors, wheelColors, failures,
			level: resultLevel);
		PrintFormat("TW_PALETTE_VIEWS event=selection stripSaturation=%1 stripValue=%2 wheelSaturation=%3 wheelValue=%4 objects=%5 definition=%6 floor=%7",
			stripSaturation, stripValue, wheelSaturation, wheelValue,
			m_aSwatches.Count(), m_rPaletteDefinition, m_Floor != null,
			level: resultLevel);
		PrintFormat("TW_PALETTE_VIEWS event=rainbow_acceptance samples=%1 resolvedSwatches=%2 referenceSwatches=%3 uniqueResources=%4 longestBand=%5 resources=%6 failures=%7",
			TW_RainbowColor.SAMPLE_COUNT, rainbowResolvedColors,
			rainbowReferenceColors, rainbowUniqueResources, rainbowLongestBand,
			definition.GetResourceCount(), failures,
			level: resultLevel);
		PrintFormat("TW_PALETTE_VIEWS event=rainbow_metrics meanErrorDeltaE=%1 maxErrorDeltaE=%2 maxAdjacentJumpDeltaE=%3 referenceMaxAdjacentDeltaE=%4",
			rainbowMeanError, rainbowMaxError, rainbowMaxJump,
			rainbowReferenceMaxJump,
			level: resultLevel);
	}

	int GetSwatchCount()
	{
		return m_aSwatches.Count();
	}

	protected int BuildAtlas(TW_StaticSmokePaletteDefinition definition,
		notnull Resource swatchResource, out int colorCount,
		out int emptyCellCount)
	{
		colorCount = 0;
		emptyCellCount = 0;
		int variantCount = definition.GetVariantCount();
		int saturationStepCount = definition.GetSaturationStepCount();
		if (variantCount < 1 || saturationStepCount < 1)
			return 1;

		int maximumValueCount;
		for (int saturationIndex = 0; saturationIndex < saturationStepCount; saturationIndex++)
		{
			TW_StaticSmokePaletteSaturationStep saturationStep =
				definition.GetSaturationStep(saturationIndex);
			if (saturationStep)
			{
				maximumValueCount = Math.Max(maximumValueCount,
					saturationStep.GetValueCount());
			}
		}
		if (maximumValueCount < 1)
			return 1;

		int failures;
		int hueCount = definition.GetHueCount();
		int displayedHueCount = Math.Clamp(m_iAtlasHueSampleCount, 1, hueCount);
		int panelColumns = Math.Clamp(m_iAtlasPanelColumns, 1, displayedHueCount);
		int panelRows = Math.Ceil(displayedHueCount / (float)panelColumns);
		float cellStep = Math.Max(m_fAtlasCellSize, 0.15);
		float cellGap = Math.Min(Math.Max(m_fAtlasCellGap, 0),
			cellStep * 0.6);
		float panelGap = Math.Max(m_fAtlasPanelGap, 0);
		float panelWidth = maximumValueCount * cellStep;
		float panelHeight = saturationStepCount * cellStep;
		float totalWidth = panelColumns * panelWidth
			+ (panelColumns - 1) * panelGap;
		int neutralCount = definition.GetNeutralCount();
		float neutralSectionHeight;
		if (neutralCount > 0)
			neutralSectionHeight = cellStep + panelGap;
		float totalHeight = panelRows * panelHeight
			+ (panelRows - 1) * panelGap + neutralSectionHeight;
		float atlasStartX = m_fAtlasCenterX - totalWidth * 0.5;
		float atlasStartZ = m_fAtlasCenterZ - totalHeight * 0.5;
		float panelStartZ = atlasStartZ + neutralSectionHeight;
		float cellInset = cellGap * 0.5;
		float panelBorder = Math.Max(cellGap, 0.06);
		float backgroundHeight = Math.Max(m_fHeight - 0.025,
			m_fFloorHeight + 0.004);

		for (int displayedHueIndex = 0; displayedHueIndex < displayedHueCount; displayedHueIndex++)
		{
			int hueIndex = Math.Floor(displayedHueIndex
				* hueCount / (float)displayedHueCount);
			int panelColumn = displayedHueIndex % panelColumns;
			int paletteRow = displayedHueIndex / panelColumns;
			int panelRow = panelRows - 1 - paletteRow;
			float panelMinX = atlasStartX
				+ panelColumn * (panelWidth + panelGap);
			float panelMinZ = panelStartZ
				+ panelRow * (panelHeight + panelGap);
			int variantOffset;
			for (int saturationIndex = 0; saturationIndex < saturationStepCount; saturationIndex++)
			{
				TW_StaticSmokePaletteSaturationStep saturationStep =
					definition.GetSaturationStep(saturationIndex);
				if (!saturationStep)
				{
					failures++;
					continue;
				}
				int valueCount = saturationStep.GetValueCount();
				int displayRow = saturationStepCount - 1 - saturationIndex;
				float rowMinimumZ = panelMinZ + displayRow * cellStep;
				if (!BuildSolidRectangle(swatchResource,
					panelMinX - panelBorder,
					panelMinX + valueCount * cellStep + panelBorder,
					rowMinimumZ - panelBorder,
					rowMinimumZ + cellStep + panelBorder,
					backgroundHeight, 239, 241, 244))
				{
					failures++;
				}

				for (int valueIndex = 0; valueIndex < valueCount; valueIndex++)
				{
					int variantIndex = variantOffset + valueIndex;
					float minimumX = panelMinX + valueIndex * cellStep
						+ cellInset;
					float maximumX = panelMinX + (valueIndex + 1) * cellStep
						- cellInset;
					float minimumZ = rowMinimumZ + cellInset;
					float maximumZ = rowMinimumZ + cellStep - cellInset;
					if (BuildPaletteRectangle(definition, swatchResource,
						definition.GetHueDegrees(hueIndex), variantIndex,
						minimumX, maximumX,
						minimumZ, maximumZ, m_fHeight))
					{
						colorCount++;
					}
					else
					{
						failures++;
					}
				}
				variantOffset += valueCount;
			}
		}

		if (neutralCount > 0)
		{
			float neutralWidth = neutralCount * cellStep;
			float neutralMinX = m_fAtlasCenterX - neutralWidth * 0.5;
			float neutralMinZ = atlasStartZ;
			if (!BuildSolidRectangle(swatchResource,
				neutralMinX - panelBorder,
				neutralMinX + neutralWidth + panelBorder,
				neutralMinZ - panelBorder,
				neutralMinZ + cellStep + panelBorder,
				backgroundHeight, 239, 241, 244))
			{
				failures++;
			}
			for (int neutralIndex = 0; neutralIndex < neutralCount; neutralIndex++)
			{
				float minimumX = neutralMinX + neutralIndex * cellStep
					+ cellInset;
				float maximumX = neutralMinX + (neutralIndex + 1) * cellStep
					- cellInset;
				if (BuildNeutralRectangle(definition, swatchResource,
					neutralIndex, minimumX, maximumX,
					neutralMinZ + cellInset,
					neutralMinZ + cellStep - cellInset, m_fHeight))
				{
					colorCount++;
				}
				else
				{
					failures++;
				}
			}
		}
		return failures;
	}

	protected int BuildHueStrip(TW_StaticSmokePaletteDefinition definition,
		notnull Resource swatchResource, out int colorCount,
		out int selectedSaturation, out int selectedValue)
	{
		colorCount = 0;
		int variantIndex = FindNearestVariant(definition,
			m_iHueStripSaturation, m_iHueStripValue,
			selectedSaturation, selectedValue);
		if (variantIndex < 0)
			return 1;

		int failures;
		int hueCount = definition.GetVariantHueCount(variantIndex);
		if (hueCount < 3)
			return 1;
		int displayedHueCount = Math.Clamp(m_iHueStripSampleCount, 3, hueCount);
		int stripCount = displayedHueCount + 1;
		float cellStep = Math.Max(m_fHueStripCellWidth, 0.15);
		float cellHeight = Math.Max(m_fHueStripCellHeight, 0.15);
		float cellGap = Math.Min(Math.Max(m_fHueStripCellGap, 0),
			cellStep * 0.6);
		float cellInset = cellGap * 0.5;
		float totalWidth = stripCount * cellStep;
		float stripStartX = m_fHueStripCenterX - totalWidth * 0.5;
		float minimumZ = m_fHueStripCenterZ - cellHeight * 0.5;
		float maximumZ = m_fHueStripCenterZ + cellHeight * 0.5;
		float border = Math.Max(cellGap, 0.08);
		float backgroundHeight = Math.Max(m_fHeight - 0.025,
			m_fFloorHeight + 0.004);
		if (!BuildSolidRectangle(swatchResource, stripStartX - border,
			stripStartX + totalWidth + border, minimumZ - border,
			maximumZ + border, backgroundHeight, 239, 241, 244))
		{
			failures++;
		}

		for (int stripIndex = 0; stripIndex < stripCount; stripIndex++)
		{
			int hueIndex = Math.Floor(stripIndex
				* hueCount / (float)displayedHueCount);
			if (stripIndex == displayedHueCount)
				hueIndex = 0;
			float minimumX = stripStartX + stripIndex * cellStep + cellInset;
			float maximumX = stripStartX + (stripIndex + 1) * cellStep
				- cellInset;
			if (BuildPaletteRectangle(definition, swatchResource,
				definition.GetVariantHueDegrees(variantIndex, hueIndex),
				variantIndex, minimumX, maximumX, minimumZ, maximumZ,
				m_fHeight))
			{
				colorCount++;
			}
			else
			{
				failures++;
			}
		}
		return failures;
	}

	protected int BuildWheel(TW_StaticSmokePaletteDefinition definition,
		notnull Resource swatchResource, out int colorCount,
		out int selectedSaturation, out int selectedValue)
	{
		colorCount = 0;
		int variantIndex = FindNearestVariant(definition,
			m_iHueStripSaturation, m_iHueStripValue,
			selectedSaturation, selectedValue);
		if (variantIndex < 0)
			return 1;

		int failures;
		int hueCount = definition.GetVariantHueCount(variantIndex);
		if (hueCount < 3)
			return 1;
		for (int hueIndex = 0; hueIndex < hueCount; hueIndex++)
		{
			if (BuildWheelSwatch(definition, swatchResource,
				variantIndex, 0, hueIndex))
			{
				colorCount++;
			}
			else
			{
				failures++;
			}
		}
		return failures;
	}

	protected int BuildRainbowAcceptance(
		TW_StaticSmokePaletteDefinition definition,
		notnull Resource swatchResource,
		out int resolvedColorCount,
		out int referenceColorCount,
		out int uniqueResourceCount,
		out int longestBand,
		out float meanErrorDeltaE,
		out float maxErrorDeltaE,
		out float maxAdjacentJumpDeltaE,
		out float referenceMaxAdjacentDeltaE)
	{
		resolvedColorCount = 0;
		referenceColorCount = 0;
		uniqueResourceCount = 0;
		longestBand = 0;
		meanErrorDeltaE = 0;
		maxErrorDeltaE = 0;
		maxAdjacentJumpDeltaE = 0;
		referenceMaxAdjacentDeltaE = 0;

		ref array<int> paletteRgb = {};
		ref array<float> paletteLightness = {};
		ref array<float> paletteGreenRed = {};
		ref array<float> paletteBlueYellow = {};
		if (!BuildDefinitionCatalog(definition, paletteRgb, paletteLightness,
			paletteGreenRed, paletteBlueYellow))
		{
			return 1;
		}

		ref array<int> requestedRgb = {};
		ref array<int> resolvedRgb = {};
		ref array<int> selectedResources = {};
		ref array<int> uniqueResources = {};
		float errorTotal;
		int failures;
		float sectorDegrees = 360.0 / TW_RainbowColor.SAMPLE_COUNT;
		float resolvedInner = Math.Max(m_fRainbowInnerRadius, 0);
		float resolvedOuter = resolvedInner
			+ Math.Max(m_fRainbowResolvedWidth, 0.1);
		float referenceInner = resolvedOuter
			+ Math.Max(m_fRainbowComparisonGap, 0);
		float referenceOuter = referenceInner
			+ Math.Max(m_fRainbowReferenceWidth, 0.05);
		float saturation = Math.Clamp(m_fRainbowSaturation, 0, 1);
		float value = Math.Clamp(m_fRainbowValue, 0, 1);

		for (int sampleIndex = 0; sampleIndex < TW_RainbowColor.SAMPLE_COUNT; sampleIndex++)
		{
			int requestedRed;
			int requestedGreen;
			int requestedBlue;
			TW_RainbowColor.GetRgb255(sampleIndex, saturation, value,
				requestedRed, requestedGreen, requestedBlue);
			float errorSquared;
			int resourceIndex = SelectClosestCatalogColor(requestedRed,
				requestedGreen, requestedBlue, paletteRgb, paletteLightness,
				paletteGreenRed, paletteBlueYellow, errorSquared);
			if (resourceIndex < 0)
			{
				failures++;
				continue;
			}

			int resolvedPacked = paletteRgb[resourceIndex];
			int resolvedRed = (resolvedPacked >> 16) & 0xFF;
			int resolvedGreen = (resolvedPacked >> 8) & 0xFF;
			int resolvedBlue = resolvedPacked & 0xFF;
			requestedRgb.Insert((requestedRed << 16)
				| (requestedGreen << 8) | requestedBlue);
			resolvedRgb.Insert(resolvedPacked);
			selectedResources.Insert(resourceIndex);
			if (uniqueResources.Find(resourceIndex) < 0)
				uniqueResources.Insert(resourceIndex);

			float errorDeltaE = Math.Sqrt(errorSquared) * 100.0;
			errorTotal += errorDeltaE;
			maxErrorDeltaE = Math.Max(maxErrorDeltaE, errorDeltaE);

			// The smoke fixture starts red at +Z and advances clockwise when
			// seen from above. CreateWedgeMesh uses +X as zero, hence 90-angle.
			float centerDegrees = 90.0
				- (m_fRainbowStartAngleDegrees + sampleIndex * sectorDegrees);
			float startDegrees = centerDegrees - sectorDegrees * 0.5;
			float endDegrees = centerDegrees + sectorDegrees * 0.5;
			if (BuildColoredWedge(swatchResource, m_fRainbowCenterX,
				m_fRainbowCenterZ, resolvedInner, resolvedOuter, startDegrees,
				endDegrees, resolvedRed, resolvedGreen, resolvedBlue))
			{
				resolvedColorCount++;
			}
			else
			{
				failures++;
			}
			if (BuildColoredWedge(swatchResource, m_fRainbowCenterX,
				m_fRainbowCenterZ, referenceInner, referenceOuter, startDegrees,
				endDegrees, requestedRed, requestedGreen, requestedBlue))
			{
				referenceColorCount++;
			}
			else
			{
				failures++;
			}
		}

		uniqueResourceCount = uniqueResources.Count();
		if (!requestedRgb.IsEmpty())
			meanErrorDeltaE = errorTotal / requestedRgb.Count();
		longestBand = CalculateLongestCircularBand(selectedResources);
		MeasureAdjacentJumps(requestedRgb, resolvedRgb,
			referenceMaxAdjacentDeltaE, maxAdjacentJumpDeltaE);
		return failures;
	}

	protected bool BuildDefinitionCatalog(
		TW_StaticSmokePaletteDefinition definition,
		notnull array<int> packedRgb,
		notnull array<float> lightnessValues,
		notnull array<float> greenRedValues,
		notnull array<float> blueYellowValues)
	{
		for (int resourceIndex = 0; resourceIndex < definition.GetResourceCount(); resourceIndex++)
		{
			float hueDegrees;
			int saturation;
			int value;
			if (!definition.GetResourceHsv(resourceIndex, hueDegrees,
				saturation, value))
			{
				return false;
			}
			int red;
			int green;
			int blue;
			TW_StaticSmokePalette.CalculateRgb255(hueDegrees, saturation, value,
				red, green, blue);
			float oklabLightness;
			float oklabGreenRed;
			float oklabBlueYellow;
			TW_StaticSmokePalette.ConvertRgb255ToOklab(red, green, blue,
				oklabLightness, oklabGreenRed, oklabBlueYellow);
			packedRgb.Insert((red << 16) | (green << 8) | blue);
			lightnessValues.Insert(oklabLightness);
			greenRedValues.Insert(oklabGreenRed);
			blueYellowValues.Insert(oklabBlueYellow);
		}
		return packedRgb.Count() == definition.GetResourceCount();
	}

	protected int SelectClosestCatalogColor(int red, int green, int blue,
		notnull array<int> packedRgb,
		notnull array<float> lightnessValues,
		notnull array<float> greenRedValues,
		notnull array<float> blueYellowValues,
		out float bestDistanceSquared)
	{
		float requestedLightness;
		float requestedGreenRed;
		float requestedBlueYellow;
		TW_StaticSmokePalette.ConvertRgb255ToOklab(red, green, blue,
			requestedLightness, requestedGreenRed, requestedBlueYellow);
		int bestIndex = -1;
		bestDistanceSquared = 1000.0;
		for (int index = 0; index < packedRgb.Count(); index++)
		{
			float deltaLightness = requestedLightness - lightnessValues[index];
			float deltaGreenRed = requestedGreenRed - greenRedValues[index];
			float deltaBlueYellow = requestedBlueYellow - blueYellowValues[index];
			float distanceSquared = deltaLightness * deltaLightness
				+ deltaGreenRed * deltaGreenRed
				+ deltaBlueYellow * deltaBlueYellow;
			if (distanceSquared >= bestDistanceSquared)
				continue;
			bestIndex = index;
			bestDistanceSquared = distanceSquared;
		}
		return bestIndex;
	}

	protected int CalculateLongestCircularBand(notnull array<int> selections)
	{
		if (selections.IsEmpty())
			return 0;
		int longest = 1;
		int current = 1;
		for (int index = 1; index < selections.Count(); index++)
		{
			if (selections[index] == selections[index - 1])
				current++;
			else
				current = 1;
			longest = Math.Max(longest, current);
		}
		if (selections[0] != selections[selections.Count() - 1]
			|| longest == selections.Count())
		{
			return longest;
		}

		int prefix = 1;
		while (prefix < selections.Count()
			&& selections[prefix] == selections[0])
		{
			prefix++;
		}
		int suffix = 1;
		int suffixIndex = selections.Count() - 2;
		while (suffixIndex >= 0
			&& selections[suffixIndex] == selections[0])
		{
			suffix++;
			suffixIndex--;
		}
		return Math.Max(longest, prefix + suffix);
	}

	protected void MeasureAdjacentJumps(notnull array<int> requestedRgb,
		notnull array<int> resolvedRgb, out float referenceMaximum,
		out float resolvedMaximum)
	{
		referenceMaximum = 0;
		resolvedMaximum = 0;
		if (requestedRgb.Count() != resolvedRgb.Count()
			|| requestedRgb.Count() < 2)
		{
			return;
		}
		for (int index = 0; index < requestedRgb.Count(); index++)
		{
			int nextIndex = (index + 1) % requestedRgb.Count();
			int requested = requestedRgb[index];
			int requestedNext = requestedRgb[nextIndex];
			int resolved = resolvedRgb[index];
			int resolvedNext = resolvedRgb[nextIndex];
			float referenceJump = TW_StaticSmokePalette.CalculateOklabDistance100(
				(requested >> 16) & 0xFF, (requested >> 8) & 0xFF,
				requested & 0xFF, (requestedNext >> 16) & 0xFF,
				(requestedNext >> 8) & 0xFF, requestedNext & 0xFF);
			float resolvedJump = TW_StaticSmokePalette.CalculateOklabDistance100(
				(resolved >> 16) & 0xFF, (resolved >> 8) & 0xFF,
				resolved & 0xFF, (resolvedNext >> 16) & 0xFF,
				(resolvedNext >> 8) & 0xFF, resolvedNext & 0xFF);
			referenceMaximum = Math.Max(referenceMaximum, referenceJump);
			resolvedMaximum = Math.Max(resolvedMaximum, resolvedJump);
		}
	}

	protected bool BuildColoredWedge(notnull Resource swatchResource,
		float centerX, float centerZ, float innerRadius, float outerRadius,
		float startDegrees, float endDegrees, int red, int green, int blue)
	{
		IEntity swatch = SpawnSwatch(swatchResource);
		if (!swatch)
			return false;
		Resource mesh = CreateWedgeMesh(swatch, centerX, centerZ, innerRadius,
			outerRadius, startDegrees, endDegrees);
		if (!mesh || !mesh.IsValid()
			|| !ApplySwatchColor(swatch, red, green, blue))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(swatch);
			return false;
		}
		m_aSwatches.Insert(swatch);
		m_aMeshes.Insert(mesh);
		return true;
	}

	protected int FindNearestVariant(TW_StaticSmokePaletteDefinition definition,
		int targetSaturation, int targetValue, out int selectedSaturation,
		out int selectedValue)
	{
		selectedSaturation = -1;
		selectedValue = -1;
		int bestVariant = -1;
		int bestDistance = 2147483647;
		for (int variantIndex = 0; variantIndex < definition.GetVariantCount(); variantIndex++)
		{
			int saturation;
			int value;
			if (!definition.GetVariant(variantIndex, saturation, value))
				continue;
			int saturationDistance = saturation - targetSaturation;
			int valueDistance = value - targetValue;
			int distance = saturationDistance * saturationDistance
				+ valueDistance * valueDistance;
			if (distance >= bestDistance)
				continue;
			bestDistance = distance;
			bestVariant = variantIndex;
			selectedSaturation = saturation;
			selectedValue = value;
		}
		return bestVariant;
	}

	protected bool BuildWheelSwatch(TW_StaticSmokePaletteDefinition definition,
		notnull Resource swatchResource, int variantIndex, int ringIndex, int hueIndex)
	{
		int saturation;
		int value;
		if (!definition.GetVariant(variantIndex, saturation, value))
			return false;

		int hueCount = definition.GetVariantHueCount(variantIndex);
		if (hueCount < 3 || hueIndex < 0 || hueIndex >= hueCount)
			return false;
		float sectorDegrees = 360.0 / hueCount;
		float gapDegrees = Math.Min(Math.Max(m_fAngularGapDegrees, 0),
			sectorDegrees * 0.8);
		// Center each wedge on the hue it represents. Previously the sample sat
		// on the leading edge of its wedge, rotating the visual wheel by half a
		// sector and making neighboring transitions look inconsistent.
		float hueDegrees = definition.GetVariantHueDegrees(variantIndex, hueIndex);
		float startDegrees = hueDegrees - sectorDegrees * 0.5
			+ gapDegrees * 0.5;
		float endDegrees = hueDegrees + sectorDegrees * 0.5
			- gapDegrees * 0.5;
		float innerRadius = Math.Max(m_fInnerRadius, 0)
			+ ringIndex * Math.Max(m_fRingWidth, 0.05);
		float outerRadius = innerRadius + Math.Max(m_fRingWidth - m_fRadialGap, 0.02);

		IEntity swatch = SpawnSwatch(swatchResource);
		if (!swatch)
			return false;
		Resource mesh = CreateWedgeMesh(swatch, m_fWheelCenterX,
			m_fWheelCenterZ, innerRadius, outerRadius, startDegrees, endDegrees);
		if (!mesh || !mesh.IsValid())
		{
			SCR_EntityHelper.DeleteEntityAndChildren(swatch);
			return false;
		}

		int red;
		int green;
		int blue;
		TW_StaticSmokePalette.CalculateRgb255(hueDegrees, saturation, value,
			red, green, blue);
		if (!ApplySwatchColor(swatch, red, green, blue))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(swatch);
			return false;
		}
		m_aSwatches.Insert(swatch);
		m_aMeshes.Insert(mesh);
		return true;
	}

	protected bool BuildPaletteRectangle(TW_StaticSmokePaletteDefinition definition,
		notnull Resource swatchResource, float targetHueDegrees, int variantIndex,
		float minimumX, float maximumX, float minimumZ, float maximumZ,
		float height)
	{
		int saturation;
		int value;
		if (!definition.GetVariant(variantIndex, saturation, value))
			return false;
		int red;
		int green;
		int blue;
		float authoredHueDegrees = definition.GetNearestVariantHueDegrees(
			variantIndex, targetHueDegrees);
		if (authoredHueDegrees < 0)
			return false;
		TW_StaticSmokePalette.CalculateRgb255(authoredHueDegrees,
			saturation, value, red, green, blue);
		return BuildSolidRectangle(swatchResource, minimumX, maximumX,
			minimumZ, maximumZ, height, red, green, blue);
	}

	protected bool BuildNeutralRectangle(TW_StaticSmokePaletteDefinition definition,
		notnull Resource swatchResource, int neutralIndex,
		float minimumX, float maximumX, float minimumZ, float maximumZ,
		float height)
	{
		int value = definition.GetNeutralValuePercent(neutralIndex);
		if (value < 0)
			return false;
		int red;
		int green;
		int blue;
		TW_StaticSmokePalette.CalculateRgb255(0, 0, value, red, green, blue);
		return BuildSolidRectangle(swatchResource, minimumX, maximumX,
			minimumZ, maximumZ, height, red, green, blue);
	}

	protected bool BuildSolidRectangle(notnull Resource swatchResource,
		float minimumX, float maximumX, float minimumZ, float maximumZ,
		float height, int red, int green, int blue)
	{
		IEntity swatch = SpawnSwatch(swatchResource);
		if (!swatch)
			return false;
		Resource mesh = CreateRectangleMesh(swatch, minimumX, maximumX,
			minimumZ, maximumZ, height);
		if (!mesh || !mesh.IsValid()
			|| !ApplySwatchColor(swatch, red, green, blue))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(swatch);
			return false;
		}
		m_aSwatches.Insert(swatch);
		m_aMeshes.Insert(mesh);
		return true;
	}

	protected bool ApplySwatchColor(IEntity swatch, int red, int green, int blue)
	{
		ParametricMaterialInstanceComponent materialInstance =
			ParametricMaterialInstanceComponent.Cast(
				swatch.FindComponent(ParametricMaterialInstanceComponent));
		if (!materialInstance)
			return false;
		materialInstance.SetColor(Color.FromRGBA(red, green, blue, 255).PackToInt());
		return true;
	}

	protected IEntity SpawnSwatch(notnull Resource swatchResource)
	{
		vector transform[4];
		m_Owner.GetTransform(transform);
		vector origin = transform[3];
		origin[1] = m_Owner.GetWorld().GetSurfaceY(origin[0], origin[2]);
		transform[3] = origin;
		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.TransformMode = ETransformMode.WORLD;
		spawnParams.Transform = transform;
		return GetGame().SpawnEntityPrefabLocal(swatchResource,
			m_Owner.GetWorld(), spawnParams);
	}

	protected bool BuildFloor(notnull Resource swatchResource)
	{
		m_Floor = SpawnSwatch(swatchResource);
		if (!m_Floor)
			return false;

		float halfExtent = Math.Max(m_fFloorHalfExtent, 1);
		float floorHeight = Math.Max(m_fFloorHeight, 0.001);
		m_aWedgeVertices[0] = Vector(-halfExtent, floorHeight, -halfExtent);
		m_aWedgeVertices[1] = Vector(halfExtent, floorHeight, -halfExtent);
		m_aWedgeVertices[2] = Vector(halfExtent, floorHeight, halfExtent);
		m_aWedgeVertices[3] = Vector(-halfExtent, floorHeight, halfExtent);
		m_aWedgeTextureCoordinates[0] = 0;
		m_aWedgeTextureCoordinates[1] = 0;
		m_aWedgeTextureCoordinates[2] = 1;
		m_aWedgeTextureCoordinates[3] = 0;
		m_aWedgeTextureCoordinates[4] = 1;
		m_aWedgeTextureCoordinates[5] = 1;
		m_aWedgeTextureCoordinates[6] = 0;
		m_aWedgeTextureCoordinates[7] = 1;
		m_aWedgeIndices[0] = 0;
		m_aWedgeIndices[1] = 2;
		m_aWedgeIndices[2] = 1;
		m_aWedgeIndices[3] = 0;
		m_aWedgeIndices[4] = 3;
		m_aWedgeIndices[5] = 2;
		m_aWedgeIndices[6] = 0;
		m_aWedgeIndices[7] = 1;
		m_aWedgeIndices[8] = 2;
		m_aWedgeIndices[9] = 0;
		m_aWedgeIndices[10] = 2;
		m_aWedgeIndices[11] = 3;

		int surfaceVertexCounts[1];
		surfaceVertexCounts[0] = 4;
		int surfaceIndexCounts[1];
		surfaceIndexCounts[0] = 12;
		string materials[1];
		materials[0] = m_rSwatchMaterial;
		m_FloorMesh = MeshObject.Create(1, surfaceVertexCounts,
			surfaceIndexCounts, materials, MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!m_FloorMesh || !m_FloorMesh.IsValid())
			return ClearFailedFloor();

		MeshObject meshObject = m_FloorMesh.GetResource().ToMeshObject();
		if (!meshObject)
			return ClearFailedFloor();
		meshObject.UpdateVerts(0, m_aWedgeVertices,
			m_aWedgeTextureCoordinates);
		meshObject.UpdateIndices(0, m_aWedgeIndices);
		m_Floor.SetObject(meshObject, "");
		if (m_Floor.GetVObject())
			m_Floor.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		m_Floor.SetFlags(EntityFlags.UPDATE_LINK);
		m_Floor.Update();

		ParametricMaterialInstanceComponent materialInstance =
			ParametricMaterialInstanceComponent.Cast(
				m_Floor.FindComponent(ParametricMaterialInstanceComponent));
		if (!materialInstance)
			return ClearFailedFloor();
		materialInstance.SetColor(Color.FromRGBA(255, 255, 255, 255).PackToInt());
		return true;
	}

	protected bool ClearFailedFloor()
	{
		if (m_Floor && !m_Floor.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(m_Floor);
		m_Floor = null;
		m_FloorMesh = null;
		return false;
	}

	protected void LogVisibilityCheck()
	{
		if (m_aSwatches.IsEmpty() || !m_aSwatches[0])
			return;

		vector ownerOrigin = m_Owner.GetOrigin();
		float surfaceY = m_Owner.GetWorld().GetSurfaceY(
			ownerOrigin[0], ownerOrigin[2]);
		vector boundsMinimum;
		vector boundsMaximum;
		m_aSwatches[0].GetWorldBounds(boundsMinimum, boundsMaximum);
		bool visibleAboveSurface = boundsMaximum[1] > surfaceY;
		LogLevel level = LogLevel.NORMAL;
		if (!visibleAboveSurface)
			level = LogLevel.ERROR;
		PrintFormat("TW_PALETTE_VIEWS event=visibility_check surfaceY=%1 boundsMin=%2 boundsMax=%3 visibleAboveSurface=%4",
			surfaceY, boundsMinimum, boundsMaximum, visibleAboveSurface,
			level: level);
	}

	protected Resource CreateRectangleMesh(IEntity swatch, float minimumX,
		float maximumX, float minimumZ, float maximumZ, float height)
	{
		m_aWedgeVertices[0] = Vector(minimumX, height, minimumZ);
		m_aWedgeVertices[1] = Vector(maximumX, height, minimumZ);
		m_aWedgeVertices[2] = Vector(maximumX, height, maximumZ);
		m_aWedgeVertices[3] = Vector(minimumX, height, maximumZ);
		m_aWedgeTextureCoordinates[0] = 0;
		m_aWedgeTextureCoordinates[1] = 0;
		m_aWedgeTextureCoordinates[2] = 1;
		m_aWedgeTextureCoordinates[3] = 0;
		m_aWedgeTextureCoordinates[4] = 1;
		m_aWedgeTextureCoordinates[5] = 1;
		m_aWedgeTextureCoordinates[6] = 0;
		m_aWedgeTextureCoordinates[7] = 1;
		m_aWedgeIndices[0] = 0;
		m_aWedgeIndices[1] = 2;
		m_aWedgeIndices[2] = 1;
		m_aWedgeIndices[3] = 0;
		m_aWedgeIndices[4] = 3;
		m_aWedgeIndices[5] = 2;
		m_aWedgeIndices[6] = 0;
		m_aWedgeIndices[7] = 1;
		m_aWedgeIndices[8] = 2;
		m_aWedgeIndices[9] = 0;
		m_aWedgeIndices[10] = 2;
		m_aWedgeIndices[11] = 3;

		int surfaceVertexCounts[1];
		surfaceVertexCounts[0] = 4;
		int surfaceIndexCounts[1];
		surfaceIndexCounts[0] = 12;
		string materials[1];
		materials[0] = m_rSwatchMaterial;
		Resource meshResource = MeshObject.Create(1, surfaceVertexCounts,
			surfaceIndexCounts, materials, MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!meshResource || !meshResource.IsValid())
			return null;
		MeshObject meshObject = meshResource.GetResource().ToMeshObject();
		if (!meshObject)
			return null;
		meshObject.UpdateVerts(0, m_aWedgeVertices,
			m_aWedgeTextureCoordinates);
		meshObject.UpdateIndices(0, m_aWedgeIndices);
		swatch.SetObject(meshObject, "");
		if (swatch.GetVObject())
			swatch.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		swatch.SetFlags(EntityFlags.UPDATE_LINK);
		swatch.Update();
		return meshResource;
	}

	protected Resource CreateWedgeMesh(IEntity swatch, float centerX,
		float centerZ, float innerRadius, float outerRadius,
		float startDegrees, float endDegrees)
	{
		int segmentCount = Math.Max(Math.Ceil((endDegrees - startDegrees)
			/ MAX_ARC_SEGMENT_DEGREES), 1);
		int vertexCount = (segmentCount + 1) * 2;
		int indexCount = segmentCount * 12;
		for (int point = 0; point <= segmentCount; point++)
		{
			float fraction = point / (float)segmentCount;
			float radians = Math.Lerp(startDegrees, endDegrees, fraction) * Math.DEG2RAD;
			float cosine = Math.Cos(radians);
			float sine = Math.Sin(radians);
			m_aWedgeVertices[point * 2] = Vector(centerX + cosine * innerRadius,
				m_fHeight, centerZ + sine * innerRadius);
			m_aWedgeVertices[point * 2 + 1] = Vector(
				centerX + cosine * outerRadius, m_fHeight,
				centerZ + sine * outerRadius);
			int textureOffset = point * 4;
			m_aWedgeTextureCoordinates[textureOffset] = fraction;
			m_aWedgeTextureCoordinates[textureOffset + 1] = 0;
			m_aWedgeTextureCoordinates[textureOffset + 2] = fraction;
			m_aWedgeTextureCoordinates[textureOffset + 3] = 1;
		}

		for (int segment = 0; segment < segmentCount; segment++)
		{
			int innerStart = segment * 2;
			int outerStart = innerStart + 1;
			int innerEnd = innerStart + 2;
			int outerEnd = innerStart + 3;
			int offset = segment * 12;
			// Both windings make the wheel legible from above and below without
			// relying on material culling behavior.
			m_aWedgeIndices[offset] = innerStart;
			m_aWedgeIndices[offset + 1] = outerEnd;
			m_aWedgeIndices[offset + 2] = outerStart;
			m_aWedgeIndices[offset + 3] = innerStart;
			m_aWedgeIndices[offset + 4] = innerEnd;
			m_aWedgeIndices[offset + 5] = outerEnd;
			m_aWedgeIndices[offset + 6] = innerStart;
			m_aWedgeIndices[offset + 7] = outerStart;
			m_aWedgeIndices[offset + 8] = outerEnd;
			m_aWedgeIndices[offset + 9] = innerStart;
			m_aWedgeIndices[offset + 10] = outerEnd;
			m_aWedgeIndices[offset + 11] = innerEnd;
		}

		int surfaceVertexCounts[1];
		surfaceVertexCounts[0] = vertexCount;
		int surfaceIndexCounts[1];
		surfaceIndexCounts[0] = indexCount;
		string materials[1];
		materials[0] = m_rSwatchMaterial;
		Resource meshResource = MeshObject.Create(1, surfaceVertexCounts,
			surfaceIndexCounts, materials, MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!meshResource || !meshResource.IsValid())
			return null;
		MeshObject meshObject = meshResource.GetResource().ToMeshObject();
		if (!meshObject)
			return null;
		meshObject.UpdateVerts(0, m_aWedgeVertices,
			m_aWedgeTextureCoordinates);
		meshObject.UpdateIndices(0, m_aWedgeIndices);
		swatch.SetObject(meshObject, "");
		if (swatch.GetVObject())
			swatch.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		swatch.SetFlags(EntityFlags.UPDATE_LINK);
		swatch.Update();
		return meshResource;
	}

	protected void ClearViews()
	{
		if (m_Floor && !m_Floor.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(m_Floor);
		m_Floor = null;
		m_FloorMesh = null;
		foreach (IEntity swatch : m_aSwatches)
		{
			if (swatch && !swatch.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(swatch);
		}
		m_aSwatches.Clear();
		m_aMeshes.Clear();
	}
}
