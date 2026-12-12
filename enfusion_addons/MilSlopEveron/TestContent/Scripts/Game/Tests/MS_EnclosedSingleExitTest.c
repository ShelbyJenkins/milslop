class MS_EnclosedSingleExitTest
{
	protected ref MS_S105ExitTap m_Tap = new MS_S105ExitTap();
	protected ChimeraCharacter m_Player;
	protected Vehicle m_Car, m_Stock;
	protected BaseCompartmentSlot m_Seat;
	protected BaseCompartmentManagerComponent m_Doors;
	protected ref set<int> m_DoorIndices = new set<int>();
	protected ref array<TNodeId> m_Handles;
	protected ref array<vector> m_StartHandles = {}, m_CurrentHandles = {}, m_ShootingEndHandles = {};
	protected ref array<float> m_PeakTravel = {}, m_ShootingPeakTravel = {};
	protected float m_fStarted, m_fSettled, m_fLastSetup;
	protected bool m_bTapping, m_bSawAnimation, m_bShootingAnimation;
	protected int m_iStartDoors, m_iMovedDoors, m_iShootingDoors, m_iShootingEndDoors;
	protected vector m_vShootingExit;

	void Begin(Vehicle car, BaseCompartmentSlot seat, ChimeraCharacter player, Vehicle stock, array<TNodeId> handles)
	{
		m_Player = player;
		m_Car = car;
		m_Seat = seat;
		m_Stock = stock;
		m_Handles = handles;
		m_CurrentHandles.Resize(handles.Count());
		m_Doors = BaseCompartmentManagerComponent.Cast(car.FindComponent(BaseCompartmentManagerComponent));
		BaseActionsManagerComponent actions = BaseActionsManagerComponent.Cast(car.FindComponent(BaseActionsManagerComponent));
		array<BaseUserAction> available = {};
		actions.GetActionsList(available);
		foreach (BaseUserAction action : available)
		{
			VehicleDoorUserAction door = VehicleDoorUserAction.Cast(action);
			if (door && door.GetOwner() == car && !m_Doors.IsDoorFake(door.GetDoorIndex()))
				m_DoorIndices.Insert(door.GetDoorIndex());
		}
		m_iStartDoors = DoorMask();
		StartTap();
	}

	protected int DoorMask()
	{
		int mask;
		foreach (int index : m_DoorIndices)
			if (m_Doors.IsDoorOpen(index)) mask |= 1 << index;
		return mask;
	}

	protected void StartTap()
	{
		m_Tap.Begin(false);
		m_bTapping = true;
		m_bSawAnimation = false;
		m_iMovedDoors = 0;
		m_StartHandles.Clear();
		m_PeakTravel.Clear();
		m_fSettled = 0;
		m_fStarted = GetGame().GetWorld().GetWorldTime();
	}

	int Tick(out string reason)
	{
		float now = GetGame().GetWorld().GetWorldTime();
		CompartmentAccessComponent access = m_Player.GetCompartmentAccessComponent();
		if (now - m_fStarted > 15000)
		{
			m_Tap.Stop();
			reason = string.Format("Get Out timed out on %1: tapping=%2 native seat occupied=%3 doors=%4 start=%5", m_Car.GetName(), m_bTapping, m_Seat.GetOccupant() == m_Player, DoorMask(), m_iStartDoors);
			return -1;
		}
		if (!m_bTapping)
		{
			if (access.IsGettingIn() || access.IsGettingOut() || m_Player.GetCharacterController().IsChangingItem()) return 0;
			if (access.GetCompartment() != m_Seat || m_Seat.GetOccupant() != m_Player)
			{
				m_fSettled = 0;
				if (!access.IsInCompartment() && now - m_fLastSetup >= 750)
				{
					access.GetInVehicle(m_Seat.GetOwner(), m_Seat, true, -1, ECloseDoorAfterActions.INVALID, false);
					m_fLastSetup = now;
				}
				return 0;
			}
			if (DoorMask() != m_iStartDoors)
			{
				m_fSettled = 0;
				if (now - m_fLastSetup < 750) return 0;
				foreach (int index : m_DoorIndices)
				{
					bool open = (m_iStartDoors & (1 << index)) != 0;
					if (open == m_Doors.IsDoorOpen(index)) continue;
					if (open) access.OpenDoor(m_Car, ECharacterDoorAnimType.NO_CHARACTER_ANIM, index);
					else access.CloseDoor(m_Car, ECharacterDoorAnimType.NO_CHARACTER_ANIM, index);
					m_fLastSetup = now;
					break;
				}
				return 0;
			}
			// Native flags change before the door reaches its stop. A control door
			// still swinging here would be counted as motion caused by the X tap.
			foreach (int i, TNodeId bone : m_Handles)
			{
				vector handle[4];
				if (!m_Car.GetAnimation().GetBoneMatrix(bone, handle)) { reason = "Could not read stock door handle " + i; return -1; }
				if (vector.DistanceSq(handle[3], m_StartHandles[i]) <= 0.03 * 0.03) continue;
				m_fSettled = 0;
				return 0;
			}
			if (!m_fSettled) m_fSettled = now;
			if (now - m_fSettled >= 750) StartTap();
			return 0;
		}

		bool tapped;
		bool panelsMoving;
		foreach (int i, TNodeId bone : m_Handles)
		{
			vector handle[4];
			if (!m_Car.GetAnimation().GetBoneMatrix(bone, handle))
			{
				m_Tap.Stop();
				reason = string.Format("Could not measure door handle %1 on %2", i, m_Car.GetName());
				return -1;
			}
			if (m_StartHandles.Count() == i)
			{
				m_StartHandles.Insert(handle[3]);
				m_PeakTravel.Insert(0);
			}
			else if (vector.DistanceSq(m_CurrentHandles[i], handle[3]) > 0.003 * 0.003)
				panelsMoving = true;
			m_CurrentHandles[i] = handle[3];
			m_PeakTravel[i] = Math.Max(m_PeakTravel[i], vector.Distance(m_StartHandles[i], handle[3]));
		}
		reason = m_Tap.Tick(tapped);
		if (!reason.IsEmpty()) { m_Tap.Stop(); return -1; }
		m_bSawAnimation = m_bSawAnimation || access.IsGettingOut();
		int doors = DoorMask();
		m_iMovedDoors |= doors ^ m_iStartDoors;
		if (!tapped || panelsMoving || access.IsInCompartment() || access.IsGettingIn() || access.IsGettingOut() || m_Player.GetCharacterController().IsFalling() || STS_VehicleComponent.GetSeatOf(m_Player) || m_Seat.GetOccupant())
		{
			m_fSettled = 0;
			return 0;
		}
		if (!m_fSettled) m_fSettled = now;
		if (now - m_fSettled < 750) return 0;
		m_Tap.Stop();

		vector feet = m_Player.GetOrigin();
		vector exitPosition = m_Car.CoordToLocal(feet);
		// The two parked cars settle on their suspensions independently. Measure exit
		// side and fore/aft position from the car, and standing height from the ground.
		TraceParam ground = new TraceParam();
		ground.Start = feet + vector.Up * 0.25;
		ground.End = feet - vector.Up;
		ground.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		ground.LayerMask = EPhysicsLayerDefs.Character;
		ground.Exclude = m_Player;
		float fraction = m_Car.GetWorld().TraceMove(ground, null);
		vector surface = vector.Lerp(ground.Start, ground.End, fraction);
		exitPosition[1] = feet[1] - surface[1];
		if (fraction >= 1 || (ground.TraceEnt && ground.TraceEnt.GetRootParent() == m_Car))
		{
			reason = string.Format("Get Out did not end on the ground beside the vehicle: %1", exitPosition);
			return -1;
		}
		if (m_Car == m_Stock)
		{
			foreach (int i, vector end : m_CurrentHandles)
			{
				if (Math.AbsFloat(m_PeakTravel[i] - m_ShootingPeakTravel[i]) <= 0.08 && vector.Distance(end, m_ShootingEndHandles[i]) <= 0.03) continue;
				reason = string.Format("Get Out moved physical panel %1 differently: peak travel %2/%3 m, final handles %4/%5", i, m_ShootingPeakTravel[i], m_PeakTravel[i], m_ShootingEndHandles[i], end);
				return -1;
			}
			if (Math.AbsFloat(m_vShootingExit[1]) > 0.25 || Math.AbsFloat(exitPosition[1]) > 0.25)
			{
				reason = string.Format("Get Out ended above or below the floor: shooting=%1 m stock=%2 m", m_vShootingExit[1], exitPosition[1]);
				return -1;
			}
			if (!m_bSawAnimation || !m_bShootingAnimation || m_iMovedDoors != m_iShootingDoors || doors != m_iShootingEndDoors || vector.Distance(exitPosition, m_vShootingExit) > 0.5)
			{
				reason = string.Format("Get Out differs from stock: animation %1/%2, moving doors %3/%4, end doors %5/%6, exit %7/%8", m_bShootingAnimation, m_bSawAnimation, m_iShootingDoors, m_iMovedDoors, m_iShootingEndDoors, doors, m_vShootingExit, exitPosition);
				return -1;
			}
			return 1;
		}

		m_bShootingAnimation = m_bSawAnimation;
		m_ShootingEndHandles.Copy(m_CurrentHandles);
		m_ShootingPeakTravel.Copy(m_PeakTravel);
		m_iShootingDoors = m_iMovedDoors;
		m_iShootingEndDoors = doors;
		m_vShootingExit = exitPosition;
		m_Car = m_Stock;
		if (!m_Car) { reason = "missing native control vehicle"; return -1; }
		m_Doors = BaseCompartmentManagerComponent.Cast(m_Car.FindComponent(BaseCompartmentManagerComponent));
		m_Seat = m_Doors.FindCompartmentByName(m_Seat.GetCompartmentName());
		if (!m_Seat || STS_VehicleComponent.FindSeat(m_Seat)) { reason = "missing native control seat"; return -1; }
		m_bTapping = false;
		m_fStarted = now;
		m_fLastSetup = now;
		m_fSettled = 0;
		return 0;
	}
}
