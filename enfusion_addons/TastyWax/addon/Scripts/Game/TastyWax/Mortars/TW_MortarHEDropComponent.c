[ComponentEditorProps(category: "GameScripted/TastyWax/Mortars", description: "One native M821 HE shell with a matching RGB flame and light flash at collision.")]
class TW_MortarHEDropComponentClass : SCR_EffectsModuleComponentClass {}

class TW_MortarHEDropComponent : SCR_EffectsModuleComponent
{
	static const ResourceName PREFAB = "{E53EFF1F15434EEF}Prefabs/Mortars/TW_MortarHEDrop.et";
	protected int m_iColor;
	protected bool m_bFired;
	protected ref Instigator m_DamageInstigator;

	[Attribute("1", UIWidgets.Slider, "Native blast, fragmentation and direct-impact damage multiplier. Zero spares characters, vehicles and buildings, but trees can still fall and helmets can still be knocked off; one keeps native damage.", "0 1 0.01", category: "Damage")]
	protected float m_fDamageScale;
	protected bool m_bUseNativeEffects;
	protected bool m_bShellGlow;

	static TW_MortarHEDropComponent Drop(vector position, int red = 255, int green = 255, int blue = 255, bool useNativeEffects = false, bool shellGlow = false, float damageScale = -1)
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
		TW_MortarHEDropComponent drop = TW_MortarHEDropComponent.Cast(owner.FindComponent(TW_MortarHEDropComponent));
		if (!drop || !drop.Fire(red, green, blue, useNativeEffects, shellGlow, damageScale))
		{
			RplComponent.DeleteRplEntity(owner, false);
			return null;
		}
		return drop;
	}

	bool Fire(int red = 255, int green = 255, int blue = 255, bool useNativeEffects = false, bool shellGlow = false, float damageScale = -1)
	{
		RplComponent replication = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (m_bFired || Replication.IsClient() || (replication && replication.IsProxy()) || !m_EffectConfig)
			return false;
		red = Math.Clamp(red, 0, 255);
		green = Math.Clamp(green, 0, 255);
		blue = Math.Clamp(blue, 0, 255);
		m_iColor = (red << 16) | (green << 8) | blue;
		m_bUseNativeEffects = useNativeEffects;
		m_bShellGlow = shellGlow;
		if (damageScale >= 0)
			m_fDamageScale = Math.Clamp(damageScale, 0, 1);
		m_bFired = true;
		m_EffectConfig.Init(GetOwner(), this);
		m_EffectConfig.OnModulePreExecute();
		return true;
	}

	override protected void PostEntitySpawned(notnull SCR_EffectsModuleChildComponent spawnedEntity, vector targetPosition)
	{
		CollisionTriggerComponent trigger = CollisionTriggerComponent.Cast(spawnedEntity.GetOwner().FindComponent(CollisionTriggerComponent));
		if (trigger)
		{
			array<BaseProjectileEffect> effects = {};
			trigger.GetProjectileEffects(TW_MortarLightImpactEffect, effects);
			foreach (BaseProjectileEffect effect : effects)
			{
				TW_MortarLightImpactEffect flash = TW_MortarLightImpactEffect.Cast(effect);
				flash.ConfigureColor(m_iColor, m_bUseNativeEffects);
			}
		}
		if (m_bShellGlow)
		{
			TW_MortarShellGlowComponent glow = TW_MortarShellGlowComponent.Cast(spawnedEntity.GetOwner().FindComponent(TW_MortarShellGlowComponent));
			if (glow)
				glow.Configure(m_iColor, m_bUseNativeEffects);
		}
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
