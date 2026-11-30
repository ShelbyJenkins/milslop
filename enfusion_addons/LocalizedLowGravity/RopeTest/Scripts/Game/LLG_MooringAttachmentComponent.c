[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Editor-only mooring attachment marker. Name it and select it in a mooring's Attachment Name. It has no runtime physics or player behavior.")]
class LLG_MooringAttachmentComponentClass : ScriptComponentClass {}

class LLG_MooringAttachmentComponent : ScriptComponent
{
#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		int color = Color.FromRGBA(255, 200, 60, 255).PackToInt();
		Shape.CreateCross(color, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, owner.GetOrigin(), 0.4);
	}
#endif
}
