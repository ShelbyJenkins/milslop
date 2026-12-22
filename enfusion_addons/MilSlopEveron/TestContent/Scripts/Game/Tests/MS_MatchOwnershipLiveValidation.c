// Live observer only; inert unless -msValidateMatchOwnership is supplied.
// It runs the production host, registry, inventory callbacks and replication.
[BaseContainerProps(category: "Respawn")]
modded class MS_SpawnLogic
{
	protected int m_MS_ValidatedPossessionSequence;

	override void OnVoroPlayerPossessed(int playerId, IEntity entity, int matchSequence, bool warmup)
	{
		bool exercise = System.IsCLIParam("msValidateMatchOwnership") && !warmup
			&& m_MS_ValidatedPossessionSequence != matchSequence;
		if (exercise)
			m_mWarmupRespawnSequences.Set(playerId, matchSequence);
		super.OnVoroPlayerPossessed(playerId, entity, matchSequence, warmup);
		if (exercise)
		{
			m_MS_ValidatedPossessionSequence = matchSequence;
			PrintFormat("MS_OWNERSHIP_VALIDATION event=combat_possession generation=%1 registered=%2 warmupTracked=%3 staleIntent=%4",
				matchSequence, m_MatchEntities && m_MatchEntities.Contains(entity),
				HasWarmupPlacement(playerId, matchSequence, entity), m_mWarmupRespawnSequences.Contains(playerId));
		}
	}
}

modded class MS_HostCoordinator
{
	override bool Configure(string worldId, MS_HostPolicy policy, MS_Playlist playlist,
		MS_ArenaCatalog arenas, out string rejectionReason)
	{
		if (!super.Configure(worldId, policy, playlist, arenas, rejectionReason)) return false;
		// The two-arena fixtures start after a known matchup and use normal repeat prevention.
		// One turn each per cycle keeps the arenas alternating whatever weights they ship with.
		string previous;
		if (System.IsCLIParam("msArenaContentRotation")) previous = "vanilla-ttdm";
		if (System.IsCLIParam("msValidateArenaIsolation")) previous = "pils-ttdm";
		if (previous.IsEmpty()) return true;
		m_History.Record(previous);
		foreach (MS_PlaylistEntry entry : playlist.GetEntries())
			entry.m_fWeight = 1;
		return true;
	}

	MS_MatchContext MS_GetOwnershipValidationContext()
	{
		return m_CurrentContext;
	}
}

modded class MS_MatchEntityRegistry
{
	override void Dispose()
	{
		super.Dispose();
		if (!System.IsCLIParam("msValidateMatchOwnership") || !GetGame() || !GetGame().GetGameMode())
			return;
		MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
		if (host)
			host.MS_OnOwnershipDisposed(this);
	}
}

modded class MS_HostComponent
{
	[RplProp()]
	protected int m_MS_OwnershipGeneration;
	[RplProp()]
	protected int m_MS_OwnershipStage;
	[RplProp()]
	protected ref array<RplId> m_MS_OwnershipIds = {};
	[RplProp()]
	protected RplId m_MS_UnrelatedId;
	protected IEntity m_MS_Unrelated;
	protected int m_MS_ClientGeneration;
	protected int m_MS_ClientReported;
	protected ref set<RplId> m_MS_SeenIds = new set<RplId>();
	protected ref MS_MatchEntityRegistry m_MS_ObservedRegistry;
	protected IEntity m_MS_MovingBot;
	protected vector m_MS_BotStart;
	protected float m_MS_MaxBotMovement;
	protected vector m_MS_ProbePosition;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (System.IsCLIParam("msValidateMatchOwnership"))
			GetGame().GetCallqueue().CallLater(MS_ObserveOwnership, 2000, true);
	}

	override void OnGameEnd()
	{
		MS_StopOwnershipObserver();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		MS_StopOwnershipObserver();
		super.OnDelete(owner);
	}

	protected void MS_StopOwnershipObserver()
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(MS_ObserveOwnership);
			GetGame().GetCallqueue().Remove(MS_CompleteStaleSpawn);
		}
		if (!m_bIsProxy && m_MS_Unrelated)
			SCR_EntityHelper.DeleteEntityAndChildren(m_MS_Unrelated);
	}

	protected void MS_ObserveOwnership()
	{
		if (m_bIsProxy)
		{
			MS_ObserveOwnershipClient();
			return;
		}
		if (!m_Coordinator)
			return;
		if (m_MS_MovingBot)
			m_MS_MaxBotMovement = Math.Max(m_MS_MaxBotMovement, vector.DistanceXZ(m_MS_BotStart, m_MS_MovingBot.GetOrigin()));
		MS_MatchContext context = m_Coordinator.MS_GetOwnershipValidationContext();
		MS_EHostPhase interruptedPhase = MS_EHostPhase.STARTING;
		bool forcePreparation = context && context.m_iGeneration == 4
			&& !System.IsCLIParam("msArenaContentAcceptance")
			&& m_Coordinator.GetPhase() == interruptedPhase;
		if (forcePreparation)
		{
			if (!System.IsCLIParam("msValidateArenaContent") && !context.m_Entities.m_MS_CensusReadyToAbort)
				return;
			float elapsed = GetOwner().GetWorld().GetTimestamp().DiffMilliseconds(context.m_CreatedAt);
			// Leave enough time for the client to verify generation three, then
			// observe the partial fourth build before aborting its producers.
			if (elapsed < 5000)
				return;
			if (elapsed >= 9000 && m_MS_OwnershipGeneration == 4)
			{
				MS_MatchEntityRegistry registry = context.m_Entities;
				m_Coordinator.Shutdown();
				m_bRunning = false;
				GetGame().GetCallqueue().Remove(TickHost);
				PrintFormat("MS_OWNERSHIP_VALIDATION event=forced_preparation remaining=%1 closed=%2 unrelated=%3",
					registry.CountRemaining(), !registry.IsOpen(), m_MS_Unrelated != null);
				return;
			}
		}
		if (!context || !context.m_Entities || (m_Coordinator.GetPhase() != MS_EHostPhase.LIVE && !forcePreparation)
			|| m_MS_OwnershipGeneration == context.m_iGeneration)
		{
			return;
		}
		m_MS_ObservedRegistry = context.m_Entities;
		m_MS_OwnershipGeneration = context.m_iGeneration;
		m_MS_OwnershipStage = 1;
		m_MS_MaxBotMovement = 0;
		m_MS_MovingBot = null;
		m_MS_ProbePosition = context.m_ArenaLayer.GetOrigin() + Vector(2, 1, 2);
		IEntity looseItem = MS_SpawnOwnershipProbe("{3E413771E1834D2F}Prefabs/Weapons/Rifles/M16/Rifle_M16A2.et");
		m_MS_ObservedRegistry.Adopt(looseItem, "validation_loose_item");
		if (!m_MS_Unrelated)
		{
			m_MS_Unrelated = MS_SpawnOwnershipProbe("{6E2B48D1A97C3502}Prefabs/Runtime/MS_MatchRoot.et");
			m_MS_UnrelatedId = MS_OwnershipId(m_MS_Unrelated);
		}
		m_MS_ObservedRegistry.CaptureCurrentContents();
		array<IEntity> entities = {};
		m_MS_ObservedRegistry.GetEntities(entities);
		m_MS_OwnershipIds.Clear();
		int logicalGroups;
		int physicalCharacters;
		foreach (IEntity entity : entities)
		{
			RplId id = MS_OwnershipId(entity);
			if (id.IsValid())
				m_MS_OwnershipIds.Insert(id);
			if (SCR_AIGroup.Cast(entity))
			{
				SCR_EditableEntityComponent editable = SCR_EditableEntityComponent.GetEditableEntity(entity);
				if (editable && editable.GetParentEntity() == SCR_EditableEntityComponent.GetEditableEntity(context.m_ActorsLayer)
					&& !entity.GetParent())
				{
					logicalGroups++;
				}
			}
			if (!ChimeraCharacter.Cast(entity))
				continue;
			if (entity.GetParent())
				physicalCharacters++;
			if (!m_MS_MovingBot && GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(entity) == 0)
			{
				SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(entity.FindComponent(SCR_CharacterControllerComponent));
				if (controller && controller.GetLifeState() != ECharacterLifeState.DEAD)
				{
					m_MS_MovingBot = entity;
					m_MS_BotStart = entity.GetOrigin();
				}
			}
		}
		if (m_MS_ObservedRegistry.m_MS_PrefabCensus)
			m_MS_ObservedRegistry.m_MS_PrefabCensus.AddReplicationIds(m_MS_OwnershipIds);
		Replication.BumpMe();
		PrintFormat("MS_OWNERSHIP_VALIDATION event=live generation=%1 recorded=%2 replicated=%3 logicalGroups=%4 physicalCharacters=%5 looseItem=%6 unrelated=%7",
			m_MS_OwnershipGeneration, entities.Count(), m_MS_OwnershipIds.Count(), logicalGroups, physicalCharacters, looseItem != null, m_MS_Unrelated != null);
	}

	void MS_OnOwnershipDisposed(MS_MatchEntityRegistry registry)
	{
		if (m_bIsProxy || registry != m_MS_ObservedRegistry || m_MS_OwnershipStage != 1)
			return;
		m_MS_OwnershipStage = 2;
		Replication.BumpMe();
		PrintFormat("MS_OWNERSHIP_VALIDATION event=disposed generation=%1 remaining=%2 unrelated=%3 botMoved=%4",
			registry.GetGeneration(), registry.CountRemaining(), m_MS_Unrelated != null, m_MS_MaxBotMovement);
		GetGame().GetCallqueue().CallLater(MS_CompleteStaleSpawn, 1000, false, registry);
	}

	protected void MS_CompleteStaleSpawn(MS_MatchEntityRegistry registry)
	{
		if (registry.m_MS_PrefabCensus) registry.m_MS_PrefabCensus.CompleteLateSpawn(registry);
		IEntity late = MS_SpawnOwnershipProbe("{3E413771E1834D2F}Prefabs/Weapons/Rifles/M16/Rifle_M16A2.et");
		bool spawned = late != null;
		bool accepted = registry.Adopt(late, "validation_stale_callback");
		PrintFormat("MS_OWNERSHIP_VALIDATION event=late_completion generation=%1 spawned=%2 accepted=%3 alive=%4 unrelated=%5",
			registry.GetGeneration(), spawned, accepted, late != null, m_MS_Unrelated != null);
	}

	protected IEntity MS_SpawnOwnershipProbe(ResourceName prefab)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return null;
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(spawn.Transform);
		spawn.Transform[3] = m_MS_ProbePosition;
		return GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), spawn);
	}

	protected RplId MS_OwnershipId(IEntity entity)
	{
		if (!entity)
			return RplId.Invalid();
		RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (replication)
			return replication.Id();
		return RplId.Invalid();
	}

	protected void MS_ObserveOwnershipClient()
	{
		if (m_MS_OwnershipGeneration == 0)
			return;
		if (m_MS_ClientGeneration != m_MS_OwnershipGeneration)
		{
			m_MS_ClientGeneration = m_MS_OwnershipGeneration;
			m_MS_ClientReported = 0;
			m_MS_SeenIds.Clear();
		}
		int present;
		foreach (RplId id : m_MS_OwnershipIds)
		{
			RplComponent replication = RplComponent.Cast(Replication.FindItem(id));
			if (!replication || !replication.GetEntity())
				continue;
			present++;
			m_MS_SeenIds.Insert(id);
		}
		bool unrelated = Replication.FindItem(m_MS_UnrelatedId) != null;
		if (m_MS_ClientReported == 0 && m_MS_OwnershipStage == 1 && present > 0 && unrelated)
		{
			PrintFormat("MS_OWNERSHIP_VALIDATION event=client_live generation=%1 present=%2 unrelated=%3", m_MS_ClientGeneration, present, unrelated);
			m_MS_ClientReported = 1;
		}
		if (m_MS_OwnershipStage == 2 && m_MS_ClientReported != 2)
		{
			PrintFormat("MS_OWNERSHIP_VALIDATION event=client_cleanup generation=%1 present=%2 previouslySeen=%3 unrelated=%4",
				m_MS_ClientGeneration, present, m_MS_SeenIds.Count(), unrelated);
			if (present == 0 && unrelated && m_MS_SeenIds.Count() > 0)
				m_MS_ClientReported = 2;
		}
	}
}
