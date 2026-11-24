// Focused collision check using stock gameplay prefabs. No CCD, mass, collider,
// or collision-layer overrides are applied to either moving subject.
class RV_CurtainGameplayObserverComponentClass : ScriptComponentClass
{
}

class RV_CurtainGameplayObserverComponent : ScriptComponent
{
	ref array<IEntity> Walls = {};
	vector Aim;
	vector Direction;
	float MaximumTravel = -100000;
	float MaximumSpeed;
	float SpeedBeforeContact;
	float PreviousSpeed;
	int WallContacts;
	int Samples;
	bool VehicleSubject;
	bool Measuring;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.CONTACT | EntityEvent.POSTSIMULATE | EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	vector Position(IEntity owner)
	{
		if (VehicleSubject && owner.GetPhysics())
		{
			vector transform[4];
			owner.GetPhysics().GetDirectWorldTransform(transform);
			return transform[3];
		}
		return owner.GetOrigin();
	}

	void Sample(IEntity owner)
	{
		if (!Measuring)
			return;
		Samples++;
		MaximumTravel = Math.Max(MaximumTravel, vector.Dot(Position(owner) - Aim, Direction));
		if (owner.GetPhysics())
		{
			PreviousSpeed = owner.GetPhysics().GetVelocity().Length();
			MaximumSpeed = Math.Max(MaximumSpeed, PreviousSpeed);
		}
	}

	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		Sample(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		Sample(owner);
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (!Measuring || !other || Walls.Find(other) < 0)
			return;
		if (WallContacts == 0)
			SpeedBeforeContact = PreviousSpeed;
		WallContacts++;
		Sample(owner);
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Quick stock Humvee and character check of the production tiled outer wall.")]
class RV_CurtainGameplayValidationComponentClass : ScriptComponentClass
{
}

class RV_CurtainGameplayValidationComponent : ScriptComponent
{
	protected static const ResourceName BOT_PREFAB = "{A4179C23E0D64B01}Worlds/Testing/RV_CurtainCollisionValidation/Prefabs/RV_ValidationRifleman.et";
	protected static const ResourceName VEHICLE_PREFAB = "{A4179C23E0D64B02}Worlds/Testing/RV_CurtainCollisionValidation/Prefabs/RV_ValidationHumvee.et";
	protected IEntity m_Owner;
	protected IEntity m_Subject;
	protected RV_CurtainGameplayObserverComponent m_Observer;
	protected CharacterControllerComponent m_Character;
	protected ref RV_CurtainWallMeshLayout m_Layout;
	protected ref RV_BoundaryCurtainGeneration m_Generation;
	protected float m_Clock;
	protected float m_PhaseStart;
	protected float m_InitialTravel;
	protected float m_SeamX;
	protected vector m_Aim;
	protected vector m_Direction;
	protected int m_Case;
	protected int m_Passed;
	protected int m_Crossed;
	protected int m_Inconclusive;
	protected int m_Controls;
	protected bool m_Started;
	protected bool m_Finished;
	protected bool m_Moving;
	protected bool m_ObservedSeam;
	protected bool m_WallBlocking;
	protected ref array<ref Shape> m_Markers = {};

	protected bool IsVehicle()
	{
		return m_Case >= 5;
	}

	protected bool IsControl()
	{
		return m_Case == 0 || m_Case == 5;
	}

	protected string SubjectName()
	{
		if (IsVehicle())
			return "stock_M998";
		return "stock_US_rifleman";
	}

	void RecordChunkBoundary(RV_CurtainWallMeshLayout layout, int firstSpan, int firstRow)
	{
		if (firstRow != 0 || firstSpan == 0)
			return;
		vector point = (layout.InnerSkin[firstSpan] + layout.OuterSkin[firstSpan]) * 0.5;
		if (Math.AbsFloat(point[2] - 128) < 0.01 && Math.AbsFloat(point[0] - 128) < 0.01)
		{
			m_SeamX = point[0];
			m_ObservedSeam = true;
		}
	}

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	protected bool BuildLayout()
	{
		array<vector> loop = {"-1024 -100 128", "1024 -100 128", "1024 -100 2176", "-1024 -100 2176"};
		array<vector> corners = {};
		if (!RV_BoundaryCurtainGeometry.BuildWallVertices(loop, 924, -100, 0.5, corners))
			return false;
		m_Layout = new RV_CurtainWallMeshLayout();
		m_Layout.Build(corners, loop, 924, -100);
		// Translate the first actual production chunk join onto the flat test
		// terrain. Translation leaves the 2048 x 1024 m wall geometry unchanged.
		int seam = m_Layout.FindChunkEnd(0, 600);
		float shift = 128 - (m_Layout.InnerSkin[seam][0] + m_Layout.OuterSkin[seam][0]) * 0.5;
		for (int i = 0; i < m_Layout.InnerSkin.Count(); i++)
		{
			m_Layout.InnerSkin[i] = m_Layout.InnerSkin[i] + Vector(shift, 0, 0);
			m_Layout.OuterSkin[i] = m_Layout.OuterSkin[i] + Vector(shift, 0, 0);
		}
		return true;
	}

	protected bool SetWall(bool blocking)
	{
		if (m_Generation && m_WallBlocking == blocking)
			return true;
		RV_CurtainCollisionFixtureComponent builder = RV_CurtainCollisionFixtureComponent.Cast(
			m_Owner.FindComponent(RV_CurtainCollisionFixtureComponent));
		if (!builder)
			return false;
		// A non-blocking wall is the render-only free-movement control.
		m_Generation = builder.BuildValidationWall(m_Layout, blocking);
		m_WallBlocking = blocking;
		return m_Generation && m_ObservedSeam;
	}

	protected bool StartCase()
	{
		if (!SetWall(!IsControl()))
			return false;
		int index = m_Case;
		if (IsVehicle())
			index -= 5;
		string target = "face";
		float x = m_SeamX + 24;
		if (index == 2 || index == 4)
		{
			x = m_SeamX;
			target = "chunk_join";
		}
		m_Direction = "0 0 1";
		if (index >= 3)
			m_Direction = "0 0 -1";
		m_Aim = Vector(x, m_Owner.GetWorld().GetSurfaceY(x, 128), 128);
		float distance = 8;
		ResourceName prefab = BOT_PREFAB;
		if (IsVehicle())
		{
			distance = 12;
			prefab = VEHICLE_PREFAB;
		}
		vector position = m_Aim - m_Direction * distance;
		position[1] = m_Owner.GetWorld().GetSurfaceY(position[0], position[2]) + 0.2;
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return false;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.DirectionAndUpMatrix(m_Direction, vector.Up, params.Transform);
		params.Transform[3] = position;
		m_Subject = GetGame().SpawnEntityPrefab(resource, m_Owner.GetWorld(), params);
		if (!m_Subject)
			return false;
		m_Observer = RV_CurtainGameplayObserverComponent.Cast(m_Subject.FindComponent(RV_CurtainGameplayObserverComponent));
		if (!m_Observer || !m_Subject.GetPhysics())
			return false;
		m_Observer.VehicleSubject = IsVehicle();
		m_Observer.Aim = m_Aim;
		m_Observer.Direction = m_Direction;
		foreach (RV_BoundaryWallChunkResources chunk : m_Generation.WallChunks)
			m_Observer.Walls.Insert(chunk.Surface);
		if (IsVehicle())
		{
			CarControllerComponent car = CarControllerComponent.Cast(m_Subject.FindComponent(CarControllerComponent));
			if (car)
				car.SetPersistentHandBrake(false);
		}
		else
		{
			// Bypass route planning so avoiding the wall cannot count as blocking.
			// Movement still goes through the stock character controller and physics.
			AIControlComponent ai = AIControlComponent.Cast(m_Subject.FindComponent(AIControlComponent));
			if (ai)
				ai.DeactivateAI();
			m_Character = CharacterControllerComponent.Cast(m_Subject.FindComponent(CharacterControllerComponent));
			if (!m_Character)
				return false;
		}
		m_Moving = false;
		m_PhaseStart = m_Clock;
		m_Markers.Insert(Shape.CreateCross(ARGB(255, 0, 200, 255), ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER, m_Aim + "0 1 0", 0.5));
		PrintFormat("RV_GAMEPLAY_COLLISION event=case index=%1 subject=%2 target=%3 control=%4 aim=%5 direction=%6 spawn=%7",
			m_Case, SubjectName(), target, IsControl(), m_Aim, m_Direction, position);
		return true;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || m_Finished)
			return;
		m_Clock += timeSlice;
		if (!m_Started)
		{
			if (m_Clock < 1)
				return;
			m_Started = true;
			if (!BuildLayout() || !StartCase())
				Abort("setup");
			return;
		}
		if (!m_Subject || m_Subject.IsDeleted() || !m_Observer)
		{
			Abort("subject_missing");
			return;
		}
		if (!m_Moving)
		{
			if (m_Clock - m_PhaseStart < 1)
				return;
			m_Moving = true;
			m_PhaseStart = m_Clock;
			m_InitialTravel = vector.Dot(m_Observer.Position(m_Subject) - m_Aim, m_Direction);
			m_Observer.Measuring = true;
			if (IsVehicle())
			{
				m_Subject.GetPhysics().SetActive(ActiveState.ACTIVE);
				m_Subject.GetPhysics().SetVelocity(m_Direction * 20); // One 72 km/h launch; no later pushes.
			}
		}
		if (m_Character)
			m_Character.SetMovement(3, "0 0 1");
		m_Observer.Sample(m_Subject);
		if (m_Observer.MaximumTravel > 0.75 || m_Clock - m_PhaseStart >= 5)
			FinishCase();
	}

	protected void FinishCase()
	{
		vector position = m_Observer.Position(m_Subject);
		float travel = vector.Dot(position - m_Aim, m_Direction);
		float advance = m_Observer.MaximumTravel - m_InitialTravel;
		bool crossed = m_Observer.MaximumTravel > 0.75;
		string result = "INCONCLUSIVE";
		if (IsControl())
		{
			result = "CONTROL_FAIL";
			if (crossed && advance > 5 && m_Observer.Samples > 10 && m_Observer.WallContacts == 0)
			{
				result = "CONTROL_PASS";
				m_Controls++;
			}
		}
		else if (crossed)
		{
			result = "FAIL_CROSSED";
			m_Crossed++;
		}
		else
		{
			bool reached = m_Observer.MaximumTravel >= -0.9;
			if (IsVehicle())
				reached = m_Observer.WallContacts > 0;
			if (advance > 3 && reached && travel < -0.25 && m_Observer.Samples > 10)
			{
				result = "PASS_BLOCKED";
				m_Passed++;
			}
			else
				m_Inconclusive++;
		}
		PrintFormat("RV_GAMEPLAY_COLLISION event=result index=%1 subject=%2 result=%3 maxTravel=%4 advance=%5 contacts=%6 maxSpeed=%7 preContactSpeed=%8 position=%9",
			m_Case, SubjectName(), result, m_Observer.MaximumTravel, advance, m_Observer.WallContacts,
			m_Observer.MaximumSpeed, m_Observer.SpeedBeforeContact, position);
		DeleteSubject();
		if (result == "CONTROL_FAIL")
		{
			Abort("free_movement_control");
			return;
		}
		m_Case++;
		if (m_Case >= 10)
		{
			m_Finished = true;
			string status = "FAIL";
			if (m_Passed == 8 && m_Controls == 2)
				status = "PASS";
			PrintFormat("RV_GAMEPLAY_COLLISION event=complete status=%1 blocked=%2 crossed=%3 inconclusive=%4 controls=%5",
				status, m_Passed, m_Crossed, m_Inconclusive, m_Controls);
			return;
		}
		if (!StartCase())
			Abort("case_setup");
	}

	protected void DeleteSubject()
	{
		m_Character = null;
		m_Observer = null;
		if (m_Subject && !m_Subject.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(m_Subject);
		m_Subject = null;
	}

	protected void Abort(string reason)
	{
		m_Finished = true;
		DeleteSubject();
		PrintFormat("RV_GAMEPLAY_COLLISION event=complete status=ERROR reason=%1 index=%2", reason, m_Case, level: LogLevel.ERROR);
	}

	override void OnDelete(IEntity owner)
	{
		DeleteSubject();
		m_Markers.Clear();
		m_Generation = null;
		super.OnDelete(owner);
	}
}
