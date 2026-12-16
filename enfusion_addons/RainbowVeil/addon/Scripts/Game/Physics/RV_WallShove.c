// One impulse out of the lift band into the downward-gravity band.
class RV_WallShove
{
	// Base-game characters take fall damage from a landing at 8.85 m/s.
	static const float HARMLESS_LANDING_SPEED = 8.5;

	static vector RandomizeDirection(vector impulse, float horizontalRandomness, float verticalRandomness, RandomGenerator random = null)
	{
		float magnitude = impulse.Length();
		if (magnitude == 0 || (horizontalRandomness == 0 && verticalRandomness == 0)) return impulse;
		float heading = Math.Atan2(impulse[0], impulse[2]);
		if (horizontalRandomness > 0)
			heading += RV_WallLift.Draw(random, -Math.PI, Math.PI) * horizontalRandomness;
		float horizontal = Vector(impulse[0], 0, impulse[2]).Length();
		float elevation = Math.Atan2(impulse[1], horizontal);
		if (verticalRandomness > 0)
		{
			// Widen toward both poles without changing the horizontal heading.
			float low = Math.Lerp(elevation, -Math.PI * 0.5, verticalRandomness);
			float high = Math.Lerp(elevation, Math.PI * 0.5, verticalRandomness);
			elevation = RV_WallLift.Draw(random, low, high);
		}
		horizontal = Math.Cos(elevation) * magnitude;
		return Vector(Math.Sin(heading) * horizontal, Math.Sin(elevation) * magnitude,
			Math.Cos(heading) * horizontal);
	}

	// The body leaves at the fastest speed over the ground that lands unhurt, and
	// faster only when a moving wall would lift it again within groundSeconds of
	// landing. Its speed is planned from liftHeight, the same for every body. It
	// reaches its own lift height by liftoff, where returning gravity brings it
	// down. Clearance is measured from the lowest bound. Native contacts and
	// drag can change flight.
	static bool Calculate(RV_WallGravity field, float gap, float clearance, float wallSpeed,
		float liftHeight, float groundSeconds, out float forwardSpeed, out float verticalSpeed)
	{
		forwardSpeed = 0;
		verticalSpeed = 0;
		if (gap >= field.LiftoffDistance || wallSpeed < 0)
			return false;
		float band = field.LiftoffDistance - gap;
		// Fall damage counts the whole landing speed, so the drop from the lift
		// height comes off it. A drop that hurts by itself leaves half.
		float harmless = HARMLESS_LANDING_SPEED * HARMLESS_LANDING_SPEED;
		float relativeSpeed = Math.Sqrt(Math.Max(harmless - 2 * field.Gravity * liftHeight, harmless * 0.25)) - wallSpeed;
		// Past liftoff the body falls from the lift height while gravity returns
		// linearly to normal at the field's edge. It lands this far ahead of the
		// liftoff line.
		float lead = wallSpeed * groundSeconds;
		float fade = field.StartDistance - field.LiftoffDistance;
		float fall = lead * lead * lead / (6 * fade);
		if (lead > fade) fall = fade * fade / 6 + (lead - fade) * lead * 0.5;
		relativeSpeed = Math.Max(relativeSpeed, Math.Sqrt(field.Gravity * fall / liftHeight));
		verticalSpeed = (field.TargetClearance - clearance) * relativeSpeed / band;
		// A pull toward the wall slows the rebound until liftoff. Add the speed
		// its ramp takes, so the body still leaves liftoff at the planned speed.
		float pull = Math.Max(0, -field.MaxDriftAcceleration);
		relativeSpeed = Math.Sqrt(relativeSpeed * relativeSpeed + pull * band * band / field.LiftoffDistance);
		forwardSpeed = wallSpeed + relativeSpeed;
		return true;
	}
}
