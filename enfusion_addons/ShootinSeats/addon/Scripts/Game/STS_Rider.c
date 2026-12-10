//! A character on a shootin' seat (STS_VehicleComponent). The seat state lives here on every
//! machine. On the rider's own machine this also asks the server for seats, makes the compartment
//! calls the engine takes only from that machine, and applies the seated rules to the controls.
modded class SCR_CharacterControllerComponent
{
	protected static const string STS_CONTEXT = "STS_RiderContext";
	protected static const string STS_POSE = "STS_Pose";
	protected static const string STS_FOOT_POINTS = "STS_FootPoints";
	//! The engine refuses to let a character out of a compartment for a moment after a get-in or a
	//! seat switch, so leaving for a seat is tried this often, this many times. Seconds.
	protected static const float STS_RETRY_SECONDS = 0.3;
	protected static const int STS_RETRIES = 10;
	//! How long a rider who got off through their compartment has to jump out of it. Seconds.
	protected static const float STS_JUMP_OUT_SECONDS = 3;
	//! Keys left to the vehicle while seated, and what a rider may not do.
	protected static const ref array<string> STS_BLOCKED_ACTIONS = {
		"CharacterJump", "CharacterRoll",
		"CharacterStand", "CharacterCrouch", "CharacterProne", "CharacterStandCrouchToggle", "CharacterStandProneToggle",
		"CharacterLeanLeft", "CharacterLeanRight", "CharacterLeanToggleLeft", "CharacterLeanToggleRight",
		"CharacterWeaponBipod", "CharacterWeaponDeploy", "CharacterMelee"
	};

	//! The seat the character is attached to on this machine.
	protected STS_Seat m_STSSeat;
	protected TAnimGraphVariable m_iSTSPose = -1;
	protected TAnimGraphVariable m_iSTSFootPoints = -1;
	//! Own machine: the vehicle whose seat the character has asked to leave, until the server has
	//! taken them off it.
	protected IEntity m_STSLeaving;
	//! Own machine: seconds left to jump out of the compartment boarded to get off. No seat is
	//! taken meanwhile.
	protected float m_fSTSJumpOut;
	protected float m_fSTSRetry;
	protected int m_iSTSRetries;
	//! Own machine: a compartment holstered the weapon, and the exit onto a seat does not give it
	//! back.
	protected bool m_bSTSDrawWeapon;

	//------------------------------------------------------------------------------------------------
	//! The seat the character is attached to on this machine, or null.
	STS_Seat STS_GetSeat()
	{
		return m_STSSeat;
	}

	//------------------------------------------------------------------------------------------------
	//! Own machine: whether the character is getting off and takes no seat for now.
	bool STS_IsLeaving()
	{
		if (m_fSTSJumpOut > 0)
			return true;

		if (!m_STSLeaving)
			return false;

		STS_VehicleComponent vehicle = STS_VehicleComponent.Find(m_STSLeaving);
		if (vehicle && vehicle.FindSeatOf(GetOwner()))
			return true;

		m_STSLeaving = null;
		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Own machine: boards a compartment the way a get-in or switch-seat prompt asks. False when the
	//! prompt should do what it always does.
	bool STS_Board(notnull BaseCompartmentSlot compartment)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		STS_Seat seat = STS_VehicleComponent.FindSeat(compartment);
		if (m_STSSeat)
		{
			if (seat)
				STS_AskSeat(seat);
			else
				STS_LeaveInto(compartment);

			return true;
		}

		if (!seat || !STS_IsOwner() || !IsPlayerControlled())
			return false;

		// Only boarding a compartment clears the engine's link to a deck the character stands on.
		// STS_OnCompartmentEntered moves them onto the seat once they are in.
		if (!character.IsInVehicle() && GetAnimationComponent().PhysicsIsLinked())
			return false;

		STS_AskSeat(seat);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Own machine: asks the server for the seat.
	void STS_AskSeat(notnull STS_Seat seat)
	{
		RplComponent replication = RplComponent.Cast(seat.GetVehicle().FindComponent(RplComponent));
		if (replication && !STS_IsLeaving())
			Rpc(STS_RpcAskSeat, replication.Id(), seat.GetIndex());
	}

	//------------------------------------------------------------------------------------------------
	//! Own machine: gets off the seat, as JumpOut does. A compartment's seat boards the compartment
	//! and jumps out of it, so the vehicle's own exit applies. Any other seat puts the rider at its
	//! exit point. False when the engine refuses, as it does for a moment after a get-out.
	bool STS_GetOff()
	{
		STS_Seat seat = m_STSSeat;
		if (!seat || !STS_IsOwner())
			return false;

		if (seat.GetCompartment())
		{
			if (!STS_LeaveInto(seat.GetCompartment()))
				return false;

			m_fSTSJumpOut = STS_JUMP_OUT_SECONDS;
			return true;
		}

		STS_AskLeave(seat.GetVehicle());
		STS_VehicleComponent vehicle = STS_VehicleComponent.Find(seat.GetVehicle());
		if (vehicle)
			vehicle.Detach(seat);

		vector exit[4];
		if (seat.GetExitTransform(exit))
			ChimeraCharacter.Cast(GetOwner()).Teleport(exit);

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Own machine: leaves the seat for a compartment of the same vehicle. The seat holds the rider
	//! until the engine has them in the compartment (STS_OnCompartmentEntered). False when the
	//! engine refuses, as it does for a moment after a get-out.
	bool STS_LeaveInto(notnull BaseCompartmentSlot compartment)
	{
		if (!m_STSSeat || !STS_IsOwner())
			return false;

		return ChimeraCharacter.Cast(GetOwner()).GetCompartmentAccessComponent().GetInVehicle(compartment.GetOwner(), compartment, true, -1, ECloseDoorAfterActions.INVALID, false);
	}

	//------------------------------------------------------------------------------------------------
	//! Own machine: takes the character out of the compartment they sit in, onto the seat the
	//! server has them on. The body is taken out of the simulation first: a frame later it has
	//! already begun to fall.
	void STS_LeaveCompartmentFor(notnull STS_Seat seat, float timeSlice)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		if (access.IsGettingIn() || access.IsGettingOut())
			return;

		m_fSTSRetry -= timeSlice;
		if (m_fSTSRetry > 0)
			return;

		vector transform[4];
		seat.GetSeatTransform(transform);
		STS_SetBodySimulated(false);
		if (access.GetOutVehicle_NoDoor(transform, false, false))
		{
			m_fSTSRetry = 0;
			m_iSTSRetries = 0;
			return;
		}

		m_fSTSRetry = STS_RETRY_SECONDS;
		m_iSTSRetries++;
		if (m_iSTSRetries < STS_RETRIES)
			return;

		// The compartment keeps them: the server drops the seat.
		m_fSTSRetry = 0;
		m_iSTSRetries = 0;
		GetAnimationComponent().PhysicsEnableGravity(true);
		STS_AskLeave(seat.GetVehicle());
	}

	//------------------------------------------------------------------------------------------------
	//! Every machine: a rider the engine has put in a compartment comes off their seat. On their
	//! own machine, any other player who lands in a compartment that has a seat, however they got
	//! there, moves onto it.
	void STS_OnCompartmentEntered(BaseCompartmentSlot compartment)
	{
		if (m_STSSeat)
		{
			IEntity vehicle = m_STSSeat.GetVehicle();
			STS_VehicleComponent seats = STS_VehicleComponent.Find(vehicle);
			if (seats)
				seats.Detach(m_STSSeat);

			if (STS_IsOwner())
				STS_AskLeave(vehicle);

			return;
		}

		STS_Seat seat = STS_VehicleComponent.FindSeat(compartment);
		if (seat && STS_IsOwner() && IsPlayerControlled())
			STS_AskSeat(seat);
	}

	//------------------------------------------------------------------------------------------------
	//! Every machine: the character has been attached to the seat.
	void STS_Sit(notnull STS_Seat seat, bool fromCompartment)
	{
		m_STSSeat = seat;
		STS_SetBodySimulated(false);
		STS_SetPose(seat.m_ePose, seat.HasFootPoints());
		if (!STS_IsOwner())
			return;

		m_fSTSRetry = 0;
		m_iSTSRetries = 0;
		m_bSTSDrawWeapon = fromCompartment;
		if (GetStance() != ECharacterStance.STAND)
			SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOERECTED);

		SetSafety(false, true);
		BaseWeaponManagerComponent weapons = GetWeaponManagerComponent();
		if (weapons && weapons.GetCurrentWeapon() && !IsWeaponRaised())
			SetWeaponRaised(true);
	}

	//------------------------------------------------------------------------------------------------
	//! Every machine: the seat has let go of the character. The body of one who already sits in a
	//! compartment is the engine's.
	void STS_Stand()
	{
		m_STSSeat = null;
		STS_SetPose(0, false);
		if (!ChimeraCharacter.Cast(GetOwner()).GetCompartmentAccessComponent().GetCompartment())
			STS_SetBodySimulated(true);
	}

	//------------------------------------------------------------------------------------------------
	protected void STS_AskLeave(notnull IEntity vehicle)
	{
		m_STSLeaving = vehicle;
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (replication)
			Rpc(STS_RpcAskLeave, replication.Id());
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void STS_RpcAskSeat(RplId vehicleId, int seatIndex)
	{
		STS_VehicleComponent vehicle = STS_FindVehicle(vehicleId);
		if (!vehicle)
			return;

		array<STS_Seat> seats = vehicle.GetSeats();
		if (seatIndex >= 0 && seatIndex < seats.Count())
			vehicle.SeatRider(GetOwner(), seats[seatIndex]);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void STS_RpcAskLeave(RplId vehicleId)
	{
		STS_VehicleComponent vehicle = STS_FindVehicle(vehicleId);
		if (vehicle)
			vehicle.ReleaseRider(GetOwner());
	}

	//------------------------------------------------------------------------------------------------
	protected STS_VehicleComponent STS_FindVehicle(RplId vehicleId)
	{
		RplComponent replication = RplComponent.Cast(Replication.FindItem(vehicleId));
		if (!replication)
			return null;

		return STS_VehicleComponent.Find(replication.GetEntity());
	}

	//------------------------------------------------------------------------------------------------
	protected bool STS_IsOwner()
	{
		RplComponent replication = ChimeraCharacter.Cast(GetOwner()).GetRplComponent();
		return !replication || replication.IsOwner();
	}

	//------------------------------------------------------------------------------------------------
	//! An attached character's body is out of the simulation: an active one jitters against the
	//! vehicle, and one in the air counts as falling, which blocks firing.
	protected void STS_SetBodySimulated(bool simulated)
	{
		GetAnimationComponent().PhysicsEnableGravity(simulated);
		Physics physics = GetOwner().GetPhysics();
		if (!physics)
			return;

		if (simulated)
			physics.SetActive(ActiveState.ACTIVE);
		else
			physics.SetActive(ActiveState.INACTIVE);
	}

	//------------------------------------------------------------------------------------------------
	protected void STS_SetPose(int pose, bool footPoints)
	{
		CharacterAnimationComponent animation = GetAnimationComponent();
		if (m_iSTSPose == -1)
		{
			m_iSTSPose = animation.BindVariableInt(STS_POSE);
			m_iSTSFootPoints = animation.BindVariableBool(STS_FOOT_POINTS);
		}

		animation.SetSharedVariableInt(m_iSTSPose, pose, true);
		animation.SetSharedVariableBool(m_iSTSFootPoints, footPoints, true);
	}

	//------------------------------------------------------------------------------------------------
	override void OnPrepareControls(IEntity owner, ActionManager am, float dt, bool player)
	{
		if (player && m_fSTSJumpOut > 0)
			STS_JumpOutOfCompartment(dt);

		if (player && m_STSSeat)
			STS_PrepareRiderControls();

		super.OnPrepareControls(owner, am, dt, player);
	}

	//------------------------------------------------------------------------------------------------
	//! Leaves the compartment a rider boarded to get off, once the engine has them seated in it:
	//! by its jump-out, or by its get-out where the vehicle offers no jump-out, as when it stands.
	protected void STS_JumpOutOfCompartment(float timeSlice)
	{
		m_fSTSJumpOut -= timeSlice;
		CompartmentAccessComponent access = ChimeraCharacter.Cast(GetOwner()).GetCompartmentAccessComponent();
		BaseCompartmentSlot compartment = access.GetCompartment();
		if (!compartment || access.IsGettingIn())
			return;

		// The engine refuses an exit for a moment after a get-in, so this is tried until it starts.
		if (!access.IsGettingOut())
		{
			CompartmentUserAction action = compartment.GetJumpOutAction();
			if (!action || !action.CanBePerformed(GetOwner()))
				action = compartment.GetGetOutAction();

			if (action && action.CanBePerformed(GetOwner()))
				action.PerformAction(compartment.GetOwner(), GetOwner());
			else if (!action && access.CanGetOutVehicle())
				access.GetOutVehicle(EGetOutType.ANIMATED, -1, ECloseDoorAfterActions.INVALID, false);
		}

		if (access.IsGettingOut() || !access.GetCompartment())
			m_fSTSJumpOut = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! The seated rules, before the character reads its controls. The base game reads JumpOut only
	//! for a character in a compartment, so the rider's own context keeps it live.
	protected void STS_PrepareRiderControls()
	{
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext(STS_CONTEXT);
		foreach (string action : STS_BLOCKED_ACTIONS)
		{
			input.ResetAction(action);
		}

		if (input.GetActionTriggered("JumpOut"))
		{
			STS_GetOff();
			return;
		}

		BaseWeaponManagerComponent weapons = GetWeaponManagerComponent();
		if (weapons && !IsChangingItem())
		{
			BaseWeaponComponent weapon = weapons.GetCurrentWeapon();
			if (weapon && !STS_IsRiderWeapon(weapon))
				SelectWeapon(null);
			else if (!weapon && m_bSTSDrawWeapon)
				STS_DrawWeapon(weapons);
		}

		GetInputContext().ToggleWeaponObstruction(m_STSSeat.m_bNativeWeaponObstruction);
	}

	//------------------------------------------------------------------------------------------------
	//! Rifles, machine guns, sniper rifles and pistols only.
	protected bool STS_IsRiderWeapon(notnull BaseWeaponComponent weapon)
	{
		EWeaponType type = weapon.GetWeaponType();
		return type == EWeaponType.WT_RIFLE || type == EWeaponType.WT_MACHINEGUN || type == EWeaponType.WT_SNIPERRIFLE || type == EWeaponType.WT_HANDGUN;
	}

	//------------------------------------------------------------------------------------------------
	//! Draws the first weapon a rider may hold. Tried until the engine takes it.
	protected void STS_DrawWeapon(notnull BaseWeaponManagerComponent weapons)
	{
		array<IEntity> carried = {};
		weapons.GetWeaponsList(carried);
		foreach (IEntity entity : carried)
		{
			BaseWeaponComponent weapon = BaseWeaponComponent.Cast(entity.FindComponent(BaseWeaponComponent));
			if (!weapon || !STS_IsRiderWeapon(weapon))
				continue;

			if (TryEquipRightHandItem(entity, EEquipItemType.EEquipTypeWeapon, false))
				m_bSTSDrawWeapon = false;

			return;
		}

		m_bSTSDrawWeapon = false;
	}

	//------------------------------------------------------------------------------------------------
	//! The seated rules, once the character has read its controls: no walking, and the aim held
	//! inside the seat's yaw limit.
	override void OnApplyControls(IEntity owner, float timeSlice)
	{
		super.OnApplyControls(owner, timeSlice);
		if (!m_STSSeat)
			return;

		CharacterInputContext context = GetInputContext();
		context.SetMovement(0, vector.Zero);

		// Attached characters read their controls in their physical parent's frame.
		vector seatWorld[4], parent[4], seatLocal[4];
		m_STSSeat.GetSeatTransform(seatWorld);
		GetAnimationComponent().PhysicsGetParentTransform(parent);
		Math3D.MatrixInvMultiply4(parent, seatWorld, seatLocal);
		float heading = Math3D.MatrixToAngles(seatLocal)[0];
		vector aim = context.GetAimingAngles();
		float offset = Math.MapAngle(aim[0] * Math.RAD2DEG - heading);
		aim[0] = (heading + Math.Clamp(offset, -m_STSSeat.m_fAimYawLimit, m_STSSeat.m_fAimYawLimit)) * Math.DEG2RAD;
		context.SetAimingAngles(aim);
		// The heading stays the seat's, or the whole seated body turns to follow the weapon.
		context.SetHeadingAngle(heading * Math.DEG2RAD);
		SetHeadingAngle(heading * Math.DEG2RAD, false);
	}

	//------------------------------------------------------------------------------------------------
	//! A player given a character that already sits in a compartment with a seat, as a spawn in a
	//! vehicle does, moves onto the seat.
	override protected void OnControlledByPlayer(IEntity owner, bool controlled)
	{
		super.OnControlledByPlayer(owner, controlled);
		CompartmentAccessComponent access = ChimeraCharacter.Cast(owner).GetCompartmentAccessComponent();
		if (controlled && access)
			STS_OnCompartmentEntered(access.GetCompartment());
	}
}

modded class SCR_CompartmentAccessComponent
{
	//------------------------------------------------------------------------------------------------
	override protected void OnCompartmentEntered(IEntity targetEntity, BaseCompartmentManagerComponent manager, int mgrID, int slotID, bool move)
	{
		super.OnCompartmentEntered(targetEntity, manager, mgrID, slotID, move);
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		if (!character || !manager)
			return;

		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(character.GetCharacterController());
		if (controller)
			controller.STS_OnCompartmentEntered(manager.FindCompartment(slotID, mgrID));
	}

	//------------------------------------------------------------------------------------------------
	override protected void OnCompartmentLeft(IEntity targetEntity, BaseCompartmentManagerComponent manager, int mgrID, int slotID, bool move)
	{
		super.OnCompartmentLeft(targetEntity, manager, mgrID, slotID, move);
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		STS_VehicleComponent vehicle;
		if (manager)
			vehicle = STS_VehicleComponent.Find(manager.GetOwner());

		if (character && vehicle)
			vehicle.OnCompartmentLeft(character);
	}
}

//! An attached character hangs in the air as far as the engine can tell, and would be sent into
//! the fall command, which blocks firing. A rider never falls. Overriding these events replaces the
//! engine's own handling, which everyone else still gets through the Default calls.
modded class SCR_CharacterCommandHandlerComponent
{
	//------------------------------------------------------------------------------------------------
	protected bool STS_IsSeated()
	{
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(GetControllerComponent());
		return controller && controller.STS_GetSeat();
	}

	//------------------------------------------------------------------------------------------------
	override bool HandleFalling(CharacterInputContext pInputCtx, float pDt, int pCurrentCommandID)
	{
		if (!STS_IsSeated())
			return HandleFallingDefault(pInputCtx, pDt, pCurrentCommandID);

		if (pCurrentCommandID != ECharacterCommandIDs.FALL)
			return false;

		StartCommand_Move();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override bool HandleFinishedCommands(bool pCurrentCommandFinished)
	{
		if (!STS_IsSeated())
			return HandleFinishedCommandsDefault(pCurrentCommandFinished);

		if (!pCurrentCommandFinished)
			return false;

		StartCommand_Move();
		return true;
	}
}

//! A rider places no items and plays no emotes.
modded class SCR_ItemPlacementComponent
{
	//------------------------------------------------------------------------------------------------
	override protected void StartPlaceItem()
	{
		if (!STS_VehicleComponent.GetSeatOf(SCR_PlayerController.GetLocalControlledEntity()))
			super.StartPlaceItem();
	}
}

[BaseContainerProps(), SCR_BaseGroupCommandTitleField("m_sCommandName")]
modded class SCR_EmoteBaseCommand
{
	//------------------------------------------------------------------------------------------------
	override bool CanBePerformed(notnull SCR_ChimeraCharacter user)
	{
		return !STS_VehicleComponent.GetSeatOf(user) && super.CanBePerformed(user);
	}
}
