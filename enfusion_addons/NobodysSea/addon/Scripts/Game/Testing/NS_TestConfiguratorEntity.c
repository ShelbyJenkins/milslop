[EntityEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Expand Settings here to set up the playground before Play. Edit the playground prefab to change its sea, current and props.")]
class NS_TestConfiguratorEntityClass : GenericEntityClass {}

class NS_TestConfiguratorEntity : GenericEntity
{
	[Attribute("", UIWidgets.Object, "Playground options applied when Play starts.", category: "Test configuration")]
	protected ref NS_TestSettings m_Settings;

	[Attribute("0", UIWidgets.CheckBox, "This world provides the Everon river fixtures; leave off for the standalone ocean.", category: "Test configuration")]
	protected bool m_bRiver;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional custom playground rig. Empty uses this world's standard playground.", "et", category: "Test configuration")]
	protected ResourceName m_rPlaygroundPrefab;

	void NS_TestConfiguratorEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	override protected void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;
		NS_TestSettings.Reset(m_Settings);
		GetGame().GetCallqueue().CallLater(Start, 0, false);
	}

	protected void Start()
	{
		if (m_bRiver)
			NS_EveronRiverTestUtils.PrepareWorld(GetWorld());
		NS_TestSettings settings = NS_TestSettings.Get();
		if (!settings)
			return;
		if (Replication.IsClient())
			return;
		ResourceName prefab = FixturePrefab(settings);
		if (prefab.IsEmpty())
			return;
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
		{
			Print("NS_TEST event=error reason=fixture_missing resource=" + prefab, LogLevel.ERROR);
			return;
		}
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		IEntity fixtureEntity = GetGame().SpawnEntityPrefab(resource, GetWorld(), params);
		if (!fixtureEntity)
		{
			Print("NS_TEST event=error reason=fixture_spawn_failed resource=" + prefab, LogLevel.ERROR);
			return;
		}
		bool liveMaterial = !settings.IsAutomated() && settings.m_bLiveMaterialTuning;
		NS_SeaStateComponent rootSea = NS_SeaStateComponent.Cast(fixtureEntity.FindComponent(NS_SeaStateComponent));
		if (rootSea && liveMaterial) rootSea.EnableLiveMaterialTuning();
		NS_SeaStateComponent playgroundSea = rootSea;
		// Free bodies must not inherit the stationary fixture's transform.
		IEntity child = fixtureEntity.GetChildren();
		while (child)
		{
			IEntity next = child.GetSibling();
			NS_SeaStateComponent sea = NS_SeaStateComponent.Cast(child.FindComponent(NS_SeaStateComponent));
			if (sea && liveMaterial) sea.EnableLiveMaterialTuning();
			if (sea && !playgroundSea) playgroundSea = sea;
			Physics body = child.GetPhysics();
			if (body && body.IsDynamic())
				fixtureEntity.RemoveChild(child, true);
			child = next;
		}
		if (!settings.IsAutomated())
			StartPlaygroundSea(playgroundSea, settings);
	}

	protected void StartPlaygroundSea(NS_SeaStateComponent sea, NS_TestSettings settings)
	{
		int start = settings.m_iPlaygroundSeaStart;
		int target = settings.m_iPlaygroundSeaTarget;
		float flashHeightStep = settings.m_fPlaygroundFlashHeightStep;
		if (start < 0 && target < 0 && flashHeightStep < 0)
			return;
		bool applied;
		if (sea)
		{
			sea.OverrideFlashHeightStep(flashHeightStep);
			applied = (start < 0 || sea.SetSeaState(start, 0)) && (target < 0 || sea.SetSeaState(target, settings.m_fPlaygroundSeaSeconds));
		}
		if (applied)
			Print(string.Format("NS_TEST event=playground_sea start=%1 target=%2 seconds=%3 flashHeightStep=%4", start, target, settings.m_fPlaygroundSeaSeconds, flashHeightStep), LogLevel.NORMAL);
		else
			Print("NS_TEST event=error reason=playground_sea_rejected; the rig needs a sea controller, Live Material Tuning off and usable codes", LogLevel.ERROR);
	}

	protected ResourceName FixturePrefab(NS_TestSettings settings)
	{
		if (!m_rPlaygroundPrefab.IsEmpty())
			return m_rPlaygroundPrefab;
		if (m_bRiver)
			return "{C681E38FB8294710}Prefabs/Testing/Fixtures/NS_RiverPlayground.et";
		return "{B0F6593878EE43DF}Prefabs/Testing/Fixtures/NS_OceanPlayground.et";
	}

	void ~NS_TestConfiguratorEntity()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Start);
	}
}
