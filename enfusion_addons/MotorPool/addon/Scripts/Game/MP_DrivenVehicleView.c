//! A native movement correction leaves the local driver's vehicle drawn one more physics step
//! behind its body, then lets it catch up over the next second: the vehicle and its camera lose
//! a frame of travel however small the correction. Draw on the body for small corrections
//! unless rendering outpaces physics and needs the engine's interpolation between steps.
class MP_DrivenVehicleView
{
	// Corrections came up to 3 s apart while driving. Each return to the engine's drawing shifts the vehicle.
	protected static const float HOLD_SECONDS = 3;

	protected static IEntity s_Vehicle;
	protected static vector s_vStepPosition;
	protected static float s_fStepTravel;
	protected static float s_fHold;

	protected static IEntity GetDrivenVehicle()
	{
		ChimeraCharacter driver = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!driver) return null;
		PilotCompartmentSlot seat = PilotCompartmentSlot.Cast(MP_VehicleCrew.GetOccupiedSeat(driver));
		if (!seat || !seat.IsPiloting()) return null;
		IEntity vehicle = seat.GetVehicle();
		if (!vehicle || !vehicle.GetPhysics()) return null;
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (!replication || !replication.IsOwner()) return null;
		return vehicle;
	}

	static void AfterStep(float timeSlice)
	{
		IEntity vehicle = GetDrivenVehicle();
		if (vehicle != s_Vehicle) s_fHold = 0;
		s_Vehicle = vehicle;
		if (!s_Vehicle) return;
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
		if (corrected < s_fStepTravel && Math.Floor(System.GetFPS()) <= PhysicsWorld.GetUpdateRate(s_Vehicle))
			s_fHold = HOLD_SECONDS;
		else
			s_fHold = 0;
	}

	//! The engine places the drawn vehicle after AfterPhysics.
	static void AfterFrame(float timeSlice)
	{
		if (s_fHold <= 0) return;
		if (!s_Vehicle || s_Vehicle != GetDrivenVehicle())
		{
			s_Vehicle = null;
			s_fHold = 0;
			return;
		}
		s_fHold -= timeSlice;
		vector body[4];
		s_Vehicle.GetPhysics().GetWorldTransform(body);
		s_Vehicle.SetWorldTransform(body);
	}
}
