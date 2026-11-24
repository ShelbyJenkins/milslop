[ComponentEditorProps(category: "GameScripted/RainbowVeil/Settings", description: "Debug and authoring aids: the exact-zone ground line. Override only the properties that differ.")]
class RV_DebugSettingsComponentClass : RV_SettingsComponentClass
{
}

class RV_DebugSettingsComponent : RV_SettingsComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Draw a client-local, terrain-following line at the exact zone boundary.", category: "Ground Line")]
	protected bool m_bGroundLineEnabled;

	[Attribute("2", UIWidgets.EditBox, "Maximum terrain-following segment length for the exact ground line, in metres.", "0.25 25 0.25", category: "Ground Line")]
	protected float m_fGroundLineSegmentLength;

	[Attribute("0.05", UIWidgets.EditBox, "Ground-line height above the terrain surface, in metres.", "0 2 0.01", category: "Ground Line")]
	protected float m_fGroundLineTerrainOffset;

	[Attribute("0.5", UIWidgets.EditBox, "Visible width of the exact-zone ground ribbon, in metres.", "0.05 5 0.05", category: "Ground Line")]
	protected float m_fGroundLineWidth;

	[Attribute("0.706 0.314 1 1", UIWidgets.ColorPicker, "Exact-zone ground-line color.", category: "Ground Line")]
	protected ref Color m_GroundLineColor;

	[Attribute("4096", UIWidgets.EditBox, "Safety limit for terrain-following exact-line segments.", "16 16384 1", category: "Ground Line")]
	protected int m_iMaximumGroundLineSegments;

	override void ApplyTo(notnull RV_ZoneSettings settings)
	{
		ApplyGroundLine(settings);
	}

	protected void ApplyGroundLine(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_GroundLine != null);
		RV_GroundLineSettings values = settings.m_GroundLine;
		if (!inherited)
			values = RV_GroundLineSettings.CreateRuntimeDefaults();
		if (ShouldApply("m_bGroundLineEnabled", inherited))
			values.m_bGroundLineEnabled = m_bGroundLineEnabled;
		if (ShouldApply("m_fGroundLineSegmentLength", inherited))
			values.m_fGroundLineSegmentLength = m_fGroundLineSegmentLength;
		if (ShouldApply("m_fGroundLineTerrainOffset", inherited))
			values.m_fGroundLineTerrainOffset = m_fGroundLineTerrainOffset;
		if (ShouldApply("m_fGroundLineWidth", inherited))
			values.m_fGroundLineWidth = m_fGroundLineWidth;
		if (ShouldApply("m_GroundLineColor", inherited) && m_GroundLineColor)
			values.m_GroundLineColor = m_GroundLineColor;
		if (ShouldApply("m_iMaximumGroundLineSegments", inherited))
			values.m_iMaximumGroundLineSegments = m_iMaximumGroundLineSegments;
		if (ShouldCommitGroup())
			settings.m_GroundLine = values;
	}
}
