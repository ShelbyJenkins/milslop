//! A native movement correction leaves the local driver's vehicle drawn one more physics step
//! behind its body, then lets it catch up over the next second: the vehicle and its camera lose
//! a frame of travel however small the correction. While corrections smaller than that keep
//! arriving, draw the vehicle on its body. A larger one keeps the engine's catch-up.
class MP_DrivenVehicleView
{
	// Corrections came up to 3 s apart while driving. Each return to the engine's drawing shifts the vehicle.
	protected static const float HOLD_SECONDS = 3;

	protected static IEntity s_Vehicle;
	protected static vector s_vStepPosition;
	protected static float s_fStepTravel;
	protected static float s_fHold;

	static void AfterStep(float timeSlice)
	{
		s_Vehicle = null;
		ChimeraCharacter driver = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!driver || !driver.GetCompartmentAccessComponent()) return;
		PilotCompartmentSlot seat = PilotCompartmentSlot.Cast(driver.GetCompartmentAccessComponent().GetCompartment());
		if (!seat || !seat.GetVehicle() || !seat.GetVehicle().GetPhysics()) return;
		s_Vehicle = seat.GetVehicle();
		Physics physics = s_Vehicle.GetPhysics();
		vector body[4];
		physics.GetWorldTransform(body);
		s_vStepPosition = body[3];
		s_fStepTravel = physics.GetVelocity().Length() * timeSlice;
	}

	static void AfterPhysics()
	{
		if (!s_Vehicle || !s_Vehicle.GetPhysics()) return;
		vector body[4];
		s_Vehicle.GetPhysics().GetWorldTransform(body);
		// A correction moves the body between the frame's last physics step and this point.
		float corrected = vector.Distance(body[3], s_vStepPosition);
		if (corrected < 0.001) return;
		if (corrected < s_fStepTravel) s_fHold = HOLD_SECONDS;
		else s_fHold = 0;
	}

	//! The engine places the drawn vehicle after AfterPhysics.
	static void AfterFrame(float timeSlice)
	{
		if (s_fHold <= 0) return;
		s_fHold -= timeSlice;
		if (!s_Vehicle || !s_Vehicle.GetPhysics()) return;
		vector body[4];
		s_Vehicle.GetPhysics().GetWorldTransform(body);
		s_Vehicle.SetWorldTransform(body);
	}
}
