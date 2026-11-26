// Owns a runtime cave probe and its prelinked box definition.
class RV_BoundaryProbeVolumeResources
{
	IEntity ProbeEntity;
	ref Resource ProbeResource;
	ref Resource BoundsResource;
	vector Centre;
	vector Size;
	vector Tangent;
	vector Outward;
}

// Runtime cave probes over the band between the walls. Influence volumes must
// be part of the hierarchy when the environment probe initializes, so each box
// is constructed before its probe spawns.
class RV_CurtainCaveProbes
{
	protected static const ResourceName DEFAULT_PREFAB = "{94B6B47CDA125A62}Prefabs/Structures/Core/ProbeEnvCave_base.et";
	// Native BoxLerp of every wall cave probe, and how far each box overhangs
	// its interval sideways, in metres. Short so the whole band between the
	// walls sits at full probe strength and the overhang stays out of the
	// play area. Not a setting: change it here.
	protected static const float BOX_LERP = 2;

	// The boxes before any probe spawns. Startup validation plans them whether
	// or not the probes are enabled.
	static bool PlanBoxes(notnull RV_EnvironmentProbeSettings settings, notnull array<vector> innerLoop,
		notnull array<vector> outerLoop, notnull array<ref RV_CaveProbeBox> outBoxes)
	{
		return RV_CaveProbeLayout.Build(innerLoop, outerLoop, Math.Max(settings.m_fCurtainEnvironmentProbeInterval, 1.0),
			settings.m_fCurtainEnvironmentProbePositionOffset, BOX_LERP, outBoxes);
	}

	static bool Build(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world,
		notnull RV_EnvironmentProbeSettings settings, notnull array<vector> innerLoop, notnull array<vector> outerLoop,
		float topY, float bottomY)
	{
		if (!world || innerLoop.Count() < 2 || innerLoop.Count() != outerLoop.Count())
			return false;
		float interval = Math.Max(settings.m_fCurtainEnvironmentProbeInterval, 1.0);
		if (topY <= bottomY + 0.001)
			return false;
		// Keep the visible top and base past the native box fade as well.
		topY += BOX_LERP;
		bottomY -= BOX_LERP;
		ResourceName lightingPrefab = settings.m_rCurtainEnvironmentProbePrefab;
		if (lightingPrefab.IsEmpty())
			lightingPrefab = DEFAULT_PREFAB;
		Resource lighting = Resource.Load(lightingPrefab);
		if (!lighting || !lighting.IsValid())
			return false;
		array<ref RV_CaveProbeBox> boxes = {};
		if (!PlanBoxes(settings, innerLoop, outerLoop, boxes))
			return false;
		foreach (RV_CaveProbeBox box : boxes)
		{
			vector centre = box.Centre;
			centre[1] = (topY + bottomY) * 0.5;
			vector size = box.Size;
			size[1] = topY - bottomY;
			if (!SpawnWallCaveProbe(generation, world, settings, lightingPrefab, centre, box.Tangent, box.Outward, size))
				return false;
		}
		PrintFormat("RV_CURTAIN event=probe_activated volumes=%1 mode=runtime_cave interval=%2",
			generation.ActiveProbeVolumes, interval, level: LogLevel.DEBUG);
		return generation.ActiveProbeVolumes > 0;
	}

	protected static bool SpawnWallCaveProbe(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world,
		notnull RV_EnvironmentProbeSettings settings, ResourceName lightingPrefab, vector centre, vector tangent,
		vector outward, vector size)
	{
		RV_BoundaryProbeVolumeResources resources = new RV_BoundaryProbeVolumeResources();
		resources.ProbeResource = BaseContainerTools.LoadContainer("{A7C49D0E83B1F562}Prefabs/Presentation/RV_RuntimeCaveProbeBox.et");
		resources.BoundsResource = BaseContainerTools.CreateContainer("BoundingVolumeScr");
		if (!resources.ProbeResource || !resources.ProbeResource.IsValid() || !resources.ProbeResource.GetResource()
			|| !resources.BoundsResource || !resources.BoundsResource.GetResource())
			return false;
		BaseContainer probeContainer = resources.ProbeResource.GetResource().ToBaseContainer();
		BaseContainer bounds = resources.BoundsResource.GetResource().ToBaseContainer();
		if (!probeContainer || !bounds)
			return false;
		probeContainer.SetAncestor(lightingPrefab);
		BaseContainer volume = probeContainer.GetChild(0);
		if (!volume || !probeContainer.Set("Priority", settings.m_iCurtainEnvironmentProbePriority)
			|| !bounds.Set("Size", size) || !volume.SetObject("Box", bounds)
			|| !volume.Set("BoxLerp", BOX_LERP))
			return false;
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		spawn.Transform[0] = tangent;
		spawn.Transform[1] = Vector(0, 1, 0);
		spawn.Transform[2] = outward;
		spawn.Transform[3] = centre;
		IEntity entity = GetGame().SpawnEntityPrefabLocal(resources.ProbeResource, world, spawn);
		EnvironmentProbeEntity probe = EnvironmentProbeEntity.Cast(entity);
		if (!probe)
		{
			if (entity)
				SCR_EntityHelper.DeleteEntityAndChildren(entity);
			return false;
		}
		probe.Deactivate();
		probe.SetProbePosition(centre, true);
		probe.SetDiffuseEV(settings.m_fCurtainEnvironmentProbeDiffuseEV);
		probe.SetReflectionEV(settings.m_fCurtainEnvironmentProbeReflectionEV);
		for (int i = 0; i < probe.GetVolumesCount(); i++)
			probe.EnableVolume(i, true);
		probe.Show(true);
		probe.Activate();
		resources.ProbeEntity = entity;
		resources.Centre = centre;
		resources.Size = size;
		resources.Tangent = tangent;
		resources.Outward = outward;
		generation.ProbeVolumeResources.Insert(resources);
		generation.ActiveProbeVolumes++;
		return true;
	}
}
