// One game-mode integration point. The shared prefab owns the feature list so
// consumers receive newly installed features when they update RainbowVeil.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Runtime", description: "Starts RainbowVeil's shared presentation and rule features. Place beside RV_PlayZoneComponent on the game mode.")]
class RV_RuntimeComponentClass : SCR_BaseGameModeComponentClass
{
}

class RV_RuntimeComponent : SCR_BaseGameModeComponent
{
	[Attribute("{92FEE0263E184AC9}Prefabs/Runtime/RV_DefaultRuntime.et", UIWidgets.ResourceNamePicker, "Shared feature installation. Inherit this prefab to extend RV without copying its feature list.", "et", category: "RainbowVeil")]
	protected ResourceName m_rRuntimePrefab;
	protected IEntity m_RuntimeEntity;
	protected bool m_bRulesStarted;
	// A path zone's moving wall runs as its own zone, with its own Settings and
	// a second copy of the features, on every machine.
	protected static const ResourceName LINKED_WALL_ZONE_PREFAB = "{BA3732EDE0842FCA}Prefabs/Runtime/RV_LinkedWallZone.et";
	protected RV_PlayZoneComponent m_PlayZone;
	protected IEntity m_LinkedWallZone;
	protected IEntity m_LinkedWallRuntime;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		// Native environment probes must exist before the world's initial
		// volume collection. Rules still wait for the game-mode start below.
		EnsureRuntime();
		ClearEventMask(owner, EntityEvent.INIT);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		EnsureRuntime();
		if (!m_RuntimeEntity || m_bRulesStarted)
			return;
		m_bRulesStarted = true;
		int ruleCount = StartRules(m_RuntimeEntity);
		if (m_LinkedWallRuntime)
			StartRules(m_LinkedWallRuntime);
		PrintFormat("RV_RUNTIME event=started rules=%1 prefab=%2", ruleCount, m_rRuntimePrefab);
	}

	protected static int StartRules(notnull IEntity runtimeEntity)
	{
		RV_ZoneMembershipComponent membership = RV_ZoneMembershipComponent.Cast(
			runtimeEntity.FindComponent(RV_ZoneMembershipComponent));
		if (membership)
			membership.StartMembershipRuntime();
		array<Managed> rules = {};
		runtimeEntity.FindComponents(RV_RuntimeRuleComponent, rules);
		foreach (Managed entry : rules)
		{
			RV_RuntimeRuleComponent rule = RV_RuntimeRuleComponent.Cast(entry);
			if (rule)
				rule.OnGameModeStart();
		}
		return rules.Count();
	}

	protected void EnsureRuntime()
	{
		if (m_RuntimeEntity || !GetGame() || !GetGame().InPlayMode())
			return;
		Resource resource = Resource.Load(m_rRuntimePrefab);
		if (!resource || !resource.IsValid())
		{
			Print("RV_RUNTIME event=start_failed reason=invalid_prefab", LogLevel.ERROR);
			return;
		}
		m_RuntimeEntity = GetGame().SpawnEntityPrefabLocal(resource, GetOwner().GetWorld());
		if (!RV_RuntimeEntity.Cast(m_RuntimeEntity))
		{
			StopRuntime();
			Print("RV_RUNTIME event=start_failed reason=invalid_runtime_entity", LogLevel.ERROR);
			return;
		}
		m_PlayZone = RV_PlayZoneComponent.Cast(GetOwner().FindComponent(RV_PlayZoneComponent));
		if (m_PlayZone)
			m_PlayZone.GetOnSnapshotChanged().Insert(OnPlayZoneChanged);
	}

	protected void OnPlayZoneChanged(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int snapshotSerial,
		RV_EPlayZoneStatus status)
	{
		RV_CompiledVeilDescriptor wall;
		if (status == RV_EPlayZoneStatus.READY)
		{
			RV_CompiledVeilDescriptor veil = provider.GetActiveVeilDescriptor();
			if (veil)
				wall = veil.m_MovingWall;
		}
		if (!wall)
		{
			StopLinkedWall();
			return;
		}
		bool starting = !m_LinkedWallRuntime;
		if (starting && !StartLinkedWall())
			return;
		if (!GetLinkedWallPlayZone().SelectLinkedWall(wall, provider.GetActiveZoneId()))
		{
			StopLinkedWall();
			return;
		}
		RV_VeilMotionComponent motion = RV_VeilMotionComponent.Cast(GetOwner().FindComponent(RV_VeilMotionComponent));
		if (starting && motion)
			motion.PublishLinkedWall();
	}

	protected bool StartLinkedWall()
	{
		Resource zoneResource = Resource.Load(LINKED_WALL_ZONE_PREFAB);
		Resource runtimeResource = Resource.Load(m_rRuntimePrefab);
		if (zoneResource && zoneResource.IsValid())
			m_LinkedWallZone = GetGame().SpawnEntityPrefabLocal(zoneResource, GetOwner().GetWorld());
		RV_PlayZoneComponent playZone;
		if (m_LinkedWallZone)
			playZone = RV_PlayZoneComponent.Cast(m_LinkedWallZone.FindComponent(RV_PlayZoneComponent));
		if (playZone && runtimeResource && runtimeResource.IsValid())
			m_LinkedWallRuntime = RV_RuntimeEntity.SpawnFor(playZone, runtimeResource, GetOwner().GetWorld());
		if (!m_LinkedWallRuntime)
		{
			StopLinkedWall();
			Print("RV_RUNTIME event=linked_wall_start_failed", LogLevel.ERROR);
			return false;
		}
		if (m_bRulesStarted)
			StartRules(m_LinkedWallRuntime);
		return true;
	}

	protected void StopLinkedWall()
	{
		if (m_LinkedWallRuntime)
			SCR_EntityHelper.DeleteEntityAndChildren(m_LinkedWallRuntime);
		if (m_LinkedWallZone)
			SCR_EntityHelper.DeleteEntityAndChildren(m_LinkedWallZone);
		m_LinkedWallRuntime = null;
		m_LinkedWallZone = null;
	}

	// The play zone of the active path zone's moving wall; null without one.
	RV_PlayZoneComponent GetLinkedWallPlayZone()
	{
		if (!m_LinkedWallZone)
			return null;
		return RV_PlayZoneComponent.Cast(m_LinkedWallZone.FindComponent(RV_PlayZoneComponent));
	}

	IEntity GetLinkedWallRuntimeEntity() { return m_LinkedWallRuntime; }

	override void OnDelete(IEntity owner)
	{
		StopRuntime();
		super.OnDelete(owner);
	}

	protected void StopRuntime()
	{
		if (m_PlayZone)
			m_PlayZone.GetOnSnapshotChanged().Remove(OnPlayZoneChanged);
		m_PlayZone = null;
		StopLinkedWall();
		if (m_RuntimeEntity)
			SCR_EntityHelper.DeleteEntityAndChildren(m_RuntimeEntity);
		m_RuntimeEntity = null;
		m_bRulesStarted = false;
	}

	IEntity GetRuntimeEntity() { return m_RuntimeEntity; }
	ResourceName GetRuntimePrefab() { return m_rRuntimePrefab; }

	// The feature host is local, so send authoritative impacts through the
	// replicated game-mode component. Positions survive death and despawn.
	static void PlayWallSound(ResourceName project, string eventName, vector position)
	{
		if (!Replication.IsServer() || project.IsEmpty() || eventName.IsEmpty())
			return;
		RV_RuntimeComponent runtime = Find();
		if (runtime)
			runtime.Rpc(runtime.RpcDo_PlayWallSound, project, eventName, position);
		PlayWallSoundLocal(project, eventName, position);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_PlayWallSound(ResourceName project, string eventName, vector position)
	{
		PlayWallSoundLocal(project, eventName, position);
	}

	protected static void PlayWallSoundLocal(ResourceName project, string eventName, vector position)
	{
		if (System.IsConsoleApp()) return;
		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		transform[3] = position;
		AudioSystem.PlayEvent(project, eventName, transform);
	}

	RV_ZoneMembershipComponent GetMembershipComponent()
	{
		if (!m_RuntimeEntity)
			return null;

		return RV_ZoneMembershipComponent.Cast(m_RuntimeEntity.FindComponent(RV_ZoneMembershipComponent));
	}

	static RV_RuntimeComponent Find()
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return null;

		return RV_RuntimeComponent.Cast(GetGame().GetGameMode().FindComponent(RV_RuntimeComponent));
	}

	// The host that owns the shared features, which a direct lookup on the game
	// mode misses. Without a hub the caller's own owner is returned unchanged.
	static IEntity ResolveFeatureOwner(IEntity ownerWithoutHub)
	{
		RV_RuntimeComponent runtime = Find();
		if (runtime)
			return runtime.GetRuntimeEntity();
		return ownerWithoutHub;
	}

	// Presentation components may be authored directly on a zone entity, which
	// is a supported way to build a single-zone fixture. When a shared runtime
	// is also installed its copies own the channel, so the zone-hosted ones
	// stay dormant rather than rendering the same curtain twice.
	static bool IsManagedElsewhere(IEntity owner)
	{
		return owner && !RV_RuntimeEntity.Cast(owner) && Find() != null;
	}
}

[EntityEditorProps(category: "GameScripted/RainbowVeil/Runtime", description: "Local host for the shared RV features. Spawned by RV_RuntimeComponent; no geometry, physics or replication.")]
class RV_RuntimeEntityClass : GenericEntityClass
{
}

class RV_RuntimeEntity : GenericEntity
{
	// Set by SpawnFor before construction, so features bind it from OnPostInit.
	protected static RV_PlayZoneComponent s_SpawningPlayZone;
	protected RV_PlayZoneComponent m_PlayZone;

	void RV_RuntimeEntity(IEntitySource src, IEntity parent)
	{
		m_PlayZone = s_SpawningPlayZone;
	}

	// Features on this host follow playZone instead of the game mode's.
	static IEntity SpawnFor(notnull RV_PlayZoneComponent playZone, notnull Resource resource, BaseWorld world)
	{
		s_SpawningPlayZone = playZone;
		IEntity entity = GetGame().SpawnEntityPrefabLocal(resource, world);
		s_SpawningPlayZone = null;
		if (RV_RuntimeEntity.Cast(entity))
			return entity;
		if (entity)
			SCR_EntityHelper.DeleteEntityAndChildren(entity);
		return null;
	}

	RV_PlayZoneComponent GetPlayZone() { return m_PlayZone; }
}
