// Native vehicle movement has an authoritative simulation AND owner prediction.
// Owner-only forces are reconciled away by NwkCarMovement (observed live).
// Loose NwkPhysicsMovement props retain the single-owner force path.
class LLG_PhysicsAuthority
{
	static bool CanSimulate(IEntity target)
	{
		if (!target || target.IsDeleted())
			return false;

		RplComponent replication = RplComponent.Cast(target.FindComponent(RplComponent));
		if (replication)
		{
			if (target.FindComponent(VehicleBaseSimulation))
				return !replication.IsProxy() || replication.IsOwnerProxy();
			return replication.IsOwner();
		}

		return !Replication.IsClient();
	}
}
