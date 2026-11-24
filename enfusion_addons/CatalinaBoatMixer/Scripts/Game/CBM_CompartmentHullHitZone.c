//! The native flammable hull with armour against explosions alone.
class CBM_HullHitZone : SCR_FlammableHitZone
{
	[Attribute("0", UIWidgets.EditBox, "Taken off each Explosive hit after the Explosive multiplier. Damage Reduction comes off every damage type; this one off explosions only.", params: "0 100000 0.1", category: "Explosions")]
	protected float m_fExplosiveReduction;

	[Attribute("0", UIWidgets.EditBox, "An Explosive hit left below this after the Explosive Reduction does nothing.", params: "0 100000 0.1", category: "Explosions")]
	protected float m_fExplosiveThreshold;

	override float ComputeEffectiveDamage(notnull BaseDamageContext damageContext, bool isDOT)
	{
		// CBM_BlastDamageComponent places every explosion on the hull itself. The engine's own amounts,
		// measured to the hull's centre, would count the explosions nearest that centre twice.
		if (SCR_ExplosionDamageEffect.Cast(damageContext.damageEffect) && GetOwner().FindComponent(CBM_BlastDamageComponent)) return 0;
		float damage = super.ComputeEffectiveDamage(damageContext, isDOT);
		if (damageContext.damageType != EDamageType.EXPLOSIVE) return damage;
		damage -= m_fExplosiveReduction;
		if (damage < m_fExplosiveThreshold) return 0;
		return damage;
	}

	//! Drops the engine's own incendiary amount of an explosion for the same reason. Incendiary
	//! bullets carry another effect and pass.
	override void HandleIncendiaryDamage(notnull BaseDamageContext damageContext)
	{
		if (SCR_IncendiaryDamageEffect.Cast(damageContext.damageEffect) && GetOwner().FindComponent(CBM_BlastDamageComponent)) return;
		super.HandleIncendiaryDamage(damageContext);
	}
}

//! Native hull damage that CBM charges to compartments in full: a hit outside every box damages
//! the nearest one. Armor, damage-type multipliers, fire effects and destruction remain native.
class CBM_CompartmentHullHitZone : CBM_HullHitZone {}
