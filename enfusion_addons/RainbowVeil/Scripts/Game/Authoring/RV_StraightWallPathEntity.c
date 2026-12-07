[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "Straight movement path. Rotate to aim it; drag its child points along the line. The farthest point is the finish. Beneath a path zone it starts at the line's first point and moves a wall that spans the zone. Labels appear when this path is selected.", color: "60 220 255 255", style: "box")]
class RV_StraightWallPathEntityClass : GenericEntityClass
{
#ifdef WORKBENCH
	static override bool _WB_CanTranslate(WorldEditorAPI api, IEntitySource src) { return false; }
	static override bool _WB_CanScale(WorldEditorAPI api, IEntitySource src) { return false; }
#endif
}

class RV_StraightWallPathEntity : GenericEntity
{
	[Attribute("", UIWidgets.EditBox, "Zone ID of the path arena that runs this separately placed straight wall. Move the wall prefab to set its start and rotate its movement path to aim travel. Leave empty to use the parent zone.", category: "Wall Movement")]
	protected string m_sPathZoneId;

	string GetPathZoneId() { return m_sPathZoneId; }

	[Attribute("0", UIWidgets.EditBox, "Seconds to wait after TriggerStraightWallMovement before following the points.", "0 86400 0.1", category: "Wall Movement")]
	protected float m_fStartDelaySeconds;

	[Attribute("1", UIWidgets.ComboBox, "Collider-free wall surfaces move every 1, 2 or 4 local frames. The logical boundary still follows every frame. Native blocking walls retain their bounded updates.", "", ParamEnumArray.FromEnum(RV_EStraightWallVisualCadence), category: "Wall Movement")]
	protected RV_EStraightWallVisualCadence m_eVisualCadence;

	[Attribute("1", UIWidgets.ComboBox, "Smoke, plasma, shadow roof, probes and containment move every 1, 2 or 4 local frames, independently of wall surfaces.", "", ParamEnumArray.FromEnum(RV_EStraightWallVisualCadence), category: "Wall Movement")]
	protected RV_EStraightWallVisualCadence m_eEffectsCadence;

	vector GetWallCentre()
	{
		IEntity parent = GetParent();
		while (parent)
		{
			RV_ZonePolylineEntity zone = RV_ZonePolylineEntity.Cast(parent);
#ifdef WORKBENCH
			// Property callbacks run before the native polyline refreshes its points.
			if (zone && (zone.IsStraightWall() || zone.IsPath()) && !GetGame().InPlayMode())
			{
				IEntitySource source = _WB_GetEditorAPI().EntityToSource(zone);
				BaseContainerList anchors;
				if (source) anchors = source.GetObjectArray("Points");
				if (anchors && anchors.Count() >= 2 && (zone.IsPath() || anchors.Count() == 2))
				{
					vector first, second;
					anchors.Get(0).Get("Position", first);
					second = first;
					if (!zone.IsPath()) anchors.Get(1).Get("Position", second);
					return zone.CoordToParent((first + second) * 0.5);
				}
			}
#endif
			array<vector> points = {};
			bool closed;
			// A path zone's wall starts at the first point of its line.
			if (zone && zone.IsPath() && RV_PolygonFootprint.GetWorldAnchors(zone, points, closed) && !points.IsEmpty())
				return points[0];
			if (zone && zone.IsStraightWall() && RV_PolygonFootprint.GetOpenLine(zone, points))
				return (points[0] + points[1]) * 0.5;
			parent = parent.GetParent();
		}
		return GetOrigin();
	}

	// Cover the corridor throughout the sweep, including travel oblique to the wall.
	bool CompileZoneWall(notnull array<vector> outline, float margin, out RV_CompiledVeilDescriptor wall, out string failure)
	{
		wall = new RV_CompiledVeilDescriptor();
		wall.m_eShapeKind = RV_EVeilShapeKind.STRAIGHT_WALL;
		wall.m_bInsideZone = true;
		vector transform[4];
		GetWorldTransform(transform);
		vector across = Vector(transform[2][2], 0, -transform[2][0]);
		float sideways;
		if (!m_sPathZoneId.IsEmpty())
		{
			RV_ZonePolylineEntity source = RV_ZonePolylineEntity.Cast(RV_ZoneAuthoringCompiler.FindNearestZoneAncestor(GetParent()));
			if (!source || !source.IsStraightWall())
			{
				failure = "linked_movement_path_requires_straight_wall";
				return false;
			}
			if (!source.BuildGeometryDescriptor(wall, failure) || !CompileMovement(wall, failure)) return false;
			across = wall.m_aLinePoints[1] - wall.m_aLinePoints[0];
			across[1] = 0;
			across.Normalize();
			sideways = vector.Dot(wall.GetTravelOffset(), across);
		}
		float first = -margin;
		float last = margin;
		foreach (vector point : outline)
		{
			float along = vector.Dot(point - transform[3], across);
			first = Math.Min(first, along - Math.Max(0, sideways) - margin);
			last = Math.Max(last, along - Math.Min(0, sideways) + margin);
		}
		wall.m_aLinePoints = {transform[3] + across * first, transform[3] + across * last};
		wall.m_fWorldWallHalfLength = (last - first) * 0.5;
		return wall.HasMotion() || CompileMovement(wall, failure);
	}

	bool CompileMovement(notnull RV_CompiledVeilDescriptor descriptor, out string failure)
	{
		failure = "";
		vector transform[4];
		GetWorldTransform(transform);
		if (Math.AbsFloat(transform[2][1]) > 0.001 || Math.AbsFloat(transform[2].Length() - 1) > 0.001
			|| vector.Distance(GetOrigin(), GetWallCentre()) > 0.02)
		{
			failure = "straight_wall_path_must_be_horizontal_unscaled_and_start_at_wall_centre";
			return false;
		}
		int starts;
		IEntity child = GetChildren();
		while (child)
		{
			RV_StraightWallPointEntity marker = RV_StraightWallPointEntity.Cast(child);
			if (marker)
			{
				RV_StraightWallPointComponent behavior = marker.GetBehavior();
				vector local = CoordToLocal(marker.GetOrigin());
				if (!behavior || Math.AbsFloat(local[0]) > 0.02 || Math.AbsFloat(local[1]) > 0.02 || local[2] < -0.001)
				{
					failure = "straight_wall_point_missing_behavior_or_off_path";
					return false;
				}
				if (marker.IsStartPoint())
				{
					if (Math.AbsFloat(local[2]) > 0.001)
					{
						failure = "straight_wall_start_point_must_be_at_path_origin";
						return false;
					}
					starts++;
				}
				RV_StraightWallMovementPoint point = new RV_StraightWallMovementPoint();
				point.m_fDistance = Math.Max(0, local[2]);
				point.m_fSpeedMetresPerSecond = behavior.GetSpeedMetresPerSecond();
				point.m_eTransition = behavior.GetTransition();
				int index = descriptor.m_aMovementPoints.Count();
				while (index > 0 && descriptor.m_aMovementPoints[index - 1].m_fDistance > point.m_fDistance) index--;
				descriptor.m_aMovementPoints.InsertAt(point, index);
			}
			child = child.GetSibling();
		}
		if (starts != 1 || descriptor.m_aMovementPoints.Count() < 2 || descriptor.m_aMovementPoints[0].m_fDistance > 0.001)
		{
			failure = "straight_wall_path_requires_one_start_and_at_least_one_movement_point";
			return false;
		}
		float length = descriptor.m_aMovementPoints[descriptor.m_aMovementPoints.Count() - 1].m_fDistance;
		vector offset = transform[2] * length;
		offset[1] = 0;
		vector inward;
		RV_VeilGeometry.ComputeLineInwardNormal(descriptor.m_aLinePoints[0], descriptor.m_aLinePoints[1],
			descriptor.m_bLineInsideIsLeft, inward);
		descriptor.m_StraightTravel = new RV_StraightWallTravel(GetWallCentre(), GetWallCentre() + offset, inward);
		descriptor.m_Motion.m_fStartDelaySeconds = m_fStartDelaySeconds;
		descriptor.m_Motion.m_eVisualCadence = m_eVisualCadence;
		descriptor.m_Motion.m_eEffectsCadence = m_eEffectsCadence;
		float speed;
		return RV_StraightWallPath.ResolveSpeed(descriptor, descriptor.m_Motion, speed, failure);
	}

#ifdef WORKBENCH
	override void _WB_SetTransform(inout vector mat[4], IEntitySource src)
	{
		vector forward = mat[2];
		forward[1] = 0;
		if (forward.LengthSq() < 0.0001) forward = "0 0 1";
		forward.Normalize();
		mat[0] = Vector(forward[2], 0, -forward[0]);
		mat[1] = vector.Up;
		mat[2] = forward;
		mat[3] = GetWallCentre();
	}

	void AlignSource(IEntitySource src)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!src || !GetParent() || api.UndoOrRedoIsRestoring()) return;
		vector local = GetParent().CoordToLocal(GetWallCentre());
		vector coords;
		src.Get("coords", coords);
		if (vector.Distance(coords, local) > 0.001)
			api.SetVariableValue(src, null, "coords", local.ToString(false));
		vector angles;
		src.Get("angles", angles);
		if (Math.AbsFloat(angles[0]) > 0.001 || Math.AbsFloat(angles[2]) > 0.001)
			api.SetVariableValue(src, null, "angles", Vector(0, angles[1], 0).ToString(false));
		float scale;
		src.Get("scale", scale);
		if (Math.AbsFloat(scale - 1) > 0.001) api.SetVariableValue(src, null, "scale", "1");
	}

	override void _WB_OnCreate(IEntitySource src) { AlignSource(src); }
	override void _WB_OnParentChange(IEntitySource src, IEntitySource prevParentSrc) { AlignSource(src); }
	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		if (key == "coords" || key == "angles" || key == "scale") AlignSource(_WB_GetEditorAPI().EntityToSource(this));
		return false;
	}

	float GetPreviewLength()
	{
		float length;
		IEntity child = GetChildren();
		while (child)
		{
			if (RV_StraightWallPointEntity.Cast(child))
			{
				vector local = CoordToLocal(child.GetOrigin());
				length = Math.Max(length, local[2]);
			}
			child = child.GetSibling();
		}
		return Math.Max(1, length);
	}

	RV_StraightWallSchedule GetPreviewSchedule(out bool valid, out float startDelay)
	{
		valid = false;
		startDelay = m_fStartDelaySeconds;
		RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
		descriptor.m_eShapeKind = RV_EVeilShapeKind.STRAIGHT_WALL;
		IEntity owner = GetParent();
		while (owner && !RV_ZonePolylineEntity.Cast(owner)) owner = owner.GetParent();
		RV_ZonePolylineEntity zone = RV_ZonePolylineEntity.Cast(owner);
		if (!zone)
			return null;
		string failure;
		bool compiled;
		// Timing needs no wall length, so a path zone's outline is not built here.
		array<vector> outline = {};
		if (zone.IsPath() || !m_sPathZoneId.IsEmpty())
			compiled = CompileZoneWall(outline, 1, descriptor, failure);
		else
			compiled = RV_PolygonFootprint.GetOpenLine(zone, descriptor.m_aLinePoints) && CompileMovement(descriptor, failure);
		if (!compiled || !descriptor.m_Motion.IsValid(failure))
			return null;
		RV_StraightWallSchedule schedule;
		RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(owner.FindComponent(RV_ZoneConfigurationComponent));
		bool frameMotion;
		valid = RV_VeilMotionComponent.ResolveMotion(descriptor, configuration, schedule, frameMotion, failure);
		return schedule;
	}

	override void _WB_GetBoundBox(inout vector min, inout vector max, IEntitySource src)
	{
		min = "-1 -1 -1";
		max = Vector(1, 1, GetPreviewLength());
	}

	// These handles have no render mesh; native visibility culling drops them
	// when another entity is selected. Respect editor visibility explicitly.
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }
	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(this);
		if (!source || !api.IsEntityVisible(source)) return;
		float length = GetPreviewLength();
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		Shape.CreateLine(0xFF3CDCFF, flags, GetOrigin(), CoordToParent(Vector(0, 0, length)), 4);
		Shape.CreateArrow(CoordToParent(Vector(0, 0, Math.Max(0, length - 5))), CoordToParent(Vector(0, 0, length)), 1, 0xFF3CDCFF, flags);
		if (!api.IsEntitySelected(source)) return;
		bool valid;
		float startDelay;
		RV_StraightWallSchedule schedule = GetPreviewSchedule(valid, startDelay);
		IEntity child = GetChildren();
		while (child)
		{
			RV_StraightWallPointEntity point = RV_StraightWallPointEntity.Cast(child);
			if (point) point.DrawPreviewLabel(this, schedule, startDelay, valid);
			child = child.GetSibling();
		}
	}
#endif
}
