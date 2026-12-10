[ComponentEditorProps(category: "GameScripted/Montique", description: "Turns Montique's rudder with its boat steering input.")]
class MTQ_RudderComponentClass : ScriptGameComponentClass
{
}

//! The rudder is a separate slot part whose origin is on its vertical stock. The CBM boat simulation
//! replicates steering; each rendering client applies the same local turn about the stock.
class MTQ_RudderComponent : ScriptGameComponent
{
	[Attribute("Rudder", UIWidgets.EditBox, "Boat slot holding the rudder.")]
	protected string m_sRudderSlot;

	[Attribute("35", UIWidgets.EditBox, "Rudder angle at full steering lock, in degrees.", params: "0 60 0.1")]
	protected float m_fFullLockDegrees;

	protected VehicleWheeledSimulation m_Simulation;
	protected IEntity m_Rudder;
	//! Slot-authored local transform, before the rudder turns about its stock.
	protected vector m_vRest[4];

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		m_Simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		if (!m_Simulation)
		{
			Print("MTQ_RudderComponent on " + owner.GetPrefabData().GetPrefabName() + " has no VehicleWheeledSimulation", LogLevel.ERROR);
			return;
		}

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
		if (!m_Rudder)
		{
			// Slot parts attach after component initialisation.
			SlotManagerComponent slots = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
			EntitySlotInfo slot;
			if (slots)
				slot = slots.GetSlotByName(m_sRudderSlot);

			if (!slot)
			{
				Print("MTQ_RudderComponent on " + owner.GetPrefabData().GetPrefabName() + " has no slot \"" + m_sRudderSlot + "\"", LogLevel.ERROR);
				ClearEventMask(owner, EntityEvent.FRAME);
				return;
			}

			m_Rudder = slot.GetAttachedEntity();
			if (!m_Rudder)
				return;

			m_Rudder.GetLocalTransform(m_vRest);
		}

		// Steering to starboard swings the trailing edge to starboard.
		float radians = -Math.Clamp(m_Simulation.GetSteering(), -1, 1) * m_fFullLockDegrees * Math.DEG2RAD;
		float cos = Math.Cos(radians);
		float sin = Math.Sin(radians);
		vector turned[4];
		turned[0] = m_vRest[0] * cos - m_vRest[2] * sin;
		turned[1] = m_vRest[1];
		turned[2] = m_vRest[0] * sin + m_vRest[2] * cos;
		turned[3] = m_vRest[3];
		m_Rudder.SetLocalTransform(turned);
	}
}
