// One scripted shot through the vanilla single-mortar effect-module pipeline.
// Color is chosen atomically before execution and cannot change after firing.
[ComponentEditorProps(category: "GameScripted/TastyWax", description: "Fire one vanilla mortar-smoke drop with a chosen RGB color.")]
class TW_MortarSmokeDropComponentClass : SCR_EffectsModuleComponentClass {}

class TW_MortarSmokeDropComponent : SCR_EffectsModuleComponent
{
	static const ResourceName PREFAB = "{C643000000000011}Prefabs/Smoke/TW_MortarSmokeDrop.et";
	protected int m_iColor = 0xFFFFFF;
	protected bool m_bFired;
	protected ref Instigator m_DamageInstigator;

	[Attribute("1", UIWidgets.Slider, "Native blast, fragmentation and direct-impact damage multiplier. Zero spares characters, vehicles and buildings, but trees can still fall and helmets can still be knocked off; one keeps native damage.", "0 1 0.01", category: "Damage")]
	protected float m_fDamageScale;

	// Call on the server (or in single player). Position is the impact target,
	// not the shell's spawn point; the inherited module supplies the 200 m offset.
	static TW_MortarSmokeDropComponent Drop(vector position, int red = 255, int green = 255, int blue = 255, float damageScale = -1)
	{
		if (!GetGame() || !GetGame().GetWorld() || Replication.IsClient())
			return null;
		Resource resource = Resource.Load(PREFAB);
		if (!resource || !resource.IsValid())
			return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = position;
		IEntity owner = GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
		if (!owner)
			return null;
		TW_MortarSmokeDropComponent drop = TW_MortarSmokeDropComponent.Cast(owner.FindComponent(TW_MortarSmokeDropComponent));
		if (!drop || !drop.Fire(red, green, blue, damageScale))
		{
			RplComponent.DeleteRplEntity(owner, false);
			return null;
		}
		return drop;
	}

	// Direct prefab spawns remain idle until this one-shot call. The prefab can
	// also be placed in World Editor and fired later by a scenario script.
	bool Fire(int red = 255, int green = 255, int blue = 255, float damageScale = -1)
	{
		RplComponent replication = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (m_bFired || Replication.IsClient() || (replication && replication.IsProxy()) || !m_EffectConfig)
			return false;
		red = Math.Clamp(red, 0, 255);
		green = Math.Clamp(green, 0, 255);
		blue = Math.Clamp(blue, 0, 255);
		m_iColor = (red << 16) | (green << 8) | blue;
		if (damageScale >= 0)
			m_fDamageScale = Math.Clamp(damageScale, 0, 1);
		m_bFired = true;
		// Explicit initialization also supports calls made immediately after
		// SpawnEntityPrefab, before the engine dispatches EOnInit.
		m_EffectConfig.Init(GetOwner(), this);
		m_EffectConfig.OnModulePreExecute();
		return true;
	}

	bool HasFired() { return m_bFired; }

	override protected void PostEntitySpawned(notnull SCR_EffectsModuleChildComponent spawnedEntity, vector targetPosition)
	{
		CollisionTriggerComponent trigger = CollisionTriggerComponent.Cast(spawnedEntity.GetOwner().FindComponent(CollisionTriggerComponent));
		if (trigger)
		{
			array<BaseProjectileEffect> effects = {};
			trigger.GetProjectileEffects(TW_MortarSmokeImpactEffect, effects);
			foreach (BaseProjectileEffect effect : effects)
				TW_MortarSmokeImpactEffect.Cast(effect).ConfigureColor(m_iColor);
		}
		// Vanilla launches and replicates the projectile after its color has
		// been assigned. No custom flight or impact timer is needed.
		super.PostEntitySpawned(spawnedEntity, targetPosition);
		// Each shell needs its own instigator identity for native blast damage.
		m_DamageInstigator = Instigator.CreateInstigator(GetOwner());
		TW_MortarDamageScale.Register(m_DamageInstigator, m_fDamageScale);
		if (trigger)
			trigger.SetInstigator(m_DamageInstigator);
		ProjectileMoveComponent movement = ProjectileMoveComponent.Cast(spawnedEntity.GetOwner().FindComponent(ProjectileMoveComponent));
		if (movement)
			movement.SetInstigator(m_DamageInstigator);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_DamageInstigator && GetGame())
			GetGame().GetCallqueue().CallLater(TW_MortarDamageScale.Unregister, 5000, false, m_DamageInstigator);
		if (m_EffectConfig)
			m_EffectConfig.CancelModule();
		super.OnDelete(owner);
	}
}

[BaseContainerProps(configRoot: true)]
class TW_MortarSmokeDropModule : SCR_EffectsModule
{
	override void CancelModule()
	{
		// Vanilla has no cancellation work for a one-shot module. Remove its
		// pending half-second launch if a script deletes the source early.
		if (GetGame())
			GetGame().GetCallqueue().Remove(OnModuleExecute);
	}
}

// Added alongside the native ExplosionEffect. The native warhead continues to
// own impact audio, damage, decal and the non-smoke impact particles.
class TW_MortarSmokeImpactEffect : BaseProjectileEffect
{
	protected IEntity m_Owner;
	protected IEntity m_Cloud;
	protected int m_iColor = 0xFFFFFF;
	protected bool m_bImpacted;

	void ConfigureColor(int color)
	{
		if (!m_bImpacted)
			m_iColor = color;
	}

	override void OnInit(IEntity owner)
	{
		m_Owner = owner;
	}

	override void OnEffect(IEntity pHitEntity, inout vector outMat[3], IEntity damageSource, notnull Instigator instigator, string colliderName, float speed)
	{
		if (m_bImpacted)
			return;
		m_bImpacted = true;
		RplComponent replication = RplComponent.Cast(m_Owner.FindComponent(RplComponent));
		if (Replication.IsClient() || (replication && replication.IsProxy()))
		{
			SetHasFinished(true);
			return;
		}
		// Projectile effects receive hit position, incoming direction and
		// surface normal in outMat. The owner can still be above the hit point.
		m_Cloud = TW_MortarSmokeCloudComponent.Spawn(outMat[0], m_iColor);
		SetHasFinished(!m_Cloud);
	}

	override bool ShouldTick() { return m_bImpacted; }

	override void OnFrame(IEntity owner, float timeSlice)
	{
		SetHasFinished(!m_Cloud || m_Cloud.IsDeleted());
	}
}
