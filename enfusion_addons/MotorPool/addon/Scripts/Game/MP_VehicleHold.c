class MP_VehiclePin
{
	IEntity m_Vehicle;
	Physics6DOFJoint m_Joint;
}

// While MP_PadVehicleSpawnComponent holds its vehicles, the machine that simulates
// each one pins it in place, and a player seated in one has their vehicle keys and
// action menu blocked. An air spawn already hangs on its own staging joint.
class MP_VehicleHold
{
	// A context blocks every lower-priority one; its own actions keep the in-game
	// menus and looking around.
	static const string INPUT_CONTEXT = "MP_VehicleHoldContext";

	protected static ref array<ref MP_VehiclePin> s_aPins = {};

	static bool IsSeatedInHeldVehicle(IEntity character)
	{
		array<RplId> held = MP_PadVehicleSpawnComponent.GetHeldVehicles();
		if (!held || !character) return false;
		IEntity vehicle = CompartmentAccessComponent.GetVehicleIn(character);
		if (!vehicle) return false;
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		return replication && held.Contains(replication.Id());
	}

	static void BeforePhysics(World world)
	{
		array<RplId> held = MP_PadVehicleSpawnComponent.GetHeldVehicles();
		if ((!held && s_aPins.IsEmpty()) || world != GetGame().GetWorld()) return;
		array<IEntity> pinnable = {};
		if (held)
		{
			foreach (RplId id : held)
			{
				IEntity vehicle = FindPinnable(id);
				if (vehicle) pinnable.Insert(vehicle);
			}
		}
		for (int index = s_aPins.Count() - 1; index >= 0; index--)
		{
			MP_VehiclePin pin = s_aPins[index];
			if (pin.m_Vehicle && pinnable.RemoveItem(pin.m_Vehicle)) continue;
			// Deleting the body has already released its joint.
			if (pin.m_Vehicle && !pin.m_Vehicle.IsDeleted()) pin.m_Joint.Destroy();
			s_aPins.Remove(index);
		}
		foreach (IEntity vehicle : pinnable)
		{
			vector anchor[4];
			MP_VehiclePin pin = new MP_VehiclePin();
			pin.m_Vehicle = vehicle;
			pin.m_Joint = MP_AirplaneSpawnComponent.CreateJoint(vehicle, anchor, -1, false);
			if (pin.m_Joint) s_aPins.Insert(pin);
		}
	}

	// A held vehicle this machine simulates.
	protected static IEntity FindPinnable(RplId id)
	{
		RplComponent replication = RplComponent.Cast(Replication.FindItem(id));
		if (!replication || !replication.IsOwner()) return null;
		IEntity vehicle = replication.GetEntity();
		MP_AirplaneSpawnComponent airplane = MP_AirplaneSpawnComponent.Cast(vehicle.FindComponent(MP_AirplaneSpawnComponent));
		if (!vehicle.GetPhysics() || (airplane && airplane.IsAirborneSpawn())) return null;
		return vehicle;
	}
}

modded class SCR_PlayerController
{
	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (m_bIsLocalPlayerController && MP_VehicleHold.IsSeatedInHeldVehicle(GetControlledEntity()))
			GetGame().GetInputManager().ActivateContext(MP_VehicleHold.INPUT_CONTEXT);
	}
}

modded class SCR_InteractionHandlerComponent
{
	override protected bool GetCanInteractScript(IEntity controlledEntity)
	{
		return super.GetCanInteractScript(controlledEntity) && !MP_VehicleHold.IsSeatedInHeldVehicle(controlledEntity);
	}
}
