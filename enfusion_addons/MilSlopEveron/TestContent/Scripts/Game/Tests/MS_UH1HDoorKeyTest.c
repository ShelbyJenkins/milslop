class MS_UH1HDoorKeyTest
{
	// The order matches the actual doors on the airframe, independent of the seat assemblies.
	protected static const ref array<string> HANDLES = {"v_door_R01_handle_interior", "v_door_L01_handle_interior", "v_door_L03_handle", "v_door_R03_handle"};
	protected ref array<vector> m_Before = {};
	protected int m_iPresses;
	protected float m_fPressed, m_fSettled;
	protected bool m_bStartedOpen;

	// Returns zero while waiting, one on success, and minus one on failure.
	int Tick(Vehicle helicopter, string source, bool stillSeated, float now, out string reason)
	{
		if (!m_fPressed) m_fPressed = now;
		if (m_iPresses && now - m_fPressed >= 150) GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 0);
		if (!stillSeated) { reason = "rider left seat"; return -1; }
		Animation animation = helicopter.GetAnimation();
		BaseCompartmentManagerComponent doors = BaseCompartmentManagerComponent.Cast(helicopter.FindComponent(BaseCompartmentManagerComponent));
		if (!animation || !doors) { reason = "missing airframe animation or doors"; return -1; }

		int slider = 3;
		if (source.Contains("_l")) slider = 2;
		vector target;
		bool ready = true;
		foreach (int i, string handle : HANDLES)
		{
			TNodeId bone = animation.GetBoneIndex(handle);
			vector pose[4];
			bool found = animation.GetBoneMatrix(bone, pose);
			if (bone == -1 || !found) { reason = "missing " + handle; return -1; }
			if (!m_iPresses)
			{
				if (!AtEndpoint(i, pose[3], doors.IsDoorOpen(i))) ready = false;
				if (i == m_Before.Count()) m_Before.Insert(pose[3]);
				else if (vector.DistanceSq(pose[3], m_Before[i]) > 0.005 * 0.005)
				{
					m_Before[i] = pose[3];
					m_fSettled = 0;
				}
			}
			else if (i == slider) target = pose[3];
			else if (vector.DistanceSq(pose[3], m_Before[i]) > 0.03 * 0.03) { reason = "other panel moved: " + handle; return -1; }
		}
		if (!m_iPresses)
		{
			if (now - m_fPressed > 6000) { reason = "doors did not settle before first press"; return -1; }
			if (!ready) { m_fSettled = 0; return 0; }
			if (!m_fSettled) m_fSettled = now;
			if (now - m_fSettled < 300) return 0;
			m_bStartedOpen = doors.IsDoorOpen(slider);
			Press(now);
			return 0;
		}
		vector initial = m_Before[slider];
		if (now - m_fPressed > 6000)
		{
			reason = string.Format("press %1 timed out, handle %2 -> %3", m_iPresses, initial, target);
			return -1;
		}
		bool expectedOpen = m_bStartedOpen;
		if (m_iPresses == 1) expectedOpen = !expectedOpen;
		if (doors.IsDoorOpen(slider) != expectedOpen || !AtEndpoint(slider, target, expectedOpen))
		{
			m_fSettled = 0;
			return 0;
		}
		if (!m_fSettled) m_fSettled = now;
		if (now - m_fSettled < 300) return 0;
		if (m_iPresses == 1)
		{
			Press(now);
			return 0;
		}
		reason = "adjacent slider opened and closed with rider attached";
		return 1;
	}

	// Hull-local handle positions measured on both sides of the stock helicopter.
	protected bool AtEndpoint(int door, vector position, bool open)
	{
		position[0] = Math.AbsFloat(position[0]);
		if (door < 2)
		{
			if (open) return position[0] >= 1.82;
			return vector.DistanceSq(position, "1.0109 1.3205 2.1361") <= 0.035 * 0.035;
		}
		vector endpoint = "1.2444 1.4941 1.2305";
		if (open) endpoint = "1.2165 1.4941 -0.7115";
		return vector.DistanceSq(position, endpoint) <= 0.035 * 0.035;
	}

	protected void Press(float now)
	{
		GetGame().GetInputManager().SetActionValue("VehicleDoorToggle", 1);
		m_iPresses++;
		m_fPressed = now;
		m_fSettled = 0;
	}
}
