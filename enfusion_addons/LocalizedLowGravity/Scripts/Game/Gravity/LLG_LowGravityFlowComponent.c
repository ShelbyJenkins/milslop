// Horizontal flow for the low-gravity zone on the same entity. The zone
// pushes bodies below the flow's speed without damping their momentum,
// fading the push in across its blend like its gravity.
[ComponentEditorProps(insertable: false)]
class LLG_LowGravityFlowComponentClass : ScriptComponentClass {}

class LLG_LowGravityFlowComponent : ScriptComponent
{
	[Attribute("2", UIWidgets.EditBox, "Strongest horizontal push along the flow, m/s squared. Only applies below the flow's speed; preserves sideways momentum.", "0 50 0.1", category: "Flow")]
	protected float m_fAcceleration;

	// Horizontal flow velocity at this position.
	vector TargetVelocity(vector position) { return vector.Zero; }

	// One step's horizontal velocity change, scaled by the zone's blend.
	vector VelocityChange(vector position, vector velocity, float blend, float dt)
	{
		vector flow = TargetVelocity(position);
		float speed = flow.Length();
		velocity[1] = 0;
		float remaining = speed - velocity.Length();
		if (remaining <= 0)
			return vector.Zero;
		// The speed deficit caps the push without removing transverse velocity
		// or overshooting the flow's speed, even on a long step.
		float push = Math.Min(m_fAcceleration * blend * dt, remaining);
		return flow * (push / speed);
	}

#ifdef WORKBENCH
	protected static const int ARROW_COLOR = 0xFF50FFB4;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	// Each arrow is as long as the distance its flow carries a body in a second.
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode())
			DrawArrows(owner.GetOrigin());
	}

	protected void DrawArrows(vector centre) {}

	protected void DrawArrow(vector start, vector velocity)
	{
		if (velocity.LengthSq() > 0.0001)
			Shape.CreateArrow(start, start + velocity, 0.5, ARROW_COLOR, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE);
	}
#endif
}
