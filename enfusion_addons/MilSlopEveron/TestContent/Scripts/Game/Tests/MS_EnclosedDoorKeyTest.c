class MS_EnclosedDoorKeyTest
{
	protected ref array<TNodeId> m_Handles = {};
	protected ref array<vector> m_Before = {}, m_Last = {};
	protected int m_iAdjacent, m_iBeforeFlags, m_iPresses, m_iDownEvents;
	protected float m_fStarted, m_fStable;
	protected bool m_bCanvasOpening;
	protected InputManager m_Input;
	protected string m_sActionAtPress;

	array<TNodeId> GetHandles() { return m_Handles; }

	bool Begin(Vehicle car, string name, BaseCompartmentSlot source, out string reason)
	{
		// The M151 canvas leaves the entries open.
		m_bCanvasOpening = name == "MS_M151A2_Transport";
		array<string> panels = {"L01", "R01", "L02", "R02"};
		m_iAdjacent = 1;
		if (source.GetCompartmentName() == "Passenger_l02") m_iAdjacent = 2;
		if (source.GetCompartmentName() == "Passenger_r02") m_iAdjacent = 3;
		if (m_bCanvasOpening)
		{
			array<int> indices = {};
			source.GetAvailableDoorIndices(indices);
			if (indices.IsEmpty() || !source.GetManager().IsDoorFake(indices[0])) { reason = "source doorway must be an open canvas entry"; return false; }
			BaseCompartmentDoor doorway = source.GetManager().GetDoor(indices[0]);
			if (!doorway || doorway.GetAnimDoorIndex() != m_iAdjacent) { reason = "wrong adjacent M151 entry"; return false; }
		}
		Animation model = car.GetAnimation();
		if (!model) { reason = "missing vehicle skeleton"; return false; }
		if (!m_bCanvasOpening)
		{
			foreach (string panel : panels)
			{
				string pivot = "v_door_" + panel + "_handle";
				TNodeId bone = model.GetBoneIndex(pivot);
				if (bone == -1) { pivot.ToLower(); bone = model.GetBoneIndex(pivot); }
				if (bone == -1) { reason = "missing stock handle " + pivot; return false; }
				m_Handles.Insert(bone);
			}
		}
		m_Input = GetGame().GetInputManager();
		m_Input.AddActionListener("VehicleDoorToggle", EActionTrigger.DOWN, OnDoorDown);
		m_fStarted = car.GetWorld().GetWorldTime();
		return true;
	}

	protected void OnDoorDown() { m_iDownEvents++; }

	void Stop()
	{
		if (!m_Input) return;
		m_Input.SetActionValue("VehicleDoorToggle", 0);
		m_Input.RemoveActionListener("VehicleDoorToggle", EActionTrigger.DOWN, OnDoorDown);
		m_Input = null;
	}

	protected string NativeActionAtPress(Vehicle car, bool open)
	{
		BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(car.FindComponent(BaseActionsManagerComponent));
		array<BaseUserAction> actions = {};
		manager.GetActionsList(actions);
		IEntity player = SCR_PlayerController.GetLocalControlledEntity();
		foreach (BaseUserAction action : actions)
		{
			VehicleDoorUserAction door = VehicleDoorUserAction.Cast(action);
			if (!door || door.GetDoorIndex() != m_iAdjacent) continue;
			if (open && !SCR_CloseVehicleDoorUserAction.Cast(door)) continue;
			if (!open && !SCR_OpenVehicleDoorUserAction.Cast(door)) continue;
			bool permitted = door.CanBePerformed(player);
			BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(car.FindComponent(BaseCompartmentManagerComponent));
			CompartmentAccessComponent access = ChimeraCharacter.Cast(player).GetCompartmentAccessComponent();
			return string.Format("%1 shown=%2 permitted=%3 reason=%4 access=%5", door.ClassName(), door.CanBeShown(player), permitted, door.GetCannotPerformReason(), access.CanAccessDoor(car, compartments, door.GetDoorIndex()));
		}
		return "no panel action";
	}

	int Tick(Vehicle car, bool seated, out string reason)
	{
		float now = car.GetWorld().GetWorldTime();
		if (m_iDownEvents > m_iPresses) { reason = "one held press triggered the door action twice"; return -1; }
		if (m_iPresses && m_iDownEvents < m_iPresses && now - m_fStarted < 200)
			m_Input.SetActionValue("VehicleDoorToggle", 1);
		else if (m_iPresses && now - m_fStarted >= 150)
			m_Input.SetActionValue("VehicleDoorToggle", 0);
		if (!seated) { reason = "rider left the source seat"; return -1; }
		if (SCR_PlayerController.GetLocalControlledEntity().GetRootParent() == car) { reason = "door check left the rider in the vehicle collision hierarchy"; return -1; }
		BaseCompartmentManagerComponent doors = BaseCompartmentManagerComponent.Cast(car.FindComponent(BaseCompartmentManagerComponent));
		int flags;
		int doorCount = m_Handles.Count();
		if (m_bCanvasOpening) doorCount = 2;
		for (int door = 0; door < doorCount; door++)
			if (doors.IsDoorOpen(door)) flags |= 1 << door;
		float travel;
		foreach (int i, TNodeId bone : m_Handles)
		{
			vector mat[4];
			if (!car.GetAnimation().GetBoneMatrix(bone, mat)) { reason = "could not read panel transform"; return -1; }
			vector p = mat[3];
			if (m_Last.Count() == i) { m_Last.Insert(p); m_Before.Insert(p); }
			if (vector.DistanceSq(p, m_Last[i]) > 0.003 * 0.003) { m_Last[i] = p; m_fStable = 0; }
			if (!m_iPresses) m_Before[i] = p;
			float distance = vector.Distance(p, m_Before[i]);
			if (i == m_iAdjacent) travel = distance;
			else if (distance > 0.03) { reason = "another physical panel moved index=" + i; return -1; }
		}
		IEntity doorUser;
		if (!m_bCanvasOpening) doorUser = doors.GetDoorUser(m_iAdjacent);
		bool active = GetGame().GetInputManager().IsActionActive("VehicleDoorToggle");
		if (doorUser || !active) m_fStable = 0;
		if (!m_fStable) m_fStable = now;
		if (!m_iPresses) m_iBeforeFlags = flags;
		int changed = flags ^ m_iBeforeFlags;
		if (now - m_fStarted > 6000)
		{
			string panels;
			foreach (int index, vector position : m_Last) panels += string.Format(" %1=%2", index, vector.Distance(position, m_Before[index]));
			reason = string.Format("press=%1 downEvents=%2 adjacent=%3 flags=%4->%5 handle travel(m)%6 doorUser=%7 actionActive=%8 at press=%9", m_iPresses, m_iDownEvents, m_iAdjacent, m_iBeforeFlags, flags, panels, doorUser, active, m_sActionAtPress);
			return -1;
		}
		int expected;
		if (!m_bCanvasOpening && m_iPresses == 1) expected = 1 << m_iAdjacent;
		if (m_bCanvasOpening && changed) { reason = "canvas doorway changed a door"; return -1; }
		if (!m_bCanvasOpening && (changed & ~(1 << m_iAdjacent))) { reason = "unrelated door state changed"; return -1; }
		if (changed != expected || m_iDownEvents != m_iPresses || now - m_fStable < 350 || now - m_fStarted < 700) return 0;
		if (!m_bCanvasOpening && ((m_iPresses == 1 && travel < 0.25) || (m_iPresses == 2 && travel > 0.03))) return 0;
		if (m_iPresses == 2) return 1;
		m_iPresses++;
		m_fStarted = now;
		m_fStable = 0;
		if (!m_bCanvasOpening) m_sActionAtPress = NativeActionAtPress(car, (flags & (1 << m_iAdjacent)) != 0);
		m_Input.SetActionValue("VehicleDoorToggle", 1);
		return 0;
	}
}
