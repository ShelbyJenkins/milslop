[ComponentEditorProps(category: "GameScripted/ArmedCessna", description: "Paints the Cessna 172's red livery and fin beacon in one color, which the armed variant's tracers and smoke also take.")]
class ACS_CessnaColorComponentClass : ScriptComponentClass {}

class ACS_CessnaColorComponent : ScriptComponent
{
	// The livery's own red, linear. ACS_Cessna172_Exterior.emat rebuilds the
	// original paint from it when the airplane has no color.
	protected static const vector LIVERY_RED = "0.1812 0 0";

	// The steady anti-collision beacon on the fin; the rudder's blinking light stays
	// white. Lights have no color getter, so the beacon's own red is kept here.
	protected static const ResourceName BEACON = "{F3B5929BFDD26FB2}Prefabs/Vehicles/Cessna172/ACS_Cessna172TailLight.et";
	protected static const vector BEACON_RED = "1 0.068 0";
	protected static const float BEACON_LV = 4.42;

	[Attribute("0 0 0 0", UIWidgets.ColorPicker, "Linear color of the livery stripe and fin beacon, and of the armed variant's tracers and smoke. Transparent keeps the airplane's own red livery and the stock tracers and smoke.", category: "Cessna Color")]
	protected ref Color m_Color;

	[Attribute("0.39", UIWidgets.Slider, "A light shows a color only by being that bright, so the fin beacon brightens a color whose brightest channel is below this to it, keeping its hue; black shows as white. Brighter colors show as they are. Linear brightness.", "0 1 0.01", category: "Cessna Color")]
	protected float m_fMinimumBeaconBrightness;

	// Read by ACS_Cessna172_Exterior.emat.
	vector m_vStripeColor = "0.1812 0 0";

	// Packed sRGB ARGB; zero is the airplane's own appearance.
	protected int m_iColor;
	protected vector m_vLightColor = BEACON_RED;
	protected ref array<BaseLightSlot> m_aLightSlots = {};
	protected bool m_bBeaconPainted;

	override void OnPostInit(IEntity owner)
	{
		// A color another component set first stays.
		if (m_iColor == 0 && m_Color && m_Color.A() > 0)
		{
			Color color = m_Color.Copy();
			color.LinearToSRGB();
			SetColor(color.PackToInt());
		}
		if (!SCR_Global.IsEditMode())
			SetEventMask(owner, EntityEvent.INIT);
	}

	// The light manager has no slots in OnPostInit, and their light entities
	// come later still, so a color set before then reaches the beacon when
	// a light next switches on.
	override void EOnInit(IEntity owner)
	{
		BaseLightManagerComponent lights = BaseLightManagerComponent.Cast(owner.FindComponent(BaseLightManagerComponent));
		if (!lights)
			return;

		lights.GetLights(m_aLightSlots);
		foreach (BaseLightSlot slot : m_aLightSlots)
		{
			SCR_LightSlot scriptSlot = SCR_LightSlot.Cast(slot);
			if (scriptSlot)
				scriptSlot.GetOnLightStateChanged().Insert(OnLightStateChanged);
		}
	}

	//! Paints this machine's copy of the airplane; the color is not replicated. Zero restores its own colors.
	void SetColor(int packedColor)
	{
		m_iColor = packedColor;
		if (packedColor == 0)
		{
			m_vStripeColor = LIVERY_RED;
			m_vLightColor = BEACON_RED;
		}
		else
		{
			// Packed colors are sRGB; material and light colors are linear.
			Color color = Color.FromIntSRGB(packedColor);
			m_vStripeColor = Vector(color.R(), color.G(), color.B());
			m_vLightColor = m_vStripeColor;
			float brightest = Math.Max(color.R(), Math.Max(color.G(), color.B()));
			if (brightest <= 0)
				m_vLightColor = Vector(m_fMinimumBeaconBrightness, m_fMinimumBeaconBrightness, m_fMinimumBeaconBrightness);
			else if (brightest < m_fMinimumBeaconBrightness)
				m_vLightColor = m_vStripeColor * (m_fMinimumBeaconBrightness / brightest);
		}
		m_bBeaconPainted = false;
		PaintBeacon();
	}

	int GetColor()
	{
		return m_iColor;
	}

	protected void OnLightStateChanged(bool on)
	{
		if (on && !m_bBeaconPainted)
			PaintBeacon();
	}

	// A light recolored while it is lit draws its glow in the wrong color, so the
	// beacon is switched off while it is painted.
	protected void PaintBeacon()
	{
		foreach (BaseLightSlot slot : m_aLightSlots)
		{
			LightEntity light = LightEntity.Cast(slot.GetLightEntity());
			if (!light || !light.GetPrefabData() || light.GetPrefabData().GetPrefabName() != BEACON)
				continue;

			bool lit = light.IsEnabled();
			light.SetEnabled(false);
			light.SetColor(Color.FromVector(m_vLightColor), BEACON_LV);
			light.SetEnabled(lit);
			m_bBeaconPainted = true;
		}
	}
}
