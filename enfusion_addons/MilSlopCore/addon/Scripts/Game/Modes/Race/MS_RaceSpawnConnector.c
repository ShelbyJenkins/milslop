#ifdef WORKBENCH
modded class MP_VehicleSpawnAreaEntityClass
{
	static override void _WB_OnCreate(WorldEditorAPI api, IEntitySource src)
	{
		super._WB_OnCreate(api, src);
		CreateRaceConnector(api, src);
	}

	static override void _WB_OnParentChange(WorldEditorAPI api, IEntitySource src, IEntitySource prevParentSrc)
	{
		super._WB_OnParentChange(api, src, prevParentSrc);
		CreateRaceConnector(api, src);
	}

	protected static void CreateRaceConnector(WorldEditorAPI api, IEntitySource src)
	{
		if (api.IsPrefabEditMode() || api.UndoOrRedoIsRestoring()) return;
		IEntitySource ancestor = src.GetParent();
		while (ancestor && !ancestor.GetClassName().ToType().IsInherited(MS_RaceTrackEntity)) ancestor = ancestor.GetParent();
		if (!ancestor) return;
		for (int i = 0; i < src.GetNumChildren(); i++)
			if (src.GetChild(i).GetClassName().ToType().IsInherited(MS_RaceSpawnConnectorEntity)) return;
		IEntitySource connector = api.CreateEntity("MS_RaceSpawnConnectorEntity", "", src.GetLayerID(), src, vector.Zero, vector.Zero);
		if (connector) api.CreateComponent(connector, "Hierarchy");
	}
}
#endif

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Created with a race spawn area. Drag along the course to choose where AI drivers join their navigation route.", color: "255 140 0 255", style: "diamond", insertable: false)]
class MS_RaceSpawnConnectorEntityClass : MS_RaceTrackMarkerEntityClass {}

class MS_RaceSpawnConnectorEntity : MS_RaceTrackMarkerEntity
{
	[Attribute("0", UIWidgets.CheckBox, "Steer straight from the spawn position to this point using the next Direct navigation marker's throttle or speed.", category: "Race/AI Navigation")]
	bool m_bDirectConnection;

	bool UsesWaterConnection(vector destination)
	{
		MP_VehicleSpawnAreaEntity area = MP_VehicleSpawnAreaEntity.Cast(GetParent());
		return area && area.UsesWaterAt(destination);
	}

	static bool Validate(IEntity area, int checkpoint, out string reason)
	{
		if (!MP_VehicleSpawnAreaEntity.Cast(area)) return true;
		int count;
		for (IEntity child = area.GetChildren(); child; child = child.GetSibling())
			if (MS_RaceSpawnConnectorEntity.Cast(child)) count++;
		if (checkpoint == 0 && count == 0) return true;
		vector point;
		float distance;
		if (count == 1 && Find(area).Resolve(point, distance)) return true;
		reason = "race spawn area requires one course connector: " + area.GetName();
		return false;
	}

	static bool Reached(vector point, vector from, vector to)
	{
		point[1] = 0;
		from[1] = 0;
		to[1] = 0;
		vector move = to - from;
		float fraction;
		if (move.LengthSq() > 0.000001) fraction = Math.Clamp(vector.Dot(point - from, move) / move.LengthSq(), 0, 1);
		return vector.DistanceSq(point, from + move * fraction) <= 15 * 15;
	}

	static MS_RaceSpawnConnectorEntity Find(IEntity area)
	{
		if (!MP_VehicleSpawnAreaEntity.Cast(area)) return null;
		for (IEntity child = area.GetChildren(); child; child = child.GetSibling())
		{
			MS_RaceSpawnConnectorEntity connector = MS_RaceSpawnConnectorEntity.Cast(child);
			if (connector) return connector;
		}
		return null;
	}

	override MS_RaceTrackEntity GetTrack()
	{
		IEntity ancestor = GetParent();
		while (ancestor && !MS_RaceTrackEntity.Cast(ancestor)) ancestor = ancestor.GetParent();
		return MS_RaceTrackEntity.Cast(ancestor);
	}

	bool Resolve(out vector point, out float distance)
	{
		return ProjectConnection(GetOrigin(), point, distance);
	}

	// A vehicle placed past the connection, where its spawn area covers the course, is already on it.
	bool StartsPast(vector position, float connectionDistance)
	{
		vector point;
		float distance;
		return ProjectConnection(position, point, distance) && distance >= connectionDistance
			&& MP_VehicleSpawnAreaEntity.Cast(GetParent()).OutlineContains(point);
	}

	override protected bool Project(vector position, out vector snapped)
	{
		float distance;
		return ProjectConnection(position, snapped, distance);
	}

	protected bool ProjectConnection(vector position, out vector snapped, out float distance)
	{
		MS_RaceTrackEntity track = GetTrack();
		if (!track || !MP_VehicleSpawnAreaEntity.Cast(GetParent())) return false;
		array<vector> points = {};
		array<float> distances = {};
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			MS_RacePreviewGeometry geometry = track.GetPreviewGeometry();
			points = geometry.m_Points;
			distances = geometry.m_Distances;
		}
		else
#endif
			MS_RacePathGeometry.Read(track, points, distances);
		if (points.Count() < 2) return false;
		MS_RaceCheckpointEntity checkpoint;
		for (IEntity ancestor = GetParent(); ancestor && ancestor != track; ancestor = ancestor.GetParent())
		{
			checkpoint = MS_RaceCheckpointEntity.Cast(ancestor);
			if (checkpoint) break;
		}
		int number;
		float minimum;
		float maximum = distances[distances.Count() - 1];
		vector ignored;
		if (checkpoint)
		{
			number = checkpoint.m_iCheckpoint;
			MS_RacePathGeometry.Project(points, distances, checkpoint.GetOrigin(), minimum, ignored);
		}
		for (IEntity child = track.GetChildren(); child; child = child.GetSibling())
		{
			MS_RaceCheckpointEntity next = MS_RaceCheckpointEntity.Cast(child);
			if (!next || (next.m_eType != MS_ERaceCheckpoint.FINISH && next.m_iCheckpoint != number + 1)) continue;
			float end;
			if (MS_RacePathGeometry.Project(points, distances, next.GetOrigin(), end, ignored) && end >= minimum)
				maximum = Math.Min(maximum, end);
		}
		return MS_RacePathGeometry.Project(points, distances, position, distance, snapped, minimum, maximum);
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		MS_RaceTrackEntity track = GetTrack();
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(this);
		if (!track || !source || !api.IsEntityVisible(source)) return;
		vector local, point;
		float distance;
		source.Get("coords", local);
		if (!ProjectConnection(GetParent().CoordToParent(local), point, distance)) return;
		if (vector.DistanceSq(GetOrigin(), point) > 0.000001)
		{
			SetOrigin(point);
			Update();
		}
		int color = 0xFFFF8C00;
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		Shape.CreateSphere(color, flags | ShapeFlags.WIREFRAME, point, 1);
		if (!api.IsEntitySelected(source) && !api.IsEntitySelected(api.EntityToSource(GetParent())) && !track.IsCourseSelected()) return;
		Shape.CreateLine(color, flags, GetParent().GetOrigin(), point, 2);
		track.DrawPreviewLabel("Spawn connection | " + track.FormatPreviewDistance(distance), point, color);
	}
#endif
}
