[ComponentEditorProps(category: "GameScripted/MotorPool/Flight", description: "Altitude policy for an aircraft route flown from this air pad. Spawning still uses the authored pad pose.")]
class MP_AircraftLegComponentClass : ScriptComponentClass {}

class MP_AircraftLegComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Follow terrain along the whole route flown from this pad. Off flies the route line's authored heights.", category: "MotorPool/Flight Altitude")]
	bool m_bFollowTerrain;
	[Attribute("90", UIWidgets.EditBox, "Seconds of terrain ahead to sample at the plane's current speed, along its travel direction, commanded heading and upcoming route bends.", "5 180 5", category: "MotorPool/Flight Altitude")]
	float m_fLookAheadSeconds;
	[Attribute("3", UIWidgets.EditBox, "Climb rate in metres per second used to plan ahead. Choose below the aircraft's sustained climb rate; lower values request an earlier climb.", "0.5 10 0.5", category: "MotorPool/Flight Altitude")]
	float m_fPlanningClimbRate;

	static float SurfaceHeight(BaseWorld world, vector position)
	{
		return Math.Max(world.GetSurfaceY(position[0], position[2]), world.GetOceanBaseHeight());
	}

	float TargetAltitude(IEntity plane, float heading, float maximumHeight, float minimumSpeed = 25, MP_AircraftLine line = null, float progress = 0)
	{
		BaseWorld world = plane.GetWorld();
		vector position = plane.GetOrigin();
		vector travel = plane.GetPhysics().GetVelocity();
		travel[1] = 0;
		float speed = Math.Max(travel.Length(), minimumSpeed);
		travel.Normalize();
		vector commanded = Vector(Math.Sin(heading * Math.DEG2RAD), 0, Math.Cos(heading * Math.DEG2RAD));
		float surface = SurfaceHeight(world, position);
		float ceiling = surface + maximumHeight;
		// Leave room below the limit for anticipatory climbs and flight response.
		float clearance = maximumHeight * 0.8;
		float altitude = surface + clearance;
		int samples = Math.Max(1, Math.Ceil(speed * m_fLookAheadSeconds / 100));
		for (int sample = 1; sample <= samples; sample++)
		{
			float seconds = m_fLookAheadSeconds * sample / samples;
			float reach = speed * seconds;
			float future = Math.Max(SurfaceHeight(world, position + travel * reach),
				SurfaceHeight(world, position + commanded * reach));
			// A hill raises today's target as it approaches the available climb time.
			altitude = Math.Max(altitude, future + clearance - m_fPlanningClimbRate * seconds);
		}
		// A hill beyond a turn may be absent from both straight-ahead probes.
		// Budget the climb along the remaining line, including its bends.
		if (line)
		{
			float reach = Math.Min(speed * m_fLookAheadSeconds, line.GetLength() - progress);
			int steps = Math.Ceil(reach / 100);
			for (int step = 1; step <= steps; step++)
			{
				float along = reach * step / steps;
				float future = SurfaceHeight(world, line.PointAt(progress + along));
				altitude = Math.Max(altitude, future + clearance - m_fPlanningClimbRate * along / speed);
			}
		}
		return Math.Min(altitude, ceiling);
	}
}
