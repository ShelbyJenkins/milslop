[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Paints the Kozan GT 3000 Touge's body, doors and pop-up headlights in the assigned vehicle color.")]
class MS_SportsCoupeColorComponentClass : MP_VehicleColorComponentClass {}

class MS_SportsCoupeColorComponent : MP_VehicleColorComponent
{
	protected DRC_PaintComponent m_Paint;
	// The prefab's own color, shown while no color is assigned.
	protected vector m_vPrefabColor;

	override protected void ApplyColor(int packedColor)
	{
		if (!m_Paint)
		{
			m_Paint = DRC_PaintComponent.Cast(GetOwner().FindComponent(DRC_PaintComponent));
			m_vPrefabColor = m_Paint.GetColor();
		}

		vector paintColor = m_vPrefabColor;
		if (packedColor != 0)
		{
			// Packed colors are sRGB; material colors are linear.
			Color color = Color.FromIntSRGB(packedColor);
			paintColor = Vector(color.R(), color.G(), color.B());
		}
		m_Paint.SetColor(paintColor);
	}
}

modded class MS_StartupContext
{
	override void ValidatePrefab(string owner, Resource prefab)
	{
		super.ValidatePrefab(owner, prefab);
		RequireComponentWith(owner, prefab, MS_SportsCoupeColorComponent, DRC_PaintComponent);
	}
}
