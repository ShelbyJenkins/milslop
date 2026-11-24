[EntityEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Expand Settings here to select Playground or Automated before Play. Edit the playground prefab to change its sea, current and props.")]
class NS_TestConfiguratorEntityClass : GenericEntityClass {}

class NS_TestConfiguratorEntity : GenericEntity
{
	[Attribute("", UIWidgets.Object, "Choose the mode, suite and capture options before Play.", category: "Test configuration")]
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
		string suite = settings.SuiteName();
		ResourceName prefab;
		if (!settings.IsAutomated())
		{
			if (m_bRiver)
				suite = "RiverPlayground";
			else
				suite = "OceanPlayground";
			prefab = m_rPlaygroundPrefab;
		}
		else
		{
			bool riverSuite = suite == "RiverNetwork" || suite == "RiverMotion" || suite == "RiverSwimmerParity" || suite == "RiverElevation" || suite == "RiverRapidMotion" || suite == "CurrentWetRoster";
			if (riverSuite != m_bRiver)
			{
				Print("NS_TEST event=error reason=suite_requires_other_world suite=" + suite, LogLevel.ERROR);
				return;
			}
		}
		if (prefab.IsEmpty())
		{
			string fixture = suite;
			if (fixture == "RiverMotion" || fixture == "RiverRapidMotion")
				fixture = "RiverPlayground";
			prefab = FixtureResource(fixture);
		}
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
		Print(string.Format("NS_TEST event=ready suite=%1 mode=%2 river=%3", suite, settings.m_iMode, m_bRiver), LogLevel.DEBUG);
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

	protected ResourceName FixtureResource(string suite)
	{
		switch (suite)
		{
			case "CurrentIntegration": return "{0F08CD6E0DA24478}Prefabs/Testing/Fixtures/NS_CurrentIntegration.et";
			case "CurrentNetwork": return "{F38A5A8C12F94FB8}Prefabs/Testing/Fixtures/NS_CurrentNetwork.et";
			case "CurrentOnly": return "{2CC7E2544C4F44E0}Prefabs/Testing/Fixtures/NS_CurrentOnly.et";
			case "CurrentPerformance": return "{3809D1FEDBA54916}Prefabs/Testing/Fixtures/NS_CurrentPerformance.et";
			case "CurrentPopulationPerformance": return "{91E2D000FD934458}Prefabs/Testing/Fixtures/NS_CurrentPopulationPerformance.et";
			case "CurrentSpherePerformance": return "{D2DFBBDCBD1343A5}Prefabs/Testing/Fixtures/NS_CurrentSpherePerformance.et";
			case "CurrentWetRoster": return "{C681E38FB8294730}Prefabs/Testing/Fixtures/NS_CurrentWetRoster.et";
			case "FloatingProps": return "{D0ECAB388CA54FB1}Prefabs/Testing/Fixtures/NS_FloatingProps.et";
			case "Multiplayer": return "{DB5B0C468B6D4D10}Prefabs/Testing/Fixtures/NS_Multiplayer.et";
			case "OceanPlayground": return "{B0F6593878EE43DF}Prefabs/Testing/Fixtures/NS_OceanPlayground.et";
			case "RiverNetwork": return "{C681E38FB8294700}Prefabs/Testing/Fixtures/NS_RiverNetwork.et";
			case "RiverPlayground": return "{C681E38FB8294710}Prefabs/Testing/Fixtures/NS_RiverPlayground.et";
			case "RiverSwimmerParity": return "{C681E38FB8294720}Prefabs/Testing/Fixtures/NS_RiverSwimmerParity.et";
			case "RiverElevation": return "{C681E38FB8294740}Prefabs/Testing/Fixtures/NS_RiverElevation.et";
			case "SeaState": return "{737A2E7ACF65433F}Prefabs/Testing/Fixtures/NS_SeaState.et";
			case "SwimmerParity": return "{08B4EDC0EF224759}Prefabs/Testing/Fixtures/NS_SwimmerParity.et";
			case "Transition": return "{006BE96AEBAA407B}Prefabs/Testing/Fixtures/NS_Transition.et";
			case "WeatherModeIndependent": return "{AA32155B2F5B48DE}Prefabs/Testing/Fixtures/NS_WeatherModeIndependent.et";
			case "WeatherModeIndependentWeatherDirection": return "{99D9ADD1E5DF4AF4}Prefabs/Testing/Fixtures/NS_WeatherModeIndependentWeatherDirection.et";
			case "FlashSteps": return "{DFE2EB994ABD4A73}Prefabs/Testing/Fixtures/NS_FlashSteps.et";
			case "WeatherModeWeatherDrivesSea": return "{598DAD934B6A4254}Prefabs/Testing/Fixtures/NS_WeatherModeWeatherDrivesSea.et";
			case "WindCoupling": return "{CE5E5186C51D41F2}Prefabs/Testing/Fixtures/NS_WindCoupling.et";
		}
		return string.Empty;
	}

	void ~NS_TestConfiguratorEntity()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Start);
	}
}
