// Shared crew checks; ownership and replacement policy belong to the caller.
class MP_VehicleCrew
{
	static bool IsPlayer(IEntity character)
	{
		return character && GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(character) > 0;
	}

	protected static bool IsUndestroyed(IEntity entity)
	{
		if (!entity || entity.IsDeleted()) return false;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(entity);
		return !damage || !damage.IsDestroyed();
	}

	static bool IsAlive(IEntity entity)
	{
		if (!IsUndestroyed(entity)) return false;
		CharacterControllerComponent character = CharacterControllerComponent.Cast(entity.FindComponent(CharacterControllerComponent));
		return !character || character.GetLifeState() != ECharacterLifeState.DEAD;
	}

	static bool IsConscious(IEntity character)
	{
		if (!IsUndestroyed(character)) return false;
		ChimeraCharacter pilot = ChimeraCharacter.Cast(character);
		CharacterControllerComponent controller;
		if (pilot) controller = pilot.GetCharacterController();
		else controller = CharacterControllerComponent.Cast(character.FindComponent(CharacterControllerComponent));
		return controller && controller.GetLifeState() == ECharacterLifeState.ALIVE && !controller.IsUnconscious();
	}

	static void RefreshSeatedLifeState(IEntity vehicle, IEntity character)
	{
		CharacterControllerComponent driver;
		if (character && !character.IsDeleted()) driver = CharacterControllerComponent.Cast(character.FindComponent(CharacterControllerComponent));
		// Walk from the seat owner so a vehicle on a carrier still gets its own reset.
		while (vehicle && !vehicle.IsDeleted())
		{
			PFC_FlightModel flight = PFC_FlightModel.Cast(vehicle.FindComponent(PFC_FlightModel));
			if (flight) flight.MP_InvalidateSleepCrew();
			CarControllerComponent controller = CarControllerComponent.Cast(vehicle.FindComponent(CarControllerComponent));
			BaseCompartmentSlot pilot;
			if (controller) pilot = controller.GetPilotCompartmentSlot();
			// A retained dead driver otherwise keeps the native controller waking the vehicle.
			if (controller && driver && driver.IsDead() && pilot && pilot.GetOccupant() == character) MP_VehicleActivity.AllowSleep(vehicle);
			vehicle = vehicle.GetParent();
		}
	}

	static void CollectLivingOccupants(IEntity entity, array<IEntity> occupants)
	{
		if (ChimeraCharacter.Cast(entity))
		{
			if (IsAlive(entity) && !occupants.Contains(entity)) occupants.Insert(entity);
			return;
		}
		BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(entity.FindComponent(BaseCompartmentManagerComponent));
		array<BaseCompartmentSlot> slots = {};
		if (compartments) compartments.GetCompartments(slots);
		foreach (BaseCompartmentSlot slot : slots)
		{
			if (slot && IsAlive(slot.GetOccupant()) && !occupants.Contains(slot.GetOccupant()))
				occupants.Insert(slot.GetOccupant());
		}
		// Shooting seats and carried vehicles can hold crew outside this manager.
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling())
			CollectLivingOccupants(child, occupants);
	}

	static BaseCompartmentSlot PilotSeat(IEntity vehicle)
	{
		if (!vehicle) return null;
		Vehicle nativeVehicle = Vehicle.Cast(vehicle);
		if (nativeVehicle && nativeVehicle.GetVehicleController()) return nativeVehicle.GetPilotCompartmentSlot();
		BaseVehicleControllerComponent controller = BaseVehicleControllerComponent.Cast(vehicle.FindComponent(BaseVehicleControllerComponent));
		if (!controller) return null;
		return controller.GetPilotCompartmentSlot();
	}

	static bool IsPilotSeated(IEntity vehicle, IEntity driver)
	{
		if (!driver) return false;
		BaseCompartmentSlot seat = PilotSeat(vehicle);
		return seat && seat.GetOccupant() == driver && GetOccupiedSeat(driver) == seat;
	}

	static BaseCompartmentSlot GetOccupiedSeat(notnull IEntity character)
	{
		ChimeraCharacter pilot = ChimeraCharacter.Cast(character);
		CompartmentAccessComponent access;
		if (pilot) access = pilot.GetCompartmentAccessComponent();
		else access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		if (access) return access.GetCompartment();
		return null;
	}

	static vector GetCharacterPosition(notnull IEntity character)
	{
		BaseCompartmentSlot seat = GetOccupiedSeat(character);
		if (seat && seat.GetOwner()) return seat.GetOwner().GetOrigin();
		return character.GetOrigin();
	}

	static bool HasPlayerAboard(IEntity vehicle)
	{
		if (!vehicle) return false;
		array<int> players = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		foreach (int playerId : players)
		{
			IEntity character = manager.GetPlayerControlledEntity(playerId);
			if (!character) continue;
			BaseCompartmentSlot seat = GetOccupiedSeat(character);
			if (!seat) continue;
			// Native GetVehicle returns the outermost vehicle, which can be a
			// carrier. Walk from the occupied compartment to include nested vehicles.
			IEntity owner = seat.GetOwner();
			while (owner)
			{
				if (owner == vehicle) return true;
				owner = owner.GetParent();
			}
		}
		return false;
	}

	// Only pass a driver and dedicated group owned by the caller. Detach any
	// player-controlled crew before deleting the group, including passengers.
	static void DeleteOwnedCrew(IEntity driver, SCR_AIGroup group)
	{
		if (group)
		{
			array<int> players = {};
			PlayerManager manager = GetGame().GetPlayerManager();
			manager.GetPlayers(players);
			foreach (int playerId : players)
			{
				IEntity character = manager.GetPlayerControlledEntity(playerId);
				if (!character) continue;
				AIControlComponent control = AIControlComponent.Cast(character.FindComponent(AIControlComponent));
				if (group && control && control.GetControlAIAgent() && control.GetControlAIAgent().GetParentGroup() == group)
					group.RemoveAgent(control.GetControlAIAgent());
			}
		}
		if (driver && !IsPlayer(driver)) SCR_EntityHelper.DeleteEntityAndChildren(driver);
		if (group) SCR_EntityHelper.DeleteEntityAndChildren(group);
	}
}

modded class SCR_CharacterControllerComponent
{
	protected ref array<IEntity> m_aMPLocalSeatAudio;

	override protected void OnControlledByPlayer(IEntity owner, bool controlled)
	{
		super.OnControlledByPlayer(owner, controlled);
		// Taking over a seated character skips the seat entry that sets UnderPlayerControl for vehicle and turret audio.
		BaseCompartmentSlot seat = MP_VehicleCrew.GetOccupiedSeat(owner);
		if (controlled && seat && owner == SCR_PlayerController.GetLocalControlledEntity())
		{
			m_aMPLocalSeatAudio = {};
			TurretControllerComponent turret = seat.GetAttachedTurret();
			if (turret && turret.GetWeaponManager()) turret.GetWeaponManager().GetWeaponsList(m_aMPLocalSeatAudio);
			m_aMPLocalSeatAudio.Insert(seat.GetOwner());
		}
		if (!m_aMPLocalSeatAudio) return;
		foreach (IEntity entity : m_aMPLocalSeatAudio)
		{
			SignalsManagerComponent signals;
			if (entity) signals = SignalsManagerComponent.Cast(entity.FindComponent(SignalsManagerComponent));
			if (signals) signals.SetSignalValue(signals.AddOrFindSignal("UnderPlayerControl"), controlled);
		}
		if (!controlled) m_aMPLocalSeatAudio = null;
	}

	override void OnLifeStateChanged(ECharacterLifeState previousLifeState, ECharacterLifeState newLifeState, bool isJIP)
	{
		super.OnLifeStateChanged(previousLifeState, newLifeState, isJIP);
		BaseCompartmentSlot seat = MP_VehicleCrew.GetOccupiedSeat(GetOwner());
		// Finish the native death/seat update before resetting local controls on each peer.
		if (seat) GetGame().GetCallqueue().CallLater(MP_VehicleCrew.RefreshSeatedLifeState, 1, false, seat.GetOwner(), GetOwner());
	}
}

modded class SCR_CarControllerComponent
{
	override void OnCompartmentEntered(IEntity vehicle, BaseCompartmentManagerComponent mgr, IEntity occupant, int managerId, int slotID)
	{
		super.OnCompartmentEntered(vehicle, mgr, occupant, managerId, slotID);
		// Late replication can seat an already-dead character without another life-state change.
		if (occupant && !MP_VehicleCrew.IsAlive(occupant))
			GetGame().GetCallqueue().CallLater(MP_VehicleCrew.RefreshSeatedLifeState, 1, false, vehicle, occupant);
	}
}
