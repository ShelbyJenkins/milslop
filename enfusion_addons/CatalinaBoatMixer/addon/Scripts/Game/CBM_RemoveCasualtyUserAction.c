//! Remove boat casualties through the authored teleport exit, including from a standing user.
class CBM_RemoveCasualtyUserAction : SCR_RemoveCasualtyUserAction
{
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!CanBeShown(pUserEntity) || !CanBePerformed(pUserEntity))
			return;

		BaseCompartmentSlot slot = GetCompartmentSlot();
		ChimeraCharacter casualty = ChimeraCharacter.Cast(slot.GetOccupant());
		CompartmentAccessComponent access = casualty.GetCompartmentAccessComponent();
		if (!access)
			return;

		int doorIndex = GetRelevantDoorIndex(pUserEntity);
		if (doorIndex < 0)
			doorIndex = slot.PickDoorIndexForPoint(pUserEntity.GetOrigin());
		CompartmentDoorInfo door = slot.GetManager().GetDoorInfo(doorIndex);
		PointInfo point = slot.GetOverridenExitTeleportPointInfo();
		if (!point && door)
			point = door.GetExitTeleportPointInfo();
		if (!point && door && door.UseTeleportForGetOut())
			point = door.GetEntryPointInfo();
		if (!point)
			return;

		vector transform[4];
		point.GetWorldTransform(transform);
		if (!access.GetOutVehicle_NoDoor(transform, true, false, true))
			return;

		if (slot.IsPiloting())
		{
			CarControllerComponent car = CarControllerComponent.Cast(slot.GetController());
			if (car)
				car.SetPersistentHandBrake(true);
		}
	}
}
