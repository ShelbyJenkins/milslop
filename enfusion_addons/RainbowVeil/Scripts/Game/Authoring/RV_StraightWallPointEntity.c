[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Movement behavior at this position on the straight wall path.")]
class RV_StraightWallPointComponentClass : ScriptComponentClass {}

class RV_StraightWallPointComponent : ScriptComponent
{
	[Attribute("2.75", UIWidgets.EditBox, "Speed in m/s at this point. Zero is allowed only on the start point with an outgoing ramp. Maximum 50 m/s; native blocking walls allow 4.5 m/s.", "0 50 0.01", category: "Movement Point")]
	protected float m_fSpeedMetresPerSecond;

	[Attribute("0", UIWidgets.ComboBox, "Behavior toward the next point: hold this speed, change speed linearly in time, or ease in quadratically. The last point ends movement.", "", ParamEnumArray.FromEnum(RV_EStraightWallTransition), category: "Movement Point")]
	protected RV_EStraightWallTransition m_eTransition;

	float GetSpeedMetresPerSecond() { return m_fSpeedMetresPerSecond; }
	RV_EStraightWallTransition GetTransition() { return m_eTransition; }
}

[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "Parent beneath a straight wall path and drag along the line. Edit speed and transition in its movement component. The farthest point is the finish.", color: "255 190 70 255", style: "diamond")]
class RV_StraightWallPointEntityClass : GenericEntityClass
{
#ifdef WORKBENCH
	static override bool _WB_CanRotate(WorldEditorAPI api, IEntitySource src) { return false; }
	static override bool _WB_CanScale(WorldEditorAPI api, IEntitySource src) { return false; }
#endif
}

class RV_StraightWallPointEntity : GenericEntity
{
	bool IsStartPoint() { return false; }
	RV_StraightWallPointComponent GetBehavior()
	{
		return RV_StraightWallPointComponent.Cast(FindComponent(RV_StraightWallPointComponent));
	}

#ifdef WORKBENCH
	vector ConstrainLocal(vector local)
	{
		if (IsStartPoint()) return vector.Zero;
		return Vector(0, 0, Math.Max(0, local[2]));
	}

	override void _WB_SetTransform(inout vector mat[4], IEntitySource src)
	{
		RV_StraightWallPathEntity path = RV_StraightWallPathEntity.Cast(GetParent());
		if (path) mat[3] = path.CoordToParent(ConstrainLocal(path.CoordToLocal(mat[3])));
	}

	void SnapSource(IEntitySource src)
	{
		if (!src || !RV_StraightWallPathEntity.Cast(GetParent())) return;
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (api.UndoOrRedoIsRestoring()) return;
		vector local;
		src.Get("coords", local);
		vector snapped = ConstrainLocal(local);
		if (vector.Distance(local, snapped) > 0.001)
			api.SetVariableValue(src, null, "coords", snapped.ToString(false));
	}

	override void _WB_OnCreate(IEntitySource src) { SnapSource(src); }
	override void _WB_OnParentChange(IEntitySource src, IEntitySource prevParentSrc) { SnapSource(src); }
	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		if (key == "coords") SnapSource(_WB_GetEditorAPI().EntityToSource(this));
		return false;
	}

	override void _WB_GetBoundBox(inout vector min, inout vector max, IEntitySource src)
	{
		min = "-0.8 -0.8 -0.8";
		max = "0.8 0.8 0.8";
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }
	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(this);
		if (!source || !api.IsEntityVisible(source)) return;
		vector position = GetOrigin();
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		int color = 0xFFFFBE46;
		if (IsStartPoint()) color = 0xFF53E89A;
		Shape.CreateSphere(color, flags | ShapeFlags.WIREFRAME, position, 0.7);
	}

	void DrawPreviewLabel(RV_StraightWallPathEntity path, RV_StraightWallSchedule schedule, float startDelay, bool valid)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(this);
		if (!source || !api.IsEntityVisible(source) || !GetBehavior()) return;
		vector position = GetOrigin();
		vector local = path.CoordToLocal(position);
		string label = string.Format("%1 m | %2 m/s", local[2].ToString(-1, 1), GetBehavior().GetSpeedMetresPerSecond().ToString(-1, 3));
		if (schedule)
		{
			int seconds = Math.Round(startDelay + schedule.GetTimeAtDistance(local[2]));
			label += string.Format(" | Match +%1 s", seconds);
		}
		else label += " | timing unavailable";
		int color = 0xFFFFBE46;
		if (IsStartPoint()) color = 0xFF53E89A;
		if (!valid) color = 0xFFFF5050;
		DebugTextWorldSpace.Create(GetWorld(), label, DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA,
			position[0], position[1] + 2, position[2], 14, color, 0xD0000000);
	}
#endif
}

[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "The movement point at the wall's starting position. Its position stays at the path origin.", color: "83 232 154 255", style: "diamond")]
class RV_StraightWallStartPointEntityClass : RV_StraightWallPointEntityClass {}

class RV_StraightWallStartPointEntity : RV_StraightWallPointEntity
{
	override bool IsStartPoint() { return true; }
}
