// Offers one catalog to players of every faction; the native depot serves only its own faction.
modded class SCR_CatalogEntitySpawnerComponent
{
	[Attribute(desc: "Catalog offered to players of every faction in place of the owning faction's catalogs.", category: "Catalog Parameters")]
	protected ref SCR_EntityCatalog m_MS_SharedCatalog;

	bool MS_HasSharedCatalog()
	{
		return m_MS_SharedCatalog != null;
	}

	int MS_GetAssetIndex(SCR_EntityCatalogEntry entry)
	{
		return m_aAssetList.Find(entry);
	}

	override protected void SetCurrentFactionCatalog()
	{
		if (!m_MS_SharedCatalog)
		{
			super.SetCurrentFactionCatalog();
			return;
		}

		m_aAssetList.Clear();
		AddAssetsFromCatalog(m_MS_SharedCatalog);
		AssignUserActions();
	}

	override Faction GetRequesterFaction(notnull IEntity user)
	{
		if (m_MS_SharedCatalog)
			return GetFaction();
		return super.GetRequesterFaction(user);
	}

	// Other actions on the owner, such as Conflict's building request, hold places in the
	// action list that the native assignment gives to assets.
	override protected void AssignUserActions()
	{
		if (!m_MS_SharedCatalog || !m_ActionManager)
		{
			super.AssignUserActions();
			return;
		}

		array<BaseUserAction> actions = {};
		m_ActionManager.GetActionsList(actions);
		int asset;
		foreach (BaseUserAction action : actions)
		{
			SCR_CatalogSpawnerUserAction request = SCR_CatalogSpawnerUserAction.Cast(action);
			if (!request)
				continue;

			request.SetSpawnerData(GetEntryAtIndex(asset));
			asset++;
		}
	}

	// The requester's client names the asset from its own faction's catalog.
	override protected void SendNotification(int msgId, notnull IEntity user, int assetId = -1, int catalogType = -1)
	{
		if (!m_MS_SharedCatalog)
			super.SendNotification(msgId, user, assetId, catalogType);
	}

	// The native depot fills its actions only when its faction changes.
	override protected void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		if (!m_MS_SharedCatalog)
			return;

		m_MS_SharedCatalog.InitCatalog();
		SetCurrentFactionCatalog();
	}

	override protected void PerformSpawn(notnull SCR_EntityCatalogEntry entityEntry, IEntity user = null, SCR_EntitySpawnerSlotComponent preferredSlot = null)
	{
		super.PerformSpawn(entityEntry, user, preferredSlot);
		if (!m_SpawnedEntity)
			return;

		MS_MatchEntityRegistry registry = MS_MatchEntityRegistry.FindOwner(GetOwner());
		if (registry)
			registry.Adopt(m_SpawnedEntity, "catalog_spawner");
	}
}

modded class SCR_CatalogSpawnerUserAction
{
	override bool CanBeShownScript(IEntity user)
	{
		if (!m_EntitySpawner || !m_EntitySpawner.MS_HasSharedCatalog())
			return super.CanBeShownScript(user);
		if (!m_EntityData || !m_EntitySpawnerData)
			return false;

		m_iRequestStatus = m_EntitySpawner.GetRequestState(m_EntityData, user);
		return m_iRequestStatus != SCR_EEntityRequestStatus.NOT_AVAILABLE;
	}

	// The server reads the requested asset at this index.
	override protected int GetActionIndex()
	{
		if (m_EntitySpawner.MS_HasSharedCatalog())
			return m_EntitySpawner.MS_GetAssetIndex(m_EntityData);
		return super.GetActionIndex();
	}
}

// Arena content is spawned rather than loaded with the world and has no editable parent to
// exclude, so the native trace reaches its parts without physics, such as support station zones.
modded class SCR_EntitySpawnerSlotComponent
{
	override protected bool TraceCallback(IEntity ent)
	{
		if (!ent.GetPhysics())
			return false;
		return super.TraceCallback(ent);
	}
}
