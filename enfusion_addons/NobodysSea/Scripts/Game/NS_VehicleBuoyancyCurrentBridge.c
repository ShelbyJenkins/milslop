// Scripted vehicle buoyancy exposes real water transitions. Forward them to
// the world current controller so vehicles do not wait for a physics census.
modded class SCR_VehicleBuoyancyComponent
{
	override void OnEnterWater()
	{
		super.OnEnterWater();
		NS_CurrentComponent.NotifyVehicleWaterState(GetOwner(), true);
	}

	override void OnExitWater()
	{
		super.OnExitWater();
		NS_CurrentComponent.NotifyVehicleWaterState(GetOwner(), false);
	}
}
