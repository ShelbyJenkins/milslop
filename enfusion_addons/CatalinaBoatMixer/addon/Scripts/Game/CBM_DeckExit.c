//! Evaluate native exit limits in the supporting deck's frame, restoring velocity before physics.
class CBM_DeckExitFrame
{
	protected IEntity m_Vehicle;
	protected CBM_FlightDeckComponent m_Deck;
	protected vector m_vVelocity;

	void CBM_DeckExitFrame(IEntity vehicle)
	{
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.DeckBelow(vehicle);
		if (!deck || !vehicle.GetPhysics())
			return;
		m_Vehicle = vehicle;
		m_Deck = deck;
		Physics physics = vehicle.GetPhysics();
		m_vVelocity = physics.GetVelocity();
		vector worldVelocity = m_vVelocity + deck.GetAppliedShift(vehicle);
		physics.SetVelocity(worldVelocity - deck.DeckVelocityAt(vehicle.GetOrigin()));
	}

	void Restore()
	{
		if (!m_Vehicle)
			return;
		Physics physics = m_Vehicle.GetPhysics();
		if (physics)
			physics.SetVelocity(m_vVelocity);
	}

	//! Animated exits recheck world speed after this scope has ended. Use immediate exit
	//! on a supporting deck so acceleration or turning cannot trigger that later ragdoll check.
	bool ExitAtDeckSpeed(IEntity user, int door, ECloseDoorAfterActions closeDoors)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(user);
		if (!m_Vehicle || !character)
			return false;
		CharacterControllerComponent controller = character.GetCharacterController();
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(character.GetCompartmentAccessComponent());
		if (!controller || !access || controller.IsUnconscious())
			return false;
		float threshold = controller.GetVehicleRagdollSpeedMsSq();
		Physics physics = m_Vehicle.GetPhysics();
		if (!physics || physics.GetVelocity().LengthSq() > threshold)
			return false;
		BaseCompartmentSlot slot = access.GetCompartment();
		if (slot && door < 0)
			door = slot.PickDoorIndexForPoint(character.GetOrigin());
		CompartmentDoorInfo doorInfo;
		if (slot)
			doorInfo = slot.GetManager().GetDoorInfo(door);
		PointInfo exitPoint;
		if (doorInfo)
			exitPoint = doorInfo.GetExitTeleportPointInfo();
		if (!exitPoint && doorInfo)
			exitPoint = doorInfo.GetExitPointInfo();
		if (!exitPoint)
			return access.GetOutVehicle(EGetOutType.TELEPORT, door, closeDoors, false);
		vector target[4];
		exitPoint.GetWorldTransform(target);
		vector local = m_Deck.GetOwner().CoordToLocal(target[3]);
		if (!access.GetOutVehicle(EGetOutType.TELEPORT, door, closeDoors, false))
			return true;
		access.CBM_BeginDeckTransition(m_Deck, slot, local, false);
		return true;
	}
}

modded class SCR_GetOutAction
{
	override bool CanBePerformedScript(IEntity user)
	{
		CBM_DeckExitFrame frame = new CBM_DeckExitFrame(GetOwner().GetRootParent());
		bool allowed = super.CanBePerformedScript(user);
		frame.Restore();
		return allowed;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!pOwnerEntity || !pUserEntity || !GetCompartmentSlot())
			return;
		CBM_DeckExitFrame frame = new CBM_DeckExitFrame(GetOwner().GetRootParent());
		if (!frame.ExitAtDeckSpeed(pUserEntity, GetRelevantDoorIndex(pUserEntity), ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE))
			super.PerformAction(pOwnerEntity, pUserEntity);
		frame.Restore();
	}
}

modded class SCR_JumpOutAction
{
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!pOwnerEntity || !pUserEntity || !GetCompartmentSlot())
			return;
		CBM_DeckExitFrame frame = new CBM_DeckExitFrame(GetOwner().GetRootParent());
		if (!frame.ExitAtDeckSpeed(pUserEntity, GetRelevantDoorIndex(pUserEntity), ECloseDoorAfterActions.LEAVE_OPEN))
			super.PerformAction(pOwnerEntity, pUserEntity);
		frame.Restore();
	}
}

//! Native animated boarding rejects carried vehicles at ship speed. Keep the normal UI checks,
//! then enter immediately from the deck or from the parked vehicle's hull.
modded class SCR_GetInUserAction
{
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(pUserEntity);
		// A turret or door gun seat belongs to a child of the vehicle the deck carries.
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.DeckBelow(SCR_CompartmentAccessComponent.CBM_SeatVehicle(GetCompartmentSlot()));
		if (deck && character && GetCompartmentSlot() && CanBePerformed(character))
		{
			CharacterAnimationComponent animation = character.GetAnimationComponent();
			IEntity support;
			if (animation && animation.PhysicsIsLinked()) support = animation.GetLinkedEntity();
			if (support) support = support.GetRootParent();
			bool standingOnVehicle = support == pOwnerEntity.GetRootParent() && !character.IsInVehicle();
			SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(character.GetCharacterController());
			if ((support == deck.GetOwner() || standingOnVehicle) && controller && !controller.IsLoitering())
			{
				SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(character.GetCompartmentAccessComponent());
				vector local = deck.GetOwner().CoordToLocal(character.GetOrigin());
				if (access && access.GetInVehicle(pOwnerEntity, GetCompartmentSlot(), true, GetRelevantDoorIndex(character), ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false))
					access.CBM_BeginDeckTransition(deck, GetCompartmentSlot(), local, true);
				return;
			}
		}
		super.PerformAction(pOwnerEntity, pUserEntity);
	}
}
