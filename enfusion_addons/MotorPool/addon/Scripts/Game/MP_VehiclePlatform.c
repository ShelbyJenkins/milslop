// Surface entities may be marker children of a moving platform. Terrain
// runway markers opt into any wheel contact explicitly; deck checks stay exact.
class MP_VehiclePlatform
{
	static vector VelocityAt(IEntity surface, vector position)
	{
		if (!surface) return vector.Zero;
		IEntity root = surface.GetRootParent();
		if (root && root.GetPhysics()) return root.GetPhysics().GetVelocityAt(position);
		return vector.Zero;
	}

	static vector RelativeVelocity(IEntity vehicle, IEntity surface)
	{
		if (!vehicle || !vehicle.GetPhysics()) return vector.Zero;
		return vehicle.GetPhysics().GetVelocity() - VelocityAt(surface, vehicle.GetOrigin());
	}

	static VehicleWheeledSimulation Wheels(IEntity vehicle)
	{
		if (!vehicle) return null;
		CarControllerComponent controller = CarControllerComponent.Cast(vehicle.FindComponent(CarControllerComponent));
		if (!controller) return null;
		return controller.GetSimulation();
	}

	static IEntity FindWheelSurface(IEntity vehicle)
	{
		VehicleWheeledSimulation wheels = Wheels(vehicle);
		if (!wheels) return null;
		for (int wheel = 0; wheel < wheels.WheelCount(); wheel++)
		{
			IEntity contact = wheels.WheelGetContactEntity(wheel);
			if (wheels.WheelHasContact(wheel) && contact) return contact.GetRootParent();
		}
		return null;
	}

	static bool HasWheelContact(IEntity vehicle, IEntity surface, int minimumContacts = 2, bool anySurface = false)
	{
		VehicleWheeledSimulation wheels = Wheels(vehicle);
		if (!surface || !wheels) return false;
		IEntity root = surface.GetRootParent();
		int contacts;
		for (int wheel = 0; wheel < wheels.WheelCount(); wheel++)
		{
			if (!wheels.WheelHasContact(wheel)) continue;
			IEntity contact = wheels.WheelGetContactEntity(wheel);
			if (anySurface || (contact && contact.GetRootParent() == root)) contacts++;
		}
		return contacts >= Math.Max(minimumContacts, 1);
	}

	static bool IsStopped(IEntity vehicle, IEntity surface, float maximumSpeed, int minimumContacts = 2, bool anySurface = false)
	{
		return MP_VehicleCrew.IsAlive(vehicle) && vehicle.GetPhysics()
			&& HasWheelContact(vehicle, surface, minimumContacts, anySurface)
			&& RelativeVelocity(vehicle, surface).Length() <= maximumSpeed;
	}

	static bool IsOnFoot(IEntity character, IEntity surface)
	{
		if (!surface || !MP_VehicleCrew.IsAlive(character)) return false;
		CharacterControllerComponent controller = CharacterControllerComponent.Cast(character.FindComponent(CharacterControllerComponent));
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		if (!controller || !access || access.IsInCompartment()) return false;
		TraceParam trace = new TraceParam();
		trace.Start = character.GetOrigin() + vector.Up * 0.4;
		trace.End = character.GetOrigin() - vector.Up * 1.5;
		trace.Flags = TraceFlags.ENTS;
		trace.LayerMask = TRACE_LAYER_CAMERA;
		trace.Exclude = character;
		return character.GetWorld().TraceMove(trace, null) < 1 && trace.TraceEnt
			&& trace.TraceEnt.GetRootParent() == surface.GetRootParent();
	}
}
