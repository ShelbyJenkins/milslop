[ComponentEditorProps(category: "TastyWax/Testing")]
class TW_MortarDropServerValidationComponentClass : TW_ServerValidationComponentClass {}

class TW_MortarDropServerValidationComponent : TW_ServerValidationComponent
{
	protected TW_MortarSmokeDropComponent m_Drop;
	protected IEntity m_Cancelled;
	protected IEntity m_LateCloud;
	protected IEntity m_ExpiredCloud;
	protected EntityID m_DropId;
	protected EntityID m_CloudId;
	protected vector m_Target;
	override string GetLabel() { return "TW_MORTAR_DROP"; }

	override protected void Begin()
	{
		Check(System.IsConsoleApp(), "dedicated_server");
		m_Target = "128 0 128";
		m_Target[1] = GetOwner().GetWorld().GetSurfaceY(128, 128) + 0.1;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = m_Target;
		IEntity source = GetGame().SpawnEntityPrefab(Resource.Load(TW_MortarSmokeDropComponent.PREFAB), GetOwner().GetWorld(), params);
		Check(source != null, "prefab_spawned");
		if (!source) { Finish(); return; }
		m_Drop = TW_MortarSmokeDropComponent.Cast(source.FindComponent(TW_MortarSmokeDropComponent));
		Check(m_Drop && !m_Drop.HasFired() && !source.GetChildren(), "idle_until_fire");
		if (!m_Drop) { Finish(); return; }
		m_DropId = source.GetID();
		Check(m_Drop.Fire(0, 0, 255), "fire_blue");
		Check(!m_Drop.Fire(255, 0, 0) && m_Drop.TW_ValidateColor() == 255, "single_shot_color_locked");
		Check(!source.GetChildren(), "native_start_delay");
		TW_MortarSmokeDropComponent cancelled = TW_MortarSmokeDropComponent.Drop(m_Target + "20 0 0", 255, 0, 0);
		Check(cancelled != null, "drop_helper");
		if (cancelled) m_Cancelled = cancelled.GetOwner();
		GetGame().GetCallqueue().CallLater(DeleteBeforeLaunch, 100, false);
		GetGame().GetCallqueue().CallLater(CheckLaunched, 750, false);
		GetGame().GetCallqueue().CallLater(CheckImpact, 5000, false);
		GetGame().GetCallqueue().CallLater(CheckFinished, 68000, false);
	}

	protected void DeleteBeforeLaunch()
	{
		if (m_Cancelled) RplComponent.DeleteRplEntity(m_Cancelled, false);
	}

	protected void CheckLaunched()
	{
		if (!m_Drop) { Check(false, "drop_still_exists_for_flight"); return; }
		array<SCR_EffectsModuleChildComponent> children = {};
		Check(m_Drop.GetEffectsModuleChildren(children) == 1, "one_native_projectile");
		if (children.Count() != 1) return;
		IEntity shell = children[0].GetOwner();
		Check(shell.GetOrigin()[1] > m_Target[1] + 20 && shell.GetOrigin()[1] < m_Target[1] + 200, "incoming_shell_in_flight");
		CollisionTriggerComponent trigger = CollisionTriggerComponent.Cast(shell.FindComponent(CollisionTriggerComponent));
		array<BaseProjectileEffect> effects = {};
		trigger.GetProjectileEffects(TW_MortarSmokeImpactEffect, effects);
		Check(effects.Count() == 1 && TW_MortarSmokeImpactEffect.Cast(effects[0]).TW_ValidateColor() == 255, "color_handoff_before_launch");
		Check(TW_MortarSmokeImpactEffect.TW_ImpactCount == 0, "no_smoke_before_impact");
	}

	protected void CheckImpact()
	{
		IEntity cloud = TW_MortarSmokeImpactEffect.TW_LastCloud;
		Check(TW_MortarSmokeImpactEffect.TW_ImpactCount == 1 && cloud, "exactly_one_collision_cloud");
		if (!cloud) { Finish(); return; }
		m_CloudId = cloud.GetID();
		Check(vector.Distance(cloud.GetOrigin(), m_Target) < 2, "cloud_at_native_impact_target");
		Check(vector.Distance(cloud.GetOrigin(), TW_MortarSmokeImpactEffect.TW_LastHitPosition) < 0.001, "exact_collision_position");
		TW_ChromaticSmokeEmitterComponent emitter = TW_ChromaticSmokeEmitterComponent.Cast(cloud.FindComponent(TW_ChromaticSmokeEmitterComponent));
		Check(emitter && emitter.IsEmissionRequested() && emitter.GetRequestedRGB01() == "0 0 1", "blue_cloud_playing");
		array<ParticleEffectEntity> effects = {};
		Check(emitter.GetActiveEffects(effects) == 2, "two_native_headless_layers");
		int count;
		foreach (ParticleEffectEntity effect : effects) count += effect.GetParticles().GetNumParticles();
		Check(count > 0, "live_particles=" + count);
		// Check the timestamp boundary separately from the real late join.
		m_LateCloud = TW_MortarSmokeCloudComponent.Spawn(m_Target + "40 0 0", 0x00FF00);
		TW_MortarSmokeCloudComponent.Cast(m_LateCloud.FindComponent(TW_MortarSmokeCloudComponent)).TW_ValidatePlaybackNow(20);
		m_ExpiredCloud = TW_MortarSmokeCloudComponent.Spawn(m_Target + "60 0 0", 0xFF0000);
		TW_MortarSmokeCloudComponent.Cast(m_ExpiredCloud.FindComponent(TW_MortarSmokeCloudComponent)).TW_ValidatePlaybackNow(120);
		GetGame().GetCallqueue().CallLater(CheckReplay, 1000, false);
	}

	protected void CheckReplay()
	{
		Check(!m_ExpiredCloud || m_ExpiredCloud.IsDeleted(), "expired_cloud_does_not_restart");
		TW_ChromaticSmokeEmitterComponent emitter = TW_ChromaticSmokeEmitterComponent.Cast(m_LateCloud.FindComponent(TW_ChromaticSmokeEmitterComponent));
		array<ParticleEffectEntity> effects = {};
		emitter.GetActiveEffects(effects);
		float age;
		int selected = TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(emitter.GetSelectedResourceIndex(), 1);
		foreach (ParticleEffectEntity effect : effects)
		{
			float memberAge;
			effect.GetParticles().GetParam(selected, EmitterParam.CURRENT_TIME, memberAge);
			age = Math.Max(age, memberAge);
		}
		Print("TW_MORTAR_DROP replay_age=" + age);
		Check(age >= 20 && age < 23, "late_cloud_advanced_to_server_age");
		if (m_Failed) Finish();
	}

	protected void CheckFinished()
	{
		Check(!GetOwner().GetWorld().FindEntityByID(m_CloudId), "cloud_cleanup_after_native_burn");
		Check(!GetOwner().GetWorld().FindEntityByID(m_DropId), "native_drop_cleanup");
		Check(!m_LateCloud || m_LateCloud.IsDeleted(), "late_cloud_cleanup");
		Check(TW_MortarSmokeImpactEffect.TW_ImpactCount == 1, "cancelled_drop_never_fired");
		Finish();
	}

	override protected void RemoveCallbacks()
	{
		GetGame().GetCallqueue().Remove(DeleteBeforeLaunch);
		GetGame().GetCallqueue().Remove(CheckLaunched);
		GetGame().GetCallqueue().Remove(CheckImpact);
		GetGame().GetCallqueue().Remove(CheckReplay);
		GetGame().GetCallqueue().Remove(CheckFinished);
	}

	override protected void Cleanup()
	{
		if (m_Drop) RplComponent.DeleteRplEntity(m_Drop.GetOwner(), false);
		if (m_Cancelled) RplComponent.DeleteRplEntity(m_Cancelled, false);
		if (m_LateCloud) RplComponent.DeleteRplEntity(m_LateCloud, false);
		if (m_ExpiredCloud) RplComponent.DeleteRplEntity(m_ExpiredCloud, false);
		if (TW_MortarSmokeImpactEffect.TW_LastCloud)
			RplComponent.DeleteRplEntity(TW_MortarSmokeImpactEffect.TW_LastCloud, false);
	}
}
