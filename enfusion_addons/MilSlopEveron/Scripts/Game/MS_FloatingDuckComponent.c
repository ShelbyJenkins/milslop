// Decorative mesh scale is independent of the unit-scale, native float body.
// NwkPhysicsMovementComponent must only receive orthonormal rotation matrices.
[ComponentEditorProps(category: "GameScripted/Mil Slop/Decoration", description: "Free-floating decorative duck; scales its visual shell without scaling network physics")]
class MS_FloatingDuckComponentClass : ScriptComponentClass
{
}

class MS_FloatingDuckComponent : ScriptComponent
{
	// Native buoyancy keeps the unit float's origin about 1.3 m below water.
	protected static const float FLOAT_WATERLINE = 1.3;

	[Attribute("-1.4", UIWidgets.EditBox, "Waterline relative to the decorative mesh origin at scale 1.", category: "Floating duck")]
	protected float m_fWaterline;

	[RplProp(onRplName: "ApplyVisualScale")]
	protected float m_fVisualScale = 1;

	protected IEntity m_Visual;

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		// Workbench restores visibility after constructing the physics body.
		owner.ClearFlags(EntityFlags.VISIBLE, false);
	}
#endif

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!GetGame().InPlayMode())
			return;
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		RplComponent replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		bool isProxy = replication && replication.IsProxy();
		m_Visual = owner.GetChildren();
		if (!m_Visual)
			return;

		// Only the authority consumes the authored/spawned root scale. Proxies
		// receive this value separately from native movement, including on join.
		vector transform[4];
		owner.GetWorldTransform(transform);
		if (!isProxy)
			m_fVisualScale = transform[0].Length();
		owner.SetScale(1);
		owner.ClearFlags(EntityFlags.VISIBLE, false);
		Physics visualBody = m_Visual.GetPhysics();
		if (visualBody)
			visualBody.Destroy();
		ApplyVisualScale();
		if (!isProxy)
			Replication.BumpMe();
	}

	protected void ApplyVisualScale()
	{
		if (!m_Visual)
			return;
		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		for (int axis; axis < 3; axis++)
			transform[axis] = transform[axis] * m_fVisualScale;
		// Scale around the waterline, so small ducks do not drown and giant
		// ducks keep the same fraction of their body above the surface.
		transform[3] = Vector(0, FLOAT_WATERLINE - m_fWaterline * m_fVisualScale, 0);
		m_Visual.SetLocalTransform(transform);
	}
}
