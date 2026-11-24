// Hue always covers the full circle. These bounds restrict final eight-bit RGB.
[BaseContainerProps()]
class TW_IdentityColorSettings
{
	[Attribute("0.0", UIWidgets.Slider, "Lowest allowed saturation. Zero includes neutral greys.", "0 1 0.01", category: "Tasty Wax/Identity Colors")]
	float SaturationMinimum;

	[Attribute("1.0", UIWidgets.Slider, "Highest allowed saturation.", "0 1 0.01", category: "Tasty Wax/Identity Colors")]
	float SaturationMaximum;

	[Attribute("0.0", UIWidgets.Slider, "Lowest allowed brightness. Zero includes black.", "0 1 0.01", category: "Tasty Wax/Identity Colors")]
	float BrightnessMinimum;

	[Attribute("1.0", UIWidgets.Slider, "Highest allowed brightness.", "0 1 0.01", category: "Tasty Wax/Identity Colors")]
	float BrightnessMaximum;

	// Attribute defaults apply to deserialization, not script construction.
	static TW_IdentityColorSettings CreateDefaults()
	{
		TW_IdentityColorSettings settings = new TW_IdentityColorSettings();
		settings.SaturationMinimum = 0.0;
		settings.SaturationMaximum = 1.0;
		settings.BrightnessMinimum = 0.0;
		settings.BrightnessMaximum = 1.0;
		return settings;
	}

	bool Validate(out string rejectionReason)
	{
		rejectionReason = "";
		if (!IsNormalized(SaturationMinimum) || !IsNormalized(SaturationMaximum))
			rejectionReason = "saturation bounds must be within 0.0..1.0";
		else if (!IsNormalized(BrightnessMinimum) || !IsNormalized(BrightnessMaximum))
			rejectionReason = "brightness bounds must be within 0.0..1.0";
		else if (SaturationMinimum > SaturationMaximum)
			rejectionReason = "saturation minimum cannot exceed saturation maximum";
		else if (BrightnessMinimum > BrightnessMaximum)
			rejectionReason = "brightness minimum cannot exceed brightness maximum";
		return rejectionReason.IsEmpty();
	}

	protected static bool IsNormalized(float value)
	{
		return value >= 0.0 && value <= 1.0;
	}
}
