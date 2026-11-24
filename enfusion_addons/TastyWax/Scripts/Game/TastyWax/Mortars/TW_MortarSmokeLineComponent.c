[ComponentEditorProps(category: "GameScripted/TastyWax/Mortars", description: "Sequential M819 smoke shells along an open spline. Reuses the existing mortar smoke layers, colors and cleanup.")]
class TW_MortarSmokeLineComponentClass : TW_MortarSequentialPatternComponentClass {}

class TW_MortarSmokeLineComponent : TW_MortarSequentialPatternComponent
{
	override protected bool LaunchShot(TW_MortarPatternShot shot)
	{
		return TW_MortarSmokeDropComponent.Drop(shot.Position, shot.Red, shot.Green, shot.Blue, m_fDamageScale) != null;
	}
}
