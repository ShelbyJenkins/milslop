// The stock regeneration screen effect owns the same chromatic-aberration
// material used by morphine. Its material reads these private static script
// values directly, so installing the material alone produces no visible
// effect. A modded class may access private members of the original class.

modded class SCR_RegenerationScreenEffect
{
	protected static const float RV_CHROM_ABER_MAX_POWER = 0.05;

	protected static float s_fRVNativeChromAberPower;
	protected static float s_fRVZoneChromAberPower;

	static float RV_GetMaximumChromAberPower() { return RV_CHROM_ABER_MAX_POWER; }

	static float RV_ResolveComposedChromAberPower(float nativePower, float zonePower)
	{
		float clampedNative = Math.Clamp(nativePower, 0, RV_CHROM_ABER_MAX_POWER);
		return Math.Max(clampedNative, Math.Clamp(zonePower, 0, RV_CHROM_ABER_MAX_POWER));
	}

	static void RV_SetZoneChromAberPower(float power)
	{
		s_fRVZoneChromAberPower = power;
		RV_ApplyComposedChromAberPower();
	}

	protected static void RV_ApplyComposedChromAberPower()
	{
		s_fChromAberPower = RV_ResolveComposedChromAberPower(s_fRVNativeChromAberPower, s_fRVZoneChromAberPower);
	}

	// The stock start does not enable the effect; its suspend and resume
	// disable and re-enable it.
	override protected void DisplayStartDraw(IEntity owner)
	{
		super.DisplayStartDraw(owner);
		s_bEnabled = true;
		RV_ApplyComposedChromAberPower();
	}

	// Gives the stock update its native value, captures the morphine result,
	// then composes RainbowVeil without suppressing a stronger native pulse.
	override void UpdateEffect(float timeSlice)
	{
		s_fChromAberPower = s_fRVNativeChromAberPower;
		super.UpdateEffect(timeSlice);
		s_fRVNativeChromAberPower = 0;
		if (m_bRegenerationEffect)
			s_fRVNativeChromAberPower = Math.Clamp(s_fChromAberPower, 0, RV_CHROM_ABER_MAX_POWER);

		RV_ApplyComposedChromAberPower();
	}

	override protected void ClearEffects()
	{
		super.ClearEffects();
		s_fRVNativeChromAberPower = 0;
		RV_ApplyComposedChromAberPower();
	}
}
