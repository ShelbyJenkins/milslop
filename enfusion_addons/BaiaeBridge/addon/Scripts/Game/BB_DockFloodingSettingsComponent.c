[ComponentEditorProps(category: "GameScripted/Baiae Bridge/Configuration", description: "Flooding and drainage times, buoyant reserve, sinking margin and diagnostics.")]
class BB_DockFloodingSettingsComponentClass : ScriptComponentClass {}

class BB_DockFloodingSettingsComponent : ScriptComponent
{
	[Attribute("60", UIWidgets.EditBox, "Seconds to flood an empty hull completely. Flooding moves toward lost hull health; partial filling takes proportionally less time. This is not an exact time to submerge.", params: "0.1 inf", category: "Flooding")]
	protected float m_fFloodSeconds;

	[Attribute("60", UIWidgets.EditBox, "Seconds to drain a fully flooded hull after repair. Water drains toward the remaining hull damage; partial draining takes proportionally less time.", params: "0.1 inf", category: "Flooding")]
	protected float m_fDrainSeconds;

	[Attribute("0", UIWidgets.EditBox, "Buoyant reserve removed at full flooding, in multiples of the body's weight. Zero uses the owner's Buoyancy value.", params: "0 inf", category: "Flooding")]
	protected float m_fReserve;

	[Attribute("0.25", UIWidgets.EditBox, "Extra downward pull at full flooding, in multiples of the body's weight. Introduced gradually over the final quarter of flooding so the body sinks instead of hovering awash.", params: "0 inf", category: "Flooding")]
	protected float m_fSinkMargin;

	[Attribute("0", UIWidgets.CheckBox, "Log health, retained water and downward pull once a second while flooded.", category: "Diagnostics")]
	protected bool m_bLog;

	void ApplySettings(PM_SettingsOverlay overlay)
	{
		m_fFloodSeconds = overlay.ReadFloat("m_fFloodSeconds", m_fFloodSeconds);
		m_fDrainSeconds = overlay.ReadFloat("m_fDrainSeconds", m_fDrainSeconds);
		m_fReserve = overlay.ReadFloat("m_fReserve", m_fReserve);
		m_fSinkMargin = overlay.ReadFloat("m_fSinkMargin", m_fSinkMargin);
		m_bLog = overlay.ReadBool("m_bLog", m_bLog);
	}
}
