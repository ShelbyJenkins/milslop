// Shared course constraint for checkpoint and AI navigation markers.
class MS_RaceTrackMarkerEntityClass : GenericEntityClass {}

class MS_RaceTrackMarkerEntity : GenericEntity
{
	void MS_RaceTrackMarkerEntity(IEntitySource src, IEntity parent) { SetEventMask(EntityEvent.INIT); }

	MS_RaceTrackEntity GetTrack() { return MS_RaceTrackEntity.Cast(GetParent()); }

	override void EOnInit(IEntity owner)
	{
		if (!GetGame().InPlayMode()) return;
		// A reshaped course must carry child pads to the same constrained pose
		// seen in the editor before the spawn service reads their positions.
		vector snapped;
		if (!Project(GetOrigin(), snapped)) return;
		SetOrigin(snapped);
		Update();
	}

	protected bool Project(vector position, out vector snapped)
	{
		MS_RaceTrackEntity track = GetTrack();
		if (!track) return false;
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			MS_RacePreviewGeometry geometry = track.GetPreviewGeometry();
			float previewDistance;
			return MS_RacePathGeometry.Project(geometry.m_Points, geometry.m_Distances, position, previewDistance, snapped);
		}
#endif
		array<vector> points = {};
		array<float> distances = {};
		MS_RacePathGeometry.Read(track, points, distances);
		float distance;
		return MS_RacePathGeometry.Project(points, distances, position, distance, snapped);
	}

#ifdef WORKBENCH
	override void _WB_SetTransform(inout vector mat[4], IEntitySource src)
	{
		vector snapped;
		if (Project(mat[3], snapped)) mat[3] = snapped;
	}

	override void _WB_OnInit(inout vector mat[4], IEntitySource src)
	{
		vector snapped;
		if (Project(mat[3], snapped)) mat[3] = snapped;
	}

	void SnapSource(IEntitySource source)
	{
		MS_RaceTrackEntity track = GetTrack();
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!track || !api || api.UndoOrRedoIsRestoring()) return;
		IEntity parent = GetParent();
		vector local, snapped;
		source.Get("coords", local);
		if (!Project(parent.CoordToParent(local), snapped)) return;
		vector corrected = parent.CoordToLocal(snapped);
		if (vector.Distance(local, corrected) > 0.001)
			api.SetVariableValue(source, null, "coords", corrected.ToString(false));
		InvalidatePreview();
	}

	override bool _WB_OnKeyChanged(BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		if (key == "coords") SnapSource(_WB_GetEditorAPI().EntityToSource(this));
		InvalidatePreview();
		return false;
	}

	override void _WB_OnParentChange(IEntitySource src, IEntitySource prevParentSrc) { SnapSource(src); }
	override void _WB_OnCreate(IEntitySource src) { SnapSource(src); }
	override void _WB_GetBoundBox(inout vector min, inout vector max, IEntitySource src)
	{
		min = "-1 -1 -1";
		max = "1 1 1";
	}

	protected void InvalidatePreview() {}
	void DrawPreview() {}
#endif
}
