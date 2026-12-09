[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Low-gravity sphere centred on its entity. Entity scale does not resize it.")]
class LLG_LowGravitySphereComponentClass : LLG_LowGravityZoneComponentClass {}

class LLG_LowGravitySphereComponent : LLG_LowGravityZoneComponent
{
	[Attribute("15", UIWidgets.EditBox, "Radius of the zone's edge, metres.", "0.5 1000 0.1", category: "Low Gravity")]
	protected float m_fRadius;

	override float Depth(vector position)
	{
		return m_fRadius - vector.Distance(GetOwner().GetOrigin(), position);
	}

	override protected void GetBounds(out vector minimum, out vector maximum, float padding = 0)
	{
		float radius = m_fRadius + padding;
		vector reach = Vector(radius, radius, radius);
		minimum = GetOwner().GetOrigin() - reach;
		maximum = GetOwner().GetOrigin() + reach;
	}

#ifdef WORKBENCH
	override protected void DrawPreview(IEntity owner, int startColor, int liftoffColor)
	{
		ShapeFlags flags = ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		Shape.CreateSphere(startColor, flags, owner.GetOrigin(), m_fRadius);
		if (m_fRadius > m_fBlendDistance)
			Shape.CreateSphere(liftoffColor, flags, owner.GetOrigin(), m_fRadius - m_fBlendDistance);
	}
#endif
}
