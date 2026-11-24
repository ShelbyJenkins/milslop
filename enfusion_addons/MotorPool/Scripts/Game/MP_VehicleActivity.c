// Shared vehicle activity and abandonment; callers own timeouts and removal.
class MP_VehicleActivity
{
	// Reset native driving controls so idle vehicles can sleep; preserve engine and brake policy.
	static void AllowSleep(IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted()) return;
		BaseVehicleControllerComponent controller = BaseVehicleControllerComponent.Cast(vehicle.FindComponent(BaseVehicleControllerComponent));
		if (controller) controller.Shutdown();
	}

	// Call only after settling on the supporting surface; native impacts and controls can wake it.
	static void Sleep(IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted()) return;
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (replication && !replication.IsOwner()) return;
		AllowSleep(vehicle);
		Physics physics = vehicle.GetPhysics();
		if (physics) physics.SetActive(ActiveState.INACTIVE);
	}

	IEntity m_Vehicle;
	float m_fLastActiveMs;
	int m_iLastCheck;
	protected vector m_vActivityOrigin;
	protected IEntity m_MotionFrame;
	protected bool m_bLivingOccupants;
	protected bool m_bUsed;
	protected float m_fWreckSinceMs = -1;
	protected ref array<IEntity> m_aLivingOccupants = {};

	void Initialize(IEntity vehicle)
	{
		m_Vehicle = vehicle;
		m_fLastActiveMs = GetGame().GetWorld().GetWorldTime();
		m_vActivityOrigin = vehicle.GetOrigin();
		m_bLivingOccupants = false;
		m_bUsed = false;
		m_aLivingOccupants.Clear();
	}

	void Observe(array<IEntity> occupants, float movementMeters, bool waterPad = false)
	{
		float now = GetGame().GetWorld().GetWorldTime();
		bool crewChanged = occupants.Count() != m_aLivingOccupants.Count();
		foreach (IEntity seated : occupants)
		{
			if (!m_aLivingOccupants.Contains(seated))
				crewChanged = true;
		}
		if (crewChanged)
		{
			// Boarding, death and leaving each start a full grace period.
			m_fLastActiveMs = now;
			m_vActivityOrigin = ActivityPosition();
			m_aLivingOccupants.Copy(occupants);
		}
		m_bLivingOccupants = !occupants.IsEmpty();
		if (m_bLivingOccupants)
			MarkUsed();
		BaseCompartmentSlot seat;
		if (m_bLivingOccupants && IsEngineOn(m_Vehicle))
			seat = MP_VehicleCrew.PilotSeat(m_Vehicle);
		CharacterControllerComponent driver;
		if (seat && MP_VehicleCrew.IsAlive(seat.GetOccupant()))
			driver = CharacterControllerComponent.Cast(seat.GetOccupant().FindComponent(CharacterControllerComponent));
		vector position = ActivityPosition();
		movementMeters = Math.Max(movementMeters, 0.05);
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(m_Vehicle.FindComponent(BuoyancyComponent));
		// A wave can lift a water-pad vehicle completely clear of the surface.
		bool onWater = waterPad || (buoyancy && buoyancy.IsInWater());
		float distanceSq = vector.DistanceSq(position, m_vActivityOrigin);
		if (onWater)
			distanceSq = vector.DistanceSqXZ(position, m_vActivityOrigin);
		if (!driver || driver.IsUnconscious() || (onWater && !HasWaterPropulsionInput(m_Vehicle)))
			m_vActivityOrigin = position;
		else if (distanceSq >= movementMeters * movementMeters)
		{
			m_vActivityOrigin = position;
			m_fLastActiveMs = now;
		}
	}

	bool HasLivingOccupants() { return m_bLivingOccupants; }

	void SetMotionFrame(IEntity frame)
	{
		if (m_MotionFrame == frame) return;
		m_MotionFrame = frame;
		m_vActivityOrigin = ActivityPosition();
	}

	protected vector ActivityPosition()
	{
		if (m_MotionFrame && !m_MotionFrame.IsDeleted())
			return m_MotionFrame.CoordToLocal(m_Vehicle.GetOrigin());
		return m_Vehicle.GetOrigin();
	}
	bool HasBeenUsed() { return m_bUsed; }

	// First use starts a fresh grace period for untouched pad stock.
	void MarkUsed()
	{
		if (m_bUsed)
			return;
		m_bUsed = true;
		m_fLastActiveMs = GetGame().GetWorld().GetWorldTime();
	}

	bool IsAbandoned(float seconds)
	{
		return !m_bLivingOccupants && IsInactive(seconds);
	}

	bool IsInactive(float seconds)
	{
		return GetGame().GetWorld().GetWorldTime() - m_fLastActiveMs >= Math.Max(seconds, 0) * 1000;
	}

	bool CanRemoveWreck(float seconds)
	{
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(m_Vehicle);
		if (m_bLivingOccupants || !damage || !damage.IsDestroyed())
		{
			m_fWreckSinceMs = -1;
			return false;
		}
		float now = GetGame().GetWorld().GetWorldTime();
		if (m_fWreckSinceMs < 0) m_fWreckSinceMs = now;
		return now - m_fWreckSinceMs >= Math.Max(seconds, 0) * 1000;
	}

	static bool IsEngineOn(IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted())
			return false;
		MP_AirplaneSpawnComponent airplane = MP_AirplaneSpawnComponent.Cast(vehicle.FindComponent(MP_AirplaneSpawnComponent));
		if (airplane)
			return airplane.IsPrepared();
		BaseVehicleControllerComponent controller = BaseVehicleControllerComponent.Cast(vehicle.FindComponent(BaseVehicleControllerComponent));
		return controller && controller.IsEngineOn();
	}

	protected static bool HasWaterPropulsionInput(IEntity vehicle)
	{
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(vehicle.FindComponent(VehicleWheeledSimulation));
		if (simulation)
			return simulation.GetThrottle() > 0.05 || simulation.GetBrake() > 0.05;
		VehicleWheeledSimulation_SA_B simulationB = VehicleWheeledSimulation_SA_B.Cast(vehicle.FindComponent(VehicleWheeledSimulation_SA_B));
		return simulationB && (simulationB.GetThrottle() > 0.05 || simulationB.GetBrake() > 0.05);
	}
}
