// One impulse through the inner field into the downward-gravity band.
class RV_WallShove
{
	static vector RandomizeDirection(vector impulse, float horizontalRandomness, float verticalRandomness)
	{
		float magnitude = impulse.Length();
		if (magnitude == 0 || (horizontalRandomness == 0 && verticalRandomness == 0)) return impulse;
		float heading = Math.Atan2(impulse[0], impulse[2]);
		if (horizontalRandomness > 0)
			heading += Math.RandomFloatInclusive(-Math.PI, Math.PI) * horizontalRandomness;
		float horizontal = Vector(impulse[0], 0, impulse[2]).Length();
		float elevation = Math.Atan2(impulse[1], horizontal);
		if (verticalRandomness > 0)
		{
			// Widen toward both poles without changing the horizontal heading.
			float low = Math.Lerp(elevation, -Math.PI * 0.5, verticalRandomness);
			float high = Math.Lerp(elevation, Math.PI * 0.5, verticalRandomness);
			elevation = Math.RandomFloatInclusive(low, high);
		}
		horizontal = Math.Cos(elevation) * magnitude;
		return Vector(Math.Sin(heading) * horizontal, Math.Sin(elevation) * magnitude,
			Math.Cos(heading) * horizontal);
	}

	// Estimate zero net gravity inside liftoff and fixed weak gravity beyond it.
	// The target is halfway from liftoff to the field edge, where gravity is
	// downward again, at the current terrain/water reference surface. Clearance
	// is measured from the lowest bound. Native contacts and drag can change flight.
	static bool Calculate(RV_WallGravity field, float gap,
		float clearance, float wallSpeed, float closingSpeed, float maxFlightTime,
		out float forwardSpeed, out float verticalSpeed, out float flightTime)
	{
		forwardSpeed = 0;
		verticalSpeed = 0;
		flightTime = 0;
		if (gap >= field.LiftoffDistance || wallSpeed < 0 || maxFlightTime <= 0)
			return false;
		float landingGap = (field.LiftoffDistance + field.StartDistance) * 0.5;
		float distance = landingGap - gap;
		float innerFraction = (field.LiftoffDistance - gap) / distance;
		float outerFraction = 1 - innerFraction;
		float landingAcceleration = -field.Gravity * field.ApproachGravityScale;
		// J = integral((1-u)*a(u)), u = t/T.
		float j = landingAcceleration * outerFraction * outerFraction * 0.5;
		// Rebound at 90% of the incoming speed relative to the moving wall.
		// More distance takes more time; the flight limit accelerates a slower rebound.
		flightTime = distance / Math.Max(0.9 * closingSpeed, distance / maxFlightTime);
		// A pull toward the wall slows the rebound until liftoff. Add the speed
		// its ramp takes, so the body still leaves liftoff at the planned speed.
		float relativeSpeed = distance / flightTime;
		float pull = Math.Max(0, -field.MaxDriftAcceleration);
		float band = field.LiftoffDistance - gap;
		relativeSpeed = Math.Sqrt(relativeSpeed * relativeSpeed + pull * band * band / field.LiftoffDistance);
		forwardSpeed = wallSpeed + relativeSpeed;
		verticalSpeed = -clearance / flightTime - j * flightTime;
		return true;
	}
}
