class MS_S105SeatDoorTest
{
	protected static const ref array<string> DOOR_SEATS = {"PilotCompartment", "Passenger_r01", "Passenger_l02", "Passenger_r02"};
	protected int m_iInitialPose = -1;
	protected int m_iDoor;
	protected float m_fPressedAt;
	protected bool m_bReleased;
	protected bool m_bRestoring;

	static int DoorForSeat(BaseCompartmentSlot slot)
	{
		return DOOR_SEATS.Find(slot.GetCompartmentName());
	}

	static int DoorMask(BaseCompartmentManagerComponent manager)
	{
		int mask;
		for (int i = 0; i < DOOR_SEATS.Count(); i++)
		{
			if (manager.IsDoorOpen(i)) mask |= 1 << i;
		}
		return mask;
	}

	bool RestoreAfterFailure(ChimeraCharacter player, BaseCompartmentSlot slot)
	{
		if (m_iInitialPose < 0) return true;
		float now = GetGame().GetWorld().GetWorldTime();
		IEntity car = slot.GetVehicle();
		for (int index = 0; index < DOOR_SEATS.Count(); index++)
		{
			bool target = (m_iInitialPose & (1 << index)) != 0;
			if (slot.GetManager().IsDoorOpen(index) == target) continue;
			if (now - m_fPressedAt < 1500) return false;
			CompartmentAccessComponent access = player.GetCompartmentAccessComponent();
			if (target) access.OpenDoor(car, ECharacterDoorAnimType.NO_CHARACTER_ANIM, index);
			else access.CloseDoor(car, ECharacterDoorAnimType.NO_CHARACTER_ANIM, index);
			m_fPressedAt = now;
			return false;
		}
		int intermediate;
		int pose = MS_S105DoorGeometry.Read(car, intermediate);
		return pose == m_iInitialPose && intermediate == 0;
	}

	string Tick(ChimeraCharacter player, STS_Seat seat, out bool complete)
	{
		complete = false;
		if (!seat || STS_VehicleComponent.GetSeatOf(player) != seat || seat.GetSlot().GetAttachedEntity() != player)
			return "door_key_lost_rider";

		BaseCompartmentSlot slot = seat.GetCompartment();
		BaseCompartmentManagerComponent manager = slot.GetManager();
		float now = GetGame().GetWorld().GetWorldTime();
		int intermediate;
		int pose = MS_S105DoorGeometry.Read(seat.GetVehicle(), intermediate);
		if (pose < 0) return "door_key_missing_handle_bone";
		int flags = DoorMask(manager);
		if (m_iInitialPose < 0)
		{
			m_iDoor = DoorForSeat(slot);
			if (m_iDoor < 1) return "door_key_unknown_passenger";
			for (int i = 0; i < DOOR_SEATS.Count(); i++)
			{
				if (!manager.GetDoorInfo(i) || manager.IsDoorFake(i)) return "door_key_missing_door_" + i;
			}
			if (intermediate != 0 || pose != flags) return string.Format("door_key_initial_pose_flags_%1_model_%2_intermediate_%3", flags, pose, intermediate);
			m_iInitialPose = pose;
			Press(now);
			return "";
		}

		int adjacent = 1 << m_iDoor;
		if (((intermediate | (m_iInitialPose ^ pose)) & ~adjacent) != 0) return "door_key_other_model_moved";
		if (((m_iInitialPose ^ flags) & ~adjacent) != 0) return "door_key_changed_other_door";

		float elapsed = now - m_fPressedAt;
		if (!m_bReleased && elapsed >= 150)
		{
			GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
			m_bReleased = true;
			return "";
		}
		if (elapsed < 1500) return "";
		int expected = m_iInitialPose;
		if (!m_bRestoring) expected ^= adjacent;
		if (flags != expected || pose != expected || intermediate != 0)
		{
			if (elapsed >= 4500) return string.Format("door_key_expected_%1_flags_%2_model_%3_intermediate_%4", expected, flags, pose, intermediate);
			return "";
		}
		if (m_bRestoring)
		{
			complete = true;
			return "";
		}
		m_bRestoring = true;
		Press(now);
		return "";
	}

	protected void Press(float now)
	{
		GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 1);
		m_bReleased = false;
		m_fPressedAt = now;
	}
}
