// A WorldOccluderEntity consumes its prelinked BoundingVolume during native
// initialization and exposes no public resize API. Keep the cloned prefab
// container alive for exactly as long as the spawned entity.
class RV_BoundaryOccluderResources
{
	IEntity OccluderEntity;
	ref Resource EntityResource;
}

// One conservative box per edge, sized before it spawns. Each occupies only
// the outward half of the wall and shares its fixed world-space top plane.
// Every visible wall builds them, whatever its material.
class RV_CurtainObjectOccluders
{
	protected static const ResourceName PREFAB = "{F829B6ACFD5C3C61}Prefabs/Presentation/RV_RuntimeWorldOccluder.et";

	static bool Build(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world, notnull array<vector> loop,
		string label, bool innerWall, float topY, float bottomY, float visualThickness)
	{
		if (!world || loop.Count() < 2)
		{
			PrintFormat("RV_CURTAIN event=object_occluder_failed wall=%1 edge=-1 reason=invalid_world_or_loop", label,
				level: LogLevel.ERROR);
			return false;
		}

		int firstResourceIndex = generation.ObjectOccluderResources.Count();
		float signedDoubleArea = RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(loop);
		float safeVisualThickness = Math.Max(visualThickness, 0.05);
		float occluderThickness = Math.Min(Math.Max(safeVisualThickness * 0.5, 0.05), 0.25);
		float outwardCentreOffset = (safeVisualThickness * 0.5) - (occluderThickness * 0.5);
		float volumeHeight = topY - bottomY;

		if (loop.Count() == 2)
			signedDoubleArea = 1;
		int edgeCount = RV_BoundaryCurtainGeometry.CountSpans(loop);
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
		{
			vector edgeStart = loop[edgeIndex];
			vector edgeEnd = loop[(edgeIndex + 1) % loop.Count()];
			vector tangent, outward;
			float edgeLength;
			if (!RV_BoundaryCurtainGeometry.ResolveEdgeFrame(edgeStart, edgeEnd, signedDoubleArea,
				tangent, outward, edgeLength))
			{
				if (edgeLength <= 0.001)
					return Abort(generation, firstResourceIndex, label, edgeIndex, "degenerate_edge");
				return Abort(generation, firstResourceIndex, label, edgeIndex, "outward_normal");
			}

			if (volumeHeight <= 0.05)
				continue;

			RV_BoundaryOccluderResources runtimeResources = new RV_BoundaryOccluderResources();
			runtimeResources.EntityResource = BaseContainerTools.LoadContainer(PREFAB);
			if (!runtimeResources.EntityResource || !runtimeResources.EntityResource.IsValid())
				return Abort(generation, firstResourceIndex, label, edgeIndex, "prefab_load");

			BaseResourceObject entityResourceObject = runtimeResources.EntityResource.GetResource();
			IEntitySource entitySource;
			if (entityResourceObject)
				entitySource = entityResourceObject.ToEntitySource();
			BaseContainer boundsContainer;
			if (entitySource)
				boundsContainer = entitySource.GetObject("Box");
			if (!entitySource || !boundsContainer)
				return Abort(generation, firstResourceIndex, label, edgeIndex, "prelinked_box");
			vector volumeSize = Vector(edgeLength, volumeHeight, occluderThickness);
			if (!boundsContainer.Set("Size", volumeSize))
				return Abort(generation, firstResourceIndex, label, edgeIndex, "bounds_size");

			vector volumeCentre = (edgeStart + edgeEnd) * 0.5;
			volumeCentre += outward * outwardCentreOffset;
			volumeCentre[1] = (bottomY + topY) * 0.5;
			EntitySpawnParams spawnParams = new EntitySpawnParams();
			spawnParams.TransformMode = ETransformMode.WORLD;
			spawnParams.Transform[0] = tangent;
			spawnParams.Transform[1] = Vector(0, 1, 0);
			spawnParams.Transform[2] = outward;
			spawnParams.Transform[3] = volumeCentre;
			IEntity spawnedEntity = GetGame().SpawnEntityPrefabLocal(runtimeResources.EntityResource, world, spawnParams);
			WorldOccluderEntity occluder = WorldOccluderEntity.Cast(spawnedEntity);
			if (!occluder)
			{
				if (spawnedEntity)
					SCR_EntityHelper.DeleteEntityAndChildren(spawnedEntity);
				return Abort(generation, firstResourceIndex, label, edgeIndex, "spawn_or_cast");
			}

			occluder.Show(true);
			runtimeResources.OccluderEntity = occluder;
			generation.ObjectOccluderResources.Insert(runtimeResources);
		}

		int createdCount = generation.ObjectOccluderResources.Count() - firstResourceIndex;
		if (innerWall)
			generation.ActiveInnerOccluders += createdCount;
		else
			generation.ActiveOuterOccluders = createdCount;

		PrintFormat("RV_CURTAIN event=object_occluders_activated wall=%1 count=%2 topY=%3 bottomY=%4", label, createdCount,
			topY, bottomY, level: LogLevel.DEBUG);
		return true;
	}

	protected static bool Abort(notnull RV_BoundaryCurtainGeneration generation, int firstResourceIndex, string label,
		int edgeIndex, string reason)
	{
		PrintFormat("RV_CURTAIN event=object_occluder_failed wall=%1 edge=%2 reason=%3", label, edgeIndex, reason,
			level: LogLevel.ERROR);
		DestroyFrom(generation, firstResourceIndex);
		return false;
	}

	protected static void DestroyFrom(notnull RV_BoundaryCurtainGeneration generation, int firstResourceIndex)
	{
		for (int index = generation.ObjectOccluderResources.Count() - 1; index >= firstResourceIndex; index--)
		{
			RV_BoundaryOccluderResources runtimeResources = generation.ObjectOccluderResources[index];
			if (runtimeResources && runtimeResources.OccluderEntity && !runtimeResources.OccluderEntity.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(runtimeResources.OccluderEntity);
			generation.ObjectOccluderResources.Remove(index);
		}
	}
}
