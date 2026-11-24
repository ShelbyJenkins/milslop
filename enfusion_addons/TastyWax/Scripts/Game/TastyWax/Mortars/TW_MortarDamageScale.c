// Keep the per-shot instigator alive until the native blast finishes, including
// damage delivered after the effect-module entity has been deleted.
class TW_MortarDamageScale
{
	protected static ref map<ref Instigator, float> s_Scales = new map<ref Instigator, float>();
	protected static BaseWorld s_World;

	static void Register(Instigator instigator, float scale)
	{
		if (s_World != GetGame().GetWorld())
		{
			s_Scales.Clear();
			s_World = GetGame().GetWorld();
		}
		s_Scales.Set(instigator, Math.Clamp(scale, 0, 1));
	}

	static void Unregister(Instigator instigator)
	{
		s_Scales.Remove(instigator);
	}

	static void Apply(notnull BaseDamageContext damageContext)
	{
		float scale;
		if (!damageContext.instigator || !s_Scales.Find(damageContext.instigator, scale))
			return;
		damageContext.damageValue *= scale;
	}
}

// Called after damage forwarding/pass rules, so a forwarded fitting hit scales
// at its final manager rather than once for each manager along the route.
modded class SCR_DamageManagerComponent
{
	override bool ShouldCountAsHit(notnull BaseDamageContext damageContext)
	{
		if (!super.ShouldCountAsHit(damageContext))
			return false;
		TW_MortarDamageScale.Apply(damageContext);
		return true;
	}
}
