//! Slot whose attached entity holds a Surface Text label child: paints Text on that label and sizes it by Scale.
class ST_SurfaceTextSlotInfo : EntitySlotInfo
{
	[Attribute("", UIWidgets.EditBox, "Words painted on the label.")]
	protected string m_sText;

	[Attribute("1", UIWidgets.EditBox, "Size of the label and its children.", "0.1 10")]
	protected float m_fScale;

	override void OnAttachedEntity(IEntity entity)
	{
		super.OnAttachedEntity(entity);
		// The slot resets the attached entity's own transform after this call, so the scale goes on the child.
		IEntity child = entity.GetChildren();
		while (child && !child.FindComponent(ST_SurfaceTextComponent))
			child = child.GetSibling();
		if (!child)
		{
			Print(string.Format("ST_SurfaceTextSlotInfo %1: %2 has no child with ST_SurfaceTextComponent", GetSourceName(), GetSlotTemplate()), LogLevel.ERROR);
			return;
		}
		vector transform[4];
		child.GetLocalTransform(transform);
		for (int axis = 0; axis < 3; axis++)
			transform[axis] = transform[axis] * m_fScale;
		child.SetLocalTransform(transform);
		ST_SurfaceTextComponent.Cast(child.FindComponent(ST_SurfaceTextComponent)).SetTextOverride(m_sText);
	}
}
