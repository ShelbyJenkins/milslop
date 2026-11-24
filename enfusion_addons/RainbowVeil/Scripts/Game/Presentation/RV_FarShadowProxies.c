// Beyond the realtime shadow range the engine shades ground from a heightmap
// each client stamps from the occupancy grid of every static mesh near the
// camera. Only an imported model carries that grid, never a script-built wall
// mesh, so every visible wall edge gets a stand-in: the base-game 1 m cube
// stretched from the map floor to the flat wall top. The stamp keeps only the
// top, so the floor depth does not matter.
class RV_FarShadowProxies
{
	static const ResourceName PREFAB =
		"{C9835DD10B052DC1}Prefabs/Presentation/RV_RuntimeFarShadowProxy.et";
	// Metres, reaching outward from the wall line: three of the heightmap's
	// 2 m texels, so the stamped band has no gaps. Not a setting: change it here.
	static const float THICKNESS = 6;

	// A stand-in that fails is skipped: a missing far shadow must not take
	// the wall down with it.
	static void Build(BaseWorld world, notnull array<vector> loop, string label, float topY, float bottomY,
		notnull array<IEntity> proxies)
	{
		Resource resource = Resource.Load(PREFAB);
		if (!world || !resource || !resource.IsValid() || loop.Count() < 2 || topY - bottomY <= 0.05)
		{
			PrintFormat("RV_CURTAIN event=far_shadow_proxies_skipped wall=%1 reason=invalid_world_prefab_loop_or_height",
				label, level: LogLevel.ERROR);
			return;
		}

		float height = topY - bottomY;
		float signedDoubleArea = RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(loop);
		if (loop.Count() == 2)
			signedDoubleArea = 1;
		int edgeCount = RV_BoundaryCurtainGeometry.CountSpans(loop);
		int created = 0;
		int failed = 0;
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
		{
			vector edgeStart = loop[edgeIndex];
			vector edgeEnd = loop[(edgeIndex + 1) % loop.Count()];
			vector tangent, outward;
			float edgeLength;
			if (!RV_BoundaryCurtainGeometry.ResolveEdgeFrame(edgeStart, edgeEnd, signedDoubleArea,
				tangent, outward, edgeLength))
			{
				failed++;
				continue;
			}

			vector centre = (edgeStart + edgeEnd) * 0.5 + outward * (THICKNESS * 0.5);
			centre[1] = (topY + bottomY) * 0.5;
			EntitySpawnParams spawnParams = new EntitySpawnParams();
			spawnParams.TransformMode = ETransformMode.WORLD;
			spawnParams.Transform[0] = tangent;
			spawnParams.Transform[1] = Vector(0, 1, 0);
			spawnParams.Transform[2] = outward;
			spawnParams.Transform[3] = centre;
			IEntity proxy = GetGame().SpawnEntityPrefabLocal(resource, world, spawnParams);
			if (!proxy)
			{
				failed++;
				continue;
			}

			// Stretch after the spawn: a bounds change on a static entity is
			// what re-stamps its heightmap cells. The extra thickness of length
			// overlaps neighbouring edges so corners leave no gap. SetScale is
			// uniform only.
			vector transform[4];
			transform[0] = tangent * (edgeLength + THICKNESS);
			transform[1] = Vector(0, height, 0);
			transform[2] = outward * THICKNESS;
			transform[3] = centre;
			proxy.SetWorldTransform(transform);
			proxy.SetCameraMask(0);
			proxy.Update();
			proxies.Insert(proxy);
			created++;
		}

		LogLevel logLevel = LogLevel.NORMAL;
		if (failed > 0)
			logLevel = LogLevel.WARNING;
		PrintFormat("RV_CURTAIN event=far_shadow_proxies wall=%1 count=%2 failed=%3 thickness=%4 topY=%5 bottomY=%6",
			label, created, failed, THICKNESS, topY, bottomY, level: logLevel);
	}
}
