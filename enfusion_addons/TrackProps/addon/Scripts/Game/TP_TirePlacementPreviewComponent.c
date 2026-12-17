[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Marks tire placement conflicts while editing a world.")]
class TP_TirePlacementPreviewComponentClass : ScriptComponentClass
{
#ifdef WORKBENCH
	protected static ref set<EntityID> s_aShownPlacements = new set<EntityID>();

	override static void _WB_MakeVisible(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc, bool visible)
	{
		super._WB_MakeVisible(api, compSrc, entSrc, visible);
		if (visible)
			s_aShownPlacements.Insert(entSrc.GetID());
		else
			s_aShownPlacements.RemoveItem(entSrc.GetID());
	}

	static bool TakeShownPlacement(EntityID id)
	{
		return s_aShownPlacements.RemoveItem(id);
	}
#endif
}

class TP_TirePlacementPreviewComponent : ScriptComponent
{
#ifdef WORKBENCH
	protected static const int BACKGROUND_CHECKS_PER_BATCH = 12;
	protected static const int BACKGROUND_BATCH_INTERVAL_MS = 16;
	protected static int s_iBatchStart;
	protected static int s_iBackgroundChecks;

	protected vector m_aCheckedTransform[4];
	protected bool m_bChecked;
	protected bool m_bBadPlacement;
	protected bool m_bJustPlaced;

	override void _WB_OnCreate(IEntity owner, IEntitySource src)
	{
		m_bJustPlaced = true;
		m_bChecked = false;
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE | EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		BaseWorld world = owner.GetWorld();
		if (!world.IsEditMode())
			return;

		if (TP_TirePlacementPreviewComponentClass.TakeShownPlacement(owner.GetID()))
		{
			// Give the editor another update to restore the rest of the layer's collision.
			m_bChecked = false;
			m_bBadPlacement = false;
			return;
		}

		vector frame[4];
		owner.GetWorldTransform(frame);
		bool needsCheck = TransformChanged(frame);
		if (!needsCheck && !m_bBadPlacement)
			return;

		WorldEditorAPI api = GetOwner()._WB_GetEditorAPI();
		if (!api || api.IsPrefabEditMode())
			return;

		IEntitySource source = api.EntityToSource(owner);
		if (!source || !api.IsEntityVisible(source) || !api.IsEntityLayerVisible(source.GetSubScene(), source.GetLayerID()))
			return;

		if (needsCheck)
			CheckPlacement(owner, frame, api, source);

		if (!m_bBadPlacement)
			return;

		vector target = frame[3] + Vector(0, 1.6 * frame[1].Length(), 0);
		vector label = target + "0 0.45 0";
		int color = ARGB(255, 255, 75, 75);
		Shape.CreateArrow(label, target, 0.15, color, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, 2);
		DebugTextWorldSpace.Create(world, "Bad placement", DebugTextFlags.FACE_CAMERA | DebugTextFlags.CENTER | DebugTextFlags.ONCE,
			label[0], label[1], label[2], 14, color, ARGB(210, 0, 0, 0));
	}

	protected bool TransformChanged(vector frame[4])
	{
		if (!m_bChecked)
			return true;

		for (int axis = 0; axis < 4; axis++)
		{
			if (frame[axis] != m_aCheckedTransform[axis])
				return true;
		}
		return false;
	}

	protected void CheckPlacement(IEntity owner, vector frame[4], WorldEditorAPI api, IEntitySource source)
	{
		BaseWorld world = owner.GetWorld();
		if (!m_bChecked && !m_bJustPlaced && !TakeBackgroundCheck() && !api.IsEntitySelected(source))
			return;

		array<IEntity> exclusions = {owner};
		SCR_EntityHelper.GetHierarchyEntityList(owner, exclusions);
		m_bBadPlacement = !TP_TirePlacementValidator.FindProblem(world, source, frame, exclusions).IsEmpty();
		for (int axis = 0; axis < 4; axis++)
			m_aCheckedTransform[axis] = frame[axis];
		m_bChecked = true;
		m_bJustPlaced = false;
	}

	protected static bool TakeBackgroundCheck()
	{
		// The simulation frame number can stay fixed in Workbench Edit mode.
		int now = System.GetTickCount();
		if (now - s_iBatchStart >= BACKGROUND_BATCH_INTERVAL_MS)
		{
			s_iBatchStart = now;
			s_iBackgroundChecks = 0;
		}
		if (s_iBackgroundChecks >= BACKGROUND_CHECKS_PER_BATCH)
			return false;

		s_iBackgroundChecks++;
		return true;
	}
#endif
}
