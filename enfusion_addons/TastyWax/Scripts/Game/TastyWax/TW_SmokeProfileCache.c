// Runtime-copyable PTC settings captured once per source resource and world.
//
// Enfusion exposes authored emitter defaults only through a materialized
// Particles interface. The cache creates one camera-hidden temporary effect
// during setup, captures its writable defaults, and deletes it synchronously.
// Logical smoke sources subsequently use only this data snapshot and their
// selected visible static-color resource.

class TW_SmokeProfileSnapshot
{
	protected ResourceName m_rSourceParticleEffect;
	protected int m_iEmitterCount;
	protected ref array<float> m_aBirthRates = {};
	protected ref array<ref TW_SmokeEmitterOverride> m_aParameters = {};

	bool Capture(
		ResourceName sourceParticleEffect,
		notnull Particles sourceParticles)
	{
		m_rSourceParticleEffect = sourceParticleEffect;
		m_iEmitterCount = sourceParticles.GetNumEmitters();
		// Empty is a valid native headless layout for a visual-only member.
		// Retain it so composition slot numbers remain stable across hosts.
		if (m_iEmitterCount <= 0 && !System.IsConsoleApp())
			return false;

		// The birth rate is TastyWax-owned (zero bootstrap in generated
		// swatches, driven by the component), so it is captured separately
		// from the registry-driven parameter list, one rate per emitter.
		for (int birthRateIndex = 0; birthRateIndex < m_iEmitterCount; birthRateIndex++)
		{
			float birthRate;
			sourceParticles.GetParamOrig(
				birthRateIndex,
				EmitterParam.BIRTH_RATE,
				birthRate
			);
			m_aBirthRates.Insert(Math.Max(birthRate, 0.0));
		}

		// The capability registry owns the capture list. Generated PTCs only
		// serialize their compile-time shell, so every RUNTIME_REPLAYED
		// parameter captured here is the sole source of that value at runtime.
		ref array<ref TW_SmokeParameterCapability> captureParameters = {};
		TW_SmokeParameterRegistry.GetCaptureParameters(captureParameters);

		for (int emitterIndex = 0; emitterIndex < m_iEmitterCount; emitterIndex++)
		{
			foreach (TW_SmokeParameterCapability capability : captureParameters)
			{
				EmitterParam param = capability.GetRuntimeParam();
				switch (capability.GetValueType())
				{
					case TW_ESmokeOverrideType.FLOAT:
						CaptureFloat(sourceParticles, emitterIndex, param);
						break;
					case TW_ESmokeOverrideType.INTEGER:
						CaptureInteger(sourceParticles, emitterIndex, param);
						break;
					case TW_ESmokeOverrideType.BOOLEAN:
						CaptureBoolean(sourceParticles, emitterIndex, param);
						break;
					case TW_ESmokeOverrideType.VECTOR:
						CaptureVector(sourceParticles, emitterIndex, param);
						break;
				}
			}
		}

		return true;
	}

	bool IsValid()
	{
		return !m_rSourceParticleEffect.IsEmpty()
			&& (m_iEmitterCount > 0 || System.IsConsoleApp());
	}

	ResourceName GetSourceParticleEffect()
	{
		return m_rSourceParticleEffect;
	}

	int GetEmitterCount()
	{
		return m_iEmitterCount;
	}

	float GetFloat(int emitterIndex, EmitterParam param)
	{
		foreach (TW_SmokeEmitterOverride parameter : m_aParameters)
			if (parameter.Matches(emitterIndex, param))
				return parameter.GetFloat();
		return 0.0;
	}

	bool GetBoolean(int emitterIndex, EmitterParam param)
	{
		foreach (TW_SmokeEmitterOverride parameter : m_aParameters)
			if (parameter.Matches(emitterIndex, param))
				return parameter.GetBoolean();
		return false;
	}

	// Emitter 0's authored rate. Kept for callers written against the
	// single-emitter contract; composed sources use GetEmitterBirthRate.
	float GetBirthRate()
	{
		return GetEmitterBirthRate(0);
	}

	float GetEmitterBirthRate(int emitterIndex)
	{
		if (emitterIndex < 0 || emitterIndex >= m_aBirthRates.Count())
			return 0.0;
		return m_aBirthRates[emitterIndex];
	}

	int GetBirthRates(notnull array<float> outBirthRates)
	{
		int initialCount = outBirthRates.Count();
		foreach (float birthRate : m_aBirthRates)
			outBirthRates.Insert(birthRate);
		return outBirthRates.Count() - initialCount;
	}

	// Replays onto a target with the master's emitter layout (same indices).
	void Apply(notnull Particles targetParticles)
	{
		int targetEmitterCount = targetParticles.GetNumEmitters();
		foreach (TW_SmokeEmitterOverride parameter : m_aParameters)
		{
			if (parameter.GetEmitterIndex() < targetEmitterCount)
				parameter.Apply(targetParticles);
		}
	}

	// Replays one master emitter's captured parameters onto a target emitter.
	void ApplyEmitter(notnull Particles targetParticles,
		int sourceEmitterIndex, int targetEmitterIndex)
	{
		if (targetEmitterIndex < 0
			|| targetEmitterIndex >= targetParticles.GetNumEmitters())
			return;
		foreach (TW_SmokeEmitterOverride parameter : m_aParameters)
		{
			if (parameter.GetEmitterIndex() == sourceEmitterIndex)
				parameter.ApplyTo(targetParticles, targetEmitterIndex);
		}
	}

	protected void CaptureFloat(
		notnull Particles sourceParticles,
		int emitterIndex,
		EmitterParam param)
	{
		float value;
		sourceParticles.GetParamOrig(emitterIndex, param, value);
		TW_SmokeEmitterOverride parameter = new TW_SmokeEmitterOverride();
		parameter.SetFloat(emitterIndex, param, value);
		m_aParameters.Insert(parameter);
	}

	protected void CaptureInteger(
		notnull Particles sourceParticles,
		int emitterIndex,
		EmitterParam param)
	{
		int value;
		sourceParticles.GetParamOrig(emitterIndex, param, value);
		TW_SmokeEmitterOverride parameter = new TW_SmokeEmitterOverride();
		parameter.SetInteger(emitterIndex, param, value);
		m_aParameters.Insert(parameter);
	}

	protected void CaptureBoolean(
		notnull Particles sourceParticles,
		int emitterIndex,
		EmitterParam param)
	{
		bool value;
		sourceParticles.GetParamOrig(emitterIndex, param, value);
		TW_SmokeEmitterOverride parameter = new TW_SmokeEmitterOverride();
		parameter.SetBoolean(emitterIndex, param, value);
		m_aParameters.Insert(parameter);
	}

	protected void CaptureVector(
		notnull Particles sourceParticles,
		int emitterIndex,
		EmitterParam param)
	{
		vector value;
		sourceParticles.GetParamOrig(emitterIndex, param, value);
		TW_SmokeEmitterOverride parameter = new TW_SmokeEmitterOverride();
		parameter.SetVector(emitterIndex, param, value);
		m_aParameters.Insert(parameter);
	}
}

class TW_SmokeProfileCache
{
	protected static BaseWorld s_World;
	protected static ref map<ResourceName, ref TW_SmokeProfileSnapshot> s_mProfiles =
		new map<ResourceName, ref TW_SmokeProfileSnapshot>();

	static TW_SmokeProfileSnapshot GetOrCreate(
		ResourceName sourceParticleEffect,
		notnull BaseWorld world)
	{
		if (sourceParticleEffect.IsEmpty())
			return null;

		ResetForWorld(world);

		TW_SmokeProfileSnapshot existing;
		if (s_mProfiles.Find(sourceParticleEffect, existing))
			return existing;

		Resource sourceResource = Resource.Load(sourceParticleEffect);
		if (!sourceResource || !sourceResource.IsValid())
		{
			PrintFormat(
				"TW_SMOKE_PROFILE event=setup_failed reason=ptc_invalid resource=%1",
				sourceParticleEffect,
				level: LogLevel.ERROR
			);
			return null;
		}

		ParticleEffectEntitySpawnParams spawnParams =
			new ParticleEffectEntitySpawnParams();
		spawnParams.TargetWorld = world;
		spawnParams.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(spawnParams.Transform);
		spawnParams.PivotID = -1;
		spawnParams.AutoTransform = false;
		spawnParams.PlayOnSpawn = false;
		// A server loads occluding members and may omit every emitter from a
		// visual-only member. Capture that native layout faithfully.
		spawnParams.PlayOnHeadlessClient = true;
		spawnParams.UseFrameEvent = false;
		spawnParams.DeleteWhenStopped = false;
		spawnParams.UseParentAsVelocitySource = false;

		ParticleEffectEntity referenceEffect =
			ParticleEffectEntity.SpawnParticleEffect(
				sourceParticleEffect,
				spawnParams
			);
		if (!referenceEffect)
		{
			PrintFormat(
				"TW_SMOKE_PROFILE event=setup_failed reason=ptc_spawn_failed resource=%1",
				sourceParticleEffect,
				level: LogLevel.ERROR
			);
			return null;
		}

		// Initialize the PTC interface during setup without allowing the temporary
		// entity to reach a visible or simulated frame.
		referenceEffect.SetCameraMask(0);
		referenceEffect.SetDeleteWhenStopped(false);
		referenceEffect.Play();

		Particles sourceParticles = referenceEffect.GetParticles();
		TW_SmokeProfileSnapshot snapshot = new TW_SmokeProfileSnapshot();
		bool captured = sourceParticles
			&& snapshot.Capture(sourceParticleEffect, sourceParticles);

		if (sourceParticles)
		{
			for (int emitterIndex = 0; emitterIndex < sourceParticles.GetNumEmitters(); emitterIndex++)
			{
				sourceParticles.SetParam(
					emitterIndex,
					EmitterParam.BIRTH_RATE,
					0.0
				);
			}
		}
		referenceEffect.Pause();
		referenceEffect.Stop();
		SCR_EntityHelper.DeleteEntityAndChildren(referenceEffect);

		if (!captured)
		{
			PrintFormat(
				"TW_SMOKE_PROFILE event=setup_failed reason=emitter_missing resource=%1",
				sourceParticleEffect,
				level: LogLevel.ERROR
			);
			return null;
		}

		s_mProfiles.Insert(sourceParticleEffect, snapshot);
		PrintFormat(
			"TW_SMOKE_PROFILE event=setup_complete resource=%1 emitters=%2 birthRate=%3",
			sourceParticleEffect,
			snapshot.GetEmitterCount(),
			snapshot.GetBirthRate(),
			level: LogLevel.DEBUG
		);
		return snapshot;
	}

	protected static void ResetForWorld(notnull BaseWorld world)
	{
		if (s_World == world)
			return;

		s_mProfiles.Clear();
		s_World = world;
	}
}
