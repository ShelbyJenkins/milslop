// Only copied into a disposable validation addon. Runs a complete native burn.
[ComponentEditorProps(category: "TastyWax/Testing")]
class TW_M18ServerValidationComponentClass : TW_ServerValidationComponentClass {}

class TW_M18ServerValidationComponent : TW_ServerValidationComponent
{
	protected IEntity m_Grenade;
	protected TW_ChromaticSmokeEmitterComponent m_Emitter;
	protected ParticleEffectEntity m_Original;
	override string GetLabel() { return "TW_M18_SERVER"; }

	override protected void Begin()
	{
		Check(System.IsConsoleApp(), "dedicated_server");
		EntitySpawnParams params = new EntitySpawnParams();
		params.Transform[3] = "128 2 128";
		Resource resource = Resource.Load("{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et");
		m_Grenade = GetGame().SpawnEntityPrefab(resource, GetOwner().GetWorld(), params);
		Check(m_Grenade != null, "grenade_spawned");
		if (!m_Grenade)
		{
			Finish();
			return;
		}
		m_Emitter = TW_ChromaticSmokeEmitterComponent.Cast(m_Grenade.FindComponent(TW_ChromaticSmokeEmitterComponent));
		m_Emitter.StartEmission();
		ParticleEffectEntitySpawnParams spawn = new ParticleEffectEntitySpawnParams();
		spawn.TargetWorld = GetOwner().GetWorld();
		spawn.Parent = m_Grenade;
		spawn.PlayOnHeadlessClient = true;
		spawn.UseFrameEvent = true;
		spawn.DeleteWhenStopped = false;
		m_Original = ParticleEffectEntity.SpawnParticleEffect("{D1C900C94DD3D4B2}Particles/Weapon/Smoke_grenade_M18_Green.ptc", spawn);
		GetGame().GetCallqueue().CallLater(CheckLoaded, 500, false);
		GetGame().GetCallqueue().CallLater(CheckParticles, 5000, false);
		GetGame().GetCallqueue().CallLater(CheckFinished, 108000, false);
	}

	protected void CheckLoaded()
	{
		Check(m_Emitter.IsInitialized(), "headless_initialized");
		ref array<ParticleEffectEntity> effects = {};
		m_Emitter.GetActiveEffects(effects);
		Check(m_Original && m_Original.GetParticles(), "original_loaded");
		if (!m_Original || !m_Original.GetParticles())
			return;
		int originalCount = m_Original.GetParticles().GetNumEmitters();
		Check(effects.Count() == originalCount && originalCount > 0, "native_occluding_layer_count=" + originalCount);
		ref array<string> names = {};
		m_Original.GetParticles().GetEmitterNames(names);
		int selected = TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(m_Emitter.GetSelectedResourceIndex(), 1);
		foreach (int index, ParticleEffectEntity effect : effects)
		{
			ref array<string> memberNames = {};
			effect.GetParticles().GetEmitterNames(memberNames);
			Check(names.Find(TW_ChromaticSmokeGeneratedResources.GetMasterEmitterName(memberNames[selected])) >= 0,
				"native_occluding_layer_name");
			float duration;
			float rate;
			bool repeat;
			effect.GetParticles().GetParam(selected, EmitterParam.EMITTING_TIME, duration);
			effect.GetParticles().GetParam(selected, EmitterParam.BIRTH_RATE, rate);
			effect.GetParticles().GetParam(selected, EmitterParam.REPEAT, repeat);
			Check(duration == 90 && !repeat && rate > 0, "headless_profile_replayed");
		}
		if (m_Failed)
			Finish();
	}

	protected void CheckParticles()
	{
		ref array<ParticleEffectEntity> effects = {};
		m_Emitter.GetActiveEffects(effects);
		int particles;
		foreach (ParticleEffectEntity effect : effects)
			particles += effect.GetParticles().GetNumParticles();
		Check(particles > 0, "headless_particles=" + particles);
		Check(m_Original.GetParticles().GetNumParticles() > 0, "original_particles");
		if (m_Failed)
			Finish();
	}

	protected void CheckFinished()
	{
		Check(m_Original.GetState() == EParticleEffectState.STOPPED, "original_burnout");
		Check(!m_Emitter.IsEmissionRequested() && m_Emitter.GetMaterializedEffectCount() == 0, "layered_burnout_and_cleanup");
		Finish();
	}

	override protected void RemoveCallbacks()
	{
		GetGame().GetCallqueue().Remove(CheckLoaded);
		GetGame().GetCallqueue().Remove(CheckParticles);
		GetGame().GetCallqueue().Remove(CheckFinished);
	}

	override protected void Cleanup()
	{
		if (m_Original) delete m_Original;
		if (m_Grenade) RplComponent.DeleteRplEntity(m_Grenade, false);
	}
}
