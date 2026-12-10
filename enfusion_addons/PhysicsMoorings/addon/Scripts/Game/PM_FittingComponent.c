[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Routes default and unnamed hits to a separate fitting health zone, allowing reset after destruction.")]
class PM_FittingDamageManagerComponentClass : SCR_DamageManagerComponentClass
{
}

//! The engine cannot heal a destroyed default zone, so resettable health uses another zone.
//! Blast targeting requires a positive default-zone explosive multiplier before redirection.
class PM_FittingDamageManagerComponent : SCR_DamageManagerComponent
{
	[Attribute("Fitting", UIWidgets.EditBox, "Non-default health zone receiving default and unnamed hits.", category: "Fitting")]
	protected string m_sFittingHitZone;

	protected HitZone m_FittingHitZone;

	//! Null when no hit zone of that name exists.
	HitZone GetFittingHitZone()
	{
		if (!m_FittingHitZone)
			m_FittingHitZone = GetHitZoneByName(m_sFittingHitZone);
		return m_FittingHitZone;
	}

	override bool HijackDamageHandling(notnull BaseDamageContext damageContext)
	{
		HitZone fitting = GetFittingHitZone();
		if (fitting && (!damageContext.struckHitZone || damageContext.struckHitZone == GetDefaultHitZone()))
			damageContext.struckHitZone = fitting;
		return super.HijackDamageHandling(damageContext);
	}
}

[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Server-owned fitting health and wrench dismantle, repair and reset. A damage manager supplies health; derived fitting types release and restore their restraints.")]
class PM_FittingComponentClass : ScriptComponentClass
{
}

//! The damage manager replicates health; this component replicates reset state and eligibility.
//! A destroyed fitting requires reset rather than repair, with seating supplied by StartReset.
class PM_FittingComponent : ScriptComponent
{
	[Attribute("2", UIWidgets.EditBox, "Snap distance, in metres: how far out of place a destroyed fitting can be and still be reset. Each fitting type says what the distance is measured from.", params: "0 inf", category: "Reset")]
	protected float m_fSnapDistance;

	[Attribute("2.5", UIWidgets.EditBox, "Seconds the reset pull takes to bring the bodies back into place before the fitting reattaches.", params: "0.1 inf", category: "Reset")]
	protected float m_fPullTime;

	[RplProp()]
	protected bool m_bResetting;

	//! Kept current by the server while the fitting is destroyed.
	[RplProp()]
	protected bool m_bWithinSnapDistance;

	//! Kept current by the server while the fitting is destroyed: the line's far fitting is down too.
	[RplProp()]
	protected bool m_bOtherEndDown;

	protected DamageManagerComponent m_Damage;
	protected bool m_bDamageLookedUp;

	float GetSnapDistance()
	{
		return m_fSnapDistance;
	}

	float GetPullTime()
	{
		return m_fPullTime;
	}

	//! Looked up once: a mooring reads its points' health every physics step.
	DamageManagerComponent GetDamage()
	{
		if (!m_bDamageLookedUp)
		{
			m_Damage = DamageManagerComponent.Cast(GetOwner().FindComponent(DamageManagerComponent));
			m_bDamageLookedUp = true;
		}
		return m_Damage;
	}

	//! The hit zone that holds the fitting's health: the fitting hit zone of a fitting damage
	//! manager, otherwise the default hit zone. Null without a damage manager.
	HitZone GetHealthZone()
	{
		DamageManagerComponent damage = GetDamage();
		if (!damage)
			return null;

		PM_FittingDamageManagerComponent fittingDamage = PM_FittingDamageManagerComponent.Cast(damage);
		if (fittingDamage && fittingDamage.GetFittingHitZone())
			return fittingDamage.GetFittingHitZone();
		return damage.GetDefaultHitZone();
	}

	bool HasHealth()
	{
		return GetHealthZone() != null;
	}

	//! Health from zero to one; 1 without a damage manager.
	float GetHealth01()
	{
		HitZone zone = GetHealthZone();
		if (!zone)
			return 1;
		return Math.Clamp(zone.GetHealthScaled(), 0, 1);
	}

	bool IsDestroyed()
	{
		HitZone zone = GetHealthZone();
		return zone && zone.GetDamageState() == EDamageState.DESTROYED;
	}

	//! Only a fitting whose health lives outside the default hit zone can be healed once destroyed.
	bool IsResettable()
	{
		HitZone zone = GetHealthZone();
		return zone && zone != GetDamage().GetDefaultHitZone();
	}

	bool IsResetting()
	{
		return m_bResetting;
	}

	bool IsOtherEndDown()
	{
		return m_bOtherEndDown;
	}

	bool CanDismantle()
	{
		return HasHealth() && !IsDestroyed() && !m_bResetting;
	}

	bool CanRepair()
	{
		return HasHealth() && !IsDestroyed() && !m_bResetting && GetHealth01() < 1;
	}

	bool CanReset()
	{
		return IsResettable() && IsDestroyed() && !m_bResetting && m_bWithinSnapDistance;
	}

	//! Server: destroys the fitting through its normal damage-state rules.
	void Dismantle()
	{
		if (!Replication.IsClient() && CanDismantle())
			SetHealth01(0);
	}

	//! Server: restores health to the next multiple of step; one restores full health.
	void Repair(float step)
	{
		if (Replication.IsClient() || !CanRepair() || step <= 0)
			return;

		// A health just short of a step boundary counts as on it, so float error never costs a loop.
		float steps = Math.Floor(GetHealth01() / step + 0.001) + 1;
		SetHealth01(Math.Min(1, steps * step));
	}

	void ResetDestroyed()
	{
		if (Replication.IsClient() || !CanReset() || m_bOtherEndDown)
			return;

		m_bResetting = true;
		Replication.BumpMe();
		StartReset();
	}

	//! Server: mechanical failure uses the same destruction rule as weapon damage.
	void BreakUnderLoad()
	{
		if (!Replication.IsClient() && HasHealth() && !IsDestroyed())
			SetHealth01(0);
	}

	//! Server: heals a destroyed fitting once it is seated.
	void RestoreHealth()
	{
		if (!Replication.IsClient() && IsDestroyed())
			SetHealth01(1);
	}

	//! Server: ends a reset; failed seating leaves the fitting destroyed.
	void FinishReset(bool seated)
	{
		if (Replication.IsClient() || !m_bResetting)
			return;

		m_bResetting = false;
		Replication.BumpMe();
		if (seated)
			RestoreHealth();
	}

	//! Server: the fitting type measures its own seating distance.
	void SetWithinSnapDistance(bool within)
	{
		if (Replication.IsClient() || within == m_bWithinSnapDistance)
			return;

		m_bWithinSnapDistance = within;
		Replication.BumpMe();
	}

	void SetOtherEndDown(bool down)
	{
		if (Replication.IsClient() || down == m_bOtherEndDown)
			return;

		m_bOtherEndDown = down;
		Replication.BumpMe();
	}

	//! Server: derived pulls must call FinishReset on success or failure.
	protected void StartReset()
	{
		FinishReset(true);
	}

	protected void SetHealth01(float health)
	{
		HitZone zone = GetHealthZone();
		if (zone)
			zone.SetHealthScaled(health);
	}
}
