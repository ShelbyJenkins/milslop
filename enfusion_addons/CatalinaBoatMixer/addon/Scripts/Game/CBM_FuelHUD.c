//! Infinite fuel removes the native fuel gauge and warning icon from CBM boats only.
//! Use InfoDisplay.Show so the entire native slot collapses with its layout spacing.
class CBM_FuelHUD
{
	static bool ShouldHideFuel(IEntity owner)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Find(owner);
		return helm && helm.IsInfiniteFuelEnabled();
	}
}

modded class SCR_AnalogGauge
{
	protected bool m_bCBMFuelGaugeSuppressed;

	override void Show(bool show, float speed = UIConstants.FADE_RATE_INSTANT, EAnimationCurve curve = EAnimationCurve.LINEAR)
	{
		if (m_sParentSlot != "Slot-GaugeFuel")
		{
			super.Show(show, speed, curve);
			return;
		}

		m_bCBMFuelGaugeSuppressed = CBM_FuelHUD.ShouldHideFuel(GetOwnerEntity());
		super.Show(show && !m_bCBMFuelGaugeSuppressed, speed, curve);
		// Like native camera/menu visibility, suppress drawing without losing intended visibility.
		m_bShown = show;
	}

	override void DisplayUpdate(IEntity owner, float timeSlice)
	{
		super.DisplayUpdate(owner, timeSlice);
		if (m_sParentSlot != "Slot-GaugeFuel") return;

		bool suppressed = CBM_FuelHUD.ShouldHideFuel(owner);
		if (suppressed == m_bCBMFuelGaugeSuppressed) return;
		m_bCBMFuelGaugeSuppressed = suppressed;
		Show(m_bShown);
	}
}

modded class SCR_FuelTankInfo
{
	protected bool m_bCBMFuelWarningSuppressed;

	override void Show(bool show, float speed = UIConstants.FADE_RATE_INSTANT, EAnimationCurve curve = EAnimationCurve.LINEAR)
	{
		super.Show(show && !CBM_FuelHUD.ShouldHideFuel(GetOwnerEntity()), speed, curve);
		m_bShown = show;
	}

	override void DisplayUpdate(IEntity owner, float timeSlice)
	{
		bool suppressed = CBM_FuelHUD.ShouldHideFuel(owner);
		if (suppressed != m_bCBMFuelWarningSuppressed)
		{
			m_bCBMFuelWarningSuppressed = suppressed;
			Show(m_bShown);
			// Re-evaluate native low-fuel/leak visibility when finite fuel returns, even when
			// the underlying warning state did not change while its slot was hidden.
			m_eState = EVehicleInfoState.NOT_INITIALIZED;
		}
		super.DisplayUpdate(owner, timeSlice);
	}
}
