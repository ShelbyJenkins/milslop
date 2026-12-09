// Entity references stay weak: engine deletion nulls them. The record survives
// death, detachment, inventory drops, and removal from a mode's live roster.
class MS_MatchOwnedEntity
{
	EntityID m_Id;
	IEntity m_Entity;
	RplId m_ReplicationId = RplId.Invalid();
	ScriptedInventoryStorageManagerComponent m_Inventory;
	string m_sLabel;
}

class MS_MatchEntityRegistry
{
	// Weak registry values; the match context owns the registry. This index
	// lets native destruction products inherit the source object's lifetime.
	protected static ref map<EntityID, MS_MatchEntityRegistry> s_Owners = new map<EntityID, MS_MatchEntityRegistry>();
	protected int m_iGeneration;
	protected ref set<RplId> m_RetiringRoots;
	protected bool m_bClosed;
	protected bool m_bDisposing;
	protected ref map<EntityID, int> m_mOccupantRequests = new map<EntityID, int>();
	protected ref array<ref MS_MatchOwnedEntity> m_aEntries = {};
	protected ref map<EntityID, ref MS_MatchOwnedEntity> m_mEntries =
		new map<EntityID, ref MS_MatchOwnedEntity>();

	void MS_MatchEntityRegistry(int generation, set<RplId> retiringRoots = null)
	{
		m_iGeneration = generation;
		m_RetiringRoots = retiringRoots;
	}

	bool IsOpen()
	{
		return !m_bClosed;
	}

	int GetGeneration()
	{
		return m_iGeneration;
	}

	bool Contains(IEntity entity)
	{
		if (!entity)
			return false;
		MS_MatchOwnedEntity entry;
		return m_mEntries.Find(entity.GetID(), entry) && entry.m_Entity == entity;
	}

	static MS_MatchEntityRegistry FindOwner(IEntity entity)
	{
		if (!entity)
			return null;
		MS_MatchEntityRegistry registry;
		if (s_Owners.Find(entity.GetID(), registry) && registry && registry.Contains(entity))
			return registry;
		return null;
	}

	IEntity SpawnPrefab(Resource resource, BaseWorld world, EntitySpawnParams params, string label)
	{
		if (!Replication.IsServer() || !resource || !resource.IsValid())
			return null;
		if (!MS_PrefabOwnershipComponent.CanCapture(resource.GetResource().ToEntitySource()))
		{
			PrintFormat("MS_MATCH_OWNERSHIP event=uncaptured_prefab prefab=%1: use an arena snapshot with complete member ownership",
				resource.GetResource().GetResourceName(), level: LogLevel.ERROR);
			return null;
		}
		MS_MatchPrefabSpawn operation = new MS_MatchPrefabSpawn(this, label);
		IEntity entity = GetGame().SpawnEntityPrefab(resource, world, params);
		if (!operation.Finish(entity))
			return null;
		return entity;
	}

	// Call at the creation boundary, before publishing the object to gameplay.
	// A callback retains its original registry; a closed registry never adopts
	// its result into the next match.
	bool Adopt(IEntity entity, string label)
	{
		if (!Replication.IsServer() || !entity || entity.IsDeleted())
			return false;
		// Ownership follows provenance. Picking up an item or entering another
		// scope's vehicle must not give two registries the same object.
		MS_MatchEntityRegistry owner = FindOwner(entity);
		if (owner && owner != this)
			return false;
		if (m_bClosed)
		{
			if (!Contains(entity))
				SCR_EntityHelper.DeleteEntityAndChildren(entity);
			PrintFormat("MS_MATCH_OWNERSHIP event=late_rejected generation=%1 label=%2", m_iGeneration, label, level: LogLevel.DEBUG);
			return false;
		}
		Capture(entity, label);
		return true;
	}

	// Logical membership never changes the physical transform hierarchy. A
	// prefab that requests GAME_HIERARCHY must be fixed in shared prefab data.
	static bool SetLogicalParent(IEntity entity, IEntity parent)
	{
		if (!entity || !parent || entity.GetParent())
			return false;
		SCR_EditableEntityComponent editable = SCR_EditableEntityComponent.GetEditableEntity(entity);
		SCR_EditableEntityComponent parentEditable = SCR_EditableEntityComponent.GetEditableEntity(parent);
		if (!editable || !parentEditable || editable.HasEntityFlag(EEditableEntityFlag.GAME_HIERARCHY))
			return false;
		editable.SetParentEntity(parentEditable);
		return editable.GetParentEntity() == parentEditable && !entity.GetParent();
	}

	void Close()
	{
		if (m_bClosed) return;
		m_bClosed = true;
		if (m_RetiringRoots)
		{
			foreach (MS_MatchOwnedEntity entry : m_aEntries)
				RecordRetiringRoot(entry);
		}
	}

	// Mode and player teardown can delete entities before the registry sweeps them.
	protected void RecordRetiringRoot(MS_MatchOwnedEntity entry)
	{
		if (!entry.m_Entity || entry.m_Entity.IsDeleted()) return;
		RplComponent replication = RplComponent.Cast(entry.m_Entity.FindComponent(RplComponent));
		if (!replication || !replication.Id().IsValid()) return;
		entry.m_ReplicationId = replication.Id();
		RplNode node = replication.GetNode();
		if (node && node.GetParent())
		{
			BaseRplComponent parent = BaseRplComponent.Cast(node.GetParent().GetMainItem());
			if (parent && Contains(parent.GetEntity())) return;
		}
		m_RetiringRoots.Insert(entry.m_ReplicationId);
	}

	// Complete native compartment exit on the controlling peer while both
	// occupant and vehicle still exist. Call before a mode retires its bodies.
	// The host's ordinary teardown deadline bounds a disconnected/stuck owner.
	bool ReleaseVehicleOccupants()
	{
		if (!Replication.IsServer())
			return true;
		int pending;
		int now = System.GetTickCount();
		foreach (MS_MatchOwnedEntity entry : m_aEntries)
		{
			if (!entry.m_Entity || entry.m_Entity.IsDeleted())
				continue;
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(
				entry.m_Entity.FindComponent(SCR_CompartmentAccessComponent));
			if (!access || !access.IsInCompartment())
				continue;
			pending++;
			int lastRequest;
			if (m_mOccupantRequests.Find(entry.m_Id, lastRequest) && System.GetTickCount(lastRequest) < 1000)
				continue;
			m_mOccupantRequests.Set(entry.m_Id, now);
			access.AskOwnerToGetOutFromVehicle(EGetOutType.TELEPORT, -1, ECloseDoorAfterActions.LEAVE_OPEN, true, true);
		}
		if (pending > 0)
			return false;
		m_mOccupantRequests.Clear();
		return true;
	}

	void CaptureCurrentContents()
	{
		if (m_bDisposing)
			return;
		// Capture may append records. Every new record is processed once too.
		for (int index = 0; index < m_aEntries.Count(); index++)
		{
			MS_MatchOwnedEntity entry = m_aEntries[index];
			if (entry.m_Entity && !entry.m_Entity.IsDeleted())
				CaptureContents(entry.m_Entity, entry.m_sLabel);
		}
	}

	void Dispose()
	{
		if (!Replication.IsServer())
			return;
		Close();
		CaptureCurrentContents();
		m_bDisposing = true;
		// Unsubscribe before deletion can emit inventory callbacks.
		foreach (MS_MatchOwnedEntity entry : m_aEntries)
		{
			if (m_RetiringRoots) RecordRetiringRoot(entry);
			if (!entry.m_Inventory)
				continue;
			entry.m_Inventory.m_OnItemAddedInvoker.Remove(OnInventoryItem);
			entry.m_Inventory.m_OnItemRemovedInvoker.Remove(OnInventoryItem);
			entry.m_Inventory = null;
		}
		for (int index = m_aEntries.Count() - 1; index >= 0; index--)
		{
			IEntity entity = m_aEntries[index].m_Entity;
			if (!entity || entity.IsDeleted())
				continue;
			// DeleteEntityAndChildren follows the physical hierarchy.
			IEntity parent = entity.GetParent();
			while (parent && !Contains(parent))
				parent = parent.GetParent();
			if (parent)
				continue;
			SCR_EntityHelper.DeleteEntityAndChildren(entity);
		}
		ReleaseOwnerIndex();
	}

	bool IsDisposalComplete()
	{
		return m_bDisposing && CountRemaining() == 0;
	}

	void ReportRemaining()
	{
		foreach (MS_MatchOwnedEntity entry : m_aEntries)
		{
			if (!entry.m_Entity || entry.m_Entity.IsDeleted()) continue;
			PrintFormat("MS_MATCH_OWNERSHIP event=disposal_blocked generation=%1 label=%2 entity=%3 replicationId=%4 position=%5",
				m_iGeneration, entry.m_sLabel, entry.m_Id, entry.m_ReplicationId, entry.m_Entity.GetOrigin(), level: LogLevel.ERROR);
		}
	}

	protected void ReleaseOwnerIndex(bool includeLive = false)
	{
		foreach (MS_MatchOwnedEntity entry : m_aEntries)
		{
			if (!includeLive && entry.m_Entity && !entry.m_Entity.IsDeleted())
				continue;
			MS_MatchEntityRegistry registry;
			if (s_Owners.Find(entry.m_Id, registry) && registry == this)
				s_Owners.Remove(entry.m_Id);
		}
	}

	void ~MS_MatchEntityRegistry()
	{
		ReleaseOwnerIndex(true);
	}

	int CountRemaining()
	{
		int count;
		foreach (MS_MatchOwnedEntity entry : m_aEntries)
		{
			if (entry.m_Entity && !entry.m_Entity.IsDeleted())
				count++;
		}
		return count;
	}

	int GetRecordedCount()
	{
		return m_aEntries.Count();
	}

	void GetEntities(notnull array<IEntity> entities)
	{
		entities.Clear();
		foreach (MS_MatchOwnedEntity entry : m_aEntries)
		{
			if (entry.m_Entity && !entry.m_Entity.IsDeleted())
				entities.Insert(entry.m_Entity);
		}
	}

	// Keep IDs after native deletion so remote peers must observe the removal
	// of earlier warmup bodies and their equipment as well as live props.
	void IncludeAllReplicationIds()
	{
		if (!m_RetiringRoots) return;
		foreach (MS_MatchOwnedEntity entry : m_aEntries)
		{
			if (entry.m_ReplicationId.IsValid())
				m_RetiringRoots.Insert(entry.m_ReplicationId);
		}
	}

	protected void Capture(IEntity entity, string label)
	{
		if (!entity || entity.IsDeleted() || Contains(entity))
			return;
		MS_MatchEntityRegistry owner = FindOwner(entity);
		if (owner && owner != this)
			return;
		MS_MatchOwnedEntity entry = new MS_MatchOwnedEntity();
		entry.m_Id = entity.GetID();
		entry.m_Entity = entity;
		entry.m_sLabel = label;
		RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (replication)
			entry.m_ReplicationId = replication.Id();
		m_aEntries.Insert(entry);
		m_mEntries.Set(entity.GetID(), entry);
		s_Owners.Set(entity.GetID(), this);
		entry.m_Inventory = ScriptedInventoryStorageManagerComponent.Cast(
			entity.FindComponent(InventoryStorageManagerComponent));
		if (entry.m_Inventory)
		{
			entry.m_Inventory.m_OnItemAddedInvoker.Insert(OnInventoryItem);
			entry.m_Inventory.m_OnItemRemovedInvoker.Insert(OnInventoryItem);
		}
		CaptureContents(entity, label);
	}

	protected void CaptureContents(IEntity entity, string label)
	{
		IEntity child = entity.GetChildren();
		while (child)
		{
			Capture(child, label);
			child = child.GetSibling();
		}
		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(
			entity.FindComponent(InventoryStorageManagerComponent));
		if (!inventory)
			return;
		array<IEntity> items = {};
		inventory.GetItems(items);
		foreach (IEntity item : items)
			Capture(item, label);
	}

	protected void OnInventoryItem(IEntity item, BaseInventoryStorageComponent storage)
	{
		// Keep ownership on removal too. Closed inventories may finish work
		// while the mode's retirement barrier is pending; sweep it afterward.
		if (!m_bDisposing)
			Capture(item, "inventory");
	}
}

// Native groups accept characters, groups and vehicles as logical parents.
// This adapter adds organizational layers only for prefabs that opt into it.
[BaseContainerProps()]
class MS_LogicalGroupInteraction : SCR_EditableGroupInteraction
{
	override bool CanSetParent(EEditableEntityType parentType, EEditableEntityFlag parentFlags, EEditableEntityInteractionFlag interactionFlags = int.MAX)
	{
		return super.CanSetParent(parentType, parentFlags, interactionFlags)
			|| (parentType == EEditableEntityType.GENERIC && (parentFlags & EEditableEntityFlag.LAYER) != 0);
	}
}
