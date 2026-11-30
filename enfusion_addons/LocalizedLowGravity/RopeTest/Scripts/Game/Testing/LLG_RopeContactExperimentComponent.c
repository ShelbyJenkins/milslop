[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "EXPERIMENTAL public-API rope/body coupling. Bounded segment sphere traces and paired contact impulses. Remote-owned bodies require LLG_RopeImpulseRelayComponent. Not an accepted vehicle barrier.")]
class LLG_RopeContactExperimentComponentClass : ScriptComponentClass {}

class LLG_RopeContactExperimentComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Opt-in experiment; disabled in normal moorings.")]
	protected bool m_bEnabled;
	[Attribute("0.12", UIWidgets.EditBox, "Contact radius, metres.")]
	protected float m_fContactRadius;
	[Attribute("20", UIWidgets.EditBox, "Effective contact-node mass, kg. This does not change PhysicsRope's gravity/mass settings.")]
	protected float m_fContactMass;
	[Attribute("6000", UIWidgets.EditBox, "Maximum reaction force per contacted body, N. Integrated over frame duration; this is not the mooring break threshold.")]
	protected float m_fMaxContactForce;
	[Attribute("16", UIWidgets.EditBox, "Maximum segment traces per rendered frame. No world-wide body scans.")]
	protected int m_iTraceBudget;
	protected PhysicsRopeComponent m_Rope;
	protected LLG_MooringComponent m_Mooring;
	protected ref array<IEntity> m_Contacted = {};
	protected int m_ContactCount;
	protected bool m_bRemoteWarning;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}
	override void EOnInit(IEntity owner)
	{
		m_Rope = PhysicsRopeComponent.Cast(owner.FindComponent(PhysicsRopeComponent));
		m_Mooring = LLG_MooringComponent.Cast(owner.FindComponent(LLG_MooringComponent));
	}

	protected IEntity GetBody(IEntity entity)
	{
		if (!entity)
			return null;
		IEntity body = entity.GetRootParent();
		if (!body)
			body = entity;
		if (ChimeraCharacter.Cast(body) || body == GetOwner() || (m_Mooring && body == m_Mooring.GetTarget()))
			return null;
		Physics physics = body.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetMass() <= 0)
			return null;
		return body;
	}

	protected bool FilterBody(IEntity entity)
	{
		return GetBody(entity) != null;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || SCR_Global.IsEditMode() || !m_Rope || !m_Mooring || !m_Mooring.IsIntact() || timeSlice <= 0)
			return;
		int count = m_Rope.GetNodeCount();
		if (count < 3)
			return;
		// Read the received geometry on clients too; only authority modifies
		// rope particles. Contact force on remote-owned bodies is not guessed.
		m_Mooring.SetContactPath(m_Rope.GetCurrentLength(), m_Rope.GetNodePosition(count - 2));
		if (!m_Mooring.IsAuthority())
			return;
		m_Contacted.Clear();
		int stride = Math.Max(1, Math.Ceil((count - 1) / (float)Math.Max(1, m_iTraceBudget)));
		for (int index = 0; index < count - 1; index += stride)
		{
			int endIndex = Math.Min(count - 1, index + stride);
			vector start = m_Rope.GetNodePosition(index);
			vector end = m_Rope.GetNodePosition(endIndex);
			if (vector.DistanceSq(start, end) < 0.000001)
				continue;
			TraceSphere trace = new TraceSphere();
			trace.Start = start;
			trace.End = end;
			trace.Radius = Math.Clamp(m_fContactRadius, 0.01, 0.5);
			trace.Flags = TraceFlags.ENTS | TraceFlags.ANY_CONTACT;
			trace.TargetLayers = 0xffffffff;
			float fraction = owner.GetWorld().TraceMove(trace, FilterBody);
			if (fraction >= 1 || !trace.TraceEnt)
				continue;
			IEntity body = GetBody(trace.TraceEnt);
			if (!body || m_Contacted.Contains(body))
				continue;
			m_Contacted.Insert(body);
			LLG_RopeImpulseRelayComponent relay = LLG_RopeImpulseRelayComponent.Cast(body.FindComponent(LLG_RopeImpulseRelayComponent));
			if (!LLG_PhysicsAuthority.CanSimulate(body) && !relay)
			{
				if (!m_bRemoteWarning)
					Print("[LLG-ROPE-CONTACT] Remote-owned body has no LLG_RopeImpulseRelayComponent; cannot route reaction impulse.", LogLevel.WARNING);
				m_bRemoteWarning = true;
				continue;
			}
			vector point = start + (end - start) * fraction;
			float nearestDistance;
			int node = Math.Clamp(m_Rope.GetClosestNodeToPoint(point, nearestDistance), 1, count - 2);
			Physics physics = body.GetPhysics();
			// PhysicsRope GetNodeVelocity is displacement-per-frame, not m/s;
			// AddNodeImpulse similarly changes previous position, not momentum.
			vector relativeVelocity = physics.GetVelocityAt(point) - m_Rope.GetNodeVelocity(node) / timeSlice;
			vector tangent = (end - start).Normalized();
			relativeVelocity -= tangent * vector.Dot(relativeVelocity, tangent);
			float speed = relativeVelocity.Length();
			if (speed < 0.05)
				continue;
			float nodeMass = Math.Max(0.1, m_fContactMass);
			float reducedMass = 1 / (1 / physics.GetMass() + 1 / nodeMass);
			float magnitude = Math.Min(speed * reducedMass, Math.Max(0, m_fMaxContactForce) * timeSlice);
			if (magnitude <= 0)
				continue;
			vector impulse = relativeVelocity / speed * magnitude;
			if (relay)
			{
				if (!relay.ApplyAuthoritativeImpulse(point, -impulse))
					continue;
			}
			else
			{
				physics.SetActive(ActiveState.ACTIVE);
				physics.ApplyImpulseAt(point, -impulse);
			}
			m_Rope.AddNodeImpulse(node, impulse / nodeMass * timeSlice);
			m_ContactCount++;
			if (m_ContactCount <= 16)
				Print(string.Format("[LLG-ROPE-CONTACT] %1 <-> %2 node=%3 impulse=%4 Ns relativeSpeed=%5 m/s point=%6", owner.GetName(), body.GetName(), node, magnitude, speed, point), LogLevel.NORMAL);
		}
	}
}
