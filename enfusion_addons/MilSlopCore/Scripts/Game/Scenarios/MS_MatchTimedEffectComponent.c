[ComponentEditorProps(category: "GameScripted/Mil Slop/Scenario", description: "Plays its particle effects from a time after the live match start and stops emitting at an end time.")]
class MS_MatchTimedEffectComponentClass : ScriptComponentClass
{
}

// The authority publishes the schedule when the match goes live. Every peer
// polls it, so a player who joins later finds the effect as it already is.
class MS_MatchTimedEffectComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.EditBox, "Seconds after the live match start when the effect starts to build.", "0 7200 1")]
	protected int m_iStartSeconds;
	[Attribute("0", UIWidgets.EditBox, "Seconds after the live match start when emission stops and the effect thins out. Zero keeps it until the match ends.", "0 7200 1")]
	protected int m_iEndSeconds;

	[RplProp()] protected float m_fStartsAt = -1;
	[RplProp()] protected float m_fEndsAt = -1;
	protected bool m_bPlayed;
	protected ref array<ParticleEffectEntity> m_aEffects = {};
	protected static ref array<MS_MatchTimedEffectComponent> s_Effects = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode(owner))
			return;
		if (Replication.IsServer())
			s_Effects.Insert(this);
		if (System.IsConsoleApp())
			return;
		GetGame().GetCallqueue().CallLater(Update);
		GetGame().GetCallqueue().CallLater(Update, 500, true);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Update);
		s_Effects.RemoveItem(this);
		super.OnDelete(owner);
	}

	static void StartAll()
	{
		float now = MS_DeploymentStateComponent.GetSynchronizedTimeSeconds();
		foreach (MS_MatchTimedEffectComponent effect : s_Effects)
		{
			if (effect)
				effect.Begin(now);
		}
	}

	protected void Begin(float liveAt)
	{
		if (m_fStartsAt >= 0)
			return;
		m_fStartsAt = liveAt + m_iStartSeconds;
		if (m_iEndSeconds > m_iStartSeconds)
			m_fEndsAt = liveAt + m_iEndSeconds;
		else if (m_iEndSeconds > 0)
			PrintFormat("MS_TIMED_EFFECT event=end_ignored entity=%1 start=%2 end=%3 reason=end must come after start", GetOwner(), m_iStartSeconds, m_iEndSeconds, level: LogLevel.ERROR);
		Replication.BumpMe();
	}

	protected void Update()
	{
		if (m_aEffects.IsEmpty())
			CollectEffects(GetOwner());
		float now = MS_DeploymentStateComponent.GetSynchronizedTimeSeconds();
		bool started = m_fStartsAt >= 0 && now >= m_fStartsAt;
		bool ended = m_fEndsAt >= 0 && now >= m_fEndsAt;
		foreach (ParticleEffectEntity effect : m_aEffects)
		{
			if (!effect)
				continue;
			if (started && !m_bPlayed)
			{
				effect.Stop();
				effect.Play();
				float late = Math.Min(now - m_fStartsAt, 60);
				Particles particles = effect.GetParticles();
				if (!particles)
					continue;
				if (ended)
				{
					// One native simulation emits, then drains, for a join after the end time.
					float warm = Math.Min(m_fEndsAt - m_fStartsAt, 60);
					for (int emitter = 0; emitter < particles.GetNumEmitters(); emitter++)
					{
						particles.SetParam(emitter, EmitterParam.REPEAT, false);
						particles.SetParam(emitter, EmitterParam.EMITTING_TIME, warm);
					}
					late = warm + Math.Min(now - m_fEndsAt, 60);
				}
				if (late > 1)
					particles.SimulateMultiStep(late, 5);
			}
			else if (ended && m_bPlayed && effect.GetState() == EParticleEffectState.PLAYING)
				effect.StopEmission();
			// The entities start playing on their own when they are created.
			else if (!m_bPlayed && effect.GetState() != EParticleEffectState.STOPPED)
				effect.Stop();
		}
		if (started && !m_aEffects.IsEmpty())
			m_bPlayed = true;
	}

	protected void CollectEffects(IEntity entity)
	{
		ParticleEffectEntity effect = ParticleEffectEntity.Cast(entity);
		if (effect)
			m_aEffects.Insert(effect);
		IEntity child = entity.GetChildren();
		while (child)
		{
			CollectEffects(child);
			child = child.GetSibling();
		}
	}
}
