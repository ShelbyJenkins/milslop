//! Real projectiles and M67 detonations against fresh production boats. This exercises
//! FireGeo, surface penetration, native damage modifiers and CBM health reconciliation.
class CBMC_DamageCheck : CBMC_Check
{
	protected ref array<vector> m_aShotStarts = {};
	protected ref array<vector> m_aShotEnds = {};
	protected ref array<vector> m_aGrenadePoints = {};
	protected IEntity m_Target;
	protected SCR_DamageManagerComponent m_Damage;
	protected HitZone m_Hull;
	protected HitZone m_Engine;
	protected int m_iCase;
	protected int m_iShots;
	protected int m_iDamageEvents;
	protected float m_fCaseStart;
	protected bool m_bInitialized;
	protected bool m_bDetonated;
	protected float m_fNativeDamageBudget;
	protected float m_fEngineHullScale;

	override protected bool ReadCheckArguments()
	{
		string value;
		if (!RequireArgument("cbmcDamageShotStarts", value)) return false;
		ParseVectors(value, m_aShotStarts);
		if (!RequireArgument("cbmcDamageShotEnds", value)) return false;
		ParseVectors(value, m_aShotEnds);
		if (!RequireArgument("cbmcDamageGrenadePoints", value)) return false;
		ParseVectors(value, m_aGrenadePoints);
		if (m_aShotStarts.IsEmpty() || m_aShotStarts.Count() != m_aShotEnds.Count() || m_aGrenadePoints.IsEmpty())
		{
			Fail("invalid_damage_points");
			return false;
		}
		return true;
	}

	override protected void Begin()
	{
		SpawnTarget(0);
	}

	protected void SpawnTarget(float t)
	{
		RemoveTarget();
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Boat.GetWorldTransform(params.Transform);
		params.Transform[3] = m_Boat.CoordToParent("25 0 0");
		m_Target = GetGame().SpawnEntityPrefab(Resource.Load(m_Prefab), m_World, params);
		if (!m_Target)
		{
			Fail("damage_target_spawn");
			return;
		}
		m_fCaseStart = t;
		m_iShots = 0;
		m_iDamageEvents = 0;
		m_fNativeDamageBudget = 0;
		m_bInitialized = false;
		m_bDetonated = false;
	}

	override protected void Update(float t, float timeSlice)
	{
		float elapsed = t - m_fCaseStart;
		if (elapsed < 3) return;
		if (!m_bInitialized)
		{
			m_Damage = SCR_DamageManagerComponent.GetDamageManager(m_Target);
			CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(m_Target.FindComponent(CBM_FloodingComponent));
			if (!m_Damage || !flooding || !flooding.IsReady())
			{
				Fail("damage_target_not_ready");
				return;
			}
			m_Hull = m_Damage.GetDefaultHitZone();
			for (int slot = 0; slot < flooding.GetCompartmentCount(); slot++)
			{
				if (!flooding.IsEngineCompartment(slot)) continue;
				m_Engine = flooding.GetNativeEngineHitZone(slot);
				if (m_Engine && m_Hull) m_fEngineHullScale = m_Hull.GetMaxHealth() * flooding.GetCompartmentCapacity(slot) / m_Engine.GetMaxHealth();
			}
			if (!m_Hull || !m_Engine)
			{
				Fail("damage_target_requires_hull_and_engine");
				return;
			}
			m_Damage.GetOnDamage().Insert(OnDamage);
			m_bInitialized = true;
		}
		if (m_iCase < m_aShotStarts.Count())
		{
			if (m_iShots < 5 && elapsed >= 3 + m_iShots * 0.25)
			{
				FireRound(m_aShotStarts[m_iCase], m_aShotEnds[m_iCase]);
				m_iShots++;
			}
			if (elapsed < 6) return;
			Case("interior_bullets_damage_hull_" + m_iCase, m_iDamageEvents > 0 && m_Hull.GetHealth() < m_Hull.GetMaxHealth(), Describe());
		}
		else
		{
			if (!m_bDetonated)
			{
				Detonate(m_aGrenadePoints[m_iCase - m_aShotStarts.Count()]);
				m_bDetonated = true;
			}
			if (elapsed < 8) return;
			Case("single_m67_survived_" + (m_iCase - m_aShotStarts.Count()), m_iDamageEvents > 0 && !m_Damage.IsDestroyed() && m_Hull.GetHealth() > 0, Describe());
			Case("blast_damage_not_counted_twice_" + (m_iCase - m_aShotStarts.Count()), m_iDamageEvents > 0 && m_Hull.GetMaxHealth() - m_Hull.GetHealth() <= m_fNativeDamageBudget + 0.1, string.Format("hull_loss=%1 native_damage_budget=%2", m_Hull.GetMaxHealth() - m_Hull.GetHealth(), m_fNativeDamageBudget));
		}
		m_iCase++;
		if (m_iCase >= m_aShotStarts.Count() + m_aGrenadePoints.Count()) Finish();
		else SpawnTarget(t);
	}

	protected void FireRound(vector from, vector to)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = m_Target.CoordToParent(from);
		if (m_iShots == 0)
		{
			TraceParam trace = new TraceParam();
			trace.Start = params.Transform[3];
			trace.End = m_Target.CoordToParent(to);
			trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			trace.LayerMask = EPhysicsLayerDefs.Projectile;
			float solid = m_World.TraceMove(trace, null);
			Log(string.Format("event=shot_trace case=%1 fraction=%2 target=%3 from=%4 to=%5", m_iCase, solid, trace.TraceEnt == m_Target, from, to));
		}
		IEntity bullet = GetGame().SpawnEntityPrefab(Resource.Load("{AC26AB660097633D}Prefabs/Weapons/Ammo/Ammo_556x45_Ball_M855.et"), m_World, params);
		ProjectileMoveComponent move;
		if (bullet) move = ProjectileMoveComponent.Cast(bullet.FindComponent(ProjectileMoveComponent));
		if (!move)
		{
			Fail("damage_bullet_spawn");
			return;
		}
		vector direction = m_Target.CoordToParent(to) - params.Transform[3];
		direction.Normalize();
		move.Launch(direction, vector.Zero, 1, bullet, null, null, null, null);
		if (m_iShots == 0) Log(string.Format("event=bullet_launch velocity=%1 origin=%2", move.GetVelocity(), bullet.GetOrigin()));
	}

	protected void Detonate(vector point)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = m_Target.CoordToParent(point);
		IEntity grenade = GetGame().SpawnEntityPrefab(Resource.Load("{E8F00BF730225B00}Prefabs/Weapons/Grenades/Grenade_M67.et"), m_World, params);
		TimerTriggerComponent trigger;
		if (grenade) trigger = TimerTriggerComponent.Cast(grenade.FindComponent(TimerTriggerComponent));
		if (!trigger)
		{
			Fail("damage_grenade_spawn");
			return;
		}
		trigger.SetInstigator(Instigator.CreateInstigator(null));
		trigger.SetLive();
		trigger.OnUserTrigger(grenade);
		Log(string.Format("event=detonation case=%1 local=%2 world=%3 triggered=%4", m_iCase, point, params.Transform[3], trigger.WasTriggered()));
	}

	protected void OnDamage(notnull BaseDamageContext context)
	{
		m_iDamageEvents++;
		string zone;
		if (context.struckHitZone) zone = context.struckHitZone.GetName();
		if (context.struckHitZone == m_Hull) m_fNativeDamageBudget += context.damageValue;
		else if (context.struckHitZone == m_Engine) m_fNativeDamageBudget += context.damageValue * m_fEngineHullScale;
		Log(string.Format("event=weapon_hit case=%1 type=%2 damage=%3 zone=%4 hull=%5 engine=%6", m_iCase, context.damageType, context.damageValue, zone, m_Hull.GetHealth(), m_Engine.GetHealth()));
	}


	protected string Describe()
	{
		return string.Format("case=%1 damage_events=%2 hull=%3/%4 engine=%5/%6 destroyed=%7", m_iCase, m_iDamageEvents, m_Hull.GetHealth(), m_Hull.GetMaxHealth(), m_Engine.GetHealth(), m_Engine.GetMaxHealth(), m_Damage.IsDestroyed());
	}

	protected void RemoveTarget()
	{
		if (m_Damage) m_Damage.GetOnDamage().Remove(OnDamage);
		m_Damage = null;
		m_Hull = null;
		m_Engine = null;
		if (m_Target) SCR_EntityHelper.DeleteEntityAndChildren(m_Target);
		m_Target = null;
	}

	override protected void End()
	{
		RemoveTarget();
		super.End();
	}
}
