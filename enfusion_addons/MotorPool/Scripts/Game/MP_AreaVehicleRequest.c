// One vehicle in an area batch. The area's prefab and slot size apply to all
// members. Empty occupants/prefabs use the spawner's authored AI crew settings.
class MP_AreaVehicleRequest
{
	string m_sTeamKey;
	bool m_bAIControlled;
	VDEP_ESpawnTiming m_eTiming = VDEP_ESpawnTiming.STANDARD;
	ref array<IEntity> m_aOccupants = {};
	ref array<ResourceName> m_aOccupantPrefabs = {};
	ResourceName m_rCrewCharacterPrefab;
	int m_iPackedColor;
	bool m_bStartEngine;
}

class MP_AreaVehicleResult
{
	// A lifecycle handle for readiness/crew/release calls, never a reusable pad.
	string m_sSpawnKey;
	IEntity m_Vehicle;
}

class MP_AreaPlacementProvider : VDEP_SpawnPlacementProvider
{
	MP_VehicleSpawnAreaEntity m_Area;
	ref array<ref MP_PadCrewRecord> m_aRecords;

	override void Plan(array<ref VDEP_SpawnPlacementQuery> queries, out array<ref VDEP_SpawnResult> results)
	{
		results = {};
		array<ref MP_VehicleAreaSlot> placements;
		m_Area.Plan(queries, m_aRecords, placements);
		foreach (int index, MP_VehicleAreaSlot placement : placements)
		{
			MP_PadSpawnContext context = MP_PadSpawnContext.Cast(queries[index].m_Request.m_Context);
			context.m_Placement = placement;
			results.Insert(placement.m_Result);
		}
	}
}
