//! Exclude a floating structure's momentum change from vehicle crash damage:
//! ordinary dock motion otherwise overwhelms the vehicle's collision threshold.
modded class SCR_VehicleDamageManagerComponent
{
	override protected void OnFilteredContact(IEntity owner, IEntity other, Contact contact)
	{
		super.OnFilteredContact(owner, other, contact);
		if (!m_CurrentCollisions || !BB_SupportBoxesComponent.IsStaticToVehicleCrashes(other))
			return;

		foreach (SCR_CollisionDamageContainer collision : m_CurrentCollisions)
		{
			if (collision.m_Other != other)
				continue;

			collision.m_fTotalMomentumOther = 0;
			collision.m_fDamageShare = 1;
			break;
		}
	}
}
