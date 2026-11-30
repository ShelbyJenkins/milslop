[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Logs actual native rigid-body contacts. Does not create or fake collision impulses.")]
class LLG_ImpactContactProbeComponentClass : ScriptComponentClass {}

class LLG_ImpactContactProbeComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Record a short rendered-pose versus physical-pose sample after 15 seconds. Diagnostic only; applies no forces.")]
	protected bool m_bDetailedMotion;
	protected int m_DetailedFrames;
	protected int m_DetailedSteps;
	protected int m_Contacts;
	protected bool m_FloorLogged;
	protected float m_Time;
	protected float m_LogTime;
	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.CONTACT | EntityEvent.FRAME | EntityEvent.SIMULATE);
		owner.SetFlags(EntityFlags.ACTIVE);
	}
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner) || !other || m_Contacts >= 12)
			return;
		if (other.GetName().IsEmpty())
			return;
		if (other.GetName() == "MPTestTerrain")
		{
			if (m_FloorLogged || contact.Impulse <= 0)
				return;
			m_FloorLogged = true;
		}
		m_Contacts++;
		Print(string.Format("[LLG-IMPACT] CONTACT %1 -> %2 impulse=%3 Ns before=%4 after=%5 point=%6", owner.GetName(), other.GetName(), contact.Impulse, contact.GetRelativeNormalVelocityBefore(), contact.GetRelativeNormalVelocityAfter(), contact.Position), LogLevel.NORMAL);
	}
	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (!m_bDetailedMotion || m_Time < 15 || m_DetailedSteps >= 16 || SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		Physics physics = owner.GetPhysics();
		if (!physics)
			return;
		vector physical[4];
		physics.GetDirectWorldTransform(physical);
		m_DetailedSteps++;
		Print(string.Format("[LLG-JITTER] PHYS %1 dt=%2 position=%3 velocity=%4 angular=%5", owner.GetName(), timeSlice, physical[3], physics.GetVelocity(), physics.GetAngularVelocity()), LogLevel.NORMAL);
	}
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		m_Time += timeSlice;
		m_LogTime += timeSlice;
		Physics physics = owner.GetPhysics();
		if (physics && m_bDetailedMotion && m_Time >= 15 && m_DetailedFrames < 16)
		{
			vector physical[4];
			physics.GetDirectWorldTransform(physical);
			m_DetailedFrames++;
			Print(string.Format("[LLG-JITTER] FRAME %1 dt=%2 rendered=%3 physical=%4 velocity=%5 mass=%6 dynamic=%7", owner.GetName(), timeSlice, owner.GetOrigin(), physical[3], physics.GetVelocity(), physics.GetMass(), physics.IsDynamic()), LogLevel.NORMAL);
		}
		if (!physics || m_Time > 25 || m_LogTime < 2)
			return;
		m_LogTime = 0;
		Print(string.Format("[LLG-IMPACT] MOTION %1 t=%2 origin=%3 velocity=%4 angular=%5", owner.GetName(), m_Time, owner.GetOrigin(), physics.GetVelocity(), physics.GetAngularVelocity()), LogLevel.NORMAL);
	}
}
