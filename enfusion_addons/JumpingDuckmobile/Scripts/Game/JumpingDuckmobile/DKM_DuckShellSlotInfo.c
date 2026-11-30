class DKM_DuckShellSlotInfo : RegisteringComponentSlotInfo
{
	override void OnAttachedEntity(IEntity entity)
	{
		super.OnAttachedEntity(entity);
		float scale;
		if (!entity.GetPrefabData() || !entity.GetPrefabData().GetPrefab().Get("scale", scale))
			return;

		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		Math3D.MatrixScale(transform, scale);
		SetAdditiveTransformLS(transform);
	}
}
