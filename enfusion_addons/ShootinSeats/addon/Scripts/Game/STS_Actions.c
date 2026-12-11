//! Puts a player on a shootin' seat of a vehicle that has no compartment to use for it. The
//! action belongs to the vehicle that carries STS_VehicleComponent.
class STS_TakeSeatAction : ScriptedUserAction
{
	[Attribute(desc: "The seat this action puts the player on.")]
	protected ref STS_Seat m_Seat;

	//------------------------------------------------------------------------------------------------
	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		STS_VehicleComponent vehicle = STS_VehicleComponent.Find(pOwnerEntity);
		if (vehicle)
			vehicle.ForgetSeats();
	}

	//------------------------------------------------------------------------------------------------
	STS_Seat GetSeat()
	{
		return m_Seat;
	}

	//------------------------------------------------------------------------------------------------
	override bool CanBeShownScript(IEntity user)
	{
		STS_VehicleComponent vehicle = STS_VehicleComponent.Find(GetOwner());
		ChimeraCharacter character = ChimeraCharacter.Cast(user);
		if (!vehicle || !m_Seat || !character || character.IsInVehicle() || STS_VehicleComponent.GetSeatOf(user))
			return false;

		vehicle.GetSeats();
		return m_Seat.GetIndex() >= 0 && !vehicle.IsTaken(m_Seat) && !vehicle.IsDestroyed();
	}

	//------------------------------------------------------------------------------------------------
	//! Only boarding a compartment clears the engine's link to a deck the character stands on, and
	//! this seat has none.
	override bool CanBePerformedScript(IEntity user)
	{
		return !ChimeraCharacter.Cast(user).GetAnimationComponent().PhysicsIsLinked();
	}

	//------------------------------------------------------------------------------------------------
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(ChimeraCharacter.Cast(pUserEntity).GetCharacterController());
		if (controller)
			controller.STS_AskSeat(m_Seat);
	}

	//------------------------------------------------------------------------------------------------
	override bool HasLocalEffectOnlyScript()
	{
		return true;
	}
}

//! Get-in and switch seat on a compartment that has a shootin' seat put a player on the seat. A
//! rider uses the vehicle's get-in prompts to switch seat.
modded class SCR_GetInUserAction
{
	//------------------------------------------------------------------------------------------------
	//! A compartment whose seat has a rider shows no prompt. A rider sees only the prompts of their
	//! own vehicle, in the section of their seat's compartment.
	protected bool STS_IsOpenTo(IEntity user)
	{
		BaseCompartmentSlot compartment = GetCompartmentSlot();
		STS_Seat seat = STS_VehicleComponent.FindSeat(compartment);
		if (seat && STS_VehicleComponent.Find(seat.GetVehicle()).IsTaken(seat))
			return false;

		STS_Seat riding = STS_VehicleComponent.GetSeatOf(user);
		if (!riding)
			return true;

		BaseCompartmentSlot own = riding.GetCompartment();
		return own && compartment && own.GetOwner().GetRootParent() == compartment.GetOwner().GetRootParent()
			&& own.GetCompartmentSection() == compartment.GetCompartmentSection();
	}

	//------------------------------------------------------------------------------------------------
	override bool CanBeShownScript(IEntity user)
	{
		return STS_IsOpenTo(user) && super.CanBeShownScript(user);
	}

	//------------------------------------------------------------------------------------------------
	//! A rider is already aboard, so the door checks of a get-in do not apply.
	override bool CanBePerformedScript(IEntity user)
	{
		if (!STS_VehicleComponent.GetSeatOf(user))
			return super.CanBePerformedScript(user);

		return STS_CanTakeTarget(user);
	}

	protected bool STS_CanTakeTarget(IEntity user)
	{
		BaseCompartmentSlot compartment = GetCompartmentSlot();
		if (compartment.GetOccupant())
		{
			SetCannotPerformReason("#AR-UserAction_SeatOccupied");
			return false;
		}

		if (m_pLockComp && m_pLockComp.IsLocked(user, compartment))
		{
			SetCannotPerformReason(m_pLockComp.GetCannotPerformReason(user));
			return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(pUserEntity);
		BaseCompartmentSlot compartment = GetCompartmentSlot();
		SCR_CharacterControllerComponent controller;
		if (character)
			controller = SCR_CharacterControllerComponent.Cast(character.GetCharacterController());

		if (controller && compartment && controller.STS_Board(compartment))
			return;

		super.PerformAction(pOwnerEntity, pUserEntity);
	}
}

modded class SCR_SwitchSeatAction
{
	override bool CanBeShownScript(IEntity user)
	{
		if (!STS_IsOpenTo(user))
			return false;

		STS_Seat riding = STS_VehicleComponent.GetSeatOf(user);
		if (!riding)
			return super.CanBeShownScript(user);

		// The native switch action looks up the source through CompartmentAccess.
		// An attached passenger still belongs to the source seat's section.
		BaseCompartmentSlot source = riding.GetCompartment();
		BaseCompartmentSlot target = GetCompartmentSlot();
		if (!source || source == target || target.GetOccupant())
			return false;

		ChimeraCharacter rider = ChimeraCharacter.Cast(user);
		CompartmentAccessComponent access = rider.GetCompartmentAccessComponent();
		if (access.IsGettingIn() || access.IsGettingOut() || access.IsSwitchingSeatsAnim())
			return false;

		VehicleControllerComponent controller = VehicleControllerComponent.Cast(source.GetController());
		if (controller && !controller.CanSwitchSeat())
			return false;

		bool inMainCompartment = source.GetOwner() == source.GetOwner().GetRootParent();
		return (!m_bPilotOnly || inMainCompartment) && (!m_bCargoOnly || !inMainCompartment);
	}

	override bool CanBePerformedScript(IEntity user)
	{
		if (!STS_VehicleComponent.GetSeatOf(user))
			return super.CanBePerformedScript(user);

		return CanBeShownScript(user) && STS_CanTakeTarget(user);
	}
}

modded class SCR_GetOutAction
{
	// The stock action normally checks speed after the character is inside the compartment.
	bool STS_AllowsExitSpeed()
	{
		Vehicle vehicle = Vehicle.Cast(GetOwner().GetRootParent());
		return !vehicle || !vehicle.GetPhysics() || vehicle.GetPhysics().GetVelocity().LengthSq() <= MAX_GETOUT_SPEED_METER_PER_SEC_SQ;
	}
}

modded class SCR_InteractionHandlerComponent
{
	override protected bool DoIntersectCheck(IEntity controlledEntity)
	{
		if (super.DoIntersectCheck(controlledEntity))
			return true;

		STS_Seat seat = STS_VehicleComponent.GetSeatOf(controlledEntity);
		return seat && seat.GetCompartment();
	}
}

modded class SCR_OpenVehicleDoorUserAction
{
	override bool CanBePerformedScript(IEntity user)
	{
		if (super.CanBePerformedScript(user))
			return true;

		IEntity mount = STS_Seat.LinkMountForDoorCheck(this, user);
		if (!mount)
			return false;

		bool allowed = super.CanBePerformedScript(user);
		GetOwner().RemoveChild(mount, true);
		return allowed;
	}

	override bool CanBeShownScript(IEntity user)
	{
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(user);
		return (!seat || seat.GetVehicle() == GetOwner()) && super.CanBeShownScript(user);
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!STS_Seat.OperateDoorFromSeat(pOwnerEntity, pUserEntity, GetDoorIndex(), true))
			super.PerformAction(pOwnerEntity, pUserEntity);
	}
}

modded class SCR_CloseVehicleDoorUserAction
{
	override bool CanBePerformedScript(IEntity user)
	{
		if (super.CanBePerformedScript(user))
			return true;

		IEntity mount = STS_Seat.LinkMountForDoorCheck(this, user);
		if (!mount)
			return false;

		bool allowed = super.CanBePerformedScript(user);
		GetOwner().RemoveChild(mount, true);
		return allowed;
	}

	override bool CanBeShownScript(IEntity user)
	{
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(user);
		return (!seat || seat.GetVehicle() == GetOwner()) && super.CanBeShownScript(user);
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!STS_Seat.OperateDoorFromSeat(pOwnerEntity, pUserEntity, GetDoorIndex(), false))
			super.PerformAction(pOwnerEntity, pUserEntity);
	}
}
