//! Seated poses for mounts without a native passenger animation.
enum STS_EPose
{
	CODRIVER = 1,
	GROUND_UNARMED,
	GROUND_RIFLE
}

[BaseContainerProps()]
class STS_Seat
{
	static bool HasPlayerCamera(IEntity rider)
	{
		PlayerController player = GetGame().GetPlayerController();
		return player && player.GetControlledEntity() == rider && player.GetPlayerCamera() && GetGame().GetCameraManager().CurrentCamera() == player.GetPlayerCamera();
	}

	//! The ankle rides this far above the sole a foot point places.
	protected static const float ANKLE_HEIGHT = 0.1;

	[Attribute(desc: "Where the rider sits. Empty: the compartment's passenger point.")]
	protected ref PointInfo m_SeatPoint;

	[Attribute(desc: "Where a rider who gets off is put down. Only a seat with no compartment uses it: a compartment seat gets off through its compartment.")]
	protected ref PointInfo m_ExitPoint;

	[Attribute(STS_EPose.CODRIVER.ToString(), UIWidgets.ComboBox, "Seated pose when the vehicle has no passenger animation.", enums: ParamEnumArray.FromEnum(STS_EPose))]
	STS_EPose m_ePose;

	[Attribute("120", desc: "How far the rider aims to either side of the seat's heading, in degrees.", params: "0 180")]
	float m_fAimYawLimit;

	[Attribute("0", desc: "The game pulls the weapon back or lowers it where it would pass through something. Off: the weapon stays up and passes through.")]
	bool m_bNativeWeaponObstruction;

	[Attribute(desc: "Where the left sole rests. Set both foot points or neither.")]
	protected ref PointInfo m_LeftFootPoint;

	[Attribute(desc: "Where the right sole rests.")]
	protected ref PointInfo m_RightFootPoint;

	[Attribute("20", desc: "Collision damage to the vehicle's occupants above which the rider is thrown off.", params: "0 inf")]
	float m_fCrashEjectDamage;

	protected IEntity m_Vehicle;
	protected BaseCompartmentSlot m_Compartment;
	protected STS_TakeSeatAction m_TakeAction;
	protected int m_iIndex = -1;
	//! The rider hangs from a slot of the seat's own, fixed to the vehicle where the seat point was.
	protected ref EntitySlotInfo m_Slot;
	protected IEntity m_Rider;
	protected bool m_bHeld;
	protected bool m_bFootPoints;
	protected vector m_vLeftFoot;
	protected vector m_vLeftFootAngles;
	protected vector m_vRightFoot;
	protected vector m_vRightFootAngles;
	//! Server: how long the rider has been away from the seat, in seconds.
	float m_fAway;

	//------------------------------------------------------------------------------------------------
	void Bind(notnull IEntity vehicle, BaseCompartmentSlot compartment, int index, STS_TakeSeatAction take = null)
	{
		m_Vehicle = vehicle;
		m_Compartment = compartment;
		m_TakeAction = take;
		m_iIndex = index;

		PointInfo point = m_SeatPoint;
		if (point)
			point.Init(vehicle);
		else if (compartment)
			point = compartment.GetPassengerPointInfo();

		vector seat[4];
		Math3D.MatrixIdentity4(seat);
		if (point)
			ToVehicle(point, seat);

		m_Slot = new EntitySlotInfo();
		m_Slot.Init(vehicle);
		m_Slot.Set(vehicle, "", seat);

		if (m_ExitPoint)
			m_ExitPoint.Init(vehicle);

		m_bFootPoints = m_LeftFootPoint && m_RightFootPoint;
		if (!m_bFootPoints)
			return;

		m_LeftFootPoint.Init(vehicle);
		m_RightFootPoint.Init(vehicle);
		FootTarget(m_LeftFootPoint, seat, m_vLeftFoot, m_vLeftFootAngles);
		FootTarget(m_RightFootPoint, seat, m_vRightFoot, m_vRightFootAngles);
	}

	//------------------------------------------------------------------------------------------------
	protected void ToVehicle(notnull PointInfo point, out vector local[4])
	{
		vector world[4], vehicle[4];
		point.GetWorldTransform(world);
		m_Vehicle.GetWorldTransform(vehicle);
		Math3D.MatrixInvMultiply4(vehicle, world, local);
	}

	//------------------------------------------------------------------------------------------------
	//! A foot point as the rider's own leg sees it: the rider never moves on the seat.
	protected void FootTarget(notnull PointInfo point, vector seat[4], out vector position, out vector angles)
	{
		vector foot[4], local[4];
		ToVehicle(point, foot);
		Math3D.MatrixInvMultiply4(seat, foot, local);
		position = local[3] + vector.Up * ANKLE_HEIGHT;
		angles = Math3D.MatrixToAngles(local) * Math.DEG2RAD;
	}

	//------------------------------------------------------------------------------------------------
	int GetIndex()
	{
		return m_iIndex;
	}

	//------------------------------------------------------------------------------------------------
	IEntity GetVehicle()
	{
		return m_Vehicle;
	}

	//------------------------------------------------------------------------------------------------
	//! Null for a seat carried by a take-seat action.
	BaseCompartmentSlot GetCompartment()
	{
		return m_Compartment;
	}

	bool GetAnimationSeatType(out int seatType)
	{
		BaseContainer manager = m_Compartment.GetManager().GetComponentSource(m_Compartment.GetOwner());
		if (!manager)
			return false;

		BaseContainerList slots = manager.GetObjectArray("CompartmentSlots");
		if (!slots)
			return false;

		string name = m_Compartment.GetCompartmentName();
		for (int i = 0; i < slots.Count(); i++)
		{
			BaseContainer slot = slots.Get(i);
			if (slot && slot.GetName() == name)
				return slot.Get("SeatType", seatType);
		}
		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected CompartmentDoorInfo GetMainDoor()
	{
		array<int> doors = {};
		if (!m_Compartment || !m_Compartment.GetAvailableDoorIndices(doors))
			return null;

		BaseCompartmentManagerComponent compartments = m_Compartment.GetManager();
		if (compartments.IsDoorFake(doors[0]))
			return null;

		// A seat assembly can number the same door differently from the vehicle that owns its action.
		return compartments.GetDoorInfo(doors[0]);
	}

	// The stock clearance trace excludes the rider's hierarchy. Include the cab during
	// that query so it can still detect a real obstacle beside the door.
	static IEntity LinkMountForDoorCheck(VehicleDoorUserAction door, IEntity user)
	{
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(user);
		if (!seat || seat.m_Vehicle != door.GetOwner() || !door.GetDoorInfo() || door.GetDoorInfo() != seat.GetMainDoor())
			return null;

		IEntity mount = seat.m_Slot.GetOwner();
		if (!mount || user.GetParent() != mount || mount.GetParent() || mount == seat.m_Vehicle)
			return null;

		seat.m_Vehicle.AddChild(mount, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
		if (mount.GetParent() != seat.m_Vehicle)
			return null;
		return mount;
	}

	//------------------------------------------------------------------------------------------------
	//! The vehicle door key operates the first door assigned to the native compartment.
	void ToggleDoor()
	{
		CompartmentDoorInfo mainDoor = GetMainDoor();
		if (!mainDoor || !m_Rider)
			return;

		BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(m_Vehicle.FindComponent(BaseActionsManagerComponent));
		if (!manager || !manager.IsEnabled())
			return;

		array<BaseUserAction> actions = {};
		manager.GetActionsList(actions);
		foreach (BaseUserAction action : actions)
		{
			VehicleDoorUserAction door = VehicleDoorUserAction.Cast(action);
			if (!door || door.GetDoorInfo() != mainDoor || !door.CanBeShown(m_Rider) || !door.CanBePerformed(m_Rider))
				continue;

			door.PerformAction(m_Vehicle, m_Rider);
			return;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The native outside-door animation moves the character to the entry point.
	static bool OperateDoorFromSeat(IEntity vehicle, IEntity user, int doorIndex, bool open)
	{
		STS_Seat seat = STS_VehicleComponent.GetSeatOf(user);
		if (!seat)
			return false;

		if (seat.GetVehicle() == vehicle)
		{
			CompartmentAccessComponent access = ChimeraCharacter.Cast(user).GetCompartmentAccessComponent();
			if (open)
				access.OpenDoor(vehicle, ECharacterDoorAnimType.NO_CHARACTER_ANIM, doorIndex);
			else
				access.CloseDoor(vehicle, ECharacterDoorAnimType.NO_CHARACTER_ANIM, doorIndex);
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: use the boarding action for the rider's actual position and compartment.
	bool CanBoard(notnull ChimeraCharacter rider)
	{
		BaseUserAction action = m_TakeAction;
		BaseCompartmentSlot current = rider.GetCompartmentAccessComponent().GetCompartment();
		STS_Seat riding = STS_VehicleComponent.GetSeatOf(rider);
		// Native entry and scripted placement already put this rider in the target compartment.
		if (m_Compartment && current == m_Compartment && m_Compartment.GetOccupant() == rider)
			return true;

		SCR_BaseLockComponent lock = SCR_BaseLockComponent.Cast(m_Vehicle.FindComponent(SCR_BaseLockComponent));
		if (lock && lock.IsLocked(rider, m_Compartment))
			return false;

		if (m_Compartment)
		{
			if (m_Compartment.GetOccupant() || m_Compartment.IsGetInLockedFor(rider))
				return false;

			if (current || riding)
				action = m_Compartment.GetSwitchSeatAction();
			if (!action && !current)
				action = m_Compartment.GetGetInAction();
		}

		if (!action || action.WasDisabledByServer() || !action.CanBeShown(rider))
			return false;

		if (current || riding)
			return m_Compartment && action.CanBePerformed(rider);

		return !m_Compartment && CanBoardFromGround(rider, action);
	}

	//------------------------------------------------------------------------------------------------
	protected bool CanBoardFromGround(notnull ChimeraCharacter rider, notnull BaseUserAction action)
	{
		PlayerManager players = GetGame().GetPlayerManager();
		PlayerController player = players.GetPlayerController(players.GetPlayerIdFromControlledEntity(rider));
		if (!player)
			return false;

		BaseInteractionHandlerComponent interaction = BaseInteractionHandlerComponent.Cast(player.FindComponent(BaseInteractionHandlerComponent));
		ActionsManagerComponent manager = action.GetActionsManager();
		if (!interaction || !manager || !manager.IsEnabled())
			return false;

		float range = action.GetVisibilityRange();
		if (range <= 0)
			range = interaction.GetVisibilityRange();

		array<UserActionContext> contexts = {};
		manager.GetContextList(contexts);
		foreach (UserActionContext context : contexts)
		{
			if (action.GetContextIndex(context.GetContextName()) < 0)
				continue;

			vector origin = context.GetOrigin();
			if (Math.Min(vector.DistanceSq(origin, rider.GetOrigin()), vector.DistanceSq(origin, rider.EyePosition())) > range * range)
				continue;

			return action.CanBePerformed(rider);
		}
		return false;
	}

	//------------------------------------------------------------------------------------------------
	EntitySlotInfo GetSlot()
	{
		return m_Slot;
	}

	//------------------------------------------------------------------------------------------------
	void SetSlotOwner(notnull IEntity owner)
	{
		vector local[4];
		m_Slot.GetLocalTransform(local);
		m_Slot.Set(owner, "", local);
	}

	//------------------------------------------------------------------------------------------------
	//! The character attached to the seat on this machine.
	IEntity GetRider()
	{
		return m_Rider;
	}

	//------------------------------------------------------------------------------------------------
	void SetRider(IEntity rider)
	{
		m_Rider = rider;
		m_bHeld = rider != null;
		m_fAway = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether a rider was attached and has not been let go of. Their character may be gone.
	bool IsHeld()
	{
		return m_bHeld;
	}

	//------------------------------------------------------------------------------------------------
	void GetSeatTransform(out vector world[4])
	{
		vector vehicle[4], local[4];
		m_Vehicle.GetWorldTransform(vehicle);
		m_Slot.GetLocalTransform(local);
		Math3D.MatrixMultiply4(vehicle, local, world);
	}

	//------------------------------------------------------------------------------------------------
	bool GetExitTransform(out vector world[4])
	{
		if (!m_ExitPoint)
			return false;

		m_ExitPoint.GetWorldTransform(world);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	bool HasFootPoints()
	{
		return m_bFootPoints;
	}

	//------------------------------------------------------------------------------------------------
	void GetFootTargets(out vector left, out vector leftAngles, out vector right, out vector rightAngles)
	{
		left = m_vLeftFoot;
		leftAngles = m_vLeftFootAngles;
		right = m_vRightFoot;
		rightAngles = m_vRightFootAngles;
	}
}

modded class BaseCompartmentSlot
{
	[Attribute(desc: "Add an STS_Seat to enable this compartment or replace its profile seat. Requires STS_VehicleComponent.", category: "Shootin' Seats")]
	protected ref STS_Seat m_STSSeat;

	//------------------------------------------------------------------------------------------------
	override bool IsCompartmentAccessible()
	{
		return super.IsCompartmentAccessible() && (!m_STSSeat || !m_STSSeat.IsHeld());
	}

	//------------------------------------------------------------------------------------------------
	STS_Seat STS_GetSeat()
	{
		return m_STSSeat;
	}

	void STS_ApplyProfile(notnull STS_NamedSeat seat)
	{
		if (!m_STSSeat)
			m_STSSeat = seat;
	}
}

[BaseContainerProps(), SCR_BaseContainerCustomTitleField("m_sCompartment", "Seat %1")]
class STS_NamedSeat : STS_Seat
{
	[Attribute(desc: "Name of the native compartment on this vehicle.")]
	string m_sCompartment;
}

enum STS_EWindowAim
{
	CLEAR,
	BLOCKED,
	THROUGH
}

[BaseContainerProps(), SCR_BaseContainerCustomTitleField("m_sCompartment", "Window seat %1")]
class STS_WindowSeat : STS_NamedSeat
{
	[Attribute(desc: "Adjacent pane slot, separated by / for nested parts. Leave empty for interior seats.")]
	protected string m_sWindowSlot;
	protected ref array<string> m_WindowPath;
	protected ref TraceParam m_Clearance;

	IEntity GetWindow()
	{
		if (m_sWindowSlot.IsEmpty()) return null;
		if (!m_WindowPath)
		{
			m_WindowPath = {};
			m_sWindowSlot.Split("/", m_WindowPath, true);
		}

		IEntity part = m_Vehicle;
		foreach (string name : m_WindowPath)
		{
			SlotManagerComponent slots = SlotManagerComponent.Cast(part.FindComponent(SlotManagerComponent));
			if (!slots) return null;
			EntitySlotInfo slot = slots.GetSlotByName(name);
			if (!slot) return null;
			part = slot.GetAttachedEntity();
			if (!part) return null;
		}
		if (part == m_Vehicle) return null;
		return part;
	}

	STS_EWindowAim CheckAim(notnull ChimeraCharacter rider, notnull BaseWeaponComponent weapon, vector aimAngles, vector parent[4])
	{
		vector eye = rider.EyePosition();
		vector start = eye;
		IEntity window = GetWindow();
		bool sights;
		if (window)
		{
			CharacterControllerComponent controller = rider.GetCharacterController();
			CameraHandlerComponent handler = controller.GetCameraHandlerComponent();
			sights = controller.IsWeaponADS() || (handler && handler.IsCameraBlending());
			if (!sights && HasPlayerCamera(rider) && !controller.IsInThirdPersonView())
			{
				vector camera[4];
				rider.GetWorld().GetCurrentCamera(camera);
				start = camera[3];
			}
		}
		vector aim[3];
		Math3D.AnglesToMatrix(aimAngles * Math.RAD2DEG, aim);
		vector mins, maxs;
		weapon.GetOwner().GetBounds(mins, maxs);
		// The grip is ahead of the eye. Bounds behind it do not extend into the cabin.
		float reach = Math.Max(0.5, maxs[2] + 0.25);
		vector forward = aim[2].Multiply3(parent);
		bool through = window && CrossesWindow(window, start, start + forward * reach);
		bool handgun = weapon.GetWeaponType() == EWeaponType.WT_HANDGUN;
		// Only the side opening follows the camera. The extended pistol pose reaches 66 cm from the eyes.
		if (!through)
		{
			start = eye;
			if (handgun) reach = Math.Max(reach, 0.66);
		}
		else
		{
			DamageManagerComponent damage = DamageManagerComponent.Cast(window.FindComponent(DamageManagerComponent));
			if (!damage || damage.GetState() != EDamageState.DESTROYED)
				return STS_EWindowAim.BLOCKED;
		}
		vector end = start + forward * reach;
		if (!BarrelFits(rider, start, end))
			return STS_EWindowAim.BLOCKED;

		// Check below the view as well, including across the cabin.
		if (!through || !sights)
		{
			vector offset = parent[1] * -0.10;
			if (handgun) offset = parent[1] * -0.08;
			else if (!through) offset += aim[0].Multiply3(parent) * 0.10;
			if (!BarrelFits(rider, start + offset, end + offset)) return STS_EWindowAim.BLOCKED;
		}
		if (through) return STS_EWindowAim.THROUGH;
		return STS_EWindowAim.CLEAR;
	}

	protected bool BarrelFits(notnull ChimeraCharacter rider, vector start, vector end)
	{
		if (!m_Clearance)
		{
			m_Clearance = new TraceParam();
			m_Clearance.LayerMask = EPhysicsLayerDefs.Projectile;
			m_Clearance.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		}
		m_Clearance.Start = start;
		m_Clearance.End = end;
		m_Clearance.Exclude = rider;
		return rider.GetWorld().TraceMove(m_Clearance, OutsideRider) >= 1;
	}

	//! Destruction removes the mesh. Its disabled physics shape still describes the moving opening.
	protected bool CrossesWindow(notnull IEntity window, vector start, vector end)
	{
		Physics physics = window.GetPhysics();
		if (!physics)
			return false;

		vector from = window.CoordToLocal(start);
		vector to = window.CoordToLocal(end);
		for (int i = 0; i < physics.GetNumGeoms(); i++)
		{
			vector geom[4], mins, maxs;
			physics.GetGeomTransform(i, geom);
			physics.GetGeomDirectBounds(i, mins, maxs);
			float hit = Math3D.IntersectionRayBox(from.InvMultiply4(geom), to.InvMultiply4(geom), mins, maxs);
			if (hit >= 0 && hit < 1)
				return true;
		}
		return false;
	}

	protected bool OutsideRider(notnull IEntity entity)
	{
		IEntity parent = entity.GetParent();
		while (parent)
		{
			if (parent == m_Rider)
				return false;

			parent = parent.GetParent();
		}
		return true;
	}
}

[BaseContainerProps(configRoot: true), SCR_BaseContainerCustomTitleField("m_sPrefabGUID", "Vehicle %1")]
class STS_VehicleSeatProfile
{
	[Attribute(desc: "Vehicle prefab GUID, 16 hex digits without braces or path. The vehicle add-on stays optional.")]
	string m_sPrefabGUID;

	[Attribute(desc: "Compartments that players can shoot from.")]
	ref array<ref STS_NamedSeat> m_aSeats;
}
