[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Returns a dynamic test body to its authored transform on a fixed cycle.")]
class LLG_DropCycleComponentClass : ScriptComponentClass
{
}

class LLG_DropCycleComponent : ScriptComponent
{
	[Attribute("5.0", UIWidgets.EditBox, "Seconds between resets to the authored transform.", category: "Drop Cycle")]
	protected float m_fCycleSeconds;

	[Attribute("1", UIWidgets.CheckBox, "Log each reset for live-test evidence.", category: "Drop Cycle")]
	protected bool m_bLogResets;

	[Attribute("1", UIWidgets.CheckBox, "Log vertical position one and two seconds into each drop.", category: "Drop Cycle")]
	protected bool m_bLogCheckpoints;

	protected vector m_aAuthoredTransform[4];
	protected bool m_bCapturedTransform;
	protected bool m_bWarnedMissingPhysics;
	protected bool m_bLoggedOneSecond;
	protected bool m_bLoggedTwoSeconds;
	protected float m_fElapsed;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnInit(IEntity owner)
	{
		if (!owner)
			return;

		owner.GetTransform(m_aAuthoredTransform);
		m_bCapturedTransform = true;

		if (SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;

		Physics physics = owner.GetPhysics();
		if (physics && physics.IsDynamic())
			physics.SetActive(ActiveState.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || !m_bCapturedTransform || !owner)
			return;

		m_fElapsed += Math.Max(0, timeSlice);
		LogCheckpoint(owner, 1.0, m_bLoggedOneSecond);
		LogCheckpoint(owner, 2.0, m_bLoggedTwoSeconds);

		if (m_fElapsed < Math.Max(0.25, m_fCycleSeconds))
			return;

		m_fElapsed = 0;
		m_bLoggedOneSecond = false;
		m_bLoggedTwoSeconds = false;
		if (!LLG_PhysicsAuthority.CanSimulate(owner))
			return;

		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
		{
			if (!m_bWarnedMissingPhysics)
			{
				Print(string.Format("[LLG] Drop-cycle fixture %1 does not have a dynamic rigid body.", owner.GetName()), LogLevel.WARNING);
				m_bWarnedMissingPhysics = true;
			}
			return;
		}

		vector previousOrigin = owner.GetOrigin();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		owner.SetTransform(m_aAuthoredTransform);
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		physics.SetActive(ActiveState.ACTIVE);

		RplComponent replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (replication)
			replication.ForceNodeMovement(previousOrigin);

		if (m_bLogResets)
			Print(string.Format("[LLG] Reset drop fixture %1 to %2.", owner.GetName(), m_aAuthoredTransform[3]), LogLevel.NORMAL);
	}

	protected void LogCheckpoint(IEntity owner, float checkpointSeconds, inout bool checkpointLogged)
	{
		if (!m_bLogCheckpoints || checkpointLogged || m_fElapsed < checkpointSeconds || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;

		checkpointLogged = true;
		Print(string.Format("[LLG] Drop checkpoint fixture=%1 t=%2 position=%3.", owner.GetName(), checkpointSeconds, owner.GetOrigin()), LogLevel.NORMAL);
	}
}
