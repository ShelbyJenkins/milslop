// Converts a closed PolylineShapeEntity's authored local anchors to the same
// world space used by IEntity.GetOrigin(). GetTransform includes every parent
// transform, so nested moved, rotated, and scaled authoring groups remain
// correct.

class VDEP_PolygonFootprint
{
	static bool GetWorldFootprint(
		PolylineShapeEntity shapeEntity,
		out array<vector> points)
	{
		points = null;
		if (!shapeEntity || !shapeEntity.IsClosed())
			return false;

		array<vector> relativePoints = {};
		shapeEntity.GetPointsPositions(relativePoints);
		if (!relativePoints || relativePoints.Count() < 3)
			return false;

		int pointCount = relativePoints.Count();
		if (pointCount > 3
			&& vector.Distance(
				relativePoints[0],
				relativePoints[pointCount - 1]
			) <= 0.001)
		{
			pointCount--;
		}

		points = {};
		vector worldTransform[4];
		shapeEntity.GetTransform(worldTransform);
		VDEP_TeamSpawnRegionEntity region = VDEP_TeamSpawnRegionEntity.Cast(shapeEntity);
		if (region)
			region.GetSpawnTransform(worldTransform);
		for (int index = 0; index < pointCount; index++)
			points.Insert(relativePoints[index].Multiply4(worldTransform));

		return points.Count() >= 3;
	}
}
