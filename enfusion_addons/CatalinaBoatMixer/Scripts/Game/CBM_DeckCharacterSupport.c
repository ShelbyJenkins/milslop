enum CBM_DeckTransition
{
	NONE,
	PLACED,
	ENTRY_PENDING,
	BOARDING,
	EXIT_PENDING,
	EXITING,
	CANCELLING
}

//! Keep character poses in the moving deck's frame through network gaps and seat transitions.
modded class SCR_CompartmentAccessComponent
{
	//! How long this machine holds its own player on the deck after a seat exit, past the second the
	//! engine can take to link them, and how near the deck their feet must be for it.
	protected static const float CBM_EXIT_HOLD_MS = 1500;
	protected static const float CBM_EXIT_FEET_REACH = 0.25;

	protected static ref array<SCR_CompartmentAccessComponent> s_aCBMSupported = {};
	protected static bool s_bCBMHadDeck;
	// Cache one deck frame; transitions temporarily take over its anchor.
	protected IEntity m_CBMShip;
	protected BaseCompartmentSlot m_CBMSlot;
	protected vector m_vCBMLocal;
	protected vector m_vCBMExitLocal;
	protected float m_fCBMUntil;
	protected float m_fCBMContactSince = -1;
	protected float m_fCBMHeldSince = -1;
	protected int m_iCBMSequence;
	protected int m_iCBMRequest;
	protected CBM_DeckTransition m_eCBMTransition;
	protected IEntity m_CBMContact;
	protected vector m_mCBMParentToContact[4];
	protected vector m_mCBMLastNativeParent[4];
	protected vector m_vCBMNativeLocal;
	protected vector m_vCBMAdjustedLocal;
	protected bool m_bCBMAdjusted;

	//! Bridge an explicit placement until native character contact owns the deck frame.
	void CBM_BeginDeckPlacement(IEntity ship, vector local)
	{
		m_CBMShip = ship;
		m_CBMSlot = null;
		m_vCBMLocal = local;
		m_eCBMTransition = CBM_DeckTransition.PLACED;
		m_fCBMUntil = GetGame().GetWorld().GetWorldTime() + 500;
		m_fCBMContactSince = -1;
		m_CBMContact = null;
		m_bCBMAdjusted = false;
		if (!s_aCBMSupported.Contains(this))
			s_aCBMSupported.Insert(this);
	}

	protected bool CBM_UpdatePlacement()
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		if (!character || !m_CBMShip || m_CBMShip.IsDeleted() || GetGame().GetWorld().GetWorldTime() >= m_fCBMUntil)
		{
			CBM_EndTransition();
			return false;
		}
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		CharacterControllerComponent controller = character.GetCharacterController();
		if (!animation || !controller || controller.IsDead() || controller.IsUnconscious() || animation.IsRagdollActive() || IsInCompartment())
		{
			CBM_EndTransition();
			return false;
		}
		if (!animation.PhysicsIsLinked())
		{
			m_fCBMContactSince = -1;
			CBM_PlaceUnlinked(character, m_CBMShip.CoordToParent(m_vCBMLocal));
			return true;
		}
		IEntity linked = animation.GetLinkedEntity();
		if (linked && linked.GetRootParent() == m_CBMShip)
		{
			float now = GetGame().GetWorld().GetWorldTime();
			if (m_fCBMContactSince < 0) m_fCBMContactSince = now;
			// Keep native contact height, and remove drift accumulated before the link arrived.
			vector local = m_vCBMLocal;
			local[1] = m_CBMShip.CoordToLocal(character.GetOrigin())[1];
			vector parent[4], pose[4];
			animation.PhysicsGetParentTransform(parent);
			character.GetWorldTransform(pose);
			pose[3] = m_CBMShip.CoordToParent(local);
			character.SetOrigin(pose[3].InvMultiply4(parent));
			character.SetWorldTransform(pose);
			character.Update();
			if (now - m_fCBMContactSince < 250)
				return true;
		}
		CBM_EndTransition();
		return false;
	}

	static IEntity CBM_SeatVehicle(BaseCompartmentSlot slot)
	{
		IEntity vehicle;
		if (slot) vehicle = slot.GetOwner();
		// Native GetVehicle walks past a carried vehicle into its temporary ship parent.
		while (vehicle && !Vehicle.Cast(vehicle)) vehicle = vehicle.GetParent();
		return vehicle;
	}

	protected static BaseCompartmentSlot CBM_FindSlot(RplId vehicleId, int slotId)
	{
		RplComponent replication = RplComponent.Cast(Replication.FindItem(vehicleId));
		if (!replication || !replication.GetEntity())
			return null;
		BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(replication.GetEntity().FindComponent(BaseCompartmentManagerComponent));
		if (!manager)
			return null;
		return manager.FindCompartment(slotId);
	}

	void CBM_BeginDeckTransition(CBM_FlightDeckComponent deck, BaseCompartmentSlot slot, vector local, bool entering)
	{
		if (!deck || !slot)
			return;
		RplComponent replication = RplComponent.Cast(slot.GetOwner().FindComponent(RplComponent));
		if (!replication)
			return;
		m_iCBMSequence++;
		CBM_SetSupport(deck.GetOwner(), slot, local, entering);
		Rpc(CBM_RequestSupport, m_iCBMSequence, replication.Id(), slot.GetCompartmentSlotID(), local, entering);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBM_RequestSupport(int sequence, RplId vehicleId, int slotId, vector local, bool entering)
	{
		if (sequence <= m_iCBMRequest)
			return;
		m_iCBMRequest = sequence;
		BaseCompartmentSlot slot = CBM_FindSlot(vehicleId, slotId);
		CBM_FlightDeckComponent deck;
		if (slot)
			deck = CBM_FlightDeckComponent.DeckBelow(CBM_SeatVehicle(slot));
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		bool valid = deck && character && !character.GetCharacterController().IsDead();
		if (valid)
		{
			// The native action still owns seat availability and access checks. Bound the
			// requested support point to that seat, allowing the delayed character pose.
			float distance = vector.Distance(deck.GetOwner().CoordToParent(local), slot.GetPosition());
			valid = distance >= 0 && distance <= 6 && vector.Distance(character.GetOrigin(), slot.GetPosition()) <= 20;
			if (entering)
				valid = valid && (!slot.GetOccupant() || slot.GetOccupant() == character) && (!slot.IsGetInLocked() || !slot.IsGetInLockedFor(character));
		}
		if (!valid)
		{
			CBM_CancelSupport(sequence);
			return;
		}
		CBM_ReceiveSupport(sequence, vehicleId, slotId, local, entering);
		Rpc(CBM_ReceiveSupport, sequence, vehicleId, slotId, local, entering);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void CBM_ReceiveSupport(int sequence, RplId vehicleId, int slotId, vector local, bool entering)
	{
		if (sequence <= m_iCBMSequence)
			return;
		m_iCBMSequence = sequence;
		BaseCompartmentSlot slot = CBM_FindSlot(vehicleId, slotId);
		if (!slot)
			return;
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.DeckBelow(CBM_SeatVehicle(slot));
		if (deck)
			CBM_SetSupport(deck.GetOwner(), slot, local, entering);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void CBM_CancelSupport(int sequence)
	{
		if (sequence < m_iCBMRequest)
			return;
		m_iCBMRequest = sequence;
		CBM_ReceiveCancel(sequence);
		Rpc(CBM_ReceiveCancel, sequence);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void CBM_ReceiveCancel(int sequence)
	{
		if (sequence < m_iCBMSequence)
			return;
		// Native cancellation travels separately; keep a remote unlinked character
		// supported until its own command has released it back to deck contact.
		bool owner = GetOwner() == SCR_PlayerController.GetLocalControlledEntity();
		bool waiting = sequence == m_iCBMSequence && m_eCBMTransition != CBM_DeckTransition.NONE && !owner;
		m_iCBMSequence = sequence;
		if (waiting)
			m_eCBMTransition = CBM_DeckTransition.CANCELLING;
		else
			CBM_EndTransition(owner);
	}

	protected void CBM_SetSupport(IEntity ship, BaseCompartmentSlot slot, vector local, bool entering)
	{
		m_vCBMExitLocal = local;
		CBM_DeckTransition phase = CBM_DeckTransition.EXITING;
		if (entering) phase = CBM_DeckTransition.ENTRY_PENDING;
		// An exit RPC can overtake native entry; keep its anchor until the seat arrives.
		else if (m_eCBMTransition != CBM_DeckTransition.NONE && m_eCBMTransition != CBM_DeckTransition.EXITING && m_CBMShip == ship && !IsInCompartment())
		{
			phase = CBM_DeckTransition.EXIT_PENDING;
			local = m_vCBMLocal;
		}
		m_CBMShip = ship;
		m_CBMSlot = slot;
		m_vCBMLocal = local;
		m_eCBMTransition = phase;
		m_fCBMContactSince = -1;
		m_fCBMHeldSince = -1;
		m_fCBMUntil = GetGame().GetWorld().GetWorldTime() + 10000;
		if (!s_aCBMSupported.Contains(this))
			s_aCBMSupported.Insert(this);
	}

	protected void CBM_EndTransition(bool interrupt = false)
	{
		if (interrupt && (m_eCBMTransition == CBM_DeckTransition.ENTRY_PENDING || m_eCBMTransition == CBM_DeckTransition.BOARDING) && !IsInCompartment())
			InterruptVehicleActionQueue(true, true, true);
		// Keep the cached frame until native cancellation or deck contact arrives.
		m_eCBMTransition = CBM_DeckTransition.NONE;
		m_CBMSlot = null;
	}

	static void CBM_UpdateDeckCharacters(World world, bool present = true, bool collision = false)
	{
		if (world != GetGame().GetWorld())
			return;
		bool active = CBM_FlightDeckComponent.HasDeck(world);
		if (!active)
			CBM_DeckCharacterCollision.Restore(true);
		if (!active && !s_bCBMHadDeck && s_aCBMSupported.IsEmpty())
			return;
		s_bCBMHadDeck = active;
		for (int index = s_aCBMSupported.Count() - 1; index >= 0; index--)
		{
			SCR_CompartmentAccessComponent access = s_aCBMSupported[index];
			if (!access || !access.CBM_UpdateTransition())
				s_aCBMSupported.Remove(index);
		}
		PlayerManager manager = GetGame().GetPlayerManager();
		if (!manager)
			return;
		IEntity localPlayer = SCR_PlayerController.GetLocalControlledEntity();
		array<int> players = {};
		manager.GetPlayers(players);
		foreach (int id : players)
		{
			ChimeraCharacter character = ChimeraCharacter.Cast(manager.GetPlayerControlledEntity(id));
			if (!character || character == localPlayer)
				continue;
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(character.GetCompartmentAccessComponent());
			if (access)
			{
				access.CBM_RestoreNativeCharacter(character);
				if (present && active)
					access.CBM_PlaceLinkedCharacter(character);
			}
			if (collision && active)
				CBM_DeckCharacterCollision.Suppress(character);
		}
		if (collision)
			CBM_DeckCharacterCollision.Restore();
	}

	protected void CBM_RestoreNativeCharacter(ChimeraCharacter character)
	{
		if (!m_bCBMAdjusted)
			return;
		m_bCBMAdjusted = false;
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (!animation || !animation.PhysicsIsLinked() || animation.IsRagdollActive() || IsInCompartment() || animation.GetLinkedEntity() != m_CBMContact)
			return;
		vector local[4];
		animation.PhysicsGetTransformLS(local);
		// A fresh native update supersedes our temporary physics placement.
		if (vector.DistanceSq(local[3], m_vCBMAdjustedLocal) < 0.00000001)
			character.SetOrigin(m_vCBMNativeLocal);
	}

	protected void CBM_PlaceLinkedCharacter(ChimeraCharacter character)
	{
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		CharacterControllerComponent controller = character.GetCharacterController();
		bool valid = animation && controller && !controller.IsDead() && !controller.IsUnconscious() && !animation.IsRagdollActive();
		if (!valid || IsInCompartment())
		{
			if (valid && CBM_FlightDeckComponent.DeckBelow(CBM_SeatVehicle(GetCompartment())))
			{
				vector seated[4];
				animation.PhysicsGetTransformWS(seated);
				character.SetWorldTransform(seated);
				character.Update();
			}
			m_CBMContact = null;
			if (m_eCBMTransition == CBM_DeckTransition.NONE)
				m_CBMShip = null;
			return;
		}
		IEntity linked;
		if (animation.PhysicsIsLinked())
			linked = animation.GetLinkedEntity();
		if (!linked || !linked.GetRootParent().FindComponent(CBM_FlightDeckComponent))
		{
			m_CBMContact = null;
			// Native boarding and the support RPC can arrive in either order.
			if (m_eCBMTransition == CBM_DeckTransition.NONE)
			{
				if (linked || !character.GetCommandHandler().GetCommandVehicle())
					m_CBMShip = null;
				if (m_CBMShip && !m_CBMShip.IsDeleted() && GetGame().GetWorld().GetWorldTime() < m_fCBMUntil)
					CBM_PlaceUnlinked(character, m_CBMShip.CoordToParent(m_vCBMLocal));
			}
			return;
		}
		vector parent[4], nativeParent[4], contact[4], local[4], corrected[4];
		animation.PhysicsGetParentTransform(parent);
		Math3D.MatrixCopy(parent, nativeParent);
		linked.GetWorldTransform(contact);
		// A stale parent can share the ship's origin while its rotation falls behind.
		bool advanced = !SCR_Math3D.MatrixEqual(nativeParent, m_mCBMLastNativeParent);
		Math3D.MatrixCopy(nativeParent, m_mCBMLastNativeParent);
		if ((m_CBMContact != linked || advanced) && vector.Distance(parent[3], contact[3]) < 0.25)
		{
			Math3D.MatrixInvMultiply4(contact, parent, m_mCBMParentToContact);
			m_mCBMParentToContact[3] = vector.Zero;
			m_CBMContact = linked;
		}
		if (m_CBMContact != linked)
			return;
		animation.PhysicsGetTransformLS(local);
		Math3D.MatrixMultiply4(contact, m_mCBMParentToContact, parent);
		Math3D.MatrixMultiply4(parent, local, corrected);
		if (m_eCBMTransition == CBM_DeckTransition.NONE)
		{
			m_CBMShip = linked.GetRootParent();
			m_vCBMLocal = m_CBMShip.CoordToLocal(corrected[3]);
			m_fCBMUntil = GetGame().GetWorld().GetWorldTime() + 10000;
		}
		m_vCBMNativeLocal = local[3];
		m_vCBMAdjustedLocal = corrected[3].InvMultiply4(nativeParent);
		m_bCBMAdjusted = true;
		// Character SetOrigin uses the physical parent's frame; SetWorldTransform
		// updates presentation only. Keep the native pose intact for the next input step.
		character.SetOrigin(m_vCBMAdjustedLocal);
		animation.PhysicsGetTransformLS(local);
		m_vCBMAdjustedLocal = local[3];
		character.SetWorldTransform(corrected);
		character.Update();
	}

	protected void CBM_PlaceUnlinked(ChimeraCharacter character, vector point)
	{
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (!animation || animation.PhysicsIsLinked())
			return;
		// SetOrigin alone leaves native render interpolation at the old world position.
		vector pose[4];
		character.GetWorldTransform(pose);
		pose[3] = point;
		character.SetOrigin(point);
		character.SetWorldTransform(pose);
		character.Update();
	}

	bool CBM_UpdateTransition()
	{
		if (m_eCBMTransition == CBM_DeckTransition.NONE)
			return false;
		if (m_eCBMTransition == CBM_DeckTransition.PLACED)
			return CBM_UpdatePlacement();
		ChimeraCharacter character = ChimeraCharacter.Cast(GetOwner());
		IEntity vehicle = CBM_SeatVehicle(m_CBMSlot);
		if (!m_CBMShip || !vehicle || !character || character.IsDeleted())
		{
			CBM_EndTransition();
			return false;
		}
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		CharacterControllerComponent controller = character.GetCharacterController();
		CharacterCommandHandlerComponent handler = character.GetCommandHandler();
		bool owner = character == SCR_PlayerController.GetLocalControlledEntity();
		bool command = handler && handler.GetCommandVehicle();
		bool entering = m_eCBMTransition == CBM_DeckTransition.ENTRY_PENDING || m_eCBMTransition == CBM_DeckTransition.BOARDING;
		bool exiting = m_eCBMTransition == CBM_DeckTransition.EXIT_PENDING || m_eCBMTransition == CBM_DeckTransition.EXITING;
		float now = GetGame().GetWorld().GetWorldTime();
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.DeckBelow(vehicle);
		bool cancelled = !animation || !controller || controller.IsDead() || controller.IsUnconscious() || animation.IsRagdollActive();
		cancelled = cancelled || m_CBMShip.IsDeleted() || vehicle.IsDeleted() || now >= m_fCBMUntil || !deck || deck.GetOwner() != m_CBMShip;
		cancelled = cancelled || (entering && m_CBMSlot.GetOccupant() && m_CBMSlot.GetOccupant() != character);
		cancelled = cancelled || (owner && m_eCBMTransition == CBM_DeckTransition.BOARDING && !command && !IsInCompartment());
		if (cancelled || (IsInCompartment() && !exiting))
		{
			if (cancelled && owner)
				Rpc(CBM_CancelSupport, m_iCBMSequence);
			CBM_EndTransition(cancelled && owner);
			return false;
		}
		if (IsInCompartment())
		{
			m_eCBMTransition = CBM_DeckTransition.EXITING;
			m_vCBMLocal = m_vCBMExitLocal;
			return true;
		}
		if (m_eCBMTransition == CBM_DeckTransition.ENTRY_PENDING && command)
			m_eCBMTransition = CBM_DeckTransition.BOARDING;
		if (animation.PhysicsIsLinked())
		{
			m_fCBMHeldSince = -1;
			// Cancellation can precede the native command; allow its contact change to arrive.
			if (!command && m_eCBMTransition != CBM_DeckTransition.ENTRY_PENDING && m_eCBMTransition != CBM_DeckTransition.EXIT_PENDING)
			{
				if (m_fCBMContactSince < 0) m_fCBMContactSince = now;
				if (now - m_fCBMContactSince >= 250)
				{
					CBM_EndTransition();
					return false;
				}
			}
			if (owner && entering)
				m_vCBMLocal = m_CBMShip.CoordToLocal(character.GetOrigin());
			return true;
		}
		m_fCBMContactSince = -1;
		if (m_eCBMTransition != CBM_DeckTransition.EXITING || !owner || CBM_HoldsOwnExit(character, now))
			CBM_PlaceUnlinked(character, m_CBMShip.CoordToParent(m_vCBMLocal));
		return true;
	}

	//! Whether this machine holds its own player where the engine put them down. It puts them on
	//! the deck beside the door and links them to it 0.17 s later, or a second later when they
	//! were linked to the vehicle and its change of owner threw them off. Until then they stand
	//! still in the world while the ship runs on. Not before their feet are on the deck.
	protected bool CBM_HoldsOwnExit(ChimeraCharacter character, float now)
	{
		if (m_fCBMHeldSince < 0)
		{
			vector point, normal;
			if (!CBM_DeckPlacement.Surface(character.GetWorld(), character.GetOrigin(), CBM_EXIT_FEET_REACH, point, normal))
				return false;
			m_vCBMLocal = m_CBMShip.CoordToLocal(character.GetOrigin());
			m_fCBMHeldSince = now;
		}
		return now - m_fCBMHeldSince < CBM_EXIT_HOLD_MS;
	}
}

modded class SCR_CharacterControllerComponent
{
	override void OnPrepareControls(IEntity owner, ActionManager am, float dt, bool player)
	{
		super.OnPrepareControls(owner, am, dt, player);
		if (player)
		{
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(owner.FindComponent(SCR_CompartmentAccessComponent));
			if (access)
				access.CBM_UpdateTransition();
		}
	}
}
