#ifdef WORKBENCH
modded class PM_MooringAnchorComponent
{
	protected PM_MooringAnchorComponent PlacementMate(vector position, out vector adjustment)
	{
		ReadPlacementSettings();
		PM_MooringAnchorComponent nearest;
		float best = m_fWorkbenchSnapDistance;
		foreach (PM_MooringAnchorComponent candidate : s_Points)
		{
			if (candidate)
				candidate.ReadPlacementSettings();
			if (!CanPairWith(candidate, true) || (!m_sSpawnPair.IsEmpty() && m_sSpawnPair != candidate.m_sSpawnPair))
				continue;
			vector gap = position - candidate.GetPosition();
			float distance = gap.Length();
			if (distance < 0.001 || distance > Math.Min(m_fMaximumTieDistance, candidate.m_fMaximumTieDistance))
				continue;
			vector change = gap * (PairLength(candidate) / distance - 1);
			if (change.Length() > best)
				continue;
			best = change.Length();
			adjustment = change;
			nearest = candidate;
		}
		return nearest;
	}

	static void SnapVehicle(WorldEditorAPI api, IEntitySource src, vector mat[4], bool creating = false)
	{
		if (!api || api.UndoOrRedoIsRestoring() || (creating && !api.IsCreatingEntityInWindow()))
			return;
		if (!api.IsCreatingEntityInWindow() && !(api.IsDoingEditAction() && api.IsEntitySelected(src)))
			return;
		IEntity vehicle = api.SourceToEntity(src);
		vector nearestChange;
		float best = float.MAX;
		foreach (PM_MooringAnchorComponent point : s_Points)
		{
			if (point)
				point.ReadPlacementSettings();
			if (!point || !point.m_bSnapInWorkbench || point.GetAnchorBody() != vehicle)
				continue;
			vector change;
			if (point.PlacementMate(point.GetPositionInBody(vehicle).Multiply4(mat), change) && change.LengthSq() < best)
			{
				nearestChange = change;
				best = change.LengthSq();
			}
		}
		if (best == float.MAX)
			return;
		mat[3] = mat[3] + nearestChange;
		if (creating)
		{
			vector position = mat[3];
			if (vehicle.GetParent())
				position = vehicle.GetParent().CoordToLocal(position);
			src.Set("coords", position);
		}
	}

	override void _WB_SetTransform(IEntity owner, inout vector mat[4], IEntitySource src)
	{
		ReadPlacementSettings();
		WorldEditorAPI api = GenericEntity.Cast(owner)._WB_GetEditorAPI();
		if (!m_bSnapInWorkbench || !api || api.UndoOrRedoIsRestoring() || !api.IsDoingEditAction() || !api.IsEntitySelected(src))
			return;
		vector change;
		if (PlacementMate(mat[3], change))
			mat[3] = mat[3] + change;
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		WorldEditorAPI api = GenericEntity.Cast(owner)._WB_GetEditorAPI();
		if (!api || !api.IsEntitySelectedAsMain(api.EntityToSource(owner)))
			return;
		for (IEntity ancestor = owner; ancestor; ancestor = ancestor.GetParent())
		{
			if (!(ancestor.GetFlags() & EntityFlags.VISIBLE))
				return;
		}
		ReadPlacementSettings();
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		Shape.CreateCross(Color.CYAN, flags, owner.GetOrigin(), 0.2);
		PM_MooringAnchorComponent mate = FindMate(m_bStartTied, true);
		if (!mate)
			return;
		vector line[2];
		line[0] = owner.GetOrigin();
		line[1] = mate.GetOwner().GetOrigin();
		int color = Color.GREEN;
		if (vector.Distance(line[0], line[1]) > PairLength(mate) + 0.05)
			color = Color.YELLOW;
		Shape.CreateLines(color, flags, line, 2);
	}

	static IEntitySource FindSpawnMate(WorldEditorAPI api, IEntitySource source)
	{
		IEntity owner = api.SourceToEntity(source);
		PM_MooringAnchorComponent point = PM_MooringAnchorComponent.Cast(owner.FindComponent(PM_MooringAnchorComponent));
		PM_MooringAnchorComponent mate = point.FindMate(false, true);
		if (mate)
			return api.EntityToSource(mate.GetOwner());
		return null;
	}
}

modded class PM_MooringAnchorComponentClass
{
	static override array<ref WB_UIMenuItem> _WB_GetContextMenuItems(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc)
	{
		return { new WB_UIMenuItem("Mate with nearest mooring point on spawn", 0) };
	}

	static override void _WB_OnContextMenu(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc, int id)
	{
		if (id != 0)
			return;
		IEntitySource other = PM_MooringAnchorComponent.FindSpawnMate(api, entSrc);
		if (!other)
			return;
		// Editing rebuilds the components; keep the operation outside their instance callbacks.
		array<ref ContainerIdPathEntry> path = {new ContainerIdPathEntry("PM_MooringAnchorComponent")};
		string pair = string.Format("mooring_%1_%2", api.SourceToEntity(entSrc).GetID(), api.SourceToEntity(other).GetID());
		if (!api.BeginEntityAction("Mate mooring points on spawn"))
			return;
		api.SetVariableValue(entSrc, path, "m_sSpawnPair", pair);
		api.SetVariableValue(other, path, "m_sSpawnPair", pair);
		api.SetVariableValue(entSrc, path, "m_bStartTied", "1");
		api.SetVariableValue(other, path, "m_bStartTied", "1");
		api.SetVariableValue(entSrc, path, "m_bSnapInWorkbench", "1");
		api.SetVariableValue(other, path, "m_bSnapInWorkbench", "1");
		api.EndEntityAction();
	}
}

modded class VehicleClass
{
	static override void _WB_OnInit(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_OnInit(api, src, mat);
		PM_MooringAnchorComponent.SnapVehicle(api, src, mat, true);
	}

	static override void _WB_SetTransform(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_SetTransform(api, src, mat);
		PM_MooringAnchorComponent.SnapVehicle(api, src, mat);
	}
}
#endif
