//! One local roster shared by deck measurement areas. Like Rainbow Veil's
//! editable-subject roster, seed once and follow native registration events.
//! No dependency on Rainbow Veil and no changes to vehicle prefabs.
class CBM_DeckVehicleRegistry
{
	protected static ref CBM_DeckVehicleRegistry s_Instance;
	protected int m_iUsers;
	protected SCR_EditableEntityCore m_Core;
	protected ref map<IEntity, bool> m_Vehicles = new map<IEntity, bool>();

	static CBM_DeckVehicleRegistry Acquire()
	{
		if (!s_Instance) s_Instance = new CBM_DeckVehicleRegistry();
		s_Instance.m_iUsers++;
		s_Instance.TryBind();
		return s_Instance;
	}

	static void Release(CBM_DeckVehicleRegistry registry)
	{
		if (!registry) return;
		registry.m_iUsers--;
		if (registry.m_iUsers > 0) return;
		registry.Unbind();
		if (s_Instance == registry) s_Instance = null;
	}

	void TryBind()
	{
		if (m_Core || !GetGame()) return;
		SCR_EditableEntityCore core = SCR_EditableEntityCore.Cast(SCR_EditableEntityCore.GetInstance(SCR_EditableEntityCore));
		if (!core) return;
		m_Core = core;
		core.Event_OnEntityRegistered.Insert(OnRegistered);
		core.Event_OnEntityUnregistered.Insert(OnUnregistered);
		set<SCR_EditableEntityComponent> entities = new set<SCR_EditableEntityComponent>();
		core.GetAllEntities(entities);
		foreach (SCR_EditableEntityComponent entity : entities) OnRegistered(entity);
		GetGame().GetCallqueue().CallLater(PruneDeleted, 1000, true);
	}

	bool IsBound() { return m_Core != null; }
	bool Contains(IEntity vehicle) { return vehicle && m_Vehicles.Contains(vehicle); }
	map<IEntity, bool> GetVehicles() { return m_Vehicles; }

	protected void OnRegistered(SCR_EditableEntityComponent entity)
	{
		if (entity && entity.GetEntityType() == EEditableEntityType.VEHICLE && entity.GetOwner())
			m_Vehicles.Set(entity.GetOwner(), true);
	}

	protected void OnUnregistered(SCR_EditableEntityComponent entity)
	{
		if (entity && entity.GetOwner()) m_Vehicles.Remove(entity.GetOwner());
	}

	protected void PruneDeleted()
	{
		for (int index = m_Vehicles.Count() - 1; index >= 0; index--)
		{
			IEntity vehicle = m_Vehicles.GetKey(index);
			if (!vehicle || vehicle.IsDeleted()) m_Vehicles.RemoveElement(index);
		}
	}

	protected void Unbind()
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(PruneDeleted);
		if (m_Core)
		{
			m_Core.Event_OnEntityRegistered.Remove(OnRegistered);
			m_Core.Event_OnEntityUnregistered.Remove(OnUnregistered);
		}
		m_Core = null;
		m_Vehicles.Clear();
	}

	//! Resolve attachments to their vehicle, but never resolve seated people
	//! or their equipment through their parent vehicle.
	static IEntity ResolveVehicle(IEntity entity)
	{
		IEntity candidate = entity;
		while (candidate)
		{
			if (candidate.IsDeleted() || ChimeraCharacter.Cast(candidate)) return null;
			if (candidate.FindComponent(VehicleBaseSimulation) && candidate.GetPhysics()) return candidate;
			candidate = candidate.GetParent();
		}
		return null;
	}
}
