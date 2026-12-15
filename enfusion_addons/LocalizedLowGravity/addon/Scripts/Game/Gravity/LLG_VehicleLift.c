// Native car corrections can replay gravity without the zone's lift impulses.
// A fresh server sample lets the driver recover the missing lift without moving
// the entity or changing native prediction.
modded class Vehicle
{
	protected static const float LLG_MAX_VERTICAL_ACCELERATION = 11;
	protected LLG_LowGravityZoneBody m_LLGField;
	protected int m_iLLGStep;
	protected float m_fLLGLastSpeed;
	protected vector m_vLLGCentre;
	protected vector m_vLLGVelocity;
	protected float m_fLLGAcceleration;
	protected float m_fLLGReceived;
	protected bool m_bLLGRecovering;

	void LLG_TrackLift(LLG_LowGravityZoneBody field, Physics physics, vector centre, int tick, float dt)
	{
		RplComponent rpl = RplComponent.Cast(FindComponent(RplComponent));
		if (!rpl || rpl.IsMaster() || rpl.IsRemoteProxy())
			return;
		bool continuous = m_LLGField == field && tick == m_iLLGStep + 1;
		m_LLGField = field;
		m_iLLGStep = tick;
		vector velocity = physics.GetVelocity();
		if (!rpl.IsProxy())
		{
			// Skip impact spikes. Lift alone cannot accelerate faster than gravity.
			if (continuous && tick % 3 == 0 && Math.AbsFloat(velocity[1] - m_fLLGLastSpeed) <= LLG_MAX_VERTICAL_ACCELERATION * dt)
				Rpc(LLG_LiftSample, centre, velocity, (velocity[1] - m_fLLGLastSpeed) / dt);
			m_fLLGLastSpeed = velocity[1];
			return;
		}

		bool lostSpeed = m_fLLGLastSpeed - velocity[1] > LLG_MAX_VERTICAL_ACCELERATION * dt;
		m_fLLGLastSpeed = velocity[1];
		bool recovering = m_bLLGRecovering;
		m_bLLGRecovering = false;
		if (!continuous)
			m_fLLGReceived = 0;
		if (m_fLLGReceived == 0 || GetWorld().GetWorldTime() - m_fLLGReceived > 200)
			return;

		// Compare at the same point along the flight. The owner normally leads
		// the server but can trail it after a position reset.
		vector horizontal = m_vLLGVelocity;
		horizontal[1] = 0;
		if (horizontal.LengthSq() < 9 || vector.DistanceSqXZ(velocity, horizontal) > 4)
			return;
		float lead = vector.Dot(centre - m_vLLGCentre, horizontal) / horizontal.LengthSq();
		if (Math.AbsFloat(lead) > 0.4 || vector.DistanceSqXZ(centre, m_vLLGCentre + horizontal * lead) > 0.25)
			return;

		float speed = m_vLLGVelocity[1] + m_fLLGAcceleration * lead;
		float height = m_vLLGCentre[1] + (m_vLLGVelocity[1] + speed) * 0.5 * lead;
		float gap = height - centre[1];
		float change = speed - velocity[1];
		if (Math.AbsFloat(gap) > 3 || Math.AbsFloat(change) > 5)
			return;
		// Extrapolation alone can overshoot as the car settles at hover height.
		if (!recovering && (!lostSpeed || gap < 0.02 || change < 0.2))
			return;
		// Close the height deficit over several physics steps. Once level,
		// finish at server speed so a small climb cannot start another correction.
		m_bLLGRecovering = Math.AbsFloat(gap) > 0.003;
		if (m_bLLGRecovering)
			change += 7 * gap;
		float adjust = Math.Clamp(change, -6, 6);
		physics.ApplyImpulse(vector.Up * (adjust * physics.GetMass()));
		m_fLLGLastSpeed += adjust;
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void LLG_LiftSample(vector centre, vector velocity, float acceleration)
	{
		// A car placed in midair can already have lost lift before our first sample.
		if (m_fLLGReceived == 0)
			m_fLLGLastSpeed = velocity[1];
		m_fLLGReceived = GetWorld().GetWorldTime();
		m_vLLGCentre = centre;
		m_vLLGVelocity = velocity;
		m_fLLGAcceleration = acceleration;
	}
}
