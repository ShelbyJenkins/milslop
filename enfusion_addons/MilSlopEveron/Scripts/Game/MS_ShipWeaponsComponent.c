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

[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Configures the ship's CIWS mounts.")]
class MS_ShipWeaponsComponentClass : ScriptComponentClass
{
}

class MS_ShipWeaponsComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Also engage the ship faction's enemies. Incoming rocket and missile defense is always active.")]
	protected bool m_bWeaponsEnabled;

	[Attribute(desc: "Arc of the turret in each slot. A turret without one turns all the way round.")]
	protected ref array<ref MS_ShipTurretArc> m_aTurretArcs;

	Faction GetEngagementFaction()
	{
		if (!m_bWeaponsEnabled)
			return null;

		FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(GetOwner().FindComponent(FactionAffiliationComponent));
		if (affiliation)
			return affiliation.GetDefaultAffiliatedFaction();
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
