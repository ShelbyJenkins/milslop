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

// Each peer attaches the rider. Only the owner requests transfers and controls the character.
modded class SCR_CharacterControllerComponent
{
	protected static const string STS_CONTEXT = "STS_RiderContext";
	protected static const string STS_POSE = "STS_Pose";
	protected static const string STS_FOOT_POINTS = "STS_FootPoints";
	//! The UH-1H's door and entry animation can keep the compartment busy for over four seconds.
	protected static const float STS_RETRY_SECONDS = 0.3;
	protected static const int STS_RETRIES = 20;
	protected static const float STS_EXIT_SECONDS = 3;
	protected static const float STS_CATCH_MS = 180;
	protected static const ref array<string> STS_BLOCKED_ACTIONS = {
		"CharacterJump", "CharacterRoll",
		"CharacterStand", "CharacterCrouch", "CharacterProne", "CharacterStandCrouchToggle", "CharacterStandProneToggle",
		"CharacterLeanLeft", "CharacterLeanRight", "CharacterLeanToggleLeft", "CharacterLeanToggleRight",
		"CharacterWeaponBipod", "CharacterWeaponDeploy"
	};

	protected STS_Seat m_STSSeat;
	//! On the server the owner's seat request can arrive before the engine reports the native entry.
	protected STS_Seat m_STSPendingEntry;
	protected TAnimGraphVariable m_iSTSPose = -1;
	protected TAnimGraphVariable m_iSTSFootPoints = -1;
	protected ref STS_SeatedAnimation m_STSSeatAnimation;
	// Ignore seat requests until the server acknowledges the exit.
	protected IEntity m_STSLeaving;
	// Reserve the seat until the native exit starts.
	protected STS_Seat m_STSNormalExit;
	protected float m_fSTSExit, m_fSTSRemount;
	protected float m_fSTSRetry;
	protected int m_iSTSRetries;
	// Native boarding holsters the weapon.
	protected bool m_bSTSDrawWeapon;
	protected bool m_bSTSObstructionOverridden;
	protected bool m_bSTSObstructionBeforeSeat;
	protected bool m_bSTSDoorInput;
	protected bool m_bSTSAimingThroughWindow;
	protected TAnimGraphVariable m_iSTSWindowObstruction, m_iSTSADS;
	protected TAnimGraphVariable m_iSTSSeatTurn, m_iSTSSeatAim, m_iSTSSeatPitch, m_iSTSShoulders;
	protected TAnimGraphVariable m_iSTSHandX, m_iSTSHandY, m_iSTSHandZ;
	protected float m_fSTSSeatAim, m_fSTSShoulders;
	protected bool m_bSTSRightSeat;
	protected bool m_bSTSFrontRight;
	protected bool m_bSTSOutward;
	protected float m_fSTSWindowObstruction;
	protected vector m_vSTSWindowAim, m_vSTSPreviousWindowAim, m_vSTSEdgeAim, m_vSTSHands;
	protected float m_fSTSWindowCatch;

	STS_Seat STS_GetSeat()
	{
		return m_STSSeat;
	}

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

	//! Return false to let the native boarding action run.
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

	void STS_AskSeat(notnull STS_Seat seat, bool enteredCompartment = false)
	{
		RplComponent replication = RplComponent.Cast(seat.GetVehicle().FindComponent(RplComponent));
		if (replication && !STS_IsLeaving())
			Rpc(STS_RpcAskSeat, replication.Id(), seat.GetIndex(), enteredCompartment);
	}

	//! Jump out through the original compartment or a stand-alone mount's exit point.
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

	//! Reserve the seat until STS_OnCompartmentEntered confirms the transfer.
	bool STS_LeaveInto(notnull BaseCompartmentSlot compartment)
	{
		if (!m_STSSeat || m_fSTSRemount > 0 || !STS_IsOwner())
			return false;

		// Release the mount before the engine changes parent. Otherwise the seat's local
		// position becomes a world position for two frames during the transfer.
		ChimeraCharacter rider = ChimeraCharacter.Cast(GetOwner());
		CompartmentAccessComponent access = rider.GetCompartmentAccessComponent();
		EntitySlotInfo slot = m_STSSeat.GetSlot();
		if (slot.GetAttachedEntity() != rider)
			return false;
		slot.DetachEntity(true);
		m_fSTSRemount = STS_RETRY_SECONDS;
		bool accepted = access.GetInVehicle(compartment.GetOwner(), compartment, true, -1, ECloseDoorAfterActions.INVALID, false);
		if (!accepted && m_STSSeat)
			STS_TryRemount(rider, STS_RETRY_SECONDS);
		return accepted;
	}

	// An accepted transfer can be cancelled without a callback, even after the retry delay.
	protected void STS_TryRemount(IEntity rider, float dt)
	{
		if (m_fSTSRemount > dt)
		{
			m_fSTSRemount -= dt;
			return;
		}

		ChimeraCharacter character = ChimeraCharacter.Cast(rider);
		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		EntitySlotInfo slot = m_STSSeat.GetSlot();
		if (!access.GetCompartment() && !access.IsGettingIn() && !access.IsGettingOut() && !rider.GetParent() && !slot.GetAttachedEntity())
		{
			// As in STS_VehicleComponent.Attach: a moving vehicle has left the rider behind.
			vector seat[4];
			m_STSSeat.GetSeatTransform(seat);
			character.Teleport(seat);
			character.Update();
			slot.AttachEntity(rider);
			GetAnimationComponent().GetCommandHandler().StartCommand_Move();
		}
		if (slot.GetAttachedEntity() == rider)
			m_fSTSRemount = 0;
	}

	// Disable physics before exiting the compartment or the rider starts falling.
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

	void STS_Sit(notnull STS_Seat seat, bool fromCompartment)
	{
		m_STSSeat = seat;
		STS_SetBodySimulated(false);
		STS_SetPose(seat.m_ePose, seat.HasFootPoints());
		STS_UseSeatAnimation(seat);
		CharacterAnimationComponent anim = GetAnimationComponent();
		vector local[4];
		seat.GetSlot().GetLocalTransform(local);
		STS_WindowSeat window = STS_WindowSeat.Cast(seat);
		// Center seats and inward-facing benches tuck toward the aisle, clear of the rear doors.
		m_bSTSRightSeat = window && local[3][0] > 0.15 && local[2][0] > -0.7;
		// A passenger facing the side wall needs room below the window, along their own seat.
		m_bSTSOutward = window && Math.AbsFloat(local[2][0]) > 0.7 && local[2][0] * local[3][0] > 0;
		// A seat set on the compartment itself has no compartment name of its own.
		BaseCompartmentSlot compartment = seat.GetCompartment();
		m_bSTSFrontRight = m_bSTSRightSeat && !m_bSTSOutward && compartment && compartment.GetCompartmentName() == "Passenger_r01";
		vector tuck = "-9 6 0";
		if (m_bSTSOutward) tuck = "-28 -69 0";
		else if (m_bSTSRightSeat) tuck = "-71 -12 0";
		anim.SetSharedVariableFloat(anim.BindVariableFloat("STS_TuckYaw"), tuck[0], true);
		anim.SetSharedVariableFloat(anim.BindVariableFloat("STS_TuckPitch"), tuck[1], true);
		anim.SetSharedVariableBool(anim.BindVariableBool("STS_RemoteSeat"), !STS_IsOwner() && m_STSSeatAnimation && !seat.HasFootPoints(), true);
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
		m_fSTSRemount = 0;
		m_bSTSAimingThroughWindow = false;
		m_fSTSWindowObstruction = 0;
		m_fSTSWindowCatch = 0;
		if (m_bSTSObstructionOverridden)
		{
			GetInputContext().ToggleWeaponObstruction(m_bSTSObstructionBeforeSeat);
			m_bSTSObstructionOverridden = false;
		}

		STS_SetPose(0, false);
		CharacterAnimationComponent anim = GetAnimationComponent();
		anim.SetSharedVariableBool(anim.BindVariableBool("STS_RemoteSeat"), false, true);
		if (!ChimeraCharacter.Cast(GetOwner()).GetCompartmentAccessComponent().GetCompartment())
			STS_SetBodySimulated(true);
	}

	protected void STS_AskLeave(notnull IEntity vehicle)
	{
		m_STSLeaving = vehicle;
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (replication)
			Rpc(STS_RpcAskLeave, replication.Id());
	}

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

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void STS_RpcAskLeave(RplId vehicleId)
	{
		m_STSPendingEntry = null;
		STS_VehicleComponent vehicle = STS_FindVehicle(vehicleId);
		if (vehicle)
			vehicle.ReleaseRider(GetOwner());
	}

	protected STS_VehicleComponent STS_FindVehicle(RplId vehicleId)
	{
		RplComponent replication = RplComponent.Cast(Replication.FindItem(vehicleId));
		if (!replication)
			return null;

		return STS_VehicleComponent.Find(replication.GetEntity());
	}

	protected bool STS_IsOwner()
	{
		RplComponent replication = ChimeraCharacter.Cast(GetOwner()).GetRplComponent();
		return !replication || replication.IsOwner();
	}

	// Active physics makes the rider jitter against the vehicle and enter the fall command.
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

	protected void STS_UseSeatAnimation(notnull STS_Seat seat)
	{
		BaseCompartmentSlot slot = seat.GetCompartment();
		if (!slot)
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
			m_iSTSSeatTurn = animation.BindVariableFloat("STS_SeatTurn");
			m_iSTSSeatAim = animation.BindVariableFloat("STS_SeatAim");
			m_iSTSShoulders = animation.BindVariableFloat("STS_Shoulders");
			m_iSTSSeatPitch = animation.BindVariableFloat("STS_SeatPitch");
			m_iSTSHandX = animation.BindVariableFloat("STS_HandX");
			m_iSTSHandY = animation.BindVariableFloat("STS_HandY");
			m_iSTSHandZ = animation.BindVariableFloat("STS_HandZ");
			m_iSTSWindowObstruction = animation.BindVariableFloat("STS_WindowObstruction");
			m_iSTSADS = animation.BindVariableBool("ADS");
		}

		animation.SetSharedVariableInt(m_iSTSPose, pose, true);
		animation.SetSharedVariableBool(m_iSTSFootPoints, footPoints, true);
		m_fSTSSeatAim = 0;
		m_fSTSShoulders = 0;
		animation.SetSharedVariableFloat(m_iSTSShoulders, 0, true);
		animation.SetSharedVariableFloat(m_iSTSSeatAim, 0, true);
		animation.SetSharedVariableFloat(m_iSTSSeatPitch, 0, true);
		STS_ShareHandOffset(vector.Zero);
		animation.SetSharedVariableFloat(m_iSTSSeatTurn, 0, true);
		animation.SetSharedVariableFloat(m_iSTSWindowObstruction, 0, true);
	}

	override void OnPrepareControls(IEntity owner, ActionManager am, float dt, bool player)
	{
		bool controlsRider = player && m_STSSeat && STS_Seat.HasPlayerCamera(owner);
		STS_SetDoorInput(controlsRider && m_STSSeat.GetCompartment());
		if (player && m_STSSeat && m_fSTSRemount > 0)
			STS_TryRemount(owner, dt);
		if (player && m_fSTSExit > 0)
			STS_ExitCompartment(dt);

		if (controlsRider && m_STSSeat)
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
		if (m_STSSeat && STS_Seat.HasPlayerCamera(GetOwner()))
			m_STSSeat.ToggleDoor();
	}

	override void OnDelete(IEntity owner)
	{
		STS_SetDoorInput(false);
		super.OnDelete(owner);
	}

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

	// The engine reads vehicle exits only in compartments. Keep the rider's exit context active.
	protected void STS_PrepareRiderControls()
	{
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext(STS_CONTEXT);
		// A held action can restart ADS after the controller cancels it at the glass.
		if (m_fSTSWindowObstruction > 0)
		{
			input.SetActionValue("CharacterWeaponADSHold", 0);
			input.SetActionValue("CharacterWeaponADS", 0);
		}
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
	}

	protected bool STS_IsRiderWeapon(notnull BaseWeaponComponent weapon)
	{
		EWeaponType type = weapon.GetWeaponType();
		return type == EWeaponType.WT_RIFLE || type == EWeaponType.WT_MACHINEGUN || type == EWeaponType.WT_SNIPERRIFLE || type == EWeaponType.WT_HANDGUN;
	}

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

	override void OnApplyControls(IEntity owner, float timeSlice)
	{
		super.OnApplyControls(owner, timeSlice);
		if (!m_STSSeat)
			return;

		CharacterInputContext context = GetInputContext();
		if (!m_bSTSObstructionOverridden)
		{
			m_bSTSObstructionBeforeSeat = context.IsWeaponObstructionEnabled();
			m_bSTSObstructionOverridden = true;
		}

		// A window seat supplies its own obstruction pose on each peer.
		STS_WindowSeat window = STS_WindowSeat.Cast(m_STSSeat);
		context.ToggleWeaponObstruction(m_STSSeat.m_bNativeWeaponObstruction && !window);
		context.SetMovement(0, vector.Zero);
		bool local = STS_IsOwner();
		if (local || Replication.IsServer())
			STS_UpdatePose(owner, context, window, timeSlice, local);
	}

	// On observers the engine fills the remote aim after applying controls.
	void STS_ObservePose(float timeSlice)
	{
		if (m_STSSeat && !STS_IsOwner())
			STS_UpdatePose(GetOwner(), GetInputContext(), STS_WindowSeat.Cast(m_STSSeat), timeSlice, false);
	}

	protected void STS_UpdatePose(IEntity owner, CharacterInputContext context, STS_WindowSeat window, float timeSlice, bool local)
	{
		CharacterAnimationComponent animation = GetAnimationComponent();
		// Attached characters read their controls in their physical parent's frame.
		vector seatWorld[4], parent[4], seatLocal[4];
		m_STSSeat.GetSeatTransform(seatWorld);
		animation.PhysicsGetParentTransform(parent);
		Math3D.MatrixInvMultiply4(parent, seatWorld, seatLocal);
		float heading = Math3D.MatrixToAngles(seatLocal)[0];
		vector aim = context.GetAimingAngles();
		float offset = Math.MapAngle(aim[0] * Math.RAD2DEG - heading);
		aim[0] = (heading + Math.Clamp(offset, -m_STSSeat.m_fAimYawLimit, m_STSSeat.m_fAimYawLimit)) * Math.DEG2RAD;
		if (local) context.SetAimingAngles(aim);
		BaseWeaponComponent item;
		if (context.WeaponIsRaisedOrADS())
		{
			BaseWeaponManagerComponent weapons = GetWeaponManagerComponent();
			if (weapons) item = weapons.GetCurrentWeapon();
		}
		bool handgun = item && item.GetWeaponType() == EWeaponType.WT_HANDGUN;
		if (window && window.m_bNativeWeaponObstruction)
			STS_UpdateWindow(window, context, parent, timeSlice, item, handgun, local);

		// Character aim stops at the native shoulder limit. Only turn by the excess.
		vector limits, vertical;
		GetAimingComponent().GetAimingLimits(limits, vertical);
		aim = context.GetAimingAngles();
		float yaw = Math.MapAngle(aim[0] * Math.RAD2DEG - heading);
		float extra = yaw - Math.Clamp(yaw, limits[0], limits[1]);
		float turn, pitch;
		bool raised = m_STSSeatAnimation && !m_STSSeat.HasFootPoints() && item;
		if (raised)
		{
			turn = Math.Clamp(yaw, -120, 120);
			pitch = aim[1] * Math.RAD2DEG;
		}
		float shoulders = turn * 0.6;
		if (m_bSTSOutward) shoulders = turn * 0.25;
		else if (window && !m_bSTSRightSeat) shoulders = turn * 0.38;
		if (raised && window && !m_fSTSWindowObstruction)
		{
			shoulders = turn;
			if (handgun) shoulders += 10; else shoulders += 27;
			shoulders = Math.Clamp(shoulders, -100, 120);
		}
		float step = Math.Min(1, timeSlice * 20);
		m_fSTSShoulders = Math.Lerp(m_fSTSShoulders, shoulders, step);
		m_fSTSSeatAim = Math.Lerp(m_fSTSSeatAim, turn, step);
		animation.SetSharedVariableFloat(m_iSTSShoulders, m_fSTSShoulders, true);
		animation.SetSharedVariableFloat(m_iSTSSeatAim, m_fSTSSeatAim, true);
		animation.SetSharedVariableFloat(m_iSTSSeatPitch, pitch, true);
		// The movement command can stay turned after looking back. Anchor the hips to the seat.
		vector forward = owner.VectorToParent("0 0 1").InvMultiply3(seatWorld);
		animation.SetSharedVariableFloat(m_iSTSSeatTurn, Math.MapAngle(forward.VectorToAngles()[0]), true);
		context.SetHeadingAngle((heading + extra) * Math.DEG2RAD);
		SetHeadingAngle((heading + extra) * Math.DEG2RAD, false);
	}

	protected STS_EWindowAim STS_WindowAim(STS_WindowSeat window, CharacterInputContext context, vector parent[4], BaseWeaponComponent item)
	{
		if (!item)
		{
			m_fSTSWindowCatch = 0;
			return STS_EWindowAim.CLEAR;
		}

		ChimeraCharacter rider = ChimeraCharacter.Cast(GetOwner());
		vector aim = context.GetAimingAngles();
		bool moved = vector.DistanceSq(aim, m_vSTSWindowAim) > 0.000001;
		// A repeated input at the sill can flicker clear as the eyes settle.
		if (m_bSTSAimingThroughWindow && m_fSTSWindowCatch && moved && vector.DistanceSq(aim, m_vSTSEdgeAim) <= 0.000001
			&& rider.GetWorld().GetWorldTime() - m_fSTSWindowCatch < STS_CATCH_MS && !context.CameraIsFreeLook()
			&& window.CheckAim(rider, item, m_vSTSWindowAim, parent) == STS_EWindowAim.THROUGH)
		{
			context.SetAimingAngles(m_vSTSWindowAim);
			return STS_EWindowAim.THROUGH;
		}

		STS_EWindowAim state = window.CheckAim(rider, item, aim, parent);
		if (state == STS_EWindowAim.THROUGH)
		{
			// Retracting moves the eyes. Don't reach back through at the same blocked angle.
			if (!m_bSTSAimingThroughWindow && m_fSTSWindowCatch && !moved)
				return STS_EWindowAim.BLOCKED;
			if (!m_bSTSAimingThroughWindow || moved)
			{
				m_fSTSWindowCatch = 0;
				m_vSTSPreviousWindowAim = m_vSTSWindowAim;
				if (!m_bSTSAimingThroughWindow) m_vSTSPreviousWindowAim = aim;
				m_vSTSWindowAim = aim;
			}
			return state;
		}

		if (!m_bSTSAimingThroughWindow || context.CameraIsFreeLook())
			return state;

		// Measure from first contact, even when input arrives less often than simulation ticks.
		float now = rider.GetWorld().GetWorldTime();
		if (!m_fSTSWindowCatch) m_fSTSWindowCatch = now;
		// The camera can settle against the sill between two input samples.
		vector hold = m_vSTSWindowAim;
		if (!moved) hold = m_vSTSPreviousWindowAim;
		vector turn = (aim - hold) * Math.RAD2DEG;
		turn[0] = Math.MapAngle(turn[0]);
		if (turn == vector.Zero || turn.LengthSq() > 6 * 6)
		{
			m_fSTSWindowCatch = 0;
			return state;
		}
		if (now - m_fSTSWindowCatch >= STS_CATCH_MS)
		{
			m_vSTSWindowAim = aim;
			return state;
		}

		if (window.CheckAim(rider, item, hold, parent) != STS_EWindowAim.THROUGH)
		{
			hold -= turn.Normalized() * (2 * Math.DEG2RAD);
			if (window.CheckAim(rider, item, hold, parent) != STS_EWindowAim.THROUGH) return state;
		}

		m_vSTSEdgeAim = aim;
		m_vSTSWindowAim = hold;
		context.SetAimingAngles(hold);
		return STS_EWindowAim.THROUGH;
	}

	protected void STS_UpdateWindow(STS_WindowSeat window, CharacterInputContext context, vector parent[4], float timeSlice, BaseWeaponComponent item, bool handgun, bool local)
	{
		STS_EWindowAim state;
		if (local) state = STS_WindowAim(window, context, parent, item);
		else if (item) state = window.CheckAim(ChimeraCharacter.Cast(GetOwner()), item, context.GetAimingAngles(), parent);
		if (!item && !m_fSTSWindowObstruction && m_vSTSHands == vector.Zero && !m_bSTSAimingThroughWindow)
			return;
		m_bSTSAimingThroughWindow = state == STS_EWindowAim.THROUGH;

		float step = timeSlice / 0.17;
		if (state != STS_EWindowAim.BLOCKED) step = -step;
		float obstruction = Math.Clamp(m_fSTSWindowObstruction + step, 0, 1);
		if (obstruction != m_fSTSWindowObstruction)
		{
			m_fSTSWindowObstruction = obstruction;
			GetAnimationComponent().SetSharedVariableFloat(m_iSTSWindowObstruction, obstruction, true);
		}
		if (local && (state == STS_EWindowAim.BLOCKED || m_fSTSWindowObstruction > 0))
		{
			// Cancelling held ADS at the glass can leave the graph in the sights pose across item changes.
			GetAnimationComponent().SetSharedVariableBool(m_iSTSADS, false, true);
			SetWeaponADSInput(false);
			context.SetWeaponADS(false);
			context.SetWeaponPullTrigger(false);
		}

		vector hands;
		if (item && m_fSTSWindowObstruction < 1)
		{
			vector angle = context.GetAimingAngles();
			float yaw = angle[0] - context.GetHeadingAngle();
			float s = Math.Sin(yaw), c = Math.Cos(yaw);
			vector offset = STS_RaisedHands(handgun, c, angle[1]);
			hands = Vector(offset[2] * s + offset[0] * c, offset[1], offset[2] * c - offset[0] * s) * (1 - m_fSTSWindowObstruction);
		}
		if (m_fSTSWindowObstruction > 0) hands += STS_Tuck(handgun) * m_fSTSWindowObstruction;
		if (local) context.SetWeaponIKTranslation(context.GetWeaponIKTranslation() + hands);
		if (hands != m_vSTSHands) STS_ShareHandOffset(hands);
	}

	// Local to the raised pose. Clear the pillar on diagonal turns and lift the support arm at the sill.
	protected vector STS_RaisedHands(bool handgun, float forward, float pitch)
	{
		float across = Math.Clamp((forward - 0.43) * 7, 0, 1);
		if (handgun)
		{
			vector standard = "-0.045 0.10 -0.13";
			if (!m_bSTSAimingThroughWindow) return standard;
			if (!m_bSTSRightSeat) return Vector(-0.10, 0.16, -0.16 - Math.Clamp(pitch * 0.1, 0, 0.03));
			if (m_bSTSFrontRight) return vector.Lerp(standard, "-0.155 0.13 -0.16", Math.Min(2 * across, 1));
			return standard;
		}
		if (!m_bSTSAimingThroughWindow)
			return vector.Lerp("-0.035 0 -0.06", "-0.08 0.02 -0.11", Math.Clamp((m_fSTSSeatAim - 90) / 30, 0, 1));

		float diagonal = Math.Clamp((forward - 0.5) * 5, 0, 1);
		if (m_bSTSRightSeat)
		{
			float lift = Math.Clamp(0.035 - pitch * 0.14 + Math.Max(0, -pitch - 0.44) * 0.2, 0.025, 0.17);
			float elbow = Math.Clamp(0.08 + (-pitch - 0.16) * 0.65, 0.08, 0.15);
			if (m_bSTSFrontRight)
			{
				if (IsWeaponADS()) across = 0;
				float height = Math.Clamp(0.02 - pitch * 0.18 + Math.Max(0, -pitch - 0.39) * 0.5, 0.025, 0.15);
				return vector.Lerp(Vector(-0.065, height, -0.095), Vector(-0.135, Math.Clamp(0.005 - pitch * 0.24, 0.01, 0.15), -0.095), across);
			}
			return Vector(-0.055 - diagonal * 0.01, Math.Max(lift, diagonal * elbow), -0.095 + 0.04 * diagonal);
		}
		float steep = Math.Clamp((-pitch - 0.44) * 8, 0, 1) * Math.Clamp((forward - 0.48) * 8, 0, 1);
		float sill = Math.Clamp(0.01 - pitch * 0.52, 0.045, 0.24);
		vector level = Vector(-0.035 - 0.03 * diagonal, sill, -0.055);
		return vector.Lerp(level, Vector(-0.14, Math.Clamp(-pitch - 0.46, 0.115, 0.22), -0.015), steep);
	}

	protected vector STS_Tuck(bool handgun)
	{
		if (m_bSTSOutward) return "0.005 0.06 -0.135";
		if (!m_bSTSRightSeat)
		{
			if (handgun) return "-0.105 0.04 -0.245";
			return "-0.115 0.055 -0.245";
		}
		if (handgun) return "0.10 0.03 -0.04";
		if (m_bSTSFrontRight) return "0.09 0.06 0.015";
		// The rear bench needs more elbow room at shallow angles.
		return vector.Lerp("0.025 0.02 0.15", "0.045 0.04 0.105", Math.Clamp((Math.AbsFloat(m_fSTSSeatAim) - 32) / 28, 0, 1));
	}

	// The direct IK path on other clients does not read the owner's input translation.
	protected void STS_ShareHandOffset(vector hands)
	{
		m_vSTSHands = hands;
		CharacterAnimationComponent animation = GetAnimationComponent();
		animation.SetSharedVariableFloat(m_iSTSHandX, hands[0], true);
		animation.SetSharedVariableFloat(m_iSTSHandY, hands[1], true);
		animation.SetSharedVariableFloat(m_iSTSHandZ, hands[2], true);
	}

	// Players can spawn inside a compartment without a boarding event.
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

// A rider outside a native compartment would otherwise enter the fall command.
modded class SCR_CharacterCommandHandlerComponent
{
	protected bool STS_IsSeated()
	{
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(GetControllerComponent());
		return controller && controller.STS_GetSeat();
	}

	override bool HandleFalling(CharacterInputContext pInputCtx, float pDt, int pCurrentCommandID)
	{
		if (!STS_IsSeated())
			return HandleFallingDefault(pInputCtx, pDt, pCurrentCommandID);

		if (pCurrentCommandID != ECharacterCommandIDs.FALL)
			return false;

		StartCommand_Move();
		return true;
	}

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
	protected vector m_vSTSStrikeStart, m_vSTSStrikeDirection, m_vSTSViewStart, m_vSTSViewDirection;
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

				if (STS_Seat.HasPlayerCamera(character) && !character.GetCharacterController().IsInThirdPersonView())
				{
					vector view[4];
					vehicle.GetWorld().GetCurrentCamera(view);
					// The host can sample a different frame of the rider's lean.
					vector start = vehicle.CoordToLocal(view[3]);
					vector forward = vehicle.VectorToLocal(view[2]);
					if (Replication.IsServer())
						STS_RpcWindowView(start, forward);
					else
						Rpc(STS_RpcWindowView, start, forward);
				}
			}
		}
		super.PerformAttack();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void STS_RpcWindowView(vector start, vector forward)
	{
		m_STSViewSeat = STS_WindowSeat.Cast(STS_VehicleComponent.GetSeatOf(GetOwner()));
		m_fSTSViewTime = GetOwner().GetWorld().GetWorldTime();
		m_vSTSViewStart = start;
		m_vSTSViewDirection = forward.Normalized();
	}

	override protected bool CheckCollisionsSimple(out SCR_MeleeHitDataClass pHitData)
	{
		STS_WindowSeat seat = m_STSWindowSwing;
		if (!seat || seat != STS_VehicleComponent.GetSeatOf(GetOwner()))
			return super.CheckCollisionsSimple(pHitData);

		IEntity vehicle = seat.GetVehicle();
		TraceParam trace = new TraceParam();
		vector eye = vehicle.CoordToParent(m_vSTSStrikeStart);
		vector direction = vehicle.VectorToParent(m_vSTSStrikeDirection);
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerDefs.Projectile;
		trace.Exclude = GetOwner();
		// Camera and input can point at different panes. Accept the camera ray within
		// the stock melee sweep, then check the full path from the rider's eyes.
		vector deviation = (m_vSTSViewDirection - m_vSTSStrikeDirection) * m_fWeaponMeleeRange;
		if (m_STSViewSeat == seat && Math.AbsFloat(m_fSTSStrikeTime - m_fSTSViewTime) < STS_SWING_SYNC_MS
			&& vector.DistanceSq(m_vSTSViewStart, m_vSTSStrikeStart) <= STS_MAX_VIEW_OFFSET * STS_MAX_VIEW_OFFSET
			&& deviation.LengthSq() <= m_fWeaponMeleeAccuracy * m_fWeaponMeleeAccuracy)
		{
			trace.Start = vehicle.CoordToParent(m_vSTSViewStart);
			trace.End = trace.Start + vehicle.VectorToParent(m_vSTSViewDirection) * m_fWeaponMeleeRange;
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
		if (!STS_OnVehicle(trace.TraceEnt, vehicle))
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

	protected bool STS_OnVehicle(IEntity part, IEntity vehicle)
	{
		while (part && part != vehicle)
			part = part.GetParent();
		return part != null;
	}

	// Both the sight ray and the stock melee sweep resolve the actual hit zone here.
	override protected SCR_DamageManagerComponent SearchHierarchyForDamageManager(IEntity startEntity, out HitZone hitZone)
	{
		SCR_DamageManagerComponent damage = super.SearchHierarchyForDamageManager(startEntity, hitZone);
		if (damage && hitZone && m_STSWindowSwing && m_STSWindowSwing == STS_VehicleComponent.GetSeatOf(GetOwner())
			&& hitZone.GetName() == "Window" && hitZone.GetDamageThreshold() == 0 && STS_OnVehicle(startEntity, m_STSWindowSwing.GetVehicle()))
			m_MeleeHitData.m_fDamage = Math.Max(m_MeleeHitData.m_fDamage, Math.Ceil(hitZone.GetMaxHealth() / 3.0) + hitZone.GetDamageReduction());

		m_STSWindowSwing = null;
		return damage;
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

modded class SCR_ItemPlacementComponent
{
	override protected void StartPlaceItem()
	{
		if (!STS_VehicleComponent.GetSeatOf(SCR_PlayerController.GetLocalControlledEntity()))
			super.StartPlaceItem();
	}
}

[BaseContainerProps(), SCR_BaseGroupCommandTitleField("m_sCommandName")]
modded class SCR_EmoteBaseCommand
{
	override bool CanBePerformed(notnull SCR_ChimeraCharacter user)
	{
		return !STS_VehicleComponent.GetSeatOf(user) && super.CanBePerformed(user);
	}
}
