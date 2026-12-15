[ComponentEditorProps(category: "GameScripted/ArmedCessna", description: "A box that bullets hit, joined to the airplane's body. The entity's own damage manager takes the hits.")]
class ACS_CessnaHitBoxComponentClass : ScriptComponentClass {}

class ACS_CessnaHitBoxComponent : ScriptComponent
{
	[Attribute("0.2 0.2 0.2", UIWidgets.Coords, "Size of the box centred on this entity, in metres.")]
	protected vector m_vSize;

	[Attribute("{BC12BF6AC97F2458}Common/Materials/Game/Metal/metal_2mm.gamemat", UIWidgets.ResourceNamePicker, "Material bullets meet. A thin one lets them carry on through the box.", "gamemat")]
	protected ResourceName m_sMaterial;

	// The entity the box belongs to; once joined, the box itself hangs from the airplane.
	protected IEntity m_MountedOn;

	// A box hanging from its airplane, or one not yet moved from under the entity it belongs to.
	static ACS_CessnaHitBoxComponent Find(notnull IEntity mountedOn)
	{
		array<IEntity> parents = {mountedOn, mountedOn.GetRootParent()};
		foreach (IEntity parent : parents)
		{
			IEntity child = parent.GetChildren();
			while (child)
			{
				ACS_CessnaHitBoxComponent box = ACS_CessnaHitBoxComponent.Cast(child.FindComponent(ACS_CessnaHitBoxComponent));
				if (box && (box.m_MountedOn == mountedOn || (!box.m_MountedOn && parent == mountedOn)))
					return box;
				child = child.GetSibling();
			}
		}
		return null;
	}

	SCR_HitZone GetHitZone()
	{
		DamageManagerComponent damage = DamageManagerComponent.Cast(GetOwner().FindComponent(DamageManagerComponent));
		if (!damage)
			return null;
		return SCR_HitZone.Cast(damage.GetDefaultHitZone());
	}

	bool IsDestroyed()
	{
		HitZone zone = GetHitZone();
		return zone && zone.GetDamageState() == EDamageState.DESTROYED;
	}

	// Only the server applies bullet damage, and replication carries its
	// re-parenting to clients, so clients leave their boxes alone.
	override void OnPostInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode(owner) && !Replication.IsClient())
			SetEventMask(owner, EntityEvent.FRAME);
	}

	// Wait for the native slots to attach and the airplane to build its body.
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		Vehicle root = Vehicle.Cast(owner.GetRootParent());
		if (!root || !root.GetPhysics())
			return;
		ClearEventMask(owner, EntityEvent.FRAME);

		m_MountedOn = owner.GetParent();
		m_MountedOn.RemoveChild(owner, true);
		ref PhysicsGeomDef geoms[] = {new PhysicsGeomDef("", PhysicsGeom.CreateBox(m_vSize), m_sMaterial, EPhysicsLayerPresets.FireGeo)};
		Physics.CreateDynamicEx(owner, vector.Zero, 1, geoms);
		root.AddChild(owner, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM | EAddChildFlags.MERGE_PHYSICS);
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	// The box has no mesh, so draw it only when selected directly.
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		WorldEditorAPI api = GenericEntity.Cast(owner)._WB_GetEditorAPI();
		if (!api || !api.IsEntitySelectedAsMain(api.EntityToSource(owner)))
			return;

		vector transform[4];
		owner.GetWorldTransform(transform);
		Shape box = Shape.Create(ShapeType.BBOX, Color.ORANGE, ShapeFlags.ONCE | ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER, m_vSize * -0.5, m_vSize * 0.5);
		box.SetMatrix(transform);
	}
#endif
}
