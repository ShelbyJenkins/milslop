//! How a rider's hips and legs sit. The upper body keeps the standing weapon pose.
enum STS_EPose
{
	CODRIVER = 1,
	GROUND_UNARMED,
	GROUND_RIFLE
}

//! One shootin' seat of a vehicle that carries STS_VehicleComponent. A compartment has one in its
//! Shootin' Seat field; a vehicle with no compartment to use has one in an STS_TakeSeatAction.
[BaseContainerProps()]
class STS_Seat
{
	//! The ankle rides this far above the sole a foot point places.
	protected static const float ANKLE_HEIGHT = 0.1;

	[Attribute(desc: "Where the rider sits. Empty: the compartment's passenger point.")]
	protected ref PointInfo m_SeatPoint;

	[Attribute(desc: "Where a rider who gets off is put down. Only a seat with no compartment uses it: a compartment seat gets off through its compartment.")]
	protected ref PointInfo m_ExitPoint;

	[Attribute(STS_EPose.CODRIVER.ToString(), UIWidgets.ComboBox, "Hips and legs of the rider. The upper body keeps the standing weapon pose.", enums: ParamEnumArray.FromEnum(STS_EPose))]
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
	void Bind(notnull IEntity vehicle, BaseCompartmentSlot compartment, int index)
	{
		m_Vehicle = vehicle;
		m_Compartment = compartment;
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

	//------------------------------------------------------------------------------------------------
	EntitySlotInfo GetSlot()
	{
		return m_Slot;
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
		m_Slot.GetWorldTransform(world);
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
	[Attribute(desc: "Makes this compartment a shootin' seat: a player who boards it sits outside the compartment with their own weapons. The vehicle needs the Shootin' Seats component.")]
	protected ref STS_Seat m_STSSeat;

	//------------------------------------------------------------------------------------------------
	STS_Seat STS_GetSeat()
	{
		return m_STSSeat;
	}
}
