// Attended Skau Point exercise. All actions require the explicit validation
// flag and a control file in this session's private profile.
modded class MS_ArenaContentBuild
{
	override protected void OnPlacementCreated(MS_ArenaPrefabPlacement placement, IEntity entity, bool logical)
	{
		super.OnPlacementCreated(placement, entity, logical);
		if (m_sContentKind != "arena" || !System.IsCLIParam("msValidateAutoArena"))
			return;
		DamageManagerComponent damage = DamageManagerComponent.Cast(entity.FindComponent(DamageManagerComponent));
		float health = -1;
		if (damage)
			health = damage.GetHealthScaled();
		PrintFormat("MS_SKAU_VALIDATION event=placement generation=%1 index=%2 class=%3 path=%4 position=%5 health=%6",
			m_Registry.GetGeneration(), m_iNextPlacement, entity.Type(), placement.m_sLabel, entity.GetOrigin(), health);
		MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
		if (host)
			host.MS_RecordSkauPlacement(m_Registry.GetGeneration(), entity);
	}
}

modded class MS_MatchEntityRegistry
{
	override bool Adopt(IEntity entity, string label)
	{
		bool result = super.Adopt(entity, label);
		if (result && label == "destruction" && System.IsCLIParam("msValidateAutoArena"))
		{
			MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
			if (host)
				host.MS_RecordSkauRuin(GetGeneration(), entity);
		}
		return result;
	}
}

modded class MS_HostComponent
{
	protected int m_MS_SkauGeneration;
	protected IEntity m_MS_SkauVehicle;
	protected IEntity m_MS_SkauWreck;
	protected vector m_MS_SkauVehicleStart;
	protected int m_MS_SkauVehicles;
	protected int m_MS_SkauWrecks;
	protected int m_MS_SkauLooseItems;
	protected bool m_MS_SkauReported;
	protected bool m_MS_SkauOccupied;
	[RplProp()]
	protected ref array<RplId> m_MS_SkauRuinIds = {};
	protected ref set<RplId> m_MS_SkauSeenRuins = new set<RplId>();
	protected bool m_MS_SkauRuinsGone;

	void MS_RecordSkauPlacement(int generation, IEntity entity)
	{
		if (m_MS_SkauGeneration != generation)
		{
			m_MS_SkauGeneration = generation;
			m_MS_SkauVehicle = null;
			m_MS_SkauWreck = null;
			m_MS_SkauVehicles = 0;
			m_MS_SkauWrecks = 0;
			m_MS_SkauLooseItems = 0;
			m_MS_SkauReported = false;
			m_MS_SkauOccupied = false;
		}
		if (Vehicle.Cast(entity))
		{
			m_MS_SkauVehicles++;
			if (!m_MS_SkauVehicle)
			{
				m_MS_SkauVehicle = entity;
				m_MS_SkauVehicleStart = entity.GetOrigin();
			}
		}
		if (SCR_DestructibleBuildingEntity.Cast(entity))
		{
			m_MS_SkauWrecks++;
			if (!m_MS_SkauWreck)
				m_MS_SkauWreck = entity;
		}
		if (entity.FindComponent(InventoryItemComponent))
			m_MS_SkauLooseItems++;
	}

	void MS_RecordSkauRuin(int generation, IEntity entity)
	{
		RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (replication && replication.Id().IsValid())
		{
			m_MS_SkauRuinIds.Insert(replication.Id());
			Replication.BumpMe();
		}
		PrintFormat("MS_SKAU_VALIDATION event=ruin generation=%1 replicated=%2 id=%3", generation, replication != null, entity.GetID());
	}

	override protected void MS_ObserveOwnership()
	{
		super.MS_ObserveOwnership();
		if (!System.IsCLIParam("msValidateAutoArena"))
			return;
		if (m_bIsProxy)
		{
			int present;
			foreach (RplId id : m_MS_SkauRuinIds)
			{
				if (!Replication.FindItem(id))
					continue;
				present++;
				if (m_MS_SkauSeenRuins.Insert(id))
					PrintFormat("MS_SKAU_VALIDATION event=client_ruin seen=%1", m_MS_SkauSeenRuins.Count());
			}
			if (!m_MS_SkauRuinsGone && !m_MS_SkauSeenRuins.IsEmpty() && present == 0)
			{
				m_MS_SkauRuinsGone = true;
				PrintFormat("MS_SKAU_VALIDATION event=client_ruins_removed previouslySeen=%1", m_MS_SkauSeenRuins.Count());
			}
			return;
		}
		if (!m_Coordinator || m_Coordinator.GetPhase() != MS_EHostPhase.LIVE)
			return;
		if (!m_MS_SkauReported)
		{
			m_MS_SkauReported = true;
			PrintFormat("MS_SKAU_VALIDATION event=live generation=%1 vehicles=%2 wrecks=%3 looseItems=%4",
				m_MS_SkauGeneration, m_MS_SkauVehicles, m_MS_SkauWrecks, m_MS_SkauLooseItems);
			InventoryStorageManagerComponent inventory;
			if (m_MS_SkauVehicle)
				inventory = InventoryStorageManagerComponent.Cast(m_MS_SkauVehicle.FindComponent(InventoryStorageManagerComponent));
			if (inventory)
			{
				array<IEntity> items = {};
				inventory.GetItems(items);
				int magazines;
				foreach (IEntity item : items)
					if (item && item.GetPrefabData() && item.GetPrefabData().GetPrefab().GetResourceName().Contains("Magazine_545x39_AK_30rnd_Last_5Tracer.et"))
						magazines++;
				PrintFormat("MS_SKAU_VALIDATION event=vehicle_inventory generation=%1 items=%2 ak74Magazines=%3",
					m_MS_SkauGeneration, items.Count(), magazines);
			}
		}
		if (m_MS_AcceptanceHuman && m_MS_SkauVehicle)
		{
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(
				m_MS_AcceptanceHuman.FindComponent(SCR_CompartmentAccessComponent));
			if (access && FileIO.FileExists("$profile:MSContentValidation/occupy.txt"))
			{
				FileIO.DeleteFile("$profile:MSContentValidation/occupy.txt");
				PrintFormat("MS_SKAU_VALIDATION event=occupant_requested generation=%1 issued=%2",
					m_MS_SkauGeneration, access.MoveInVehicleAny(m_MS_SkauVehicle));
			}
			if (access && !m_MS_SkauOccupied && access.GetVehicle() == m_MS_SkauVehicle)
			{
				m_MS_SkauOccupied = true;
				PrintFormat("MS_SKAU_VALIDATION event=occupied generation=%1", m_MS_SkauGeneration);
			}
		}
		if (FileIO.FileExists("$profile:MSContentValidation/damage.txt") && m_MS_SkauWreck)
		{
			FileIO.DeleteFile("$profile:MSContentValidation/damage.txt");
			DamageManagerComponent damage = DamageManagerComponent.Cast(m_MS_SkauWreck.FindComponent(DamageManagerComponent));
			if (damage && damage.GetDefaultHitZone())
			{
				damage.GetDefaultHitZone().SetHealth(0);
				PrintFormat("MS_SKAU_VALIDATION event=destroyed generation=%1 destroyed=%2", m_MS_SkauGeneration, damage.IsDestroyed());
			}
		}
		if (FileIO.FileExists("$profile:MSContentValidation/move.txt") && m_MS_SkauVehicle)
		{
			FileIO.DeleteFile("$profile:MSContentValidation/move.txt");
			m_MS_SkauVehicle.SetOrigin(m_MS_SkauVehicleStart + Vector(0, 0.5, 5));
			GenericEntity.Cast(m_MS_SkauVehicle).OnTransformReset();
			PrintFormat("MS_SKAU_VALIDATION event=vehicle_moved generation=%1 distance=%2", m_MS_SkauGeneration,
				vector.Distance(m_MS_SkauVehicleStart, m_MS_SkauVehicle.GetOrigin()));
		}
	}
}
