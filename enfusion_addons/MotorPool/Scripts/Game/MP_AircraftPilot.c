// World points in flight order. Distances are horizontal; heights are the
// authored altitudes used when terrain following is off.
class MP_AircraftLine
{
	protected ref array<vector> m_aPoints = {};
	protected ref array<float> m_aDistances = {};

	void Build(notnull array<vector> points)
	{
		m_aPoints.Clear();
		m_aDistances.Clear();
		foreach (vector point : points)
		{
			float distance;
			int count = m_aPoints.Count();
			if (count > 0)
			{
				float step = vector.DistanceXZ(m_aPoints[count - 1], point);
				if (step < 0.001) continue;
				distance = m_aDistances[count - 1] + step;
			}
			m_aPoints.Insert(point);
			m_aDistances.Insert(distance);
		}
	}

	// True when at least a metre of line lies beyond this distance.
	bool Covers(float distance) { return m_aPoints.Count() > 1 && GetLength() - distance >= 1; }

	float GetLength() { return m_aDistances[m_aDistances.Count() - 1]; }

	vector PointAt(float distance)
	{
		distance = Math.Clamp(distance, 0, GetLength());
		int i = SegmentAt(distance);
		return vector.Lerp(m_aPoints[i], m_aPoints[i + 1], (distance - m_aDistances[i]) / (m_aDistances[i + 1] - m_aDistances[i]));
	}

	// Searching only between minimum and maximum keeps progress from moving back
	// or jumping to a later leg beyond maximum.
	float Project(vector position, float minimum, float maximum, out float offset)
	{
		float best = minimum;
		float bestSq = float.MAX;
		for (int i = SegmentAt(minimum); i + 1 < m_aPoints.Count() && m_aDistances[i] <= maximum; i++)
		{
			vector segment = m_aPoints[i + 1] - m_aPoints[i];
			segment[1] = 0;
			vector relative = position - m_aPoints[i];
			relative[1] = 0;
			float length = m_aDistances[i + 1] - m_aDistances[i];
			float first = Math.Max(0, (minimum - m_aDistances[i]) / length);
			float last = Math.Min(1, (maximum - m_aDistances[i]) / length);
			float fraction = Math.Clamp(vector.Dot(relative, segment) / segment.LengthSq(), first, last);
			float separation = vector.DistanceSqXZ(vector.Lerp(m_aPoints[i], m_aPoints[i + 1], fraction), position);
			if (separation >= bestSq) continue;
			bestSq = separation;
			best = Math.Lerp(m_aDistances[i], m_aDistances[i + 1], fraction);
		}
		offset = Math.Sqrt(bestSq);
		return best;
	}

	protected int SegmentAt(float distance)
	{
		int first = 1;
		int last = m_aDistances.Count() - 1;
		while (first < last)
		{
			int middle = (first + last) / 2;
			if (m_aDistances[middle] < distance) first = middle + 1;
			else last = middle;
		}
		return first - 1;
	}
}

class MP_AircraftPilot : MP_AircraftControlSource
{
	// Farthest progress one search may claim, so a later leg passing nearby cannot
	// capture it. Aircraft aim ahead and cut bends, which moves their nearest
	// point far along the line.
	protected static const float PROGRESS_WINDOW = 1000;
	// Farthest progress between those searches. An aircraft covers about a metre
	// in a physics step.
	protected static const float STEP_WINDOW = 10;

	protected ref MP_AircraftLine m_Line;
	protected MP_AircraftLegComponent m_Altitude;
	protected float m_fProgress;
	protected float m_fOffset;
	protected float m_fNextSearch;
	protected float m_fTargetSpeed;
	protected float m_fBaseThrottle;
	protected float m_fMaximumBank;
	protected float m_fVariation;
	protected float m_fAside;
	protected float m_fAsideUntil;
	protected float m_fMaximumHeightAboveTerrain;
	protected bool m_bFlying;
	protected float m_fPitchTrim;
	protected float m_fVerticalTrim;
	protected float m_fSpeedTrim;
	float m_fTargetAltitude;
	protected float m_fTerrainAltitude;
	protected float m_fNextTerrainSample;
	protected ref MP_AircraftLandingPilot m_Landing;

	void SetMaximumHeightAboveTerrain(float height)
	{
		m_fMaximumHeightAboveTerrain = Math.Max(height, 0);
	}

	float LimitAltitude(float altitude)
	{
		if (m_fMaximumHeightAboveTerrain > 0)
			return Math.Min(altitude, MP_AircraftLegComponent.SurfaceHeight(m_Plane.GetWorld(), m_Plane.GetOrigin()) + m_fMaximumHeightAboveTerrain);
		return altitude;
	}

	// The altitude policy applies to the whole line; null flies its authored heights.
	// Variation is the largest percentage of its aim distance the aircraft aims aside.
	void FollowLine(notnull MP_AircraftLine line, float from, MP_AircraftLegComponent altitude, float speed, float throttle, float maximumBank = 35, float variation = 0)
	{
		m_Line = line;
		m_Altitude = altitude;
		m_fProgress = from;
		m_fOffset = 0;
		m_fNextSearch = 0;
		m_fTargetSpeed = speed;
		m_fBaseThrottle = throttle;
		m_fMaximumBank = maximumBank;
		m_fVariation = variation;
		m_fAsideUntil = 0;
		m_fNextTerrainSample = 0;
		m_Landing = null;
		m_bGroundControls = false;
		m_bBrake = false;
	}

	float GetProgress() { return m_fProgress; }
	float GetOffset() { return m_fOffset; }
	float GetLineLength() { return m_Line.GetLength(); }

	void Land(MP_AircraftLandingTarget target, vector offset, float approachSpeed, float glideSlope)
	{
		if (!m_Adapter || !target || !target.m_Marker) return;
		m_Landing = new MP_AircraftLandingPilot();
		m_Landing.Begin(this, target, offset, approachSpeed, glideSlope);
	}

	bool HasParked() { return m_Landing && m_Landing.m_bParked; }

	override bool Controls(float timeSlice)
	{
		if (!m_Plane || !m_Adapter || !m_Plane.GetPhysics()) return false;
		MP_AircraftFlightProfile profile = m_Adapter.GetFlightProfile();
		vector pose[4];
		m_Plane.GetWorldTransform(pose);
		vector velocity = m_Plane.GetPhysics().GetVelocity();
		// MotorPool holds the aircraft still until its crew and engine are ready.
		if (!m_bFlying && velocity.Length() < profile.m_fMinimumFlyingSpeed)
			return false;
		if (!m_bFlying)
			m_fVerticalTrim = Math.Asin(Math.Clamp(pose[2][1], -1, 1)) * Math.RAD2DEG
				- Math.Asin(Math.Clamp(velocity[1] / Math.Max(velocity.Length(), 1), -1, 1)) * Math.RAD2DEG;
		m_bFlying = true;
		if (m_Landing)
			return m_Landing.Controls(this, timeSlice);
		if (!m_Line) return false;
		float speed = Math.Max(velocity.Length(), profile.m_fMinimumFlyingSpeed);
		// This runs on every physics step. Walking the whole window costs a test
		// per line point in it, so most steps search only the stretch just ahead.
		float now = m_Plane.GetWorld().GetWorldTime() / 1000.0;
		float window = STEP_WINDOW;
		if (now >= m_fNextSearch)
		{
			// The spread keeps aircraft that start together off the same step.
			m_fNextSearch = now + Math.RandomFloat(0.2, 0.3);
			window = PROGRESS_WINDOW;
		}
		m_fProgress = m_Line.Project(pose[3], m_fProgress, m_fProgress + window, m_fOffset);
		// Aim ahead along the line by the turn radius available at this speed,
		// so banking starts before a bend instead of overshooting it.
		float lead = 1.5 * speed * speed / (9.81 * Math.Tan(Math.Max(m_fMaximumBank, 5) * Math.DEG2RAD));
		vector aim = m_Line.PointAt(m_fProgress + lead);
		vector direction = aim - pose[3];
		// Each aim distance flown, the aim moves to a random side by a new share of
		// that distance, so every aircraft wanders its own path along the line.
		if (m_fProgress >= m_fAsideUntil)
		{
			m_fAsideUntil = m_fProgress + lead;
			m_fAside = Math.RandomFloat(Math.Min(1, m_fVariation), m_fVariation) / 100;
			if (Math.RandomInt(0, 2) == 0) m_fAside = -m_fAside;
		}
		// The shift shrinks as the line runs out.
		direction += Vector(direction[2], 0, -direction[0]) * (m_fAside * Math.Min(1, (m_Line.GetLength() - m_fProgress) / lead));
		float targetHeading = Math.Atan2(pose[2][0], pose[2][2]) * Math.RAD2DEG;
		if (vector.DistanceXZ(aim, pose[3]) >= 1)
			targetHeading = Math.Atan2(direction[0], direction[2]) * Math.RAD2DEG;
		float altitude = m_Line.PointAt(m_fProgress)[1];
		float climb = speed * (aim[1] - altitude) / lead;
		bool followTerrain = m_Altitude && m_Altitude.m_bFollowTerrain && m_fMaximumHeightAboveTerrain > 0;
		if (followTerrain)
		{
			if (now >= m_fNextTerrainSample)
			{
				m_fNextTerrainSample = now + 0.25;
				m_fTerrainAltitude = m_Altitude.TargetAltitude(m_Plane, targetHeading, m_fMaximumHeightAboveTerrain, profile.m_fMinimumFlyingSpeed, m_Line, m_fProgress);
			}
			altitude = m_fTerrainAltitude;
			climb = 0;
		}
		float ceiling = LimitAltitude(float.MAX);
		if (m_fMaximumHeightAboveTerrain > 0)
			altitude = Math.Min(altitude, ceiling);
		m_fTargetAltitude = altitude;
		float wantedVertical = climb + (altitude - pose[3][1]) * 0.25;
		if (m_fMaximumHeightAboveTerrain > 0)
			wantedVertical = Math.Min(wantedVertical, (ceiling - pose[3][1]) * 0.25);
		wantedVertical = Math.Clamp(wantedVertical, -5, speed * Math.Sin(profile.m_fMaximumPitch * 0.5 * Math.DEG2RAD));
		float verticalError = wantedVertical - velocity[1];
		// Hold lift through banks instead of treating level pitch as level flight.
		m_fVerticalTrim = Math.Clamp(m_fVerticalTrim + verticalError * 0.15 * timeSlice, -5, 12);
		float targetPitch = Math.Asin(wantedVertical / speed) * Math.RAD2DEG + m_fVerticalTrim + verticalError * 0.8;
		// Trade climb for airspeed before reaching the aircraft's low-speed floor.
		float climbPitch = Math.Clamp(speed - profile.m_fMinimumFlyingSpeed * 1.4, 0, profile.m_fMaximumPitch);
		targetPitch = Math.Clamp(targetPitch, profile.m_fMinimumPitch, climbPitch);
		float minimumThrottle = 0.2;
		if (followTerrain && wantedVertical > m_Altitude.m_fPlanningClimbRate)
			minimumThrottle = 1;
		Steer(timeSlice, m_fMaximumBank, targetHeading, targetPitch, m_fTargetSpeed, m_fBaseThrottle, minimumThrottle, profile.m_vControlLimits[0], profile.m_vControlLimits[2]);
		return true;
	}

	void Steer(float timeSlice, float maximumBank, float targetHeading, float targetPitch, float targetSpeed, float baseThrottle, float minimumThrottle = 0.2, float maximumElevator = 0.65, float maximumPitchTrim = 0.4)
	{
		MP_AircraftFlightProfile profile = m_Adapter.GetFlightProfile();
		vector pose[4];
		m_Plane.GetWorldTransform(pose);
		vector velocity = m_Plane.GetPhysics().GetVelocity();
		vector angular = m_Plane.VectorToLocal(m_Plane.GetPhysics().GetAngularVelocity()) * Math.RAD2DEG;
		float heading = Math.Atan2(pose[2][0], pose[2][2]) * Math.RAD2DEG;
		float headingError = Math.Mod(targetHeading - heading + 540, 360) - 180;
		float targetBank = -Math.Clamp(headingError * profile.m_vRollResponse[2], -maximumBank, maximumBank);
		float bank = Math.Atan2(pose[0][1], pose[1][1]) * Math.RAD2DEG;
		m_fRoll = Math.Clamp((bank - targetBank) * profile.m_vRollResponse[0] + angular[2] * profile.m_vRollResponse[1], -profile.m_vControlLimits[1], profile.m_vControlLimits[1]);
		float speed = vector.Dot(velocity, pose[2]);
		float pitch = Math.Asin(Math.Clamp(pose[2][1], -1, 1)) * Math.RAD2DEG;
		m_fPitchTrim = Math.Clamp(m_fPitchTrim + (targetPitch - pitch) * profile.m_vPitchResponse[2] * timeSlice, -maximumPitchTrim, maximumPitchTrim);
		m_fPitch = Math.Clamp(m_fPitchTrim + (targetPitch - pitch) * profile.m_vPitchResponse[0] + angular[0] * profile.m_vPitchResponse[1], -maximumElevator, maximumElevator);
		float speedError = targetSpeed - speed;
		m_fSpeedTrim = Math.Clamp(m_fSpeedTrim + speedError * profile.m_vSpeedResponse[1] * timeSlice, -profile.m_vSpeedResponse[2], profile.m_vSpeedResponse[2]);
		m_fThrottle = Math.Clamp(baseThrottle + m_fSpeedTrim + speedError * profile.m_vSpeedResponse[0], minimumThrottle, 1);
		float turnRate = -9.81 * Math.Tan(bank * Math.DEG2RAD) / Math.Max(speed, profile.m_fMinimumFlyingSpeed) * Math.RAD2DEG;
		vector localVelocity = m_Plane.VectorToLocal(velocity);
		m_fYaw = Math.Clamp(localVelocity[0] * profile.m_vYawResponse[0] + (turnRate - angular[1]) * profile.m_vYawResponse[1], -profile.m_vYawResponse[2], profile.m_vYawResponse[2]);
	}
}
