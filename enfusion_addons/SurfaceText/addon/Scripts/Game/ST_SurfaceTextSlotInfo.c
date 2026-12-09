//! Slot whose attached entity holds a Surface Text label child: paints Text on that label and sizes it by Scale.
class ST_SurfaceTextSlotInfo : EntitySlotInfo
{
	[Attribute("", UIWidgets.EditBox, "Words painted on the label.")]
	protected string m_sText;

	[Attribute("1", UIWidgets.EditBox, "Size of the label and its children.", "0.1 10")]
	protected float m_fScale;

	protected ST_SurfaceTextComponent FindLabel(IEntity entity)
	{
		if (!entity) return null;
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling())
		{
			ST_SurfaceTextComponent label = ST_SurfaceTextComponent.Cast(child.FindComponent(ST_SurfaceTextComponent));
			if (label) return label;
		}
		return null;
	}

	override void OnAttachedEntity(IEntity entity)
	{
		super.OnAttachedEntity(entity);
		ST_SurfaceTextComponent label = FindLabel(entity);
		if (!label)
		{
			Print(string.Format("ST_SurfaceTextSlotInfo %1: %2 has no child with ST_SurfaceTextComponent", GetSourceName(), GetSlotTemplate()), LogLevel.ERROR);
			return;
		}
		// The slot resets the attached entity's transform after this call, so scale its label child.
		IEntity child = label.GetOwner();
		vector transform[4];
		child.GetLocalTransform(transform);
		for (int axis = 0; axis < 3; axis++)
			transform[axis] = transform[axis] * m_fScale;
		child.SetLocalTransform(transform);
		label.SetTextOverride(m_sText);
	}

#ifdef WORKBENCH
	void UpdatePreview(float timeSlice)
	{
		ST_SurfaceTextComponent label = FindLabel(GetAttachedEntity());
		if (label) label._WB_AfterWorldUpdate(label.GetOwner(), timeSlice);
	}
#endif
}

#ifdef WORKBENCH
// Slot labels have no editor source. Refresh them after Workbench has updated the host and receivers.
modded class SlotManagerComponentClass
{
	protected static ref set<IEntitySource> s_ST_Pending = new set<IEntitySource>();

	protected static bool ST_HasTextSlot(IEntityComponentSource compSrc)
	{
		BaseContainerList slots = compSrc.GetObjectArray("Slots");
		for (int i = 0; slots && i < slots.Count(); i++)
		{
			if (slots.Get(i).GetClassName().ToType().IsInherited(ST_SurfaceTextSlotInfo))
				return true;
		}
		return false;
	}

	override static int _WB_GetAfterWorldUpdateSpecs(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc)
	{
		int specs = super._WB_GetAfterWorldUpdateSpecs(api, compSrc, entSrc);
		if (!ST_HasTextSlot(compSrc)) return specs;
		s_ST_Pending.Insert(entSrc);
		return specs | EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override static void _WB_MakeVisible(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc, bool visible)
	{
		super._WB_MakeVisible(api, compSrc, entSrc, visible);
		if (ST_HasTextSlot(compSrc)) s_ST_Pending.Insert(entSrc);
	}

	override static void _WB_AfterWorldUpdate(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc, float timeSlice)
	{
		super._WB_AfterWorldUpdate(api, compSrc, entSrc, timeSlice);
		if (!s_ST_Pending.RemoveItem(entSrc)) return;
		IEntity host = api.SourceToEntity(entSrc);
		if (!host) return;
		array<EntitySlotInfo> slots = {};
		EntitySlotInfo.GetSlotInfos(host, slots);
		foreach (EntitySlotInfo slot : slots)
		{
			ST_SurfaceTextSlotInfo textSlot = ST_SurfaceTextSlotInfo.Cast(slot);
			if (textSlot) textSlot.UpdatePreview(timeSlice);
		}
	}
}
#endif
