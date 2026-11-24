//! Server physics-step servo that seats model-space points over a smooth ramp, then holds them.
//! A moving target receives opposite impulses; a null target uses fixed world points.
class PM_GuidedPull
{
	//! Seconds over which the servo takes up a point's lag behind its ramp.
	static const float TRACK_TIME = 0.5;
	//! Maximum change in closing speed per second (m/s^2), avoiding a sudden initial pull.
	static const float MAX_ACCELERATION = 5;
	//! Seconds the pull holds after its ramp for the points to seat before the reset gives up.
	static const float SEAT_WAIT = 5;

	protected IEntity m_Body;
	//! Null for targets fixed in the world.
	protected IEntity m_TargetBody;
	//! Points in the body's model space.
	protected ref array<vector> m_aPoints = {};
	//! Targets in the target body's model space, or in the world.
	protected ref array<vector> m_aTargets = {};
	//! Gap from each point to its target when the pull started; empty until the first step.
	protected ref array<vector> m_aStartGaps = {};
	//! Measured inverse mass per point, including rotation; native inertia is unavailable.
	protected ref array<float> m_aInverseMass = {};
	protected float m_fDuration;
	protected float m_fElapsed;

	void PM_GuidedPull(notnull IEntity body, IEntity targetBody, float duration)
	{
		m_Body = body;
		m_TargetBody = targetBody;
		m_fDuration = Math.Max(0.1, duration);
	}

	//! Add all point/target pairs before the first Step.
	void AddPoint(vector inBody, vector target)
	{
		m_aPoints.Insert(inBody);
		m_aTargets.Insert(target);
	}

	bool IsRampDone()
	{
		return m_fElapsed >= m_fDuration;
	}

	//! Whether the ramp and the seat wait after it have both run out.
	bool HasTimedOut()
	{
		return m_fElapsed >= m_fDuration + SEAT_WAIT;
	}

	static float RampGapLeft(float progress)
	{
		progress = Math.Clamp(progress, 0, 1);
		return 1 - progress * progress * (3 - 2 * progress);
	}

	//! A model-space point in the world, from the physics body's direct transform, which is centred on
	//! the centre of mass rather than the model origin.
	static vector ModelPointInWorld(notnull IEntity body, vector modelPoint)
	{
		Physics physics = body.GetPhysics();
		if (!physics)
			return body.CoordToParent(modelPoint);

		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		vector fromCenter = modelPoint - physics.GetCenterOfMass();
		return transform[3] + transform[0] * fromCenter[0] + transform[1] * fromCenter[1] + transform[2] * fromCenter[2];
	}

	//! Moves every point one physics step along its ramp. Returns the largest gap left, in metres, or
	//! -1 once the body or the target body has gone.
	float Step(float timeSlice)
	{
		if (!m_Body || m_Body.IsDeleted())
			return -1;

		Physics physics = m_Body.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetMass() <= 0)
			return -1;

		Physics targetPhysics;
		if (m_TargetBody)
		{
			if (m_TargetBody.IsDeleted())
				return -1;

			targetPhysics = m_TargetBody.GetPhysics();
			if (targetPhysics && (!targetPhysics.IsDynamic() || targetPhysics.GetMass() <= 0))
				targetPhysics = null;
		}

		bool starting = m_aStartGaps.IsEmpty();
		m_fElapsed += timeSlice;
		float ramp = Math.Clamp(m_fElapsed / m_fDuration, 0, 1);
		// Smoothstep closes the gap with zero initial and final speed.
		float gapLeft = RampGapLeft(ramp);
		float closingRate = 6 * ramp * (1 - ramp) / m_fDuration;

		float pointInverseMass = 1 / physics.GetMass();
		if (targetPhysics)
			pointInverseMass += 1 / targetPhysics.GetMass();

		float largestGap;
		foreach (int index, vector inBody : m_aPoints)
		{
			vector point = ModelPointInWorld(m_Body, inBody);
			vector target = m_aTargets[index];
			if (m_TargetBody)
				target = ModelPointInWorld(m_TargetBody, target);

			vector gap = target - point;
			if (starting)
			{
				m_aStartGaps.Insert(gap);
				m_aInverseMass.Insert(pointInverseMass);
			}
			largestGap = Math.Max(largestGap, gap.Length());

			vector targetVelocity;
			if (targetPhysics)
				targetVelocity = targetPhysics.GetVelocityAt(target);
			vector gapRate = targetVelocity - physics.GetVelocityAt(point);
			vector startGap = m_aStartGaps[index];
			vector wantedGapRate = -startGap * closingRate + (startGap * gapLeft - gap) / TRACK_TIME;
			vector change = wantedGapRate - gapRate;
			float size = change.Length();
			float limit = MAX_ACCELERATION * timeSlice;
			if (size > limit)
			{
				change = change * (limit / size);
				size = limit;
			}
			if (size < 0.000001)
				continue;

			// Opposite impulses produce the requested change in closing speed.
			vector direction = change / size;
			float impulseSize = size / m_aInverseMass[index];
			vector impulse = -direction * impulseSize;
			physics.ApplyImpulseAt(point, impulse);
			if (targetPhysics)
			{
				targetPhysics.ApplyImpulseAt(target, -impulse);
				targetVelocity = targetPhysics.GetVelocityAt(target);
			}

			// ApplyImpulseAt updates velocity immediately; its response includes rotation.
			// Ignore float noise and bound the result by translational inverse mass.
			float response = vector.Dot(targetVelocity - physics.GetVelocityAt(point) - gapRate, direction);
			if (response > 0.0001)
				m_aInverseMass[index] = Math.Max(pointInverseMass, response / impulseSize);
		}
		return largestGap;
	}
}
