[ComponentEditorProps(category: "GameScripted/Montique", description: "Swings Montique's mast-top pennant downwind of the wind felt aboard.")]
class MTQ_PennantComponentClass : ScriptGameComponentClass
{
}

//! The pennant is a separate slot part whose origin is on the pole axis and which flies along its local -Z.
//! The weather manager replicates the wind and the boat's motion is replicated, so each rendering client
//! turns its own pennant toward where the apparent wind (the true wind less the boat's velocity) blows.
class MTQ_PennantComponent : ScriptGameComponent
{
	[Attribute("Pennant", UIWidgets.EditBox, "Boat slot holding the pennant.")]
	protected string m_sPennantSlot;

	[Attribute("0.6", UIWidgets.EditBox, "Seconds for the pennant to swing round to a new wind direction. Zero follows instantly.", params: "0 10 0.01")]
	protected float m_fSettlingSeconds;

	[Attribute("6", UIWidgets.EditBox, "Flutter either side of downwind, in degrees, at 10 m/s of apparent wind.", params: "0 45 0.1")]
	protected float m_fFlutterDegrees;

	protected IEntity m_Pennant;
	//! Slot-authored local transform, before the pennant turns about its pole.
	protected vector m_vRest[4];
	protected float m_fShownAngle;
	protected float m_fFlutterPhase;
	protected bool m_bInitialised;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		SetEventMask(owner, EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_Pennant)
		{
			// Slot parts attach after component initialisation.
			SlotManagerComponent slots = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
			EntitySlotInfo slot;
			if (slots)
				slot = slots.GetSlotByName(m_sPennantSlot);

			if (!slot)
			{
				Print("MTQ_PennantComponent on " + owner.GetPrefabData().GetPrefabName() + " has no slot \"" + m_sPennantSlot + "\"", LogLevel.ERROR);
				ClearEventMask(owner, EntityEvent.FRAME);
				return;
			}

			m_Pennant = slot.GetAttachedEntity();
			if (!m_Pennant)
				return;

			m_Pennant.GetLocalTransform(m_vRest);
		}

		ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
		if (!world)
			return;

		TimeAndWeatherManagerEntity weather = world.GetTimeAndWeatherManager();
		if (!weather)
			return;

		// The wind direction is the compass bearing it blows toward: world +Z north, clockwise through +X.
		float bearing = weather.GetWindDirection() * Math.DEG2RAD;
		vector wind = Vector(Math.Sin(bearing), 0, Math.Cos(bearing)) * weather.GetWindSpeed();
		Physics physics = owner.GetPhysics();
		if (physics)
			wind = wind - physics.GetVelocity();

		vector local = owner.VectorToLocal(wind);
		float speed = Math.Sqrt(local[0] * local[0] + local[2] * local[2]);
		// In a near calm the pennant hangs where the last wind left it.
		if (speed < 0.3)
			return;

		float target = Math.Atan2(-local[0], -local[2]) * Math.RAD2DEG;
		if (!m_bInitialised)
		{
			m_fShownAngle = target;
			m_bInitialised = true;
		}
		else
		{
			m_fShownAngle = CBM_CompassNeedleComponent.SettleAngle(m_fShownAngle, target, timeSlice, m_fSettlingSeconds);
		}

		// A stronger wind flutters the pennant faster and wider.
		m_fFlutterPhase = Math.Repeat(m_fFlutterPhase + timeSlice * (2 + speed * 0.6), Math.PI2);
		float flutter = m_fFlutterDegrees * Math.Min(speed / 10, 1.5) * Math.Sin(m_fFlutterPhase);

		float radians = (m_fShownAngle + flutter) * Math.DEG2RAD;
		float cos = Math.Cos(radians);
		float sin = Math.Sin(radians);
		vector turned[4];
		turned[0] = m_vRest[0] * cos - m_vRest[2] * sin;
		turned[1] = m_vRest[1];
		turned[2] = m_vRest[0] * sin + m_vRest[2] * cos;
		turned[3] = m_vRest[3];
		m_Pennant.SetLocalTransform(turned);
	}
}
