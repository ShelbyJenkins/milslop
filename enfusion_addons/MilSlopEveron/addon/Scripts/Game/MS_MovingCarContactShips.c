// A ship is built on the car simulation, and every vehicle on its deck travels at the ship's speed.
modded class MS_MovingCarContact
{
	protected override bool IsCar(Vehicle vehicle)
	{
		return super.IsCar(vehicle) && !vehicle.FindComponent(CBM_HelmComponent) && !CBM_FlightDeckComponent.DeckBelow(vehicle);
	}
}
