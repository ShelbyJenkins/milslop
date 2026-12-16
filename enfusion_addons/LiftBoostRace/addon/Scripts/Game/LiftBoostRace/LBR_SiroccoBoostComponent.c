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
	protected ref array<ref LBR_SiroccoBoostInput> m_aInputs = {};

	void QueueInput(IEntity driver, bool held, int direction, EVehicleDrivingAssistanceMode assistance, vector position)
	{
		LBR_SiroccoBoostInput input = new LBR_SiroccoBoostInput();
		input.Driver = driver;
		input.Held = held;
		input.Direction = direction;
		input.Assistance = assistance;
		input.Position = position;
		input.Deadline = GetOwner().GetWorld().GetWorldTime() + 100;
		m_aInputs.Insert(input);
		SetEventMask(GetOwner(), EntityEvent.SIMULATE);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		while (!m_aInputs.IsEmpty())
		{
			LBR_SiroccoBoostInput input = m_aInputs[0];
			if (WaitForMove(owner, input, timeSlice)) break;
			m_aInputs.RemoveOrdered(0);
			if (FindForDriver(input.Driver) == this)
				SetHeld(input.Driver, input.Held, input.Direction, input.Assistance);
		}
		super.EOnSimulate(owner, timeSlice);
		// The base component stops simulating once an unboosted shift settles.
		if (!m_bHeld && !m_aInputs.IsEmpty()) SetEventMask(owner, EntityEvent.SIMULATE);
	}

	// The reliable input can precede the driver's buffered moves. Start or stop on
	// the nearest physics step, with a deadline in case the car never gets there.
	protected bool WaitForMove(IEntity owner, LBR_SiroccoBoostInput input, float timeSlice)
	{
		Physics body = owner.GetPhysics();
		if (!body || !m_RplComponent || m_RplComponent.IsOwner() || owner.GetWorld().GetWorldTime() >= input.Deadline) return false;
		vector velocity = body.GetVelocity();
		float speedSq = velocity.LengthSq();
		if (speedSq < 1) return false;
		vector pose[4];
		body.GetWorldTransform(pose);
		return vector.Dot(input.Position - pose[3], velocity) > 0.5 * timeSlice * speedSq;
	}
}
