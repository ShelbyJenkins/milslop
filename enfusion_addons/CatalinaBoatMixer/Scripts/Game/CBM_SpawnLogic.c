// Native spawn validation and preloading need the possessed body's position.
modded class SCR_PossessSpawnData
{
	override vector GetPosition()
	{
		RplComponent replication = RplComponent.Cast(Replication.FindItem(GetRplId()));
		if (replication && replication.GetEntity())
			return replication.GetEntity().GetOrigin();
		return vector.Zero;
	}
}

class CBM_SpawnGroupEntityClass : VDEP_TeamSpawnGroupEntityClass {}

class CBM_SpawnGroupEntity : VDEP_TeamSpawnGroupEntity
{
	static ref array<CBM_SpawnGroupEntity> s_aGroups = {};

	void CBM_SpawnGroupEntity(IEntitySource src, IEntity parent) { s_aGroups.Insert(this); }
	void ~CBM_SpawnGroupEntity() { s_aGroups.RemoveItem(this); }
}

// Ship-parented groups contribute to the game mode's single arena.
class CBM_SpawnAreas : VDEP_DefaultSpawnArenaAuthoringSource
{
	override void Collect(BaseWorld world, notnull array<ref VDEP_SpawnArenaAuthoringRoot> roots)
	{
		super.Collect(world, roots);
		foreach (VDEP_SpawnArenaAuthoringRoot root : roots)
		{
			if (root.m_Entity != GetGame().GetGameMode() || root.m_sArenaKey != CBM_SpawnLogic.ARENA_KEY)
				continue;
			root.m_bIgnoreScannedDescendants = true;
			root.m_aTeamBindingOverrides = {};
			string failure;
			foreach (CBM_SpawnGroupEntity group : CBM_SpawnGroupEntity.s_aGroups)
			{
				if (!group || group.IsDeleted() || group.GetWorld() != world)
					continue;
				if (!group.ValidateAffiliationContract(failure))
					break;
				if (!group.IsEnabled())
					continue;
				VDEP_TeamSpawnAreaBinding binding;
				if (!group.TryBuildBinding(binding, failure) || !Merge(root.m_aTeamBindingOverrides, binding, failure))
					break;
			}
			if (root.m_aTeamBindingOverrides.IsEmpty() && failure.IsEmpty())
				failure = "no_enabled_spawn_groups";
			if (!failure.IsEmpty())
			{
				PrintFormat("CBM_SPAWN event=invalid_areas reason=%1", failure, level: LogLevel.ERROR);
				// A missing binding makes VoroDeploy reject the whole arena.
				root.m_aTeamBindingOverrides.Insert(null);
			}
		}
	}

	protected bool Merge(array<ref VDEP_TeamSpawnAreaBinding> bindings, VDEP_TeamSpawnAreaBinding incoming, out string failure)
	{
		failure = "";
		foreach (VDEP_TeamSpawnAreaBinding binding : bindings)
		{
			if (!binding.Matches(incoming.m_eAffiliation, incoming.m_sTeamKey))
				continue;
			if (binding.m_eCapacityBehavior != incoming.m_eCapacityBehavior)
			{
				failure = "conflicting_capacity_behavior:" + incoming.m_sTeamKey;
				return false;
			}
			foreach (VDEP_TeamSpawnRegionBinding region : incoming.m_aRegions)
			{
				region.m_sRegionKey = string.Format("region_%1", binding.m_aRegions.Count() + 1);
				binding.m_aRegions.Insert(region);
			}
			return true;
		}
		bindings.Insert(incoming);
		return true;
	}
}

class CBM_SpawnContext : VDEP_SpawnRequestObserver
{
	int m_iPlayerId;
	int m_iHandle;
	PlayerController m_Controller;
	SCR_BasePlayerLoadout m_Loadout;
	ResourceName m_Prefab;
	IEntity m_Entity;
	ref VDEP_SpawnResult m_Result;
	bool m_bFailed;
	bool m_bPossessed;
	float m_fPossessionDeadline;
	protected CBM_SpawnLogic m_Logic;

	void CBM_SpawnContext(CBM_SpawnLogic logic) { m_Logic = logic; }

	override void OnSpawnRequestStateChanged(int requestHandle, VDEP_SpawnRequest request, VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		if (!m_Logic || m_bFailed) return;
		m_iHandle = requestHandle;
		if (state == VDEP_ESpawnRequestState.COMMITTED)
		{
			m_Result = result;
			m_fPossessionDeadline = GetGame().GetWorld().GetWorldTime() + 30000;
			PrintFormat("CBM_SPAWN event=committed player=%1 entity=%2 position=%3", m_iPlayerId, m_Entity, result.m_vPosition, level: LogLevel.DEBUG);
			if (m_iPlayerId > 0) m_Logic.Possess(this);
		}
		else if (state == VDEP_ESpawnRequestState.FAILED || state == VDEP_ESpawnRequestState.CANCELLED)
		{
			m_bFailed = true;
			if (m_iPlayerId > 0) m_Logic.OnPlayerSpawnFailed_S(m_iPlayerId);
		}
	}
}

class CBM_SpawnParticipants : VDEP_SpawnParticipantProvider
{
	protected ref VDEP_SpawnParticipantSnapshot m_Snapshot;
	protected string m_sTeam;

	override VDEP_ESpawnParticipantOutcome Collect(VDEP_SpawnRequest request, VDEP_PlayArea effectiveArea, out VDEP_SpawnParticipantSnapshot snapshot)
	{
		m_Snapshot = new VDEP_SpawnParticipantSnapshot();
		m_sTeam = request.m_sTeamKey;
		GetGame().GetWorld().QueryEntitiesBySphere(effectiveArea.GetCentre(), effectiveArea.GetBoundingRadius() + 60,
			CollectCharacter, null, EQueryEntitiesFlags.DYNAMIC);
		snapshot = m_Snapshot;
		m_Snapshot = null;
		return VDEP_ESpawnParticipantOutcome.READY;
	}

	protected bool CollectCharacter(IEntity entity)
	{
		SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(entity);
		if (!character || character.IsDeleted())
			return true;
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(character.FindComponent(SCR_CharacterControllerComponent));
		if (controller && controller.GetLifeState() == ECharacterLifeState.DEAD)
			return true;
		VDEP_SpawnParticipant participant = new VDEP_SpawnParticipant(entity, entity.GetOrigin(), 0.5, 0.25, character.GetFactionKey());
		if (!m_sTeam.IsEmpty() && character.GetFactionKey() == m_sTeam)
			m_Snapshot.m_aFriendlies.Insert(participant);
		else
			m_Snapshot.m_aEnemies.Insert(participant);
		return true;
	}
}

class CBM_SpawnMaterializer : VDEP_SpawnMaterializer
{
	override VDEP_ESpawnMaterializeOutcome Materialize(VDEP_SpawnRequest request, VDEP_SpawnResult result, out IEntity committedEntity)
	{
		CBM_SpawnContext spawn = CBM_SpawnContext.Cast(request.m_Observer);
		committedEntity = null;
		if (!spawn || spawn.m_bFailed || (spawn.m_iPlayerId > 0
			&& GetGame().GetPlayerManager().GetPlayerController(spawn.m_iPlayerId) != spawn.m_Controller))
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		Resource resource = Resource.Load(spawn.m_Prefab);
		if (!resource || !resource.IsValid())
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(result.GetFacingYawPitchRoll(), params.Transform);
		params.Transform[3] = result.m_vPosition;
		spawn.m_Entity = GetGame().SpawnEntityPrefab(resource, null, params);
		if (!spawn.m_Entity)
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		if (spawn.m_Loadout)
			spawn.m_Loadout.OnLoadoutSpawned(GenericEntity.Cast(spawn.m_Entity), spawn.m_iPlayerId);
		committedEntity = spawn.m_Entity;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}
}

// Standalone CBM scenarios use native faction/loadout selection and possession,
// with the same VoroDeploy placement service used by Assisted.
[BaseContainerProps(category: "Respawn")]
class CBM_SpawnLogic : SCR_AutoSpawnLogic
{
	static const string ARENA_KEY = "cbm";
	protected VDEP_SpawnServiceComponent m_Service;
	protected ref CBM_SpawnParticipants m_Participants = new CBM_SpawnParticipants();
	protected ref CBM_SpawnMaterializer m_Materializer = new CBM_SpawnMaterializer();
	protected ref map<int, ref CBM_SpawnContext> m_mPlayers = new map<int, ref CBM_SpawnContext>();
	protected int m_iRequestSequence;

	override void OnInit(SCR_RespawnSystemComponent owner)
	{
		super.OnInit(owner);
		m_Service = VDEP_SpawnServiceComponent.Cast(GetGame().GetGameMode().FindComponent(VDEP_SpawnServiceComponent));
		if (m_Service)
			m_Service.ConfigureArenaAuthoringSource(new CBM_SpawnAreas());
	}

	CBM_SpawnContext GetPlayerSpawn(int playerId) { return m_mPlayers.Get(playerId); }

	protected bool Ready()
	{
		VDEP_ESpawnFailure failure;
		return m_Service && m_Service.IsReady() && m_Service.OpenSession(ARENA_KEY, 1, failure);
	}

	protected bool Enqueue(CBM_SpawnContext spawn, Faction faction = null)
	{
		m_iRequestSequence++;
		VDEP_SpawnActorProfile profile = VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false);
		VDEP_SpawnRequest request;
		string key = string.Format("cbm:%1", m_iRequestSequence);
		if (!faction || SCR_FreeForAllFaction.Cast(faction))
			request = VDEP_SpawnRequest.CreateTeamless(key, ARENA_KEY, 1, profile, m_Participants, m_Materializer, spawn);
		else
			request = VDEP_SpawnRequest.Create(key, ARENA_KEY, 1, faction.GetFactionKey(), profile, m_Participants, m_Materializer, spawn);
		request.m_bPlayerSpawnRequest = true;
		request.m_bAIControlled = spawn.m_iPlayerId == 0;
		VDEP_ESpawnFailure failure;
		return m_Service.Enqueue(request, spawn.m_iHandle, failure);
	}

	override protected void DoSpawn_S(int playerId)
	{
		PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(playerId);
		if (!controller)
			return;
		CBM_SpawnContext pending = m_mPlayers.Get(playerId);
		if (pending && !pending.m_bFailed && !pending.m_bPossessed)
			return;
		if (!Ready())
		{
			super.OnPlayerSpawnFailed_S(playerId);
			return;
		}
		Faction faction;
		if (!GetForcedFaction(faction))
		{
			array<Faction> factions = {};
			GetGame().GetFactionManager().GetFactionsList(factions);
			if (factions.IsEmpty())
				return;
			faction = factions.GetRandomElement();
		}
		GetPlayerFactionComponent_S(playerId).RequestFaction(faction);
		SCR_BasePlayerLoadout loadout;
		if (!GetForcedLoadout(loadout))
			loadout = GetGame().GetLoadoutManager().GetRandomFactionLoadout(faction);
		if (!loadout)
		{
			super.OnPlayerSpawnFailed_S(playerId);
			return;
		}
		GetPlayerLoadoutComponent_S(playerId).RequestLoadout(loadout);
		CBM_SpawnContext spawn = new CBM_SpawnContext(this);
		spawn.m_iPlayerId = playerId;
		spawn.m_Controller = controller;
		spawn.m_Loadout = loadout;
		spawn.m_Prefab = loadout.GetLoadoutResource();
		m_mPlayers.Set(playerId, spawn);
		if (!Enqueue(spawn, faction))
			OnPlayerSpawnFailed_S(playerId);
	}

	CBM_SpawnContext SpawnBot(ResourceName prefab)
	{
		if (!Ready())
			return null;
		CBM_SpawnContext spawn = new CBM_SpawnContext(this);
		spawn.m_Prefab = prefab;
		spawn.m_bFailed = !Enqueue(spawn);
		return spawn;
	}

	void Possess(CBM_SpawnContext spawn)
	{
		if (m_mPlayers.Get(spawn.m_iPlayerId) != spawn || spawn.m_bFailed || spawn.m_bPossessed)
			return;
		VDEP_SpawnSurface surface = spawn.m_Result.m_Surface;
		if (!spawn.m_Entity || spawn.m_Entity.IsDeleted()
			|| GetGame().GetPlayerManager().GetPlayerController(spawn.m_iPlayerId) != spawn.m_Controller
			|| GetGame().GetWorld().GetWorldTime() > spawn.m_fPossessionDeadline
			|| (surface && !surface.IsAvailable()))
		{
			OnPlayerSpawnFailed_S(spawn.m_iPlayerId);
			return;
		}
		if (surface && !surface.IsReadyForPossession(spawn.m_Entity))
		{
			GetGame().GetCallqueue().CallLater(Possess, 0, false, spawn);
			return;
		}
		SCR_PossessSpawnData data = SCR_PossessSpawnData.FromEntity(spawn.m_Entity);
		if (!data || !GetPlayerRespawnComponent_S(spawn.m_iPlayerId).RequestSpawn(data))
			OnPlayerSpawnFailed_S(spawn.m_iPlayerId);
	}

	override void OnPlayerSpawned_S(int playerId, IEntity entity)
	{
		super.OnPlayerSpawned_S(playerId, entity);
		CBM_SpawnContext spawn = m_mPlayers.Get(playerId);
		if (!spawn || spawn.m_Entity != entity || spawn.m_bPossessed)
			return;
		spawn.m_bPossessed = true;
		if (spawn.m_Result.m_Surface)
			spawn.m_Result.m_Surface.OnPossessed(entity);
		PrintFormat("CBM_SPAWN event=possessed player=%1 entity=%2", playerId, entity, level: LogLevel.DEBUG);
	}

	protected void Cancel(int playerId)
	{
		CBM_SpawnContext spawn = m_mPlayers.Get(playerId);
		m_mPlayers.Remove(playerId);
		if (!spawn || spawn.m_bPossessed)
			return;
		spawn.m_bFailed = true;
		if (m_Service && m_Service.IsRequestPending(spawn.m_iHandle))
			m_Service.CancelRequest(spawn.m_iHandle);
		if (spawn.m_Entity && !spawn.m_Entity.IsDeleted()
			&& GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(spawn.m_Entity) == 0)
			RplComponent.DeleteRplEntity(spawn.m_Entity, false);
	}

	override void OnPlayerSpawnFailed_S(int playerId)
	{
		Cancel(playerId);
		if (GetGame().GetPlayerManager().GetPlayerController(playerId))
			super.OnPlayerSpawnFailed_S(playerId);
	}

	override void OnPlayerDisconnected_S(int playerId, KickCauseCode cause, int timeout)
	{
		Cancel(playerId);
		super.OnPlayerDisconnected_S(playerId, cause, timeout);
	}
}
