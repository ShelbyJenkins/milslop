// Zone outlines belong to their world instances, never to prefabs. Enfusion
// merges an instance's ShapePoint members with its prefab's: the prefab's
// points resolve first, a point deleted in Workbench returns on every real
// load, and play mode hides both because it runs the in-memory outline. A
// prefab that ships points therefore lets the deployed outline differ from
// the drawn one. The world-free suites assert the shipped prefabs are empty,
// and the hierarchy binder fails any spawn or no-spawn zone whose prefab chain
// carries points, so the trap cannot slip past validation or host start.
class MS_ShapePrefabAudit
{
	// Points authored anywhere on a prefab chain. Each container reports the
	// resolved array, so the chain's largest count is the inherited count.
	static int CountPrefabShapePoints(BaseContainer prefabSource)
	{
		int count;
		BaseContainer container = prefabSource;
		while (container)
		{
			BaseContainerList points = container.GetObjectArray("Points");
			if (points)
				count = Math.Max(count, points.Count());
			container = container.GetAncestor();
		}
		return count;
	}

	// -1 when the prefab cannot be loaded, so a wrong path never passes.
	static int CountResourceShapePoints(ResourceName prefab)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return -1;

		BaseResourceObject resourceObject = resource.GetResource();
		if (!resourceObject)
			return -1;

		return CountPrefabShapePoints(resourceObject.ToBaseContainer());
	}

	// True when the entity's prefab chain ships outline points. Logs the
	// offender so the host log names the prefab to fix.
	static bool EntityInheritsShapePoints(IEntity entity)
	{
		if (!entity)
			return false;

		EntityPrefabData prefabData = entity.GetPrefabData();
		if (!prefabData)
			return false;

		// A world-placed instance reports its own source (blank prefab name),
		// whose Points are the drawn outline; the prefab chain starts at its
		// ancestor. An entity spawned from a prefab resource reports the
		// prefab itself.
		BaseContainer chain = prefabData.GetPrefab();
		string prefabLabel = prefabData.GetPrefabName();
		if (chain && prefabLabel.IsEmpty())
		{
			chain = chain.GetAncestor();
			if (chain)
				prefabLabel = chain.GetName();
		}
		int pointCount = CountPrefabShapePoints(chain);
		if (pointCount <= 0)
			return false;

		PrintFormat(
			"MS_AUTHORING event=shape_prefab_ships_points entity=%1 prefab=%2 points=%3",
			entity.GetName(),
			prefabLabel,
			pointCount,
			level: LogLevel.ERROR
		);
		return true;
	}
}
