[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Paints a Lift, Boost, Race car body in its own color or the assigned racer color.")]
class MS_LBRColorComponentClass : MP_VehicleColorComponentClass {}

class MS_LBRColorComponent : MP_VehicleColorComponent
{
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		// After the spawn, where races assign theirs, so the pick replicates as an ordinary change.
		if (!SCR_Global.IsEditMode() && Replication.IsServer())
			GetGame().GetCallqueue().CallLater(PickVariantColor, 0, false, owner);
	}

	// Game Master placement swaps a prefab for one of its variants; arena and pad spawns keep
	// the prefab itself, so it takes a random variant's paint instead.
	protected void PickVariantColor(IEntity owner)
	{
		if (!owner || owner.IsDeleted() || GetColor() != 0)
			return;

		ResourceName prefab = owner.GetPrefabData().GetPrefabName();
		ResourceName variant = SCR_EditableEntityComponentClass.GetRandomVariant(prefab);
		if (variant == prefab)
			return;

		Color paint = new Color();
		SCR_BaseContainerTools.FindComponentSource(Resource.Load(variant), LBR_PaintComponent).Get("m_PaintColor", paint);
		paint.LinearToSRGB();
		SetColor(paint.PackToInt());
	}

	override protected void ApplyColor(int packedColor)
	{
		LBR_PaintComponent paint = LBR_PaintComponent.Cast(GetOwner().FindComponent(LBR_PaintComponent));
		if (packedColor == 0)
		{
			paint.RestorePaintColor();
			return;
		}

		Color color = Color.FromIntSRGB(packedColor);
		vector body = Vector(color.R(), color.G(), color.B());
		vector stripe = TW_IdentityColorMath.ContrastingColor(body, LBR_PaintComponent.CREAM, LBR_PaintComponent.CHARCOAL);
		paint.SetPaintColors(body, stripe);
	}
}

modded class MS_StartupContext
{
	override void ValidatePrefab(string owner, Resource prefab)
	{
		super.ValidatePrefab(owner, prefab);
		RequireComponentWith(owner, prefab, MS_LBRColorComponent, LBR_PaintComponent);
		IEntityComponentSource editable = SCR_BaseContainerTools.FindComponentSource(prefab, SCR_EditableEntityComponent);
		SCR_EditableEntityVariantData data;
		if (!SCR_BaseContainerTools.FindComponentSource(prefab, MS_LBRColorComponent) || !editable
			|| !editable.Get("m_VariantData", data) || !data)
			return;

		// PickVariantColor paints a spawn of the prefab itself with any one of these.
		array<SCR_EditableEntityVariant> variants = {};
		data.GetVariants(variants);
		foreach (SCR_EditableEntityVariant variant : variants)
		{
			Color paint = new Color();
			IEntityComponentSource source = SCR_BaseContainerTools.FindComponentSource(Resource.Load(variant.m_sVariantPrefab), LBR_PaintComponent);
			if (!source || !source.Get("m_PaintColor", paint) || !paint)
				Fail(owner + ": variant has no LBR_PaintComponent paint color: " + variant.m_sVariantPrefab);
		}
	}
}
