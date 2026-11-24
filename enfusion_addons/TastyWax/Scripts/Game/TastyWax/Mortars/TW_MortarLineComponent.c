[ComponentEditorProps(category: "GameScripted/TastyWax/Mortars", description: "Sequential HE impacts evenly spaced along an open spline, with optional colored flame and light.")]
class TW_MortarLineComponentClass : TW_MortarSequentialPatternComponentClass {}

class TW_MortarLineComponent : TW_MortarSequentialPatternComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Use the original M821 flame, light and surface smoke instead of the colored palette. Color controls are ignored; the explosion audio fix remains active.", category: "Effects")]
	protected bool m_bUseNativeEffects;

	[Attribute("0", UIWidgets.CheckBox, "Attach a translucent glow to each incoming shell, matching its explosion color.", category: "Effects")]
	protected bool m_bShellGlow;

	override protected bool UsesShellGlow() { return m_bShellGlow; }

	override protected bool UsesNativeEffects() { return m_bUseNativeEffects; }
}
