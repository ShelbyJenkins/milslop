enum MS_ERaceNavigation
{
	NATIVE,
	DIRECT
}

enum MS_ERaceDirectControl
{
	THROTTLE,
	SPEED
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "AI navigation group. Place beneath the race track and put navigation order markers inside it.", color: "90 255 140 255")]
class MS_RaceNavigationGroupEntityClass : GenericEntityClass {}

class MS_RaceNavigationGroupEntity : GenericEntity {}

class MS_RaceNavigationMarkerEntityClass : MS_RaceTrackMarkerEntityClass {}

class MS_RaceNavigationMarkerEntity : MS_RaceTrackMarkerEntity
{
	MS_RaceNavigationOrder CreateOrder() { return new MS_RaceNavigationOrder(); }
	void AppendPreviewInputs(array<vector> inputs) {}

	override MS_RaceTrackEntity GetTrack()
	{
		IEntity parent = GetParent();
		if (MS_RaceNavigationGroupEntity.Cast(parent)) parent = parent.GetParent();
		return MS_RaceTrackEntity.Cast(parent);
	}

}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "An AI destination. Place inside the track's AI Navigation group and drag to slide along the course. Type controls the drive TO this marker from the previous one. Orders run in course order.", color: "90 255 140 255", style: "diamond")]
class MS_RaceNavigationEntityClass : MS_RaceNavigationMarkerEntityClass {}

class MS_RaceNavigationEntity : MS_RaceNavigationMarkerEntity
{
	[Attribute("0", UIWidgets.ComboBox, "Native lets the engine navigate to this destination. Direct takes over steering and throttle to follow the race track to it; the author must provide a passable course.", "", ParamEnumArray.FromEnum(MS_ERaceNavigation), category: "Race/AI Navigation")]
	MS_ERaceNavigation m_eNavigation;
	[Attribute("20", UIWidgets.EditBox, "Native only: target this many metres AFTER the marker along the track, and issue the next order this many metres BEFORE it. Leave room on the course for both points. No extra orders are generated between markers.", "1 500 1", category: "Race/AI Navigation")]
	float m_fOverlap;
	[Attribute("100", UIWidgets.EditBox, "Native only. Ground vehicle cruise speed in km/h on the drive TO this marker. The engine can slow down for turns and obstacles.", "1 300 1", category: "Race/AI Navigation")]
	float m_fNativeCruiseSpeedKmh;
	[Attribute("0", UIWidgets.ComboBox, "Direct only: hold a fixed throttle percentage or regulate throttle and braking to hold a speed on the drive TO this marker.", "", ParamEnumArray.FromEnum(MS_ERaceDirectControl), category: "Race/AI Navigation")]
	MS_ERaceDirectControl m_eDirectControl;
	[Attribute("20", UIWidgets.EditBox, "Direct speed in km/h. Speed control holds this target; throttle control uses it only to estimate steering look-ahead.", "1 300 1", category: "Race/AI Navigation")]
	float m_fDirectSpeedKmh;
	[Attribute("100", UIWidgets.EditBox, "Direct only, with Direct Control set to Throttle: fixed throttle percentage on the drive TO this marker. Zero coasts; 100 is full throttle. Endpoint braking still applies at the last marker.", "0 100 1", category: "Race/AI Navigation")]
	float m_fDirectThrottlePercent;
	[Attribute("0", UIWidgets.CheckBox, "Testing aid: racers that join the course before this marker continue from it, at rest and facing along the course, and checkpoints before it count as crossed. One marker at most; clear it when done.", category: "Race/AI Navigation")]
	bool m_bTestStart;

	override void AppendPreviewInputs(array<vector> inputs)
	{
		inputs.Insert(Vector(m_eNavigation, m_fOverlap, m_fNativeCruiseSpeedKmh));
		inputs.Insert(Vector(m_eDirectControl, m_fDirectSpeedKmh, m_fDirectThrottlePercent));
	}

#ifdef WORKBENCH
	protected ref array<vector> m_PreviewInputs = {};
	protected MS_RaceTrackEntity m_PreviewTrack;
	protected ref MS_RaceNavigationOrder m_Preview;
	protected string m_sPreviewFailure;

	override protected void InvalidatePreview() { m_PreviewInputs.Clear(); }

	override void DrawPreview()
	{
		MS_RaceTrackEntity track = GetTrack();
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(this);
		if (!track || !source || !api.IsEntityVisible(source)) return;
		if (track != m_PreviewTrack)
		{
			m_PreviewTrack = track;
			InvalidatePreview();
		}
		MS_RacePreviewGeometry geometry = track.GetPreviewGeometry();
		vector local;
		source.Get("coords", local);
		array<vector> inputs = {GetParent().CoordToParent(local), Vector(geometry.m_iRevision, 0, 0)};
		AppendPreviewInputs(inputs);
		if (MS_RacePreviewGeometry.ReplaceChanged(m_PreviewInputs, inputs))
		{
			m_Preview = new MS_RaceNavigationOrder();
			if (!m_Preview.Build(geometry.m_Points, geometry.m_Distances, inputs[0], this, m_sPreviewFailure))
				m_Preview = null;
			if (m_Preview && vector.DistanceSq(GetOrigin(), m_Preview.m_vAnchor) > 0.000001)
			{
				SetOrigin(m_Preview.m_vAnchor);
				Update();
			}
		}
		int color = 0xFF5AFF8C;
		if (m_eNavigation == MS_ERaceNavigation.DIRECT) color = 0xFFFF9955;
		if (!m_Preview) color = 0xFFFF6060;
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		Shape.CreateSphere(color, flags | ShapeFlags.WIREFRAME, GetOrigin(), 1);
		bool courseSelected = track.IsCourseSelected();
		if (!courseSelected && !api.IsEntitySelected(source) && !m_bTestStart) return;
		// The track summary already reports invalid markers when the course is selected.
		if (!m_Preview && courseSelected) return;
		string label = m_sPreviewFailure;
		if (m_Preview)
		{
			label = "AI Native";
			if (m_eNavigation == MS_ERaceNavigation.DIRECT) label = "AI Direct";
			label += " | " + track.FormatPreviewDistance(m_Preview.m_fDistance);
			if (m_eNavigation == MS_ERaceNavigation.NATIVE)
			{
				Shape.CreateSphere(color, flags | ShapeFlags.WIREFRAME, m_Preview.m_vRelease, 0.7);
				Shape.CreateSphere(color, flags | ShapeFlags.WIREFRAME, m_Preview.m_vTarget, 0.7);
				track.DrawPreviewLabel("Next order", m_Preview.m_vRelease, color);
				track.DrawPreviewLabel("Move target", m_Preview.m_vTarget, color);
			}
			if (m_bTestStart) label += " | Test start";
		}
		track.DrawPreviewLabel(label, GetOrigin(), color);
	}
#endif
}

// Compiled once per match, shared by all racers. The course supplies authoring
// positions and transition distances; native AI receives only these fixed targets.
class MS_RaceNavigationOrder
{
	MS_ERaceNavigation m_eNavigation;
	float m_fNativeCruiseSpeedKmh;
	float m_fDirectSpeedKmh;
	float m_fDirectThrottle = -1;
	float m_fDistance;
	float m_fReleaseDistance;
	vector m_vAnchor;
	vector m_vRelease;
	vector m_vTarget;

	bool UsesSequence() { return false; }
	bool SupportsWaterConnection() { return false; }
	bool ValidateVehicle(Resource vehicle, MS_RaceVehicleProfile profile, out string reason)
	{
		if (!profile.m_Navigation) { reason = "AI navigation order needs MP_VehicleNavigationComponent"; return false; }
		if (m_eNavigation == MS_ERaceNavigation.DIRECT && (!profile.m_Navigation.GetObject("m_Path") || !profile.m_bWheeledDrive))
		{
			reason = "Direct AI navigation needs a MotorPool path, car controller and wheeled simulation";
			return false;
		}
		return true;
	}
	MP_VehicleSequence StartSequence(IEntity vehicle) { return null; }
	MP_VehicleSequence StartConnection(IEntity vehicle, vector destination) { return null; }

	bool Build(array<vector> points, array<float> distances, vector anchor, MS_RaceNavigationMarkerEntity marker, out string reason)
	{
		reason = "";
		if (!MS_RacePathGeometry.Project(points, distances, anchor, m_fDistance, m_vAnchor))
		{
			reason = "AI navigation needs a race course with horizontal length";
			return false;
		}
		m_fReleaseDistance = m_fDistance;
		m_vRelease = m_vAnchor;
		m_vTarget = m_vAnchor;
		return Configure(marker, points, distances, reason);
	}

	protected bool Configure(MS_RaceNavigationMarkerEntity source, array<vector> points, array<float> distances, out string reason)
	{
		MS_RaceNavigationEntity marker = MS_RaceNavigationEntity.Cast(source);
		if (!marker) { reason = "AI navigation marker has no order adapter"; return false; }
		MS_ERaceNavigation navigation = marker.m_eNavigation;
		float overlap = marker.m_fOverlap;
		if (navigation != MS_ERaceNavigation.NATIVE && navigation != MS_ERaceNavigation.DIRECT)
		{
			reason = "AI navigation marker has an unknown type";
			return false;
		}
		m_eNavigation = navigation;
		if (navigation == MS_ERaceNavigation.DIRECT)
		{
			if (marker.m_eDirectControl != MS_ERaceDirectControl.THROTTLE && marker.m_eDirectControl != MS_ERaceDirectControl.SPEED)
				reason = "Direct control must be Throttle or Speed";
			else if (marker.m_fDirectSpeedKmh <= 0)
				reason = "Direct speed must be greater than zero km/h";
			else if (marker.m_eDirectControl == MS_ERaceDirectControl.THROTTLE
				&& (marker.m_fDirectThrottlePercent < 0 || marker.m_fDirectThrottlePercent > 100))
				reason = "Direct throttle must be between 0 and 100 percent";
			if (!reason.IsEmpty()) return false;
			m_fDirectSpeedKmh = marker.m_fDirectSpeedKmh;
			if (marker.m_eDirectControl == MS_ERaceDirectControl.THROTTLE)
				m_fDirectThrottle = marker.m_fDirectThrottlePercent * 0.01;
			return true;
		}
		if (overlap < 1 || m_fDistance - overlap < 0 || m_fDistance + overlap > distances[distances.Count() - 1])
		{
			reason = "AI overlap must be at least 1 m";
			if (overlap >= 1 && m_fDistance < overlap) reason = "AI overlap extends before course start";
			else if (overlap >= 1) reason = "AI overlap extends beyond course end";
			return false;
		}
		if (marker.m_fNativeCruiseSpeedKmh < 1 || marker.m_fNativeCruiseSpeedKmh > 300)
		{
			reason = "Native cruise speed must be between 1 and 300 km/h";
			return false;
		}
		m_fNativeCruiseSpeedKmh = marker.m_fNativeCruiseSpeedKmh;
		m_fReleaseDistance -= overlap;
		m_vRelease = MS_RacePathGeometry.PointAt(points, distances, m_fReleaseDistance);
		m_vTarget = MS_RacePathGeometry.PointAt(points, distances, m_fDistance + overlap);
		return true;
	}
}

class MS_RaceNavigationRoute
{
	protected ref array<ref MS_RaceNavigationOrder> m_Orders = {};
	protected ref array<vector> m_Points = {};
	protected ref array<float> m_Distances = {};
	protected float m_fTestStartDistance = -1;
	protected vector m_vTestStart;
	protected vector m_vTestStartDirection;

	int Count() { return m_Orders.Count(); }
	MS_RaceNavigationOrder Get(int index) { return m_Orders[index]; }
	bool HasTestStart() { return m_fTestStartDistance >= 0; }

	MS_RaceNavigationOrder GetDirectConnectionOrder(float distance)
	{
		int next = Next(-1, distance);
		if (next < 0 || m_Orders[next].UsesSequence() || m_Orders[next].m_eNavigation != MS_ERaceNavigation.DIRECT) return null;
		return m_Orders[next];
	}

	void GetCourseLine(float from, float to, notnull array<vector> line)
	{
		line.Clear();
		to = Math.Clamp(to, 0, m_Distances[m_Distances.Count() - 1]);
		// Leave margin above MotorPool's one-metre minimum when resuming near the end.
		from = Math.Clamp(from, 0, Math.Max(0, to - 2));
		if (to - from < 1) return;
		line.Insert(MS_RacePathGeometry.PointAt(m_Points, m_Distances, from));
		for (int i = MS_RacePathGeometry.SegmentAt(m_Distances, from) + 1; i < m_Points.Count() && m_Distances[i] < to; i++)
			if (m_Distances[i] > from) line.Insert(m_Points[i]);
		line.Insert(MS_RacePathGeometry.PointAt(m_Points, m_Distances, to));
	}

	bool GetTestStart(out float distance, out vector position, out vector direction)
	{
		distance = m_fTestStartDistance;
		position = m_vTestStart;
		direction = m_vTestStartDirection;
		return HasTestStart();
	}

	bool Build(MS_RaceTrackEntity track, array<vector> points, array<float> distances, out string reason)
	{
		m_Orders.Clear();
		// Scoring can trim the course or move its finish; navigation keeps the authored track.
		m_Points.Copy(points);
		m_Distances.Copy(distances);
		m_fTestStartDistance = -1;
		array<MS_RaceNavigationMarkerEntity> markers = {};
		track.GetNavigationMarkers(markers);
		foreach (MS_RaceNavigationMarkerEntity marker : markers)
		{
			MS_RaceNavigationOrder order = marker.CreateOrder();
			if (!order.Build(points, distances, marker.GetOrigin(), marker, reason))
			{
				reason = marker.GetName() + ": " + reason;
				return false;
			}
			MS_RaceNavigationEntity navigation = MS_RaceNavigationEntity.Cast(marker);
			if (navigation && navigation.m_bTestStart)
			{
				if (m_fTestStartDistance >= 0)
				{
					reason = marker.GetName() + ": only one AI navigation marker can be the test start";
					return false;
				}
				m_fTestStartDistance = order.m_fDistance;
				m_vTestStart = order.m_vAnchor;
				m_vTestStartDirection = MS_RacePathGeometry.PointAt(points, distances, Math.Min(order.m_fDistance + 1, distances[distances.Count() - 1]))
					- MS_RacePathGeometry.PointAt(points, distances, Math.Max(order.m_fDistance - 1, 0));
				m_vTestStartDirection[1] = 0;
				m_vTestStartDirection.Normalize();
			}
			int index;
			while (index < m_Orders.Count() && m_Orders[index].m_fDistance < order.m_fDistance) index++;
			m_Orders.InsertAt(order, index);
		}
		return Validate(reason);
	}

	protected bool Validate(out string reason)
	{
		reason = "";
		for (int index = 1; index < m_Orders.Count(); index++)
		{
			if (m_Orders[index].m_fDistance > m_Orders[index - 1].m_fDistance + 0.01
				&& m_Orders[index].m_fReleaseDistance > m_Orders[index - 1].m_fReleaseDistance + 0.01) continue;
			reason = "AI markers and their overlap transitions must be distinct and in course order";
			return false;
		}
		return true;
	}

	// Resume at spawn/possession progress, then only advance at authored transitions.
	int Next(int current, float progress)
	{
		if (m_Orders.IsEmpty()) return -1;
		if (current < 0 && progress >= m_Orders[m_Orders.Count() - 1].m_fDistance) return -1;
		int next = Math.Max(0, current);
		while (next < m_Orders.Count() - 1 && progress >= m_Orders[next].m_fReleaseDistance) next++;
		return next;
	}
}
