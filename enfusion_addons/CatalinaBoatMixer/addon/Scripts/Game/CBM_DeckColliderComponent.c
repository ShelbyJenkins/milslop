[BaseContainerProps()]
class CBM_DeckColliderBox
{
	[Attribute("0 0 0", UIWidgets.EditBox, "Box centre in the boat's model space, in metres.")]
	vector m_vCenter;

	[Attribute("1 0.3 1", UIWidgets.EditBox, "Box width, thickness and length in metres. Keep its top just beneath the visible deck.")]
	vector m_vSize;

	[Attribute("0 0 0", UIWidgets.EditBox, "Box rotation in degrees: yaw, pitch, roll.")]
	vector m_vAngles;

	[Attribute("0", UIWidgets.CheckBox, "Also provide a separate Terrain-layer box for native wheel and skid queries where the model has no landing surface. Ground Geometry Names must cover any vehicle-layer ship parts touching this box.")]
	bool m_bGroundQueries;
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Builds solid deck boxes on the boat's physics body at startup. Fit sections in model space, leaving stairs and elevator wells open.")]
class CBM_DeckColliderComponentClass : ScriptComponentClass
{
}

class CBM_DeckColliderComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Build the configured deck colliders when Play starts.")]
	protected bool m_bEnabled;

	[Attribute(desc: "Solid sections beneath the deck. Each box moves with the boat's existing physics body.")]
	protected ref array<ref CBM_DeckColliderBox> m_aBoxes;

	[Attribute("{4D354EFA1F2688D2}Common/Materials/Game/asphalt_roof.gamemat", UIWidgets.ResourcePickerThumbnail, "Contact material for the solid deck sections.", "gamemat")]
	protected ResourceName m_sMaterial;

	[Attribute("1", UIWidgets.CheckBox, "Allow Workbench and Game Master to place characters and vehicles on these deck sections.")]
	protected bool m_bDeckPlacement;

	[Attribute("1", UIWidgets.CheckBox, "At world start, settle nearby vehicles and characters onto their deck and match the ship's motion.")]
	protected bool m_bSnapOnStart;

	[Attribute("0.75", UIWidgets.Slider, "Maximum distance above or below a deck for startup and Workbench snapping, in metres.", "0.05 2 0.05")]
	protected float m_fSnapDistance;

	[Attribute(desc: "Model collider names to treat as deck surfaces. Removes their vehicle collision layers before adding ground-query boxes, preventing contact with the ship itself.")]
	protected ref array<string> m_aGroundGeometryNames;

	protected ref array<IEntity> m_aGroundSurfaces = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		CBM_DeckPlacement.Register(this);
		// AddGeom rejects bodies after slot physics has been merged during INIT.
		BuildDeck(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	bool AllowsPlacement() { return m_bEnabled && m_bDeckPlacement; }
	bool SnapsOnStart() { return AllowsPlacement() && m_bSnapOnStart; }
	float SnapDistance() { return m_fSnapDistance; }
	array<ref CBM_DeckColliderBox> PlacementBoxes() { return m_aBoxes; }

	protected void BuildDeck(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || !m_bEnabled || !m_aBoxes || m_aBoxes.IsEmpty())
			return;

		Physics body = owner.GetPhysics();
		if (!body)
		{
			Print("CBM_DeckCollider: no physics body on " + owner.GetName(), LogLevel.ERROR);
			return;
		}

		foreach (int index, CBM_DeckColliderBox box : m_aBoxes)
		{
			if (!box || box.m_vSize[0] <= 0 || box.m_vSize[1] <= 0 || box.m_vSize[2] <= 0)
			{
				Print(string.Format("CBM_DeckCollider: invalid box %1 on %2", index, owner.GetName()), LogLevel.ERROR);
				continue;
			}

			vector frame[4];
			Math3D.AnglesToMatrix(box.m_vAngles, frame);
			// AddGeom's local frame is relative to the body's centre of mass.
			frame[3] = box.m_vCenter - body.GetCenterOfMass();
			PhysicsGeom geometry = PhysicsGeom.CreateBox(box.m_vSize);
			if (!geometry)
				continue;
			if (body.AddGeom("CBM_DeckBox" + index, geometry, frame, m_sMaterial, EPhysicsLayerDefs.Static | EPhysicsLayerDefs.FireGeometry) < 0)
			{
				geometry.Destroy();
				Print(string.Format("CBM_DeckCollider: could not attach box %1 on %2", index, owner.GetName()), LogLevel.ERROR);
				continue;
			}
		}
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || !m_bEnabled || !m_aBoxes || m_aBoxes.IsEmpty() || !owner.GetPhysics())
			return;

		PrepareGroundGeometry(owner);
		foreach (int index, CBM_DeckColliderBox box : m_aBoxes)
		{
			if (box && box.m_bGroundQueries && owner.GetPhysics().GetGeom("CBM_DeckBox" + index) >= 0)
				CreateGroundSurface(owner, box);
		}
	}

	protected void PrepareGroundGeometry(IEntity entity)
	{
		if (!m_aGroundGeometryNames || m_aGroundGeometryNames.IsEmpty())
			return;

		Physics body = entity.GetPhysics();
		if (body)
		{
			foreach (string name : m_aGroundGeometryNames)
			{
				int index = body.GetGeom(name);
				if (index < 0)
					continue;
				int layers = body.GetGeomInteractionLayer(index);
				layers = (layers & ~(EPhysicsLayerDefs.VehicleSimple | EPhysicsLayerDefs.VehicleComplex)) | EPhysicsLayerDefs.Static;
				if (body.GetNumGeoms() == 1)
					body.SetInteractionLayer(layers);
				body.SetGeomInteractionLayer(index, layers);
			}
		}
		IEntity child = entity.GetChildren();
		while (child)
		{
			PrepareGroundGeometry(child);
			child = child.GetSibling();
		}
	}

	protected void CreateGroundSurface(IEntity owner, CBM_DeckColliderBox box)
	{
		PhysicsGeom geometry = PhysicsGeom.CreateBox(box.m_vSize);
		if (!geometry)
			return;

		vector ship[4], local[4];
		owner.GetWorldTransform(ship);
		Math3D.AnglesToMatrix(box.m_vAngles, local);
		local[3] = box.m_vCenter;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixMultiply4(ship, local, params.Transform);
		IEntity surface = GetGame().SpawnEntity(GenericEntity, owner.GetWorld(), params);
		if (!surface)
		{
			geometry.Destroy();
			return;
		}

		// Suspension queries require a separate body. Terrain avoids collisions with
		// the ship's Static-layer deck; the merged box still handles rigid impacts.
		PhysicsGeomDef definitions[1];
		definitions[0] = new PhysicsGeomDef("CBM_DeckGround", geometry, m_sMaterial, EPhysicsLayerDefs.Terrain);
		if (!Physics.CreateStaticEx(surface, definitions))
		{
			geometry.Destroy();
			SCR_EntityHelper.DeleteEntityAndChildren(surface);
			Print("CBM_DeckCollider: could not create ground surface on " + owner.GetName(), LogLevel.ERROR);
			return;
		}
		owner.AddChild(surface, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
		surface.SetFlags(EntityFlags.TRACEABLE | EntityFlags.UPDATE_LINK);
		surface.Update();
		m_aGroundSurfaces.Insert(surface);
	}

	override void OnDelete(IEntity owner)
	{
		CBM_DeckPlacement.Unregister(this);
		foreach (IEntity surface : m_aGroundSurfaces)
		{
			if (surface && !surface.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(surface);
		}
		super.OnDelete(owner);
	}
}
