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

	// Children attach to their parents after init, and the airplane builds its body
	// later still. A box under another entity waits for that entity to call Join.
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		IEntity parent = owner.GetParent();
		if (!parent)
			return;
		if (parent != owner.GetRootParent())
		{
			ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}
		if (!parent.GetPhysics())
			return;

		ClearEventMask(owner, EntityEvent.FRAME);
		vector local[4];
		owner.GetLocalTransform(local);
		Join(local);
	}

	// Bullets only reach shapes in the airplane's own body, so the box becomes part
	// of it, placed in the airplane's frame.
	void Join(vector local[4])
	{
		IEntity owner = GetOwner();
		IEntity root = owner.GetRootParent();
		// A gun's mount can join its box before the box's first frame.
		if (m_MountedOn)
			return;
		if (!root.GetPhysics())
		{
			PrintFormat("Armed Cessna hit box %1: the airplane has no body to join", owner, level: LogLevel.ERROR);
			return;
		}
		m_MountedOn = owner.GetParent();
		m_MountedOn.RemoveChild(owner);
		vector rootTransform[4];
		root.GetWorldTransform(rootTransform);
		vector transform[4];
		Math3D.MatrixMultiply4(rootTransform, local, transform);
		owner.SetWorldTransform(transform);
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
