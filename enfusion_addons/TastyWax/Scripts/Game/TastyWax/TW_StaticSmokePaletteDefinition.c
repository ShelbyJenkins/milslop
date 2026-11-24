[BaseContainerProps()]
class TW_StaticSmokePaletteValue
{
	[Attribute("50", UIWidgets.EditBox, "HSV value/brightness percentage.", "0 100 1")]
	protected int m_iValuePercent;

	[Attribute("0", UIWidgets.EditBox, "Hue samples generated for this chromatic value variant. Zero inherits the palette base hue count; ignored by standalone neutrals.", "0 360 1")]
	protected int m_iHueCount;

	int GetValuePercent() { return m_iValuePercent; }
	void SetValuePercent(int value) { m_iValuePercent = Math.Clamp(value, 0, 100); }
	int GetHueCount() { return m_iHueCount; }
	void SetHueCount(int value) { m_iHueCount = Math.Clamp(value, 0, 360); }
}

[BaseContainerProps()]
class TW_StaticSmokePaletteSaturationStep
{
	[Attribute("100", UIWidgets.EditBox, "HSV saturation percentage.", "0 100 1")]
	protected int m_iSaturationPercent;

	[Attribute("", UIWidgets.Object, "Ordered HSV value/brightness variants generated at this saturation step.")]
	protected ref array<ref TW_StaticSmokePaletteValue> m_aValueValues;

	int GetSaturationPercent() { return m_iSaturationPercent; }
	void SetSaturationPercent(int value) { m_iSaturationPercent = Math.Clamp(value, 0, 100); }

	int GetValueCount()
	{
		if (!m_aValueValues)
			return 0;
		return m_aValueValues.Count();
	}

	int GetValuePercent(int index)
	{
		if (!m_aValueValues || index < 0 || index >= m_aValueValues.Count()
			|| !m_aValueValues[index])
			return -1;
		return m_aValueValues[index].GetValuePercent();
	}

	int GetHueCount(int index)
	{
		if (!m_aValueValues || index < 0 || index >= m_aValueValues.Count()
			|| !m_aValueValues[index])
		{
			return -1;
		}
		return m_aValueValues[index].GetHueCount();
	}

	void ClearValueValues()
	{
		if (!m_aValueValues)
			m_aValueValues = {};
		else
			m_aValueValues.Clear();
	}

	void AddValuePercent(int value)
	{
		if (!m_aValueValues)
			m_aValueValues = {};
		TW_StaticSmokePaletteValue paletteValue = new TW_StaticSmokePaletteValue();
		paletteValue.SetValuePercent(value);
		m_aValueValues.Insert(paletteValue);
	}

	void AddValueVariant(int value, int hueCount)
	{
		if (!m_aValueValues)
			m_aValueValues = {};
		TW_StaticSmokePaletteValue paletteValue = new TW_StaticSmokePaletteValue();
		paletteValue.SetValuePercent(value);
		paletteValue.SetHueCount(hueCount);
		m_aValueValues.Insert(paletteValue);
	}
}

[BaseContainerProps(configRoot: true)]
class TW_StaticSmokePaletteDefinition
{
	static const int MAX_HUE_COUNT = 360;
	static const int MAX_SATURATION_STEP_COUNT = 32;
	static const int MAX_VARIANT_COUNT = 128;
	// Every palette member becomes a generated PTC for every opted-in master.
	// Keep this product-level ceiling explicit and validated at the source.
	static const int MAX_RESOURCE_COUNT = 720;

	[Attribute("24", UIWidgets.EditBox, "Base and maximum number of evenly spaced HSV hue samples. Each chromatic value variant may inherit or reduce this count.", "3 360 1")]
	protected int m_iHueCount;

	[Attribute("", UIWidgets.Object, "Ordered HSV saturation bands. Each band owns its ordered value/brightness variants.")]
	protected ref array<ref TW_StaticSmokePaletteSaturationStep> m_aSaturationSteps;

	[Attribute("", UIWidgets.Object, "Ordered achromatic value/brightness entries. These generate once, not once per hue.")]
	protected ref array<ref TW_StaticSmokePaletteValue> m_aNeutralValueValues;

	static TW_StaticSmokePaletteDefinition Load(ResourceName resourceName,
		out string reason)
	{
		reason = "unknown";
		if (resourceName.IsEmpty())
		{
			reason = "empty_resource";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		Resource resource = Resource.Load(resourceName);
		if (!resource || !resource.IsValid())
		{
			reason = "resource_load";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		BaseResourceObject resourceObject = resource.GetResource();
		if (!resourceObject)
		{
			reason = "resource_object";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		BaseContainer container = resourceObject.ToBaseContainer();
		if (!container)
		{
			reason = "base_container";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		TW_StaticSmokePaletteDefinition definition =
			TW_StaticSmokePaletteDefinition.Cast(
				BaseContainerTools.CreateInstanceFromContainer(container)
			);
		if (!definition)
		{
			reason = "typed_instance";
			LogLoadFailure(resourceName, reason);
			return null;
		}

		string validationReason;
		if (!definition.Validate(validationReason))
		{
			reason = "validation_" + validationReason;
			LogLoadFailure(resourceName, reason);
			return null;
		}
		reason = "";
		return definition;
	}

	protected static void LogLoadFailure(ResourceName resourceName, string stage)
	{
		PrintFormat(
			"TW_STATIC_PALETTE_DEFINITION event=load_failed stage=%1 resource=%2",
			stage,
			resourceName,
			level: LogLevel.ERROR
		);
	}

	int GetHueCount() { return m_iHueCount; }
	void SetHueCount(int value) { m_iHueCount = Math.Clamp(value, 3, MAX_HUE_COUNT); }

	float GetHueDegrees(int hueIndex)
	{
		return CalculateHueDegrees(hueIndex, m_iHueCount);
	}

	static float CalculateHueDegrees(int hueIndex, int hueCount)
	{
		if (hueCount <= 0 || hueIndex < 0 || hueIndex >= hueCount)
			return -1;
		return 360.0 * hueIndex / hueCount;
	}

	int GetSaturationStepCount()
	{
		if (!m_aSaturationSteps)
			return 0;
		return m_aSaturationSteps.Count();
	}

	TW_StaticSmokePaletteSaturationStep GetSaturationStep(int index)
	{
		if (!m_aSaturationSteps || index < 0 || index >= m_aSaturationSteps.Count())
			return null;
		return m_aSaturationSteps[index];
	}

	int GetVariantCount()
	{
		int count;
		if (!m_aSaturationSteps)
			return count;
		foreach (TW_StaticSmokePaletteSaturationStep step : m_aSaturationSteps)
		{
			if (step)
				count += step.GetValueCount();
		}
		return count;
	}

	int GetVariantHueCount(int variantIndex)
	{
		if (variantIndex < 0 || !m_aSaturationSteps)
			return -1;
		int offset;
		foreach (TW_StaticSmokePaletteSaturationStep step : m_aSaturationSteps)
		{
			if (!step)
				return -1;
			int nextOffset = offset + step.GetValueCount();
			if (variantIndex < nextOffset)
			{
				int authoredCount = step.GetHueCount(variantIndex - offset);
				if (authoredCount == 0)
					return m_iHueCount;
				return authoredCount;
			}
			offset = nextOffset;
		}
		return -1;
	}

	float GetVariantHueDegrees(int variantIndex, int hueIndex)
	{
		return CalculateHueDegrees(hueIndex, GetVariantHueCount(variantIndex));
	}

	float GetNearestVariantHueDegrees(int variantIndex, float targetHueDegrees)
	{
		int hueCount = GetVariantHueCount(variantIndex);
		if (hueCount < 1)
			return -1;
		float wrapped = targetHueDegrees
			- Math.Floor(targetHueDegrees / 360.0) * 360.0;
		int hueIndex = (int)Math.Round(wrapped * hueCount / 360.0);
		hueIndex = hueIndex % hueCount;
		if (hueIndex < 0)
			hueIndex += hueCount;
		return CalculateHueDegrees(hueIndex, hueCount);
	}

	int GetNeutralCount()
	{
		if (!m_aNeutralValueValues)
			return 0;
		return m_aNeutralValueValues.Count();
	}

	int GetNeutralValuePercent(int index)
	{
		if (!m_aNeutralValueValues || index < 0
			|| index >= m_aNeutralValueValues.Count()
			|| !m_aNeutralValueValues[index])
		{
			return -1;
		}
		return m_aNeutralValueValues[index].GetValuePercent();
	}

	int GetChromaticResourceCount()
	{
		int count;
		for (int variantIndex = 0; variantIndex < GetVariantCount(); variantIndex++)
			count += GetVariantHueCount(variantIndex);
		return count;
	}

	int GetResourceCount()
	{
		return GetChromaticResourceCount() + GetNeutralCount();
	}

	bool IsNeutralResourceIndex(int resourceIndex)
	{
		return resourceIndex >= GetChromaticResourceCount()
			&& resourceIndex < GetResourceCount();
	}

	int GetHueIndexForResource(int resourceIndex)
	{
		if (resourceIndex < 0 || resourceIndex >= GetChromaticResourceCount())
			return -1;
		int offset;
		for (int variantIndex = 0; variantIndex < GetVariantCount(); variantIndex++)
		{
			int hueCount = GetVariantHueCount(variantIndex);
			if (resourceIndex < offset + hueCount)
				return resourceIndex - offset;
			offset += hueCount;
		}
		return -1;
	}

	int GetVariantIndexForResource(int resourceIndex)
	{
		if (resourceIndex < 0 || resourceIndex >= GetChromaticResourceCount())
			return -1;
		int offset;
		for (int variantIndex = 0; variantIndex < GetVariantCount(); variantIndex++)
		{
			int hueCount = GetVariantHueCount(variantIndex);
			if (resourceIndex < offset + hueCount)
				return variantIndex;
			offset += hueCount;
		}
		return -1;
	}

	int GetResourceIndex(int variantIndex, int hueIndex)
	{
		int hueCount = GetVariantHueCount(variantIndex);
		if (hueCount < 1 || hueIndex < 0 || hueIndex >= hueCount)
			return -1;
		int offset;
		for (int priorVariant = 0; priorVariant < variantIndex; priorVariant++)
			offset += GetVariantHueCount(priorVariant);
		return offset + hueIndex;
	}

	bool GetResourceHsv(int resourceIndex, out float hueDegrees,
		out int saturationPercent, out int valuePercent)
	{
		hueDegrees = -1;
		saturationPercent = -1;
		valuePercent = -1;
		if (resourceIndex < 0 || resourceIndex >= GetResourceCount())
			return false;

		int chromaticCount = GetChromaticResourceCount();
		if (resourceIndex >= chromaticCount)
		{
			hueDegrees = 0;
			saturationPercent = 0;
			valuePercent = GetNeutralValuePercent(resourceIndex - chromaticCount);
			return valuePercent >= 0;
		}

		int variantIndex = GetVariantIndexForResource(resourceIndex);
		int hueIndex = GetHueIndexForResource(resourceIndex);
		if (variantIndex < 0 || hueIndex < 0)
			return false;
		hueDegrees = GetVariantHueDegrees(variantIndex, hueIndex);
		return GetVariant(variantIndex, saturationPercent, valuePercent);
	}

	bool GetVariant(int variantIndex, out int saturationPercent,
		out int valuePercent)
	{
		saturationPercent = -1;
		valuePercent = -1;
		if (variantIndex < 0 || !m_aSaturationSteps)
			return false;
		int offset;
		foreach (TW_StaticSmokePaletteSaturationStep step : m_aSaturationSteps)
		{
			if (!step)
				return false;
			int nextOffset = offset + step.GetValueCount();
			if (variantIndex < nextOffset)
			{
				saturationPercent = step.GetSaturationPercent();
				valuePercent = step.GetValuePercent(variantIndex - offset);
				return valuePercent >= 0;
			}
			offset = nextOffset;
		}
		return false;
	}

	void ClearSaturationSteps()
	{
		if (!m_aSaturationSteps)
			m_aSaturationSteps = {};
		else
			m_aSaturationSteps.Clear();
	}

	TW_StaticSmokePaletteSaturationStep AddSaturationStep(int saturationPercent)
	{
		if (!m_aSaturationSteps)
			m_aSaturationSteps = {};
		TW_StaticSmokePaletteSaturationStep step = new TW_StaticSmokePaletteSaturationStep();
		step.SetSaturationPercent(saturationPercent);
		m_aSaturationSteps.Insert(step);
		return step;
	}

	void ClearNeutralValues()
	{
		if (!m_aNeutralValueValues)
			m_aNeutralValueValues = {};
		else
			m_aNeutralValueValues.Clear();
	}

	void AddNeutralValuePercent(int value)
	{
		if (!m_aNeutralValueValues)
			m_aNeutralValueValues = {};
		TW_StaticSmokePaletteValue paletteValue = new TW_StaticSmokePaletteValue();
		paletteValue.SetValuePercent(value);
		m_aNeutralValueValues.Insert(paletteValue);
	}

	bool Validate(out string reason)
	{
		reason = "";
		if (m_iHueCount < 3 || m_iHueCount > MAX_HUE_COUNT)
		{
			reason = "hue_count";
			return false;
		}
		int stepCount = GetSaturationStepCount();
		if (stepCount < 1 || stepCount > MAX_SATURATION_STEP_COUNT)
		{
			reason = "saturation_step_count";
			return false;
		}
		int variantCount;
		bool baseHueCountUsed;
		for (int stepIndex = 0; stepIndex < stepCount; stepIndex++)
		{
			TW_StaticSmokePaletteSaturationStep step = m_aSaturationSteps[stepIndex];
			if (!step || step.GetSaturationPercent() < 0
				|| step.GetSaturationPercent() > 100 || step.GetValueCount() < 1)
			{
				reason = "saturation_step";
				return false;
			}
			for (int priorStep = 0; priorStep < stepIndex; priorStep++)
			{
				if (m_aSaturationSteps[priorStep]
					&& m_aSaturationSteps[priorStep].GetSaturationPercent()
					== step.GetSaturationPercent())
				{
					reason = "duplicate_saturation";
					return false;
				}
			}
			for (int valueIndex = 0; valueIndex < step.GetValueCount(); valueIndex++)
			{
				int value = step.GetValuePercent(valueIndex);
				if (value < 0 || value > 100)
				{
					reason = "value_range";
					return false;
				}
				for (int priorValue = 0; priorValue < valueIndex; priorValue++)
				{
					if (step.GetValuePercent(priorValue) == value)
					{
						reason = "duplicate_value";
						return false;
					}
				}
				int authoredHueCount = step.GetHueCount(valueIndex);
				int resolvedHueCount = authoredHueCount;
				if (resolvedHueCount == 0)
					resolvedHueCount = m_iHueCount;
				if (resolvedHueCount < 3 || resolvedHueCount > m_iHueCount
					|| resolvedHueCount > MAX_HUE_COUNT)
				{
					reason = "variant_hue_count";
					return false;
				}
				if (resolvedHueCount == m_iHueCount)
					baseHueCountUsed = true;
			}
			variantCount += step.GetValueCount();
		}
		for (int neutralIndex = 0; neutralIndex < GetNeutralCount(); neutralIndex++)
		{
			int neutralValue = GetNeutralValuePercent(neutralIndex);
			if (neutralValue < 0 || neutralValue > 100)
			{
				reason = "neutral_value_range";
				return false;
			}
			for (int priorNeutral = 0; priorNeutral < neutralIndex; priorNeutral++)
			{
				if (GetNeutralValuePercent(priorNeutral) == neutralValue)
				{
					reason = "duplicate_neutral_value";
					return false;
				}
			}
		}
		if (!baseHueCountUsed)
		{
			reason = "base_hue_count_unused";
			return false;
		}
		if (variantCount > MAX_VARIANT_COUNT
			|| GetResourceCount() > MAX_RESOURCE_COUNT)
		{
			reason = "resource_ceiling";
			return false;
		}
		return true;
	}
}
