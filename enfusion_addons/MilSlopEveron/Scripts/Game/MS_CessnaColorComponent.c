[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Gives the Armed Cessna paint the assigned MotorPool or race color.")]
class MS_CessnaColorComponentClass : MP_VehicleColorComponentClass {}

class MS_CessnaColorComponent : MP_VehicleColorComponent
{
	override protected void ApplyColor(int packedColor)
	{
		ACS_CessnaColorComponent.Cast(GetOwner().FindComponent(ACS_CessnaColorComponent)).SetColor(packedColor);
	}
}

modded class MS_StartupContext
{
	override void ValidatePrefab(string owner, Resource prefab)
	{
		super.ValidatePrefab(owner, prefab);
		RequireComponentWith(owner, prefab, MS_CessnaColorComponent, ACS_CessnaColorComponent);
	}
}
