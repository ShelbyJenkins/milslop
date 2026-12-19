// Reforger refuses a seat to anyone hostile to a vehicle's affiliated faction, so a vehicle
// never holds one; its crew's faction is its perceived faction instead.
modded class SCR_VehicleFactionAffiliationComponent
{
	protected PerceivableComponent m_MS_Perceivable;

	override event void OnPostInit(IEntity owner)
	{
		m_MS_Perceivable = PerceivableComponent.Cast(owner.FindComponent(PerceivableComponent));
		super.OnPostInit(owner);
	}

	// Reforger's count of a new occupant, without its faction rule that throws out an enemy.
	override protected void OnCompartmentEntered(IEntity vehicle, IEntity occupant, BaseCompartmentSlot compartment, bool move)
	{
		if (!SCR_ChimeraCharacter.Cast(occupant))
			return;

		m_iOccupantCount++;
		UpdateOccupantsCount();
	}

	// A vehicle keeps the faction of the crew that boarded it first while any of them is aboard,
	// then takes the faction of whoever remains.
	override void UpdateOccupantsCount(IEntity ignoreOccupant = null)
	{
		super.UpdateOccupantsCount(ignoreOccupant);
		SCR_BaseCompartmentManagerComponent compartments = SCR_BaseCompartmentManagerComponent.Cast(GetOwner().FindComponent(SCR_BaseCompartmentManagerComponent));
		if (!m_MS_Perceivable || !compartments || !IsVehicleOccupied())
			return;

		Faction held = m_MS_Perceivable.GetPerceivedFactionOverride();
		Faction remaining;
		array<IEntity> occupants = {};
		compartments.GetOccupants(occupants);
		foreach (IEntity occupant : occupants)
		{
			SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(occupant);
			if (!character || occupant == ignoreOccupant || !MP_VehicleCrew.IsAlive(character))
				continue;

			Faction faction = character.GetFaction();
			if (held && faction && (faction == held || faction.IsFactionFriendly(held)))
				return;
			if (!remaining)
				remaining = faction;
		}
		if (remaining)
			MS_SetPerceivedFaction(remaining);
	}

	override void ClearAffiliatedFaction()
	{
		super.ClearAffiliatedFaction();
		MS_SetPerceivedFaction(null);
	}

	protected void MS_SetPerceivedFaction(Faction faction)
	{
		if (m_MS_Perceivable)
			m_MS_Perceivable.SetPerceivedFactionOverride(faction);
	}
}
