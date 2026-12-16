[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Sirocco boost timed to the driver's movement.")]
class LBR_SiroccoBoostComponentClass : LBR_BoostComponentClass {}

class LBR_SiroccoBoostInput
{
	IEntity Driver;
	bool Held;
	int Direction;
	EVehicleDrivingAssistanceMode Assistance;
	vector Position;
	float Deadline;
}

class LBR_SiroccoBoostComponent : LBR_BoostComponent
{
	protected static const int MAX_PENDING_INPUTS = 16;
	protected EventHandlerManagerComponent m_VehicleEvents;
	protected ref array<ref LBR_SiroccoBoostInput> m_aInputs = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!m_Controller || Replication.IsClient()) return;
		m_VehicleEvents = EventHandlerManagerComponent.Cast(owner.FindComponent(EventHandlerManagerComponent));
		if (m_VehicleEvents) m_VehicleEvents.RegisterScriptHandler("OnCompartmentLeft", this, OnCompartmentLeft, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_VehicleEvents) m_VehicleEvents.RemoveScriptHandler("OnCompartmentLeft", this, OnCompartmentLeft);
		super.OnDelete(owner);
	}

	protected void OnCompartmentLeft(IEntity vehicle, BaseCompartmentManagerComponent manager, IEntity occupant, int managerId, int slotId)
	{
		if (!m_aInputs.IsEmpty() && m_aInputs[0].Driver == occupant) m_aInputs.Clear();
		if (m_Driver == occupant) super.SetHeld(occupant, false);
	}

	override void SetHeld(IEntity driver, bool held, int driveDirection = 0, EVehicleDrivingAssistanceMode assistance = EVehicleDrivingAssistanceMode.FULL)
	{
		// An immediate input (including a release without a physics body) supersedes pending moves.
		m_aInputs.Clear();
		super.SetHeld(driver, held, driveDirection, assistance);
	}

	void QueueInput(IEntity driver, bool held, int direction, EVehicleDrivingAssistanceMode assistance, vector position)
	{
		if (!m_aInputs.IsEmpty() && m_aInputs[0].Driver != driver) m_aInputs.Clear();
		if (!HasBufferedMoves(GetOwner().GetPhysics()) || m_aInputs.Count() >= MAX_PENDING_INPUTS)
		{
			SetHeld(driver, held, direction, assistance);
			return;
		}
		LBR_SiroccoBoostInput input = new LBR_SiroccoBoostInput();
		input.Driver = driver;
		input.Held = held;
		input.Direction = direction;
		input.Assistance = assistance;
		input.Position = position;
		input.Deadline = GetOwner().GetWorld().GetWorldTime() + 100;
		m_aInputs.Insert(input);
		SetEventMask(GetOwner(), EntityEvent.FRAME | EntityEvent.SIMULATE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		// A suspended body can miss physics callbacks, including the input deadline.
		if (!m_aInputs.IsEmpty()) ApplyInputs(owner, 0);
		super.EOnFrame(owner, timeSlice);
		if (!m_bHeld && !m_aInputs.IsEmpty()) SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (!m_aInputs.IsEmpty()) ApplyInputs(owner, timeSlice);
		super.EOnSimulate(owner, timeSlice);
		if (!m_bHeld && !m_aInputs.IsEmpty()) SetEventMask(owner, EntityEvent.SIMULATE);
	}

	protected void ApplyInputs(IEntity owner, float timeSlice)
	{
		while (!m_aInputs.IsEmpty())
		{
			LBR_SiroccoBoostInput input = m_aInputs[0];
			if (WaitForMove(owner, input, timeSlice)) break;
			m_aInputs.RemoveOrdered(0);
			if (FindForDriver(input.Driver) == this)
				super.SetHeld(input.Driver, input.Held, input.Direction, input.Assistance);
		}
	}

	protected bool HasBufferedMoves(Physics body)
	{
		return m_RplComponent && !m_RplComponent.IsOwner() && body && body.IsDynamic() && body.IsActive();
	}

	// The reliable input can precede the driver's buffered moves. Use the nearest physics step.
	protected bool WaitForMove(IEntity owner, LBR_SiroccoBoostInput input, float timeSlice)
	{
		if (owner.GetWorld().GetWorldTime() >= input.Deadline) return false;
		if (timeSlice <= 0) return true;
		Physics body = owner.GetPhysics();
		if (!HasBufferedMoves(body)) return false;
		vector velocity = body.GetVelocity();
		float speedSq = velocity.LengthSq();
		if (speedSq < 1) return false;
		vector pose[4];
		body.GetWorldTransform(pose);
		return vector.Dot(input.Position - pose[3], velocity) > 0.5 * timeSlice * speedSq;
	}
}
