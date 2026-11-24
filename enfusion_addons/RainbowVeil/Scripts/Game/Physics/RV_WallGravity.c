// Shared field model. Positive acceleration is upward. Native gravity remains
// enabled; the caller applies mass * (Gravity + Acceleration) each physics step.
class RV_WallGravity
{
	float StartDistance;
	float LiftoffDistance;
	float ContactDistance;
	float TargetClearance;
	float Gravity;
	float ApproachGravityScale = 0.01;
	float EntryFadeDistance = 2;
	float MaxDriftAcceleration = 0.1;

	float DriftAcceleration(float gap)
	{
		return MaxDriftAcceleration * Math.Clamp(1 - gap / LiftoffDistance, 0, 1);
	}

	float ApproachAcceleration(float gap)
	{
		float blend = Math.Clamp((StartDistance - gap) / EntryFadeDistance, 0, 1);
		return -Gravity * Math.Lerp(1, ApproachGravityScale, blend);
	}

	static float ClosingSpeed(float wallSpeed, vector velocity, vector inward)
	{
		return Math.Max(0, wallSpeed - vector.Dot(velocity, inward));
	}

	// Positive closing speed approaches the wall; negative speed retreats.
	// Previous acceleration is the only history: no shove or crossing events.
	float Acceleration(float gap, float clearance, float verticalSpeed,
		float closingSpeed, float previousAcceleration, float timeSlice)
	{
		if (gap >= LiftoffDistance) return ApproachAcceleration(gap);
		// A body held below its target, as by a mooring line, must not store
		// a launch: lift stops holding at the target and never exceeds gravity.
		float previous = Math.Max(0, previousAcceleration);
		if (clearance >= TargetClearance) previous = 0;
		if (closingSpeed == 0) return previous;
		float distance, target;
		float relativeSpeed = Math.AbsFloat(closingSpeed);
		if (closingSpeed > 0)
		{
			// Contact anticipates one physics step ahead of the visible wall.
			distance = gap - ContactDistance - relativeSpeed * timeSlice;
			target = TargetClearance;
		}
		else distance = LiftoffDistance - gap;
		// Use 1/T so near-zero speed cannot overflow T or T*T. Arrival cannot
		// resolve more finely than the next physics step.
		float inverseTime = 1 / timeSlice;
		if (distance > 0) inverseTime = Math.Min(inverseTime, relativeSpeed / distance);
		float required = Math.Clamp(2 * ((target - clearance) * inverseTime - verticalSpeed) * inverseTime, 0, Gravity);
		if (closingSpeed > 0) return Math.Max(previous, required);
		return required;
	}
}
