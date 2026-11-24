[BaseContainerProps()]
class BB_HitBox
{
	[Attribute("0 0 0", UIWidgets.EditBox, "Box centre in model space, in metres.")]
	vector m_vCenter;

	[Attribute("0.1 0.1 0.1", UIWidgets.EditBox, "Box size along model x, y and z, in metres.")]
	vector m_vSize;
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Fitting hit boxes, merged into a dynamic parent's body or trace-only without one. Hidden fittings keep interaction traces; unbound fittings disable all traces.")]
class BB_FittingHitBoxesComponentClass : ScriptComponentClass
{
}

//! Keep this entity unscaled.
class BB_FittingHitBoxesComponent : ScriptComponent
{
	[Attribute(desc: "Boxes in this entity's model space, approximating the fitting's visible hardware.", category: "Hit Boxes")]
	protected ref array<ref BB_HitBox> m_aBoxes;

	[Attribute("0 0 0", UIWidgets.EditBox, "Blast measurement point in model space for the merged hit body. A fitting with its mesh on a child is measured from that mesh's bounds instead.", category: "Hit Boxes")]
	protected vector m_vBlastPoint;

	[Attribute("1", UIWidgets.CheckBox, "On a dynamic parent, shown boxes also carry characters and AI. Vehicle hulls, wheels and ropes pass through this solid layer.", category: "Hit Boxes")]
	protected bool m_bSolid;

	static const ResourceName METAL = "{CE9253778DD8FBDE}Common/Materials/Game/metal.gamemat";
	static const float BODY_MASS = 1;

	protected int m_iLayer;
	protected bool m_bMerged;
	protected bool m_bBuilt;
	protected int m_iWantedLayer = EPhysicsLayerPresets.InteractionFireGeo;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || !m_aBoxes || m_aBoxes.IsEmpty())
			return;

		if (owner.GetPhysics())
		{
			Print("BB_FittingHitBoxesComponent: " + owner.GetName() + " already has a physics body", LogLevel.ERROR);
			return;
		}

		IEntity parent = owner.GetParent();
		Physics parentBody;
		if (parent)
			parentBody = parent.GetPhysics();
		m_bMerged = parentBody && parentBody.IsDynamic();
		int mask = LayerMask(m_iWantedLayer);
		PhysicsGeomDef first[1];
		first[0] = new PhysicsGeomDef("BB_Hit0", PhysicsGeom.CreateBox(m_aBoxes[0].m_vSize), METAL, mask);
		first[0].Frame[3] = m_aBoxes[0].m_vCenter;
		Physics physics;
		if (m_bMerged)
			physics = Physics.CreateDynamicEx(owner, m_vBlastPoint, BODY_MASS, first);
		if (!physics)
		{
			m_bMerged = false;
			mask = LayerMask(m_iWantedLayer);
			first[0].LayerMask = mask;
			physics = Physics.CreateGhostEx(owner, first);
		}
		if (!physics)
		{
			Print("BB_FittingHitBoxesComponent: could not create the hit body of " + owner.GetName(), LogLevel.ERROR);
			return;
		}

		for (int index = 1; index < m_aBoxes.Count(); index++)
		{
			vector frame[4];
			Math3D.MatrixIdentity4(frame);
			// AddGeom uses the body's centre of mass, not the entity origin.
			frame[3] = m_aBoxes[index].m_vCenter - physics.GetCenterOfMass();
			physics.AddGeom("BB_Hit" + index, PhysicsGeom.CreateBox(m_aBoxes[index].m_vSize), frame, METAL, mask);
		}

		if (m_bMerged)
		{
			// Only AddChild merges physics; AUTO_TRANSFORM keeps the child following its parent.
			parent.RemoveChild(owner, true);
			parent.AddChild(owner, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM | EAddChildFlags.MERGE_PHYSICS);
		}
		m_iLayer = m_iWantedLayer;
		m_bBuilt = true;
	}

	void RemoveBoxes()
	{
		SetLayer(0);
	}

	void SetStopsBullets(bool stopsBullets)
	{
		int layer = EPhysicsLayerPresets.Interaction;
		if (stopsBullets)
			layer = EPhysicsLayerPresets.InteractionFireGeo;
		SetLayer(layer);
	}

	protected int LayerMask(int layer)
	{
		if (m_bMerged && m_bSolid && layer == EPhysicsLayerPresets.InteractionFireGeo)
			return layer | EPhysicsLayerDefs.Vehicle;
		return layer;
	}

	protected void SetLayer(int layer)
	{
		// Fitting initialization can request a state before these boxes are built.
		m_iWantedLayer = layer;
		if (!m_bBuilt || layer == m_iLayer)
			return;

		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted())
			return;
		if (m_bMerged)
		{
			// A merged child's body can outlive its parent during world teardown.
			IEntity parent = owner.GetParent();
			if (!parent || parent.IsDeleted() || !parent.GetPhysics())
				return;
		}

		Physics physics = owner.GetPhysics();
		if (!physics)
			return;
		int mask = LayerMask(layer);
		for (int index = physics.GetNumGeoms() - 1; index >= 0; index--)
			physics.SetGeomInteractionLayer(index, mask);
		m_iLayer = layer;
	}
}
