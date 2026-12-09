[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Projectile and interaction geometry for the T1 mooring mount. On a dynamic parent its hit body is merged for blast damage, with separate Prop boxes that carry characters.")]
class BB_MooringMountDamageComponentClass : ScriptComponentClass {}

//! Geometry is eye-local (+X outboard, +Y up). Scripted collider names do not resolve in
//! hit-zone lists, so PM_FittingDamageManagerComponent redirects default-zone hits.
class BB_MooringMountDamageComponent : ScriptComponent
{
	protected ref array<ref PhysicsGeomDef> m_Geometries = {};
	static const ResourceName METAL = "{CE9253778DD8FBDE}Common/Materials/Game/metal.gamemat";
	//! Blast measurement point above the upper chords and inboard, clear of the hull.
	static const vector HIT_CENTRE_OF_MASS = "-1.6 0.3 0";
	//! Added to the parent's mass by the merge.
	static const float HIT_MASS = 1;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		BuildGeometry(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	protected void AddBox(string name, vector center, vector size)
	{
		PhysicsGeomDef geometry = new PhysicsGeomDef(name, PhysicsGeom.CreateBox(size), METAL, EPhysicsLayerPresets.InteractionFireGeo);
		Math3D.MatrixIdentity4(geometry.Frame);
		geometry.Frame[3] = center;
		m_Geometries.Insert(geometry);
	}

	protected void AddBeam(string name, vector a, vector b, float width, float height)
	{
		vector direction = b - a;
		float length = direction.Length();
		direction.Normalize();
		PhysicsGeomDef geometry = new PhysicsGeomDef(name, PhysicsGeom.CreateBox(Vector(width, height, length)), METAL, EPhysicsLayerPresets.InteractionFireGeo);
		vector right = Vector(direction[2], 0, -direction[0]);
		right.Normalize();
		geometry.Frame[0] = right;
		geometry.Frame[1] = Vector(direction[1] * right[2], direction[2] * right[0] - direction[0] * right[2], -direction[1] * right[0]);
		geometry.Frame[2] = direction;
		geometry.Frame[3] = (a + b) * 0.5;
		m_Geometries.Insert(geometry);
	}

	protected void AddGusset(string name, float z)
	{
		vector vertices[] = {
			Vector(-1.15, -0.139, z - 0.014), Vector(-0.19, -0.021, z - 0.014), Vector(-0.51, -1.324, z - 0.014),
			Vector(-1.15, -0.139, z + 0.014), Vector(-0.19, -0.021, z + 0.014), Vector(-0.51, -1.324, z + 0.014)
		};
		int indices[] = {0, 2, 1, 3, 4, 5, 0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4, 2, 0, 3, 2, 3, 5};
		PhysicsGeomDef geometry = new PhysicsGeomDef(name, PhysicsGeom.CreateTriMesh(vertices, indices, 6, 24), METAL, EPhysicsLayerPresets.InteractionFireGeo);
		Math3D.MatrixIdentity4(geometry.Frame);
		m_Geometries.Insert(geometry);
	}

	protected void BuildGeometry(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || owner.GetPhysics())
			return;
		AddBox("UpperFoot", "-2.8 -0.25 0", "0.22 0.08 2.02");
		AddBox("LowerFoot", "-1.355 -4.3 0", "0.09 0.85 1.02");
		AddBox("UpperTie", "-2.7 -0.17 0", "0.17 0.16 0.64");
		AddBox("LowerTie", "-1.22 -4.14 0", "0.18 0.16 0.67");
		AddBox("EyeNeck", "-0.26 0 0", "0.30 0.10 0.29");
		for (int side = -1; side <= 1; side += 2)
		{
			AddBeam("UpperChord" + side, Vector(-2.76, -0.2, side * 0.25), Vector(-0.17, 0, side * 0.12), 0.15, 0.18);
			AddBeam("LowerStrut" + side, Vector(-1.29, -4.23, side * 0.25), Vector(-0.18, -0.1, side * 0.12), 0.14, 0.19);
			AddGusset("Gusset" + side, side * 0.105);
		}
		// Sixteen short segments preserve the eye's open bore for bullet traces.
		for (int segment = 0; segment < 16; segment++)
		{
			float angle = segment * Math.PI2 / 16;
			vector radial = Vector(Math.Cos(angle), 0, Math.Sin(angle));
			PhysicsGeomDef eye = new PhysicsGeomDef("Eye" + segment, PhysicsGeom.CreateBox("0.123 0.11 0.061"), METAL, EPhysicsLayerPresets.InteractionFireGeo);
			eye.Frame[0] = radial;
			eye.Frame[1] = "0 1 0";
			eye.Frame[2] = Vector(-radial[2], 0, radial[0]);
			eye.Frame[3] = radial * 0.1535;
			m_Geometries.Insert(eye);
		}

		// Every mount must add its solid boxes before any fitting merges during INIT.
		IEntity parent = owner.GetParent();
		if (parent && parent.GetPhysics() && parent.GetPhysics().IsDynamic())
			AddSolidBoxes(owner, parent.GetPhysics());
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || owner.GetPhysics() || m_Geometries.IsEmpty())
			return;

		PhysicsGeomDef definitions[27];
		foreach (int index, PhysicsGeomDef definition : m_Geometries)
			definitions[index] = definition;

		IEntity parent = owner.GetParent();
		Physics parentBody;
		if (parent)
			parentBody = parent.GetPhysics();
		if (!parentBody || !parentBody.IsDynamic())
		{
			if (!Physics.CreateGhostEx(owner, definitions))
				Print("BB_MooringMountDamageComponent: could not create mount query geometry", LogLevel.ERROR);
			m_Geometries.Clear();
			return;
		}

		if (!Physics.CreateDynamicEx(owner, HIT_CENTRE_OF_MASS, HIT_MASS, definitions))
		{
			Print("BB_MooringMountDamageComponent: could not create mount hit body", LogLevel.ERROR);
			m_Geometries.Clear();
			return;
		}

		// Merging happens only as a child is attached, so the bracket is attached again in place.
		parent.RemoveChild(owner, true);
		parent.AddChild(owner, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM | EAddChildFlags.MERGE_PHYSICS);
		m_Geometries.Clear();
	}

	//! Copies every box into the parent's body in the Prop layer. The thin triangle-mesh gussets
	//! are left out: a character cannot stand on them, and the chords on either side carry it.
	protected void AddSolidBoxes(IEntity owner, Physics parentBody)
	{
		vector mountFrame[4];
		owner.GetLocalTransform(mountFrame);
		// AddGeom places a geometry relative to the centre of mass, not the model origin.
		mountFrame[3] = mountFrame[3] - parentBody.GetCenterOfMass();
		foreach (PhysicsGeomDef definition : m_Geometries)
		{
			if (definition.Name.StartsWith("Gusset"))
				continue;

			vector frame[4];
			Math3D.MatrixMultiply4(mountFrame, definition.Frame, frame);
			parentBody.AddGeom(definition.Name, definition.Geometry, frame, METAL, EPhysicsLayerPresets.Prop);
		}
	}
}
