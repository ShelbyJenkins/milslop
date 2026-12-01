[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Previews the ramp's hidden drive surfaces in the World Editor.")]
class MS_RampPreviewComponentClass : ScriptComponentClass
{
}

class MS_RampPreviewComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Show the hidden wheel ramps and their slopes in the World Editor.", category: "Debug")]
	protected bool m_bShowRamps;

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE | EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	protected bool ShouldShowRamps(IEntity owner)
	{
		if (!owner.GetWorld().IsEditMode())
			return false;

		bool showRamps = m_bShowRamps;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("m_bShowRamps", showRamps);
		return showRamps;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!ShouldShowRamps(owner))
			return;

		WorldEditorAPI api = GetOwner()._WB_GetEditorAPI();
		if (!api)
			return;
		IEntitySource source = api.EntityToSource(owner);
		if (!source)
			return;

		for (int index = 0; index < source.GetNumChildren(); index++)
		{
			IEntitySource childSource = source.GetChild(index);
			IEntityComponentSource body = SCR_BaseContainerTools.FindComponentSource(childSource, "RigidBody");
			if (!body)
				continue;

			IEntity child = api.SourceToEntity(childSource);
			BaseContainerList shapes = body.GetObjectArray("Geometries");
			if (!child || !shapes)
				continue;

			MS_JumpRampEntryComponent entry = MS_JumpRampEntryComponent.Cast(child.FindComponent(MS_JumpRampEntryComponent));
			if (entry)
				entry.DrawFittedRamps(child);

			for (int i = 0; i < shapes.Count(); i++)
			{
				BaseContainer shape = shapes.Get(i);
				if (shape.GetName() != "RampDeck" || shape.GetClassName() != "PhysicsBoxGeometry")
					continue;

				vector size, offset, orientation;
				shape.Get("Extents", size);
				shape.Get("Offset", offset);
				shape.Get("Orientation", orientation);
				vector local[4], parent[4], transform[4];
				Math3D.AnglesToMatrix(Vector(orientation[1], orientation[0], orientation[2]), local);
				local[3] = offset;
				child.GetWorldTransform(parent);
				Math3D.MatrixMultiply4(parent, local, transform);
				DrawBox(owner.GetWorld(), transform, size * 0.5);
			}
		}
	}

	protected void DrawBox(BaseWorld world, vector transform[4], vector halfSize)
	{
		Shape fill = Shape.Create(ShapeType.BBOX, ARGB(90, 60, 255, 60), ShapeFlags.TRANSP | ShapeFlags.DOUBLESIDE | ShapeFlags.NOOUTLINE | ShapeFlags.ONCE, -halfSize, halfSize);
		fill.SetMatrix(transform);
		Shape outline = Shape.Create(ShapeType.BBOX, ARGB(255, 60, 255, 60), ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, -halfSize, halfSize);
		outline.SetMatrix(transform);

		vector up = transform[1].Normalized();
		vector centre = transform[3];
		string text = string.Format("%1 deg", Math.Round(Math.Acos(Math.Clamp(up[1], -1, 1)) * Math.RAD2DEG * 10) * 0.1);
		DebugTextWorldSpace.Create(world, text, DebugTextFlags.FACE_CAMERA | DebugTextFlags.CENTER | DebugTextFlags.ONCE, centre[0], centre[1] + 0.4, centre[2], 12, ARGB(255, 60, 255, 60), ARGB(160, 0, 0, 0));
	}
#endif
}
