// Characters and vehicles come from the vanilla editable-entity registry that
// every character and vehicle prefab joins when it spawns. It raises register
// and unregister events and can be enumerated, so no world query is needed.
class RV_EditableSubjects
{
	static SCR_EditableEntityCore ResolveCore()
	{
		return SCR_EditableEntityCore.Cast(SCR_EditableEntityCore.GetInstance(SCR_EditableEntityCore));
	}
}

// One consumer's live set of registered character and vehicle roots, kept by
// the registry's own register and unregister events.
class RV_EditableSubjectRoster
{
	protected SCR_EditableEntityCore m_Core;
	// Every registered character or vehicle root; the value marks a vehicle.
	protected ref map<IEntity, bool> m_mSubjects = new map<IEntity, bool>();
	protected ref ScriptInvoker m_OnChanged = new ScriptInvoker();

	bool IsBound() { return m_Core != null; }
	map<IEntity, bool> GetSubjects() { return m_mSubjects; }
	ScriptInvoker GetOnChanged() { return m_OnChanged; }

	// Seeds from the registry, then follows its events. The roster reports
	// bound only once seeding is done, so a registration handler can tell the
	// two apart.
	bool Bind()
	{
		if (m_Core)
			return true;
		SCR_EditableEntityCore core = RV_EditableSubjects.ResolveCore();
		if (!core)
			return false;
		set<SCR_EditableEntityComponent> entities = new set<SCR_EditableEntityComponent>();
		core.GetAllEntities(entities);
		foreach (SCR_EditableEntityComponent entity : entities)
			OnRegistered(entity);
		core.Event_OnEntityRegistered.Insert(OnRegistered);
		core.Event_OnEntityUnregistered.Insert(OnUnregistered);
		m_Core = core;
		GetGame().GetCallqueue().CallLater(PruneDeleted, 1000, true);
		return true;
	}

	void Unbind()
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(PruneDeleted);
		if (m_Core)
		{
			m_Core.Event_OnEntityRegistered.Remove(OnRegistered);
			m_Core.Event_OnEntityUnregistered.Remove(OnUnregistered);
		}
		m_Core = null;
		m_mSubjects.Clear();
	}

	// Entities deleted without an unregister event leave here.
	protected void PruneDeleted()
	{
		for (int index = m_mSubjects.Count() - 1; index >= 0; index--)
		{
			IEntity subject = m_mSubjects.GetKey(index);
			if (!subject || subject.IsDeleted())
			{
				// Deleted entity keys can read as null; remove by index.
				m_mSubjects.RemoveElement(index);
			}
		}
	}

	protected void OnRegistered(SCR_EditableEntityComponent entity)
	{
		if (!entity) return;
		EEditableEntityType type = entity.GetEntityType();
		if (type != EEditableEntityType.CHARACTER && type != EEditableEntityType.VEHICLE)
			return;
		IEntity subject = entity.GetOwner();
		if (subject && !m_mSubjects.Contains(subject))
		{
			m_mSubjects.Set(subject, type == EEditableEntityType.VEHICLE);
			m_OnChanged.Invoke(subject, type == EEditableEntityType.VEHICLE, true);
		}
	}

	protected void OnUnregistered(SCR_EditableEntityComponent entity)
	{
		bool vehicle;
		if (entity && entity.GetOwner() && m_mSubjects.Find(entity.GetOwner(), vehicle))
		{
			m_mSubjects.Remove(entity.GetOwner());
			m_OnChanged.Invoke(entity.GetOwner(), vehicle, false);
		}
	}
}
