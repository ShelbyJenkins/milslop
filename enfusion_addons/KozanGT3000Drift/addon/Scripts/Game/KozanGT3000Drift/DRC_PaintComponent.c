[ComponentEditorProps(category: "GameScripted/KozanGT3000Drift", description: "Holds the color the coupe's body material draws on this part. The car's own Paint Color paints the body, doors and pop-up headlights.")]
class DRC_PaintComponentClass : ScriptComponentClass {}

// A material reference reads only the entity that draws the mesh, so the body,
// doors and pop-up headlights each carry one of these.
class DRC_PaintComponent : ScriptComponent
{
	[Attribute("0.62 0.62 0.6", UIWidgets.ColorPicker, "Linear color of the body, doors and pop-up headlights. Parts take the car's color.")]
	vector m_vPaintColor;

	// Parts attach after the car, so each takes the car's current color.
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		DRC_PaintComponent vehicle = DRC_PaintComponent.Cast(owner.GetRootParent().FindComponent(DRC_PaintComponent));
		if (vehicle)
			m_vPaintColor = vehicle.m_vPaintColor;
	}

	vector GetColor()
	{
		return m_vPaintColor;
	}

	// Paints the car and every part attached to it.
	void SetColor(vector color)
	{
		Paint(GetOwner(), color);
	}

	protected void Paint(IEntity part, vector color)
	{
		DRC_PaintComponent paint = DRC_PaintComponent.Cast(part.FindComponent(DRC_PaintComponent));
		if (paint)
			paint.m_vPaintColor = color;

		IEntity child = part.GetChildren();
		while (child)
		{
			Paint(child, color);
			child = child.GetSibling();
		}
	}
}
