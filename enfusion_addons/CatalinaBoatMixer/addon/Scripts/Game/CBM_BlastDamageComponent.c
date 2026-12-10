[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Explosions damage the hull where they meet it. Add to a boat longer than a warhead's reach: the engine measures a blast to a hit zone's centre, so such a hull takes nothing from one. Its Hull must be a CBM_HullHitZone, which drops the engine's own amounts.")]
class CBM_BlastDamageComponentClass : ScriptComponentClass {}

//! Turns each explosion near the boat into Explosive and Incendiary damage on its default hit
//! zone, at the nearest point of the hull. The hit zone's multipliers scale them. The first takes
//! health, which flooding charges to the compartment at that point as for any other hit; the
//! second feeds the hull's fire.
class CBM_BlastDamageComponent : ScriptComponent
{
	//! How far behind the blast each line to the hull starts: the blast may lie on the plating.
	protected static const float BEHIND = 0.5;

	protected ref CBM_ExplosionWatch m_Watch;
	protected SCR_DamageManagerComponent m_DamageManager;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient())
			return;

		m_DamageManager = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		if (!m_DamageManager)
		{
			Print("CBM_BlastDamageComponent: no damage manager on " + owner.GetPrefabData().GetPrefabName(), LogLevel.ERROR);
			return;
		}

		m_Watch = new CBM_ExplosionWatch();
		m_Watch.GetOnExplosion().Insert(OnExplosion);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_DamageManager.IsDestroyed())
			m_Watch.Look(owner);
	}

	//! The boat and the parts fitted to it, not what stands or is parked on it.
	protected bool IsOwnPart(notnull IEntity entity)
	{
		return entity.GetRootParent() == GetOwner();
	}

	protected void OnExplosion(vector position, CBM_Blast blast, Instigator instigator)
	{
		IEntity owner = GetOwner();
		vector transform[4];
		owner.GetWorldTransform(transform);
		TraceParam trace = new TraceParam();
		trace.Flags = TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerPresets.Projectile;

		// The nearest hull surface within reach along the boat's six axes.
		float reach = Math.Max(blast.m_fReach, blast.m_fIncendiaryReach);
		vector hit[3];
		float nearest = reach;
		for (int axis = 0; axis < 3; axis++)
		{
			for (float side = -1; side <= 1; side += 2)
			{
				vector direction = transform[axis];
				direction = direction * side;
				trace.Start = position - direction * BEHIND;
				trace.End = position + direction * reach;
				float travelled = owner.GetWorld().TraceMove(trace, IsOwnPart) * (reach + BEHIND);
				float distance = Math.AbsFloat(travelled - BEHIND);
				if (distance >= nearest)
					continue;

				nearest = distance;
				hit[0] = trace.Start + direction * travelled;
				hit[1] = direction;
				hit[2] = trace.TraceNorm;
			}
		}

		if (nearest >= reach)
			return;

		if (!instigator)
			instigator = Instigator.CreateInstigator(null);
		// The engine's falloffs for a blast and for its incendiary part.
		Apply(EDamageType.EXPLOSIVE, blast.m_fDamage * Falloff(nearest, blast.m_fReach, 0.1, 0.4), hit, instigator);
		Apply(EDamageType.INCENDIARY, blast.m_fIncendiary * Falloff(nearest, blast.m_fIncendiaryReach, 0.125, 0.3), hit, instigator);
	}

	//! The share left at a distance: all of it up to the given part of the reach, the given share at
	//! four tenths of the reach and none at the reach, along straight lines between.
	protected float Falloff(float distance, float reach, float whole, float atFourTenths)
	{
		if (distance >= reach)
			return 0;

		float fraction = distance / reach;
		if (fraction > 0.4)
			return Math.Map(fraction, 0.4, 1, atFourTenths, 0);

		if (fraction > whole)
			return Math.Map(fraction, whole, 0.4, 1, atFourTenths);

		return 1;
	}

	protected void Apply(EDamageType type, float damage, vector hit[3], Instigator instigator)
	{
		if (damage > 0)
			m_DamageManager.HandleDamage(new SCR_DamageContext(type, damage, hit, GetOwner(), m_DamageManager.GetDefaultHitZone(), instigator, null, -1, -1));
	}
}
