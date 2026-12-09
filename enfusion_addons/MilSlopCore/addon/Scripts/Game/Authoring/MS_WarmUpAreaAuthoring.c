// Core-owned warm-up staging areas. A world authors one WarmUpAreas group
// beneath its Mil Slop world root; each definition inside it is an
// addressable staging polygon with optional team geo markers.
// Game modes reference areas and markers by
// integer ids, so Core stays unaware of any mode's playlist model, and the
// markers stay unaware of teams: whichever team a mode assigns to a marker
// supplies its own presentation (selection smoke, colors) at runtime.
//
// All three authored classes self-register in static registries because
// polyline shapes are not reliably discoverable through spatial queries.
//
// Authoring enables are script checkboxes, not World Editor's native
// Unsorted > Enabled flag: a probe on 2026-08-29 showed entities serialized
// with "Enabled 0" still spawn, register, and compile identically at runtime
// in source-data server runs, so the native flag cannot gate compilation.

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Typed container for the world's warm-up area definitions. Parent it directly beneath the Mil Slop world root.", color: "90 190 255 255", style: "box")]
class MS_WarmUpAreasGroupEntityClass : GenericEntityClass
{
}

class MS_WarmUpAreasGroupEntity : GenericEntity
{
	protected static ref array<MS_WarmUpAreasGroupEntity> s_aRegistered = {};

	void MS_WarmUpAreasGroupEntity(IEntitySource src, IEntity parent)
	{
		if (s_aRegistered.Find(this) == -1)
			s_aRegistered.Insert(this);
	}

	void ~MS_WarmUpAreasGroupEntity()
	{
		int index = s_aRegistered.Find(this);
		if (index != -1)
			s_aRegistered.Remove(index);
	}

	static int CollectRegisteredGroups(
		BaseWorld world,
		notnull array<MS_WarmUpAreasGroupEntity> outGroups)
	{
		outGroups.Clear();
		for (int index = s_aRegistered.Count() - 1; index >= 0; index--)
		{
			MS_WarmUpAreasGroupEntity group = s_aRegistered[index];
			if (!group || group.IsDeleted())
			{
				s_aRegistered.Remove(index);
				continue;
			}
			if (world && group.GetWorld() != world)
				continue;
			outGroups.Insert(group);
		}
		return outGroups.Count();
	}
}

// Converts a PolylineShapeEntity's authored local anchors to world space,
// dropping the analyser's synthetic closing anchor. Core cannot depend on
// RainbowVeil, so this mirrors RV_PolygonFootprint for warm-up shapes only.
class MS_PolygonFootprint
{
	protected static const float EPSILON = 0.0001;

	// Validate in XZ, as both geographic selection and spawning do. Translate
	// before accumulating area to retain precision at large world coordinates.
	static bool IsValid(notnull array<vector> points)
	{
		int count = points.Count();
		if (count < 3)
			return false;
		float twiceArea;
		vector origin = points[0];
		for (int index = 0; index < count; index++)
		{
			vector start = points[index];
			vector end = points[(index + 1) % count];
			if (vector.DistanceXZ(start, end) <= EPSILON)
				return false;
			twiceArea += CrossXZ(start - origin, end - origin);
			vector next = points[(index + 2) % count];
			vector incoming = end - start;
			vector outgoing = next - end;
			if (Math.AbsFloat(CrossXZ(incoming, outgoing)) <= EPSILON
				&& incoming[0] * outgoing[0] + incoming[2] * outgoing[2] < 0)
				return false;
			for (int other = index + 2; other < count; other++)
			{
				if (index == 0 && other == count - 1)
					continue;
				if (SegmentsIntersect(start, end, points[other], points[(other + 1) % count]))
					return false;
			}
		}
		return Math.AbsFloat(twiceArea) > EPSILON;
	}

	protected static float CrossXZ(vector first, vector second)
	{
		return first[0] * second[2] - first[2] * second[0];
	}

	protected static bool OnSegment(vector point, vector start, vector end)
	{
		return Math.AbsFloat(CrossXZ(end - start, point - start)) <= EPSILON
			&& point[0] >= Math.Min(start[0], end[0]) - EPSILON
			&& point[0] <= Math.Max(start[0], end[0]) + EPSILON
			&& point[2] >= Math.Min(start[2], end[2]) - EPSILON
			&& point[2] <= Math.Max(start[2], end[2]) + EPSILON;
	}

	protected static bool SegmentsIntersect(vector a, vector b, vector c, vector d)
	{
		float cSide = CrossXZ(b - a, c - a);
		float dSide = CrossXZ(b - a, d - a);
		float aSide = CrossXZ(d - c, a - c);
		float bSide = CrossXZ(d - c, b - c);
		if (((cSide > EPSILON && dSide < -EPSILON) || (cSide < -EPSILON && dSide > EPSILON))
			&& ((aSide > EPSILON && bSide < -EPSILON) || (aSide < -EPSILON && bSide > EPSILON)))
			return true;
		return OnSegment(a, c, d) || OnSegment(b, c, d)
			|| OnSegment(c, a, b) || OnSegment(d, a, b);
	}

	static bool GetWorldFootprint(
		PolylineShapeEntity shapeEntity,
		out array<vector> points)
	{
		if (!shapeEntity || !shapeEntity.IsClosed())
			return false;

		array<vector> relativePoints = {};
		shapeEntity.GetPointsPositions(relativePoints);
		if (!relativePoints || relativePoints.Count() < 3)
			return false;

		int pointCount = relativePoints.Count();
		if (pointCount > 3
			&& vector.Distance(
				relativePoints[0],
				relativePoints[pointCount - 1]
			) <= 0.001)
		{
			pointCount--;
		}

		points = {};
		vector worldTransform[4];
		shapeEntity.GetTransform(worldTransform);
		for (int i = 0; i < pointCount; i++)
			points.Insert(relativePoints[i].Multiply4(worldTransform));

		return points.Count() >= 3;
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Addressable warm-up staging area. The closed polygon is where players spawn; child geo markers are the assignable team-selection signal points. Without markers, teams are assigned automatically.", color: "235 235 235 255")]
class MS_WarmUpAreaDefEntityClass : PolylineShapeEntityClass
{
}

class MS_WarmUpAreaDefEntity : PolylineShapeEntity
{
	protected static ref array<MS_WarmUpAreaDefEntity> s_aRegistered = {};
	protected ref MS_ArenaContentSource m_ContentSource;

	[Attribute("1", UIWidgets.CheckBox, "Compile this warm-up area.", category: "Mil Slop/Warm-Up")]
	protected bool m_bAuthoringEnabled;

	[Attribute("0", UIWidgets.EditBox, "Positive world-unique warm-up area id. Playlists reference this number; zero is unset and fails compilation.", "0 100000 1", category: "Mil Slop/Warm-Up")]
	protected int m_iWarmupAreaId;

	[Attribute("0 0 0", UIWidgets.Coords, "Local-space fallback geographic sample used until a committed warm-up position exists. Ignored for markerless areas.", category: "Mil Slop/Warm-Up")]
	protected vector m_vFallbackSampleOffset;

	[Attribute("0.1", UIWidgets.EditBox, "Vertical offset above the resolved terrain surface.", "0 2 0.05", category: "Mil Slop/Warm-Up")]
	protected float m_fTerrainOffset;

	protected bool m_bPrefabInstance;

	void MS_WarmUpAreaDefEntity(IEntitySource src, IEntity parent)
	{
		if (s_aRegistered.Find(this) == -1)
			s_aRegistered.Insert(this);
		m_bPrefabInstance = MS_AreaPrefabGuard.IsPrefabInstance(this, src);
		m_ContentSource = MS_ArenaContentSource.CaptureEnabled(src, GetWorld());
	}

	void ~MS_WarmUpAreaDefEntity()
	{
		int index = s_aRegistered.Find(this);
		if (index != -1)
			s_aRegistered.Remove(index);
	}

	static int CollectRegisteredAreas(
		BaseWorld world,
		notnull array<MS_WarmUpAreaDefEntity> outAreas)
	{
		outAreas.Clear();
		for (int index = s_aRegistered.Count() - 1; index >= 0; index--)
		{
			MS_WarmUpAreaDefEntity area = s_aRegistered[index];
			if (!area || area.IsDeleted())
			{
				s_aRegistered.Remove(index);
				continue;
			}
			if (world && area.GetWorld() != world)
				continue;
			outAreas.Insert(area);
		}
		return outAreas.Count();
	}

	MS_ArenaAutoContentComponent GetAutoContentSettings()
	{
		return MS_ArenaAutoContentComponent.Cast(FindComponent(MS_ArenaAutoContentComponent));
	}

	bool AppendAutoContent(MS_ArenaContentDefinition definition, out string reason)
	{
		return MS_ArenaContentSource.AppendCaptured(m_ContentSource, this, definition, reason);
	}

	void RemoveContentOriginals(bool localOnly)
	{
		if (m_ContentSource)
			m_ContentSource.RemoveOriginals(GetWorld(), localOnly);
	}

	bool AreContentOriginalsRemoved()
	{
		return !m_ContentSource || m_ContentSource.CountRemainingOriginals(GetWorld()) == 0;
	}

	bool IsAuthoringEnabled()
	{
		return m_bAuthoringEnabled;
	}

	bool IsPrefabInstance()
	{
		return m_bPrefabInstance;
	}

	int GetWarmupAreaId()
	{
		return m_iWarmupAreaId;
	}

	bool GetWorldFootprint(out array<vector> points)
	{
		return MS_PolygonFootprint.GetWorldFootprint(this, points);
	}

	bool ContainsPosition(vector position)
	{
		array<vector> footprint;
		if (!GetWorldFootprint(footprint))
			return false;

		return Math2D.IsPointInPolygonXZ(footprint, position);
	}

	bool GetFallbackSamplePosition(out vector position)
	{
		BaseWorld world = GetWorld();
		array<vector> footprint;
		if (!world || !GetWorldFootprint(footprint))
		{
			position = GetOrigin();
			return false;
		}

		vector worldTransform[4];
		GetTransform(worldTransform);
		position = m_vFallbackSampleOffset.Multiply4(worldTransform);
		position[1] = world.GetSurfaceY(position[0], position[2])
			+ Math.Max(m_fTerrainOffset, 0);
		return Math2D.IsPointInPolygonXZ(footprint, position);
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Addressable warm-up team geo marker. A game mode assigns one of its teams to this point by id; the assigned team supplies all presentation.", color: "120 205 255 255", style: "box")]
class MS_WarmUpAreaTeamGeoMarkerEntityClass : GenericEntityClass
{
}

class MS_WarmUpAreaTeamGeoMarkerEntity : GenericEntity
{
	protected static ref array<MS_WarmUpAreaTeamGeoMarkerEntity> s_aRegistered = {};

	[Attribute("1", UIWidgets.CheckBox, "Compile this geo marker.", category: "Mil Slop/Warm-Up")]
	protected bool m_bAuthoringEnabled;

	[Attribute("0", UIWidgets.EditBox, "Positive geo marker id, unique within its warm-up area. Playlists assign teams to this number; zero is unset and fails compilation.", "0 100000 1", category: "Mil Slop/Warm-Up")]
	protected int m_iWarmupAreaTeamGeoId;

	void MS_WarmUpAreaTeamGeoMarkerEntity(IEntitySource src, IEntity parent)
	{
		if (s_aRegistered.Find(this) == -1)
			s_aRegistered.Insert(this);
	}

	void ~MS_WarmUpAreaTeamGeoMarkerEntity()
	{
		int index = s_aRegistered.Find(this);
		if (index != -1)
			s_aRegistered.Remove(index);
	}

	static int CollectRegisteredMarkers(
		BaseWorld world,
		notnull array<MS_WarmUpAreaTeamGeoMarkerEntity> outMarkers)
	{
		outMarkers.Clear();
		for (int index = s_aRegistered.Count() - 1; index >= 0; index--)
		{
			MS_WarmUpAreaTeamGeoMarkerEntity marker = s_aRegistered[index];
			if (!marker || marker.IsDeleted())
			{
				s_aRegistered.Remove(index);
				continue;
			}
			if (world && marker.GetWorld() != world)
				continue;
			outMarkers.Insert(marker);
		}
		return outMarkers.Count();
	}

	bool IsAuthoringEnabled()
	{
		return m_bAuthoringEnabled;
	}

	int GetWarmupAreaTeamGeoId()
	{
		return m_iWarmupAreaTeamGeoId;
	}

	vector GetSignalPosition()
	{
		return GetOrigin();
	}

	// The owning definition, resolved from the authoring parent chain. Null
	// when authored outside any warm-up area.
	MS_WarmUpAreaDefEntity FindOwningWarmupArea()
	{
		IEntity node = GetParent();
		while (node)
		{
			MS_WarmUpAreaDefEntity area = MS_WarmUpAreaDefEntity.Cast(node);
			if (area)
				return area;
			node = node.GetParent();
		}
		return null;
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		// The marker carries no team identity, so the gizmo is a fixed color.
		vector origin = GetOrigin();
		Shape markerArrow = Shape.CreateArrow(
			origin,
			origin + Vector(0, 10, 0),
			1,
			Color.ORANGE,
			ShapeFlags.ONCE | ShapeFlags.NOZBUFFER
		);
		super._WB_AfterWorldUpdate(timeSlice);
	}
#endif
}
