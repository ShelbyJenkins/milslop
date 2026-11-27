// Opt-in diagnostics, not a second simulation. Counters account for calls made
// by script; they do NOT assert that the engine retained an impulse on replay.
class LLG_MooringStepAudit : LLG_MooringSimulationExtension
{
	protected int m_Steps;
	protected int m_EligibleSteps;
	protected int m_FixedSteps;
	protected int m_Submissions;
	protected int m_FallbackSubmissions;
	protected int m_Given;
	protected int m_SameTimeSteps;
	protected int m_BackTimeSteps;
	protected float m_SimDt;
	protected float m_EligibleDt;
	protected float m_FixedDt;
	protected float m_SubmittedDt;
	protected float m_ImpulseMagnitude;
	protected vector m_ImpulseVector;
	protected float m_PreviousTime;
	protected float m_FrameAge;
	protected bool m_Detailed = System.IsCLIParam("llgRopeStepTrace");
	protected bool m_NoRopeForce = System.IsCLIParam("llgRopeNoForce");

	override bool CanApplyImpulse(LLG_MooringComponent line) { return !m_NoRopeForce; }

	override void Fixed(float dt)
	{
		m_FixedSteps++;
		m_FixedDt += dt;
	}
	override void Given(IEntity owner)
	{
		m_Given++;
		PrintFormat("[LLG-STEP-GIVEN] client=%1 worldMs=%2 step=%3 count=%4", Replication.IsClient(), owner.GetWorld().GetWorldTime(), m_Steps, m_Given);
	}
	override void Begin(IEntity owner, float dt, int lines)
	{
		float now = owner.GetWorld().GetWorldTime();
		if (m_Steps > 0 && now == m_PreviousTime)
			m_SameTimeSteps++;
		if (m_Steps > 0 && now < m_PreviousTime)
			m_BackTimeSteps++;
		m_PreviousTime = now;
		m_Steps++;
		m_SimDt += dt;
		bool eligible = LLG_PhysicsAuthority.CanSimulate(owner);
		if (eligible)
		{
			m_EligibleSteps++;
			m_EligibleDt += dt;
		}
		if (!m_Detailed)
			return;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		PrintFormat("[LLG-STEP] client=%1 step=%2 worldMs=%3 dt=%4 eligible=%5 owner=%6 proxy=%7 ownerProxy=%8 lines=%9", Replication.IsClient(), m_Steps, now, dt, eligible, rpl.IsOwner(), rpl.IsProxy(), rpl.IsOwnerProxy(), lines);
	}
	override void Budget(IEntity owner, float blendAge, float requested, float scale, float mass)
	{
		if (m_Detailed)
			PrintFormat("[LLG-STEP-BUDGET] client=%1 step=%2 worldMs=%3 blendAge=%4 requestedN=%5 scale=%6 mass=%7", Replication.IsClient(), m_Steps, owner.GetWorld().GetWorldTime(), blendAge, requested, scale, mass);
	}
	override void Submitted(IEntity owner, float dt, vector impulse, vector point, vector beforeVelocity, vector afterVelocity, bool bodyPath)
	{
		m_Submissions++;
		if (!bodyPath)
			m_FallbackSubmissions++;
		m_SubmittedDt += dt;
		m_ImpulseMagnitude += impulse.Length();
		m_ImpulseVector += impulse;
		if (m_Detailed)
		{
			PrintFormat("[LLG-STEP-IMPULSE] client=%1 step=%2 worldMs=%3 dt=%4 bodyPath=%5 impulseNs=%6 point=%7 beforeV=%8 afterV=%9", Replication.IsClient(), m_Steps, owner.GetWorld().GetWorldTime(), dt, bodyPath, impulse, point, beforeVelocity, afterVelocity);
		}
	}
	override void Frame(IEntity owner, float dt, int lines, float blendAge)
	{
		m_FrameAge += dt;
		if (m_FrameAge < 0.5)
			return;
		m_FrameAge = 0;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		PrintFormat("[LLG-STEP-TOTAL] client=%1 worldMs=%2 calls=%3 simDt=%4 eligibleCalls=%5 eligibleDt=%6 fixedCalls=%7 fixedDt=%8 lines=%9", Replication.IsClient(), owner.GetWorld().GetWorldTime(), m_Steps, m_SimDt, m_EligibleSteps, m_EligibleDt, m_FixedSteps, m_FixedDt, lines);
		PrintFormat("[LLG-STEP-SUBMITTED] client=%1 count=%2 impulseDt=%3 magnitudeNs=%4 vectorNs=%5 fallback=%6 sameTime=%7 backTime=%8 given=%9", Replication.IsClient(), m_Submissions, m_SubmittedDt, m_ImpulseMagnitude, m_ImpulseVector, m_FallbackSubmissions, m_SameTimeSteps, m_BackTimeSteps, m_Given);
		PrintFormat("[LLG-STEP-STATE] client=%1 worldMs=%2 owner=%3 proxy=%4 ownerProxy=%5 peer=%6 blendAge=%7", Replication.IsClient(), owner.GetWorld().GetWorldTime(), rpl.IsOwner(), rpl.IsProxy(), rpl.IsOwnerProxy(), Replication.FindOwner(rpl.Id()), blendAge);
	}
}
