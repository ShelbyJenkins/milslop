// Extends MS_MatchOwnershipLiveValidation after its modded host class loads.
// Real authored placements and production construction, only in opt-in runs.
modded class MS_AggressiveLoiteringModeModule
{
	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		if (System.IsCLIParam("msValidateArenaContent") && m_Context)
			PrintFormat("MS_CONTENT_VALIDATION event=mode_start generation=%1", m_Context.m_iGeneration);
		return super.BeginStart(failureReason);
	}
}

modded class MS_ArenaEntity
{
	override bool MS_AppendAutoContent(MS_ArenaContentDefinition definition, out string reason)
	{
		// Keep the thirteen-marker fixture independent of props added to its
		// host venue. Automatic capture has its own authored-arena runs.
		if (System.IsCLIParam("msValidateArenaContent") && !System.IsCLIParam("msValidateAutoArena"))
		{
			reason = "";
			return true;
		}
		return super.MS_AppendAutoContent(definition, reason);
	}
}

modded class MS_ScenarioHostComponent
{
	override protected bool BuildHostConfiguration(out string worldId, out MS_HostPolicy policy,
		out MS_Playlist playlist, out MS_ArenaCatalog arenas,
		out string rejectionReason)
	{
		bool validate = System.IsCLIParam("msValidateArenaContent");
		if (validate && !System.IsCLIParam("msValidateAutoArena") && !MS_InstallContentAuthoring(rejectionReason))
			return false;
		if (!super.BuildHostConfiguration(worldId, policy, playlist, arenas, rejectionReason))
			return false;
		if (validate)
		{
			// Repeat the authored venue, or rotate between the two requested
			// venues while preserving their production definitions.
			MS_Playlist repeated = new MS_Playlist();
			if (System.IsCLIParam("msValidateAutoArena"))
			{
				for (int i; i < playlist.Count(); i++)
					if (playlist.Get(i).m_sArenaId == "skaupoint")
						repeated.Add(playlist.Get(i));
				if (repeated.Count() != 1)
				{
					rejectionReason = "auto content validation needs one Skau Point matchup";
					return false;
				}
				if (System.IsCLIParam("msArenaContentRotation"))
				{
					for (int i; i < playlist.Count(); i++)
						if (playlist.Get(i).m_sArenaId == "vanilla")
							repeated.Add(playlist.Get(i));
					if (repeated.Count() != 2)
					{
						rejectionReason = "rotation validation needs one Vanilla matchup";
						return false;
					}
				}
			}
			else
				repeated.Add(playlist.Get(0));
			playlist = repeated;
		}
		return true;
	}

	protected bool MS_InstallContentAuthoring(out string failureReason)
	{
		array<IEntity> authored = {};
		MS_AuthoringSemanticRegistry.Collect(GetGame().GetWorld(), authored);
		Resource resource = Resource.Load("{8B216AF70DC349E5}Prefabs/Testing/MS_ArenaContentSample.et");
		if (!resource || !resource.IsValid())
		{
			failureReason = "arena content validation template is unavailable";
			return false;
		}
		foreach (IEntity entity : authored)
		{
			MS_ArenaEntity arena = MS_ArenaEntity.Cast(entity);
			if (!arena)
				continue;
			EntitySpawnParams spawn = new EntitySpawnParams();
			spawn.TransformMode = ETransformMode.WORLD;
			arena.GetWorldTransform(spawn.Transform);
			vector origin = spawn.Transform[3];
			origin[1] = arena.GetWorld().GetSurfaceY(origin[0], origin[2]) + 0.5;
			spawn.Transform[3] = origin;
			IEntity group = GetGame().SpawnEntityPrefabLocal(resource, arena.GetWorld(), spawn);
			if (!group)
			{
				failureReason = "arena content validation template could not spawn";
				return false;
			}
			arena.AddChild(group, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			if (group.GetParent() != arena)
			{
				SCR_EntityHelper.DeleteEntityAndChildren(group);
				failureReason = "arena content validation template could not attach";
				return false;
			}
			MS_GroundContentMarkers(group);
		}
		return true;
	}

	protected void MS_GroundContentMarkers(IEntity parent)
	{
		IEntity child = parent.GetChildren();
		while (child)
		{
			MS_ArenaPrefabEntity marker = MS_ArenaPrefabEntity.Cast(child);
			if (marker && marker.GetSpawnPrefab().Contains("MS_ContentWall.et"))
			{
				// Author the static props onto the local terrain before compilation.
				// A shared group elevation cannot fit an uneven courtyard. The
				// production builder still preserves the exact authored matrix.
				vector transform[4];
				marker.GetWorldTransform(transform);
				vector position = transform[3];
				position[1] = marker.GetWorld().GetSurfaceY(position[0], position[2]);
				transform[3] = position;
				marker.SetWorldTransform(transform);
			}
			MS_GroundContentMarkers(child);
			child = child.GetSibling();
		}
	}
}

modded class MS_ArenaContentBuild
{
	protected int m_MS_ContentPolls;

	override MS_EOperationStatus Poll(out string failureReason)
	{
		if (m_sContentKind != "arena" || !System.IsCLIParam("msValidateArenaContent"))
			return super.Poll(failureReason);
		if (m_Registry && m_Definition && !m_bCancelled && m_MS_ContentPolls == 0)
		{
			MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
			if (host)
				host.MS_BeginContentObservation(m_Registry.GetGeneration(), m_Definition.m_aPlacements.Count());
		}
		if (!System.IsCLIParam("msArenaContentAcceptance") && !m_bCancelled
			&& m_Registry && m_Registry.GetGeneration() == 4 && m_iNextPlacement > 0)
		{
			failureReason = "";
			return MS_EOperationStatus.PENDING;
		}
		int before = m_iNextPlacement;
		MS_EOperationStatus status = super.Poll(failureReason);
		m_MS_ContentPolls++;
		PrintFormat("MS_CONTENT_VALIDATION event=batch generation=%1 added=%2 total=%3 polls=%4",
			m_Registry.GetGeneration(), m_iNextPlacement - before, m_iNextPlacement, m_MS_ContentPolls);
		return status;
	}

	override protected void OnPlacementCreated(MS_ArenaPrefabPlacement placement, IEntity entity, bool logical)
	{
		super.OnPlacementCreated(placement, entity, logical);
		if (m_sContentKind != "arena" || !System.IsCLIParam("msValidateArenaContent"))
			return;
		vector actual[4];
		entity.GetWorldTransform(actual);
		float error;
		for (int axis = 0; axis < 4; axis++)
			error = Math.Max(error, vector.Distance(actual[axis], placement.m_aTransform[axis]));
		PrintFormat("MS_CONTENT_VALIDATION event=placement generation=%1 index=%2 registered=%3 physicalParent=%4 logical=%5 transformError=%6",
			m_Registry.GetGeneration(), m_iNextPlacement, m_Registry.Contains(entity), entity.GetParent() != null, logical, error);
		MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
		if (host)
			host.MS_RecordContentPlacement(m_Registry.GetGeneration(), entity, placement.m_rPrefab);
	}

	override void Cancel()
	{
		super.Cancel();
		if (m_sContentKind != "arena" || !System.IsCLIParam("msValidateArenaContent") || !m_Registry)
			return;
		int before = m_iNextPlacement;
		string reason;
		MS_EOperationStatus cancelled = super.Poll(reason);
		PrintFormat("MS_CONTENT_VALIDATION event=cancel generation=%1 built=%2 total=%3 stopped=%4",
			m_Registry.GetGeneration(), before, m_Definition.m_aPlacements.Count(),
			cancelled == MS_EOperationStatus.FAILED && before == m_iNextPlacement);
	}
}

class MS_ContentClientObservation
{
	int m_iGeneration;
	ref set<RplId> m_Ids;
}

modded class MS_HostComponent
{
	[RplProp()]
	protected int m_MS_ContentGeneration;
	[RplProp()]
	protected int m_MS_ContentStage;
	[RplProp()]
	protected int m_MS_ContentExpected;
	[RplProp()]
	protected ref array<RplId> m_MS_ContentIds = {};
	protected int m_MS_ContentClientGeneration;
	protected int m_MS_ContentClientStage;
	protected ref set<RplId> m_MS_ContentSeen = new set<RplId>();
	protected ref array<ref MS_ContentClientObservation> m_MS_ContentRetired = {};
	protected IEntity m_MS_ContentBarrel;
	protected vector m_MS_ContentBarrelOrigin;
	protected float m_MS_ContentBarrelMovement;

	void MS_BeginContentObservation(int generation, int expected)
	{
		if (m_MS_ContentGeneration != generation)
		{
			m_MS_ContentGeneration = generation;
			m_MS_ContentStage = 1;
			m_MS_ContentExpected = expected;
			m_MS_ContentIds.Clear();
			m_MS_ContentBarrel = null;
			m_MS_ContentBarrelOrigin = vector.Zero;
			m_MS_ContentBarrelMovement = 0;
			Replication.BumpMe();
		}
	}

	void MS_RecordContentPlacement(int generation, IEntity entity, ResourceName prefab)
	{
		RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
		m_MS_ContentIds.Insert(replication.Id());
		Replication.BumpMe();
		if (prefab.Contains("MS_ContentBarrel.et"))
		{
			m_MS_ContentBarrel = entity;
			m_MS_ContentBarrelOrigin = entity.GetOrigin();
			entity.GetPhysics().SetVelocity(Vector(2, 0, 0));
		}
		if (System.IsCLIParam("msValidateAutoArena") && Vehicle.Cast(entity) && !m_MS_ContentBarrel)
		{
			m_MS_ContentBarrel = entity;
			m_MS_ContentBarrelOrigin = entity.GetOrigin();
		}
	}

	override protected void MS_ObserveOwnership()
	{
		if (m_MS_ContentBarrel)
			m_MS_ContentBarrelMovement = Math.Max(m_MS_ContentBarrelMovement,
				vector.Distance(m_MS_ContentBarrelOrigin, m_MS_ContentBarrel.GetOrigin()));
		super.MS_ObserveOwnership();
		if (!System.IsCLIParam("msValidateArenaContent") || !m_bIsProxy || m_MS_ContentGeneration == 0)
			return;
		if (m_MS_ContentClientGeneration != m_MS_ContentGeneration)
		{
			// The next build can replicate before our next observation tick.
			// Retain the old IDs even if its brief stage-two update was coalesced.
			if (m_MS_ContentClientGeneration > 0 && m_MS_ContentClientStage != 2)
			{
				MS_ContentClientObservation retired = new MS_ContentClientObservation();
				retired.m_iGeneration = m_MS_ContentClientGeneration;
				retired.m_Ids = m_MS_ContentSeen;
				m_MS_ContentRetired.Insert(retired);
			}
			m_MS_ContentClientGeneration = m_MS_ContentGeneration;
			m_MS_ContentClientStage = 0;
			m_MS_ContentSeen = new set<RplId>();
		}
		for (int index = m_MS_ContentRetired.Count() - 1; index >= 0; index--)
		{
			MS_ContentClientObservation retired = m_MS_ContentRetired[index];
			int remaining = 0;
			foreach (RplId oldId : retired.m_Ids)
			{
				if (Replication.FindItem(oldId))
					remaining++;
			}
			if (remaining == 0)
			{
				PrintFormat("MS_CONTENT_VALIDATION event=client_cleanup generation=%1 present=0 previouslySeen=%2",
					retired.m_iGeneration, retired.m_Ids.Count());
				m_MS_ContentRetired.Remove(index);
			}
		}
		int present;
		foreach (RplId id : m_MS_ContentIds)
		{
			if (Replication.FindItem(id))
			{
				present++;
				m_MS_ContentSeen.Insert(id);
			}
		}
		bool completeRotation = System.IsCLIParam("msArenaContentRotation") && present == m_MS_ContentExpected;
		if (m_MS_ContentStage == 1 && (present > 0 || completeRotation) && m_MS_ContentClientStage == 0
			&& (!System.IsCLIParam("msArenaContentRotation") || completeRotation)
			&& (completeRotation || !System.IsCLIParam("msArenaContentAcceptance") || present == m_MS_ContentIds.Count()))
		{
			PrintFormat("MS_CONTENT_VALIDATION event=client_live generation=%1 present=%2", m_MS_ContentGeneration, present);
			m_MS_ContentClientStage = 1;
		}
		if (m_MS_ContentStage == 2 && present == 0 && m_MS_ContentClientStage != 2)
		{
			PrintFormat("MS_CONTENT_VALIDATION event=client_cleanup generation=%1 present=0 previouslySeen=%2",
				m_MS_ContentGeneration, m_MS_ContentSeen.Count());
			m_MS_ContentClientStage = 2;
		}
	}

	override void MS_OnOwnershipDisposed(MS_MatchEntityRegistry registry)
	{
		super.MS_OnOwnershipDisposed(registry);
		if (!System.IsCLIParam("msValidateArenaContent") || registry.GetGeneration() != m_MS_ContentGeneration)
			return;
		m_MS_ContentStage = 2;
		Replication.BumpMe();
		PrintFormat("MS_CONTENT_VALIDATION event=disposed generation=%1 remaining=%2 barrelMoved=%3",
			registry.GetGeneration(), registry.CountRemaining(), m_MS_ContentBarrelMovement);
	}
}
