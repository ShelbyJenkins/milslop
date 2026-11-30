[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Optional repeatable stress pulse. OFF by default. Applies an off-centre impulse after a delay; does not simulate a collision or destroy ropes directly.")]
class LLG_MooringStressComponentClass : ScriptComponentClass {}

class LLG_MooringStressComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox)]
	protected bool m_bEnabled;
	[Attribute("12", UIWidgets.EditBox)]
	protected float m_fDelay;
	[Attribute("0 0 8", UIWidgets.EditBox, "Injected velocity change, world axes, m/s.")]
	protected vector m_vVelocityChange;
	protected float m_Time;
	protected bool m_Fired;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || m_Fired || SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		m_Time += timeSlice;
		if (m_Time < m_fDelay)
			return;
		Physics physics = owner.GetPhysics();
		if (!physics)
			return;
		physics.ApplyImpulseAt(owner.CoordToParent(physics.GetCenterOfMass() + Vector(2, 0, 0)), m_vVelocityChange * physics.GetMass());
		m_Fired = true;
		Print("[LLG-ROPE] Stress pulse applied to hull; rope failure remains force-driven.", LogLevel.NORMAL);
	}
}
