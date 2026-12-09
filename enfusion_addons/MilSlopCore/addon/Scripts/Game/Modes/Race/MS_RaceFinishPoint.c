[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Race finish at a point, or by entering the parent vehicle's pilot seat. The final course leg and standings follow this target.", color: "70 255 100 255")]
class MS_RaceFinishPointEntityClass : GenericEntityClass {}

class MS_RaceFinishPointEntity : GenericEntity
{
	[Attribute("0", UIWidgets.CheckBox, "Finish by entering the parent vehicle's pilot seat. Distance and timeout standings use that seat's first entry point. Off finishes when the racer reaches this entity.")]
	bool m_bEnterPilotSeat;
	[Attribute("3", UIWidgets.EditBox, "Finish radius in metres when Enter Pilot Seat is off.", "0.1 100 0.1")]
	float m_fRadius;

	IEntity GetFinishVehicle()
	{
		IEntity parent = GetParent();
		while (parent && !parent.FindComponent(BaseVehicleControllerComponent)) parent = parent.GetParent();
		return parent;
	}

	protected PointInfo GetEntryPoint()
	{
		IEntity vehicle = GetFinishVehicle();
		if (!vehicle) return null;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(vehicle);
		// Workbench has compartments before the controller selects its active pilot.
		if (!seat)
		{
			BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(vehicle.FindComponent(BaseCompartmentManagerComponent));
			if (!manager) return null;
			array<BaseCompartmentSlot> slots = {};
			manager.GetCompartments(slots);
			foreach (BaseCompartmentSlot slot : slots)
			{
				if (PilotCompartmentSlot.Cast(slot)) { seat = slot; break; }
			}
		}
		if (!seat || !seat.GetManager()) return null;
		array<int> doors = {};
		seat.GetAvailableDoorIndices(doors);
		if (doors.IsEmpty()) return null;
		CompartmentDoorInfo door = seat.GetManager().GetDoorInfo(doors[0]);
		if (!door) return null;
		return door.GetEntryPointInfo();
	}

	bool Validate(out string reason)
	{
		reason = "";
		if (m_bEnterPilotSeat && !GetEntryPoint())
			reason = "seat finish point requires a parent vehicle with a pilot seat and entry point";
		else if (!m_bEnterPilotSeat && m_fRadius <= 0)
			reason = "finish point radius must be positive";
		return reason.IsEmpty();
	}

	vector GetFinishPosition()
	{
		PointInfo entry;
		if (m_bEnterPilotSeat) entry = GetEntryPoint();
		if (!entry) return GetOrigin();
		vector transform[4];
		entry.GetWorldTransform(transform);
		return transform[3];
	}

	bool HasFinished(IEntity character)
	{
		if (!MP_VehicleCrew.IsConscious(character)) return false;
		if (m_bEnterPilotSeat) return MP_VehicleCrew.IsPilotSeated(GetFinishVehicle(), character);
		return vector.Distance(character.GetOrigin(), GetFinishPosition()) <= m_fRadius;
	}

	bool UsesProximityStandings() { return true; }
}
