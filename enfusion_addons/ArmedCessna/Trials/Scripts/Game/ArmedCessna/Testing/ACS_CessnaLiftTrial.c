class ACS_CessnaLiftTrialClass : C172_FlightControllerClass {}

// A free-to-pitch wind tunnel. Restore only translation between physics steps so
// the measured vertical acceleration gives lift while the airframe finds its own attitude.
class ACS_CessnaLiftTrial : C172_FlightController
{
	protected static const float TUNNEL_KTAS = 80;
	protected static const float APPROACH_KTAS = 65;
	protected static const float APPROACH_LOAD = (TUNNEL_KTAS * TUNNEL_KTAS) / (APPROACH_KTAS * APPROACH_KTAS);
	protected float m_fElapsed = -15; // Let the flaps extend and settle nose-down before the lift sweep.
	protected float m_fSmoothedLift;
	protected float m_fPeakLift;
	protected float m_fPeakAttack;
	protected float m_fBestGlide;
	protected float m_fApproachDrag;
	protected float m_fApproachTrim;
	protected float m_fApproachAttack;
	protected float m_fPreviousLift, m_fPreviousDrag, m_fPreviousTrim, m_fPreviousAttack;
	protected float m_fFlapStartAngle;
	protected float m_fNextFlapTravel = 20;
	protected vector m_vGlideStart;
	protected PFC_FlightModel m_Flight;

	override void PollInput(float timeSlice)
	{
		if (m_fElapsed >= 51 || m_fNextFlapTravel > 40)
			return;
		IEntity plane = GetOwner();
		Physics body = plane.GetPhysics();
		if (!m_Flight)
			m_Flight = PFC_FlightModel.Cast(plane.FindComponent(PFC_FlightModel));
		if (m_fElapsed >= 20)
		{
			float beforeGlideStep = m_fElapsed;
			m_fElapsed += timeSlice;
			if (beforeGlideStep < 40 && m_fElapsed >= 40)
			{
				if (m_fApproachDrag > 0)
				{
					vector track = plane.GetOrigin() - m_vGlideStart;
					float loss = -track[1];
					track[1] = 0;
					PrintFormat("ACS_FLIGHT glide flap_deg=%1 t=20 range_m=%2 loss_m=%3 end_ktas=%4", m_Flight.GetCurrentFlapAngle(), track.Length(), loss, body.GetVelocity().Length() * METERS_TO_KNOTS);
				}
				else
					PrintFormat("ACS_FLIGHT failed plane=%1 reason=glide_trim", plane.GetName(), level: LogLevel.ERROR);
				m_fFlapStartAngle = m_Flight.GetCurrentFlapAngle();
				C172_FlapsController.Cast(plane.FindComponent(C172_FlapsController)).RequestToggle();
			}
			float angle = m_Flight.GetCurrentFlapAngle();
			if (beforeGlideStep >= 40 && Math.AbsFloat(angle - m_fFlapStartAngle) >= m_fNextFlapTravel)
			{
				float seconds = beforeGlideStep - 40;
				float fullTravelSeconds = 9;
				if (angle < m_fFlapStartAngle)
					fullTravelSeconds = 2;
				PrintFormat("ACS_FLIGHT flap_travel plane=%1 switch_s=%2 flap_deg=%3", plane.GetName(), seconds, angle);
				if (Math.AbsFloat(seconds - fullTravelSeconds * m_fNextFlapTravel / 40) > 0.15)
					PrintFormat("ACS_FLIGHT failed plane=%1 reason=flap_timing", plane.GetName(), level: LogLevel.ERROR);
				m_fNextFlapTravel += 20;
			}
			if (m_fElapsed >= 51 && m_fNextFlapTravel <= 40)
				PrintFormat("ACS_FLIGHT failed plane=%1 reason=flap_travel", plane.GetName(), level: LogLevel.ERROR);
			return;
		}
		vector flow = Vector(0, 0, TUNNEL_KTAS * KNOTS_TO_METERS);
		vector local = plane.VectorToLocal(flow);
		float attack = Math.Atan2(-local[1], local[2]) * Math.RAD2DEG;
		if (m_fElapsed > -5 && m_fElapsed < 14)
		{
			vector acceleration = (body.GetVelocity() - flow) / timeSlice;
			float lift = 1 + acceleration[1] / 9.81;
			// An individual physics impulse overstates the sustainable lift.
			m_fSmoothedLift += (lift - m_fSmoothedLift) * Math.Min(timeSlice / 0.2, 1);
			if (m_fSmoothedLift > m_fPeakLift)
			{
				m_fPeakLift = m_fSmoothedLift;
				m_fPeakAttack = attack;
			}
			float drag = -acceleration[2] / 9.81;
			if (drag > 0)
			{
				m_fBestGlide = Math.Max(m_fBestGlide, lift / drag);
				// Interpolate the two samples bracketing one g at the glide speed.
				if (m_fApproachDrag == 0 && m_fPreviousDrag > 0 && m_fPreviousLift <= APPROACH_LOAD && lift > APPROACH_LOAD)
				{
					float fraction = (APPROACH_LOAD - m_fPreviousLift) / (lift - m_fPreviousLift);
					m_fApproachDrag = Math.Lerp(m_fPreviousDrag, drag, fraction);
					m_fApproachTrim = Math.Lerp(m_fPreviousTrim, m_fPitchInput, fraction);
					m_fApproachAttack = Math.Lerp(m_fPreviousAttack, attack, fraction);
				}
			}
			m_fPreviousLift = lift;
			m_fPreviousDrag = drag;
			m_fPreviousTrim = m_fPitchInput;
			m_fPreviousAttack = attack;
		}
		body.SetVelocity(flow);
		float target;
		if (m_fElapsed < 14)
			target = Math.Clamp((m_fElapsed - 2) / 10, -0.75, 1);
		m_fPitchInput = MoveTowards(m_fPitchInput, target, GetPitchSlewRate(m_fPitchInput, target) * timeSlice);
		float previousTime = m_fElapsed;
		m_fElapsed += timeSlice;
		if (previousTime < 18 && m_fElapsed >= 18 && m_fPeakLift > 0)
		{
			PrintFormat("ACS_FLIGHT lift one_g_keas=%1 peak_aoa_deg=%2 mass_kg=%3 best_ld=%4 released_aoa_deg=%5 pitch_rate_dps=%6 wind_ms=%7 flap_deg=%8", TUNNEL_KTAS / Math.Sqrt(m_fPeakLift), m_fPeakAttack, body.GetMass(), m_fBestGlide, attack, -plane.VectorToLocal(body.GetAngularVelocity())[0] * Math.RAD2DEG, m_Flight.GetWindWS().Length(), m_Flight.GetCurrentFlapAngle());
			if (m_fApproachDrag > 0)
				PrintFormat("ACS_FLIGHT approach flap_deg=%1 ld_at_65_knots=%2", m_Flight.GetCurrentFlapAngle(), APPROACH_LOAD / m_fApproachDrag);
			body.SetAngularVelocity(plane.VectorToParent(Vector(0, 20, 20) * Math.DEG2RAD));
		}
		if (m_fElapsed >= 20)
		{
			vector rates = plane.VectorToLocal(body.GetAngularVelocity()) * Math.RAD2DEG;
			PrintFormat("ACS_FLIGHT release initial_roll_yaw_dps=20 roll_dps=%1 yaw_dps=%2 flap_deg=%3", rates[2], rates[1], m_Flight.GetCurrentFlapAngle());
			if (m_fApproachDrag > 0)
				BeginGlide(plane, body);
		}
	}

	// Release the aircraft at the glide angle and elevator trim measured in the tunnel.
	protected void BeginGlide(IEntity plane, Physics body)
	{
		float glideAngle = -Math.Atan2(m_fApproachDrag, APPROACH_LOAD);
		float pitch = glideAngle * Math.RAD2DEG + m_fApproachAttack;
		vector pose[4];
		Math3D.AnglesToMatrix(Vector(0, pitch, 0), pose);
		m_vGlideStart = plane.GetOrigin() + vector.Up * 300;
		pose[3] = m_vGlideStart;
		plane.SetWorldTransform(pose);
		plane.Update();
		body.SetAngularVelocity(vector.Zero);
		body.SetVelocity(Vector(0, Math.Sin(glideAngle), Math.Cos(glideAngle)) * (APPROACH_KTAS * KNOTS_TO_METERS));
		m_TrimController.SetTrimLocal(m_fApproachTrim);
		m_fPitchInput = 0;
	}
}
