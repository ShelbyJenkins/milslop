[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Scales the forward stair's vehicle slot after attachment.")]
class CBM_SlotScaleComponentClass : ScriptComponentClass {}

class CBM_SlotScaleComponent : ScriptComponent
{
	[Attribute("1.434", UIWidgets.EditBox, "Scale of the attached stair.")]
	protected float m_fScale;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		GetGame().GetCallqueue().CallLater(ApplyScale, 0, false);
	}

	protected void ApplyScale()
	{
		IEntity owner = GetOwner();
		if (!owner)
			return;
		EntitySlotInfo slot = EntitySlotInfo.GetSlotInfo(owner);
		if (!slot)
			return;
		vector transform[4];
		slot.GetLocalTransform(transform);
		transform[0] = transform[0].Normalized() * m_fScale;
		transform[1] = transform[1].Normalized() * m_fScale;
		transform[2] = transform[2].Normalized() * m_fScale;
		slot.OverrideTransformLS(transform);
	}
}
