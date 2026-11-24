[EntityEditorProps(category: "MotorPool/Navigation", insertable: false)]
class MP_RouteMarkerEntityClass : GenericEntityClass {}

class MP_RouteMarkerEntity : GenericEntity
{
	[Attribute("", UIWidgets.Object, "Actions triggered once when the ship passes this marker. Start Time is a delay after crossing.", category: "Actions at this position")]
	ref array<ref MP_VehicleSequenceAction> m_aEvents;

	MP_VehicleRouteEntity GetRoute() { return MP_VehicleRouteEntity.Cast(GetParent()); }

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }

	override void _WB_GetBoundBox(inout vector min, inout vector max, IEntitySource src)
	{
		min = "-1 -1 -1";
		max = "1 1 1";
	}

	void DrawMarker(string label, int color)
	{
		MP_VehicleRouteEntity route = GetRoute();
		if (route && (!route.IsPreviewEnabled() || !route.IsPreviewSelected())) return;
		vector position = GetOrigin();
		if (!route) { label = "Parent this marker beneath the navigation prefab"; color = 0xFFFF6050; }
		Shape.CreateSphere(color, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE | ShapeFlags.WIREFRAME, position, 1);
		DebugTextWorldSpace.Create(GetWorld(), label, DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA, position[0], position[1] + 2, position[2], 14, color, 0xD0000000);
	}
#endif
}

[EntityEditorProps(category: "MotorPool/Navigation", description: "Move this waypoint to shape the route. Order sets its place in the route. Throttle applies to the outgoing leg; -1 inherits the preceding throttle.", color: "60 220 255 255", style: "diamond")]
class MP_RouteWaypointEntityClass : MP_RouteMarkerEntityClass {}

class MP_RouteWaypointEntity : MP_RouteMarkerEntity
{
#ifdef WORKBENCH
	string m_sPreviewTiming;
	string m_sPreviewProblem;
#endif
	[Attribute("-1", UIWidgets.EditBox, "Route order. New and duplicated waypoints are appended automatically; change Order to insert between existing points.", "-1 inf 1", category: "Waypoint")]
	int m_iOrder;
	[Attribute("-1", UIWidgets.EditBox, "Cruise throttle percent on the outgoing leg. -1 inherits the preceding throttle or Default Throttle Percent. Zero coasts; 100 is full ahead. CBM may brake or use differential pod thrust to hold the corresponding speed through a turn.", "-1 100 1", category: "Waypoint")]
	float m_fThrottlePercent;
	//! Generated sample for this waypoint's ordered occurrence, including rounded corners.
	int m_iPathPoint;

	int GetOrder()
	{
		int order = m_iOrder;
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			IEntitySource source = _WB_GetEditorAPI().EntityToSource(this);
			if (source) source.Get("m_iOrder", order);
		}
#endif
		return order;
	}

	float GetThrottlePercent()
	{
		float throttle = m_fThrottlePercent;
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			IEntitySource source = _WB_GetEditorAPI().EntityToSource(this);
			if (source) source.Get("m_fThrottlePercent", throttle);
		}
#endif
		return throttle;
	}

#ifdef WORKBENCH
	override void _WB_SetTransform(inout vector mat[4], IEntitySource src)
	{
		MP_VehicleRouteEntity route = GetRoute();
		if (!route) return;
		mat[3] = route.ConstrainPosition(mat[3]);
	}

	override void _WB_OnCreate(IEntitySource src)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource route = src.GetParent();
		if (!route || !route.GetClassName().ToType().IsInherited(MP_VehicleRouteEntity) || api.UndoOrRedoIsRestoring()) return;
		int currentOrder = -1;
		src.Get("m_iOrder", currentOrder);
		int maximum;
		bool duplicate;
		// Creation and reparenting can run before the live entity hierarchy catches up.
		for (int i = 0; i < route.GetNumChildren(); i++)
		{
			IEntitySource point = route.GetChild(i);
			if (point == src || !point.GetClassName().ToType().IsInherited(MP_RouteWaypointEntity)) continue;
			int order;
			point.Get("m_iOrder", order);
			maximum = Math.Max(maximum, order);
			if (order == currentOrder) duplicate = true;
		}
		if (currentOrder < 0 || duplicate) api.SetVariableValue(src, null, "m_iOrder", (maximum + 10).ToString());
	}

	override void _WB_OnParentChange(IEntitySource src, IEntitySource prevParentSrc) { _WB_OnCreate(src); }

	override void _WB_OnDelete(IEntitySource src)
	{
		MP_VehicleRouteEntity route = GetRoute();
		if (route) route.FitEventMarkers(this);
	}

	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		MP_VehicleRouteEntity route = GetRoute();
		if (!route) return false;
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (key == "coords" && !route.m_bFittingMarkers && !api.UndoOrRedoIsRestoring())
		{
			IEntitySource source = api.EntityToSource(this);
			vector local;
			source.Get("coords", local);
			vector corrected = route.CoordToLocal(route.ConstrainPosition(route.CoordToParent(local)));
			if (vector.Distance(local, corrected) > 0.001)
			{
				route.m_bFittingMarkers = true;
				api.SetVariableValue(source, null, "coords", corrected.ToString(false));
				route.m_bFittingMarkers = false;
			}
		}
		route.FitEventMarkers();
		return false;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		string label = GetOrder().ToString();
		float throttle = GetThrottlePercent();
		if (throttle >= 0) label += " | " + throttle.ToString() + "%";
		int color = 0xFF3CDCFF;
		if (!m_sPreviewProblem.IsEmpty())
		{
			label += " | " + m_sPreviewProblem;
			color = 0xFFFF6050;
		}
		else if (GetRoute()) label += m_sPreviewTiming;
		DrawMarker(label, color);
	}
#endif
}

[EntityEditorProps(category: "MotorPool/Navigation", description: "Drag this event marker along the generated route. Its actions run once when the ship passes it; delays begin at crossing.", color: "255 190 70 255", style: "sphere")]
class MP_RouteEventEntityClass : MP_RouteMarkerEntityClass {}

class MP_RouteEventEntity : MP_RouteMarkerEntity
{
	[Attribute("0", UIWidgets.EditBox, "Metres along the generated route. Dragging updates this distance; reshaping waypoints keeps this distance from the start.", "0 inf 0.1", category: "Position on route")]
	float m_fDistance;

#ifdef WORKBENCH
	override void _WB_SetTransform(inout vector mat[4], IEntitySource src)
	{
		MP_VehicleRouteEntity route = GetRoute();
		if (!route) return;
		MP_VehiclePath path = route.Preview();
		if (path) mat[3] = path.PointAt(path.DistanceAtPosition(mat[3]));
	}

	void SnapSource(IEntitySource source, bool useDistance)
	{
		MP_VehicleRouteEntity route = GetRoute();
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!route || route.m_bFittingMarkers || api.UndoOrRedoIsRestoring()) return;
		MP_VehiclePath path = route.Preview();
		if (!path) return;
		vector local;
		source.Get("coords", local);
		float distance;
		source.Get("m_fDistance", distance);
		if (!useDistance) distance = path.DistanceAtPosition(route.CoordToParent(local));
		distance = Math.Clamp(distance, 0, path.GetLength());
		vector corrected = route.CoordToLocal(path.PointAt(distance));
		route.m_bFittingMarkers = true;
		api.SetVariableValue(source, null, "m_fDistance", distance.ToString());
		if (vector.Distance(local, corrected) > 0.001) api.SetVariableValue(source, null, "coords", corrected.ToString(false));
		route.m_bFittingMarkers = false;
	}

	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		if (key == "coords" || key == "m_fDistance") SnapSource(_WB_GetEditorAPI().EntityToSource(this), key == "m_fDistance");
		return false;
	}

	override void _WB_OnCreate(IEntitySource src) { SnapSource(src, false); }
	override void _WB_OnParentChange(IEntitySource src, IEntitySource prevParentSrc) { SnapSource(src, false); }

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		int count;
		if (m_aEvents) count = m_aEvents.Count();
		string label = string.Format("%1 m | %2 action", m_fDistance.ToString(), count);
		if (count != 1) label += "s";
		DrawMarker(label, 0xFFFFBE46);
	}
#endif
}
