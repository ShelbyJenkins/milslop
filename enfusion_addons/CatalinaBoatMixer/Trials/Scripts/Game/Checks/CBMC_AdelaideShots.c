#ifdef CBM_DEVELOPMENT
modded class CBMC_ShotsCheck
{
	override protected void Begin()
	{
		super.Begin();
		if (!m_Camera || m_Prefab != "{ADE1A1DE00000020}Prefabs/Vehicles/Boats/HMAS_Adelaide/CBM_HMASAdelaide.et") return;
		m_aStations.Insert("fore_well");
		m_aStations.Insert("fore_elevator");
		vector angles = m_Boat.GetAngles();
		Case("afloat_attitude", Math.AbsFloat(angles[0]) < 3 && Math.AbsFloat(angles[2]) < 3,
			string.Format("pitch=%1 roll=%2", angles[0].ToString(-1, 2), angles[2].ToString(-1, 2)));
		SlotManagerComponent slots = SlotManagerComponent.Cast(m_Boat.FindComponent(SlotManagerComponent));
		EntitySlotInfo stair;
		if (slots)
			stair = slots.GetSlotByName("Stair_Front");
		vector stairTransform[4];
		float stairScale = 0;
		if (stair && stair.GetAttachedEntity())
		{
			stair.GetAttachedEntity().GetWorldTransform(stairTransform);
			stairScale = stairTransform[0].Length();
		}
		Case("front_stair_scale", Math.AbsFloat(stairScale - 1.434) < 0.01,
			string.Format("slot_scale=%1", stairScale.ToString(-1, 3)));
		EntitySlotInfo elevator;
		if (slots)
			elevator = slots.GetSlotByName("Elevator_Front");
		IEntity platform;
		if (elevator)
			platform = elevator.GetAttachedEntity();
		bool hasModel = platform && platform.GetVObject() != null;
		Case("front_elevator_model", hasModel, "slot=Elevator_Front");
		if (platform)
		{
			vector boundsMin;
			vector boundsMax;
			platform.GetBounds(boundsMin, boundsMax);
			vector centreTop = Vector((boundsMin[0] + boundsMax[0]) * 0.5, boundsMax[1], (boundsMin[2] + boundsMax[2]) * 0.5);
			vector topOnBoat = m_Boat.CoordToLocal(platform.CoordToParent(centreTop));
			Case("front_elevator_above_floor", topOnBoat[1] > 9.7 && topOnBoat[1] < 10.5,
				string.Format("top_y=%1 floor_y=9.445", topOnBoat[1].ToString(-1, 3)));
			Log(string.Format("event=front_elevator origin=%1 bounds_min=%2 bounds_max=%3", m_Boat.CoordToLocal(platform.GetOrigin()), boundsMin, boundsMax));
		}
	}

	override protected void PlaceCamera(string station)
	{
		if (station == "fore_well")
			PlaceDetailCamera(station, "5.5 11.8 43.5", "9.6 13 34", 80);
		else if (station == "fore_elevator")
			PlaceDetailCamera(station, "8 22 42", "8 9.5 38", 80);
		else
			super.PlaceCamera(station);
	}
}
#endif
