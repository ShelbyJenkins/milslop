//! Player-selectable Direct and Helm Hold controls.
modded class CBM_HelmComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Start in Helm Hold: throttle and rudder stay where set. Off starts in Direct car-style controls. The captain can switch either way with Space.", category: "Helm Controls"), RplProp()]
	protected bool m_bHelmHold;

	[Attribute("20", UIWidgets.EditBox, "Throttle percentage points per second in Helm Hold.", params: "0.1 1000 0.1", category: "Helm Controls")]
	protected float m_fThrottleRate;
	[Attribute("60", UIWidgets.EditBox, "Throttle percentage points per second with Shift.", params: "0.1 1000 0.1", category: "Helm Controls")]
	protected float m_fThrottleFastRate;
	[Attribute("2", UIWidgets.EditBox, "Throttle percentage points per second with Ctrl; takes precedence over Shift.", params: "0.1 1000 0.1", category: "Helm Controls")]
	protected float m_fThrottlePreciseRate;
	[Attribute("50", UIWidgets.EditBox, "Rudder percentage points per second in Helm Hold. Stops at centre until steering is released.", params: "0.1 1000 0.1", category: "Helm Controls")]
	protected float m_fRudderRate;
	[Attribute("100", UIWidgets.EditBox, "Rudder percentage points per second with Shift.", params: "0.1 1000 0.1", category: "Helm Controls")]
	protected float m_fRudderFastRate;
	[Attribute("5", UIWidgets.EditBox, "Rudder percentage points per second with Ctrl; takes precedence over Shift.", params: "0.1 1000 0.1", category: "Helm Controls")]
	protected float m_fRudderPreciseRate;

	[RplProp()]
	protected float m_fHeldThrottle;
	[RplProp()]
	protected float m_fHeldRudder;
	[RplProp()]
	protected bool m_bPilotHandOver;
	[RplProp(onRplName: "OnThrottleEngineEpoch")]
	protected int m_iThrottleEngineEpoch;
	protected float m_fLocalThrottle;
	protected float m_fLocalRudder;
	protected float m_fLastSentThrottle;
	protected float m_fLastSentRudder;
	protected bool m_bLocalThrottlePilot;
	protected bool m_bLocalHelmHold;
	protected bool m_bThrottleIncreaseBlocked;
	protected bool m_bThrottleDecreaseBlocked;
	protected bool m_bRudderBlocked;
	protected bool m_bToggleDown;
	protected bool m_bThrottleListening;
	protected bool m_bDrivingInputSeen;
	protected bool m_bFeedingNativeInput;
	protected float m_fDrivingThrust;
	protected float m_fDrivingBrake;
	protected float m_fDrivingSteering;
	protected bool m_bOriginalThrottleOverride;
	protected bool m_bSavedHelmHold;
	protected int m_iHeldControlRequest;

	//! Scripted manoeuvres temporarily use Direct controls and cannot be toggled by a player.
	void BeginOriginalThrottle()
	{
		if (m_bOriginalThrottleOverride) return;
		m_bOriginalThrottleOverride = true;
		m_bSavedHelmHold = m_bHelmHold;
		m_bHelmHold = false;
		ResetHeldThrottle();
	}

	void EndOriginalThrottle()
	{
		if (!m_bOriginalThrottleOverride) return;
		m_bHelmHold = m_bSavedHelmHold;
		m_bOriginalThrottleOverride = false;
		ResetHeldThrottle();
	}

	bool IsHelmHoldEnabled()
	{
		if (m_bLocalThrottlePilot) return m_bLocalHelmHold;
		return m_bHelmHold;
	}

	override void ReleaseHelm()
	{
		if (!m_bScripted || !CanCommand()) return;
		super.ReleaseHelm();
		ResetHeldThrottle();
	}

	float GetHeldThrottle()
	{
		if (m_bLocalThrottlePilot) return Math.Round(m_fLocalThrottle * 1000) * 0.001;
		return m_fHeldThrottle;
	}

	float GetHeldRudder()
	{
		if (m_bLocalThrottlePilot) return Math.Round(m_fLocalRudder * 1000) * 0.001;
		return m_fHeldRudder;
	}

	// Propulsion may receive a temporary order without changing the retained lever.
	protected float GetPlayerThrottle()
	{
		return GetHeldThrottle();
	}

	//! Whether the engine is running and its propellers are asked to push: with the throttle open, ahead or
	//! astern, or with the helm over on a boat whose pods pivot it. The retained levers can wake a
	//! sleeping hull before the next physics step.
	bool IsUnderPower()
	{
		if (!m_Controller || !m_Controller.IsEngineOn()) return false;
		PilotCompartmentSlot seat = m_Controller.GetPilotCompartmentSlot();
		IEntity occupant;
		if (seat) occupant = seat.GetOccupant();
		bool player = MP_VehicleCrew.IsPlayer(occupant);
		float throttle;
		float rudder;
		if (IsHelmHoldEnabled() && (player || (!occupant && !m_bScripted)))
		{
			throttle = GetPlayerThrottle();
			rudder = GetHeldRudder();
		}
		else if (m_bScripted && !player && !IsCaptainSeated())
		{
			throttle = m_fThrottle;
			rudder = m_fRudder;
		}
		else if (m_Simulation)
		{
			throttle = m_Simulation.GetThrottle();
			if (m_Simulation.GetBrake() > NATIVE_ORDER_THRESHOLD) throttle = 1;
			rudder = m_Simulation.GetSteering();
		}
		return throttle != 0 || (rudder != 0 && CanPivot());
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode()) return;
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE, true);
		if (m_Controller) m_Controller.GetOnEngineStop().Insert(ResetHeldThrottle);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Controller) m_Controller.GetOnEngineStop().Remove(ResetHeldThrottle);
		if (GetGame()) ListenForDrivingInput(false);
		super.OnDelete(owner);
	}

	protected void ListenForDrivingInput(bool listen)
	{
		if (m_bThrottleListening == listen) return;
		m_bThrottleListening = listen;
		m_bDrivingInputSeen = false;
		InputManager input = GetGame().GetInputManager();
		if (listen)
		{
			input.AddActionListener("CarThrust", EActionTrigger.VALUE, OnDrivingInput);
			input.AddActionListener("CarBrake", EActionTrigger.VALUE, OnBrakeInput);
			input.AddActionListener("CarSteering", EActionTrigger.VALUE, OnSteeringInput);
		}
		else
		{
			input.RemoveActionListener("CarThrust", EActionTrigger.VALUE, OnDrivingInput);
			input.RemoveActionListener("CarBrake", EActionTrigger.VALUE, OnBrakeInput);
			input.RemoveActionListener("CarSteering", EActionTrigger.VALUE, OnSteeringInput);
		}
	}

	//! Capture native actions before feeding held orders back into the controller.
	protected void OnDrivingInput(float value, EActionTrigger trigger)
	{
		if (m_bFeedingNativeInput) return;
		m_bDrivingInputSeen = true;
		m_fDrivingThrust = value;
	}

	protected void OnBrakeInput(float value, EActionTrigger trigger)
	{
		if (!m_bFeedingNativeInput) m_fDrivingBrake = value;
	}

	protected void OnSteeringInput(float value, EActionTrigger trigger)
	{
		if (!m_bFeedingNativeInput) m_fDrivingSteering = value;
	}

	protected void BlockHeldKeys()
	{
		m_bThrottleIncreaseBlocked = true;
		m_bThrottleDecreaseBlocked = true;
		m_bRudderBlocked = true;
	}

	protected void ResetHeldThrottle()
	{
		m_fHeldThrottle = 0;
		m_fHeldRudder = 0;
		if (!Replication.IsClient())
		{
			m_iThrottleEngineEpoch++;
			Replication.BumpMe();
		}
		OnThrottleEngineEpoch();
	}

	protected void OnThrottleEngineEpoch()
	{
		m_iHeldControlRequest++;
		m_fLocalThrottle = m_fHeldThrottle;
		m_fLocalRudder = m_fHeldRudder;
		m_fLastSentThrottle = m_fHeldThrottle;
		m_fLastSentRudder = m_fHeldRudder;
		m_bLocalHelmHold = m_bHelmHold;
		BlockHeldKeys();
	}

	//! Transfer scripted orders into player-adjustable Helm Hold without changing the engine.
	void HoldControls(float throttle, float rudder)
	{
		if (!CanCommand()) return;
		m_bOriginalThrottleOverride = false;
		m_bHelmHold = true;
		m_bScripted = false;
		m_fHeldThrottle = Math.Clamp(throttle, -1, 1);
		m_fHeldRudder = Math.Clamp(rudder, -1, 1);
		m_iThrottleEngineEpoch++;
		OnThrottleEngineEpoch();
		Replication.BumpMe();
		Wake();
	}

	override void PrepareNavigation(float timeSlice)
	{
		if (m_bScripted)
		{
			BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetOwner());
			if (seat && MP_VehicleCrew.IsPlayer(seat.GetOccupant())) HoldControls(m_fThrottle, m_fRudder);
		}
		super.PrepareNavigation(timeSlice);
		if (m_Controller && m_Controller.IsEngineOn()) ApplyHeldControls(true);
	}

	bool CanTakePilotSeat(IEntity character, int doorIndex)
	{
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetOwner());
		if (!m_bPilotHandOver || !seat
			|| !MP_VehicleCrew.IsConscious(seat.GetOccupant()) || MP_VehicleCrew.IsPlayer(seat.GetOccupant())) return false;
		return CanAccessPilotSeat(character, doorIndex);
	}

	protected bool CanAccessPilotSeat(IEntity character, int doorIndex)
	{
		if (!m_bPlayerHelm || !MP_VehicleCrew.IsConscious(character) || !MP_VehicleCrew.IsAlive(GetOwner())) return false;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetOwner());
		if (!seat || !seat.IsCompartmentAccessible()) return false;
		if (seat.IsReserved() && !seat.IsReservedBy(character) && !seat.IsReservedBy(seat.GetOccupant())) return false;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		if (!access || access.GetCompartment() || access.IsGettingIn() || access.IsGettingOut()) return false;
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(character.FindComponent(SCR_CharacterControllerComponent));
		if (controller && controller.IsLoitering()) return false;
		SCR_BaseLockComponent lock = SCR_BaseLockComponent.Cast(seat.GetOwner().FindComponent(SCR_BaseLockComponent));
		if (lock && lock.IsLocked(character, seat)) return false;
		array<int> doors = {};
		seat.GetAvailableDoorIndices(doors);
		if (!doors.Contains(doorIndex)) return false;
		SCR_BaseCompartmentManagerComponent manager = SCR_BaseCompartmentManagerComponent.Cast(seat.GetManager());
		if (!manager || manager.IsGetInAndOutBlockedByDoorUser(doorIndex)) return false;
		CompartmentDoorInfo door = manager.GetDoorInfo(doorIndex);
		if (!door || !door.GetEntryPointInfo()) return false;
		vector entry[4];
		door.GetEntryPointInfo().GetWorldTransform(entry);
		if (vector.Distance(character.GetOrigin(), entry[3]) > 3) return false;
		return access.CanGetInVehicleViaDoor(seat.GetOwner(), manager, doorIndex);
	}

	bool TakePilotSeat(IEntity character, int doorIndex)
	{
		if (Replication.IsClient() || !MP_VehicleCrew.IsPlayer(character) || !CanTakePilotSeat(character, doorIndex)) return false;
		MP_VehiclePilotComponent pilot = MP_VehiclePilotComponent.Cast(GetOwner().FindComponent(MP_VehiclePilotComponent));
		float throttle = GetThrottle();
		float rudder = GetRudder();
		if (!pilot || !pilot.HandOverToPlayer()) return false;
		HoldControls(throttle, rudder);
		return true;
	}

	// Native boarding must run on the machine that owns the character.
	bool EnterPilotSeat(IEntity character, int doorIndex)
	{
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetOwner());
		if (!seat || seat.GetOccupant() || !CanAccessPilotSeat(character, doorIndex)) return false;
		CompartmentAccessComponent access = CompartmentAccessComponent.Cast(character.FindComponent(CompartmentAccessComponent));
		return access.GetInVehicle(seat.GetOwner(), seat, false, doorIndex, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
	}

	bool IsThrottlePilot(IEntity character)
	{
		if (!character || !m_Controller) return false;
		PilotCompartmentSlot pilot = m_Controller.GetPilotCompartmentSlot();
		return pilot && pilot.GetOccupant() == character;
	}

	//! Mode and positions travel together on the player's ordered, owned RPC channel.
	bool ReceiveHeldControls(IEntity character, bool hold, float throttle, float rudder, int engineEpoch)
	{
		if (Replication.IsClient() || m_bOriginalThrottleOverride || !IsThrottlePilot(character)) return false;
		if (m_Controller.ArePilotControlsLocked() || engineEpoch != m_iThrottleEngineEpoch) return false;
		m_bHelmHold = hold;
		m_fHeldThrottle = 0;
		m_fHeldRudder = 0;
		if (hold && m_Controller.IsEngineOn())
		{
			m_fHeldThrottle = Math.Clamp(throttle, -1, 1);
			m_fHeldRudder = Math.Clamp(rudder, -1, 1);
		}
		Replication.BumpMe();
		Wake();
		return true;
	}

	void CorrectHeldControls(SCR_PlayerController player, int request)
	{
		player.CBM_CorrectHeldControls(GetOwner(), request, m_bHelmHold, m_fHeldThrottle, m_fHeldRudder, m_iThrottleEngineEpoch);
	}

	//! A rejected request must undo prediction, but never a newer request or helm session.
	void ApplyHeldControlsCorrection(IEntity character, int request, bool hold, float throttle, float rudder, int engineEpoch)
	{
		if (!m_bLocalThrottlePilot || !IsThrottlePilot(character) || request != m_iHeldControlRequest || engineEpoch < m_iThrottleEngineEpoch) return;
		bool modeChanged = m_bLocalHelmHold != hold;
		m_bLocalHelmHold = hold;
		m_fLocalThrottle = throttle;
		m_fLocalRudder = rudder;
		m_fLastSentThrottle = throttle;
		m_fLastSentRudder = rudder;
		BlockHeldKeys();
		if (hold && m_Controller.IsEngineOn())
			FeedNativeControls(Math.Max(throttle, 0), Math.Max(-throttle, 0), -rudder);
		else
			FeedNativeControls(m_fDrivingThrust, m_fDrivingBrake, m_fDrivingSteering);
		if (modeChanged) ShowHelmControlHint();
		Wake();
	}

	protected void SendHeldControls(SCR_PlayerController player)
	{
		m_fLastSentThrottle = GetHeldThrottle();
		m_fLastSentRudder = GetHeldRudder();
		m_iHeldControlRequest++;
		player.CBM_RequestHeldControls(GetOwner(), m_bLocalHelmHold, m_fLastSentThrottle, m_fLastSentRudder, m_iThrottleEngineEpoch, m_iHeldControlRequest);
		Wake();
	}

	protected void ToggleHelmHold(SCR_PlayerController player)
	{
		m_bLocalHelmHold = !m_bLocalHelmHold;
		m_fLocalThrottle = 0;
		m_fLocalRudder = 0;
		if (m_bLocalHelmHold && m_Controller.IsEngineOn())
		{
			m_fLocalThrottle = m_Simulation.GetThrottle();
			int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
			if (m_Simulation.GetGear() < neutral) m_fLocalThrottle = -m_fLocalThrottle;
			if (m_Simulation.GetBrake() > NATIVE_ORDER_THRESHOLD) m_fLocalThrottle = -m_Simulation.GetBrake();
			m_fLocalRudder = m_Simulation.GetSteering();
		}
		BlockHeldKeys();
		if (!m_bLocalHelmHold)
		{
			// Remove the last held feed immediately; current physical controls take over.
			FeedNativeControls(m_fDrivingThrust, m_fDrivingBrake, m_fDrivingSteering);
			m_Simulation.SetThrottle(m_fDrivingThrust);
			m_Simulation.SetBreak(m_fDrivingBrake, false);
			m_Simulation.SetSteering(-m_fDrivingSteering);
		}
		SendHeldControls(player);
		ShowHelmControlHint();
	}

	protected void ShowHelmControlHint()
	{
		if (m_bOriginalThrottleOverride) return;
		string mode = "Direct";
		string description = "Hold throttle and steering controls to drive; release to return to neutral and centre.";
		if (IsHelmHoldEnabled())
		{
			mode = "Helm Hold";
			description = "Throttle and rudder stay where set. Shift adjusts faster; Ctrl adjusts precisely. Release and press again to cross neutral or centre.";
		}
		SCR_HintManagerComponent.ShowCustomHint(description + "\n<action name='CBM_ToggleHelmHold'/> Switch Direct / Helm Hold", mode, 8, true);
	}

	protected void FeedNativeControls(float thrust, float brake, float steering)
	{
		InputManager input = GetGame().GetInputManager();
		m_bFeedingNativeInput = true;
		input.SetActionValue("CarThrust", thrust);
		input.SetActionValue("CarBrake", brake);
		input.SetActionValue("CarSteering", steering);
		m_bFeedingNativeInput = false;
	}

	//! Stop at zero until released so neutral and centre are easy to select.
	protected float AdjustHeldAxis(float position, float direction, float rate, float timeSlice, out bool reachedZero)
	{
		float next = Math.Clamp(position + direction * rate * 0.01 * timeSlice, -1, 1);
		reachedZero = (position > 0 && next <= 0) || (position < 0 && next >= 0);
		if (reachedZero) return 0;
		return next;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		if (!Replication.IsClient())
		{
			// World-added automation stays on authority; the existing helm carries its interaction state.
			MP_VehiclePilotComponent pilot = MP_VehiclePilotComponent.Cast(owner.FindComponent(MP_VehiclePilotComponent));
			bool handOver = pilot && pilot.CanHandOverToPlayer();
			if (handOver != m_bPilotHandOver)
			{
				m_bPilotHandOver = handOver;
				Replication.BumpMe();
			}
		}
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		bool localPilot = player && IsThrottlePilot(player.GetControlledEntity());
		if (!localPilot)
		{
			m_bLocalThrottlePilot = false;
			ListenForDrivingInput(false);
			return;
		}
		if (!m_bLocalThrottlePilot)
		{
			m_iHeldControlRequest++;
			m_bLocalHelmHold = m_bHelmHold;
			m_fLocalThrottle = m_fHeldThrottle;
			m_fLocalRudder = m_fHeldRudder;
			m_fLastSentThrottle = m_fHeldThrottle;
			m_fLastSentRudder = m_fHeldRudder;
			BlockHeldKeys();
			m_bToggleDown = true;
			m_bLocalThrottlePilot = true;
			ListenForDrivingInput(true);
			ShowHelmControlHint();
		}
		if (!m_bDrivingInputSeen)
		{
			BlockHeldKeys();
			m_bToggleDown = true;
			return;
		}
		m_bDrivingInputSeen = false;
		InputManager input = GetGame().GetInputManager();
		bool toggleDown = input.GetActionValue("CBM_ToggleHelmHold") > 0;
		bool toggle = toggleDown && !m_bToggleDown;
		m_bToggleDown = toggleDown;
		if (m_bOriginalThrottleOverride || m_Controller.ArePilotControlsLocked() || !m_Simulation)
		{
			BlockHeldKeys();
			return;
		}
		if (toggle) ToggleHelmHold(player);
		if (!m_bLocalHelmHold) return;
		if (m_fDrivingThrust <= 0) m_bThrottleIncreaseBlocked = false;
		if (m_fDrivingBrake <= 0) m_bThrottleDecreaseBlocked = false;
		float steeringDirection = -m_fDrivingSteering;
		if (Math.AbsFloat(steeringDirection) < 0.01)
		{
			steeringDirection = 0;
			m_bRudderBlocked = false;
		}
		// W/S still start an engine natively. Shutdown clears both retained orders.
		if (!m_Controller.IsEngineOn()) return;

		float direction;
		if (m_fDrivingThrust > 0 && m_fDrivingBrake <= 0 && !m_bThrottleIncreaseBlocked) direction = m_fDrivingThrust;
		else if (m_fDrivingBrake > 0 && m_fDrivingThrust <= 0 && !m_bThrottleDecreaseBlocked) direction = -m_fDrivingBrake;
		float throttleRate = m_fThrottleRate;
		float rudderRate = m_fRudderRate;
		if (input.GetActionValue("CBM_ThrottleFast") > 0)
		{
			throttleRate = m_fThrottleFastRate;
			rudderRate = m_fRudderFastRate;
		}
		if (input.GetActionValue("CBM_ThrottlePrecise") > 0)
		{
			throttleRate = m_fThrottlePreciseRate;
			rudderRate = m_fRudderPreciseRate;
		}
		bool reachedZero;
		m_fLocalThrottle = AdjustHeldAxis(m_fLocalThrottle, direction, throttleRate, timeSlice, reachedZero);
		if (reachedZero)
		{
			if (direction > 0) m_bThrottleIncreaseBlocked = true;
			else m_bThrottleDecreaseBlocked = true;
		}
		if (!m_bRudderBlocked)
		{
			m_fLocalRudder = AdjustHeldAxis(m_fLocalRudder, steeringDirection, rudderRate, timeSlice, reachedZero);
			if (reachedZero) m_bRudderBlocked = true;
		}
		float held = GetHeldThrottle();
		// Native CarSteering is positive to port; simulation rudder is positive to starboard.
		FeedNativeControls(Math.Max(held, 0), Math.Max(-held, 0), -GetHeldRudder());
		if (held != m_fLastSentThrottle || GetHeldRudder() != m_fLastSentRudder) SendHeldControls(player);
	}

	protected void ApplyHeldControls(bool engineOn)
	{
		m_bHeldThrottle = false;
		if (!m_Simulation) return;
		PilotCompartmentSlot pilot = m_Controller.GetPilotCompartmentSlot();
		IEntity occupant;
		if (pilot) occupant = pilot.GetOccupant();
		bool playerPilot = MP_VehicleCrew.IsPlayer(occupant);
		if (playerPilot) m_bScripted = false;
		else if (occupant || m_bScripted) return;
		if (!IsHelmHoldEnabled()) return;
		// Use the remote captain's native move. Resume the retained levers as soon as the seat empties.
		if (m_Rpl && !m_Rpl.IsOwner() && (playerPilot || m_Rpl.IsProxy())) return;

		m_bHeldThrottle = playerPilot;
		float throttle;
		float rudder;
		if (engineOn)
		{
			throttle = GetPlayerThrottle();
			rudder = GetHeldRudder();
		}
		int gear = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		if (throttle > 0) gear++;
		else if (throttle < 0) gear--;
		if (m_Simulation.GetGear() != gear) m_Simulation.SetGear(gear);
		m_Simulation.SetBreak(0, false);
		m_bBrakeThrottle = false;
		m_Simulation.SetThrottle(Math.AbsFloat(throttle));
		m_Simulation.SetSteering(rudder);
	}

	override void ContributeMotion(CBM_VesselStep step)
	{
		// Leave the starter its native W/S input before centering the stopped helm.
		if (m_Controller && !m_Controller.IsEngineOn()) ApplyHeldControls(false);
		super.ContributeMotion(step);
	}
}

modded class SCR_PlayerController
{
	void CBM_RequestHeldControls(IEntity boat, bool hold, float throttle, float rudder, int engineEpoch, int request)
	{
		RplComponent rpl = RplComponent.Cast(boat.FindComponent(RplComponent));
		if (!rpl) return;
		if (Replication.IsClient()) Rpc(CBM_RpcAsk_HeldControls, rpl.Id(), hold, throttle, rudder, engineEpoch, request);
		else CBM_RpcAsk_HeldControls(rpl.Id(), hold, throttle, rudder, engineEpoch, request);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBM_RpcAsk_HeldControls(RplId boatId, bool hold, float throttle, float rudder, int engineEpoch, int request)
	{
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(boatId));
		if (!rpl) return;
		CBM_HelmComponent helm = CBM_HelmComponent.Find(rpl.GetEntity());
		if (helm && !helm.ReceiveHeldControls(GetControlledEntity(), hold, throttle, rudder, engineEpoch))
			helm.CorrectHeldControls(this, request);
	}

	void CBM_CorrectHeldControls(IEntity boat, int request, bool hold, float throttle, float rudder, int engineEpoch)
	{
		RplComponent rpl = RplComponent.Cast(boat.FindComponent(RplComponent));
		if (!rpl) return;
		if (this == GetGame().GetPlayerController())
			CBM_RpcDo_HeldControlsCorrection(rpl.Id(), request, hold, throttle, rudder, engineEpoch);
		else
			Rpc(CBM_RpcDo_HeldControlsCorrection, rpl.Id(), request, hold, throttle, rudder, engineEpoch);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void CBM_RpcDo_HeldControlsCorrection(RplId boatId, int request, bool hold, float throttle, float rudder, int engineEpoch)
	{
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(boatId));
		if (!rpl) return;
		CBM_HelmComponent helm = CBM_HelmComponent.Find(rpl.GetEntity());
		if (helm) helm.ApplyHeldControlsCorrection(GetControlledEntity(), request, hold, throttle, rudder, engineEpoch);
	}
}
