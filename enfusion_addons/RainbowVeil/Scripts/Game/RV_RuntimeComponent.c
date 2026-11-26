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
		RV_ZoneMembershipComponent membership = GetMembershipComponent();
		if (membership)
			membership.StartMembershipRuntime();
		array<Managed> rules = {};
		m_RuntimeEntity.FindComponents(RV_RuntimeRuleComponent, rules);
		foreach (Managed entry : rules)
		{
			RV_RuntimeRuleComponent rule = RV_RuntimeRuleComponent.Cast(entry);
			if (rule)
				rule.OnGameModeStart();
		}
		PrintFormat("RV_RUNTIME event=started rules=%1 prefab=%2", rules.Count(), m_rRuntimePrefab, level: LogLevel.DEBUG);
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
	}

	override void OnDelete(IEntity owner)
	{
		StopRuntime();
		super.OnDelete(owner);
	}

	protected void StopRuntime()
	{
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
}
