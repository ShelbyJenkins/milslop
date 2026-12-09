//! Local break particles/audio; callers broadcast to clients. Dedicated servers skip both.
[BaseContainerProps()]
class PM_BreakEffect
{
	[Attribute("{66DAEB775AA8CA4C}Particles/Props/Dest_Prop_Metal_Medium.ptc", UIWidgets.ResourceNamePicker, "Particle effect spawned at the break. Empty plays none.", "ptc")]
	protected ResourceName m_Particle;

	[Attribute("{5B79C73C52E6A74A}Sounds/Destruction/Multiphase/Destruction_Multiphase.acp", UIWidgets.ResourceNamePicker, "Sound project holding the break sound. Empty plays none.", "acp")]
	protected ResourceName m_SoundProject;

	[Attribute("SOUND_MPD_BREAK_METAL_HUGE", UIWidgets.EditBox, "Event of the sound project played at the break. Empty plays none.")]
	protected string m_sSoundEvent;

	[Attribute("0 0 0", UIWidgets.EditBox, "World-space offset in metres from the cable mouth for both particles and sound.")]
	protected vector m_vOffset;

	[Attribute("0", UIWidgets.EditBox, "Lift the cue above the local water surface by this many metres when needed. Keeps its horizontal position at the cable mouth. Zero keeps the authored position.", params: "0 inf")]
	protected float m_fWaterClearance;

	//! Resolve each authored effect field without sharing mutable settings between bodies.
	PM_BreakEffect WithOverrides(PM_SettingsOverlay overlay)
	{
		PM_BreakEffect result = new PM_BreakEffect();
		result.m_Particle = overlay.ReadResource("m_Particle", m_Particle);
		result.m_SoundProject = overlay.ReadResource("m_SoundProject", m_SoundProject);
		result.m_sSoundEvent = overlay.ReadString("m_sSoundEvent", m_sSoundEvent);
		result.m_vOffset = overlay.ReadVector("m_vOffset", m_vOffset);
		result.m_fWaterClearance = overlay.ReadFloat("m_fWaterClearance", m_fWaterClearance);
		return result;
	}

	//! Plays the particle and the sound at a world position on this machine.
	void Play(BaseWorld world, vector position)
	{
		if (System.IsConsoleApp())
			return;
		position = CuePosition(world, position);
		PlayParticle(position, world);
		PlaySound(world, position);
	}

	//! Applies the offset and water clearance to a break position.
	vector CuePosition(BaseWorld world, vector position)
	{
		position += m_vOffset;
		if (world && m_fWaterClearance > 0)
		{
			vector surface, waterTransform[4], waterExtents;
			EWaterSurfaceType waterType;
			vector belowCue = position - Vector(0, m_fWaterClearance, 0);
			if (ChimeraWorldUtils.TryGetWaterSurface(world, belowCue, surface, waterType, waterTransform, waterExtents))
				position[1] = Math.Max(position[1], surface[1] + m_fWaterClearance);
		}
		return position;
	}

	ParticleEffectEntity PlayParticle(vector position, BaseWorld world = null)
	{
		if (System.IsConsoleApp() || m_Particle.IsEmpty())
			return null;

		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = world;
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		params.UseFrameEvent = true;
		return ParticleEffectEntity.SpawnParticleEffect(m_Particle, params);
	}

	AudioHandle PlaySound(BaseWorld world, vector position)
	{
		if (System.IsConsoleApp() || m_SoundProject.IsEmpty() || m_sSoundEvent.IsEmpty())
			return AudioHandle.Invalid;

		// A cable snap is an exterior one-shot. Play immediately even when a scenario
		// has no scripted sound-manager module; no asynchronous interior query is needed.
		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		transform[3] = position;
		array<string> signals = {SCR_AudioSource.INTERIOR_SIGNAL_NAME, SCR_AudioSource.DISTANCE_SINAL_NAME};
		array<float> values = {0, AudioSystem.GetDistance(position)};
		return AudioSystem.PlayEvent(m_SoundProject, m_sSoundEvent, transform, signals, values);
	}
}
