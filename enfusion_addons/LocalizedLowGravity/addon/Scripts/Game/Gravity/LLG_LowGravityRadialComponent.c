[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Carries bodies in this entity's low-gravity zone straight out from, or in toward, the entity's position.")]
class LLG_LowGravityRadialComponentClass : LLG_LowGravityFlowComponentClass {}

class LLG_LowGravityRadialComponent : LLG_LowGravityFlowComponent
{
	[Attribute("3", UIWidgets.EditBox, "Speed away from the entity's position, m/s. Negative pulls bodies in, with the flow weakening near the centre. Faster bodies coast through.", "-50 50 0.1", category: "Flow")]
	protected float m_fSpeed;

	override vector TargetVelocity(vector position)
	{
		vector outward = position - GetOwner().GetOrigin();
		outward[1] = 0;
		float distance = outward.Length();
		if (distance < 0.001)
			return vector.Zero;
		float speed = m_fSpeed;
		// Taper inward flow to zero at the centre without braking the body.
		if (speed < 0)
			speed = -Math.Min(-speed, Math.Sqrt(2 * m_fAcceleration * distance));
		return outward * (speed / distance);
	}

#ifdef WORKBENCH
	override protected void DrawArrows(vector centre)
	{
		for (int index = 0; index < 8; index++)
		{
			float angle = index * Math.PI2 / 8;
			vector direction = Vector(Math.Sin(angle), 0, Math.Cos(angle));
			vector start = centre + direction * 2;
			if (m_fSpeed < 0)
				start = centre + direction * (2 - m_fSpeed);
			DrawArrow(start, direction * m_fSpeed);
		}
	}
#endif
}
