// Each peer needs dynamic contact before its local driver reaches a replicated prop.
class TP_TireActivity
{
	protected static const int REFRESH_MS = 250;
	protected static const int ABSENCE_MS = 3000;
	protected static const float CELL = 4;
	protected static ref TP_TireActivity s_Instance;

	protected SCR_EditableEntityCore m_Core;
	protected ref set<IEntity> m_Subjects = new set<IEntity>();
	protected ref set<int> m_Cells = new set<int>();
	protected ref map<IEntity, int> m_AbsentSince = new map<IEntity, int>();

	static void Register(IEntity owner)
	{
		if (!s_Instance)
		{
			s_Instance = new TP_TireActivity();
			GetGame().GetCallqueue().CallLater(s_Instance.Refresh, REFRESH_MS, true);
		}
		s_Instance.m_AbsentSince.Set(owner, 0);
	}

	static void Unregister(IEntity owner)
	{
		if (!s_Instance) return;
		s_Instance.m_AbsentSince.Remove(owner);
		if (!s_Instance.m_AbsentSince.IsEmpty()) return;
		if (GetGame()) GetGame().GetCallqueue().Remove(s_Instance.Refresh);
		if (s_Instance.m_Core)
		{
			s_Instance.m_Core.Event_OnEntityRegistered.Remove(s_Instance.OnRegistered);
			s_Instance.m_Core.Event_OnEntityUnregistered.Remove(s_Instance.OnUnregistered);
		}
		s_Instance = null;
	}

	protected void OnRegistered(SCR_EditableEntityComponent entity)
	{
		if (!entity) return;
		EEditableEntityType type = entity.GetEntityType();
		if (type != EEditableEntityType.CHARACTER && type != EEditableEntityType.VEHICLE) return;
		IEntity subject = entity.GetOwner();
		if (!subject || !m_Subjects.Insert(subject)) return;
		if (!m_Core) return; // Initial registry enumeration is batched.
		MarkCells(subject);
		UpdateBodies(true);
	}

	protected void OnUnregistered(SCR_EditableEntityComponent entity)
	{
		if (entity) m_Subjects.RemoveItem(entity.GetOwner());
	}

	protected void Refresh()
	{
		if (!m_Core)
		{
			SCR_EditableEntityCore core = SCR_EditableEntityCore.Cast(SCR_EditableEntityCore.GetInstance(SCR_EditableEntityCore));
			if (!core) return;
			set<SCR_EditableEntityComponent> entities = new set<SCR_EditableEntityComponent>();
			core.GetAllEntities(entities);
			foreach (SCR_EditableEntityComponent entity : entities) OnRegistered(entity);
			core.Event_OnEntityRegistered.Insert(OnRegistered);
			core.Event_OnEntityUnregistered.Insert(OnUnregistered);
			m_Core = core;
		}
		m_Cells.Clear();
		for (int i = m_Subjects.Count() - 1; i >= 0; i--)
		{
			IEntity subject = m_Subjects[i];
			if (!subject || subject.IsDeleted()) m_Subjects.Remove(i);
			else MarkCells(subject);
		}
		UpdateBodies(false);
	}

	// Cover the subject bounds plus one refresh of travel. The 8 m buffer
	// includes the barricade half-width and acceleration from rest.
	protected void MarkCells(IEntity subject)
	{
		vector low, high;
		subject.GetWorldBounds(low, high);
		float reach = 8;
		Physics body = subject.GetPhysics();
		if (body) reach += body.GetVelocity().Length() * (REFRESH_MS * 0.001);
		int endX = Math.Floor((high[0] + reach) / CELL);
		int endZ = Math.Floor((high[2] + reach) / CELL);
		for (int x = Math.Floor((low[0] - reach) / CELL); x <= endX; x++)
			for (int z = Math.Floor((low[2] - reach) / CELL); z <= endZ; z++)
				m_Cells.Insert(x * 8192 + z);
	}

	protected void UpdateBodies(bool activateOnly)
	{
		int now = System.GetTickCount();
		foreach (IEntity prop, int since : m_AbsentSince)
		{
			if (!prop || prop.IsDeleted()) continue;
			Physics body = prop.GetPhysics();
			if (!body) continue;
			vector pos = prop.GetOrigin();
			int x = Math.Floor(pos[0] / CELL);
			int z = Math.Floor(pos[2] / CELL);
			SimulationState state = body.GetSimulationState();
			if (m_Cells.Contains(x * 8192 + z))
			{
				if (since) m_AbsentSince.Set(prop, 0);
				if (state == SimulationState.COLLISION) body.ChangeSimulationState(SimulationState.SIMULATION);
			}
			else if (!activateOnly && state == SimulationState.SIMULATION)
			{
				if (!since) m_AbsentSince.Set(prop, now);
				else if (now - since >= ABSENCE_MS && !body.IsActive()) body.ChangeSimulationState(SimulationState.COLLISION);
			}
		}
	}
}
