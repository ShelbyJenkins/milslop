[ComponentEditorProps(category: "GameScripted/TastyWax/Mortars", description: "Replicated mortar impact with matching palette-colored flame and native point light.")]
class TW_MortarImpactLightComponentClass : ScriptComponentClass {}

class TW_MortarImpactLightComponent : ScriptComponent
{
	[Attribute("{C67C000000000001}Configs/Mortars/TW_MortarFlashStaticColorSmokes.conf", UIWidgets.ResourceNamePicker, "Generated flame and light palette. Edit its source PTC to tune the shared explosion.", "conf")]
	protected ResourceName m_rManifest;
	[RplProp()]
	protected int m_iColor;
	[RplProp()]
	protected int m_iPaletteIndex = -1;
	[RplProp()]
	protected WorldTimestamp m_StartedAt;
	[RplProp()]
	protected bool m_bConfigured;
	[RplProp()]
	protected bool m_bUseNativeEffects;
	protected bool m_bPlayed;
	protected ParticleEffectEntity m_Flash;
	protected static ref map<ResourceName, ref TW_StaticColorSmokeManifest> s_Manifests = new map<ResourceName, ref TW_StaticColorSmokeManifest>();

	protected TW_StaticColorSmokeManifest GetManifest()
	{
		TW_StaticColorSmokeManifest manifest;
		if (s_Manifests.Find(m_rManifest, manifest))
			return manifest;
		string reason;
		manifest = TW_StaticColorSmokeManifest.Load(m_rManifest, reason);
		if (manifest)
			s_Manifests.Set(m_rManifest, manifest);
		return manifest;
	}

	static void Spawn(vector position, int color, bool useNativeEffects = false)
	{
		if (!GetGame() || Replication.IsClient())
			return;
		Resource resource = Resource.Load("{430B3AA25E114D40}Prefabs/Mortars/Parts/TW_MortarImpactLight.et");
		if (!resource || !resource.IsValid())
			return;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = position;
		IEntity entity = GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
		if (!entity)
			return;
		TW_MortarImpactLightComponent flash = TW_MortarImpactLightComponent.Cast(entity.FindComponent(TW_MortarImpactLightComponent));
		if (!flash)
		{
			RplComponent.DeleteRplEntity(entity, false);
			return;
		}
		flash.Configure(color, useNativeEffects);
	}

	protected void Configure(int color, bool useNativeEffects)
	{
		m_bUseNativeEffects = useNativeEffects;
		TW_StaticColorSmokeManifest manifest;
		if (!m_bUseNativeEffects)
			manifest = GetManifest();
		if (manifest)
		{
			TW_StaticSmokeSelection selection = TW_StaticSmokePalette.SelectClosest(
				(color >> 16) & 255, (color >> 8) & 255, color & 255, manifest.GetPaletteDefinition());
			if (selection && selection.IsValid())
			{
				m_iPaletteIndex = selection.GetResourceIndex();
				int red, green, blue;
				selection.GetResolvedRGB(red, green, blue);
				m_iColor = (red << 16) | (green << 8) | blue;
			}
		}
		ChimeraWorld world = GetOwner().GetWorld();
		m_StartedAt = world.GetServerTimestamp();
		m_bConfigured = true;
		Replication.BumpMe();
		PlayImpact();
	}

	protected void PlayImpact()
	{
		if (m_bPlayed || System.IsConsoleApp())
			return;
		m_bPlayed = true;
		ResourceName effect = "{318510C6FB1633D9}Particles/Weapon/Explosion_Mortar_Base.ptc";
		TW_StaticColorSmokeManifest manifest;
		if (!m_bUseNativeEffects)
		{
			manifest = GetManifest();
			effect = "";
			if (manifest)
				effect = manifest.GetOutputResource(m_iPaletteIndex);
		}
		if (effect.IsEmpty())
		{
			Print("TW_MORTAR_FLASH reason=missing_palette", LogLevel.ERROR);
			return;
		}
		ParticleEffectEntitySpawnParams params = new ParticleEffectEntitySpawnParams();
		params.TargetWorld = GetOwner().GetWorld();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = GetOwner().GetOrigin();
		params.UseFrameEvent = true;
		// The particle owns its lifetime; deleting the replicated event must not cut it short.
		if (manifest)
			m_Flash = manifest.SpawnOutput(m_iPaletteIndex, params);
		else
			m_Flash = ParticleEffectEntity.SpawnParticleEffect(effect, params);
		if (!m_Flash)
			Print("TW_MORTAR_FLASH reason=spawn_failed effect=" + effect, LogLevel.ERROR);
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		owner.SetFlags(EntityFlags.ACTIVE);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bConfigured)
			return;
		ChimeraWorld world = owner.GetWorld();
		float age = Math.Max(0, world.GetServerTimestamp().DiffSeconds(m_StartedAt));
		// Allow delivery latency, but do not replay an old flash when entering replication range.
		if (age < 1)
			PlayImpact();
		if (age < 2)
			return;
		ClearEventMask(owner, EntityEvent.FRAME);
		RplComponent replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (!Replication.IsClient() && (!replication || !replication.IsProxy()))
			RplComponent.DeleteRplEntity(owner, false);
	}
}

class TW_MortarLightImpactEffect : BaseProjectileEffect
{
	protected IEntity m_Owner;
	protected int m_iColor = 0xFFFFFF;
	protected bool m_bImpacted;
	protected bool m_bUseNativeEffects;

	void ConfigureColor(int color, bool useNativeEffects = false)
	{
		m_iColor = color;
		m_bUseNativeEffects = useNativeEffects;
	}
	override void OnInit(IEntity owner) { m_Owner = owner; }

	override void OnEffect(IEntity pHitEntity, inout vector outMat[3], IEntity damageSource, notnull Instigator instigator, string colliderName, float speed)
	{
		if (m_bImpacted)
			return;
		m_bImpacted = true;
		TW_MortarShellGlowComponent glow = TW_MortarShellGlowComponent.Cast(m_Owner.FindComponent(TW_MortarShellGlowComponent));
		if (glow)
			glow.StopGlow();
		RplComponent replication = RplComponent.Cast(m_Owner.FindComponent(RplComponent));
		if (!Replication.IsClient() && (!replication || !replication.IsProxy()))
			TW_MortarImpactLightComponent.Spawn(outMat[0], m_iColor, m_bUseNativeEffects);
		SetHasFinished(true);
	}
}
