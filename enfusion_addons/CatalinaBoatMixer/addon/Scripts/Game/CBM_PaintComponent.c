[BaseContainerProps()]
class CBM_PaintColor
{
	[Attribute("1 1 1 1", UIWidgets.ColorPicker, "Linear paint colour")]
	ref Color m_Color;
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Paints the boat in its own colour or the vehicle colour MotorPool assigns")]
class CBM_PaintComponentClass : MP_VehicleColorComponentClass {}

// The paint materials read m_vPaintColor and m_vFadedColor through their Refs, which see
// only components of the entity that draws the paint: the boat itself.
class CBM_PaintComponent : MP_VehicleColorComponent
{
	[Attribute("1 1 1 1", UIWidgets.ColorPicker, "Linear paint colour while no vehicle colour is assigned")]
	protected ref Color m_PaintColor;

	[Attribute(desc: "Choose a paint colour on spawn; empty keeps Paint Color")]
	protected ref array<ref CBM_PaintColor> m_aRandomColors;

	[Attribute("1 1 1 1", UIWidgets.ColorPicker, "Linear chalk the worn paint fades toward")]
	protected ref Color m_ChalkColor;

	[Attribute("0", UIWidgets.Slider, "How far the most faded worn paint lies from the paint toward the chalk", "0 1 0.01")]
	protected float m_fFade;

	vector m_vPaintColor;
	vector m_vFadedColor;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		// The base applies only an assigned colour, and only outside the editor.
		if (GetColor() == 0)
			ApplyColor(0);
		if (!SCR_Global.IsEditMode(owner) && Replication.IsServer() && m_aRandomColors && !m_aRandomColors.IsEmpty())
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (GetColor() != 0)
			return;
		Color color = m_aRandomColors.GetRandomElement().m_Color.Copy();
		color.LinearToSRGB();
		SetColor(color.PackToInt());
	}

	override protected void ApplyColor(int packedColor)
	{
		vector paint = Vector(m_PaintColor.R(), m_PaintColor.G(), m_PaintColor.B());
		if (packedColor != 0)
		{
			// Packed colors are sRGB; material colors are linear.
			Color color = Color.FromIntSRGB(packedColor);
			paint = Vector(color.R(), color.G(), color.B());
		}

		vector chalk = Vector(m_ChalkColor.R(), m_ChalkColor.G(), m_ChalkColor.B());
		m_vPaintColor = paint;
		m_vFadedColor = paint + (chalk - paint) * m_fFade;
	}
}
