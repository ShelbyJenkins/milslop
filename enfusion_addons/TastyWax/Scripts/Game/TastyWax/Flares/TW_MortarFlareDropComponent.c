// The stock GM illumination event deploys an S-832S flare 75 m above the
// selected position. Its module owns launch, descent, lifetime and cleanup.
[ComponentEditorProps(category: "GameScripted/TastyWax/Flares")]
class TW_MortarFlareDropComponentClass : SCR_EffectsModuleComponentClass {}

class TW_MortarFlareDropComponent : SCR_EffectsModuleComponent
{
	static const ResourceName PREFAB = "{C643000000000031}Prefabs/Flares/TW_MortarFlareDrop.et";
	protected int m_iColor = 0xFFFFFF;
	protected bool m_bFired;
	protected bool m_bLaunched;
	protected IEntity m_Flare;

	// deployHeight is metres above position; zero or less keeps the module's authored height.
	static TW_MortarFlareDropComponent Drop(vector position, int red = 255, int green = 255, int blue = 255, float deployHeight = 0)
	{
		if (!GetGame() || !GetGame().GetWorld() || Replication.IsClient()) return null;
		Resource resource = Resource.Load(PREFAB);
		if (!resource || !resource.IsValid()) return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = position;
		IEntity owner = GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
		if (!owner) return null;
		TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Cast(owner.FindComponent(TW_MortarFlareDropComponent));
		if (!drop || !drop.Fire(red, green, blue, deployHeight))
		{
			RplComponent.DeleteRplEntity(owner, false);
			return null;
		}
		return drop;
	}

	bool Fire(int red = 255, int green = 255, int blue = 255, float deployHeight = 0)
	{
		RplComponent replication = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (m_bFired || Replication.IsClient() || (replication && replication.IsProxy()) || !m_EffectConfig) return false;
		red = Math.Clamp(red, 0, 255);
		green = Math.Clamp(green, 0, 255);
		blue = Math.Clamp(blue, 0, 255);
		m_iColor = (red << 16) | (green << 8) | blue;
		m_bFired = true;
		TW_MortarFlareDropModule module = TW_MortarFlareDropModule.Cast(m_EffectConfig);
		if (module && deployHeight > 0) module.SetDeployHeight(deployHeight);
		m_EffectConfig.Init(GetOwner(), this);
		m_EffectConfig.OnModulePreExecute();
		return true;
	}

	bool HasFired() { return m_bFired; }

	// True from Fire until the deployed flare entity is gone, including the
	// launch delay of the module. A launch that deployed nothing counts as finished.
	bool IsFlareAlive()
	{
		if (!m_bFired) return false;
		if (!m_bLaunched) return true;
		return m_Flare && !m_Flare.IsDeleted();
	}

	IEntity GetFlare() { return m_Flare; }

	override protected void PostEntitySpawned(notnull SCR_EffectsModuleChildComponent spawnedEntity, vector targetPosition)
	{
		m_Flare = spawnedEntity.GetOwner();
		TW_FlareEffectComponent flare = TW_FlareEffectComponent.Cast(m_Flare.FindComponent(TW_FlareEffectComponent));
		if (flare) flare.ConfigureColor(m_iColor);
		super.PostEntitySpawned(spawnedEntity, targetPosition);
	}

	override void DoneExecutingModule()
	{
		m_bLaunched = true;
		super.DoneExecutingModule();
	}

	override void OnDelete(IEntity owner)
	{
		if (m_EffectConfig) m_EffectConfig.CancelModule();
		super.OnDelete(owner);
	}
}

[BaseContainerProps(configRoot: true)]
class TW_MortarFlareDropModule : SCR_EffectsModule
{
	// The projectile spawns at this local height and is launched down at the owner.
	void SetDeployHeight(float deployHeight) { m_vLocalSpawnOffset[1] = deployHeight; }

	override void CancelModule()
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(OnModuleExecute);
	}
}
