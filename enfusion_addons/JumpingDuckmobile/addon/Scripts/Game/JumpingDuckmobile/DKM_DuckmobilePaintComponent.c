[ComponentEditorProps(category: "GameScripted/Jumping Duckmobile", description: "Holds the color DKM_DuckmobilePaint.emat draws on this Duckmobile or part.")]
class DKM_DuckmobilePaintComponentClass : ScriptComponentClass {}

// A material reference reads only the entity that draws the mesh, so every
// painted part, including a painted vehicle body, carries one of these.
class DKM_DuckmobilePaintComponent : ScriptComponent
{
	[Attribute("1 0.46 0 1", UIWidgets.ColorPicker, "Linear paint color. Painted parts of a vehicle that has this component take the vehicle's color.")]
	protected ref Color m_PaintColor;

	// Read by DKM_DuckmobilePaint.emat.
	vector m_vPaintColor;

	protected ref Color m_AssignedColor;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		DKM_DuckmobilePaintComponent vehicle = DKM_DuckmobilePaintComponent.Cast(owner.GetRootParent().FindComponent(DKM_DuckmobilePaintComponent));
		if (!vehicle)
			vehicle = this;
		m_vPaintColor = vehicle.GetPaintColor();
	}

	vector GetPaintColor()
	{
		Color color = m_PaintColor;
		if (m_AssignedColor)
			color = m_AssignedColor;
		return Vector(color.R(), color.G(), color.B());
	}

	// Paints this vehicle and its painted parts in a linear color; null restores the authored color.
	void SetPaintColor(Color color)
	{
		m_AssignedColor = color;
		Paint(GetOwner(), GetPaintColor());
	}

	protected static void Paint(IEntity part, vector paintColor)
	{
		DKM_DuckmobilePaintComponent paint = DKM_DuckmobilePaintComponent.Cast(part.FindComponent(DKM_DuckmobilePaintComponent));
		if (paint)
			paint.m_vPaintColor = paintColor;

		IEntity child = part.GetChildren();
		while (child)
		{
			Paint(child, paintColor);
			child = child.GetSibling();
		}
	}
}
