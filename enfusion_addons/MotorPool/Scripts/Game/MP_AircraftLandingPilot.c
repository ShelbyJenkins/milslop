// A runway marker can stand alone; parent it to a moving surface to inherit
// its pose and point velocity. Consumers can refine contact checks for a deck.
class MP_AircraftLandingTarget
{
	IEntity m_Marker;

	vector Velocity(vector position)
	{
		return MP_VehiclePlatform.VelocityAt(m_Marker, position);
	}

	bool HasWheelContact(IEntity aircraft)
	{
		// An unparented marker describes a stationary runway on the terrain.
		return m_Marker && MP_VehiclePlatform.HasWheelContact(aircraft, m_Marker, 2, m_Marker.GetRootParent() == m_Marker);
	}
}

class MP_AircraftLandingPilot
{
	static const float MAXIMUM_BANK = 15;

	ref MP_AircraftLandingTarget m_Finish;
	vector m_vTouchdownOffset;
	float m_fApproachSpeed;
	float m_fGlideSlope;
	float m_fVerticalTrim;
	bool m_bFlare;
	bool m_bRollout;
	bool m_bParked;
	float m_fStoppedSeconds;

	void Begin(MP_AircraftPilot pilot, MP_AircraftLandingTarget finish, vector offset, float speed, float glideSlope)
	{
		m_Finish = finish;
		m_vTouchdownOffset = offset;
		m_fApproachSpeed = speed;
		m_fGlideSlope = glideSlope;
		vector pose[4];
		pilot.m_Plane.GetWorldTransform(pose);
		float pitch = Math.Asin(Math.Clamp(pose[2][1], -1, 1)) * Math.RAD2DEG;
		vector velocity = pilot.m_Plane.GetPhysics().GetVelocity();
		m_fVerticalTrim = pitch - Math.Asin(Math.Clamp(velocity[1] / Math.Max(velocity.Length(), 1), -1, 1)) * Math.RAD2DEG;
		pilot.m_Adapter.SetLandingConfiguration();
		pilot.m_bGroundControls = true;
		Print("MP_FLIGHT_LANDING event=approach", LogLevel.DEBUG);
	}

	bool Controls(MP_AircraftPilot pilot, float timeSlice)
	{
		if (m_bParked || !m_Finish || !m_Finish.m_Marker)
			return false;
		MP_AircraftFlightProfile profile = pilot.m_Adapter.GetFlightProfile();
		vector touchdown = m_Finish.m_Marker.CoordToParent(m_vTouchdownOffset);
		vector forward = m_Finish.m_Marker.VectorToParent(vector.Forward);
		forward[1] = 0;
		forward.Normalize();
		vector right = Vector(forward[2], 0, -forward[0]);
		vector offset = pilot.m_Plane.GetOrigin() - touchdown;
		float across = vector.Dot(offset, right);
		float ahead = vector.Dot(offset, forward);
		float altitude = touchdown[1] + Math.Max(-ahead, 0) * Math.Tan(m_fGlideSlope * Math.DEG2RAD);
		altitude = pilot.LimitAltitude(altitude);
		pilot.m_fTargetAltitude = altitude;
		vector velocity = pilot.m_Plane.GetPhysics().GetVelocity();
		vector deckVelocity = m_Finish.Velocity(touchdown);
		float closing = vector.Dot(velocity - deckVelocity, forward);
		float wantedVertical = deckVelocity[1] - Math.Max(closing, 0) * Math.Tan(m_fGlideSlope * Math.DEG2RAD)
			+ (altitude - pilot.m_Plane.GetOrigin()[1]) * 0.25;
		if (!m_bFlare && pilot.m_Plane.GetOrigin()[1] - touchdown[1] < profile.m_fFlareHeight && ahead > -150)
		{
			m_bFlare = true;
			Print("MP_FLIGHT_LANDING event=flare", LogLevel.DEBUG);
		}
		if (!m_bRollout && m_Finish.HasWheelContact(pilot.m_Plane))
		{
			m_bRollout = true;
			Print("MP_FLIGHT_LANDING event=touchdown", LogLevel.DEBUG);
		}
		if (m_bRollout)
		{
			pilot.m_bBrake = true;
			pilot.m_fThrottle = 0;
			pilot.m_fPitch = 0;
			pilot.m_fRoll = 0;
			pilot.m_fYaw = 0;
			// A moving runway is stopped relative to its surface, not the world.
			if (m_Finish.HasWheelContact(pilot.m_Plane) && MP_VehiclePlatform.RelativeVelocity(pilot.m_Plane, m_Finish.m_Marker).LengthSq() < 0.25)
				m_fStoppedSeconds += timeSlice;
			else
				m_fStoppedSeconds = 0;
			if (m_fStoppedSeconds < 1) return true;
			m_bParked = true;
			pilot.m_bGroundControls = false;
			MP_AircraftAdapterComponent adapter = pilot.m_Adapter;
			pilot.Stop();
			adapter.ParkAircraft();
			Print("MP_FLIGHT_LANDING event=parked", LogLevel.DEBUG);
			return false;
		}
		if (m_bFlare)
			wantedVertical = deckVelocity[1] - profile.m_fFlareSinkRate;
		wantedVertical = Math.Clamp(wantedVertical, -5, 3);
		float verticalError = wantedVertical - velocity[1];
		m_fVerticalTrim = Math.Clamp(m_fVerticalTrim + verticalError * 0.15 * timeSlice, -5, 12);
		float speed = Math.Max(velocity.Length(), profile.m_fMinimumFlyingSpeed);
		float targetPitch = Math.Clamp(Math.Asin(wantedVertical / speed) * Math.RAD2DEG
			+ m_fVerticalTrim + verticalError * 0.8, profile.m_fMinimumPitch, profile.m_fMaximumPitch);
		// Steer the track over the deck, not the nose, at the centreline half a turn radius ahead: the turn
		// in starts in time from far abeam, and wind or deck drift cannot hold the aircraft off the line.
		float lead = 0.5 * speed * speed / (9.81 * Math.Tan(MAXIMUM_BANK * Math.DEG2RAD));
		vector relative = velocity - deckVelocity;
		float track = Math.Atan2(vector.Dot(relative, right), vector.Dot(relative, forward)) * Math.RAD2DEG;
		float wantedTrack = -Math.Atan2(across, lead) * Math.RAD2DEG;
		vector nose = pilot.m_Plane.GetWorldTransformAxis(2);
		float heading = Math.Atan2(nose[0], nose[2]) * Math.RAD2DEG + Math.Mod(wantedTrack - track + 540, 360) - 180;
		float targetSpeed = m_fApproachSpeed;
		if (m_bFlare)
			targetSpeed = Math.Max(profile.m_fMinimumFlyingSpeed, m_fApproachSpeed - profile.m_fFlareSpeedReduction);
		pilot.Steer(timeSlice, MAXIMUM_BANK, heading, targetPitch, targetSpeed, 0.4, 0, 1, 1);
		pilot.m_bBrake = false;
		return true;
	}
}
