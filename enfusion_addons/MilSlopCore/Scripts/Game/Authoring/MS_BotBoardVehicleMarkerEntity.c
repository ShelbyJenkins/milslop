[EntityEditorProps(category: "GameScripted/Mil Slop", description: "Fight toward this point, then board a matching match-owned vehicle using native Get In.", color: "255 155 70 255", style: "box")]
class MS_BotBoardVehicleMarkerEntityClass : MS_BotConveneMarkerEntityClass {}
class MS_BotBoardVehicleMarkerEntity : MS_BotConveneMarkerEntity
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Board vehicles inheriting this prefab. Select a car, boat, helicopter or shared vehicle base.", "et", category: "Board Vehicle")]
	ResourceName m_rVehiclePrefab;
	[Attribute("5", UIWidgets.EditBox, "Reach this distance from Bot Convene, then this marker before requesting Get In, in metres.", "1 20 0.5", category: "Board Vehicle")]
	float m_fArrivalRadius;
	[Attribute("12", UIWidgets.EditBox, "Maximum distance from bot to vehicle origin, in metres. Include the vehicle's length.", "1 50 0.5", category: "Board Vehicle")]
	float m_fVehicleRange;
	[Attribute("1", UIWidgets.EditBox, "Maximum vehicle speed while approaching a seat, in metres per second.", "0 5 0.1", category: "Board Vehicle")]
	float m_fMaximumSpeed;
	[Attribute("0", UIWidgets.CheckBox, "Allow the driver or pilot seat.", category: "Board Vehicle")]
	bool m_bAllowDriver;
	[Attribute("0", UIWidgets.CheckBox, "Allow weapon stations.", category: "Board Vehicle")]
	bool m_bAllowGunner;
	[Attribute("1", UIWidgets.CheckBox, "Allow passenger seats.", category: "Board Vehicle")]
	bool m_bAllowCargo;
	[Attribute("0", UIWidgets.EditBox, "Rebuild navmesh within this many metres after arena content spawns. Zero keeps the existing mesh. Geometry needs Navmesh collision.", "0 100 1", category: "Board Vehicle")]
	float m_fNavmeshRebuildRadius;

	bool Validate(out string failureReason)
	{
		failureReason = "";
		if (m_rVehiclePrefab.IsEmpty() || m_fArrivalRadius < 1 || m_fArrivalRadius > 20
			|| m_fVehicleRange < 1 || m_fVehicleRange > 50 || m_fMaximumSpeed < 0 || m_fMaximumSpeed > 5
			|| m_fNavmeshRebuildRadius < 0 || m_fNavmeshRebuildRadius > 100
			|| (!m_bAllowDriver && !m_bAllowGunner && !m_bAllowCargo))
			failureReason = "invalid_bot_board_vehicle_marker:" + GetName();
		return failureReason.IsEmpty();
	}

	bool AllowsSeat(ECompartmentType type)
	{
		return (type == ECompartmentType.PILOT && m_bAllowDriver)
			|| (type == ECompartmentType.TURRET && m_bAllowGunner)
			|| (type == ECompartmentType.CARGO && m_bAllowCargo);
	}
}
