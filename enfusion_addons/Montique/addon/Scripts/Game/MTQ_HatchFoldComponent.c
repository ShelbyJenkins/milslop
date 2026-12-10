[ComponentEditorProps(category: "GameScripted/Montique", description: "Folds the second leaf of Montique's companionway hatch with its door.")]
class MTQ_HatchFoldComponentClass : ScriptGameComponentClass
{
}

//! The companionway hatch is a bi-fold. Its door leaf turns about the hull hinge with the native
//! DoorComponent; the fold leaf, a slot part on the door at the fold hinge, turns about that hinge
//! by the full fold times the door's open fraction, so both leaves stand together as one panel.
//! The door replicates its state; each rendering client folds the leaf the same way.
class MTQ_HatchFoldComponent : ScriptGameComponent
{
	[Attribute("FoldLeaf", UIWidgets.EditBox, "Hatch slot holding the fold leaf.")]
	protected string m_sFoldSlot;

	[Attribute("180", UIWidgets.EditBox, "Fold leaf angle about its hinge with the hatch fully open, in degrees, signed as the door's angle range.", params: "-180 180 0.1")]
	protected float m_fFoldDegrees;

	protected BaseDoorComponent m_Door;
	protected IEntity m_Leaf;
	//! Slot-authored local transform of the fold leaf, closed.
	protected vector m_vRest[4];
	protected float m_fOpen = -1;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		m_Door = BaseDoorComponent.Cast(owner.FindComponent(BaseDoorComponent));
		if (!m_Door)
		{
			Print("MTQ_HatchFoldComponent on " + owner.GetPrefabData().GetPrefabName() + " has no door component", LogLevel.ERROR);
			return;
		}

		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	//------------------------------------------------------------------------------------------------
	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_Leaf)
		{
			// Slot parts attach after component initialisation.
			SlotManagerComponent slots = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
			EntitySlotInfo slot;
			if (slots)
				slot = slots.GetSlotByName(m_sFoldSlot);

			if (!slot)
			{
				Print("MTQ_HatchFoldComponent on " + owner.GetPrefabData().GetPrefabName() + " has no slot \"" + m_sFoldSlot + "\"", LogLevel.ERROR);
				ClearEventMask(owner, EntityEvent.FRAME);
				return;
			}

			m_Leaf = slot.GetAttachedEntity();
			if (!m_Leaf)
				return;

			m_Leaf.GetLocalTransform(m_vRest);
		}

		float open = Math.AbsFloat(m_Door.GetNormalizedDoorState());
		if (open == m_fOpen)
			return;

		m_fOpen = open;
		// The fold hinge is parallel to the door's, the local up axis of both leaves.
		float radians = open * m_fFoldDegrees * Math.DEG2RAD;
		float cos = Math.Cos(radians);
		float sin = Math.Sin(radians);
		vector turned[4];
		turned[0] = m_vRest[0] * cos - m_vRest[2] * sin;
		turned[1] = m_vRest[1];
		turned[2] = m_vRest[0] * sin + m_vRest[2] * cos;
		turned[3] = m_vRest[3];
		m_Leaf.SetLocalTransform(turned);
	}
}
