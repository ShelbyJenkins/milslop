// Workbench-native play-zone authoring entities.
//
// Circle entities use the trigger sphere's ordinary move and radius handles.
// Polygon entities use Workbench's Vector Tool (V) for direct vertex editing.
// Both are converted once at game-mode startup into the same pure geometry
// objects used by every RainbowVeil consumer.

[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "Draggable horizontal play-zone circle with a Workbench radius handle.", color: "180 80 255 255")]
class RV_ZoneCircleEntityClass : BaseGameTriggerEntityClass
{
}

class RV_ZoneCircleEntity : BaseGameTriggerEntity
{
	bool BuildShape(out RV_ZoneCircle circle)
	{
		circle = new RV_ZoneCircle();
		circle.Configure(GetOrigin(), GetSphereRadius());
		return circle.IsValid();
	}
}

[EntityEditorProps(visible: false)]
class RV_ZonePolylineEntityClass : PolylineShapeEntityClass
{
}

// Shared authoring contract; the concrete entity type decides the geometry.
// Settings and identity belong to this entity for both closed and straight zones.
class RV_ZonePolylineEntity : PolylineShapeEntity
{
	// A consuming world may ship its static curtain paths with its arena data.
	string GetCurtainGeometry() { return ""; }
	bool IsStraightWall() { return false; }
	// An open line whose walls stand Half Width either side of it.
	bool IsPath() { return false; }

#ifdef WORKBENCH
	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		if (!IsStraightWall() || (key != "coords" && key != "angles" && key != "scale" && key != "Points" && key != "Position"))
			return super._WB_OnKeyChanged(src, key, ownerContainers, parent);
		// Anchor edits move the path origin with the wall in the same undo action.
		IEntity child = GetChildren();
		while (child)
		{
			// AlignSource can recreate the child while updating its authored transform.
			IEntity sibling = child.GetSibling();
			RV_StraightWallPathEntity path = RV_StraightWallPathEntity.Cast(child);
			if (path) path.AlignSource(_WB_GetEditorAPI().EntityToSource(path));
			child = sibling;
		}
		return super._WB_OnKeyChanged(src, key, ownerContainers, parent);
	}
#endif

	bool BuildZoneShape(out RV_ZoneShape shape)
	{
		shape = null;
		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		string failure;
		if (!BuildGeometryDescriptor(descriptor, failure))
			return false;
		return RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, shape, failure);
	}

	bool BuildGeometryDescriptor(notnull RV_CompiledVeilDescriptor descriptor, out string failure)
	{
		failure = "";
		if (!IsStraightWall())
		{
			if (!GetBoundFootprint(descriptor.m_aBoundControlPoints, failure))
				return false;
			// Validate the authored outline before rounding can cut away a
			// crossing.
			RV_ZonePolygon controlPolygon = new RV_ZonePolygon();
			controlPolygon.Configure(descriptor.m_aBoundControlPoints);
			if (!controlPolygon.IsValid())
			{
				failure = "control_polygon_invalid";
				if (IsPath())
					failure = "path_corridor_overlaps_itself";
				return false;
			}
			descriptor.m_fCornerRoundness = GetCornerRoundness();
			return true;
		}

		if (!RV_PolygonFootprint.GetOpenLine(this, descriptor.m_aLinePoints))
		{
			failure = "straight_wall_needs_two_distinct_open_points";
			return false;
		}
		RV_StraightWallConfigurationComponent settings = RV_StraightWallConfigurationComponent.Cast(
			FindComponent(RV_StraightWallConfigurationComponent));
		if (!settings || settings.GetRGBCycleDistance() <= 0)
		{
			failure = "straight_wall_settings_missing_or_rgb_distance_not_positive";
			return false;
		}
		descriptor.m_eShapeKind = RV_EVeilShapeKind.STRAIGHT_WALL;
		descriptor.m_bLineInsideIsLeft = settings.InsideIsLeft();
		descriptor.m_fRGBCycleDistance = settings.GetRGBCycleDistance();
		GetWorld().GetBoundBox(descriptor.m_vWorldMinimum, descriptor.m_vWorldMaximum);
		vector extent = descriptor.m_vWorldMaximum - descriptor.m_vWorldMinimum;
		if (extent[0] <= 0 || extent[2] <= 0)
		{
			failure = "straight_wall_world_bounds_unavailable";
			return false;
		}
		if (settings.GetExtendToSkybox())
			descriptor.m_fAbsoluteTopY = Math.Max(10000, descriptor.m_vWorldMaximum[1]);
		descriptor.ResolveWorldWallLength();
		return true;
	}

	// The veil compiler rounds line cuts with the zone's own roundness.
	float GetCornerRoundness()
	{
		RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(
			FindComponent(RV_ZoneConfigurationComponent));
		if (configuration)
			return configuration.GetCornerRoundness();
		return 0;
	}

	// The closed outline the walls follow: the authored polygon, or a path's corridor.
	bool GetBoundFootprint(out array<vector> points, out string failure)
	{
		failure = "";
		points = {};
		if (!IsPath())
		{
			if (RV_PolygonFootprint.GetWorldFootprint(this, points))
				return true;
			failure = "zone_footprint_unavailable";
			return false;
		}

		array<vector> line;
		bool closed;
		if (!RV_PolygonFootprint.GetWorldAnchors(this, line, closed) || closed)
		{
			failure = "path_needs_an_open_line";
			return false;
		}
		RV_PathZoneConfigurationComponent settings = RV_PathZoneConfigurationComponent.Cast(
			FindComponent(RV_PathZoneConfigurationComponent));
		if (!settings)
		{
			failure = "path_settings_missing";
			return false;
		}
		if (!RV_PathCorridor.Build(line, settings.GetHalfWidth(), settings.GetMinimumHalfWidth(),
			settings.GetMinimumOuterWallOffset(), points, failure))
			return false;

		IEntity child = GetChildren();
		while (child)
		{
			RV_PathBayEntity bay = RV_PathBayEntity.Cast(child);
			if (bay && !RV_PathCorridor.AddBay(points, line, bay.GetOrigin(), bay.GetHalfWidth(), failure))
			{
				failure = string.Format("%1:world=%2", failure, bay.GetOrigin());
				return false;
			}
			child = child.GetSibling();
		}
		return true;
	}

	// Everything besides the line that shapes a path's walls, for a preview to
	// compare with what it last drew.
	void AppendPathInputs(notnull array<vector> inputs)
	{
		RV_PathZoneConfigurationComponent settings = RV_PathZoneConfigurationComponent.Cast(
			FindComponent(RV_PathZoneConfigurationComponent));
		if (!settings)
			return;
		inputs.Insert(Vector(settings.GetHalfWidth(), settings.GetMinimumHalfWidth(), GetCornerRoundness()));
		inputs.Insert(Vector(settings.GetOuterWallOffset(), settings.GetMinimumOuterWallOffset(), 0));
		IEntity child = GetChildren();
		while (child)
		{
			RV_PathBayEntity bay = RV_PathBayEntity.Cast(child);
			if (bay)
			{
				inputs.Insert(bay.GetOrigin());
				inputs.Insert(Vector(bay.GetHalfWidth(), 0, 0));
			}
			child = child.GetSibling();
		}
	}

#ifdef WORKBENCH
	// The walls of a long line and their load check take a second or two, so
	// the preview waits until an edit has rested this many seconds.
	protected static const float PATH_PREVIEW_WAIT = 0.3;
	protected ref array<vector> m_aPathPreviewInputs = {};
	protected ref array<ref Shape> m_aPathPreviewLines = {};
	protected ref array<ref DebugText> m_aPathPreviewRefusal = {};
	protected float m_fPathPreviewWait;

	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		if (IsPath())
			return EEntityFrameUpdateSpecs.CALL_ALWAYS;
		return super._WB_GetAfterWorldUpdateSpecs(src);
	}

	// Workbench draws only a path's line, so draw both its walls too, as the
	// game builds them. The outer wall appears only once the zone passes the
	// game's load check with its own settings; a refusal is named on screen
	// and marked where its reason places it.
	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		super._WB_AfterWorldUpdate(timeSlice);
		if (!IsPath())
			return;
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source;
		if (api)
			source = api.EntityToSource(this);
		if (!source || !api.IsEntityVisible(source))
		{
			m_aPathPreviewInputs.Clear();
			m_aPathPreviewLines.Clear();
			m_aPathPreviewRefusal.Clear();
			return;
		}

		array<vector> inputs = {};
		GetPointsPositions(inputs);
		vector transform[4];
		GetWorldTransform(transform);
		for (int row = 0; row < 4; row++)
			inputs.Insert(transform[row]);
		AppendPathInputs(inputs);
		inputs.Insert(Vector(IsClosed(), 0, 0));
		bool changed = inputs.Count() != m_aPathPreviewInputs.Count();
		for (int input = 0; !changed && input < inputs.Count(); input++)
			changed = inputs[input] != m_aPathPreviewInputs[input];
		if (changed)
		{
			m_aPathPreviewInputs.Copy(inputs);
			m_fPathPreviewWait = PATH_PREVIEW_WAIT;
			return;
		}
		if (m_fPathPreviewWait <= 0)
			return;
		m_fPathPreviewWait -= timeSlice;
		if (m_fPathPreviewWait > 0)
			return;
		m_aPathPreviewLines.Clear();
		m_aPathPreviewRefusal.Clear();

		string failure;
		if (DrawPathPreview(failure))
			return;
		PrintFormat("RV_AUTHORING event=path_rejected entity=%1 reason=%2", GetName(), failure, level: LogLevel.WARNING);
		string refusal = string.Format("%1 path rejected: %2", GetName(), failure);
		m_aPathPreviewRefusal.Insert(DebugTextScreenSpace.Create(GetWorld(), refusal, DebugTextFlags.FACE_CAMERA, 16, 120, 16,
			0xFFFF5050, 0xD0000000));

		// A reason places itself as world=<x,y,z>.
		int start = failure.IndexOf("world=<");
		if (start < 0)
			return;
		string place = failure.Substring(start + 7, failure.Length() - start - 7);
		int length = place.IndexOf(">");
		if (length < 0)
			return;
		place = place.Substring(0, length);
		place.Replace(",", " ");
		vector spot = place.ToVector();
		spot[1] = GetWorld().GetSurfaceY(spot[0], spot[2]);
		m_aPathPreviewLines.Insert(Shape.CreateSphere(0xFFFF5050, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.WIREFRAME,
			spot, 3));
		m_aPathPreviewRefusal.Insert(DebugTextWorldSpace.Create(GetWorld(), refusal,
			DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA, spot[0], spot[1] + 4, spot[2], 14, 0xFFFF5050, 0xD0000000));
	}

	// Draws the walls that build. False gives the reason the game refuses the zone.
	protected bool DrawPathPreview(out string failure)
	{
		RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(
			FindComponent(RV_ZoneConfigurationComponent));
		if (!configuration)
		{
			failure = "missing_configuration";
			return false;
		}
		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		RV_ZoneShape shape;
		if (!BuildGeometryDescriptor(descriptor, failure) || !RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, shape, failure))
			return false;
		shape.BeginQuery();
		array<vector> segments = {};
		shape.GetStraightBoundarySegments(segments);
		RV_LoopIndexCache loops = new RV_LoopIndexCache();
		array<vector> wall = loops.GetBoundaryLoop(segments);
		if (wall)
			DrawPathPreviewLoop(wall, 0xFFFF9B46);
		RV_CurtainLayoutResult layout;
		if (!RV_CurtainLayoutResolver.ValidateAuthoredShape(configuration, shape, layout, failure))
			return false;
		DrawPathPreviewLoop(layout.OuterLoop, 0xFFFF4646);
		return true;
	}

	protected void DrawPathPreviewLoop(notnull array<vector> loop, int color)
	{
		// Native line strips take fixed arrays; adjacent batches share their endpoint.
		BaseWorld world = GetWorld();
		int total = loop.Count() + 1;
		vector points[256];
		for (int start = 0; start < total - 1; start += 255)
		{
			int count = Math.Min(256, total - start);
			for (int i = 0; i < count; i++)
			{
				vector point = loop[(start + i) % loop.Count()];
				point[1] = world.GetSurfaceY(point[0], point[2]) + 0.5;
				points[i] = point;
			}
			m_aPathPreviewLines.Insert(Shape.CreateLines(color, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER, points, count));
		}
	}
#endif
}

[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "Closed play-zone polygon edited directly with Workbench's Vector Tool.", color: "180 80 255 255")]
class RV_ZonePolygonEntityClass : RV_ZonePolylineEntityClass {}

class RV_ZonePolygonEntity : RV_ZonePolylineEntity
{
}

[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "World-spanning straight wall. Two open points set its position and heading; there is no enclosing polygon.", color: "255 120 200 255")]
class RV_ZoneStraightEntityClass : RV_ZonePolylineEntityClass {}

class RV_ZoneStraightEntity : RV_ZonePolylineEntity
{
	override bool IsStraightWall() { return true; }
}
