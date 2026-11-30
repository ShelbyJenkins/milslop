[BaseContainerProps(), SCR_BaseContainerCustomTitleField("m_sSlot")]
class MS_ShipTurretArc
{
	[Attribute(desc: "Name of the ship's slot that holds the turret.")]
	string m_sSlot;

	[Attribute("-180 180 0", UIWidgets.Auto, "Degrees either side of the turret's heading that it sweeps and fires within: x = left, y = right, each between -180 and 180.")]
	vector m_vLimitHorizontal;

	[Attribute("-90", UIWidgets.Auto, "Minimum aiming elevation in degrees relative to the mount. Negative values allow depression.")]
	float m_fMinElevation;
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Switches on the AutoTurretCore turrets mounted on this ship and sets each one's arc.")]
class MS_ShipWeaponsComponentClass : ScriptComponentClass
{
}

class MS_ShipWeaponsComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Switch on the auto turrets mounted on this ship. Switched off, they cost no frames.")]
	protected bool m_bWeaponsEnabled;

	[Attribute(desc: "Arc of the turret in each slot. A turret without one turns all the way round.")]
	protected ref array<ref MS_ShipTurretArc> m_aTurretArcs;

	//! The ship carrying this turret, when that ship has its weapons switched on.
	static MS_ShipWeaponsComponent FindEnabled(IEntity turret)
	{
		for (IEntity parent = turret.GetParent(); parent; parent = parent.GetParent())
		{
			MS_ShipWeaponsComponent weapons = MS_ShipWeaponsComponent.Cast(parent.FindComponent(MS_ShipWeaponsComponent));
			if (weapons)
			{
				if (weapons.m_bWeaponsEnabled)
					return weapons;

				return null;
			}
		}

		return null;
	}

	//! The arc set for the turret in one of this ship's slots.
	MS_ShipTurretArc GetArc(IEntity turret)
	{
		SlotManagerComponent slots = SlotManagerComponent.Cast(GetOwner().FindComponent(SlotManagerComponent));
		if (!slots || !m_aTurretArcs)
			return null;

		foreach (MS_ShipTurretArc arc : m_aTurretArcs)
		{
			EntitySlotInfo slot = slots.GetSlotByName(arc.m_sSlot);
			if (slot && slot.GetAttachedEntity() == turret)
				return arc;
		}

		return null;
	}
}
