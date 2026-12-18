class TP_TirePlacementValidator
{
	// Native contact margins and small floor seating adjustments are normal at spawn.
	protected static const float PENETRATION_TOLERANCE = 0.02;

	protected ref map<IEntity, bool> m_ExcludedRoots;
	protected IEntity m_Owner;

	void ExcludeRoot(IEntity root)
	{
		if (!root) return;
		if (!m_ExcludedRoots) m_ExcludedRoots = new map<IEntity, bool>();
		m_ExcludedRoots.Set(root, true);
	}

	string FindProblem(BaseWorld world, IEntitySource prefab, vector frame[4], IEntity owner)
	{
		if (!world || !prefab)
			return "";

		m_Owner = owner;
		return FindInTree(world, prefab, frame);
	}

	static bool IsTireBarrier(IEntitySource prefab)
	{
		for (BaseContainer source = prefab; source; source = source.GetAncestor())
		{
			string path = source.GetResourceName().GetPath();
			if (path == "Prefabs/Props/Tires/MS_Tire_BTR70_Barricade.et"
				|| path == "Prefabs/Props/Tires/MS_Tire_BTR70_pile.et"
				|| path == "Prefabs/Props/Tires/MS_Tire_BTR70_Stand.et")
				return true;
		}
		return false;
	}

	protected string FindInTree(BaseWorld world, IEntitySource source, vector frame[4])
	{
		IEntityComponentSource body = SCR_BaseContainerTools.FindComponentSource(source, "RigidBody");
		BaseContainerList shapes;
		if (body)
			shapes = body.GetObjectArray("Geometries");

		for (int index = 0; shapes && index < shapes.Count(); index++)
		{
			string problem = FindOverlap(world, shapes.Get(index), frame);
			if (!problem.IsEmpty())
				return problem;
		}

		for (int index = 0; index < source.GetNumChildren(); index++)
		{
			IEntitySource child = source.GetChild(index);
			vector position, angles;
			float scale;
			child.Get("coords", position);
			child.Get("angles", angles);
			if (!child.Get("scale", scale))
				scale = 1;
			vector relativeFrame[4], childFrame[4];
			Math3D.AnglesToMatrix(Vector(angles[1], angles[0], angles[2]), relativeFrame);
			for (int axis = 0; axis < 3; axis++)
				relativeFrame[axis] = relativeFrame[axis] * scale;
			relativeFrame[3] = position;
			Math3D.MatrixMultiply4(frame, relativeFrame, childFrame);
			string problem = FindInTree(world, child, childFrame);
			if (!problem.IsEmpty())
				return problem;
		}
		return "";
	}

	protected string FindOverlap(BaseWorld world, BaseContainer shape, vector frame[4])
	{
		vector offset, orientation;
		shape.Get("Offset", offset);
		shape.Get("Orientation", orientation);
		vector relativeFrame[4], shapeFrame[4];
		Math3D.AnglesToMatrix(Vector(orientation[1], orientation[0], orientation[2]), relativeFrame);
		relativeFrame[3] = offset;
		Math3D.MatrixMultiply4(frame, relativeFrame, shapeFrame);
		float scale = shapeFrame[0].Length();
		TraceParam trace;
		if (shape.GetClassName() == "PhysicsBoxGeometry")
		{
			TraceOBB box = new TraceOBB();
			vector extents;
			shape.Get("Extents", extents);
			box.Maxs = extents * (scale * 0.5);
			box.Mins = -box.Maxs;
			for (int axis = 0; axis < 3; axis++)
				box.Mat[axis] = shapeFrame[axis].Normalized();
			trace = box;
		}
		else if (shape.GetClassName() == "PhysicsCylinderGeometry")
		{
			TraceCylinder cylinder = new TraceCylinder();
			float radius, height;
			shape.Get("Radius", radius);
			shape.Get("Height", height);
			cylinder.Radius = radius * scale;
			cylinder.Height = height * scale;
			for (int axis = 0; axis < 3; axis++)
				cylinder.Mat[axis] = shapeFrame[axis].Normalized();
			trace = cylinder;
		}
		else
			return "";

		trace.Flags = TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerPresets.Prop;
		trace.Start = shapeFrame[3];
		trace.End = trace.Start;
		float penetration = -world.TracePosition(trace, IsFixedObstacle);
		if (penetration <= PENETRATION_TOLERANCE || !trace.TraceEnt)
			return "";

		IEntity blocker = trace.TraceEnt;
		string name = blocker.GetName();
		if (name.IsEmpty() && blocker.GetPrefabData())
			name = blocker.GetPrefabData().GetPrefabName().GetPath();
		if (name.IsEmpty() && blocker.GetVObject())
			name = blocker.GetVObject().GetResourceName().GetPath();
		if (name.IsEmpty())
			name = blocker.Type().ToString();
		return string.Format("tire prop collider %1 overlaps %2 at %3 by %4 cm",
			shape.GetName(), name, blocker.GetOrigin(), Math.Round(penetration * 100));
	}

	protected bool IsFixedObstacle(IEntity entity)
	{
		if (TP_TireNavigationObstacle.Cast(entity))
			return false;

		Physics body = entity.GetPhysics();
		if (body && (body.IsDynamic() || body.IsKinematic()))
			return false;

		for (IEntity root = entity; root; root = root.GetParent())
		{
			if (root == m_Owner || (m_ExcludedRoots && m_ExcludedRoots.Contains(root)))
				return false;
		}
		return true;
	}
}
