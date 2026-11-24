class TW_MortarSequentialPatternComponentClass : TW_MortarPatternComponentClass {}

// Shared line placement and launch timing for HE and smoke shells.
class TW_MortarSequentialPatternComponent : TW_MortarPatternComponent
{
	[Attribute("20", UIWidgets.EditBox, "Total shells along the spline, including both endpoints. One shell uses the midpoint.", "1 4096 1", category: "Placement")]
	protected int m_iShellCount;
	[Attribute("0.3", UIWidgets.EditBox, "Seconds between launches. Flight time is additional; impact timing depends on collisions.", "0.05 3600 0.05", category: "Timing")]
	protected float m_fShellInterval;

	protected float GetShotFraction(int index)
	{
		float fraction = 0.5;
		if (m_iShellCount > 1)
			fraction = index / (m_iShellCount - 1.0);
		if (m_bReverse)
			return 1 - fraction;
		return fraction;
	}

	override protected bool BuildShots(out string reason)
	{
		if (m_iShellCount < 1 || m_iShellCount > MAX_SHOTS || m_fShellInterval < 0.05)
		{
			reason = "invalid_shell_count_or_interval";
			return false;
		}
		for (int i = 0; i < m_iShellCount; i++)
		{
			float fraction = GetShotFraction(i);
			AddShot(SamplePath(m_fLength * fraction), i * m_fShellInterval, fraction);
		}
		return true;
	}
}
