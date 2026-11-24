class CBM_RegionEditorComponentClass : ScriptComponentClass {}

class CBM_RegionEditorComponent : ScriptComponent
{
#ifdef WORKBENCH
	// Workbench exposes geometry-property editing, but not component selection.
	protected static CBM_RegionEditorComponent s_Selected;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		// Inspector edits change the source without refreshing component script fields.
		BaseContainerTools.WriteToInstance(this, GetComponentSource(owner));
		if (s_Selected == this && (owner.GetFlags() & EntityFlags.VISIBLE))
			DrawEditorPreview(owner);
	}

	override void _WB_SetExtraVisualiser(IEntity owner, EntityVisualizerType type, IEntitySource src)
	{
		if (type != EntityVisualizerType.EVT_SELECTED && type != EntityVisualizerType.EVT_SELECTED_AS_MAIN && s_Selected == this)
			s_Selected = null;
	}

	override bool _WB_GetKeySpaceMatrixWorld(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent, out vector transformSpaceWorld[4])
	{
		if (src != GetComponentSource(owner) || (key != "m_vOffset" && key != "m_vAngles"))
			return false;
		vector transform[4];
		owner.GetWorldTransform(transform);
		for (int row = 0; row < 4; row++)
			transformSpaceWorld[row] = transform[row];
		s_Selected = this;
		return true;
	}

	protected void DrawEditorPreview(IEntity owner) {}
#endif
}

class CBM_FloodCompartmentComponentClass : CBM_RegionEditorComponentClass {}

//! Boat-local damage geometry. Only the flooding component replicates resolved state.
class CBM_FloodCompartmentComponent : CBM_RegionEditorComponent
{
	[Attribute("0 0 0", UIWidgets.Coords, "Box centre in boat-local metres. Select Offset or Angles to preview this region.", params: "inf inf 0 purpose=coords space=custom anglesVar=m_vAngles", category: "01 Region")]
	protected vector m_vOffset;

	[Attribute("0 0 0", UIWidgets.Coords, "Box yaw, pitch and roll relative to the boat, in degrees.", params: "inf inf 0 purpose=angles space=custom coordsVar=m_vOffset", category: "01 Region")]
	protected vector m_vAngles;

	[Attribute("1", UIWidgets.EditBox, "Uniform scale of the box and its opening plane.", params: "0.001 inf", category: "01 Region")]
	protected float m_fScale;

	[Attribute("0", UIWidgets.EditBox, "Stable zero-based compartment slot. Use each slot once with no gaps.", params: "0 inf 1", category: "01 Region")]
	protected int m_iSlot;

	[Attribute("Hull compartment", UIWidgets.EditBox, "Compartment name shown by diagnostics and test actions.", category: "01 Region")]
	protected string m_sName;

	[Attribute("2 2 4", UIWidgets.EditBox, "Half size in positive metres along the box's local X, Y and Z axes. Edit each axis to resize the region; Scale also scales the box.", category: "01 Region")]
	protected vector m_vHalfExtents;

	[Attribute("0", UIWidgets.EditBox, "Relative capacity override. Zero inherits the boat's default. All compartments share hull health by capacity; only Hull compartments share flotation. An Engine compartment reserves health without reducing existing hull flotation shares.", params: "0 inf", category: "02 Overrides")]
	protected float m_fCapacityOverride;

	[Attribute("0", UIWidgets.EditBox, "Full-compartment fill time in seconds. Zero inherits the boat's fill time; a positive value overrides it for this compartment.", params: "0 inf", category: "02 Overrides")]
	protected float m_fFloodSecondsOverride;

	[Attribute("0", UIWidgets.EditBox, "Full-compartment drain time after repair in seconds. Zero inherits the boat's drain time; a positive value overrides it for this compartment.", params: "0 inf", category: "02 Overrides")]
	protected float m_fDrainSecondsOverride;

	[Attribute("-1", UIWidgets.EditBox, "Overtopping override: -1 inherits the boat's setting, 0 disables it, and 1 enables it for this compartment. The amber wire plane marks the potential seawater opening.", params: "-1 1 1", category: "03 Overtopping")]
	protected int m_iOvertoppingOverride;

	[Attribute("0", UIWidgets.EditBox, "Seconds to fill through overtopping at full damage and full opening exposure. Zero inherits the boat's time; a positive value overrides it for this compartment.", params: "0 inf", category: "03 Overtopping")]
	protected float m_fOvertopSecondsOverride;

	[Attribute("0", UIWidgets.CheckBox, "Use a custom local opening height. Otherwise the overtopping plane follows the top of the compartment box (its positive Y half-extent).", category: "03 Overtopping")]
	protected bool m_bOverrideOvertopHeight;

	[Attribute("0", UIWidgets.EditBox, "Opening-plane height in local metres above the volume's centre when Override Overtop Height is enabled. Negative values place it below the centre. The plane follows Offset, Angles and Scale.", category: "03 Overtopping")]
	protected float m_fOvertopHeight;

	int GetSlot() { return m_iSlot; }
	string GetDisplayName() { return m_sName; }
	bool IsEngineCompartment() { return false; }
	float GetEngineShutdownPercentOverride() { return -1; }
	float GetEngineRestartPercentOverride() { return -1; }
	vector GetHalfExtents() { return m_vHalfExtents; }
	float GetCapacityOverride() { return m_fCapacityOverride; }
	float GetFloodSecondsOverride() { return m_fFloodSecondsOverride; }
	float GetDrainSecondsOverride() { return m_fDrainSecondsOverride; }
	float GetListStrengthOverride() { return -1; }
	float GetTrimStrengthOverride() { return -1; }
	int GetOvertoppingOverride() { return m_iOvertoppingOverride; }
	float GetOvertopSecondsOverride() { return m_fOvertopSecondsOverride; }
	float GetOvertopHeight()
	{
		if (m_bOverrideOvertopHeight)
			return m_fOvertopHeight;
		return m_vHalfExtents[1];
	}

	vector GetOffset() { return m_vOffset; }
	void SetOffset(vector offset) { m_vOffset = offset; }
	float GetScale() { return m_fScale; }
	vector GetOrigin() { return GetOwner().CoordToParent(m_vOffset); }

	void GetWorldTransform(out vector transform[4])
	{
		vector local[4], boat[4];
		Math3D.AnglesToMatrix(m_vAngles, local);
		for (int axis = 0; axis < 3; axis++)
			local[axis] = local[axis] * m_fScale;
		local[3] = m_vOffset;
		GetOwner().GetWorldTransform(boat);
		Math3D.MatrixMultiply4(boat, local, transform);
	}

	vector CoordToParent(vector point)
	{
		vector transform[4];
		GetWorldTransform(transform);
		return point.Multiply4(transform);
	}

	vector CoordToLocal(vector point)
	{
		vector rotation[3];
		Math3D.AnglesToMatrix(m_vAngles, rotation);
		return (GetOwner().CoordToLocal(point) - m_vOffset).InvMultiply3(rotation) / m_fScale;
	}

	CBM_FloodCompartmentTestComponent GetTestControls()
	{
		array<Managed> controls = {};
		GetOwner().FindComponents(CBM_FloodCompartmentTestComponent, controls);
		foreach (Managed control : controls)
		{
			CBM_FloodCompartmentTestComponent test = CBM_FloodCompartmentTestComponent.Cast(control);
			if (test.GetSlot() == m_iSlot)
				return test;
		}
		return null;
	}

	//! Apply the boat transform and the region's local pose and uniform scale.
	bool ContainsWorldPoint(vector worldPoint)
	{
		if (m_fScale <= 0 || m_vHalfExtents[0] <= 0 || m_vHalfExtents[1] <= 0 || m_vHalfExtents[2] <= 0)
			return false;
		vector local = CoordToLocal(worldPoint);
		return Math.AbsFloat(local[0]) <= m_vHalfExtents[0] && Math.AbsFloat(local[1]) <= m_vHalfExtents[1] && Math.AbsFloat(local[2]) <= m_vHalfExtents[2];
	}

	//! Squared world distance to the oriented, scaled damage box, including its faces.
	float DistanceSqToWorldPoint(vector worldPoint)
	{
		vector local = CoordToLocal(worldPoint);
		for (int axis = 0; axis < 3; axis++)
			local[axis] = Math.Clamp(local[axis], -m_vHalfExtents[axis], m_vHalfExtents[axis]);
		return vector.DistanceSq(worldPoint, CoordToParent(local));
	}

#ifdef WORKBENCH
	protected static CBM_FloodCompartmentComponent s_CaptureMarker;
	protected static string s_sCapturePath;
	protected static int s_iCaptureFrames;

	//! The authoring check arms this only after it has framed the camera and restored its edits.
	//! Waiting for editor updates lets the previous rendered frame contain the visible boxes.
	static void QueueEditorCapture(CBM_FloodCompartmentComponent marker, string path)
	{
		s_Selected = marker;
		s_CaptureMarker = marker;
		s_sCapturePath = path;
		s_iCaptureFrames = 30;
	}

	protected int GetEditorColor()
	{
		if (m_iSlot < 0 || m_vHalfExtents[0] <= 0 || m_vHalfExtents[1] <= 0 || m_vHalfExtents[2] <= 0)
			return Color.FromRGBA(255, 55, 55, 255).PackToInt();
		switch (m_iSlot % 4)
		{
			case 0: return Color.FromRGBA(50, 190, 255, 255).PackToInt();
			case 1: return Color.FromRGBA(255, 175, 50, 255).PackToInt();
			case 2: return Color.FromRGBA(100, 235, 130, 255).PackToInt();
		}
		return Color.FromRGBA(215, 110, 255, 255).PackToInt();
	}

	protected vector GetEditorHalfExtents()
	{
		return Vector(Math.Max(0.05, Math.AbsFloat(m_vHalfExtents[0])), Math.Max(0.05, Math.AbsFloat(m_vHalfExtents[1])), Math.Max(0.05, Math.AbsFloat(m_vHalfExtents[2])));
	}

	override protected void DrawEditorPreview(IEntity owner)
	{
		vector transform[4];
		GetWorldTransform(transform);
		vector half = GetEditorHalfExtents();
		Shape box = Shape.Create(ShapeType.BBOX, GetEditorColor(), ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, -half, half);
		box.SetMatrix(transform);
		float openingHeight = GetOvertopHeight();
		Shape opening = Shape.Create(ShapeType.BBOX, Color.FromRGBA(255, 195, 45, 255).PackToInt(), ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, Vector(-half[0], openingHeight - 0.015, -half[2]), Vector(half[0], openingHeight + 0.015, half[2]));
		opening.SetMatrix(transform);
		if (s_CaptureMarker == this && --s_iCaptureFrames <= 0)
		{
			s_CaptureMarker = null;
			bool captured = System.MakeScreenshot(s_sCapturePath);
			PrintFormat("CBM_FLOOD_AUTHORING event=capture pass=%1 path_prefix=%2", captured, s_sCapturePath);
		}
	}
#endif

}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Hull flooding region. Water removes flotation and can list or trim the boat. Add to the boat root.")]
class CBM_HullCompartmentComponentClass : CBM_FloodCompartmentComponentClass {}

class CBM_HullCompartmentComponent : CBM_FloodCompartmentComponent
{
	[Attribute("-1", UIWidgets.EditBox, "List strength override. -1 inherits the boat's setting; zero disables this compartment's listing contribution. A positive value overrides the boat's setting.", params: "-1 inf", category: "02 Hull")]
	protected float m_fListStrengthOverride;

	[Attribute("-1", UIWidgets.EditBox, "Trim strength override. -1 inherits the boat's setting; zero disables this compartment's trimming contribution. A positive value overrides the boat's setting.", params: "-1 inf", category: "02 Hull")]
	protected float m_fTrimStrengthOverride;

	override float GetListStrengthOverride() { return m_fListStrengthOverride; }
	override float GetTrimStrengthOverride() { return m_fTrimStrengthOverride; }

}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Engine region. Requires a CBM_CompartmentEngineHitZone bound to this slot and a model FireGeo collider. Core links mechanical health and damage; water can stop propulsion without removing hull flotation. Add to the boat root.")]
class CBM_EngineCompartmentComponentClass : CBM_FloodCompartmentComponentClass {}

class CBM_EngineCompartmentComponent : CBM_FloodCompartmentComponent
{
	[Attribute("-1", UIWidgets.EditBox, "Water percentage that shuts down propulsion. -1 inherits the boat's setting. Use a value above the restart percentage to prevent rapid switching around the threshold.", params: "-1 100", category: "02 Engine")]
	protected float m_fEngineShutdownPercentOverride;

	[Attribute("-1", UIWidgets.EditBox, "Water percentage to drain down to before propulsion may be started again. -1 inherits the boat's setting. Draining permits a deliberate restart; it does not automatically start the engine.", params: "-1 100", category: "02 Engine")]
	protected float m_fEngineRestartPercentOverride;

	override bool IsEngineCompartment() { return true; }
	override float GetEngineShutdownPercentOverride() { return m_fEngineShutdownPercentOverride; }
	override float GetEngineRestartPercentOverride() { return m_fEngineRestartPercentOverride; }

#ifdef WORKBENCH
	override protected int GetEditorColor()
	{
		if (m_iSlot < 0 || m_vHalfExtents[0] <= 0 || m_vHalfExtents[1] <= 0 || m_vHalfExtents[2] <= 0)
			return super.GetEditorColor();
		return Color.FromRGBA(255, 90, 80, 255).PackToInt();
	}
#endif

}
