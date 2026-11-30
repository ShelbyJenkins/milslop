[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Live free-air experiment: 0 gravity only, 1 COM lift, 2 equal point lift, 3 differential point lift. Logs one-second velocity and angular response; no world-gravity changes.")]
class LLG_GravityProbeComponentClass : ScriptComponentClass {}

class LLG_GravityProbeComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.EditBox)]
	protected int m_iMode;
	protected float m_Time;
	protected bool m_Started;
	protected bool m_Reported;
	protected vector m_Start;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || m_Reported || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
			return;
		if (!m_Started)
		{
			m_Start = owner.GetOrigin();
			physics.SetVelocity(vector.Zero);
			physics.SetAngularVelocity(vector.Zero);
			m_Started = true;
			vector mins, maxs;
			owner.GetBounds(mins, maxs);
			Print(string.Format("[LLG-PROBE] %1 mode=%2 mass=%3 COM=%4 bounds=%5 to %6 gravity=%7", owner.GetName(), m_iMode, physics.GetMass(), physics.GetCenterOfMass(), mins, maxs, PhysicsWorld.GetGravity(owner)), LogLevel.NORMAL);
			return;
		}
		m_Time += timeSlice;
		if (m_Time >= 1)
		{
			Print(string.Format("[LLG-PROBE] RESULT %1 timeSlice=%2 displacement=%3 velocity=%4 angular=%5 gravity=%6", owner.GetName(), m_Time, owner.GetOrigin() - m_Start, physics.GetVelocity(), physics.GetAngularVelocity(), PhysicsWorld.GetGravity(owner)), LogLevel.NORMAL);
			m_Reported = true;
			return;
		}
		physics.SetActive(ActiveState.ACTIVE);
		vector impulse = -PhysicsWorld.GetGravity(owner) * physics.GetMass() * timeSlice;
		if (m_iMode == 1)
			physics.ApplyImpulse(impulse);
		if (m_iMode >= 2)
		{
			vector center = physics.GetCenterOfMass();
			float bias;
			if (m_iMode == 3) bias = 0.025;
			physics.ApplyImpulseAt(owner.CoordToParent(center + Vector(-3, 0, 0)), impulse * (0.5 - bias));
			physics.ApplyImpulseAt(owner.CoordToParent(center + Vector(3, 0, 0)), impulse * (0.5 + bias));
		}
	}
}
