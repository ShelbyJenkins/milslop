// The prefab action marks the S105 and Sports Coupe seats; both boarding and switching use the shared route.
class MS_S105GetInShootingSeatAction : SCR_GetInUserAction {}

modded class SCR_InteractionHandlerComponent
{
	protected UserActionContext m_MS_DriverContext;

	override array<IEntity> GetManualOverrideList(IEntity owner, out vector referencePoint)
	{
		array<IEntity> entities = super.GetManualOverrideList(owner, referencePoint);
		// The stock point one meter ahead of the camera can select the handbrake from a rear seat.
		if (m_MS_DriverContext) referencePoint = m_MS_DriverContext.GetOrigin();
		return entities;
	}

	override protected void HandleOverride(notnull ChimeraCharacter character)
	{
		m_MS_DriverContext = null;
		super.HandleOverride(character);
		if (GetManualCollectionOverride()) return;
		Vehicle car = Vehicle.Cast(character.GetParent());
		if (!car) return;
		SHS_ShootingSeatManagerComponent manager = SHS_ShootingSeatManagerComponent.Cast(character.FindComponent(SHS_ShootingSeatManagerComponent));
		if (!manager || !manager.m_ActiveSeat || !manager.MS_IsS105ShootingSlot(manager.m_ActiveSeat.m_CompartmentSlot) || car.GetPilot()) return;

		BaseActionsManagerComponent actions = BaseActionsManagerComponent.Cast(car.FindComponent(BaseActionsManagerComponent));
		if (!actions) return;
		UserActionContext driver = actions.GetContext("driver");
		CameraBase camera = GetGame().GetCameraManager().CurrentCamera();
		if (!driver || !camera) return;
		vector target = driver.GetOrigin();
		float range = driver.GetVisibilityRange(GetVisibilityRange());
		if (vector.DistanceSq(character.GetOrigin(), target) > range * range) return;
		vector forward = camera.GetWorldTransformAxis(2);
		float radius = driver.GetRadius();
		if (!MS_LooksAtSeat(camera.GetOrigin(), forward, target, radius))
		{
			if (!character.GetCharacterController().IsInThirdPersonView() || !MS_LooksAtSeat(character.EyePosition(), forward, target, radius)) return;
		}

		m_MS_DriverContext = driver;
		m_aCollectedEntities.Insert(car);
		SetManualCollectionOverride(true);
	}

	protected bool MS_LooksAtSeat(vector eye, vector forward, vector target, float radius)
	{
		vector end = eye + forward * vector.Distance(eye, target);
		return Math3D.PointLineSegmentDistanceSqr(target, eye, end) <= radius * radius;
	}
}

modded class SCR_GetInUserAction
{
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		SHS_ShootingSeatManagerComponent manager = SHS_GetSeatManager(pUserEntity);
		BaseCompartmentSlot slot = GetCompartmentSlot();
		if (!manager || !manager.MS_UsesS105ShootingSlot(slot))
		{
			super.PerformAction(pOwnerEntity, pUserEntity);
			return;
		}
		manager.SHS_SetSeatActionHeld(false);
		if (CanBeShownScript(pUserEntity) && CanBePerformedScript(pUserEntity)) manager.MS_EnterS105Seat(slot);
	}
}

modded class SCR_CompartmentAccessComponent
{
	override void SHS_TryAutoShootSeat(int attempts)
	{
		BaseCompartmentSlot slot = GetCompartment();
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		// The S105 uses a procedural pose; native/physics-link recovery needs no extra sit capture delay.
		if (slot && character && character.GetCharacterController().IsPlayerControlled()
			&& MS_S105GetInShootingSeatAction.Cast(slot.GetGetInAction()) && !IsGettingIn() && !IsGettingOut())
			m_bSHS_AutoMoveSettled = true;
		super.SHS_TryAutoShootSeat(attempts);
	}

	override protected void MoveInVehicleOwner(RplId slotEntityID, int slotID, bool performWhenPaused)
	{
		RplComponent vehicleRpl = RplComponent.Cast(Replication.FindItem(slotEntityID));
		if (vehicleRpl)
		{
			BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(vehicleRpl.GetEntity().FindComponent(BaseCompartmentManagerComponent));
			BaseCompartmentSlot slot = compartments.FindCompartment(slotID);
			ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
			SHS_ShootingSeatManagerComponent manager = SHS_ShootingSeatManagerComponent.Cast(GetOwner().FindComponent(SHS_ShootingSeatManagerComponent));
			// AI crew preparation verifies native compartment occupancy before releasing its spawn transaction.
			if (character && character.GetCharacterController().IsPlayerControlled() && manager
				&& manager.MS_EnterS105Seat(slot))
			{
				s_iWaitForVehicleTries = 0;
				return;
			}
		}
		super.MoveInVehicleOwner(slotEntityID, slotID, performWhenPaused);
	}
}

modded class SHS_ShootingSeatManagerComponent
{
	protected bool m_bMS_S105SeatTransfer;

	bool MS_IsS105ShootingSlot(BaseCompartmentSlot slot)
	{
		return slot && slot.CBM_UsesAutomaticShooting() && MS_S105GetInShootingSeatAction.Cast(slot.GetGetInAction());
	}

	bool MS_UsesS105ShootingSlot(BaseCompartmentSlot slot)
	{
		return MS_IsS105ShootingSlot(slot) && m_bAutoInjectSeats && SHS_DriveByConfig.IsEnabledFor(slot.GetOwner());
	}

	bool MS_EnterS105Seat(BaseCompartmentSlot slot)
	{
		if (!MS_UsesS105ShootingSlot(slot) || SHS_IsTransitioning() || !m_RplComponent || !m_RplComponent.IsOwner()
			|| m_CompartmentAccessComponent.IsGettingIn() || m_CompartmentAccessComponent.IsGettingOut()
			|| m_CharacterControllerComponent.IsChangingItem() || m_CharacterControllerComponent.IsPlayingGesture()) return false;
		if (m_ActiveSeat && (!MS_IsS105ShootingSlot(m_ActiveSeat.m_CompartmentSlot)
			|| m_ActiveSeat.GetOwner() != slot.GetOwner() || SHS_WeaponBusyBlocksExit())) return false;
		if (slot.GetOccupant() || (slot.IsReserved() && !slot.IsReservedBy(m_ChimeraCharacter))) return false;

		array<BaseCompartmentSlot> slots = {};
		BaseCompartmentManagerComponent.Cast(slot.GetOwner().FindComponent(BaseCompartmentManagerComponent)).GetCompartments(slots);
		int index = slots.Find(slot);
		if (index < 0) return false;
		SHS_EntitySlotInfoSeat seat = SHS_EntitySlotInfoSeat.SHS_CreateInjected(slot.GetOwner(), slot, index);
		if (!seat || seat.GetAttachedEntity() || seat.m_SHS_ClaimedOccupant) return false;
		TakeSeat(seat);
		return true;
	}

	override bool SHS_SwitchIntoCompartment(BaseCompartmentSlot target)
	{
		// Returning to the paired compartment is also the first step of a normal exit.
		if (!m_ActiveSeat || target == m_ActiveSeat.m_CompartmentSlot || !MS_UsesS105ShootingSlot(target)
			|| !MS_IsS105ShootingSlot(m_ActiveSeat.m_CompartmentSlot)) return super.SHS_SwitchIntoCompartment(target);
		if (!target.GetSwitchSeatAction().CanBePerformedScript(m_ChimeraCharacter)) return false;
		return MS_EnterS105Seat(target);
	}

	override protected void ResolveSeatReference(RplId entityId, string slotName, int actionIndex)
	{
		IEntity vehicle = IEntity.Cast(Replication.FindItem(entityId));
		if (vehicle && slotName == "" && actionIndex <= -1000)
		{
			BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(vehicle.FindComponent(BaseCompartmentManagerComponent));
			array<BaseCompartmentSlot> slots = {};
			if (compartments) compartments.GetCompartments(slots);
			int index = -1000 - actionIndex;
			// The S105 has one manager: its encoded destination is authoritative, even when leaving the driver.
			if (index >= 0 && index < slots.Count() && MS_IsS105ShootingSlot(slots[index])) m_PendingInjectSlot = null;
		}
		super.ResolveSeatReference(entityId, slotName, actionIndex);
	}

	override void RpcDo_SeatState(RplId entityId, string slotName, int actionIndex, bool intoCompartment, bool emergency, bool releaseNoHierarchy)
	{
		if (!m_ActiveSeat || !MS_IsS105ShootingSlot(m_ActiveSeat.m_CompartmentSlot)
			|| entityId != Replication.FindItemId(m_ActiveSeat.GetOwner()) || slotName != "" || actionIndex > -1000
			|| intoCompartment || emergency || releaseNoHierarchy)
		{
			super.RpcDo_SeatState(entityId, slotName, actionIndex, intoCompartment, emergency, releaseNoHierarchy);
			return;
		}

		SHS_EntitySlotInfoSeat previous = m_ActiveSeat;
		ResolveSeatReference(entityId, slotName, actionIndex);
		SHS_EntitySlotInfoSeat target = m_ActiveSeat;
		if (!target || target == previous || !MS_IsS105ShootingSlot(target.m_CompartmentSlot)
			|| target.GetAttachedEntity() || target.m_SHS_ClaimedOccupant || target.m_CompartmentSlot.GetOccupant())
		{
			m_ActiveSeat = previous;
			EncodeSeatReference(previous);
			m_bTransitionLock = false;
			return;
		}

		// Release only the old slot's claim: keep the character parented to the car throughout.
		previous.DetachEntity(false);
		previous.m_SHS_ClaimedOccupant = null;
		SHS_UnlockPairedSlot();
		m_PreviousSeat = previous;
		target.AttachEntity(m_ChimeraCharacter);
		// Reassert the new seat transform/physics without restarting the seated pose or weapon draw.
		m_bMS_S105SeatTransfer = true;
		EnterSeatState(false);
		m_bMS_S105SeatTransfer = false;
		m_bTransitionLock = false;
	}

	protected void MS_ReleaseOtherS105Claims()
	{
		if (!m_SHS_LastSeatVehicle) return;
		BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(m_SHS_LastSeatVehicle.FindComponent(BaseCompartmentManagerComponent));
		if (!compartments) return;
		array<BaseCompartmentSlot> slots = {};
		compartments.GetCompartments(slots);
		foreach (BaseCompartmentSlot slot : slots)
		{
			if (!MS_IsS105ShootingSlot(slot) || (m_ActiveSeat && m_ActiveSeat.m_CompartmentSlot == slot)) continue;
			SHS_EntitySlotInfoSeat seat = slot.SHS_GetEntitySlotInfoSeat();
			if (!seat || seat.m_SHS_ClaimedOccupant != m_ChimeraCharacter) continue;
			// A replicated reference can resolve the new seat before its transfer RPC releases the old claim.
			seat.m_SHS_ClaimedOccupant = null;
			if (seat.GetAttachedEntity() == m_ChimeraCharacter) seat.DetachEntity(false);
			slot.SetCompartmentAccessible(true);
		}
	}

	override protected void LeaveSeatState()
	{
		super.LeaveSeatState();
		MS_ReleaseOtherS105Claims();
	}

	override protected void EnterSeatState(bool firstEntry = true)
	{
		bool cameFromCompartment = m_bCameFromCompartment;
		if (m_bMS_S105SeatTransfer) m_bCameFromCompartment = true;
		super.EnterSeatState(firstEntry);
		MS_ReleaseOtherS105Claims();
		m_bCameFromCompartment = cameFromCompartment;
		if (!m_bMS_S105SeatTransfer && (!firstEntry || !m_ActiveSeat || !m_ActiveSeat.m_CompartmentSlot
			|| !MS_S105GetInShootingSeatAction.Cast(m_ActiveSeat.m_CompartmentSlot.GetGetInAction()))) return;

		// Entry already places us on the cushion; do not play a second sit-down bend.
		m_fSitBlendUntil = 0;
		SetPoseOffsets(0, 0, 0, 0, 0);
		if (m_bMS_S105SeatTransfer) return;
		// Let the procedural pose settle next frame, then use SHS's normal weapon draw.
		GetGame().GetCallqueue().Remove(SHS_PoseSettleLoop);
		GetGame().GetCallqueue().Call(SHS_PoseSettleLoop);
	}
}
