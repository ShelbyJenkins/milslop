// Replaces the T-Rex character's damage manager (same component ID) so it takes a share of explosive damage
// and splashes blood when a hit costs it a large share of its health.
// A blast spreads over a body this size, while the jet and spall of an anti-tank warhead,
// made to pierce armour, strike every hit shape along their path.
[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "Dinosaurs T-Rex damage: takes a share of explosive damage and splashes blood on big hits.")]
class MS_TRexDamageManagerComponentClass : SCR_CharacterDamageManagerComponentClass {}

class MS_TRexDamageManagerComponent : SCR_CharacterDamageManagerComponent
{
	protected static const ResourceName WARHEAD_JET = "{165D6196250A1320}Prefabs/Weapons/Core/Ammo_Penetrator_Base.et";
	protected static const ResourceName WARHEAD_SPALL = "{16F3F5C6467D43DE}Prefabs/Weapons/Core/Ammo_Spall_Base.et";

	[Attribute("0.8", UIWidgets.EditBox, "Share of blast damage it takes.", "0 1", category: "T-Rex")]
	protected float m_fExplosionDamageScale;

	[Attribute("0.012", UIWidgets.EditBox, "Share of the damage it takes from the jet and spall of anti-tank warheads.", "0 1", category: "T-Rex")]
	protected float m_fWarheadDamageScale;

	[Attribute("0.1", UIWidgets.EditBox, "Share of its health a hit must cost for its blood to splash where the hit lands. All damage in one frame, such as a rocket's impact, blast and spall, counts as one hit.", "0 1", category: "T-Rex")]
	protected float m_fBloodSplashShare;

	protected bool m_bHitPending;
	protected float m_fHealthBeforeHit;
	protected vector m_vHitPosition;

	override bool HijackDamageHandling(notnull BaseDamageContext damageContext)
	{
		damageContext.damageValue *= DamageScale(damageContext);
		if (!m_bHitPending)
		{
			m_bHitPending = true;
			m_fHealthBeforeHit = GetDefaultHitZone().GetHealth();
			m_vHitPosition = damageContext.hitPosition;
			GetGame().GetCallqueue().CallLater(EndHit);
		}
		return super.HijackDamageHandling(damageContext);
	}

	protected void EndHit()
	{
		m_bHitPending = false;
		HitZone health = GetDefaultHitZone();
		if (m_fHealthBeforeHit - health.GetHealth() >= m_fBloodSplashShare * health.GetMaxHealth())
			MS_TRexComponent.Cast(GetOwner().FindComponent(MS_TRexComponent)).SplashBlood(m_vHitPosition);
	}

	protected float DamageScale(BaseDamageContext damageContext)
	{
		if (damageContext.damageType == EDamageType.EXPLOSIVE)
			return m_fExplosionDamageScale;

		if (!damageContext.damageSource || !damageContext.damageSource.GetPrefabData())
			return 1;

		BaseContainer prefab = damageContext.damageSource.GetPrefabData().GetPrefab();
		if (prefab && (SCR_BaseContainerTools.IsKindOf(prefab, WARHEAD_JET) || SCR_BaseContainerTools.IsKindOf(prefab, WARHEAD_SPALL)))
			return m_fWarheadDamageScale;

		return 1;
	}
}
