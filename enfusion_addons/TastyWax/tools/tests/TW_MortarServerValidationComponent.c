// Test-only full native burn in the offline dedicated executable.
[ComponentEditorProps(category: "TastyWax/Testing")]
class TW_MortarServerValidationComponentClass : TW_ServerValidationComponentClass {}

class TW_MortarServerValidationComponent : TW_ServerValidationComponent
{
	protected TW_ChromaticSmokeEmitterComponent m_Emitter;
	protected ParticleEffectEntity m_Original;
	protected IEntity m_Source;
	override string GetLabel() { return "TW_MORTAR_SERVER"; }

	override protected void Begin()
	{
		Check(System.IsConsoleApp(), "dedicated_server");
		EntitySpawnParams params = new EntitySpawnParams();
		params.Transform[3] = "128 2 128";
		IEntity source = GetGame().SpawnEntityPrefab(Resource.Load("{C643000000000010}Prefabs/Smoke/TW_Smoke_Mortar.et"), GetOwner().GetWorld(), params);
		m_Source = source;
		Check(source != null, "prefab_spawned");
		if (!source)
		{
			Finish();
			return;
		}
		m_Emitter = TW_ChromaticSmokeEmitterComponent.Cast(source.FindComponent(TW_ChromaticSmokeEmitterComponent));
		Check(m_Emitter != null, "component_available");
		if (!m_Emitter)
		{
			Finish();
			return;
		}
		ParticleEffectEntitySpawnParams spawn = new ParticleEffectEntitySpawnParams();
		spawn.TargetWorld = GetOwner().GetWorld();
		spawn.Parent = source;
		spawn.PlayOnHeadlessClient = true;
		spawn.UseFrameEvent = true;
		spawn.DeleteWhenStopped = false;
		m_Original = ParticleEffectEntity.SpawnParticleEffect("{273A8DD1950A31DA}Particles/Weapon/Smoke_Mortar_Shell.ptc", spawn);
		GetGame().GetCallqueue().CallLater(CheckLoaded, 500, false);
		GetGame().GetCallqueue().CallLater(CheckParticles, 5000, false);
	}

	protected void CheckLoaded()
	{
		Check(m_Original && m_Original.GetParticles(), "vanilla_loaded");
		if (!m_Original || !m_Original.GetParticles())
		{
			Finish();
			return;
		}
		Check(m_Emitter.IsInitialized() && m_Emitter.IsEmissionRequested(), "headless_auto_start");
		ref array<ParticleEffectEntity> effects = {};
		m_Emitter.GetActiveEffects(effects);
		ref array<string> names = {};
		m_Original.GetParticles().GetEmitterNames(names);
		int cloudCount;
		foreach (string name : names)
			if (name == "Smoke_instant" || name == "Smoke_Dense" || name == "Smoke_After")
				cloudCount++;
		Check(effects.Count() == cloudCount && cloudCount == 2, "two_native_occluding_layers");
		float maxDuration;
		int selected = TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(m_Emitter.GetSelectedResourceIndex(), 1);
		foreach (ParticleEffectEntity effect : effects)
		{
			ref array<string> memberNames = {};
			effect.GetParticles().GetEmitterNames(memberNames);
			int originalIndex = names.Find(TW_ChromaticSmokeGeneratedResources.GetMasterEmitterName(memberNames[selected]));
			Check(originalIndex >= 0, "native_layer_name=" + memberNames[selected]);
			if (originalIndex < 0)
				continue;
			float duration;
			float originalDuration;
			float lifetime;
			float lifetimeRandom;
			bool repeat;
			effect.GetParticles().GetParam(selected, EmitterParam.EMITTING_TIME, duration);
			effect.GetParticles().GetParam(selected, EmitterParam.LIFETIME, lifetime);
			effect.GetParticles().GetParam(selected, EmitterParam.LIFETIME_RND, lifetimeRandom);
			effect.GetParticles().GetParam(selected, EmitterParam.REPEAT, repeat);
			m_Original.GetParticles().GetParamOrig(originalIndex, EmitterParam.EMITTING_TIME, originalDuration);
			Check(duration == originalDuration && !repeat, "native_finite_timing");
			maxDuration = Math.Max(maxDuration, duration + lifetime + lifetimeRandom);
		}
		if (m_Failed)
		{
			Finish();
			return;
		}
		int delay = (maxDuration + 5) * 1000;
		Print("TW_MORTAR_SERVER checking_cleanup_after_ms=" + delay);
		GetGame().GetCallqueue().CallLater(CheckFinished, delay, false);
	}

	protected void CheckParticles()
	{
		ref array<ParticleEffectEntity> effects = {};
		m_Emitter.GetActiveEffects(effects);
		int count;
		foreach (ParticleEffectEntity effect : effects)
			count += effect.GetParticles().GetNumParticles();
		Check(count > 0, "live_smoke_particles=" + count);
		Check(m_Original && m_Original.GetParticles() && m_Original.GetParticles().GetNumParticles() > 0, "vanilla_live_particles");
		if (m_Failed)
			Finish();
	}

	protected void CheckFinished()
	{
		Check(m_Original.GetState() == EParticleEffectState.STOPPED, "vanilla_burnout");
		Check(!m_Emitter.IsEmissionRequested() && m_Emitter.GetMaterializedEffectCount() == 0, "smoke_burnout_and_cleanup");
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
		if (m_Source) RplComponent.DeleteRplEntity(m_Source, false);
	}
}
