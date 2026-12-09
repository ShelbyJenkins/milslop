[ComponentEditorProps(category: "GameScripted/TastyWax/Mortars", description: "Parent to an object and set its local position for the smoke-line offset. The ground path stays horizontal; an orange arrow links it to its parent.")]
class TW_AttachedMortarSmokeLineComponentClass : TW_MortarSmokeLineComponentClass {}

class TW_AttachedMortarSmokeLineComponent : TW_MortarSmokeLineComponent
{
	override protected void GetPathTransform(out vector transform[4])
	{
		vector angles = GetOwner().GetYawPitchRoll();
		Math3D.AnglesToMatrix(Vector(angles[0], 0, 0), transform);
		Math3D.MatrixScale(transform, GetOwner().GetScale());
		transform[3] = GetOwner().GetOrigin();
	}

	override protected bool LaunchShot(TW_MortarPatternShot shot)
	{
		// Refresh placement without rebuilding the pass's timing or colors.
		string reason;
		if (!ReadPath(reason))
			return false;
		shot.Position = SamplePath(m_fLength * GetShotFraction(m_iNextShot));
		shot.Position[1] = SCR_TerrainHelper.GetTerrainY(shot.Position, GetOwner().GetWorld(), true);
		return super.LaunchShot(shot);
	}

#ifdef WORKBENCH
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		super._WB_AfterWorldUpdate(owner, timeSlice);
		if (!SCR_Global.IsEditMode())
			return;
		IEntity parent = owner.GetParent();
		if (!parent)
			return;
		Shape.CreateCross(Color.ORANGE, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER, parent.GetOrigin(), 2);
		Shape.CreateArrow(parent.GetOrigin(), owner.GetOrigin(), 1, Color.ORANGE, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER);
	}
#endif
}
