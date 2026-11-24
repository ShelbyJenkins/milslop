[ComponentEditorProps(category: "GameScripted/TastyWax/Mortars", description: "Rows of HE impacts advance along an open route spline. The gradient runs across each row, left to right when facing the authored spline direction.")]
class TW_MortarCreepingBarrageComponentClass : TW_MortarPatternComponentClass {}

class TW_MortarCreepingBarrageComponent : TW_MortarPatternComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Use the original M821 flame, light and surface smoke instead of the colored palette. Color controls are ignored; the explosion audio fix remains active.", category: "Effects")]
	protected bool m_bUseNativeEffects;

	[Attribute("0", UIWidgets.CheckBox, "Attach a translucent glow to each incoming shell, matching its explosion color.", category: "Effects")]
	protected bool m_bShellGlow;

	override protected bool UsesShellGlow() { return m_bShellGlow; }

	override protected bool UsesNativeEffects() { return m_bUseNativeEffects; }

	[Attribute("60", UIWidgets.EditBox, "Width of each impact row in metres, perpendicular to the route.", "0.1 2000 0.1", category: "Placement")]
	protected float m_fRowWidth;
	[Attribute("12", UIWidgets.EditBox, "Shells evenly spaced across each row. One shell uses its centre.", "1 128 1", category: "Placement")]
	protected int m_iShellsPerRow;
	[Attribute("5", UIWidgets.EditBox, "Metres advanced along the route per row. The last row is at or before the endpoint.", "0.1 1000 0.1", category: "Placement")]
	protected float m_fAdvancePerRow;
	[Attribute("3", UIWidgets.EditBox, "Seconds between the first launch of consecutive rows.", "0.1 3600 0.1", category: "Timing")]
	protected float m_fRowInterval;
	[Attribute("0", UIWidgets.EditBox, "Seconds from the first shell to the last within a row. Zero launches the row together; must be less than the row interval.", "0 3600 0.1", category: "Timing")]
	protected float m_fRowSweepTime;
	[Attribute("0", UIWidgets.EditBox, "Hue added for each successive row. Zero keeps the same gradient across every row.", "-360 360 1", category: "Color")]
	protected float m_fHueShiftPerRow;

	override protected bool BuildShots(out string reason)
	{
		if (m_fRowWidth <= 0 || m_iShellsPerRow < 1 || m_iShellsPerRow > 128 || m_fAdvancePerRow < 0.1 || m_fRowInterval < 0.1 || m_fRowSweepTime < 0 || m_fRowSweepTime >= m_fRowInterval)
		{
			reason = "invalid_row_placement_or_timing";
			return false;
		}
		float rowCount = Math.Floor(m_fLength / m_fAdvancePerRow) + 1;
		if (rowCount * m_iShellsPerRow > MAX_SHOTS)
		{
			reason = "more_than_4096_shells_per_pass";
			return false;
		}
		for (int row = 0; row < rowCount; row++)
		{
			float distance = row * m_fAdvancePerRow;
			if (m_bReverse)
				distance = m_fLength - distance;
			vector centre = SamplePath(distance);
			vector forward = PathDirection(distance);
			vector right = Vector(forward[2], 0, -forward[0]);
			for (int column = 0; column < m_iShellsPerRow; column++)
			{
				float fraction = 0.5;
				float sweepDelay;
				if (m_iShellsPerRow > 1)
				{
					fraction = column / (m_iShellsPerRow - 1.0);
					sweepDelay = fraction * m_fRowSweepTime;
				}
				vector position = centre + right * ((fraction - 0.5) * m_fRowWidth);
				AddShot(position, row * m_fRowInterval + sweepDelay, fraction, row * m_fHueShiftPerRow);
			}
		}
		return true;
	}
}
