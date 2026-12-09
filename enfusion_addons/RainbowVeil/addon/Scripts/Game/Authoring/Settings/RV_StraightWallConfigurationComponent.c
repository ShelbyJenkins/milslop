// Geometry settings belong to the straight wall, independently of shared
// appearance/rules/environment settings and the optional movement path.
[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "World-spanning straight-wall geometry and rainbow settings.")]
class RV_StraightWallConfigurationComponentClass : ScriptComponentClass {}

class RV_StraightWallConfigurationComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Safe side looking from the first authored point toward the second.", "", ParamEnumArray.FromEnum(RV_ELineVeilInsideSide), category: "RainbowVeil/Straight Wall")]
	protected RV_ELineVeilInsideSide m_eInsideSide;

	[Attribute("1000", UIWidgets.EditBox, "Distance in metres over which the emitter rainbow completes one cycle and repeats.", "0.01 1000000 1", category: "RainbowVeil/Straight Wall")]
	protected float m_fRGBCycleDistance;

	[Attribute("0", UIWidgets.CheckBox, "Extend all wall layers and outer collision to the sky envelope (at least 10,000 m world elevation), overriding configured wall heights. The sky itself has no collision surface.", category: "RainbowVeil/Straight Wall")]
	protected bool m_bExtendToSkybox;

	bool InsideIsLeft() { return m_eInsideSide == RV_ELineVeilInsideSide.LEFT; }
	float GetRGBCycleDistance() { return m_fRGBCycleDistance; }
	bool GetExtendToSkybox() { return m_bExtendToSkybox; }
}
