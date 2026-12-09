[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Holds the color the car's body materials draw.")]
class LBR_PaintComponentClass : ScriptComponentClass {}

// The body materials read m_vPaintColor through their Refs, which see only the
// components of the entity drawing the body: the car itself.
class LBR_PaintComponent : ScriptComponent
{
	[Attribute("0.328 0.326 0.318 1", UIWidgets.ColorPicker, "Linear body paint color")]
	protected ref Color m_PaintColor;

	vector m_vPaintColor;
	protected bool m_bPainted;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		// A color set by another component before this one initialised wins.
		if (!m_bPainted)
			RestorePaintColor();
	}

	//! Linear color.
	void SetPaintColor(vector color)
	{
		m_vPaintColor = color;
		m_bPainted = true;
	}

	void RestorePaintColor()
	{
		SetPaintColor(Vector(m_PaintColor.R(), m_PaintColor.G(), m_PaintColor.B()));
	}
}
