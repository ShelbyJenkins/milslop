// A driver's machine runs the driver's car a little ahead of the server and draws every other
// car a little behind it, so a moving car's copy trails the car it shows: by 4 m at 30 mph.
// Nothing can push a copy. A driver who runs into one from behind stops dead on their own
// machine, the server's car slows with them before it reaches the car ahead, and corrections
// of 8 to 13 m follow.
// On the driver's machine the driver's car therefore passes through the cars it is catching.
// The server still collides the two, and each driver receives the hit as corrections of 1 to 3 m.
modded class Vehicle
{
	static ref array<Vehicle> s_aMSVehicles = {};

	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		s_aMSVehicles.Insert(this);
	}

	void ~Vehicle()
	{
		if (s_aMSVehicles)
			s_aMSVehicles.RemoveItem(this);
	}
}

class MS_MovingCarContact
{
	// Metres a second along the driver's direction of travel. A slower car's copy trails it by
	// about a metre or less, and the copy of a car coming the other way is hit late, not early.
	protected static const float PASS_SPEED = 4.5;
	// A car being passed through turns solid below this speed, or this far behind the driver.
	protected static const float SOLID_SPEED = 2.5;
	protected static const float SOLID_BEHIND = 2;
	// It turns solid only this far clear of the driver's car: solid cars that overlap are thrown apart.
	protected static const float CLEAR = 0.5;

	//! The driver's car overlaps a car it is passing through.
	static bool s_bInside;

	protected Vehicle m_Car;
	protected ref array<Vehicle> m_aPassed = {};
	// One for each car in m_aPassed. The compiler warns that it wants these handles local,
	// but only the handle can make its pair solid again.
	protected ref array<PhysicsBlock> m_aBlocks = {};

	//! Every frame on a client.
	void Update(IEntity worldEntity)
	{
		Vehicle car = DrivenVehicle();
		if (car != m_Car)
		{
			Release(worldEntity);
			m_Car = car;
		}
		if (!car)
			return;
		vector origin = car.GetOrigin();
		vector travel = car.GetPhysics().GetVelocity();
		bool travelling = travel.NormalizeSize() >= 1 && IsCar(car);
		bool inside;
		for (int index = m_aPassed.Count() - 1; index >= 0; index--)
		{
			Vehicle passed = m_aPassed[index];
			if (passed && !passed.IsDeleted() && passed.GetPhysics())
			{
				if (Overlap(car, passed))
					inside = true;
				bool caught = travelling && vector.Dot(passed.GetPhysics().GetVelocity(), travel) >= SOLID_SPEED
					&& vector.Dot(passed.GetOrigin() - origin, travel) >= -SOLID_BEHIND;
				if (caught || !Clear(car, passed))
					continue;
			}
			m_aBlocks[index].Remove(worldEntity);
			m_aBlocks.Remove(index);
			m_aPassed.Remove(index);
		}
		s_bInside = inside;
		if (!travelling)
			return;
		foreach (Vehicle other : Vehicle.s_aMSVehicles)
		{
			if (other == car || other.IsDeleted() || m_aPassed.Contains(other))
				continue;
			Physics physics = other.GetPhysics();
			if (!physics || vector.Dot(physics.GetVelocity(), travel) < PASS_SPEED
				|| vector.Dot(other.GetOrigin() - origin, travel) <= 0)
				continue;
			if (!IsCar(other))
				continue;
			PhysicsBlock block = PhysicsBlock.Create(car, other);
			if (!block)
				continue;
			m_aPassed.Insert(other);
			m_aBlocks.Insert(block);
		}
	}

	void Release(IEntity worldEntity)
	{
		foreach (PhysicsBlock block : m_aBlocks)
			block.Remove(worldEntity);
		m_aBlocks.Clear();
		m_aPassed.Clear();
		s_bInside = false;
	}

	//! The rule runs for a driver in a car, and lets that car through other cars only.
	protected bool IsCar(Vehicle vehicle)
	{
		if (!vehicle.FindComponent(VehicleWheeledSimulation))
			return false;
		// A plane can be built on the car simulation; the base game's class for it still says plane.
		SCR_AIVehicleUsageComponent usage = SCR_AIVehicleUsageComponent.Cast(vehicle.FindComponent(SCR_AIVehicleUsageComponent));
		return !usage || (usage.GetVehicleType() != EAIVehicleType.AIRCRAFT_PLANE && usage.GetVehicleType() != EAIVehicleType.AIRCRAFT_HELICOPTER);
	}

	protected Vehicle DrivenVehicle()
	{
		IEntity character = SCR_PlayerController.GetLocalControlledEntity();
		if (!character)
			return null;
		Vehicle car = Vehicle.Cast(CompartmentAccessComponent.GetVehicleIn(character));
		if (!car || !car.GetPhysics())
			return null;
		BaseCompartmentSlot seat = car.GetPilotCompartmentSlot();
		if (!seat || seat.GetOccupant() != character)
			return null;
		return car;
	}

	//! The two cars' outlines overlap, taking them as heading the same way.
	protected bool Overlap(Vehicle a, Vehicle b)
	{
		vector aMin, aMax, bMin, bMax;
		a.GetBounds(aMin, aMax);
		b.GetBounds(bMin, bMax);
		vector offset = b.CoordToLocal(a.GetOrigin());
		return offset[0] < bMax[0] - aMin[0] && offset[0] > bMin[0] - aMax[0]
			&& offset[2] < bMax[2] - aMin[2] && offset[2] > bMin[2] - aMax[2];
	}

	protected bool Clear(Vehicle a, Vehicle b)
	{
		vector aMin, aMax, bMin, bMax;
		a.GetWorldBounds(aMin, aMax);
		b.GetWorldBounds(bMin, bMax);
		for (int axis = 0; axis < 3; axis++)
		{
			if (aMin[axis] > bMax[axis] + CLEAR || bMin[axis] > aMax[axis] + CLEAR)
				return true;
		}
		return false;
	}
}

// The third-person camera's collision check skips only the driver's own car, so a car that this
// car overlaps pulls the camera into the cabin. The check is off while they overlap.
modded class SCR_CharacterCameraHandlerComponent
{
	override void CollisionSolver(float pDt, inout ScriptedCameraItemResult pOutResult, inout vector resCamTM[4], bool isKeyframe)
	{
		if (MS_MovingCarContact.s_bInside)
			pOutResult.m_bAllowCollisionSolver = false;
		super.CollisionSolver(pDt, pOutResult, resCamTM, isKeyframe);
	}
}

modded class MS_HostComponent
{
	protected ref MS_MovingCarContact m_CarContact;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		// The server's cars are the real ones and collide.
		if (Replication.IsServer())
			return;
		m_CarContact = new MS_MovingCarContact();
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		if (m_CarContact)
			m_CarContact.Update(owner);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_CarContact)
			m_CarContact.Release(owner);
		super.OnDelete(owner);
	}
}
