void CBM_ExplosionMethod(vector position, CBM_Blast blast, Instigator instigator);
typedef func CBM_ExplosionMethod;
typedef ScriptInvokerBase<CBM_ExplosionMethod> CBM_ExplosionInvoker;

class CBM_Blast
{
	//! Explosive damage at the charge, before any hit zone's multiplier.
	float m_fDamage;
	//! Distance from the charge at which the damage reaches zero.
	float m_fReach;
	//! The same two for the Incendiary damage, which feeds a hull's fire.
	float m_fIncendiary;
	float m_fIncendiaryReach;
}

//! Reports every explosion near an entity. The engine tells script about a blast for a few
//! ammunition types only, but every blast is an entity whose trigger has gone off, and that
//! entity stays in the world for at least two frames. So this looks for them every frame.
class CBM_ExplosionWatch
{
	//! How far beyond the entity's bounds to look. The widest base-game blast reaches 36 m.
	protected static const float MARGIN = 36;
	protected static ref map<ResourceName, ref CBM_Blast> s_mBlasts = new map<ResourceName, ref CBM_Blast>();

	protected ref CBM_ExplosionInvoker m_OnExplosion = new CBM_ExplosionInvoker();
	//! Entities whose trigger had gone off at an earlier look. Some never leave the world.
	protected ref array<IEntity> m_aSeen = {};
	protected ref array<IEntity> m_aFound = {};
	protected vector m_aLastLook[4];
	protected bool m_bLooked;

	//! Invoked with an explosion's world position, its damage and who set it off. The blast is shared: do not change it.
	CBM_ExplosionInvoker GetOnExplosion()
	{
		return m_OnExplosion;
	}

	//! Call every frame.
	void Look(notnull IEntity owner)
	{
		for (int i = m_aSeen.Count() - 1; i >= 0; i--)
		{
			if (!m_aSeen[i])
				m_aSeen.Remove(i);
		}

		vector mins, maxs, transform[4];
		owner.GetBounds(mins, maxs);
		owner.GetWorldTransform(transform);
		vector margin = Vector(MARGIN, MARGIN, MARGIN);
		mins = mins - margin;
		maxs = maxs + margin;

		m_aFound.Clear();
		// Blast entities are spawned as root entities, so the child proxies of everything nearby are skipped.
		owner.GetWorld().QueryEntitiesByOBB(mins, maxs, transform, AddTriggered, null, EQueryEntitiesFlags.DYNAMIC | EQueryEntitiesFlags.NO_PROXIES);
		foreach (IEntity found : m_aFound)
		{
			m_aSeen.Insert(found);
			// One outside the previous look may have gone off long ago: the owner moved up to it.
			vector place = found.GetOrigin().InvMultiply4(m_aLastLook);
			if (m_bLooked && place[0] >= mins[0] && place[1] >= mins[1] && place[2] >= mins[2] && place[0] <= maxs[0] && place[1] <= maxs[1] && place[2] <= maxs[2])
				Report(found);
		}

		Math3D.MatrixCopy(transform, m_aLastLook);
		m_bLooked = true;
	}

	protected bool AddTriggered(IEntity entity)
	{
		BaseTriggerComponent trigger = BaseTriggerComponent.Cast(entity.FindComponent(BaseTriggerComponent));
		if (trigger && trigger.WasTriggered() && !m_aSeen.Contains(entity))
			m_aFound.Insert(entity);

		return true;
	}

	protected void Report(notnull IEntity triggered)
	{
		EntityPrefabData prefab = triggered.GetPrefabData();
		if (!prefab)
			return;

		CBM_Blast blast;
		if (!s_mBlasts.Find(prefab.GetPrefabName(), blast))
		{
			blast = new CBM_Blast();
			ReadBlast(prefab.GetPrefab(), blast);
			s_mBlasts.Insert(prefab.GetPrefabName(), blast);
		}

		// A projectile, a fire or a smoke grenade that has gone off holds no blast of its own.
		if (blast.m_fDamage <= 0)
			return;

		Instigator instigator;
		BaseTriggerComponent trigger = BaseTriggerComponent.Cast(triggered.FindComponent(BaseTriggerComponent));
		if (trigger)
			instigator = trigger.GetInstigator();
		m_OnExplosion.Invoke(triggered.GetOrigin(), blast, instigator);
	}

	//! Keeps the strongest Explosive and the strongest Incendiary effect of the prefab's explosion
	//! containers by the engine's law for a charge of W kg of TNT: DamageValue x W^ExplosionDamagePower
	//! at the charge, zero at DamageDistance x W^(1/3).
	protected static void ReadBlast(notnull BaseContainer prefab, notnull CBM_Blast blast)
	{
		BaseContainerList components = prefab.GetObjectArray("components");
		if (!components)
			return;

		for (int c = 0; c < components.Count(); c++)
		{
			BaseContainerList triggerEffects = components.Get(c).GetObjectArray("PROJECTILE_EFFECTS");
			if (!triggerEffects)
				continue;

			for (int t = 0; t < triggerEffects.Count(); t++)
			{
				BaseContainer container = triggerEffects.Get(t);
				BaseContainerList effects = container.GetObjectArray("ExplosionEffects");
				if (!effects)
					continue;

				float weight, equivalent;
				container.Get("ChargeWeight", weight);
				container.Get("TntEquivalent", equivalent);
				float charge = weight * equivalent * 0.001;
				for (int e = 0; e < effects.Count(); e++)
				{
					BaseContainer effect = effects.Get(e);
					EDamageType type;
					float value, power, distance;
					effect.Get("DamageType", type);
					effect.Get("DamageValue", value);
					effect.Get("ExplosionDamagePower", power);
					effect.Get("DamageDistance", distance);
					value *= Math.Pow(charge, power);
					distance *= Math.Pow(charge, 1.0 / 3.0);
					if (type == EDamageType.EXPLOSIVE && value > blast.m_fDamage)
					{
						blast.m_fDamage = value;
						blast.m_fReach = distance;
					}
					else if (type == EDamageType.INCENDIARY && value > blast.m_fIncendiary)
					{
						blast.m_fIncendiary = value;
						blast.m_fIncendiaryReach = distance;
					}
				}
			}
		}
	}
}
