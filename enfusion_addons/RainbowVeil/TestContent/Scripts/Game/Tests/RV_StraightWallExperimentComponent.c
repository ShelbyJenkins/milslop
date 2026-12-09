class RV_WallLiftCameraClass : SCR_CameraBaseClass {}
class RV_WallLiftCamera : SCR_CameraBase
{
	vector Focus;
	vector Inward;
	float ViewScale = 1;
	void RV_WallLiftCamera(IEntitySource src, IEntity parent)
	{
		SetFlags(EntityFlags.ACTIVE);
		SetEventMask(EntityEvent.POSTFRAME);
		SetCameraIndex(0);
		SetFOVDegree(65);
		SetNearPlane(0.1);
		SetFarPlane(500);
	}
	override protected void EOnPostFrame(IEntity owner, float timeSlice)
	{
		vector tangent = Vector(Inward[2], 0, -Inward[0]);
		vector eye = Focus + (tangent * 27 + Inward * 20 + vector.Up * 12) * ViewScale;
		vector transform[4];
		Math3D.DirectionAndUpMatrix((Focus - eye).Normalized(), vector.Up, transform);
		transform[3] = eye;
		SetWorldTransform(transform);
		CameraManager manager = GetGame().GetCameraManager();
		if (manager && manager.CurrentCamera() != this) manager.SetCamera(this);
		ApplyTransform(timeSlice);
	}
}

// Shared world setup and observation for the ball, player and vehicle trials.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing")]
class RV_StraightWallExperimentComponentClass : SCR_BaseGameModeComponentClass {}

class RV_StraightWallExperimentComponent : SCR_BaseGameModeComponent
{
	protected ref RV_OuterCurtainSettings m_FieldSettings;
	protected float m_fGravityStartDistance;
	protected float m_fLiftoffDistance;
	protected static const ResourceName TEST_MATERIAL = "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat";
	protected ref Resource m_Material;
	protected IEntity m_Runway;
	protected ref Resource m_RunwayMesh;
	protected ref Shape m_RunwayVisual;
	protected ref array<ref Shape> m_Markers = {};
	protected ref DebugTextScreenSpace m_Label;
	protected RV_WallLiftCamera m_Camera;
	protected RV_PlayZoneComponent m_Provider;
	protected RV_VeilMotionComponent m_Motion;
	protected RV_BoundaryCurtainComponent m_Curtain;
	protected ref RV_StraightWallSchedule m_Schedule;
	protected vector m_Inward;
	protected vector m_WallCentre;
	protected vector m_InitialWallCentre;
	protected float m_fWidth;
	protected float m_fClock;
	protected float m_fWallSpeed;
	protected float m_fLastReport;
	protected float m_fFocusOffset;
	protected int m_iCycle;
	protected bool m_bReady;
	protected bool m_bResetting;
	protected bool m_bSettled;
	// A closed zone's wall never moves; the subject supplies the closing speed.
	protected bool m_bStaticWall;

	protected bool UsesProductionContact() { return true; }
	protected bool UsesObserverCamera() { return true; }
	protected void BeginCycle() {}
	protected void TriggerWall() {}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		SetEventMask(GetOwner(), EntityEvent.FRAME);
		GetOwner().SetFlags(EntityFlags.ACTIVE);
		GetGame().GetCallqueue().CallLater(StartExperiment, 1500, false);
	}

	protected void Reject(string reason)
	{
		m_bReady = false;
		PrintFormat("RV_LIFT event=rejected reason=%1", reason, level: LogLevel.ERROR);
		if (!m_Label) m_Label = DebugTextScreenSpace.Create(GetOwner().GetWorld(), "", 0, 24, 24, 22, 0xFFFFFFFF, 0xCC000000);
		m_Label.SetText("Lift experiment: " + reason);
	}

	protected void StartExperiment()
	{
		m_Provider = RV_PlayZoneComponent.Cast(GetOwner().FindComponent(RV_PlayZoneComponent));
		m_Motion = RV_VeilMotionComponent.Cast(GetOwner().FindComponent(RV_VeilMotionComponent));
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(GetOwner().FindComponent(RV_RuntimeComponent));
		if (!m_Provider || !m_Motion || !runtime || !runtime.GetRuntimeEntity()) { Reject("runtime unavailable"); return; }
		m_Curtain = RV_BoundaryCurtainComponent.Cast(runtime.GetRuntimeEntity().FindComponent(RV_BoundaryCurtainComponent));
		if (!m_Curtain || !m_Provider.IsReady()) { Reject("curtain unavailable"); return; }
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(GetOwner(), m_Provider);
		m_FieldSettings = configuration.GetOuterCurtainSettings();
		m_fGravityStartDistance = m_FieldSettings.m_fGravityStartDistance;
		m_fLiftoffDistance = m_FieldSettings.m_fLiftoffDistance;
		m_fWidth = configuration.GetOuterBounds() - configuration.GetInnerCurtainPositionOffset();
		if (!m_FieldSettings.IsLiftValid(m_Provider.GetZoneShape(), m_fWidth)) { Reject("invalid Settings > Curtain lift field"); return; }
		if (configuration.GetOuterCurtainCollisionEnabled() != UsesProductionContact())
		{ Reject("players and vehicles require outer contact; balls require it disabled"); return; }
		if (UsesProductionContact() && !m_FieldSettings.m_bSoftContactEnabled)
		{ Reject("enable Soft Contact in Settings > Curtain"); return; }
		RV_ZoneShape shape = m_Provider.GetZoneShape();
		m_bStaticWall = !shape.HasOpenBoundary();
		if (!m_bStaticWall)
		{
			RV_CompiledVeilDescriptor descriptor = m_Provider.GetActiveVeilDescriptor();
			string failure;
			if (!RV_StraightWallPath.ResolveSchedule(descriptor, descriptor.m_Motion, m_Schedule, failure)) { Reject(failure); return; }
			if (m_Schedule.m_fLength < m_fWidth * 2) { Reject("test route must be at least twice the curtain width"); return; }
			shape.GetBoundaryInwardNormal(shape.GetCentre(), m_Inward);
			vector first, last; float bottom, top;
			if (!m_Curtain.GetStraightOuterFrame(first, last, bottom, top)) { Reject("outer curtain frame unavailable"); return; }
			m_InitialWallCentre = (first + last) * 0.5;
			m_InitialWallCentre[0] = GetOwner().GetOrigin()[0];
			m_InitialWallCentre[1] = 10;
		}
		else if (!ResolveStaticWallFrame(shape, configuration.GetOuterBounds()))
		{
			Reject("closed zone face unavailable");
			return;
		}
		if (!CreateRunway()) { Reject("runway creation failed"); return; }
		if (UsesObserverCamera())
		{
			EntitySpawnParams spawn = new EntitySpawnParams();
			spawn.TransformMode = ETransformMode.WORLD;
			Math3D.MatrixIdentity4(spawn.Transform);
			m_Camera = RV_WallLiftCamera.Cast(GetGame().SpawnEntity(RV_WallLiftCamera, GetOwner().GetWorld(), spawn));
			if (!m_Camera) { Reject("observer camera unavailable"); return; }
			m_Camera.Inward = m_Inward;
		}
		m_Label = DebugTextScreenSpace.Create(GetOwner().GetWorld(), "Lift experiment", 0, 24, 24, 21, 0xFFFFFFFF, 0xCC000000);
		BeginCycle();
	}

	// A static wall never travels, so the subject's own approach run sets the
	// runway length instead of the route.
	protected float RunwayLength()
	{
		if (m_bStaticWall) return m_fGravityStartDistance * 3;
		return m_Schedule.m_fLength;
	}

	// A closed zone has no travel line. March out of the centre along +X to the
	// authored boundary and step out by Outer Bounds: that face is the one the
	// trial approaches, and its inward normal is the field's axis there.
	protected bool ResolveStaticWallFrame(notnull RV_ZoneShape shape, float outerBounds)
	{
		vector probe = shape.GetCentre();
		float step = Math.Max(shape.GetBoundingRadius() * 0.01, 0.25);
		for (int guard = 0; guard < 4096 && shape.SignedDistance(probe) < 0; guard++)
			probe[0] = probe[0] + step;
		if (shape.SignedDistance(probe) < 0 || !shape.GetBoundaryInwardNormal(probe, m_Inward))
			return false;

		m_InitialWallCentre = probe - m_Inward * outerBounds;
		m_InitialWallCentre[1] = GetOwner().GetWorld().GetSurfaceY(m_InitialWallCentre[0], m_InitialWallCentre[2]);
		return true;
	}

	protected bool CreateRunway()
	{
		m_Material = Resource.Load(TEST_MATERIAL);
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		Math3D.DirectionAndUpMatrix(m_Inward, vector.Up, spawn.Transform);
		spawn.Transform[3] = m_InitialWallCentre + m_Inward * (RunwayLength() * 0.5);
		spawn.Transform[3] = spawn.Transform[3] - vector.Up * 0.5;
		m_Runway = GetGame().SpawnEntity(GenericEntity, GetOwner().GetWorld(), spawn);
		if (!m_Runway) return false;
		m_Runway.SetName("RV_LiftRunway");
		vector dimensions = Vector(120, 1, RunwayLength() + 120);
		// Native traces use the entity's spatial bounds as well as its collider.
		// Give the generated runway a mesh so it is queryable like an authored pier.
		vector vertices[3] = {-dimensions * 0.5, vector.Zero, dimensions * 0.5};
		float uv[6] = {0, 0, 0, 0, 0, 0};
		int vertexCounts[1] = {3};
		int indexCounts[1] = {3};
		int indices[3] = {0, 1, 2};
		ResourceName materials[1] = {"{3951E61A854EC468}Common/Materials/Glass_generic.emat"};
		m_RunwayMesh = MeshObject.Create(1, vertexCounts, indexCounts, materials, MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!m_RunwayMesh || !m_RunwayMesh.IsValid()) return false;
		MeshObject mesh = m_RunwayMesh.GetResource().ToMeshObject();
		mesh.UpdateVerts(0, vertices, uv);
		mesh.UpdateIndices(0, indices);
		m_Runway.SetObject(mesh, "");
		m_Runway.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		PhysicsGeom box = PhysicsGeom.CreateBox(dimensions);
		PhysicsGeomDef geometry[1];
		geometry[0] = new PhysicsGeomDef("LiftRunway", box, TEST_MATERIAL, EPhysicsLayerDefs.Static);
		Math3D.MatrixIdentity4(geometry[0].Frame);
		if (!Physics.CreateStaticEx(m_Runway, geometry)) { box.Destroy(); return false; }
		m_Runway.SetFlags(EntityFlags.TRACEABLE | EntityFlags.UPDATE_LINK);
		m_Runway.Update();
		vector corners[6];
		float length = dimensions[2] * 0.5;
		corners[0] = Vector(-60, 0.5, -length);
		corners[1] = Vector(60, 0.5, -length);
		corners[2] = Vector(60, 0.5, length);
		corners[3] = corners[0];
		corners[4] = corners[2];
		corners[5] = Vector(-60, 0.5, length);
		m_RunwayVisual = Shape.CreateTris(0xFF666666, ShapeFlags.VISIBLE | ShapeFlags.DOUBLESIDE, corners, 2);
		m_RunwayVisual.SetMatrix(spawn.Transform);
		return true;
	}

	protected void DrawMarker(float distance, int colour, float height)
	{
		vector tangent = Vector(m_Inward[2], 0, -m_Inward[0]);
		vector centre = m_WallCentre + m_Inward * distance + tangent * m_fFocusOffset;
		centre[1] = m_InitialWallCentre[1] + 0.02;
		m_Markers.Insert(Shape.CreateLine(colour, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER, centre - tangent * 11, centre + tangent * 11, 3));
		if (height > 0)
		{
			m_Markers.Insert(Shape.CreateLine(colour, ShapeFlags.VISIBLE, centre - tangent * 11, centre - tangent * 11 + vector.Up * height, 2));
			m_Markers.Insert(Shape.CreateLine(colour, ShapeFlags.VISIBLE, centre + tangent * 11, centre + tangent * 11 + vector.Up * height, 2));
			m_Markers.Insert(Shape.CreateLine(colour, ShapeFlags.VISIBLE, centre - tangent * 11 + vector.Up * height, centre + tangent * 11 + vector.Up * height, 2));
		}
	}

	protected bool UpdateWallFrame(float timeSlice)
	{
		if (!m_bReady || m_bResetting) return false;
		m_fClock += timeSlice;
		if (m_bStaticWall)
		{
			m_WallCentre = m_InitialWallCentre;
			m_fWallSpeed = 0;
			return true;
		}
		vector first, last; float bottom, top;
		if (!m_Curtain.GetStraightOuterFrame(first, last, bottom, top)) return false;
		m_WallCentre = m_InitialWallCentre + m_Inward * vector.Dot(first - m_InitialWallCentre, m_Inward);
		m_fWallSpeed = m_Motion.GetStraightWallSpeed();
		return true;
	}

	override void OnDelete(IEntity owner)
	{
		m_bReady = false;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(StartExperiment);
			GetGame().GetCallqueue().Remove(TriggerWall);
			GetGame().GetCallqueue().Remove(BeginCycle);
		}
		if (m_Camera) SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
		if (m_Runway) SCR_EntityHelper.DeleteEntityAndChildren(m_Runway);
		m_Markers.Clear();
		m_Label = null;
		super.OnDelete(owner);
	}
}
