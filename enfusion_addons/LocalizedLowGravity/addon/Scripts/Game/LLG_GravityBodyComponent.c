[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Optional native-physics-step gravity handler for authored dynamic props and vehicles. Prevents render-frame counter-gravity kicks. Never affects characters or changes world gravity.")]
class LLG_GravityBodyComponentClass : ScriptComponentClass {}

class LLG_GravityBodyComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Use this body's simulation step for field correction. The area's ordinary force loop skips enabled handlers."), RplProp()]
	protected bool m_bEnabled;

	bool IsEnabled() { return m_bEnabled; }

	static vector GetPhysicalCenter(Physics physics)
	{
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		// The internal rigid-body origin IS its centre of mass. Adding the
		// model-space offset again shifts the sample away from the body.
		return transform[3];
	}

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.SIMULATE | EntityEvent.FIXEDFRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}
	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.IsActive())
			return;
		// SIMULATE is not dispatched for a sleeping body. Membership is already
		// cached by the authored trigger; this is not a world discovery query.
		vector center = GetPhysicalCenter(physics);
		LLG_LowGravityVolumeComponent field = LLG_LowGravityVolumeComponent.FindVolume(owner, center);
		if (field && (field.GetBodyCorrection(center).LengthSq() > 0.000001 || field.GetWindAcceleration(physics.GetVelocity()).LengthSq() > 0.000001))
			physics.SetActive(ActiveState.ACTIVE);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled || SCR_Global.IsEditMode() || timeSlice <= 0 || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetMass() <= 0)
			return;
		// FindVolume retains trigger membership, overlap selection and the
		// character/held-equipment exclusions. No new discovery query is made.
		LLG_LowGravityVolumeComponent field = LLG_LowGravityVolumeComponent.FindVolume(owner, GetPhysicalCenter(physics));
		if (field)
			field.ApplyBodyCorrection(owner, timeSlice, true);
	}
}
