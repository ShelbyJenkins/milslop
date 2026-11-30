class ACS_CessnaCruiseTrialClass : ACS_CessnaFlightModelClass {}

class ACS_CessnaCruiseTrial : ACS_CessnaFlightModel
{
	protected float m_fTime = -8; // Allow the engine to reach cruise power before release.
	protected vector m_vRelease;
	protected float m_fPeakHeightError, m_fPeakSpeedError, m_fPeakElevator;

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		super.EOnSimulate(owner, timeSlice);
		if (m_fTime >= 60 || (m_RplComponent && !m_RplComponent.IsOwner()))
			return;
		if (m_fTime == -8)
		{
			m_vRelease = owner.GetOrigin();
			m_C172Engine.RequestToggleBattery();
			m_C172Engine.RequestToggleEngine();
		}
		m_fTime += timeSlice;
		if (m_fTime < 0)
		{
			m_FlightController.SetThrottleLocal(0.573);
			return;
		}
		Physics body = owner.GetPhysics();
		if (m_fTime < timeSlice)
		{
			vector pose[4];
			Math3D.AnglesToMatrix("0 1.96 0", pose);
			pose[3] = m_vRelease;
			owner.SetWorldTransform(pose);
			owner.Update();
			body.SetAngularVelocity(vector.Zero);
			body.SetVelocity(vector.Forward * (110 * KNOTS_TO_METERS / Math.Sqrt(GetAirDensity(m_vRelease[1]) / 1.225)));
			return;
		}
		float height = owner.GetOrigin()[1];
		float indicated = body.GetVelocity().Length() * METERS_TO_KNOTS * Math.Sqrt(GetAirDensity(height) / 1.225);
		m_fPeakSpeedError = Math.Max(m_fPeakSpeedError, Math.AbsFloat(indicated - 110));
		m_fPeakHeightError = Math.Max(m_fPeakHeightError, Math.AbsFloat(height - m_vRelease[1]));
		m_fPeakElevator = Math.Max(m_fPeakElevator, Math.AbsFloat(m_FlightController.GetPitchInput()));
		if (m_fTime >= 60)
		{
			PrintFormat("ACS_FLIGHT neutral_cruise t=60 height_change_m=%1 peak_height_error_m=%2 peak_indicated_error_kt=%3 peak_elevator=%4", height - m_vRelease[1], m_fPeakHeightError, m_fPeakSpeedError, m_fPeakElevator);
			if (m_fPeakHeightError > 3 || m_fPeakSpeedError > 1 || m_fPeakElevator > 0)
				PrintFormat("ACS_FLIGHT failed plane=%1 reason=neutral_cruise", owner.GetName(), level: LogLevel.ERROR);
			m_FlightController.SetThrottleLocal(0);
		}
	}
}

class ACS_CessnaLevelTrialClass : ACS_CessnaTrialPilotClass {}

// Hold zero climb at the selected rating. Acceleration over the final five seconds
// shows whether the reported speed has settled.
class ACS_CessnaLevelTrial : ACS_CessnaTrialPilot
{
	[Attribute("0", UIWidgets.CheckBox, "Use the five-minute takeoff rating.")]
	protected bool m_bFullPower;

	protected float m_fCheckSpeed;
	protected float m_fTrimmedAttack;
	protected float m_fPeakAttackChange;

	override void PollInput(float timeSlice)
	{
		if (m_fElapsed >= 50)
			return;
		IEntity plane = GetOwner();
		Physics body = plane.GetPhysics();
		if (m_fElapsed == 0)
		{
			if (!AtPower(body, timeSlice, m_bFullPower))
				return;
			body.SetVelocity(vector.Forward * (m_fEntryKnots * KNOTS_TO_METERS));
			body.SetAngularVelocity(vector.Zero);
		}
		vector velocity = body.GetVelocity();
		float pitchRate = -plane.VectorToLocal(body.GetAngularVelocity())[0];
		vector local = plane.VectorToLocal(velocity);
		float attack = Math.Atan2(-local[1], local[2]) * Math.RAD2DEG;
		if (m_fElapsed >= 45)
		{
			float change = attack - m_fTrimmedAttack;
			m_fPeakAttackChange = Math.Max(m_fPeakAttackChange, Math.AbsFloat(change));
			m_fElapsed += timeSlice;
			if (m_fElapsed >= 50)
			{
				PrintFormat("ACS_FLIGHT pitch_release added_rate_dps=10 peak_aoa_change_deg=%1 final_aoa_change_deg=%2 final_rate_dps=%3", m_fPeakAttackChange, change, pitchRate * Math.RAD2DEG);
				SetThrottleLocal(0);
			}
			return;
		}
		HoldClimbRate(-velocity[1], pitchRate, timeSlice);
		if (m_fElapsed < 40)
		{
			m_fCheckSpeed = velocity.Length();
			m_fStartHeight = plane.GetOrigin()[1];
		}
		m_fElapsed += timeSlice;
		if (m_fElapsed >= 45)
		{
			float height = plane.GetOrigin()[1];
			PrintFormat("ACS_FLIGHT max_speed plane=%1 takeoff_rating=%2 ktas=%3 climb_ms=%4 accel_ms2=%5 height_ft=%6 mass_kg=%7", plane.GetName(), m_bFullPower, velocity.Length() * METERS_TO_KNOTS, (height - m_fStartHeight) / 5, (velocity.Length() - m_fCheckSpeed) / 5, height / 0.3048, body.GetMass());
			if (!System.IsConsoleApp())
				PrintFormat("ACS_FLIGHT gauges plane=%1 rpm=%2 indicated_kt=%3", plane.GetName(), m_SignalsMgr.GetSignalValue(m_SignalsMgr.FindSignal("ACS_PropellerRPM")), m_SignalsMgr.GetSignalValue(m_SignalsMgr.FindSignal("ACS_IndicatedAirspeed")) / 1.852);
			m_fTrimmedAttack = attack;
			m_TrimController.SetTrimLocal(m_fLevelTrim);
			m_fPitchInput = 0;
			body.SetAngularVelocity(body.GetAngularVelocity() + plane.VectorToParent(Vector(-10 * Math.DEG2RAD, 0, 0)));
		}
	}
}

class ACS_CessnaClimbTrialClass : ACS_CessnaTrialPilotClass {}

// Flaps-up climb at the reference gross weight. Only the elevator
// holds the test airspeed after release, leaving the climb rate free to settle.
class ACS_CessnaClimbTrial : ACS_CessnaTrialPilot
{
	protected float m_fDemandedClimb, m_fCheckSpeed;
	protected float m_fMeasuredTime;
	protected float m_fDistance;

	override void PollInput(float timeSlice)
	{
		if (m_fElapsed >= 50)
			return;
		IEntity plane = GetOwner();
		Physics body = plane.GetPhysics();
		float targetSpeed = m_fEntryKnots * KNOTS_TO_METERS;
		if (m_fElapsed == 0)
		{
			if (!AtPower(body, timeSlice, false))
				return;
			body.SetMass(1156.66); // 2,550 lb in handbook figure 5-7.
			body.SetVelocity(vector.Forward * targetSpeed);
			body.SetAngularVelocity(vector.Zero);
		}
		vector velocity = body.GetVelocity();
		float speed = velocity.Length();
		float speedError = speed - targetSpeed;
		m_fDemandedClimb = Math.Clamp(m_fDemandedClimb + 0.18 * speedError * timeSlice, -12, 20);
		float rateError = m_fDemandedClimb + speedError - velocity[1];
		HoldClimbRate(rateError, -plane.VectorToLocal(body.GetAngularVelocity())[0], timeSlice);
		if (m_fElapsed < 35)
		{
			m_fStartHeight = plane.GetOrigin()[1];
			m_fCheckSpeed = speed;
		}
		else
		{
			m_fMeasuredTime += timeSlice;
			m_fDistance += speed * timeSlice;
		}
		m_fElapsed += timeSlice;
		if (m_fElapsed >= 50)
		{
			float height = plane.GetOrigin()[1];
			float climb = (height - m_fStartHeight) / m_fMeasuredTime;
			PrintFormat("ACS_FLIGHT climb plane=%1 target_ktas=%2 mean_ktas=%3 fpm=%4 accel_ms2=%5 mass_kg=%6 mid_height_ft=%7",
				plane.GetName(), m_fEntryKnots, m_fDistance / m_fMeasuredTime * METERS_TO_KNOTS,
				climb * 60 / 0.3048, (speed - m_fCheckSpeed) / m_fMeasuredTime, body.GetMass(), (height + m_fStartHeight) / (2 * 0.3048));
			SetThrottleLocal(0);
		}
	}
}
