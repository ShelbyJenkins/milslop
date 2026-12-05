// Shared field model. Positive acceleration is upward. Native gravity remains
// enabled; the caller applies mass * (Gravity + Acceleration) each physics step.
class RV_WallGravity
{
	float StartDistance;
	float LiftoffDistance;
	float ContactDistance;
	float TargetClearance;
	float Gravity;
	float MaxDriftAcceleration = 0.1;

	float DriftAcceleration(float gap)
	{
		return MaxDriftAcceleration * Math.Clamp(1 - gap / LiftoffDistance, 0, 1);
	}

	// Positive closing speed approaches the wall. Each step plans from the body's
	// current state alone, so nothing stores a launch.
	float Acceleration(float gap, float clearance, float verticalSpeed, float closingSpeed, float timeSlice)
	{
		float excess = clearance - TargetClearance;
		// Only a body below its lift height is lightened: gravity fades linearly
		// from normal at the field's edge to none at liftoff.
		if (gap >= LiftoffDistance)
		{
			if (excess >= 0) return -Gravity;
			return -Gravity * Math.Clamp((gap - LiftoffDistance) / (StartDistance - LiftoffDistance), 0, 1);
		}
		// Inside liftoff normal gravity returns a body to its lift height,
		// arriving no sooner than the next physics step.
		if (excess >= 0)
		{
			float settle = Math.Min(Math.Sqrt(2 * Gravity * excess), excess / timeSlice);
			return Math.Clamp((-settle - verticalSpeed) / timeSlice, -Gravity, Gravity);
		}
		// Below it a body does not sink, and rises to meet a closing wall at the lift height.
		float required = -verticalSpeed / timeSlice;
		if (closingSpeed > 0)
		{
			// Use 1/T so near-zero speed cannot overflow T or T*T. Arrival cannot
			// resolve more finely than the next physics step.
			float inverseTime = 1 / timeSlice;
			float distance = gap - ContactDistance;
			if (distance > 0) inverseTime = Math.Min(inverseTime, closingSpeed / distance);
			required = Math.Max(required, 2 * (-excess * inverseTime - verticalSpeed) * inverseTime);
		}
		return Math.Clamp(required, 0, Gravity);
	}
}
