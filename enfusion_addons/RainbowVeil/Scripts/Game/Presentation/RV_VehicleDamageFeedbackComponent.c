// Replicated vehicle-effects presentation anchor. The authoritative rule owns
// the anchor, its placement and the strength; each graphical peer owns only
// its local corona particles and positional static bed.
//
// The corona is additive sprites (RV_VehicleCorona.ptc) rather than an
// emissive vehicle: MaterialParamsComponent has no script methods and
// Material.SetParam mutates the shared material asset. The .ptc authors
// Offset 0 0 0 because EmitterParam.EMITOFFSET is stored without moving the
// emission volume, so the effect entity's own transform places the sheet.
// Particle colour is not runtime addressable, so the teal is baked in; only
// birth rate and light brightness ride the strength.
//
// Script has no volume lever: SCR_AudioSourceConfiguration has no volume
// field, SndBaseModule.SetVolume does nothing, signals can only be set before
// playback on an SCR_AudioSource, and a signal gain curve needs a
// Workbench-compiled .sig. RV_VehicleStatic.acp therefore bakes one event per
// volume stage and this component crossfades between them. The project is
// authored on this entity's SoundComponent because BaseSoundComponent cannot
// change project at runtime.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Emits a client-local blue/teal corona around the parent vehicle and a positional static bed for one replicated vehicle-effects feedback anchor")]
class RV_VehicleDamageFeedbackComponentClass : ScriptComponentClass
{
}

class RV_VehicleDamageFeedbackComponent : ScriptComponent
{
	protected static const float RV_FEEDBACK_STRENGTH_EPSILON = 0.001;
	protected static const float RV_FEEDBACK_MINIMUM_STAGE_STRENGTH = 0.1;
	protected static const float RV_FEEDBACK_MINIMUM_BOUNDS_EXTENT = 0.01;
	protected static const float RV_FEEDBACK_ANCHOR_EPSILON = 0.001;

	[Attribute("1", UIWidgets.CheckBox, "Scale the corona's density and light with the replicated strength. Turn this OFF to make the effect play exactly as authored in the .ptc, which is what you want while tuning it in the Particle Editor.", category: "RainbowVeil/Vehicle Effects Feedback")]
	protected bool m_bCoronaRidesStrength;

	[Attribute("0.35", UIWidgets.Slider, "Density at minimum positive strength, as a fraction of the birth rate authored in the effect. Full strength always plays the authored value.", "0 1 0.01", category: "RainbowVeil/Vehicle Effects Feedback")]
	protected float m_fCoronaMinimumDensity;

	[Attribute("0.25", UIWidgets.Slider, "Light brightness at minimum positive strength, as a fraction of the MaxLV authored in the effect.", "0 1 0.01", category: "RainbowVeil/Vehicle Effects Feedback")]
	protected float m_fCoronaMinimumLight;

	[Attribute("11", UIWidgets.EditBox, "Number of baked volume stages in the static project. Must match the count of <prefix>N events it declares, or the top stages never sound.", "1 32 1", category: "RainbowVeil/Vehicle Effects Feedback")]
	protected int m_iStaticStageCount;

	[Attribute("0.45", UIWidgets.Slider, "Crossfade applied to the outgoing stage when the bed steps up or down, in seconds. Zero cuts, which a sustained bed makes audible.", "0 3 0.05", category: "RainbowVeil/Vehicle Effects Feedback")]
	protected float m_fStaticCrossfadeSeconds;

	[RplProp()]
	protected float m_fStrength;

	[Attribute("{6A1F3C4D5E7B8911}Particles/RainbowVeil/RV_VehicleCorona.ptc", UIWidgets.ResourceNamePicker, "Navigable link to the corona effect. The zone configurator's Corona Particle always replaces it at runtime.", "ptc", category: "RainbowVeil/Vehicle Effects Feedback"), RplProp()]
	protected ResourceName m_rCoronaEffect;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional effect played on the anchor itself, the vehicle's Engine sound point, alongside the static bed. Empty plays nothing. A zone configurator overrides it.", "ptc", category: "RainbowVeil/Vehicle Effects Feedback"), RplProp()]
	protected ResourceName m_rEngineEffect;

	// The authored corona carries its density in BirthRateRND rather than
	// BirthRate, so this ceiling is what makes the sheet thicken with strength.
	[RplProp()]
	protected float m_fCoronaMaximumRandomBirthRate = 55;

	[RplProp()]
	protected string m_sStaticEventPrefix = "RV_VEHICLE_STATIC_";

	// Caps the stage ladder, because nothing in script can attenuate a voice:
	// at 0.5 the bed tops out halfway up and at 0 it never sounds.
	[RplProp()]
	protected float m_fStaticVolumeScale = 1;

	// The sheet's X and Z extents from the vehicle's bounds; zero plays the
	// authored size. Measured by the rule and replicated, because a client's
	// parent link and its RplProps arrive in either order.
	[RplProp()]
	protected vector m_vCoronaFootprint;

	// This anchor in the vehicle's frame: the Engine sound point, or the tyre
	// line for a vehicle without one.
	[RplProp()]
	protected vector m_vLocalAnchor;

	// From this anchor down to the collider bottom, re-resolved by the rule
	// every tick. Zero when the anchor is already on the tyre line.
	[RplProp()]
	protected vector m_vCoronaLocalOffset;

	// Keep the callback on the final field so proxies consume all presentation
	// values as one transaction, including late join.
	[RplProp(onRplName: "OnPresentationStateReplicated")]
	protected int m_iPresentationRevision;

	protected IEntity m_Owner;
	// Each loaded .ptc stays pinned while its path is current, so an effect
	// destroyed at zero strength respawns from the resident resource.
	protected ref Resource m_CoronaResource;
	protected ResourceName m_rLoadedCoronaEffect;
	protected ParticleEffectEntity m_CoronaEffect;
	protected ResourceName m_rSpawnedCoronaEffect;
	protected vector m_vFittedFootprint;
	protected vector m_vAppliedCoronaOffset;
	protected ref Resource m_EngineResource;
	protected ResourceName m_rLoadedEngineEffect;
	protected ParticleEffectEntity m_EngineEffect;
	protected ResourceName m_rSpawnedEngineEffect;
	protected bool m_bEngineSpawnFailureLogged;
	protected bool m_bEngineStartedLogged;
	protected SoundComponent m_SoundComponent;
	protected AudioHandle m_StaticHandle = AudioHandle.Invalid;
	protected int m_iActiveStaticStage = -1;
	protected bool m_bSpawnFailureLogged;
	protected bool m_bAudioFailureLogged;
	protected bool m_bParticleStartedLogged;
	protected bool m_bAudioStartedLogged;
	protected bool m_bLocallyActive;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		if (!System.IsConsoleApp())
			m_SoundComponent = SoundComponent.Cast(owner.FindComponent(SoundComponent));

		OnPresentationStateReplicated();
	}

	override void OnDelete(IEntity owner)
	{
		DestroyCoronaEffect();
		DestroyEngineEffect();
		TerminateStaticBed();
		m_CoronaResource = null;
		m_rLoadedCoronaEffect = "";
		m_EngineResource = null;
		m_rLoadedEngineEffect = "";
		m_SoundComponent = null;
		m_bLocallyActive = false;
		m_Owner = null;
		super.OnDelete(owner);
	}

	void SetPresentationState(float strength, ResourceName coronaEffect, ResourceName engineEffect, vector coronaFootprint,
		vector coronaLocalOffset, vector localAnchor, float maximumRandomBirthRate, string staticEventPrefix,
		float staticVolumeScale)
	{
		if (!Replication.IsServer())
			return;

		float clampedStrength = Math.Clamp(strength, 0, 1);
		float clampedStaticVolumeScale = Math.Clamp(staticVolumeScale, 0, 1);
		float clampedMaximumRandomBirthRate = Math.Max(maximumRandomBirthRate, 1);
		if (Math.AbsFloat(clampedStrength - m_fStrength) <= RV_FEEDBACK_STRENGTH_EPSILON
			&& coronaEffect == m_rCoronaEffect && engineEffect == m_rEngineEffect && coronaFootprint == m_vCoronaFootprint
			&& vector.Distance(coronaLocalOffset, m_vCoronaLocalOffset) <= RV_FEEDBACK_ANCHOR_EPSILON
			&& vector.Distance(localAnchor, m_vLocalAnchor) <= RV_FEEDBACK_ANCHOR_EPSILON
			&& Math.AbsFloat(clampedMaximumRandomBirthRate - m_fCoronaMaximumRandomBirthRate) <= RV_FEEDBACK_STRENGTH_EPSILON
			&& staticEventPrefix == m_sStaticEventPrefix
			&& Math.AbsFloat(clampedStaticVolumeScale - m_fStaticVolumeScale) <= RV_FEEDBACK_STRENGTH_EPSILON)
		{
			return;
		}

		m_fStrength = clampedStrength;
		m_rCoronaEffect = coronaEffect;
		m_rEngineEffect = engineEffect;
		m_vCoronaFootprint = coronaFootprint;
		m_vCoronaLocalOffset = coronaLocalOffset;
		m_vLocalAnchor = localAnchor;
		m_fCoronaMaximumRandomBirthRate = clampedMaximumRandomBirthRate;
		m_sStaticEventPrefix = staticEventPrefix;
		m_fStaticVolumeScale = clampedStaticVolumeScale;
		m_iPresentationRevision++;
		Replication.BumpMe();
		OnPresentationStateReplicated();
	}

	protected void OnPresentationStateReplicated()
	{
		ApplyLocalAnchor();

		if (!m_Owner || m_Owner.IsDeleted() || !GetGame() || System.IsConsoleApp() || m_fStrength <= 0)
		{
			DestroyCoronaEffect();
			DestroyEngineEffect();
			TerminateStaticBed();
			m_bLocallyActive = false;
			return;
		}

		if (!m_bLocallyActive)
		{
			PrintFormat("RV_VEHICLE_FEEDBACK event=local_activated anchor=%1 server=%2 strength=%3 stages=%4",
				m_Owner.GetID(), Replication.IsServer(), m_fStrength, m_iStaticStageCount, level: LogLevel.DEBUG);
		}
		m_bLocallyActive = true;

		ApplyCorona();
		ApplyEngineEffect();
		ApplyStaticStage();
	}

	// Runs on every peer, the dedicated server included, because the anchor's
	// transform is what a joining client receives. Nothing applies before the
	// first presentation state. A proxy whose parent link has not arrived yet is
	// left alone: its stream-in transform carries the placement.
	protected void ApplyLocalAnchor()
	{
		if (m_iPresentationRevision <= 0 || !m_Owner || m_Owner.IsDeleted() || !m_Owner.GetParent())
			return;

		vector local[4];
		m_Owner.GetLocalTransform(local);
		if (vector.Distance(local[3], m_vLocalAnchor) <= RV_FEEDBACK_ANCHOR_EPSILON)
			return;

		local[3] = m_vLocalAnchor;
		m_Owner.SetLocalTransform(local);
	}

	// The bed loops on its own, so this only acts when a strength change moves
	// the stage.
	protected void ApplyStaticStage()
	{
		if (!m_SoundComponent)
			return;

		int stage = ResolveStaticStage(ResolvePresentationScale(), m_iStaticStageCount, m_fStaticVolumeScale);
		if (stage == m_iActiveStaticStage)
			return;

		if (stage <= 0)
		{
			TerminateStaticBed();
			return;
		}

		if (m_sStaticEventPrefix == "")
		{
			if (!m_bAudioFailureLogged)
			{
				m_bAudioFailureLogged = true;
				PrintFormat("RV_VEHICLE_FEEDBACK event=audio_unavailable anchor=%1 reason=empty_event_prefix",
					m_Owner.GetID(), level: LogLevel.WARNING);
			}

			return;
		}

		string eventName = string.Format("%1%2", m_sStaticEventPrefix, stage);
		AudioHandle previous = m_StaticHandle;
		// The anchor may have just moved with its vehicle. The native
		// audibility test must use that position before starting the new stage.
		vector soundTransform[4];
		m_Owner.GetWorldTransform(soundTransform);
		m_SoundComponent.SetTransformation(soundTransform);
		AudioHandle started = m_SoundComponent.SoundEvent(eventName);
		if (started == AudioHandle.Invalid)
		{
			// Native audibility/voice limits can reject an existing event. Keep
			// the previous stage and retry on the next presentation update.
			// Only report a missing event after checking the loaded project.
			if (!m_bAudioFailureLogged)
			{
				m_bAudioFailureLogged = true;
				string reason = "native_start_rejected";
				LogLevel severity = LogLevel.DEBUG;
				if (m_SoundComponent.GetEventIndex(eventName) < 0)
				{
					reason = "event_not_in_project";
					severity = LogLevel.ERROR;
				}
				PrintFormat("RV_VEHICLE_FEEDBACK event=audio_unavailable anchor=%1 soundEvent=%2 reason=%3",
					m_Owner.GetID(), eventName, reason, level: severity);
			}

			return;
		}

		m_bAudioFailureLogged = false;
		m_StaticHandle = started;
		m_iActiveStaticStage = stage;

		// Start the new stage before retiring the old one, so a sustained bed
		// never drops to silence while stepping.
		if (previous != AudioHandle.Invalid)
			AudioSystem.TerminateSoundFadeOut(previous, true, Math.Max(m_fStaticCrossfadeSeconds, 0));

		if (!m_bAudioStartedLogged)
		{
			m_bAudioStartedLogged = true;
			PrintFormat("RV_VEHICLE_FEEDBACK event=audio_started anchor=%1 soundEvent=%2 stage=%3 of=%4 volumeScale=%5",
				m_Owner.GetID(), eventName, stage, m_iStaticStageCount, m_fStaticVolumeScale, level: LogLevel.DEBUG);
		}
	}

	protected void TerminateStaticBed()
	{
		if (m_StaticHandle != AudioHandle.Invalid)
		{
			AudioSystem.TerminateSoundFadeOut(m_StaticHandle, true, Math.Max(m_fStaticCrossfadeSeconds, 0));
			m_StaticHandle = AudioHandle.Invalid;
		}

		m_iActiveStaticStage = -1;
		m_bAudioStartedLogged = false;
	}

	// Sustained, not retriggered: spawned once and re-driven in place whenever
	// strength moves.
	protected void ApplyCorona()
	{
		if (!EnsureCoronaEffect())
			return;

		ApplyCoronaOffset();

		if (!m_bCoronaRidesStrength)
			return;

		Particles particles = m_CoronaEffect.GetParticles();
		if (particles)
			DriveCoronaIntensity(particles);
	}

	protected void ApplyCoronaOffset()
	{
		if (!m_CoronaEffect || m_CoronaEffect.IsDeleted()
			|| vector.Distance(m_vAppliedCoronaOffset, m_vCoronaLocalOffset) <= RV_FEEDBACK_ANCHOR_EPSILON)
		{
			return;
		}

		vector local[4];
		m_CoronaEffect.GetLocalTransform(local);
		local[3] = m_vCoronaLocalOffset;
		m_CoronaEffect.SetLocalTransform(local);
		m_vAppliedCoronaOffset = m_vCoronaLocalOffset;
	}

	// Spawned once on the anchor and re-driven in place like the corona. Its
	// emission volume is authored, not fitted: it is a glow around one point.
	protected void ApplyEngineEffect()
	{
		if (!EnsureEngineEffect())
			return;

		if (!m_bCoronaRidesStrength)
			return;

		Particles particles = m_EngineEffect.GetParticles();
		if (particles)
			DriveCoronaIntensity(particles);
	}

	// Every write is an absolute SetParam derived from the authored value or the
	// replicated ceiling rather than a MultParam, because this runs repeatedly
	// on a long-lived effect and a compounding multiplier would run away.
	protected void DriveCoronaIntensity(notnull Particles particles)
	{
		float scale = ResolvePresentationScale();
		float randomBirthRate = Math.Lerp(1, Math.Max(m_fCoronaMaximumRandomBirthRate, 1), scale);
		float densityScale = Math.Lerp(Math.Clamp(m_fCoronaMinimumDensity, 0, 1), 1, scale);
		float lightScale = Math.Lerp(Math.Clamp(m_fCoronaMinimumLight, 0, 1), 1, scale);

		int emitters = particles.GetNumEmitters();
		for (int i = 0; i < emitters; i++)
		{
			ScaleEmitterParam(particles, i, EmitterParam.BIRTH_RATE, densityScale);
			ScaleEmitterParam(particles, i, EmitterParam.MAX_LV, lightScale);

			// An emitter authored without a random term is a light or a steady
			// sheet, and random births would make it spit sprites.
			float authoredRandomBirthRate;
			particles.GetParamOrig(i, EmitterParam.BIRTH_RATE_RND, authoredRandomBirthRate);
			if (authoredRandomBirthRate > 0)
				particles.SetParam(i, EmitterParam.BIRTH_RATE_RND, randomBirthRate);
		}
	}

	protected void ScaleEmitterParam(notnull Particles particles, int emitterIndex, EmitterParam param, float scale)
	{
		float authored;
		particles.GetParamOrig(emitterIndex, param, authored);
		particles.SetParam(emitterIndex, param, authored * scale);
	}

	// SHAPE_SIZE is stored as HALF-extents (an authored `ShapeSize 0.15 1.7 4.6`
	// reads back as <0.075,0.85,2.3>), so the footprint is halved. The authored
	// Y is the sheet's thickness and is kept. Point emitters have no footprint
	// and are skipped. Returns the first fitted emitter's readback for the spawn
	// log, or zero when nothing was fitted.
	protected vector FitCoronaFootprint(notnull Particles particles, vector footprint)
	{
		vector firstReadback = vector.Zero;
		int emitters = particles.GetNumEmitters();
		for (int i = 0; i < emitters; i++)
		{
			vector authored;
			particles.GetParamOrig(i, EmitterParam.SHAPE_SIZE, authored);
			if (authored[0] <= 0 && authored[2] <= 0)
				continue;

			particles.SetParam(i, EmitterParam.SHAPE_SIZE, Vector(footprint[0] * 0.5, authored[1], footprint[2] * 0.5));

			if (firstReadback == vector.Zero)
				particles.GetParam(i, EmitterParam.SHAPE_SIZE, firstReadback);
		}

		return firstReadback;
	}

	protected bool EnsureCoronaEffect()
	{
		// A particle entity cannot be repointed at another .ptc, so a changed
		// path destroys and respawns it.
		if (m_CoronaEffect && !m_CoronaEffect.IsDeleted())
		{
			if (m_rSpawnedCoronaEffect == m_rCoronaEffect)
			{
				if (m_vFittedFootprint != m_vCoronaFootprint)
					FitLiveCorona();

				return true;
			}

			DestroyCoronaEffect();
		}

		m_CoronaEffect = null;
		if (m_rCoronaEffect == "")
		{
			m_CoronaResource = null;
			m_rLoadedCoronaEffect = "";
			return false;
		}

		if (!m_CoronaResource || !m_CoronaResource.IsValid() || m_rLoadedCoronaEffect != m_rCoronaEffect)
		{
			m_rLoadedCoronaEffect = m_rCoronaEffect;
			m_CoronaResource = Resource.Load(m_rCoronaEffect);
		}

		m_CoronaEffect = SpawnAnchorEffect(m_rCoronaEffect, m_vCoronaLocalOffset);
		m_vAppliedCoronaOffset = m_vCoronaLocalOffset;
		if (!m_CoronaEffect)
		{
			if (!m_bSpawnFailureLogged)
			{
				m_bSpawnFailureLogged = true;
				PrintFormat("RV_VEHICLE_FEEDBACK event=particle_spawn_failed anchor=%1 resource=%2",
					m_Owner.GetID(), m_rCoronaEffect, level: LogLevel.ERROR);
			}

			return false;
		}

		m_bSpawnFailureLogged = false;
		m_rSpawnedCoronaEffect = m_rCoronaEffect;
		vector fittedReadback = FitLiveCorona();
		if (!m_bParticleStartedLogged)
		{
			m_bParticleStartedLogged = true;
			int emitters;
			Particles particles = m_CoronaEffect.GetParticles();
			if (particles)
				emitters = particles.GetNumEmitters();

			PrintFormat("RV_VEHICLE_FEEDBACK event=particle_started role=corona anchor=%1 resource=%2 emitters=%3 localOffset=%4 footprint=%5 shapeReadback=%6 ridesStrength=%7",
				m_Owner.GetID(), m_rCoronaEffect, emitters, m_vAppliedCoronaOffset, m_vFittedFootprint, fittedReadback,
				m_bCoronaRidesStrength, level: LogLevel.DEBUG);
		}

		return true;
	}

	// Remembers what was applied, so a footprint that changes after the spawn is
	// still honoured.
	protected vector FitLiveCorona()
	{
		m_vFittedFootprint = m_vCoronaFootprint;
		if (!m_CoronaEffect || m_CoronaEffect.IsDeleted() || m_vCoronaFootprint == vector.Zero)
			return vector.Zero;

		Particles particles = m_CoronaEffect.GetParticles();
		if (!particles)
			return vector.Zero;

		return FitCoronaFootprint(particles, m_vCoronaFootprint);
	}

	// Parented to this anchor with the parent as velocity source, so the effect
	// stays attached while the vehicle moves. The effect entity's own transform
	// is the one runtime placement lever that works.
	protected ParticleEffectEntity SpawnAnchorEffect(ResourceName effect, vector localOffset)
	{
		ParticleEffectEntitySpawnParams spawnParams = new ParticleEffectEntitySpawnParams();
		spawnParams.TargetWorld = m_Owner.GetWorld();
		spawnParams.Parent = m_Owner;
		spawnParams.TransformMode = ETransformMode.LOCAL;
		Math3D.MatrixIdentity4(spawnParams.Transform);
		spawnParams.Transform[3] = localOffset;
		spawnParams.AutoTransform = true;
		spawnParams.PlayOnSpawn = true;
		spawnParams.PlayOnHeadlessClient = false;
		spawnParams.UseFrameEvent = true;
		spawnParams.DeleteWhenStopped = false;
		spawnParams.UseParentAsVelocitySource = true;
		return ParticleEffectEntity.SpawnParticleEffect(effect, spawnParams);
	}

	protected bool EnsureEngineEffect()
	{
		if (m_EngineEffect && !m_EngineEffect.IsDeleted())
		{
			if (m_rSpawnedEngineEffect == m_rEngineEffect)
				return true;

			DestroyEngineEffect();
		}

		m_EngineEffect = null;
		if (m_rEngineEffect == "")
		{
			m_EngineResource = null;
			m_rLoadedEngineEffect = "";
			return false;
		}

		if (!m_EngineResource || !m_EngineResource.IsValid() || m_rLoadedEngineEffect != m_rEngineEffect)
		{
			m_rLoadedEngineEffect = m_rEngineEffect;
			m_EngineResource = Resource.Load(m_rEngineEffect);
		}

		m_EngineEffect = SpawnAnchorEffect(m_rEngineEffect, vector.Zero);
		if (!m_EngineEffect)
		{
			if (!m_bEngineSpawnFailureLogged)
			{
				m_bEngineSpawnFailureLogged = true;
				PrintFormat("RV_VEHICLE_FEEDBACK event=particle_spawn_failed role=engine anchor=%1 resource=%2",
					m_Owner.GetID(), m_rEngineEffect, level: LogLevel.ERROR);
			}

			return false;
		}

		m_bEngineSpawnFailureLogged = false;
		m_rSpawnedEngineEffect = m_rEngineEffect;
		if (!m_bEngineStartedLogged)
		{
			m_bEngineStartedLogged = true;
			int emitters;
			Particles particles = m_EngineEffect.GetParticles();
			if (particles)
				emitters = particles.GetNumEmitters();

			PrintFormat("RV_VEHICLE_FEEDBACK event=particle_started role=engine anchor=%1 resource=%2 emitters=%3 ridesStrength=%4",
				m_Owner.GetID(), m_rEngineEffect, emitters, m_bCoronaRidesStrength, level: LogLevel.DEBUG);
		}

		return true;
	}

	protected float ResolvePresentationScale()
	{
		float scale = (m_fStrength - RV_FEEDBACK_MINIMUM_STAGE_STRENGTH) / (1.0 - RV_FEEDBACK_MINIMUM_STAGE_STRENGTH);
		return Math.Clamp(scale, 0, 1);
	}

	// A model-space box's dimensions and centre. False for a degenerate box,
	// which leaves the corona at its authored size.
	static bool ResolveCoronaBox(vector boundsMinimum, vector boundsMaximum, out vector dimensions, out vector centre)
	{
		dimensions = boundsMaximum - boundsMinimum;
		if (dimensions[0] <= RV_FEEDBACK_MINIMUM_BOUNDS_EXTENT || dimensions[1] <= RV_FEEDBACK_MINIMUM_BOUNDS_EXTENT
			|| dimensions[2] <= RV_FEEDBACK_MINIMUM_BOUNDS_EXTENT)
		{
			return false;
		}

		centre = (boundsMinimum + boundsMaximum) * 0.5;
		return true;
	}

	// Maps a 0..1 presentation scale onto a 1..stageCount ladder, with the
	// volume scale capping how far up it may reach. Zero means no bed at all,
	// distinct from stage 1, the quietest bed.
	static int ResolveStaticStage(float presentationScale, int stageCount, float volumeScale)
	{
		int stages = Math.Max(stageCount, 1);
		float clampedVolume = Math.Clamp(volumeScale, 0, 1);
		if (clampedVolume <= 0)
			return 0;

		int ceiling = Math.Clamp(Math.Round(clampedVolume * stages), 1, stages);
		return Math.Clamp(Math.Ceil(Math.Clamp(presentationScale, 0, 1) * ceiling), 1, ceiling);
	}

	protected void DestroyCoronaEffect()
	{
		if (!m_CoronaEffect)
			return;

		StopAndDeleteEffect(m_CoronaEffect);
		m_CoronaEffect = null;
		m_rSpawnedCoronaEffect = "";
		m_vFittedFootprint = vector.Zero;
		m_bParticleStartedLogged = false;
	}

	protected void DestroyEngineEffect()
	{
		if (!m_EngineEffect)
			return;

		StopAndDeleteEffect(m_EngineEffect);
		m_EngineEffect = null;
		m_rSpawnedEngineEffect = "";
		m_bEngineStartedLogged = false;
	}

	protected static void StopAndDeleteEffect(notnull ParticleEffectEntity effect)
	{
		if (effect.IsDeleted())
			return;

		effect.Stop();
		effect.Show(false);
		SCR_EntityHelper.DeleteEntityAndChildren(effect);
	}
}
