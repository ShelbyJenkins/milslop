//! Supplies an animation graph attachment while the rider's movement command keeps the upper body controllable.
class STS_SeatedAnimation : ScriptedCommand
{
	protected static const string BINDING = "STS_SeatedVehicle";

	void STS_SeatedAnimation(BaseAnimPhysComponent pAnimPhysComponent, ResourceName graph, ResourceName instance, string startNode)
	{
		PreAnim_SetAttachment(BINDING, graph, instance, startNode);
	}

	void Detach()
	{
		PreAnim_SetAttachment(BINDING, "", "", "");
	}
}

//! A character on a shootin' seat (STS_VehicleComponent). The seat state lives here on every
//! machine. On the rider's own machine this also asks the server for seats, makes the compartment
//! calls the engine takes only from that machine, and applies the seated rules to the controls.
modded class SCR_CharacterControllerComponent
{
	protected static const string STS_CONTEXT = "STS_RiderContext";
	protected static const string STS_POSE = "STS_Pose";
	protected static const string STS_FOOT_POINTS = "STS_FootPoints";
	//! The UH-1H's door and entry animation can keep the compartment busy for over four seconds.
	protected static const float STS_RETRY_SECONDS = 0.3;
	protected static const int STS_RETRIES = 20;
	//! Maximum wait for the native compartment to accept an exit. Seconds.
	protected static const float STS_EXIT_SECONDS = 3;
	//! Keys left to the vehicle while seated, and what a rider may not do.
	protected static const ref array<string> STS_BLOCKED_ACTIONS = {
		"CharacterJump", "CharacterRoll",
		"CharacterStand", "CharacterCrouch", "CharacterProne", "CharacterStandCrouchToggle", "CharacterStandProneToggle",
		"CharacterLeanLeft", "CharacterLeanRight", "CharacterLeanToggleLeft", "CharacterLeanToggleRight",
		"CharacterWeaponBipod", "CharacterWeaponDeploy"
	};

	//! The seat the character is attached to on this machine.
	protected STS_Seat m_STSSeat;
	//! On the server the owner's seat request can arrive before the engine reports the native entry.
	protected STS_Seat m_STSPendingEntry;
	protected TAnimGraphVariable m_iSTSPose = -1;
	protected TAnimGraphVariable m_iSTSFootPoints = -1;
	protected ref STS_SeatedAnimation m_STSSeatAnimation;
	//! Own machine: the vehicle whose seat the character has asked to leave, until the server has
	//! taken them off it.
	protected IEntity m_STSLeaving;
	//! Own machine: the normal exit keeps its seat reserved until the native action starts.
	protected STS_Seat m_STSNormalExit;
	protected float m_fSTSExit;
	protected float m_fSTSRetry;
	protected int m_iSTSRetries;
	//! Own machine: a compartment holstered the weapon, and the exit onto a seat does not give it
	//! back.
	protected bool m_bSTSDrawWeapon;
	protected bool m_bSTSObstructionOverridden;
	protected bool m_bSTSObstructionBeforeSeat;
	protected bool m_bSTSDoorInput;
	protected bool m_bSTSAimingThroughWindow;
	protected float m_fSTSWindowLowerTime;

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
		if (m_fSTSExit > 0)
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

		// From outside, the compartment plays its door and get-in animations before
		// STS_OnCompartmentEntered asks for the shooting seat.
		if (!seat || !character.IsInVehicle() || !STS_IsOwner() || !IsPlayerControlled())
			return false;

		STS_AskSeat(seat);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Own machine: asks the server for the seat.
	void STS_AskSeat(notnull STS_Seat seat, bool enteredCompartment = false)
	{
		RplComponent replication = RplComponent.Cast(seat.GetVehicle().FindComponent(RplComponent));
		if (replication && !STS_IsLeaving())
			Rpc(STS_RpcAskSeat, replication.Id(), seat.GetIndex(), enteredCompartment);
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

			m_fSTSExit = STS_EXIT_SECONDS;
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
	protected void STS_RequestGetOut()
	{
		BaseCompartmentSlot compartment = m_STSSeat.GetCompartment();
		if (!compartment || m_fSTSExit > 0)
			return;

		SCR_GetOutAction action = SCR_GetOutAction.Cast(compartment.GetGetOutAction());
		if (action && action.Type() == SCR_GetOutAction && !action.STS_AllowsExitSpeed())
			return;

		// GetInVehicle can announce entry before it returns.
		m_STSNormalExit = m_STSSeat;
		m_fSTSExit = STS_EXIT_SECONDS;
		if (!STS_LeaveInto(compartment))
		{
			m_STSNormalExit = null;
			m_fSTSExit = 0;
		}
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
		STS_Seat pending = m_STSPendingEntry;
		m_STSPendingEntry = null;
		if (m_STSSeat)
		{
			IEntity vehicle = m_STSSeat.GetVehicle();
			STS_VehicleComponent seats = STS_VehicleComponent.Find(vehicle);
			if (seats)
				seats.Detach(m_STSSeat);

			if (STS_IsOwner() && (!m_STSNormalExit || m_STSNormalExit.GetCompartment() != compartment))
				STS_AskLeave(vehicle);

			return;
		}

		STS_Seat seat = STS_VehicleComponent.FindSeat(compartment);
		if (!seat)
			return;

		if (seat == pending)
			STS_VehicleComponent.Find(seat.GetVehicle()).SeatRider(GetOwner(), seat);
		else if (STS_IsOwner() && IsPlayerControlled())
			STS_AskSeat(seat, true);
	}

	//------------------------------------------------------------------------------------------------
	//! Every machine: the character has been attached to the seat.
	void STS_Sit(notnull STS_Seat seat, bool fromCompartment)
	{
		m_STSSeat = seat;
		STS_SetBodySimulated(false);
		STS_SetPose(seat.m_ePose, seat.HasFootPoints());
		STS_UseSeatAnimation(seat);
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
		m_fSTSRetry = 0;
		STS_SetDoorInput(false);
		if (m_STSSeatAnimation)
		{
			m_STSSeatAnimation.Detach();
			m_STSSeatAnimation = null;
		}
		m_STSSeat = null;
		m_bSTSAimingThroughWindow = false;
		m_fSTSWindowLowerTime = 0;
		if (m_bSTSObstructionOverridden)
		{
			GetInputContext().ToggleWeaponObstruction(m_bSTSObstructionBeforeSeat);
			m_bSTSObstructionOverridden = false;
		}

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
	protected void STS_RpcAskSeat(RplId vehicleId, int seatIndex, bool enteredCompartment)
	{
		m_STSPendingEntry = null;
		STS_VehicleComponent vehicle = STS_FindVehicle(vehicleId);
		if (!vehicle)
			return;

		array<ref STS_Seat> seats = vehicle.GetSeats();
		if (seatIndex < 0 || seatIndex >= seats.Count())
			return;

		STS_Seat seat = seats[seatIndex];
		if (enteredCompartment && seat.GetCompartment() && seat.GetCompartment().GetOccupant() != GetOwner())
		{
			m_STSPendingEntry = seat;
			return;
		}
		vehicle.SeatRider(GetOwner(), seat);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void STS_RpcAskLeave(RplId vehicleId)
	{
		m_STSPendingEntry = null;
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
	protected void STS_UseSeatAnimation(notnull STS_Seat seat)
	{
		BaseCompartmentSlot slot = seat.GetCompartment();
		if (!slot || System.IsConsoleApp())
			return;

		int seatType;
		if (!seat.GetAnimationSeatType(seatType))
			return;

		CompartmentAnimationComponent source = CompartmentAnimationComponent.Cast(slot.GetOwner().FindComponent(CompartmentAnimationComponent));
		if (!source)
			return;

		BaseContainer settings = source.GetComponentSource(slot.GetOwner());
		if (!settings)
			return;

		BaseContainer passenger = settings.GetObject("AnimInjection");
		ResourceName graph, instance;
		if (!passenger || !passenger.Get("AnimGraph", graph) || graph.IsEmpty() || !passenger.Get("AnimInstance", instance) || instance.IsEmpty())
			return;

		string startNode;
		if (!passenger.Get("StartNode", startNode) || startNode.IsEmpty())
			return;

		CharacterAnimationComponent animation = GetAnimationComponent();
		animation.SetSharedVariableInt(animation.BindVariableInt("STS_SelectedSeat"), seatType, true);
		m_STSSeatAnimation = new STS_SeatedAnimation(animation, graph, instance, startNode);
	}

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
		STS_SetDoorInput(player && m_STSSeat && m_STSSeat.GetCompartment());
		if (player && m_fSTSExit > 0)
			STS_ExitCompartment(dt);

		if (player && m_STSSeat)
			STS_PrepareRiderControls();

		super.OnPrepareControls(owner, am, dt, player);
	}

	protected void STS_SetDoorInput(bool enabled)
	{
		if (m_bSTSDoorInput == enabled)
			return;

		m_bSTSDoorInput = enabled;
		InputManager input = GetGame().GetInputManager();
		if (enabled)
			input.AddActionListener("VehicleDoorToggle", EActionTrigger.DOWN, STS_OnDoorToggle);
		else
			input.RemoveActionListener("VehicleDoorToggle", EActionTrigger.DOWN, STS_OnDoorToggle);
	}

	protected void STS_OnDoorToggle(float value, EActionTrigger trigger)
	{
		if (m_STSSeat && SCR_PlayerController.GetLocalControlledEntity() == GetOwner())
			m_STSSeat.ToggleDoor();
	}

	override void OnDelete(IEntity owner)
	{
		STS_SetDoorInput(false);
		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	//! Once the rider occupies the compartment, the chosen native action controls the exit.
	protected void STS_ExitCompartment(float timeSlice)
	{
		m_fSTSExit -= timeSlice;
		CompartmentAccessComponent access = ChimeraCharacter.Cast(GetOwner()).GetCompartmentAccessComponent();
		BaseCompartmentSlot compartment = access.GetCompartment();
		if (!compartment || access.IsGettingIn())
		{
			if (m_fSTSExit <= 0)
				m_STSNormalExit = null;
			// A rapid exit can return true from GetInVehicle without ever entering the compartment.
			else if (m_STSSeat && m_STSSeat.GetCompartment() && !access.IsGettingIn() && !access.IsGettingOut())
			{
				m_fSTSRetry += timeSlice;
				if (m_fSTSRetry >= STS_RETRY_SECONDS)
				{
					m_fSTSRetry = 0;
					STS_LeaveInto(m_STSSeat.GetCompartment());
				}
			}
			return;
		}

		// The engine refuses an exit for a moment after a get-in, so this is tried until it starts.
		if (!access.IsGettingOut())
		{
			CompartmentUserAction action;
			if (!m_STSNormalExit)
				action = compartment.GetJumpOutAction();
			if (!action || !action.CanBePerformed(GetOwner()))
				action = compartment.GetGetOutAction();

			if (m_STSNormalExit && (m_STSNormalExit.GetCompartment() != compartment || !CanGetOutVehicleScript()))
			{
				m_STSNormalExit = null;
				m_fSTSExit = 0;
				return;
			}

			if (action && action.CanBePerformed(GetOwner()))
				action.PerformAction(compartment.GetOwner(), GetOwner());
			else if (!action && access.CanGetOutVehicle())
				access.GetOutVehicle(EGetOutType.ANIMATED, -1, ECloseDoorAfterActions.INVALID, false);
			else if (m_STSNormalExit)
				m_fSTSExit = 0;
		}

		if (access.IsGettingOut() || !access.GetCompartment())
		{
			if (m_STSNormalExit)
				STS_AskLeave(m_STSNormalExit.GetVehicle());
			m_fSTSExit = 0;
		}
		if (m_fSTSExit <= 0)
			m_STSNormalExit = null;
	}

	//------------------------------------------------------------------------------------------------
	//! The seated rules, before the character reads its controls. The base game reads vehicle exits only
	//! for a character in a compartment, so the rider's own context keeps it live.
	protected void STS_PrepareRiderControls()
	{
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext(STS_CONTEXT);
		if (m_STSSeat.GetCompartment())
			input.ActivateContext("STS_CompartmentExitContext");
		foreach (string action : STS_BLOCKED_ACTIONS)
		{
			// Suppress the character command without resetting click/hold filters on a shared key.
			if (input.GetActionValue(action) != 0)
				input.SetActionValue(action, 0);
		}

		if (input.GetActionTriggered("JumpOut"))
		{
			STS_GetOff();
			return;
		}
		if (input.GetActionTriggered("GetOut") && m_STSSeat.GetCompartment())
		{
			STS_RequestGetOut();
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

		if (!m_bSTSObstructionOverridden)
		{
			m_bSTSObstructionBeforeSeat = GetInputContext().IsWeaponObstructionEnabled();
			m_bSTSObstructionOverridden = true;
		}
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
		if (m_bSTSObstructionOverridden)
			STS_ApplyWeaponObstruction(context, timeSlice);
	}

	protected void STS_ApplyWeaponObstruction(notnull CharacterInputContext context, float timeSlice)
	{
		bool obstruct = m_STSSeat.UseWeaponObstruction(ChimeraCharacter.Cast(GetOwner()));
		bool throughWindow = m_STSSeat.m_bNativeWeaponObstruction && !obstruct;
		// Disabling native obstruction freezes the current barrel pose. Let a fully
		// retracted weapon lower first so it can rise through the opening.
		if (throughWindow && !m_bSTSAimingThroughWindow && context.WeaponIsRaisedOrADS() && GetWeaponObstructedState() == EWeaponObstructedState.FULLY_OBSTRUCTED_CANT_FIRE)
			m_fSTSWindowLowerTime = 0.65;

		m_bSTSAimingThroughWindow = throughWindow;
		if (!throughWindow)
			m_fSTSWindowLowerTime = 0;
		if (m_fSTSWindowLowerTime > 0)
		{
			m_fSTSWindowLowerTime -= timeSlice;
			context.SetRaiseWeapon(false);
			obstruct = true;
		}
		context.ToggleWeaponObstruction(obstruct);
	}

	//------------------------------------------------------------------------------------------------
	//! A player given a character that already sits in a compartment with a seat, as a spawn in a
	//! vehicle does, moves onto the seat.
	override protected void OnControlledByPlayer(IEntity owner, bool controlled)
	{
		super.OnControlledByPlayer(owner, controlled);
		if (!controlled)
		{
			m_STSPendingEntry = null;
			m_STSNormalExit = null;
			m_fSTSExit = 0;
		}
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
			vehicle = STS_VehicleComponent.FindCompartmentVehicle(manager.GetOwner());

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

modded class SCR_MeleeComponent
{
	protected static const float STS_MAX_VIEW_OFFSET = 0.2;
	protected static const float STS_SWING_SYNC_MS = 300;
	protected STS_WindowSeat m_STSWindowSwing, m_STSViewSeat;
	protected vector m_vSTSStrikeStart, m_vSTSStrikeDirection, m_vSTSViewOffset;
	protected float m_fSTSStrikeTime, m_fSTSViewTime;

	override void PerformAttack()
	{
		if (!m_bAttackAlreadyExecuted)
		{
			ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
			m_STSWindowSwing = STS_WindowSeat.Cast(STS_VehicleComponent.GetSeatOf(character));
			if (m_STSWindowSwing)
			{
				// The swing animates the eyes and weapon before the engine samples the hit.
				IEntity vehicle = m_STSWindowSwing.GetVehicle();
				vector eye = character.EyePosition();
				m_fSTSStrikeTime = vehicle.GetWorld().GetWorldTime();
				m_vSTSStrikeStart = vehicle.CoordToLocal(eye);
				m_vSTSStrikeDirection = vehicle.VectorToLocal(GetAimingVector(character));

				if (character == SCR_PlayerController.GetLocalControlledEntity() && !character.GetCharacterController().IsInThirdPersonView())
				{
					vector view[4];
					vehicle.GetWorld().GetCurrentCamera(view);
					Rpc(STS_RpcWindowView, vehicle.VectorToLocal(view[3] - eye));
				}
			}
		}
		super.PerformAttack();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void STS_RpcWindowView(vector offset)
	{
		m_STSViewSeat = STS_WindowSeat.Cast(STS_VehicleComponent.GetSeatOf(GetOwner()));
		m_fSTSViewTime = GetOwner().GetWorld().GetWorldTime();
		m_vSTSViewOffset = vector.Zero;
		if (offset.LengthSq() <= STS_MAX_VIEW_OFFSET * STS_MAX_VIEW_OFFSET)
			m_vSTSViewOffset = offset;
	}

	override protected bool CheckCollisionsSimple(out SCR_MeleeHitDataClass pHitData)
	{
		STS_WindowSeat seat = m_STSWindowSwing;
		m_STSWindowSwing = null;
		if (!seat || seat != STS_VehicleComponent.GetSeatOf(GetOwner()))
			return super.CheckCollisionsSimple(pHitData);

		IEntity vehicle = seat.GetVehicle();
		TraceParam trace = new TraceParam();
		vector eye = vehicle.CoordToParent(m_vSTSStrikeStart);
		vector direction = vehicle.VectorToParent(m_vSTSStrikeDirection);
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerDefs.Projectile;
		trace.Exclude = GetOwner();
		// Align the strike with the pane in view. The server still tests the entire path from the rider's eyes.
		if (m_STSViewSeat == seat && Math.AbsFloat(m_fSTSStrikeTime - m_fSTSViewTime) < STS_SWING_SYNC_MS && m_vSTSViewOffset != vector.Zero)
		{
			trace.Start = vehicle.CoordToParent(m_vSTSStrikeStart + m_vSTSViewOffset);
			trace.End = trace.Start + direction * m_fWeaponMeleeRange;
			float sight = vehicle.GetWorld().TraceMove(trace, TraceFilter);
			if (trace.TraceEnt)
			{
				vector toward = vector.Direction(eye, vector.Lerp(trace.Start, trace.End, sight));
				if (vector.Dot(toward, direction) > 0)
					direction = toward.Normalized();
			}
		}
		m_STSViewSeat = null;
		trace.Start = eye;
		trace.End = eye + direction * m_fWeaponMeleeRange;
		float fraction = vehicle.GetWorld().TraceMove(trace, TraceFilter);
		// A door can have multiple panes. Use the first vehicle surface under the original aim.
		IEntity part = trace.TraceEnt;
		while (part && part != vehicle)
			part = part.GetParent();
		if (!part)
			return super.CheckCollisionsSimple(pHitData);

		pHitData.m_Entity = trace.TraceEnt;
		pHitData.m_iColliderIndex = trace.ColliderIndex;
		pHitData.m_vHitPosition = vector.Lerp(trace.Start, trace.End, fraction);
		pHitData.m_vHitDirection = direction;
		pHitData.m_vHitNormal = trace.TraceNorm;
		pHitData.m_SurfaceProps = trace.SurfaceProps;
		pHitData.m_iNodeIndex = trace.NodeIndex;
		return true;
	}

	override protected vector GetAimingVector(notnull ChimeraCharacter character)
	{
		vector direction = super.GetAimingVector(character);
		if (!STS_VehicleComponent.GetSeatOf(character))
			return direction;

		// The stock melee trace runs in world space. A rider aims in their mount's frame.
		vector parent[4];
		character.GetAnimationComponent().PhysicsGetParentTransform(parent);
		return direction.Multiply3(parent);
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
