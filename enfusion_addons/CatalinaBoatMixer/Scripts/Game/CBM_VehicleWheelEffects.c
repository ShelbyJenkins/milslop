modded class SCR_VehicleDustPerWheel
{
	void SCR_VehicleDustPerWheel(IEntityComponentSource src, IEntity ent, IEntity parent)
	{
		// Apply after the native component and world have finished loading.
		if (!SCR_Global.IsEditMode())
			GetGame().GetCallqueue().CallLater(CBM_ConfigureTerrainTracks, 1);
	}

	protected void CBM_ConfigureTerrainTracks()
	{
		GenericWorldEntity world = GetGame().GetWorldEntity();
		if (!world || world.GetTerrain(0, 0))
			return;

		// Native wheel tracks dereference the first terrain even on an ordinary collision floor.
		EnableSlidingTrack(false);
		EnableStaticTrack(false);
	}

	override protected void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(CBM_ConfigureTerrainTracks);
		super.OnDelete(owner);
	}
}
