// Independent of registry membership: spatial queries also walk ancestors,
// because native assembly roots can be non-spatial while their parts are not.
class MS_PrefabCensusSnapshot
{
	ref map<EntityID, IEntity> m_Entities = new map<EntityID, IEntity>();

	void Scan(BaseWorld world)
	{
		vector low, high;
		world.GetBoundBox(low, high);
		// Loose runtime props can retain STATIC even when their rigid body moves.
		world.QueryEntitiesByAABB(low - "10000 10000 10000", high + "10000 10000 10000", Collect, null, EQueryEntitiesFlags.ALL);
		array<IEntity> active = {};
		world.GetActiveEntities(active);
		foreach (IEntity entity : active) Collect(entity);
	}

	bool Collect(IEntity entity)
	{
		if (!entity || entity.IsDeleted() || entity.GetID() == EntityID.INVALID || m_Entities.Contains(entity.GetID())) return true;
		m_Entities.Set(entity.GetID(), entity);
		Collect(entity.GetParent());
		IEntity child = entity.GetChildren();
		while (child) { Collect(child); child = child.GetSibling(); }
		array<IEntity> items = {};
		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(entity.FindComponent(InventoryStorageManagerComponent));
		if (inventory) inventory.GetItems(items);
		foreach (IEntity item : items) Collect(item);
		array<Managed> storages = {};
		entity.FindComponents(BaseInventoryStorageComponent, storages);
		foreach (Managed component : storages)
		{
			items.Clear();
			BaseInventoryStorageComponent.Cast(component).GetAll(items);
			foreach (IEntity stored : items) Collect(stored);
		}
		return true;
	}
}

class MS_PrefabOwnershipCensus
{
	protected ref MS_PrefabCensusSnapshot m_Before;
	protected ref MS_PrefabCensusSnapshot m_Created = new MS_PrefabCensusSnapshot();
	protected bool m_bFinished;
	protected ResourceName m_Assembly;
	protected vector m_AssemblyTransform[4];

	void MS_PrefabOwnershipCensus(BaseWorld world)
	{
		m_Before = new MS_PrefabCensusSnapshot();
		m_Before.Scan(world);
	}

	void Placement(IEntity root, ResourceName prefab)
	{
		m_Created.Collect(root);
		if (!m_Assembly.IsEmpty()) return;
		MS_PrefabOwnershipComponent ownership = MS_PrefabOwnershipComponent.Cast(root.FindComponent(MS_PrefabOwnershipComponent));
		array<IEntity> members = {};
		if (!ownership || !ownership.GetMembers(members)) return;
		foreach (IEntity member : members)
		{
			if (!member || member == root || member.GetParent()) continue;
			m_Assembly = prefab;
			root.GetWorldTransform(m_AssemblyTransform);
			break;
		}
	}

	void CompleteLateSpawn(MS_MatchEntityRegistry registry)
	{
		if (m_Assembly.IsEmpty()) return;
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		for (int axis; axis < 4; axis++) spawn.Transform[axis] = m_AssemblyTransform[axis];
		BaseWorld world = GetGame().GetWorld();
		MS_PrefabOwnershipCensus late = new MS_PrefabOwnershipCensus(world);
		registry.SpawnPrefab(Resource.Load(m_Assembly), world, spawn, "validation_stale_prefab");
		late.Finish(world);
		late.Verify(registry.GetGeneration(), "late_verify");
	}

	void Finish(BaseWorld world)
	{
		if (m_bFinished) return;
		m_bFinished = true;
		MS_PrefabCensusSnapshot after = new MS_PrefabCensusSnapshot();
		after.Scan(world);
		foreach (EntityID id, IEntity entity : after.m_Entities)
		{
			// The world streams ambient bird visuals as players move. Authored
			// snapshot birds still participate, as do all returned placements.
			if (entity.FindComponent(BirdAnimationComponent) && !entity.FindComponent(MS_PrefabOwnershipComponent)) continue;
			IEntity previous;
			if (!m_Before.m_Entities.Find(id, previous) || previous != entity)
				m_Created.m_Entities.Set(id, entity);
		}
		m_Before = null;
	}

	void AddReplicationIds(array<RplId> ids)
	{
		foreach (EntityID id, IEntity entity : m_Created.m_Entities)
		{
			if (!entity || entity.IsDeleted()) continue;
			RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
			if (replication && replication.Id().IsValid() && !ids.Contains(replication.Id())) ids.Insert(replication.Id());
		}
	}

	void Verify(int generation, string checkpoint = "verify")
	{
		int remaining;
		foreach (EntityID id, IEntity entity : m_Created.m_Entities)
		{
			if (!entity || entity.IsDeleted()) continue;
			remaining++;
			string prefab;
			if (entity.GetPrefabData()) prefab = entity.GetPrefabData().GetPrefabName();
			PrintFormat("MS_PREFAB_CENSUS event=survivor generation=%1 id=%2 class=%3 prefab=%4 position=%5 registered=%6",
				generation, id, entity.Type().ToString(), prefab, entity.GetOrigin(), MS_MatchEntityRegistry.FindOwner(entity) != null);
		}
		PrintFormat("MS_PREFAB_CENSUS event=%1 generation=%2 captured=%3 remaining=%4 complete=%5 assembly=%6",
			checkpoint, generation, m_Created.m_Entities.Count(), remaining, m_bFinished, !m_Assembly.IsEmpty());
	}
}

modded class MS_MatchEntityRegistry
{
	ref MS_PrefabOwnershipCensus m_MS_PrefabCensus;
	bool m_MS_CensusReadyToAbort;

	override void Dispose()
	{
		super.Dispose();
		if (m_MS_PrefabCensus) m_MS_PrefabCensus.Verify(GetGeneration());
	}
}

modded class MS_ArenaContentBuild
{
	override MS_EOperationStatus Poll(out string failureReason)
	{
		if (System.IsCLIParam("msValidateMatchOwnership") && m_Registry && m_Layer && m_Definition
			&& m_sContentKind == "arena" && !m_Registry.m_MS_PrefabCensus)
			m_Registry.m_MS_PrefabCensus = new MS_PrefabOwnershipCensus(m_Layer.GetWorld());
		if (m_Registry && m_Registry.m_MS_PrefabCensus && m_Registry.GetGeneration() == 4
			&& !System.IsCLIParam("msArenaContentAcceptance") && !m_bCancelled
			&& m_iNextPlacement >= Math.Max(1, m_Definition.m_aPlacements.Count() / 2))
		{
			m_Registry.m_MS_PrefabCensus.Finish(m_Layer.GetWorld());
			m_Registry.m_MS_CensusReadyToAbort = true;
			failureReason = "";
			return MS_EOperationStatus.PENDING;
		}
		MS_EOperationStatus status = super.Poll(failureReason);
		if (m_Registry && m_Registry.m_MS_PrefabCensus && status != MS_EOperationStatus.PENDING)
			m_Registry.m_MS_PrefabCensus.Finish(m_Layer.GetWorld());
		return status;
	}

	override protected void OnPlacementCreated(MS_ArenaPrefabPlacement placement, IEntity entity, bool logical)
	{
		super.OnPlacementCreated(placement, entity, logical);
		if (m_Registry.m_MS_PrefabCensus) m_Registry.m_MS_PrefabCensus.Placement(entity, placement.m_rPrefab);
	}

	override void Cancel()
	{
		if (m_Registry && m_Registry.m_MS_PrefabCensus && m_Layer)
			m_Registry.m_MS_PrefabCensus.Finish(m_Layer.GetWorld());
		super.Cancel();
	}
}

modded class MS_MatchPrefabSpawn
{
	override bool Finish(IEntity root)
	{
		bool closed = !m_Registry.IsOpen();
		int constructed = m_Entities.Count();
		bool accepted = super.Finish(root);
		if (closed && System.IsCLIParam("msValidateMatchOwnership"))
		{
			int remaining;
			foreach (IEntity entity : m_Entities)
				if (entity && !entity.IsDeleted()) remaining++;
			PrintFormat("MS_PREFAB_CENSUS event=late_spawn generation=%1 constructed=%2 remaining=%3 accepted=%4",
				m_Registry.GetGeneration(), constructed, remaining, accepted);
		}
		return accepted;
	}
}
