[BaseContainerProps()]
class ACS_CessnaPilotHintCondition : SCR_CharacterIsInVehicleCondition
{
	override bool IsAvailable(notnull SCR_AvailableActionsConditionData data)
	{
		IEntity vehicle = data.GetCurrentVehicle();
		return vehicle && vehicle.FindComponent(C172_FlightController) && super.IsAvailable(data);
	}
}
