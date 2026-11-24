[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Projectile/interaction hit box and invisible blast-query bounds for an anchor fitting without a model. Follows the deployment point without adding mass or physical contacts to the boat. Configure its size and centre around the cable exit.")]
class PM_AnchorHitboxComponentClass : ScriptComponentClass {}

class PM_AnchorHitboxComponent : ScriptComponent
{
	[Attribute("0.5 0.5 0.5", UIWidgets.EditBox, "Size of the fitting's projectile and interaction hit box in metres. Keep every axis positive.", category: "Anchor hit box")]
	protected vector m_vSize;

	[Attribute("0 0 0", UIWidgets.EditBox, "Centre of the hit box relative to the deployment point, in metres.", category: "Anchor hit box")]
	protected vector m_vCenter;
	protected ref Resource m_BlastBounds;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;
		if (m_vSize[0] <= 0 || m_vSize[1] <= 0 || m_vSize[2] <= 0)
			return;
		BuildBlastBounds(owner);
		if (owner.GetPhysics())
			return;
		PhysicsGeomDef boxes[1];
		boxes[0] = new PhysicsGeomDef("PM_AnchorFitting", PhysicsGeom.CreateBox(m_vSize), "{CE9253778DD8FBDE}Common/Materials/Game/metal.gamemat", EPhysicsLayerPresets.InteractionFireGeo);
		Math3D.MatrixIdentity4(boxes[0].Frame);
		boxes[0].Frame[3] = m_vCenter;
		if (!Physics.CreateGhostEx(owner, boxes))
			Print("PM_AnchorHitboxComponent: could not create anchor fitting hit box", LogLevel.ERROR);
	}

	//! Native area damage needs model bounds even when projectile traces hit the ghost.
	//! Degenerate triangles retain those bounds without drawing if slot attachment restores visibility.
	protected void BuildBlastBounds(IEntity owner)
	{
		if (owner.GetVObject())
			return;
		int vertexCounts[] = {8};
		int indexCounts[] = {24};
		string materials[] = {"{AEC5E40646CBFD3F}Materials/PM_CableSocket_S3.emat"};
		m_BlastBounds = MeshObject.Create(1, vertexCounts, indexCounts, materials, 0);
		if (!m_BlastBounds || !m_BlastBounds.IsValid())
		{
			Print("PM_AnchorHitboxComponent: could not create anchor blast bounds", LogLevel.ERROR);
			return;
		}
		MeshObject mesh = m_BlastBounds.GetResource().ToMeshObject();
		vector corners[] = {"-0.5 -0.5 -0.5", "0.5 -0.5 -0.5", "0.5 0.5 -0.5", "-0.5 0.5 -0.5", "-0.5 -0.5 0.5", "0.5 -0.5 0.5", "0.5 0.5 0.5", "-0.5 0.5 0.5"};
		vector vertices[8];
		float uv[16];
		int indices[] = {0,0,0, 1,1,1, 2,2,2, 3,3,3, 4,4,4, 5,5,5, 6,6,6, 7,7,7};
		for (int i = 0; i < 8; i++)
			vertices[i] = m_vCenter + Vector(corners[i][0] * m_vSize[0], corners[i][1] * m_vSize[1], corners[i][2] * m_vSize[2]);
		mesh.UpdateVerts(0, vertices, uv);
		mesh.UpdateIndices(0, indices);
		owner.SetObject(mesh, "");
		owner.ClearFlags(EntityFlags.VISIBLE);
	}
}
