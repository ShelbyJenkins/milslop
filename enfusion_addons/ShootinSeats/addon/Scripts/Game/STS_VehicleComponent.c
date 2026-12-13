[ComponentEditorProps(category: "GameScripted/ShootinSeats", description: "Players ride this vehicle's shootin' seats with their own weapons. Uncheck Enabled to switch every seat of the vehicle off.")]
class STS_VehicleComponentClass : ScriptGameComponentClass
{
	[Attribute(desc: "Stock and optional vehicles on Vehicle_Base.et. The closest matching prefab supplies the profile.")]
	ref array<ref STS_VehicleSeatProfile> m_aVehicleProfiles;
}

//! The server replicates rider IDs by seat index. Each peer attaches riders as both entities
//! stream in. Only the character's owner can issue compartment commands.
class STS_VehicleComponent : ScriptGameComponent
{
	//! Rolled or pitched past 120 degrees for this long, the vehicle drops its riders. Seconds.
	protected static const float FLIPPED_SECONDS = 0.5;
	protected static const float FLIPPED_UP = -0.5;
	//! A rider this far from the seat for this long was moved by something else, such as Game
	//! Master, and stays where they were put. The time covers a rider whose machine has not
	//! attached them yet and still reports where they stood.
	protected static const float AWAY_DISTANCE_SQ = 1;
	protected static const float AWAY_SECONDS = 1;
	protected static const float MAP_INTERVAL = 0.25;
	protected static const string LEFT_FOOT = "STS_LeftFoot";
	protected static const string RIGHT_FOOT = "STS_RightFoot";

	//! Seat index to the rider's character.
	[RplProp(onRplName: "WakeSeats")]
	protected ref array<RplId> m_aRiders = {};

	// A wreck can still receive damage after its take-seat actions are gone.
	protected ref array<ref STS_Seat> m_aSeats;
	protected RplComponent m_Replication;
	protected SCR_DamageManagerComponent m_DamageManager;
	protected VehicleAnimationComponent m_VehicleAnimation;
	//! Projectiles skip the shooter's hierarchy. Occupied slots follow the vehicle from a separate root.
	protected IEntity m_RiderMount;
	protected float m_fFlipped;
	protected float m_fMapTime;

	//------------------------------------------------------------------------------------------------
	//! The component of a vehicle whose seats are on, or null. A prefab that unchecks the component's
	//! Enabled gets no component at all.
	static STS_VehicleComponent Find(IEntity vehicle)
	{
		if (!vehicle)
			return null;

		return STS_VehicleComponent.Cast(vehicle.FindComponent(STS_VehicleComponent));
	}

	//! Truck beds and helicopter benches own their compartments on a child entity.
	static STS_VehicleComponent FindCompartmentVehicle(IEntity owner)
	{
		while (owner)
		{
			STS_VehicleComponent vehicle = Find(owner);
			if (vehicle || Vehicle.Cast(owner))
				return vehicle;

			owner = owner.GetParent();
		}
		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! The seat a compartment or a take-seat action carries, if its vehicle's seats are on.
	static STS_Seat FindSeat(BaseCompartmentSlot compartment)
	{
		if (!compartment)
			return null;

		STS_VehicleComponent component = FindCompartmentVehicle(compartment.GetOwner());
		if (!component)
			return null;

		component.GetSeats();
		STS_Seat seat = compartment.STS_GetSeat();
		if (!seat || seat.GetIndex() < 0 || seat.GetVehicle() != component.GetOwner())
			return null;

		return seat;
	}

	//------------------------------------------------------------------------------------------------
	//! The seat the character is attached to on this machine, or null.
	static STS_Seat GetSeatOf(IEntity character)
	{
		ChimeraCharacter rider = ChimeraCharacter.Cast(character);
		if (!rider)
			return null;

		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(rider.GetCharacterController());
		if (!controller)
			return null;

		return controller.STS_GetSeat();
	}

	//------------------------------------------------------------------------------------------------
	//! Replicated indices follow native compartment order, then action order.
	array<ref STS_Seat> GetSeats()
	{
		if (m_aSeats)
			return m_aSeats;

		m_aSeats = {};
		IEntity owner = GetOwner();
		BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(owner.FindComponent(BaseCompartmentManagerComponent));
		if (compartments)
		{
			array<BaseCompartmentSlot> slots = {};
			ApplyProfile(owner, compartments);
			compartments.GetCompartments(slots);
			foreach (BaseCompartmentSlot slot : slots)
			{
				AddSeat(slot.STS_GetSeat(), slot);
			}
		}

		ActionsManagerComponent actions = ActionsManagerComponent.Cast(owner.FindComponent(ActionsManagerComponent));
		if (actions)
		{
			array<BaseUserAction> actionList = {};
			actions.GetActionsList(actionList);
			foreach (BaseUserAction action : actionList)
			{
				STS_TakeSeatAction take = STS_TakeSeatAction.Cast(action);
				if (take)
					AddSeat(take.GetSeat(), null, take);
			}
		}

		if (IsAuthority())
		{
			m_aRiders.Clear();
			foreach (STS_Seat seat : m_aSeats)
			{
				m_aRiders.Insert(RplId.Invalid());
			}

			if (!m_aSeats.IsEmpty())
				Replication.BumpMe();
		}

		return m_aSeats;
	}

	protected void ApplyProfile(IEntity owner, BaseCompartmentManagerComponent compartments)
	{
		STS_VehicleComponentClass data = STS_VehicleComponentClass.Cast(GetComponentData(owner));
		if (!data || !data.m_aVehicleProfiles || !owner.GetPrefabData())
			return;

		for (BaseContainer prefab = owner.GetPrefabData().GetPrefab(); prefab; prefab = prefab.GetAncestor())
		{
			ResourceName name = prefab.GetResourceName();
			if (!name.IsExternal())
				continue;

			string guid = SCR_ResourceNameUtils.GetPrefabGUID(name);
			foreach (int i, STS_VehicleSeatProfile profile : data.m_aVehicleProfiles)
			{
				if (!profile || guid.Compare(profile.m_sPrefabGUID, false) != 0 || !profile.m_aSeats)
					continue;

				// Bind mutates the seat, so each vehicle needs its own instance.
				BaseContainerList profiles = GetComponentSource(owner).GetObjectArray("m_aVehicleProfiles");
				BaseContainerList seats = profiles.Get(i).GetObjectArray("m_aSeats");
				foreach (int j, STS_NamedSeat seat : profile.m_aSeats)
				{
					if (!seat || seat.m_sCompartment.IsEmpty())
						continue;
					BaseCompartmentSlot slot = compartments.FindCompartmentByName(seat.m_sCompartment);
					if (slot && !slot.STS_GetSeat())
						slot.STS_ApplyProfile(STS_NamedSeat.Cast(BaseContainerTools.CreateInstanceFromContainer(seats.Get(j))));
				}
				return;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Has the seats collected again on next use. The actions manager makes the vehicle's actions
	//! after its components, any of which may have asked for the seats by then.
	void ForgetSeats()
	{
		m_aSeats = null;
		WakeSeats();
	}

	protected void WakeSeats()
	{
		if (!SCR_Global.IsEditMode())
			SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddSeat(STS_Seat seat, BaseCompartmentSlot compartment, STS_TakeSeatAction take = null)
	{
		if (!seat)
			return;

		seat.Bind(GetOwner(), compartment, m_aSeats.Count(), take);
		m_aSeats.Insert(seat);
	}

	//------------------------------------------------------------------------------------------------
	//! The seat the server has the character on, whether or not they are attached here yet.
	STS_Seat FindSeatOf(notnull IEntity character)
	{
		RplId id = CharacterId(character);
		if (!id.IsValid())
			return null;

		int index = m_aRiders.Find(id);
		if (index < 0 || index >= GetSeats().Count())
			return null;

		return m_aSeats[index];
	}

	//------------------------------------------------------------------------------------------------
	//! Whether a character who leaves a compartment of this vehicle leaves it for the seat the
	//! server has them on, and not to get off.
	bool IsTakingSeat(notnull ChimeraCharacter character)
	{
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(character.GetCharacterController());
		return controller && !controller.STS_IsLeaving() && FindSeatOf(character);
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the server has anyone on the seat.
	bool IsTaken(notnull STS_Seat seat)
	{
		int index = seat.GetIndex();
		return index >= 0 && index < m_aRiders.Count() && m_aRiders[index].IsValid();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: puts a living player's character on a free seat, from the ground, a compartment or
	//! another seat of this vehicle.
	bool SeatRider(notnull IEntity character, notnull STS_Seat seat)
	{
		int index = seat.GetIndex();
		if (!IsAuthority() || index < 0 || index >= GetSeats().Count() || m_aSeats[index] != seat || IsTaken(seat) || IsDestroyed())
			return false;

		ChimeraCharacter rider = ChimeraCharacter.Cast(character);
		RplId id = CharacterId(character);
		if (!rider || !id.IsValid() || !IsAbleToRide(rider) || !rider.GetCharacterController().IsPlayerControlled())
			return false;

		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(rider.GetCharacterController());
		STS_Seat attached = controller.STS_GetSeat();
		if (attached && attached.GetVehicle() != GetOwner())
			return false;

		if (!seat.CanBoard(rider))
			return false;

		int previous = m_aRiders.Find(id);
		if (previous >= 0)
			m_aRiders[previous] = RplId.Invalid();

		m_aRiders[index] = id;
		WakeSeats();
		Replication.BumpMe();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: takes the character off their seat. Every machine then lets go of them where they sit.
	void ReleaseRider(notnull IEntity character)
	{
		if (!IsAuthority())
			return;

		int index = m_aRiders.Find(CharacterId(character));
		if (index >= 0)
			Clear(index);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: a hard enough crash ejects any rider. Compartment seats also pass on occupant damage.
	void DamageRiders(float damage, EDamageType damageType, notnull Instigator instigator)
	{
		if (!IsAuthority())
			return;

		foreach (int index, STS_Seat seat : GetSeats())
		{
			ChimeraCharacter rider = ChimeraCharacter.Cast(seat.GetRider());
			if (!rider)
				continue;

			if (seat.GetCompartment())
			{
				SCR_DamageManagerComponent damageManager = rider.GetDamageManager();
				if (damageManager)
					damageManager.DamageRandomHitZones(damage, damageType, instigator);
			}

			if (damageType == EDamageType.COLLISION && damage > seat.m_fCrashEjectDamage)
				Clear(index);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Server: the riders of compartments' seats die with the vehicle's occupants.
	void KillRiders(notnull Instigator instigator)
	{
		if (!IsAuthority())
			return;

		foreach (STS_Seat seat : GetSeats())
		{
			ChimeraCharacter rider = ChimeraCharacter.Cast(seat.GetRider());
			if (!rider || !seat.GetCompartment())
				continue;

			SCR_DamageManagerComponent damageManager = rider.GetDamageManager();
			if (damageManager)
				damageManager.Kill(instigator);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Lets go of the seat's rider on this machine. One the engine has in a compartment stays where
	//! the engine put them.
	void Detach(notnull STS_Seat seat)
	{
		ChimeraCharacter rider = ChimeraCharacter.Cast(seat.GetRider());
		seat.SetRider(null);

		seat.GetSlot().DetachEntity(rider && !rider.GetCompartmentAccessComponent().GetCompartment());
		seat.SetSlotOwner(seat.GetVehicle());
		if (rider)
			SCR_CharacterControllerComponent.Cast(rider.GetCharacterController()).STS_Stand();
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		m_Replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		// The vehicle has not stored its own damage manager yet, so SCR_DamageManagerComponent.GetDamageManager finds none.
		m_DamageManager = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		WakeSeats();
	}

	//------------------------------------------------------------------------------------------------
	//! Riders are attached where the vehicle is only a copy too.
	override protected bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override protected void EOnPhysicsMove(IEntity owner)
	{
		UpdateRiderMount(owner);
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateRiderMount(IEntity owner)
	{
		if (!m_RiderMount)
			return;

		vector transform[4];
		owner.GetWorldTransform(transform);
		if (m_RiderMount.SetWorldTransform(transform))
			m_RiderMount.Update();
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		if (m_RiderMount)
		{
			foreach (STS_Seat seat : m_aSeats)
			{
				if (seat.IsHeld())
					Detach(seat);
			}
			delete m_RiderMount;
		}
		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		GetSeats();
		bool recorded = HasRiders();
		if (!recorded && !m_RiderMount)
		{
			ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}

		UpdateRiderMount(owner);
		bool authority = IsAuthority();
		bool drop = authority && recorded && ShouldDropRiders(timeSlice);
		m_fMapTime += timeSlice;
		bool moveMarker = m_fMapTime >= MAP_INTERVAL;
		if (moveMarker)
			m_fMapTime = 0;

		bool attached;
		foreach (int index, STS_Seat seat : GetSeats())
		{
			ChimeraCharacter wanted = FindRider(index);
			if (authority && IsTaken(seat) && (drop || !wanted || !IsAbleToRide(wanted) || !wanted.GetCharacterController().IsPlayerControlled() || IsAway(seat, wanted, timeSlice)))
			{
				Clear(index);
				wanted = null;
			}

			// A rider who cannot ride any more is let go at once, ahead of the server's word.
			if (wanted && !IsAbleToRide(wanted))
				wanted = null;

			if (seat.IsHeld() && (!wanted || seat.GetRider() != wanted))
				Detach(seat);

			if (wanted && !seat.GetRider())
				Board(seat, wanted, timeSlice);

			ChimeraCharacter rider = ChimeraCharacter.Cast(seat.GetRider());
			if (!rider)
				continue;

			attached = true;
			Hold(seat, rider, moveMarker);
			if (!Replication.IsServer())
				SCR_CharacterControllerComponent.Cast(rider.GetCharacterController()).STS_ObservePose(timeSlice);
		}
		// With no native occupant the vehicle can stop animating even as its doors change state.
		if (m_RiderMount && m_VehicleAnimation && !m_VehicleAnimation.IsUpdateEnabled(owner))
		{
			m_VehicleAnimation.UpdateController(owner, timeSlice);
			// Finish a moving door if the last rider was ejected during the swing.
			if (!attached && (m_VehicleAnimation.IsTagOrSecondaryTag(m_VehicleAnimation.BindTag("TagVehicleOpeningDoor"))
				|| m_VehicleAnimation.IsTagOrSecondaryTag(m_VehicleAnimation.BindTag("TagVehicleClosingDoor"))))
				return;
		}

		if (!attached && m_RiderMount)
		{
			ClearEventMask(owner, EntityEvent.PHYSICSMOVE);
			delete m_RiderMount;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Attaches a recorded rider who is out of any compartment. Their own machine first takes them
	//! out of the compartment they sit in; every other machine waits for that to reach it.
	protected void Board(notnull STS_Seat seat, notnull ChimeraCharacter character, float timeSlice)
	{
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(character.GetCharacterController());
		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		if (!controller || !access || controller.STS_IsLeaving())
			return;

		if (access.GetCompartment() || access.IsGettingIn() || access.IsGettingOut())
		{
			RplComponent replication = character.GetRplComponent();
			if (replication && replication.IsOwner())
				controller.STS_LeaveCompartmentFor(seat, timeSlice);

			return;
		}

		Attach(seat, character, controller, false);
	}

	//------------------------------------------------------------------------------------------------
	//! A recorded rider is attached in the call that takes them out of a compartment. A frame later
	//! the engine has linked them to the vehicle they stand in, and a linked character does not
	//! hold to a slot.
	void OnCompartmentLeft(notnull ChimeraCharacter character)
	{
		if (!IsTakingSeat(character) || !IsAbleToRide(character))
			return;

		STS_Seat seat = FindSeatOf(character);
		if (seat.GetRider() == character)
			return;

		if (seat.IsHeld())
			Detach(seat);

		Attach(seat, character, SCR_CharacterControllerComponent.Cast(character.GetCharacterController()), true);
	}

	//------------------------------------------------------------------------------------------------
	protected void Attach(notnull STS_Seat seat, notnull ChimeraCharacter character, notnull SCR_CharacterControllerComponent controller, bool fromCompartment)
	{
		if (!m_RiderMount)
		{
			m_RiderMount = GetGame().SpawnEntity(GenericEntity, GetOwner().GetWorld());
			if (!m_RiderMount)
				return;

			m_VehicleAnimation = VehicleAnimationComponent.Cast(GetOwner().FindComponent(VehicleAnimationComponent));
			SetEventMask(GetOwner(), EntityEvent.PHYSICSMOVE);
		}
		UpdateRiderMount(GetOwner());

		STS_Seat previous = controller.STS_GetSeat();
		if (previous)
			Detach(previous);

		// AttachEntity deletes whatever the slot still holds.
		EntitySlotInfo slot = seat.GetSlot();
		if (slot.GetAttachedEntity())
			slot.DetachEntity(false);

		// Without the teleport the character goes back to where it stood. The new move command
		// applies it now, not a frame late behind a moving vehicle, and ends a compartment exit
		// that would run on and set the character on the nearest surface, a car's roof. The engine
		// takes a teleport only from the character's own machine and the server.
		vector transform[4];
		seat.GetSeatTransform(transform);
		RplComponent replication = character.GetRplComponent();
		if (!replication || replication.IsOwner() || !replication.IsProxy())
			character.Teleport(transform);

		character.Update();
		seat.SetSlotOwner(m_RiderMount);
		slot.AttachEntity(character);
		character.GetAnimationComponent().GetCommandHandler().StartCommand_Move();
		seat.SetRider(character);

		controller.STS_Sit(seat, fromCompartment);
	}

	//------------------------------------------------------------------------------------------------
	//! Every frame, on every machine: an attached character's body stays out of the simulation,
	//! its feet go to the seat's foot points, and its map marker follows the vehicle (an attached
	//! character raises no move events for the map to follow).
	protected void Hold(notnull STS_Seat seat, notnull ChimeraCharacter rider, bool moveMarker)
	{
		Physics physics = rider.GetPhysics();
		if (physics && physics.IsActive())
			physics.SetActive(ActiveState.INACTIVE);

		if (System.IsConsoleApp())
			return;

		if (seat.HasFootPoints())
		{
			vector left, leftAngles, right, rightAngles;
			seat.GetFootTargets(left, leftAngles, right, rightAngles);
			CharacterAnimationComponent animation = rider.GetAnimationComponent();
			animation.SetIKTarget(LEFT_FOOT, "", left, leftAngles);
			animation.SetIKTarget(RIGHT_FOOT, "", right, rightAngles);
		}

		if (!moveMarker)
			return;

		MapDescriptorComponent descriptor = MapDescriptorComponent.Cast(rider.FindComponent(MapDescriptorComponent));
		if (!descriptor || !descriptor.Item())
			return;

		vector origin = rider.GetOrigin();
		descriptor.Item().SetPos(origin[0], origin[2]);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: a destroyed vehicle, or one that stays rolled or pitched past 120 degrees, drops
	//! everyone.
	protected bool ShouldDropRiders(float timeSlice)
	{
		if (IsDestroyed())
			return true;

		if (GetOwner().GetWorldTransformAxis(1)[1] > FLIPPED_UP)
		{
			m_fFlipped = 0;
			return false;
		}

		m_fFlipped += timeSlice;
		return m_fFlipped >= FLIPPED_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	bool IsDestroyed()
	{
		return m_DamageManager && m_DamageManager.GetState() == EDamageState.DESTROYED;
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsAbleToRide(notnull ChimeraCharacter character)
	{
		CharacterControllerComponent controller = character.GetCharacterController();
		return controller && controller.GetLifeState() == ECharacterLifeState.ALIVE && !controller.IsSwimming();
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsAway(notnull STS_Seat seat, notnull ChimeraCharacter character, float timeSlice)
	{
		vector transform[4];
		seat.GetSeatTransform(transform);
		if (seat.GetRider() != character || vector.DistanceSq(character.GetOrigin(), transform[3]) < AWAY_DISTANCE_SQ)
		{
			seat.m_fAway = 0;
			return false;
		}

		seat.m_fAway += timeSlice;
		return seat.m_fAway >= AWAY_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	protected ChimeraCharacter FindRider(int index)
	{
		if (index >= m_aRiders.Count() || !m_aRiders[index].IsValid())
			return null;

		RplComponent replication = RplComponent.Cast(Replication.FindItem(m_aRiders[index]));
		if (!replication)
			return null;

		return ChimeraCharacter.Cast(replication.GetEntity());
	}

	//------------------------------------------------------------------------------------------------
	protected RplId CharacterId(notnull IEntity character)
	{
		RplComponent replication = RplComponent.Cast(character.FindComponent(RplComponent));
		if (!replication)
			return RplId.Invalid();

		return replication.Id();
	}

	//------------------------------------------------------------------------------------------------
	protected bool HasRiders()
	{
		foreach (RplId id : m_aRiders)
		{
			if (id.IsValid())
				return true;
		}
		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected void Clear(int index)
	{
		m_aRiders[index] = RplId.Invalid();
		if (!HasRiders())
			m_fFlipped = 0;

		Replication.BumpMe();
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsAuthority()
	{
		return !m_Replication || !m_Replication.IsProxy();
	}
}

//! What a vehicle does to its occupants, it also does to the riders of its compartments' seats.
modded class SCR_BaseCompartmentManagerComponent
{
	//------------------------------------------------------------------------------------------------
	override void DamageOccupants(float damage, EDamageType damageType, notnull Instigator instigator, bool damageWhileGetIn = false, bool damageWhileGetOut = false)
	{
		super.DamageOccupants(damage, damageType, instigator, damageWhileGetIn, damageWhileGetOut);
		STS_VehicleComponent seats = STS_VehicleComponent.Find(GetOwner());
		if (seats && damage != 0)
			seats.DamageRiders(damage, damageType, instigator);
	}

	//------------------------------------------------------------------------------------------------
	override void KillOccupants(notnull Instigator instigator, bool eject = false, bool gettingIn = false, bool gettingOut = false)
	{
		super.KillOccupants(instigator, eject, gettingIn, gettingOut);
		STS_VehicleComponent seats = STS_VehicleComponent.Find(GetOwner());
		if (seats)
			seats.KillRiders(instigator);
	}
}
