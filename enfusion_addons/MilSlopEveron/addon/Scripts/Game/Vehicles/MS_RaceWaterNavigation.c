[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Water move order. Its child CBM sequence selects Direct or CBM navigation and owns the usual waypoint and event markers. Place the sequence start at the previous order and its last waypoint at this destination.", color: "85 187 255 255", style: "diamond")]
class MS_RaceWaterNavigationEntityClass : MS_RaceSequenceNavigationEntityClass {}

class MS_RaceWaterNavigationEntity : MS_RaceSequenceNavigationEntity
{
	override MS_RaceNavigationOrder CreateOrder() { return new MS_RaceWaterNavigationOrder(); }
}

class MS_RaceWaterNavigationOrder : MS_RaceSequenceNavigationOrder
{
	override bool SupportsWaterConnection() { return CBM_BoatNavigationComponent.Cast(m_Sequence) != null; }

	override bool ValidateVehicle(Resource vehicle, MS_RaceVehicleProfile profile, out string reason)
	{
		if (!SupportsWaterConnection()) { reason = "water navigation needs a CBM boat sequence"; return false; }
		return CBM_BoatNavigationComponent.CanSteerVehicle(vehicle, profile.m_bWheeledDrive, reason);
	}

	override MP_VehicleSequence StartConnection(IEntity vehicle, vector destination)
	{
		CBM_BoatNavigationComponent sequence = CBM_BoatNavigationComponent.Cast(m_Sequence);
		if (!sequence) return null;
		return sequence.StartDirectMove(vehicle, destination);
	}
}
