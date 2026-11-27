class ACS_CessnaLandingTrialClass : ACS_CessnaTrialPilotClass {}

class ACS_CessnaLandingTrial : ACS_CessnaTrialPilot
{
	[Attribute("ACS_LandingStrip", UIWidgets.EditBox, "Runway or deck with its origin at surface height.")]
	protected string m_sSurface;
	[Attribute("1", UIWidgets.Slider, "Main-wheel brake input after touchdown.", "0 1 0.05")]
	protected float m_fBrakePressure;

	protected const float TIMEOUT = 45;
	protected IEntity m_Surface;
	protected ref Resource m_Concrete, m_DeckAsphalt;
	protected VehicleWheeledSimulation m_Wheels;
	protected int m_iLeftMain, m_iRightMain;
	protected float m_fStartZ, m_fTouchZ, m_fTouchTime, m_fStoppedTime;
	protected float m_fRunupDrift;
	protected float m_fLastHeight, m_fLastZ;
	protected float m_fApproachPower = 0.22;
	protected vector m_vStopPosition;
	protected bool m_bCrossed, m_bTouched;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		// The fixture boxes need their game materials alive when wheel contacts reach impact effects.
		m_Concrete = Resource.Load("{1A05231C3FD1627A}Common/Materials/Game/concrete.gamemat");
		m_DeckAsphalt = Resource.Load("{4D354EFA1F2688D2}Common/Materials/Game/asphalt_roof.gamemat");
	}

	override void PollInput(float timeSlice)
	{
		if (m_fElapsed >= TIMEOUT)
			return;
		IEntity plane = GetOwner();
		Physics body = plane.GetPhysics();
		if (m_fStoppedTime >= 1)
		{
			CheckBrakeHold(plane, timeSlice);
			return;
		}
		if (m_fWarmup == 0)
		{
			m_Surface = plane.GetWorld().FindEntityByName(m_sSurface);
			m_Wheels = VehicleWheeledSimulation.Cast(plane.FindComponent(VehicleWheeledSimulation));
			if (!m_Surface || !m_Wheels)
			{
				Fail("fixture");
				return;
			}
			m_iLeftMain = m_Wheels.WheelGetIndex("Wheel_L02");
			m_iRightMain = m_Wheels.WheelGetIndex("Wheel_R02");
			if (m_iLeftMain < 0 || m_iRightMain < 0)
			{
				Fail("main_wheels");
				return;
			}
			m_C172Engine.RequestToggleBattery();
			m_C172Engine.RequestToggleEngine();
			SetThrottleLocal(0.16);
		}
		m_fWarmup += timeSlice;
		float entrySpeed = m_fEntryKnots * KNOTS_TO_METERS;
		float approachSink = 0.086 * entrySpeed;
		if (m_fElapsed == 0)
		{
			body.SetActive(ActiveState.ACTIVE);
			body.SetAngularVelocity(vector.Zero);
			if (m_fWarmup < 5)
			{
				body.SetVelocity("0 0 1");
				return;
			}
			vector pose[4];
			Math3D.AnglesToMatrix("0 6 0", pose);
			pose[3] = plane.GetOrigin();
			plane.SetWorldTransform(pose);
			pose[3][1] = pose[3][1] + 28 - MainWheelHeight(plane);
			plane.SetWorldTransform(pose);
			plane.Update();
			body.SetMass(1043.26); // Robertson's 2,300 lb reference weight.
			body.SetVelocity(Vector(0, -approachSink, Math.Sqrt(entrySpeed * entrySpeed - approachSink * approachSink)));
			m_fLevelTrim = 0.42;
			m_fPitchInput = m_fLevelTrim;
		}
		m_fElapsed += timeSlice;
		vector velocity = body.GetVelocity();
		float z = m_Surface.CoordToLocal(plane.GetOrigin())[2];
		float height = MainWheelHeight(plane);
		if (!m_bCrossed && m_fLastHeight >= 15.24 && height < 15.24)
		{
			m_bCrossed = true;
			m_fStartZ = Math.Lerp(m_fLastZ, z, (m_fLastHeight - 15.24) / (m_fLastHeight - height));
			PFC_FlightModel model = PFC_FlightModel.Cast(plane.FindComponent(PFC_FlightModel));
			PrintFormat("ACS_FLIGHT landing_start plane=%1 ktas=%2 mass_kg=%3 flap_deg=%4", plane.GetName(), velocity.Length() * METERS_TO_KNOTS, body.GetMass(), model.GetCurrentFlapAngle());
		}
		m_fLastHeight = height;
		m_fLastZ = z;
		bool left = OnSurface(m_iLeftMain);
		bool right = OnSurface(m_iRightMain);
		if (m_bCrossed && !m_bTouched && (left || right))
		{
			m_bTouched = true;
			m_fTouchZ = z;
			m_fTouchTime = m_fElapsed;
			SetThrottleLocal(0);
			C172_FlapsController.Cast(plane.FindComponent(C172_FlapsController)).RequestToggle();
			PrintFormat("ACS_FLIGHT touchdown plane=%1 ktas=%2 sink_ms=%3 airborne_m=%4 deck_z=%5", plane.GetName(), m_vLastVelocity.Length() * METERS_TO_KNOTS, -m_vLastVelocity[1], z - m_fStartZ, z);
		}
		if (m_bTouched)
			Rollout(plane, z, left && right, timeSlice);
		else
		{
			EffectManagerSystem.ACS_SetWheelBrakes(m_Wheels, 0, false);
			float sink = Math.Clamp(0.5 + (height + velocity[1] * 0.8) * 0.20, 0.5, approachSink);
			float speed = entrySpeed - 7 * KNOTS_TO_METERS * (1 - Math.Clamp(height / 15.24, 0, 1));
			float error = speed - velocity.Length();
			m_fApproachPower = Math.Clamp(m_fApproachPower + 0.10 * error * timeSlice, 0, 0.65);
			float flarePower = 0.16 * Math.Clamp(1 - height / 5, 0, 1);
			SetThrottleLocal(Math.Clamp(m_fApproachPower + 0.20 * error + flarePower, 0, 0.65));
			HoldClimbRate(1.5 * (-sink - velocity[1]), -plane.VectorToLocal(body.GetAngularVelocity())[0], timeSlice);
			if (height > 0.10)
				m_vLastVelocity = velocity;
		}
		if (m_fElapsed >= TIMEOUT && m_fStoppedTime < 1)
			Fail("no_stop");
	}

	protected bool OnSurface(int wheel)
	{
		if (!m_Wheels.WheelHasContact(wheel))
			return false;
		IEntity contact = m_Wheels.WheelGetContactEntity(wheel);
		return contact && contact.GetRootParent() == m_Surface.GetRootParent() && m_Wheels.WheelGetContactNormal(wheel)[1] > 0.95;
	}

	protected void Rollout(IEntity plane, float z, bool bothMains, float timeSlice)
	{
		EffectManagerSystem.ACS_SetWheelBrakes(m_Wheels, m_fBrakePressure, false);
		m_fPitchInput = MoveTowards(m_fPitchInput, 1, GetPitchSlewRate(m_fPitchInput, 1) * timeSlice);
		if (!bothMains || plane.VectorToParent(vector.Up)[1] < 0.95)
		{
			m_fStoppedTime = 0;
			return;
		}
		vector position = m_Surface.CoordToLocal(plane.GetOrigin());
		if (m_fStoppedTime == 0 || vector.Distance(position, m_vStopPosition) > 0.10)
		{
			m_vStopPosition = position;
			m_fStoppedTime = 0;
		}
		m_fStoppedTime += timeSlice;
		if (m_fStoppedTime < 1)
			return;
		PrintFormat("ACS_FLIGHT landing_stop plane=%1 roll_m=%2 from_50ft_m=%3 roll_s=%4 brake=%5 deck_z=%6", plane.GetName(), z - m_fTouchZ, z - m_fStartZ, m_fElapsed - m_fTouchTime - m_fStoppedTime, m_fBrakePressure, z);
		m_vStopPosition = position;
		m_fElapsed = 0;
		m_fPitchInput = 0;
		SetThrottleLocal(1);
	}

	protected void CheckBrakeHold(IEntity plane, float timeSlice)
	{
		// The half-pedal landing checks the parking brake during the subsequent full-power run-up.
		bool parking = m_fBrakePressure < 1;
		EffectManagerSystem.ACS_SetWheelBrakes(m_Wheels, 1, parking);
		float drift = vector.DistanceXZ(m_Surface.CoordToLocal(plane.GetOrigin()), m_vStopPosition);
		m_fRunupDrift = Math.Max(m_fRunupDrift, drift);
		m_fElapsed += timeSlice;
		if (m_fElapsed < 8)
			return;
		int rpm = m_SignalsMgr.FindSignal("EngineRPM_1");
		float rpmFraction;
		if (rpm >= 0)
			rpmFraction = m_SignalsMgr.GetSignalValue(rpm);
		PrintFormat("ACS_FLIGHT brake_hold plane=%1 parking=%2 max_drift_m=%3 rpm_fraction=%4", plane.GetName(), parking, m_fRunupDrift, rpmFraction);
		SetThrottleLocal(0);
		m_fElapsed = TIMEOUT;
		if (m_fRunupDrift > 0.10 || rpmFraction < 0.99)
			Fail("brake_hold");
	}

	protected float MainWheelHeight(IEntity plane)
	{
		// WheelGetPosition is relative to the physics centre of mass.
		vector hub = plane.GetPhysics().GetCenterOfMass() + m_Wheels.WheelGetPosition(m_iLeftMain);
		return m_Surface.CoordToLocal(plane.CoordToParent(hub))[1] - m_Wheels.WheelGetRadiusState(m_iLeftMain);
	}

	protected void Fail(string reason)
	{
		PrintFormat("ACS_FLIGHT landing_failed plane=%1 reason=%2", GetOwner().GetName(), reason, level: LogLevel.ERROR);
		m_fElapsed = TIMEOUT;
	}
}
