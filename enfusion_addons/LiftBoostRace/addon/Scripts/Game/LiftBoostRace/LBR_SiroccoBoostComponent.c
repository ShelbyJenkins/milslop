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
	float Supply;
	bool Charge;
}

class LBR_SiroccoBoostComponent : LBR_BoostComponent
{
	protected static const int MAX_PENDING_INPUTS = 16;
	protected EventHandlerManagerComponent m_VehicleEvents;
	protected ref array<ref LBR_SiroccoBoostInput> m_aInputs = {};
	protected float m_fStepSupply;
	protected vector m_vStepPosition;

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

	// The driver's charge comes with each press, so both machines start the same boost curve.
	void QueueInput(IEntity driver, bool held, int direction, EVehicleDrivingAssistanceMode assistance, float supplyFraction, vector position)
	{
		if (!m_aInputs.IsEmpty() && m_aInputs[0].Driver != driver) m_aInputs.Clear();
		LBR_SiroccoBoostInput input = new LBR_SiroccoBoostInput();
		input.Held = held;
		input.Direction = direction;
		input.Assistance = assistance;
		input.Supply = Math.Clamp(supplyFraction, 0, 1) * m_fCapacity;
		if (HasBufferedMoves(GetOwner().GetPhysics()) && m_aInputs.Count() < MAX_PENDING_INPUTS)
			QueueAt(driver, input, position);
		else
		{
			if (held) m_fSupply = input.Supply;
			SetHeld(driver, held, direction, assistance);
		}
	}

	// The driver's run-out and recharge, timed like its presses.
	void QueueCharge(IEntity driver, float supply, vector position)
	{
		if (!m_aInputs.IsEmpty() && m_aInputs[0].Driver != driver) m_aInputs.Clear();
		LBR_SiroccoBoostInput input = new LBR_SiroccoBoostInput();
		input.Supply = Math.Clamp(supply, 0, m_fCapacity);
		input.Charge = true;
		if (HasBufferedMoves(GetOwner().GetPhysics()) && m_aInputs.Count() < MAX_PENDING_INPUTS)
			QueueAt(driver, input, position);
		else if (driver == m_Driver)
			ApplyCharge(input);
	}

	protected void QueueAt(IEntity driver, LBR_SiroccoBoostInput input, vector position)
	{
		input.Driver = driver;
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
		m_fStepSupply = m_fSupply;
		m_vStepPosition = GetBodyPosition();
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
			if (input.Charge)
			{
				if (input.Driver == m_Driver) ApplyCharge(input);
			}
			else if (FindForDriver(input.Driver) == this)
			{
				if (input.Held) m_fSupply = input.Supply;
				super.SetHeld(input.Driver, input.Held, input.Direction, input.Assistance);
			}
		}
	}

	protected void ApplyCharge(LBR_SiroccoBoostInput input)
	{
		m_fSupply = input.Supply;
		m_bWaitingForRecharge = false;
	}

	override protected bool SendsChargeTiming()
	{
		return true;
	}

	override protected void SetWaitingForRecharge(bool waiting)
	{
		if (waiting == m_bWaitingForRecharge || !m_bHeld) return;
		// While the driver's client simulates the car, only its recharge restarts boost here.
		if (!waiting && m_RplComponent && !m_RplComponent.IsOwner()) return;
		super.SetWaitingForRecharge(waiting);
		if (!m_LocalPlayer || !m_bWasOwner) return;
		// The step that runs out starts from its remaining charge, so the server spends it on the same step.
		if (waiting)
			m_LocalPlayer.LBR_SendSiroccoCharge(this, m_fStepSupply, m_vStepPosition);
		else
			m_LocalPlayer.LBR_SendSiroccoCharge(this, m_fSupply, GetBodyPosition());
	}

	protected vector GetBodyPosition()
	{
		vector pose[4];
		Physics body = GetOwner().GetPhysics();
		if (body) body.GetWorldTransform(pose);
		return pose[3];
	}

	protected bool HasBufferedMoves(Physics body)
	{
		return m_RplComponent && !m_RplComponent.IsOwner() && body && body.IsDynamic() && body.IsActive();
	}

	protected bool WaitForMove(IEntity owner, LBR_SiroccoBoostInput input, float timeSlice)
	{
		if (owner.GetWorld().GetWorldTime() >= input.Deadline) return false;
		if (timeSlice <= 0) return true;
		Physics body = owner.GetPhysics();
		if (!HasBufferedMoves(body)) return false;
		return SCR_PlayerController.LBR_IsAheadOfMove(body, input.Position, timeSlice);
	}
}
