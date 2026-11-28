[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Paints the Duckmobile's yellow duck and body in the assigned vehicle color.")]
class MS_DuckmobileColorComponentClass : MP_VehicleColorComponentClass {}

class MS_DuckmobileColorComponent : MP_VehicleColorComponent
{
	override protected void ApplyColor(int packedColor)
	{
		DKM_DuckmobilePaintComponent paint = DKM_DuckmobilePaintComponent.Cast(GetOwner().FindComponent(DKM_DuckmobilePaintComponent));
		// Packed colors are sRGB; material colors are linear. Zero restores the Duckmobile's own paint.
		if (packedColor == 0)
			paint.SetPaintColor(null);
		else
			paint.SetPaintColor(Color.FromIntSRGB(packedColor));
	}
}

modded class MS_StartupContext
{
	override void ValidatePrefab(string owner, Resource prefab)
	{
		super.ValidatePrefab(owner, prefab);
		RequireComponentWith(owner, prefab, MS_DuckmobileColorComponent, DKM_DuckmobilePaintComponent);
	}
}
