class ACS_CessnaHandlingTrialClass : ACS_CessnaTrialPilotClass {}

class ACS_CessnaHandlingTrial : ACS_CessnaTrialPilot
{
	[Attribute("0", UIWidgets.CheckBox, "Apply takeoff power during the pull.")]
	protected bool m_bFullPower;
	[Attribute("0", UIWidgets.EditBox, "Bottom load for a level-entry display loop (g). Zero runs the held pull from a 30-degree dive.")]
	protected float m_fLoopLoadG;

	protected float m_fPeakLoad;
	protected float m_fLastPath;
	protected float m_fPathTurn;
	protected float m_fMaxTurn;
	protected float m_fApexKnots;
	protected bool m_bLevel;
	protected bool m_bInverted;
	protected bool m_bReversedFlow;
	protected bool m_bForwardLoop;

	override void PollInput(float timeSlice)
	{
		if (m_fElapsed >= 20)
			return;
		IEntity plane = GetOwner();
		Physics body = plane.GetPhysics();
		float entryPath = -30;
		if (m_fLoopLoadG > 0)
			entryPath = 0;
		float load = 1;
		if (m_fElapsed == 0)
		{
			if (m_bFullPower && !AtPower(body, timeSlice, true))
				return;
			vector pose[4];
			Math3D.AnglesToMatrix(Vector(0, entryPath, 0), pose);
			pose[3] = plane.GetOrigin();
			plane.SetWorldTransform(pose);
			plane.Update();
			m_fStartHeight = pose[3][1];
			m_fLastPath = entryPath;
			m_vLastVelocity = pose[2] * (m_fEntryKnots * KNOTS_TO_METERS);
			body.SetActive(ActiveState.ACTIVE);
			body.SetAngularVelocity(vector.Zero);
			body.SetVelocity(m_vLastVelocity);
			PrintFormat("ACS_FLIGHT start ktas=%1 mass_kg=%2 altitude_m=%3 power=%4", m_fEntryKnots, body.GetMass(), m_fStartHeight, m_bFullPower);
		}
		else
		{
			vector velocity = body.GetVelocity();
			vector specificForce = (velocity - m_vLastVelocity) / timeSlice + "0 9.81 0";
			load = plane.VectorToLocal(specificForce)[1] / 9.81;
			m_fPeakLoad = Math.Max(load, m_fPeakLoad);
			float path = Math.Atan2(velocity[1], velocity[2]) * Math.RAD2DEG;
			m_fPathTurn += SCR_Math.FixAngle(path - m_fLastPath, 180);
			m_fMaxTurn = Math.Max(m_fMaxTurn, m_fPathTurn);
			if (m_fLoopLoadG > 0 && m_fApexKnots == 0 && m_fPathTurn >= 180)
				m_fApexKnots = velocity.Length() * METERS_TO_KNOTS;
			m_fLastPath = path;
			m_vLastVelocity = velocity;
			vector local = plane.VectorToLocal(velocity);
			float upY = plane.VectorToParent(vector.Up)[1];
			if (upY < -0.9)
				m_bInverted = true;
			if (local[2] <= 0)
				m_bReversedFlow = true;
			if (m_fPathTurn >= 360 && m_bInverted && !m_bReversedFlow)
				m_bForwardLoop = true;
			float loss = m_fStartHeight - plane.GetOrigin()[1];
			if (m_fLoopLoadG > 0 && m_bForwardLoop)
			{
				PrintFormat("ACS_FLIGHT display_loop entry_ktas=%1 t=%2 peak_g=%3 apex_ktas=%4 exit_ktas=%5 height_change_m=%6", m_fEntryKnots, m_fElapsed, m_fPeakLoad, m_fApexKnots, velocity.Length() * METERS_TO_KNOTS, -loss);
				m_fElapsed = 20;
				m_fPitchInput = 0;
				SetThrottleLocal(0);
				return;
			}
			if (m_fLoopLoadG == 0 && !m_bLevel && velocity[1] >= 0)
			{
				m_bLevel = true;
				PrintFormat("ACS_FLIGHT level entry_ktas=%1 t=%2 loss_m=%3 peak_g=%4 ktas=%5 power=%6", m_fEntryKnots, m_fElapsed, loss, m_fPeakLoad, velocity.Length() * METERS_TO_KNOTS, m_bFullPower);
			}
			if (m_fElapsed >= m_fNextSample)
			{
				float attack = Math.Atan2(-local[1], local[2]) * Math.RAD2DEG;
				PrintFormat("ACS_FLIGHT sample entry_ktas=%1 t=%2 path_deg=%3 aoa_deg=%4 g=%5 ktas=%6 loss_m=%7 up_y=%8 power=%9", m_fEntryKnots, m_fElapsed, m_fPathTurn + entryPath, attack, load, velocity.Length() * METERS_TO_KNOTS, loss, upY, m_bFullPower);
				m_fNextSample += 0.25;
			}
		}
		float pitch = m_fPitchInputScale;
		if (m_fLoopLoadG > 0)
		{
			float pathCos = Math.Cos(m_fPathTurn * Math.DEG2RAD);
			float targetG = Math.Lerp(0.65, m_fLoopLoadG, 0.5 + 0.5 * pathCos);
			float targetRate = (targetG - pathCos) * 9.81 / Math.Max(1, m_vLastVelocity.Length());
			float pitchRate = -plane.VectorToLocal(body.GetAngularVelocity())[0];
			float stickRate = 0.55 * (targetG - load) + 2.5 * (targetRate - pitchRate);
			pitch = Math.Clamp(m_fPitchInput + stickRate * timeSlice, -m_fPitchInputScale, m_fPitchInputScale);
		}
		m_fPitchInput = MoveTowards(m_fPitchInput, pitch, GetPitchSlewRate(m_fPitchInput, pitch) * timeSlice);
		m_fElapsed += timeSlice;
		if (m_fElapsed >= 20)
		{
			PrintFormat("ACS_FLIGHT end entry_ktas=%1 level=%2 max_turn_deg=%3 forward_loop=%4 power=%5", m_fEntryKnots, m_bLevel, m_fMaxTurn, m_bForwardLoop, m_bFullPower);
			m_fPitchInput = 0;
			SetThrottleLocal(0);
		}
	}
}
