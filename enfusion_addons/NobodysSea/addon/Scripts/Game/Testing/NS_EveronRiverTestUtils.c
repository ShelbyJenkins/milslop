// Fixture-only references for Everon's unnamed native river generators.
// Production current controllers resolve their authored world entity name.
class NS_EveronRiverTestUtils
{
	static void PrepareWorld(BaseWorld world)
	{
		// The shared fixture raises this creek by two metres for swimming.
		// Remove its shape too: generated water geometry can be a sibling.
		RiverEntity original = BindRiver(world, "NS_TestOriginalCreek", Vector(9775.67, -1.477, 1515.46));
		if (!original)
			return;
		ShapeEntity shape = ShapeEntity.Cast(original.GetParent());
		if (shape)
			SCR_EntityHelper.DeleteEntityAndChildren(shape);
		else
			SCR_EntityHelper.DeleteEntityAndChildren(original);
	}

	static RiverEntity BindRiver(BaseWorld world, string name, vector firstPoint)
	{
		array<RiverEntity> rivers = {};
		RiverEntity.GetExistingInstances(rivers);
		foreach (RiverEntity river : rivers)
		{
			if (!river || river.GetWorld() != world)
				continue;
			array<vector> points = {};
			array<float> widths = {};
			if (!river.GetCentralPolyline(points, widths, 2) || points.IsEmpty() || vector.DistanceSq(points[0], firstPoint) > 1)
				continue;
			if (river.SetName(name))
				return river;
		}
		return null;
	}
}
