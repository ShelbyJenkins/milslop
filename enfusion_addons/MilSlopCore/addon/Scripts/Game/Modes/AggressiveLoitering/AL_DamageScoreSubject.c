// A helper object gives every tracked victim its own bound damage callback.
// That avoids trying to recover the callback's damage-manager owner from the
// damage context. Health-change notifications are deferred because they fire
// before the manager's applied-damage callback.
class AL_DamageScoreSubject
{
	protected static const float AL_HEALTH_EPSILON = 0.0001;

	protected AL_TeamScoreComponent m_ScoreOwner;
	protected IEntity m_Actor;
	protected SCR_CharacterDamageManagerComponent m_DamageManager;
	protected HitZone m_HealthHitZone;
	protected SCR_HitZone m_ScriptHealthHitZone;
	protected float m_fObservedHealth;
	protected float m_fObservedMaxHealth;
	protected float m_fLastHealthEventValue;
	protected float m_fPendingDamageHealthBefore;
	protected float m_fPendingDamageHealthAfter;
	protected bool m_bPendingHealthChange;
	protected bool m_bFinalHitResolved;

	void AL_DamageScoreSubject(
		AL_TeamScoreComponent scoreOwner,
		IEntity actor,
		SCR_CharacterDamageManagerComponent damageManager,
		HitZone healthHitZone)
	{
		m_ScoreOwner = scoreOwner;
		m_Actor = actor;
		m_DamageManager = damageManager;
		m_HealthHitZone = healthHitZone;
		m_ScriptHealthHitZone = SCR_HitZone.Cast(healthHitZone);

		m_DamageManager.GetOnDamage().Insert(OnDamage);
		if (m_ScriptHealthHitZone)
			m_ScriptHealthHitZone.GetOnHealthChanged().Insert(OnHealthChanged);

		Rebaseline(true);
	}

	void Stop()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(DeferredRebaseline);

		if (m_DamageManager)
			m_DamageManager.GetOnDamage().Remove(OnDamage);
		if (m_ScriptHealthHitZone)
			m_ScriptHealthHitZone.GetOnHealthChanged().Remove(OnHealthChanged);

		m_ScoreOwner = null;
		m_Actor = null;
		m_DamageManager = null;
		m_HealthHitZone = null;
		m_ScriptHealthHitZone = null;
	}

	IEntity GetActor()
	{
		return m_Actor;
	}

	float GetObservedHealth()
	{
		return m_fObservedHealth;
	}

	float GetObservedMaxHealth()
	{
		return m_fObservedMaxHealth;
	}

	// The default hit zone reports its applied health change immediately before
	// the damage manager publishes the matching context.  Prefer that exact
	// transition over the periodic baseline so a just-completed heal or
	// unattributed DOT tick cannot be folded into the next ordinary hit.
	float ConsumeDamageHealthBefore(float healthAfter)
	{
		float healthBefore = m_fObservedHealth;
		if (m_bPendingHealthChange
			&& Math.AbsFloat(m_fPendingDamageHealthAfter - healthAfter)
				<= AL_HEALTH_EPSILON)
		{
			healthBefore = m_fPendingDamageHealthBefore;
		}

		m_bPendingHealthChange = false;
		return healthBefore;
	}

	float ReadHealth()
	{
		if (!m_HealthHitZone)
			return 0;

		return m_HealthHitZone.GetHealth();
	}

	float ReadMaxHealth()
	{
		if (!m_HealthHitZone)
			return 0;

		return m_HealthHitZone.GetMaxHealth();
	}

	bool IsFinalHitResolved()
	{
		return m_bFinalHitResolved;
	}

	void CommitObservedHealth(float health, float maximumHealth)
	{
		// A zero-to-positive transition is a new playable life even if a future
		// respawn implementation happens to reuse the same entity.
		if (health > AL_HEALTH_EPSILON && m_fObservedHealth <= AL_HEALTH_EPSILON)
			m_bFinalHitResolved = false;

		m_fObservedHealth = health;
		m_fObservedMaxHealth = maximumHealth;
		m_fLastHealthEventValue = health;
		m_bPendingHealthChange = false;
		if (health <= AL_HEALTH_EPSILON)
			m_bFinalHitResolved = true;
	}

	void Rebaseline(bool resetLifeState = false)
	{
		if (!m_HealthHitZone)
			return;

		float previousHealth = m_fObservedHealth;
		m_fObservedHealth = m_HealthHitZone.GetHealth();
		m_fObservedMaxHealth = m_HealthHitZone.GetMaxHealth();
		m_fLastHealthEventValue = m_fObservedHealth;
		m_bPendingHealthChange = false;
		if (resetLifeState)
			m_bFinalHitResolved = m_fObservedHealth <= AL_HEALTH_EPSILON;
		else if (m_fObservedHealth > AL_HEALTH_EPSILON
			&& previousHealth <= AL_HEALTH_EPSILON)
		{
			m_bFinalHitResolved = false;
		}
		else if (m_fObservedHealth <= AL_HEALTH_EPSILON)
			m_bFinalHitResolved = true;
	}

	protected void OnDamage(notnull BaseDamageContext damageContext)
	{
		if (m_ScoreOwner)
			m_ScoreOwner.OnTrackedDamage(this, damageContext);
	}

	protected void OnHealthChanged()
	{
		if (!m_ScoreOwner || !GetGame())
			return;

		float currentHealth = ReadHealth();
		m_fPendingDamageHealthBefore = m_fLastHealthEventValue;
		m_fPendingDamageHealthAfter = currentHealth;
		m_fLastHealthEventValue = currentHealth;
		m_bPendingHealthChange = true;

		// OnDamage follows this notification synchronously for ordinary hits. A
		// one-millisecond defer lets that scoring callback consume the old value;
		// DOT, healing, and SetHealth changes are then safely rebaselined here.
		GetGame().GetCallqueue().Remove(DeferredRebaseline);
		GetGame().GetCallqueue().CallLater(DeferredRebaseline, 1, false);
	}

	protected void DeferredRebaseline()
	{
		if (m_ScoreOwner)
			m_ScoreOwner.OnTrackedHealthChanged(this);
	}
}
