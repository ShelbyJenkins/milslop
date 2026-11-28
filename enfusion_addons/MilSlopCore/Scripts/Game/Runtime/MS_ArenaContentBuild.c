// Polled by the host, with no queued callbacks that could outlive the match.
class MS_ArenaContentBuild
{
	protected static const int MAX_SPAWNS_PER_POLL = 8;
	protected static const int MAX_POLL_TIME_MS = 3;

	protected ref MS_ArenaContentDefinition m_Definition;
	protected ref MS_MatchEntityRegistry m_Registry;
	protected IEntity m_Layer;
	protected int m_iNextPlacement;
	protected int m_iLogicalCount;
	protected int m_iSpawnedCount;
	protected bool m_bCancelled;
	protected bool m_bCompleted;
	protected string m_sFailure;
	protected string m_sContentKind = "arena";
	protected string m_sLogPrefix = "MS_ARENA_BUILD";
	protected IEntity m_LastSpawned;
	protected IEntity m_SpawnCarrier;
	protected MS_ArenaPrefabPlacement m_CarrierPlacement;
	protected ref map<MS_TeamSpawnZoneEntity, Vehicle> m_mSpawnSurfaces = new map<MS_TeamSpawnZoneEntity, Vehicle>();

	void MS_ArenaContentBuild(MS_ArenaContentDefinition definition, MS_MatchContext context, bool warmup = false)
	{
		m_Definition = definition;
		if (context)
		{
			m_Registry = context.m_Entities;
			m_Layer = context.m_ArenaLayer;
			if (warmup)
			{
				m_Registry = context.m_WarmupEntities;
				m_Layer = context.m_WarmupLayer;
			}
		}
		if (warmup)
		{
			m_sContentKind = "warmup";
			m_sLogPrefix = "MS_WARMUP_BUILD";
		}
	}

	MS_EOperationStatus Poll(out string failureReason)
	{
		failureReason = m_sFailure;
		if (!m_sFailure.IsEmpty())
			return MS_EOperationStatus.FAILED;
		if (m_bCancelled || !Replication.IsServer() || !m_Registry
			|| !m_Registry.IsOpen() || !m_Layer || m_Layer.IsDeleted())
		{
			return Fail(m_sContentKind + " content build lost open match ownership", failureReason);
		}
		if (m_bCompleted)
			return MS_EOperationStatus.SUCCEEDED;
		if (!m_Definition)
			return Fail(m_sContentKind + " content definition is missing", failureReason);

		int startedAt = System.GetTickCount();
		int spawned;
		while (m_iNextPlacement < m_Definition.m_aPlacements.Count())
		{
			MS_ArenaPrefabPlacement placement = m_Definition.m_aPlacements[m_iNextPlacement];
			if (placement.m_bGroupedLoad)
			{
				m_iNextPlacement++;
				continue;
			}
			int added;
			if (!SpawnGroup(placement, added, failureReason))
				return Fail(failureReason, failureReason);
			m_iNextPlacement++;
			spawned += added;
			// Finish a carrier and its loads before yielding to physics.
			if (spawned >= MAX_SPAWNS_PER_POLL || System.GetTickCount() - startedAt >= MAX_POLL_TIME_MS)
				break;
		}
		if (m_iNextPlacement < m_Definition.m_aPlacements.Count())
			return MS_EOperationStatus.PENDING;
		m_bCompleted = true;
		PrintFormat("%1 event=complete generation=%2 placements=%3 logical=%4",
			m_sLogPrefix, m_Registry.GetGeneration(), m_iNextPlacement, m_iLogicalCount, level: LogLevel.DEBUG);
		return MS_EOperationStatus.SUCCEEDED;
	}

	void Cancel()
	{
		m_bCancelled = true;
		foreach (MS_TeamSpawnZoneEntity zone, Vehicle vehicle : m_mSpawnSurfaces)
		{
			if (zone && !zone.IsDeleted()) zone.ReleaseSpawnVehicle(vehicle);
		}
		m_mSpawnSurfaces.Clear();
	}

	int GetSpawnedCount()
	{
		return m_iSpawnedCount;
	}

	protected bool SpawnGroup(MS_ArenaPrefabPlacement placement, out int added, out string failureReason)
	{
		if (!SpawnPlacement(placement, failureReason)) return false;
		added = 1;
		if (!placement.m_aLoads) return true;
		m_SpawnCarrier = m_LastSpawned;
		m_CarrierPlacement = placement;
		bool succeeded = true;
		foreach (MS_ArenaPrefabPlacement load : placement.m_aLoads)
		{
			if (!m_SpawnCarrier || m_SpawnCarrier.IsDeleted())
			{
				failureReason = "arena carrier disappeared during construction: " + placement.m_sLabel;
				succeeded = false;
				break;
			}
			if (!SpawnPlacement(load, failureReason))
			{
				succeeded = false;
				break;
			}
			added++;
		}
		m_SpawnCarrier = null;
		m_CarrierPlacement = null;
		return succeeded;
	}

	protected bool SpawnPlacement(MS_ArenaPrefabPlacement placement, out string failureReason)
	{
		Resource resource = Resource.Load(placement.m_rPrefab);
		if (!resource || !resource.IsValid())
		{
			failureReason = m_sContentKind + " prefab could not load: " + placement.m_rPrefab;
			return false;
		}
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		for (int axis = 0; axis < 4; axis++)
			spawn.Transform[axis] = placement.m_aTransform[axis];
		if (m_SpawnCarrier)
		{
			vector local[4], carrier[4];
			Math3D.MatrixInvMultiply4(m_CarrierPlacement.m_aTransform, placement.m_aTransform, local);
			m_SpawnCarrier.GetWorldTransform(carrier);
			Math3D.MatrixMultiply4(carrier, local, spawn.Transform);
		}
		// Parent stays null: all independent objects are born in world space.
		IEntity entity = m_Registry.SpawnPrefab(resource, m_Layer.GetWorld(), spawn, m_sContentKind + "_content");
		if (!entity)
		{
			failureReason = m_sContentKind + " prefab could not be registered: " + placement.m_rPrefab;
			return false;
		}
		RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
		string rootFailure;
		if (!replication)
			rootFailure = "missing RplComponent";
		else if (replication.IsProxy())
			rootFailure = "spawned as a replication proxy on authority";
		else if (!replication.Id().IsValid())
			rootFailure = string.Format("invalid replication ID (selfInsert=%1)", replication.IsSelfInserted());
		else if (entity.GetParent())
			rootFailure = string.Format("physical parent=%1", entity.GetParent());
		if (!rootFailure.IsEmpty())
		{
			failureReason = m_sContentKind + " prefab needs an independent replicated root: " + placement.m_rPrefab
				+ " detail=" + rootFailure;
			return false;
		}
		// Membership is optional for native types without a compatible editable
		// component. Registry ownership does not depend on editor eligibility.
		bool logical = MS_MatchEntityRegistry.SetLogicalParent(entity, m_Layer);
		if (logical)
			m_iLogicalCount++;
		// Wake buoyant vehicles once so gravity and buoyancy settle the authored pose.
		// ACTIVE still permits sleep; preserve prefabs that already stay awake.
		Physics physics = entity.GetPhysics();
		if (entity.FindComponent(VehicleBuoyancyComponent) && physics && physics.IsDynamic() && !physics.IsActive())
			physics.SetActive(ActiveState.ACTIVE);
		m_LastSpawned = entity;
		m_iSpawnedCount++;
		if (placement.m_aSpawnZones)
		{
			Vehicle vehicle = Vehicle.Cast(entity);
			if (!vehicle)
			{
				failureReason = "spawn surface is not a vehicle: " + placement.m_sLabel;
				return false;
			}
			foreach (MS_TeamSpawnZoneEntity zone : placement.m_aSpawnZones)
			{
				zone.BindSpawnVehicle(vehicle, placement.m_aTransform);
				m_mSpawnSurfaces.Set(zone, vehicle);
				PrintFormat("MS_SPAWN_SURFACE event=bound generation=%1 zone=%2 vehicle=%3",
					m_Registry.GetGeneration(), zone.GetName(), vehicle.GetID(), level: LogLevel.DEBUG);
			}
		}
		OnPlacementCreated(placement, entity, logical);
		return true;
	}

	protected void OnPlacementCreated(MS_ArenaPrefabPlacement placement, IEntity entity, bool logical)
	{
	}

	protected MS_EOperationStatus Fail(string reason, out string failureReason)
	{
		m_sFailure = reason;
		failureReason = reason;
		return MS_EOperationStatus.FAILED;
	}
}

// An arena's fixed scenery is rebuilt for each match. A vehicle pad treats it
// as the map-loaded scenery its clearance box already ignores.
modded class MP_PadVehicleSpawnComponent
{
	override protected bool ClearanceTraceCallback(IEntity ent)
	{
		if (!super.ClearanceTraceCallback(ent))
			return false;
		if (ent.GetPhysics().IsDynamic() || FindVehicle(ent))
			return true;
		return !ent.FindComponent(MS_PrefabOwnershipComponent);
	}
}
