// Test-only native physics experiment. Throws run against the production
// tiled wall mesh on the authored wall planes.
// No raycast result is accepted as evidence that a moving body was blocked.

class RV_CurtainCollisionProbeClass : GenericEntityClass
{
}

class RV_CurtainCollisionProbe : GenericEntity
{
	ref array<IEntity> Walls = {};
	vector Aim;
	vector Direction;
	float MaximumTravel = -1000000;
	int PhysicsSteps;
	int WallContacts;
	bool ForeignContact;

	void RV_CurtainCollisionProbe(IEntitySource src, IEntity parent)
	{
		SetFlags(EntityFlags.ACTIVE | EntityFlags.TRACEABLE);
		SetEventMask(EntityEvent.CONTACT | EntityEvent.POSTSIMULATE);
	}

	void SamplePosition()
	{
		Physics body = GetPhysics();
		if (!body)
			return;
		vector transform[4];
		body.GetDirectWorldTransform(transform);
		MaximumTravel = Math.Max(MaximumTravel, vector.Dot(transform[3] - Aim, Direction));
	}

	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		PhysicsSteps++;
		SamplePosition();
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (other && Walls.Find(other) >= 0)
			WallContacts++;
		else
			ForeignContact = true;
		SamplePosition();
	}
}

class RV_CurtainCollisionAim
{
	vector Centre;
	vector Outward;
}

// Keep the controller in a separate component: inheriting the production
// builder's fixed native buffers leaves no room for added instance fields.
class RV_CurtainCollisionFixtureComponentClass : RV_BoundaryCurtainComponentClass
{
}

class RV_CurtainCollisionFixtureComponent : RV_BoundaryCurtainComponent
{
	override protected void OnPostInit(IEntity owner)
	{
		// This fixture has no provider or production startup lifecycle.
		m_Owner = owner;
	}

	RV_BoundaryCurtainGeneration BuildValidationWall(RV_CurtainWallMeshLayout layout, bool withCollision)
	{
		DestroyCurtainGeneration(m_ActiveGeneration);
		m_ActiveGeneration = new RV_BoundaryCurtainGeneration();
		int layers = 0;
		if (withCollision)
			layers = EPhysicsLayerDefs.Static | EPhysicsLayerDefs.FireGeometry;
		if (!BuildWallSurfaces(m_ActiveGeneration, m_Owner.GetWorld(), layout, "validation_outer",
			RV_VARIANT_1_CURTAIN_MATERIAL, ARGB(255, 180, 180, 180), false, true, true, layers))
			return null;
		return m_ActiveGeneration;
	}

	override protected bool BuildWallChunkGeometry(IEntity surface, notnull RV_CurtainWallMeshLayout layout,
		int firstSpan, int endSpan, int firstRow, int endRow, out int vertexCount, out int indexCount,
		bool quarterTurnTextureCoordinates = false, bool rainbowTextureCoordinates = false)
	{
		if (!super.BuildWallChunkGeometry(surface, layout, firstSpan, endSpan, firstRow, endRow, vertexCount, indexCount,
			quarterTurnTextureCoordinates, rainbowTextureCoordinates))
			return false;
		RV_CurtainCollisionValidationComponent controller = RV_CurtainCollisionValidationComponent.Cast(
			m_Owner.FindComponent(RV_CurtainCollisionValidationComponent));
		if (controller)
			controller.RecordChunkBoundaries(layout, firstSpan, firstRow);
		RV_CurtainGameplayValidationComponent gameplay = RV_CurtainGameplayValidationComponent.Cast(
			m_Owner.FindComponent(RV_CurtainGameplayValidationComponent));
		if (gameplay)
			gameplay.RecordChunkBoundary(layout, firstSpan, firstRow);
		return true;
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Throws real physics spheres at a large production curtain, including chunk joins. Runs only in its validation world.")]
class RV_CurtainCollisionValidationComponentClass : ScriptComponentClass
{
}

class RV_CurtainCollisionValidationComponent : ScriptComponent
{
	protected static const ResourceName SPHERE_MATERIAL = "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat";
	[Attribute("96", UIWidgets.EditBox, "Number of wall throws, excluding two free-flight controls.", "8 10000 1", category: "Collision validation")]
	protected int m_iThrows;
	[Attribute("12345", UIWidgets.EditBox, "Repeatable local random seed. Change it to sample different positions.", category: "Collision validation")]
	protected int m_iSeed;
	[Attribute("2048", UIWidgets.EditBox, "Side length of the square curtain in metres.", "1024 100000 1", category: "Collision validation")]
	protected float m_fWallSize;
	[Attribute("1024", UIWidgets.EditBox, "Wall height in metres. Owner Y is the bottom plane.", "1024 100000 1", category: "Collision validation")]
	protected float m_fWallHeight;
	[Attribute("0.5", UIWidgets.EditBox, "Wall thickness in metres.", "0.05 10 0.05", category: "Collision validation")]
	protected float m_fWallThickness;
	[Attribute("0.2", UIWidgets.EditBox, "Sphere radius in metres.", "0.05 1 0.05", category: "Collision validation")]
	protected float m_fBallRadius;
	[Attribute("10", UIWidgets.EditBox, "Minimum launch speed in metres per second.", "1 100 1", category: "Collision validation")]
	protected float m_fMinimumSpeed;
	[Attribute("30", UIWidgets.EditBox, "Maximum launch speed in metres per second.", "1 100 1", category: "Collision validation")]
	protected float m_fMaximumSpeed;
	[Attribute("0", UIWidgets.CheckBox, "Enable continuous collision detection on the thrown sphere. Logged with every run; off by default.", category: "Collision validation")]
	protected bool m_bProbeCCD;

	protected IEntity m_Owner;
	protected ref Resource m_SphereMaterial;
	protected ref RV_BoundaryCurtainGeneration m_TestGeneration;
	protected ref array<ref RV_CurtainCollisionAim> m_aChunkEnds = {};
	protected ref array<float> m_aHeightJoins = {};
	protected ref RandomGenerator m_TestRandom = new RandomGenerator();
	protected RV_CurtainCollisionProbe m_Probe;
	protected ref Shape m_BallShape;
	protected ref Shape m_AimShape;
	protected ref array<ref Shape> m_aFailureMarkers = {};
	protected float m_fClock;
	protected float m_fDeadline;
	protected float m_fShotSpeed;
	protected vector m_vAim;
	protected vector m_vDirection;
	protected string m_sSampleKind;
	protected int m_iShot = -1;
	protected int m_iPassed;
	protected int m_iCrossed;
	protected int m_iInconclusive;
	protected int m_iControlsPassed;
	protected bool m_bStarted;
	protected bool m_bFinished;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || m_bFinished)
			return;
		m_fClock += timeSlice;
		if (!m_bStarted)
		{
			if (m_fClock < 1)
				return;
			m_bStarted = true;
			if (!BuildFixture())
			{
				AbortRun("fixture_setup");
				return;
			}
			LaunchNext();
			return;
		}
		if (!m_Probe || m_Probe.IsDeleted() || !m_Probe.GetPhysics())
		{
			AbortRun("probe_missing");
			return;
		}

		m_Probe.SamplePosition();
		vector transform[4];
		m_Probe.GetPhysics().GetDirectWorldTransform(transform);
		if (m_BallShape)
			m_BallShape.SetMatrix(transform);
		// Remember every physics-step maximum, even if a later step bounced back.
		bool crossed = m_Probe.MaximumTravel > m_fWallThickness * 0.5 + m_fBallRadius + 0.02;
		if (crossed || m_fClock >= m_fDeadline)
			FinishShot(crossed, transform[3]);
	}

	protected bool BuildFixture()
	{
		if (m_iThrows < 8 || m_iThrows > 10000 || m_fWallSize < 1024 || m_fWallSize > 100000
			|| m_fWallHeight < 1024 || m_fWallHeight > 100000
			|| m_fWallThickness < 0.05 || m_fWallThickness > 10
			|| m_fBallRadius < 0.05 || m_fBallRadius > 1 || m_fMinimumSpeed < 1
			|| m_fMaximumSpeed < m_fMinimumSpeed || m_fMaximumSpeed > 100)
			return false;

		vector centre = m_Owner.GetOrigin();
		float half = m_fWallSize * 0.5;
		array<vector> loop = {};
		loop.Insert(centre + Vector(-half, 0, -half));
		loop.Insert(centre + Vector(half, 0, -half));
		loop.Insert(centre + Vector(half, 0, half));
		loop.Insert(centre + Vector(-half, 0, half));
		array<vector> corners = {};
		if (!RV_BoundaryCurtainGeometry.BuildWallVertices(loop, centre[1] + m_fWallHeight,
			centre[1], m_fWallThickness, corners))
			return false;
		RV_CurtainWallMeshLayout layout = new RV_CurtainWallMeshLayout();
		layout.Build(corners, loop, centre[1] + m_fWallHeight, centre[1]);
		RV_CurtainCollisionFixtureComponent builder = RV_CurtainCollisionFixtureComponent.Cast(
			m_Owner.FindComponent(RV_CurtainCollisionFixtureComponent));
		if (!builder)
			return false;
		m_aChunkEnds.Clear();
		m_aHeightJoins.Clear();
		m_TestGeneration = builder.BuildValidationWall(layout, true);
		m_SphereMaterial = Resource.Load(SPHERE_MATERIAL);
		if (!m_TestGeneration || !m_SphereMaterial || !m_SphereMaterial.IsValid())
			return false;
		if (m_aChunkEnds.IsEmpty() || m_aHeightJoins.IsEmpty())
			return false;
		m_TestRandom.SetSeed(m_iSeed);
		PrintFormat("RV_COLLISION_TEST event=start seed=%1 throws=%2 size=%3 height=%4 thickness=%5 radius=%6 ccd=%7",
			m_iSeed, m_iThrows, m_fWallSize, m_fWallHeight, m_fWallThickness, m_fBallRadius, m_bProbeCCD);
		PrintFormat("RV_COLLISION_TEST event=fixture chunks=%1 chunkEnds=%2 heightJoins=%3 origin=%4",
			m_TestGeneration.WallChunks.Count(), m_aChunkEnds.Count(), m_aHeightJoins.Count(), centre);
		return true;
	}

	// Observe the actual partition supplied by the production builder. Do not
	// reproduce its chunk-size/capacity calculation in the test.
	void RecordChunkBoundaries(notnull RV_CurtainWallMeshLayout layout, int firstSpan, int firstRow)
	{
		if (firstSpan == 0 && firstRow > 0)
			m_aHeightJoins.Insert(layout.Heights[firstRow]);
		if (firstRow != 0 || firstSpan == 0)
			return;

		vector point = (layout.InnerSkin[firstSpan] + layout.OuterSkin[firstSpan]) * 0.5;
		vector local = point - m_Owner.GetOrigin();
		float half = m_fWallSize * 0.5;
		float margin = Math.Max(4, m_fWallThickness * 0.5 + m_fBallRadius + 1);
		RV_CurtainCollisionAim aim = new RV_CurtainCollisionAim();
		// Use the independently authored rectangle for the plane and normal;
		// skip corner miters so a throw cannot accidentally go around an edge.
		if (Math.AbsFloat(local[0]) < half - margin && Math.AbsFloat(Math.AbsFloat(local[2]) - half) < 0.02)
		{
			aim.Outward = Vector(0, 0, 1);
			if (local[2] < 0)
				aim.Outward = Vector(0, 0, -1);
		}
		else if (Math.AbsFloat(local[2]) < half - margin && Math.AbsFloat(Math.AbsFloat(local[0]) - half) < 0.02)
		{
			aim.Outward = Vector(1, 0, 0);
			if (local[0] < 0)
				aim.Outward = Vector(-1, 0, 0);
		}
		else
			return;
		aim.Centre = point;
		m_aChunkEnds.Insert(aim);
	}

	protected void SelectAim()
	{
		vector centre = m_Owner.GetOrigin();
		float half = m_fWallSize * 0.5;
		float margin = Math.Max(4, m_fWallThickness * 0.5 + m_fBallRadius + 1);
		float along = m_TestRandom.RandFloatXY(-half + margin, half - margin);
		int edge = m_TestRandom.RandInt(0, 4);
		vector outward;
		if (edge == 0)
		{
			m_vAim = centre + Vector(along, 0, -half);
			outward = Vector(0, 0, -1);
		}
		else if (edge == 1)
		{
			m_vAim = centre + Vector(half, 0, along);
			outward = Vector(1, 0, 0);
		}
		else if (edge == 2)
		{
			m_vAim = centre + Vector(along, 0, half);
			outward = Vector(0, 0, 1);
		}
		else
		{
			m_vAim = centre + Vector(-half, 0, along);
			outward = Vector(-1, 0, 0);
		}

		int pair = m_iShot / 2;
		int kind = pair % 4;
		m_sSampleKind = "face";
		int cycle = m_iShot / 8;
		int offsetIndex = cycle % 3;
		float jitter = (offsetIndex - 1) * 0.05;
		if (kind == 1 || kind == 3)
		{
			RV_CurtainCollisionAim seam = m_aChunkEnds[m_TestRandom.RandInt(0, m_aChunkEnds.Count())];
			outward = seam.Outward;
			m_vAim = seam.Centre + Vector(outward[2], 0, -outward[0]) * jitter;
			m_sSampleKind = "chunk_end";
		}
		m_vAim[1] = centre[1] + m_TestRandom.RandFloatXY(4, m_fWallHeight - 4);
		if (kind == 2 || kind == 3)
		{
			m_vAim[1] = m_aHeightJoins[m_TestRandom.RandInt(0, m_aHeightJoins.Count())] + jitter;
			m_sSampleKind = "height_join";
			if (kind == 3)
				m_sSampleKind = "join_crossing";
		}
		m_vDirection = outward;
		if (m_iShot % 2 == 1)
			m_vDirection = -outward;
		if (IsControl())
		{
			m_sSampleKind = "free_flight_control";
			m_vAim[1] = centre[1] + m_fWallHeight + 20;
		}
	}

	protected bool IsControl()
	{
		return m_iShot < 0 || m_iShot >= m_iThrows;
	}

	protected void LaunchNext()
	{
		SelectAim();
		m_fShotSpeed = m_TestRandom.RandFloatXY(m_fMinimumSpeed, m_fMaximumSpeed);
		float distance = m_fWallThickness * 0.5 + m_fBallRadius + 3;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = m_vAim - m_vDirection * distance;
		m_Probe = RV_CurtainCollisionProbe.Cast(GetGame().SpawnEntity(RV_CurtainCollisionProbe, m_Owner.GetWorld(), params));
		if (!m_Probe)
		{
			AbortRun("probe_spawn");
			return;
		}
		m_Probe.Aim = m_vAim;
		m_Probe.Direction = m_vDirection;
		foreach (RV_BoundaryWallChunkResources chunk : m_TestGeneration.WallChunks)
			m_Probe.Walls.Insert(chunk.Surface);
		PhysicsGeom sphere = PhysicsGeom.CreateSphere(m_fBallRadius);
		if (!sphere)
		{
			AbortRun("sphere_geometry");
			return;
		}
		PhysicsGeomDef geometries[1];
		geometries[0] = new PhysicsGeomDef("RV_ValidationSphere", sphere, SPHERE_MATERIAL, EPhysicsLayerDefs.Dynamic);
		Math3D.MatrixIdentity4(geometries[0].Frame);
		Physics body = Physics.CreateDynamicEx(m_Probe, vector.Zero, 1, geometries);
		if (!body)
		{
			sphere.Destroy();
			AbortRun("probe_physics");
			return;
		}
		body.EnableGravity(false);
		body.SetDamping(0, 0);
		if (m_bProbeCCD)
			body.EnableCCD(m_fBallRadius * 0.5, m_fBallRadius * 0.9);
		body.SetActive(ActiveState.ACTIVE);
		body.SetVelocity(m_vDirection * m_fShotSpeed);
		m_Probe.SetFlags(EntityFlags.UPDATE_LINK);
		m_Probe.Update();
		m_Probe.SamplePosition();
		m_BallShape = Shape.CreateSphere(ARGB(255, 255, 180, 0), ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME, vector.Zero, m_fBallRadius);
		m_BallShape.SetMatrix(params.Transform);
		m_AimShape = Shape.CreateCross(ARGB(255, 0, 180, 255), ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER, m_vAim, 0.5);
		// Enough time to cross both skins and keep observing after first impact.
		m_fDeadline = m_fClock + (distance + m_fWallThickness * 0.5 + m_fBallRadius) / m_fShotSpeed + 0.5;
		PrintFormat("RV_COLLISION_TEST event=throw index=%1 kind=%2 aim=%3 direction=%4 speed=%5",
			m_iShot, m_sSampleKind, m_vAim, m_vDirection, m_fShotSpeed);
	}

	protected void FinishShot(bool crossed, vector position)
	{
		bool control = IsControl();
		string result = "INCONCLUSIVE";
		float travel = vector.Dot(position - m_vAim, m_vDirection);
		float contactPlane = -m_fWallThickness * 0.5 - m_fBallRadius;
		if (control)
		{
			if (crossed && m_Probe.PhysicsSteps > 0 && !m_Probe.ForeignContact && m_Probe.WallContacts == 0)
			{
				result = "CONTROL_PASS";
				m_iControlsPassed++;
			}
			else
				result = "CONTROL_FAIL";
		}
		else if (crossed)
		{
			result = "FAIL_PASSED_THROUGH";
			m_iCrossed++;
		}
		else if (m_Probe.PhysicsSteps > 0 && m_Probe.WallContacts > 0 && !m_Probe.ForeignContact
			&& m_Probe.MaximumTravel >= contactPlane - 0.1 && travel <= contactPlane + 0.05)
		{
			result = "PASS_BLOCKED";
			m_iPassed++;
		}
		else
			m_iInconclusive++;

		PrintFormat("RV_COLLISION_TEST event=result index=%1 result=%2 maxTravel=%3 contacts=%4 steps=%5 foreignContact=%6 position=%7",
			m_iShot, result, m_Probe.MaximumTravel, m_Probe.WallContacts, m_Probe.PhysicsSteps, m_Probe.ForeignContact, position);
		if (result == "FAIL_PASSED_THROUGH" || result == "INCONCLUSIVE")
			m_aFailureMarkers.Insert(Shape.CreateCross(ARGB(255, 255, 40, 40), ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER, m_vAim, 2));
		DeleteProbe();
		if (result == "CONTROL_FAIL")
		{
			AbortRun("free_flight_control");
			return;
		}
		m_iShot++;
		if (m_iShot > m_iThrows)
		{
			string status = "FAIL";
			if (m_iPassed == m_iThrows && m_iControlsPassed == 2)
				status = "PASS";
			PrintFormat("RV_COLLISION_TEST event=complete status=%1 seed=%2 passed=%3 crossed=%4 inconclusive=%5 controls=%6 requested=%7",
				status, m_iSeed, m_iPassed, m_iCrossed, m_iInconclusive, m_iControlsPassed, m_iThrows);
			m_bFinished = true;
			return;
		}
		LaunchNext();
	}

	protected void DeleteProbe()
	{
		m_BallShape = null;
		m_AimShape = null;
		if (m_Probe && !m_Probe.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(m_Probe);
		m_Probe = null;
	}

	protected void AbortRun(string reason)
	{
		m_bFinished = true;
		DeleteProbe();
		PrintFormat("RV_COLLISION_TEST event=complete status=ERROR reason=%1 seed=%2 index=%3 passed=%4 crossed=%5 inconclusive=%6",
			reason, m_iSeed, m_iShot, m_iPassed, m_iCrossed, m_iInconclusive, level: LogLevel.ERROR);
	}

	override void OnDelete(IEntity owner)
	{
		DeleteProbe();
		m_aFailureMarkers.Clear();
		// The fixture builder owns wall teardown through its production lifecycle.
		m_TestGeneration = null;
		m_SphereMaterial = null;
		m_Owner = null;
		super.OnDelete(owner);
	}
}
