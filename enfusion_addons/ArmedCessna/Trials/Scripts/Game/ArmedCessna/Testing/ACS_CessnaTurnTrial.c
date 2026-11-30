class ACS_CessnaRollStepTrialClass : ACS_CessnaTrialPilotClass {}

// Harper, tables C.57 and C.58. Average the settled response to the recorded cruise aileron step.
class ACS_CessnaRollStepTrial : ACS_CessnaTrialPilot
{
	protected float m_fRollSum, m_fSampleTime;

	override void PollInput(float timeSlice)
	{
		if (m_fElapsed >= 3)
			return;
		IEntity plane = GetOwner();
		Physics body = plane.GetPhysics();
		if (m_fElapsed == 0)
		{
			if (!AtPower(body, timeSlice, true))
				return;
			vector pose[4];
			Math3D.AnglesToMatrix("0 0.1 40.6", pose);
			PrintFormat("ACS_FLIGHT roll_entry bank_deg=%1", Math.Atan2(-pose[0][1], pose[1][1]) * Math.RAD2DEG);
			pose[3] = plane.GetOrigin();
			plane.SetWorldTransform(pose);
			plane.Update();
			body.SetMass(1104.5);
			body.SetAngularVelocity(vector.Zero);
			body.SetVelocity(Vector(0, -1.91, m_fEntryKnots * KNOTS_TO_METERS));
			SetThrottleLocal(0.30);
		}
		m_fRollInput = MoveTowards(m_fRollInput, -0.42, 0.6 * timeSlice);
		m_fElapsed += timeSlice;
		if (m_fElapsed >= 1.5)
		{
			m_fRollSum -= plane.VectorToLocal(body.GetAngularVelocity())[2] * Math.RAD2DEG * timeSlice;
			m_fSampleTime += timeSlice;
		}
		if (m_fElapsed < 3)
			return;
		float rate = m_fRollSum / m_fSampleTime;
		PrintFormat("ACS_FLIGHT roll_step ktas=%1 roll_dps=%2 reference_dps=-18.3", m_fEntryKnots, rate);
		if (Math.AbsFloat(rate + 18.3) > 2)
			PrintFormat("ACS_FLIGHT failed plane=%1 reason=roll_rate", plane.GetName(), level: LogLevel.ERROR);
		m_fRollInput = 0;
		SetThrottleLocal(0);
	}
}

class ACS_CessnaTurnTrialClass : ACS_CessnaTrialPilotClass {}

// Fly matching right and left level turns, then apply one isolated rudder pulse.
class ACS_CessnaTurnTrial : ACS_CessnaTrialPilot
{
	[Attribute("0", UIWidgets.CheckBox, "Use the rudder to coordinate the two banked turns.")]
	protected bool m_bCoordinate;
	protected float m_fTurnThrottle = 0.45;
	protected float m_fPedalTrim;
	protected float m_fSteadyStart;
	protected float m_fSteadyTrack;
	protected float m_fExpectedTurn;
	protected float m_fSideLoadIntegral;
	protected float m_fNormalLoadIntegral;

	override void PollInput(float timeSlice)
	{
		if (m_fElapsed >= 55)
			return;
		IEntity plane = GetOwner();
		Physics body = plane.GetPhysics();
		float entrySpeed = m_fEntryKnots * KNOTS_TO_METERS;
		if (m_fElapsed == 0)
		{
			if (!AtPower(body, timeSlice, true))
				return;
			body.SetVelocity(vector.Forward * entrySpeed);
			body.SetAngularVelocity(vector.Zero);
		}
		vector pose[4];
		plane.GetWorldTransform(pose);
		vector velocity = body.GetVelocity();
		float speed = velocity.Length();
		vector rates = plane.VectorToLocal(body.GetAngularVelocity());
		float bank = Math.Atan2(-pose[0][1], pose[1][1]) * Math.RAD2DEG;
		float slip = Math.Asin(Math.Clamp(plane.VectorToLocal(velocity)[0] / Math.Max(speed, 1), -1, 1)) * Math.RAD2DEG;
		if (m_fElapsed == 0)
			m_vLastVelocity = velocity;
		vector specificForce = (velocity - m_vLastVelocity) / timeSlice + "0 9.81 0";
		m_vLastVelocity = velocity;
		vector load = plane.VectorToLocal(specificForce) / 9.81;
		float demandBank;
		if (m_fElapsed >= 10 && m_fElapsed < 20)
			demandBank = 30;
		if (m_fElapsed >= 30 && m_fElapsed < 40)
			demandBank = -30;
		float roll = Math.Clamp((demandBank - bank) * 0.09 + rates[2] * 0.8, -1, 1);
		float rudder;
		if (m_fElapsed >= 50)
		{
			roll = 0;
			if (m_fElapsed < 52)
				rudder = 0.5;
		}
		else if (m_bCoordinate)
		{
			// Trim the test pilot's pedal against the slip ball (lateral specific force).
			m_fPedalTrim = Math.Clamp(m_fPedalTrim - 2.5 * load[0] * timeSlice, -1, 1);
			rudder = Math.Clamp(m_fPedalTrim + 0.20 * slip + 0.3 * roll, -1, 1);
		}
		m_fRollInput = MoveTowards(m_fRollInput, roll, GetRollSlewRate(m_fRollInput, roll) * timeSlice);
		m_fYawInput = MoveTowards(m_fYawInput, rudder, GetYawSlewRate(m_fYawInput, rudder) * timeSlice);
		HoldClimbRate(-velocity[1], -rates[0], timeSlice);
		float speedError = entrySpeed - speed;
		m_fTurnThrottle = Math.Clamp(m_fTurnThrottle + 0.025 * speedError * timeSlice, 0, 1);
		SetThrottleLocal(Math.Clamp(m_fTurnThrottle + 0.07 * speedError, 0, 1));
		float track = Math.Atan2(velocity[0], velocity[2]) * Math.RAD2DEG;
		MeasureSteadyTurn(track, bank, speed, load, timeSlice);
		if (m_fElapsed >= m_fNextSample)
		{
			float heading = Math.Atan2(pose[2][0], pose[2][2]) * Math.RAD2DEG;
			PrintFormat("ACS_FLIGHT turn plane=" + plane.GetName() + " coordinated=%1 t=%2 ktas=%3 bank_deg=%4 slip_deg=%5 heading_deg=%6 track_deg=%7 climb_ms=%8 roll_dps=%9",
				m_bCoordinate, m_fElapsed, speed * METERS_TO_KNOTS, bank, slip, heading, track, velocity[1], -rates[2] * Math.RAD2DEG);
			m_fNextSample += 0.25;
		}
		m_fElapsed += timeSlice;
		if (m_fElapsed >= 55)
			SetThrottleLocal(0);
	}

	protected void MeasureSteadyTurn(float track, float bank, float speed, vector load, float timeSlice)
	{
		bool measuring = (m_fElapsed >= 17 && m_fElapsed < 20) || (m_fElapsed >= 37 && m_fElapsed < 40);
		if (m_fSteadyStart == 0)
		{
			if (measuring)
			{
				m_fSteadyStart = m_fElapsed;
				m_fSteadyTrack = track;
			}
			return;
		}
		m_fExpectedTurn += 9.81 * Math.Tan(bank * Math.DEG2RAD) / speed * Math.RAD2DEG * timeSlice;
		m_fSideLoadIntegral += load[0] * timeSlice;
		m_fNormalLoadIntegral += load[1] * timeSlice;
		if (measuring)
			return;
		float duration = m_fElapsed - m_fSteadyStart;
		float trackRate = SCR_Math.FixAngle(track - m_fSteadyTrack, 180) / duration;
		PrintFormat("ACS_FLIGHT steady_turn plane=%1 coordinated=%2 ktas=%3 bank_deg=%4 track_dps=%5 ideal_dps=%6 side_g=%7 load_g=%8",
			GetOwner().GetName(), m_bCoordinate, speed * METERS_TO_KNOTS, bank, trackRate, m_fExpectedTurn / duration, m_fSideLoadIntegral / duration, m_fNormalLoadIntegral / duration);
		m_fSteadyStart = 0;
		m_fExpectedTurn = 0;
		m_fSideLoadIntegral = 0;
		m_fNormalLoadIntegral = 0;
	}
}
