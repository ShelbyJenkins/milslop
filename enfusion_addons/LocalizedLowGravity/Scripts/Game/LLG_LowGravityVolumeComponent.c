[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Spatially modulated local gravity and explicit wind. No buoyancy or target altitude; never changes world gravity.")]
class LLG_LowGravityVolumeComponentClass : ScriptComponentClass {}

class LLG_LowGravityVolumeComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, category: "01 Volume")]
	protected bool m_bEnabled;
	[Attribute("10", UIWidgets.EditBox, "Sphere radius in world metres, minimum 0.25. Move the entity to place its centre; entity scale does not resize the field.", category: "01 Volume")]
	protected float m_fRadius;
	[Attribute("0.2", UIWidgets.EditBox, "Base gravity fraction, clamped 0..1. Zero cancels gravity, not motion. Spatial variation can make individual patches negative (upward).", category: "01 Volume")]
	protected float m_fGravityMultiplier;
	[Attribute("1.5", UIWidgets.EditBox, "Inward transition shell, metres. Full effect inside radius minus this distance; normal gravity at the outer radius. Zero gives a hard edge.", category: "01 Volume")]
	protected float m_fEdgeBlendDistance;
	[Attribute("1", UIWidgets.CheckBox, category: "02 Targets")]
	protected bool m_bAffectLooseBodies;
	[Attribute("1", UIWidgets.CheckBox, category: "02 Targets")]
	protected bool m_bAffectVehicles;
	[Attribute("0.05", UIWidgets.EditBox, "Spatial variation in fractions of normal gravity. 0.05 gives +/-5 percentage points. Zero disables modulation.", category: "03 Spatial Field")]
	protected float m_fGravityVariation;
	[Attribute("16", UIWidgets.EditBox, "Repeating X/Z field wavelength, metres. Smooth interpolation avoids cell-boundary kicks. The centre is the most upward patch.", category: "03 Spatial Field")]
	protected float m_fFieldWavelength;
	[Attribute("0 0 0", UIWidgets.EditBox, "Wind velocity in WORLD axes, m/s. Independent of map weather.", category: "04 Wind")]
	protected vector m_vWindVelocity;
	[Attribute("0.15", UIWidgets.EditBox, "Horizontal drag toward authored wind, 1/s. Zero disables coupling including drag.", category: "04 Wind")]
	protected float m_fWindCoupling;
	[Attribute("0.02", UIWidgets.EditBox, "Fallback force-update interval, seconds. Registered bodies with LLG_GravityBodyComponent instead use their native physics step. Does not discover objects.", category: "05 Performance")]
	protected float m_fUpdateInterval;
	[Attribute("0.1", UIWidgets.EditBox, "Native trigger discovery interval, seconds (0.02..1). Independent of force updates; fast complete crossings can be missed.", category: "05 Performance")]
	protected float m_fDiscoveryInterval;
	[Attribute("128", UIWidgets.EditBox, "Maximum registered rigid bodies.", category: "05 Performance")]
	protected int m_iMaximumTargets;
	[Attribute("1", UIWidgets.CheckBox, "Draw the sphere during Play. Independent of the selected-area preview in the editor.", category: "06 Debug")]
	protected bool m_bDrawDebugSphere;
	[Attribute("0", UIWidgets.CheckBox, category: "06 Debug")]
	protected bool m_bLogActivity;
	[Attribute("1", UIWidgets.CheckBox, "Draw the selected sphere and its transition boundary while editing. No runtime geometry or collision.", category: "07 Authoring")]
	protected bool m_bDrawEditorPreview;

	protected static ref array<LLG_LowGravityVolumeComponent> s_Volumes = {};
	protected ref array<IEntity> m_Targets = {};
	protected ref array<IEntity> m_Overlaps = {};
	protected ref array<IEntity> m_DesiredBodies = {};
	protected LLG_GravityTriggerEntity m_DiscoveryTrigger;
	protected bool m_bDiscoveryRunning;
	protected bool m_bDiscoveryFailed;
	protected bool m_bShuttingDown;
	protected int m_iDiscoveryQueries;
	protected int m_iForceUpdates;
	protected int m_iAppliedBodySteps;
	protected ref Shape m_DebugSphere;
	protected float m_fAccumulator;
	protected float m_fLogTime;

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		// Keep the editor API local: it cannot be retained across script reloads.
		WorldEditorAPI api = GetOwner()._WB_GetEditorAPI();
		if (!api)
			return;
		IEntitySource entitySource = api.EntityToSource(owner);
		if (!entitySource || !api.IsEntitySelected(entitySource))
			return;
		// Read authored values, including instance overrides and unsaved edits.
		BaseContainer source = GetComponentSource(owner);
		bool preview = m_bDrawEditorPreview;
		bool enabled = m_bEnabled;
		float radius = m_fRadius;
		float edge = m_fEdgeBlendDistance;
		if (source)
		{
			source.Get("m_bDrawEditorPreview", preview);
			source.Get("m_bEnabled", enabled);
			source.Get("m_fRadius", radius);
			source.Get("m_fEdgeBlendDistance", edge);
		}
		if (!preview)
			return;
		radius = Math.Max(0.25, radius);
		edge = Math.Clamp(edge, 0, radius);
		int color = Color.FromRGBA(80, 180, 255, 255).PackToInt();
		if (!enabled)
			color = Color.FromRGBA(150, 150, 150, 255).PackToInt();
		ShapeFlags flags = ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		Shape.CreateSphere(color, flags, owner.GetOrigin(), radius);
		Shape.CreateCross(color, flags, owner.GetOrigin(), 0.5);
		if (enabled && edge > 0 && radius - edge > 0)
			Shape.CreateSphere(Color.FromRGBA(255, 195, 80, 255).PackToInt(), flags, owner.GetOrigin(), radius - edge);
	}
#endif

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;
		s_Volumes.Insert(this);
		if (m_bDrawDebugSphere && !System.IsConsoleApp())
			m_DebugSphere = Shape.CreateSphere(Color.FromRGBA(80, 180, 255, 180).PackToInt(), ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME, owner.GetOrigin(), Math.Max(0.25, m_fRadius));
		Print(string.Format("[LLG] Ready: %1 radius=%2 baseGravity=%3 variation=%4. COM-sampled field; no buoyancy or forced ragdoll.", owner.GetName(), m_fRadius, Math.Clamp(m_fGravityMultiplier, 0, 1), m_fGravityVariation), LogLevel.NORMAL);
		Print("[LLG] Targets: loose bodies and vehicles only; characters and held equipment are excluded.", LogLevel.NORMAL);
	}

	override void OnDelete(IEntity owner)
	{
		m_bShuttingDown = true;
		s_Volumes.RemoveItem(this);
		ClearMembership();
		if (m_DiscoveryTrigger)
		{
			m_DiscoveryTrigger.Unbind();
			SCR_EntityHelper.DeleteEntityAndChildren(m_DiscoveryTrigger);
			m_DiscoveryTrigger = null;
		}
		m_DebugSphere = null;
		super.OnDelete(owner);
	}

	// One winning field prevents duplicate impulses in overlapping volumes.
	static LLG_LowGravityVolumeComponent FindVolume(IEntity target, vector position)
	{
		if (!target || target.IsDeleted())
			return null;
		LLG_LowGravityVolumeComponent best;
		float bestBlend;
		foreach (LLG_LowGravityVolumeComponent field : s_Volumes)
		{
			if (!field || !field.GetOwner() || field.m_bDiscoveryFailed || field.ResolveTarget(target) != target)
				continue;
			float blend = field.GetBlend(position);
			if (blend > bestBlend)
			{
				best = field;
				bestBlend = blend;
			}
		}
		// Choose geometrically before checking membership. Otherwise two zones
		// whose discovery callbacks run at different points in one frame could
		// each consider themselves the winner and both apply an impulse.
		if (best && best.HasTarget(target))
			return best;
		return null;
	}

	float GetBlend(vector position)
	{
		if (!m_bEnabled || !GetOwner())
			return 0;
		float radius = Math.Max(0.25, m_fRadius);
		float remaining = radius - vector.Distance(GetOwner().GetOrigin(), position);
		if (remaining <= 0)
			return 0;
		return Math.Clamp(remaining / Math.Max(0.001, Math.Clamp(m_fEdgeBlendDistance, 0, radius)), 0, 1);
	}

	vector GetWindAcceleration(vector velocity)
	{
		vector acceleration = (m_vWindVelocity - velocity) * Math.Max(0, m_fWindCoupling);
		acceleration[1] = 0;
		return acceleration;
	}

	float GetGravityAt(vector point)
	{
		float spatial = Math.PI2 / Math.Max(1, m_fFieldWavelength);
		vector relative = point - GetOwner().GetOrigin();
		return Math.Clamp(m_fGravityMultiplier, 0, 1) - Math.Clamp(m_fGravityVariation, 0, 0.25) * Math.Cos(relative[0] * spatial) * Math.Cos(relative[2] * spatial);
	}

	vector GetBodyCorrection(vector point)
	{
		vector gravity = PhysicsWorld.GetGravity(GetOwner());
		vector correction = gravity * (GetGravityAt(point) - 1);
		return correction * GetBlend(point);
	}

	bool HasTarget(IEntity target)
	{
		if (!m_bEnabled || m_bShuttingDown || !m_DiscoveryTrigger || !target || target.IsDeleted())
			return false;
		if (ResolveTarget(target) != target)
			return false;
		return m_Targets.Contains(target);
	}

	int GetBodyCount() { return m_Targets.Count(); }
	int GetDiscoveryQueryCount() { return m_iDiscoveryQueries; }
	int GetForceUpdateCount() { return m_iForceUpdates; }
	int GetAppliedBodySteps() { return m_iAppliedBodySteps; }

	void SetFieldEnabled(bool enabled)
	{
		m_bEnabled = enabled;
		m_bDiscoveryFailed = false;
		if (!enabled)
		{
			if (m_DiscoveryTrigger)
				m_DiscoveryTrigger.Suspend();
			m_bDiscoveryRunning = false;
			ClearMembership();
		}
	}

	protected void ClearMembership()
	{
		m_Targets.Clear();
		m_Overlaps.Clear();
		m_DesiredBodies.Clear();
		m_fAccumulator = 0;
	}

	protected void UpdateDiscovery(IEntity owner)
	{
		if (!m_bEnabled || m_bShuttingDown)
		{
			if (m_bDiscoveryRunning)
			{
				if (m_DiscoveryTrigger)
					m_DiscoveryTrigger.Suspend();
				m_bDiscoveryRunning = false;
				ClearMembership();
			}
			return;
		}
		if (m_bDiscoveryFailed)
			return;
		if (!m_DiscoveryTrigger)
		{
			ClearMembership();
			m_bDiscoveryRunning = false;
			Resource resource = Resource.Load("{B609C03A87F7429D}Prefabs/LLG_GravityTrigger.et");
			if (resource && resource.IsValid())
			{
				EntitySpawnParams parameters = new EntitySpawnParams();
				parameters.TransformMode = ETransformMode.WORLD;
				Math3D.MatrixIdentity4(parameters.Transform);
				parameters.Transform[3] = owner.GetOrigin();
				m_DiscoveryTrigger = LLG_GravityTriggerEntity.Cast(GetGame().SpawnEntityPrefab(resource, owner.GetWorld(), parameters));
			}
			if (!m_DiscoveryTrigger)
			{
				m_bDiscoveryFailed = true;
				Print("[LLG] Discovery trigger could not be created. Field is inactive; no fallback spatial scans.", LogLevel.ERROR);
				return;
			}
			m_DiscoveryTrigger.SetName(owner.GetName() + "_Discovery");
		}
		bool moved = vector.DistanceSq(owner.GetOrigin(), m_DiscoveryTrigger.GetOrigin()) > 0.000001;
		if (moved)
		{
			m_DiscoveryTrigger.SetOrigin(owner.GetOrigin());
			m_DiscoveryTrigger.Update();
		}
		float radius = Math.Max(0.25, m_fRadius);
		float interval = Math.Clamp(m_fDiscoveryInterval, 0.02, 1);
		if (!m_bDiscoveryRunning || radius != m_DiscoveryTrigger.GetSphereRadius() || interval != m_DiscoveryTrigger.GetUpdateRate())
		{
			m_bDiscoveryRunning = true;
			m_DiscoveryTrigger.Bind(this, radius, interval);
			Print(string.Format("[LLG] Trigger bound: %1 discovery=%2 force=%3 client=%4 physicsBody=%5", owner.GetName(), interval, m_fUpdateInterval, Replication.IsClient(), m_DiscoveryTrigger.GetPhysics() != null), LogLevel.NORMAL);
		}
	}

	// Map collision children to one body without ever lifting held equipment.
	// Kept authority-independent so ownership changes need no rediscovery.
	IEntity ResolveTarget(IEntity entity)
	{
		if (!m_bEnabled || m_bShuttingDown || !entity || entity.IsDeleted() || entity == GetOwner())
			return null;
		if (ChimeraCharacter.Cast(entity))
			return null;
		IEntity ancestor = entity.GetParent();
		while (ancestor)
		{
			if (ChimeraCharacter.Cast(ancestor))
				return null;
			ancestor = ancestor.GetParent();
		}
		IEntity root = entity.GetRootParent();
		if (!root)
			root = entity;
		bool vehicle = Vehicle.Cast(root) != null;
		if ((vehicle && !m_bAffectVehicles) || (!vehicle && !m_bAffectLooseBodies))
			return null;
		Physics physics = root.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetMass() <= 0)
			return null;
		return root;
	}

	protected void LogMembership(string action, IEntity target)
	{
		if (!m_bLogActivity || !GetOwner())
			return;
		string name = "<deleted>";
		if (target && !target.IsDeleted())
			name = target.GetName();
		Print(string.Format("[LLG-MEMBERSHIP] %1 zone=%2 target=%3", action, GetOwner().GetName(), name), LogLevel.NORMAL);
	}

	protected void RegisterTarget(IEntity target)
	{
		if (!target)
			return;
		if (!m_Targets.Contains(target) && m_Targets.Count() < Math.Max(1, m_iMaximumTargets))
		{
			m_Targets.Insert(target);
			// A physics-step handler receives no simulation callbacks while its
			// body sleeps. Wake new occupants without waiting for the fallback.
			if (LLG_PhysicsAuthority.CanSimulate(target) && target.GetPhysics())
				target.GetPhysics().SetActive(ActiveState.ACTIVE);
			LogMembership("ENTER body", target);
		}
	}

	void OnDiscoveredEnter(IEntity entity)
	{
		if (!m_bEnabled || m_bShuttingDown)
			return;
		if (!m_Overlaps.Contains(entity))
			m_Overlaps.Insert(entity);
		RegisterTarget(ResolveTarget(entity));
	}

	void OnDiscoveredExit(IEntity entity)
	{
		m_Overlaps.RemoveItem(entity);
		// A vehicle may have several overlapping collision children. Only
		// remove its root when no remaining overlap resolves to that root.
		RebuildMembership();
	}

	void ReconcileOccupants(array<IEntity> cachedInside)
	{
		if (!m_bEnabled || m_bShuttingDown)
		{
			ClearMembership();
			return;
		}
		m_iDiscoveryQueries++;
		m_Overlaps.Copy(cachedInside);
		// Native deletion does not reliably emit OnDeactivate. This also
		// handles pickup/reparenting and fills slots after the target cap frees.
		RebuildMembership();
	}

	protected void RebuildMembership()
	{
		m_DesiredBodies.Clear();
		foreach (IEntity overlap : m_Overlaps)
		{
			IEntity target = ResolveTarget(overlap);
			if (!target)
				continue;
			if (!m_DesiredBodies.Contains(target))
				m_DesiredBodies.Insert(target);
		}
		for (int bodyIndex = m_Targets.Count() - 1; bodyIndex >= 0; bodyIndex--)
		{
			IEntity body = m_Targets[bodyIndex];
			if (!body || !m_DesiredBodies.Contains(body))
			{
				LogMembership("EXIT/cleanup body", body);
				m_Targets.Remove(bodyIndex);
			}
		}
		foreach (IEntity desiredBody : m_DesiredBodies)
			RegisterTarget(desiredBody);
	}

	// Shared force path. The optional body handler supplies the native physics
	// timeslice and pose; unmodified props retain the generic registered loop.
	void ApplyBodyCorrection(IEntity body, float dt, bool nativePose = false)
	{
		if (dt <= 0 || !LLG_PhysicsAuthority.CanSimulate(body))
			return;
		Physics physics = body.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetMass() <= 0)
			return;
		vector center = body.CoordToParent(physics.GetCenterOfMass());
		if (nativePose)
			center = LLG_GravityBodyComponent.GetPhysicalCenter(physics);
		if (FindVolume(body, center) != this)
			return;
		physics.SetActive(ActiveState.ACTIVE);
		physics.ApplyImpulse(GetBodyCorrection(center) * physics.GetMass() * dt);
		physics.ApplyImpulse(GetWindAcceleration(physics.GetVelocity()) * GetBlend(center) * physics.GetMass() * dt);
		m_iAppliedBodySteps++;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || m_bShuttingDown)
			return;
		UpdateDiscovery(owner);
		if (!m_bEnabled || !m_bDiscoveryRunning)
			return;
		m_fAccumulator += timeSlice;
		m_fLogTime += timeSlice;
		if (m_fAccumulator < Math.Max(0.01, m_fUpdateInterval))
			return;
		float dt = Math.Min(m_fAccumulator, 0.1);
		m_fAccumulator = 0;
		m_iForceUpdates++;
		for (int index = m_Targets.Count() - 1; index >= 0; index--)
		{
			IEntity body = m_Targets[index];
			if (!body || body.IsDeleted() || ResolveTarget(body) != body)
			{
				LogMembership("PRUNE body", body);
				m_Targets.Remove(index);
				continue;
			}
			LLG_GravityBodyComponent handler = LLG_GravityBodyComponent.Cast(body.FindComponent(LLG_GravityBodyComponent));
			if (handler && handler.IsEnabled())
				continue;
			ApplyBodyCorrection(body, dt);
		}
		if (m_bLogActivity && m_fLogTime >= 5)
		{
			Print(string.Format("[LLG] %1 bodies=%2 discoveryQueries=%3 forceUpdates=%4 appliedBodySteps=%5", owner.GetName(), m_Targets.Count(), m_iDiscoveryQueries, m_iForceUpdates, m_iAppliedBodySteps), LogLevel.NORMAL);
			m_fLogTime = 0;
		}
	}
}
