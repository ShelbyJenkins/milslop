[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Holds the color the car's body materials draw.")]
class LBR_PaintComponentClass : ScriptComponentClass {}

// The body materials read m_vPaintColor through their Refs, which see only the
// components of the entity drawing the body: the car itself.
class LBR_PaintComponent : ScriptComponent
{
	static const vector CREAM = "0.82279 0.72306 0.521";
	static const vector CHARCOAL = "0.02217 0.02122 0.0185";

	[Attribute("0.328 0.326 0.318 1", UIWidgets.ColorPicker, "Linear body paint color")]
	protected ref Color m_PaintColor;

	vector m_vPaintColor;
	vector m_vStripeColor;
	protected bool m_bPainted;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		// A color set by another component before this one initialised wins.
		if (!m_bPainted)
			RestorePaintColor();
	}

	//! Both colors are linear RGB.
	void SetPaintColors(vector body, vector stripe)
	{
		m_vPaintColor = body;
		m_vStripeColor = stripe;
		m_bPainted = true;
	}

	void RestorePaintColor()
	{
		vector body = Vector(m_PaintColor.R(), m_PaintColor.G(), m_PaintColor.B());
		// Standalone paint defaults cross over where cream and charcoal have equal contrast.
		if (vector.Dot(body, "0.2126 0.7152 0.0722") > 0.18565)
			SetPaintColors(body, CHARCOAL);
		else
			SetPaintColors(body, CREAM);
	}
}
