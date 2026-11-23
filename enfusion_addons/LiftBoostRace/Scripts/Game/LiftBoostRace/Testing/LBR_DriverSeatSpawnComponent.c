[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race/Testing", description: "Seats the spawning player in the named vehicle when its driver seat is free.")]
class LBR_DriverSeatSpawnComponentClass : SCR_BaseGameModeComponentClass {}

class LBR_DriverSeatSpawnComponent : SCR_BaseGameModeComponent
{
	[Attribute("", UIWidgets.EditBox, "Entity name of the vehicle.")]
	protected string m_sVehicle;

	override void OnGameModeStart()
	{
		if (!Replication.IsClient() && !GetOwner().GetWorld().FindEntityByName(m_sVehicle))
			PrintFormat("Driver seat spawn could not find vehicle '%1'.", m_sVehicle, level: LogLevel.ERROR);
	}

	override void OnPlayerSpawnFinalize_S(SCR_SpawnRequestComponent requestComponent, SCR_SpawnHandlerComponent handlerComponent, SCR_SpawnData data, IEntity entity)
	{
		IEntity vehicle = entity.GetWorld().FindEntityByName(m_sVehicle);
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(entity.FindComponent(SCR_CompartmentAccessComponent));
		if (vehicle && access)
			access.MoveInVehicle(vehicle, ECompartmentType.PILOT);
	}
}
