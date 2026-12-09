[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "Extra ground beside a path zone. Place it beneath the path zone and move it to where the space is wanted: the zone grows a strip from the nearest point of its line to here, Half Width either side and Half Width past it.", color: "255 155 70 255", style: "box")]
class RV_PathBayEntityClass : GenericEntityClass
{
}

class RV_PathBayEntity : GenericEntity
{
	protected static ref array<RV_PathBayEntity> s_aBays = {};

	[Attribute("10", UIWidgets.EditBox, "Distance in metres from the bay to each side of its strip, and how far the strip reaches past the bay.", "1 1000 1", category: "RainbowVeil/Path")]
	protected float m_fHalfWidth;

	void RV_PathBayEntity(IEntitySource src, IEntity parent)
	{
		s_aBays.Insert(this);
	}

	void ~RV_PathBayEntity()
	{
		s_aBays.RemoveItem(this);
	}

	float GetHalfWidth() { return m_fHalfWidth; }

	// Only the path zone directly above a bay builds it.
	bool IsBeneathPathZone()
	{
		RV_ZonePolylineEntity zone = RV_ZonePolylineEntity.Cast(GetParent());
		return zone && zone.IsPath();
	}

	// A bay anywhere else adds no ground, so it stops the zones compiling.
	// Beneath a zone the caller does not use it stays unchecked, like the
	// rest of that zone.
	static bool ValidatePlacement(BaseWorld world, notnull array<IEntity> zoneOwners, out string failure)
	{
		foreach (RV_PathBayEntity bay : s_aBays)
		{
			if (!bay || bay.IsDeleted() || bay.GetWorld() != world || bay.IsBeneathPathZone())
				continue;
			IEntity zone = RV_ZoneAuthoringCompiler.FindNearestZoneAncestor(bay.GetParent());
			if (zone && !zoneOwners.Contains(zone))
				continue;
			failure = string.Format("path_bay_not_beneath_a_path_zone:world=%1", bay.GetOrigin());
			return false;
		}
		return true;
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }

	// A misplaced bay says so where the author is looking, before a load refuses it.
	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(this);
		if (IsBeneathPathZone() || !source || !api.IsEntityVisible(source))
			return;
		vector position = GetOrigin();
		DebugTextWorldSpace.Create(GetWorld(), "Path bay refused: place it directly beneath a path zone",
			DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA, position[0], position[1] + 2, position[2], 14,
			0xFFFF5050, 0xD0000000);
	}
#endif
}
