class SPR_WheelSlotInfo : SCR_WheelSlotInfo
{
	[Attribute("1", UIWidgets.EditBox, "Uniform scale of the attached wheel.", "0.1 2 0.001")]
	protected float m_fWheelScale;

	[Attribute("0 0 0", UIWidgets.EditBox, "Visual placement in vehicle coordinates: X right, Y up, Z forward. Does not rotate with the tyre.")]
	protected vector m_vBodyOffset;

	vector GetBodyOffset()
	{
		return m_vBodyOffset;
	}

	override void OnAttachedEntity(IEntity entity)
	{
		super.OnAttachedEntity(entity);
		// Native attachment resets the slot transform after this callback.
		GetGame().GetCallqueue().CallLater(ApplyWheelScale, 0, false);
	}

	protected void ApplyWheelScale()
	{
		if (!GetAttachedEntity())
			return;

		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		Math3D.MatrixScale(transform, m_fWheelScale);
		SetAdditiveTransformLS(transform);
	}
}
