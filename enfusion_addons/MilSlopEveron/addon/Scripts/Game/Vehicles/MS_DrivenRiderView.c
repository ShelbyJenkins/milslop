modded class MP_DrivenVehicleView
{
	override static void AfterFrame(float timeSlice)
	{
		float hold = s_fHold;
		super.AfterFrame(timeSlice);

		// A shorter hold with the vehicle still selected means it was redrawn after the mount's EOnPhysicsMove.
		if (s_fHold < hold && s_Vehicle && !s_Vehicle.IsDeleted())
			STS_VehicleComponent.MS_UpdateDrawnMount(s_Vehicle);
	}
}

modded class STS_VehicleComponent
{
	static void MS_UpdateDrawnMount(IEntity vehicle)
	{
		STS_VehicleComponent seats = Find(vehicle);
		if (seats)
			seats.UpdateRiderMount(vehicle);
	}
}
