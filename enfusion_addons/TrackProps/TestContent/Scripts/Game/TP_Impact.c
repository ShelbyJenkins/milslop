class TP_ContactsComponentClass : ScriptComponentClass {}

class TP_ContactsComponent : ScriptComponent
{
	ref set<IEntity> Boards = new set<IEntity>();
	float FirstContact;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.CONTACT);
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (!other || !other.FindComponent(MS_TireBarricadeBoardComponent))
			return;
		if (Boards.Count() == 0)
			FirstContact = owner.GetWorld().GetWorldTime();
		Boards.Insert(other);
	}
}

modded class MS_LooseTirePileComponent
{
	bool TP_Stacked(bool stand)
	{
		int count = 4;
		if (stand)
			count++;
		if (!m_Base || m_aParts.Count() != count)
			return false;
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (!part || !part.GetOwner() || !part.GetOwner().GetPhysics() || part.HasEscaped(m_Base))
				return false;
			if ((!stand || part.GetOwner() != m_Base) && part.GetOwner().GetPhysics().GetMass() != 110)
				return false;
		}
		return true;
	}
}

modded class MS_TireBarricadeComponent
{
	bool TP_RemoveBoard()
	{
		if (!m_bParked || m_aJoints.IsEmpty() || !m_aJoints[0].Panel)
			return false;
		RplComponent.DeleteRplEntity(m_aJoints[0].Panel, false);
		return true;
	}

	bool TP_Intact()
	{
		return m_Base && m_aJoints.Count() == 8 && Intact();
	}

	int TP_Loose(array<ref TP_Motion> track = null)
	{
		if (!m_Base || !m_Base.GetPhysics())
			return -1;
		SimulationState expected = SimulationState.SIMULATION;
		if (m_bParked)
			expected = SimulationState.COLLISION;
		int loose, total;
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (!part || !part.GetOwner() || part.GetOwner() == m_Base || MS_TireBarricadeBoardComponent.Cast(part) || MS_TireBarricadeEndComponent.Cast(part))
				continue;
			IEntity tire = part.GetOwner();
			total++;
			if (!tire.GetPhysics())
				return -1;
			if (track)
				track.Insert(new TP_Motion(tire, m_Base));
			if (tire.GetParent() == m_Base)
			{
				if (tire.GetPhysics().GetSimulationState() != SimulationState.NONE)
					return -1;
				continue;
			}
			if (tire.GetParent() || tire.GetPhysics().GetSimulationState() != expected)
				return -1;
			if (tire.GetPhysics().GetGeomInteractionLayer(0) != EPhysicsLayerPresets.Prop)
				return -1;
			loose++;
		}
		Physics baseBody = m_Base.GetPhysics();
		int top, lower;
		if (loose == 0)
			top = EPhysicsLayerPresets.PropFireView;
		if (loose < 12)
			lower = EPhysicsLayerPresets.PropFireView;
		if (baseBody.GetGeomInteractionLayer(6) != top || baseBody.GetGeomInteractionLayer(5) != lower)
			return -1;
		if (total != 12 || Math.AbsFloat(baseBody.GetMass() - (1400 + 110 * (total - loose))) > 1)
			return -1;
		return loose;
	}
}

class TP_Motion
{
	IEntity Part, Base;
	vector First[3], Last[3];
	float Path[3], Farthest[3];
	float Rebound, Peak;
	bool Top;

	void TP_Motion(IEntity tire, IEntity base)
	{
		Part = tire;
		Base = base;
		Top = base.CoordToLocal(tire.GetOrigin())[1] > 1;
	}

	// Two rim points catch spin and rocking even when the centre stays put.
	void Sample(bool reset)
	{
		for (int i; i < 3; i++)
		{
			vector point = "0 0.1706 0";
			if (i == 1)
				point[0] = 0.54;
			if (i == 2)
				point[2] = 0.54;
			point = Base.CoordToLocal(Part.CoordToParent(point));
			if (reset)
			{
				Rebound = 0;
				Path[i] = 0;
				Farthest[i] = 0;
				First[i] = point;
				Last[i] = point;
				continue;
			}
			float delta = vector.Distance(point, Last[i]);
			if (delta < 0.004)
				continue;
			Last[i] = point;
			Path[i] = Path[i] + delta;
			float shift = vector.Distance(point, First[i]);
			Peak = Math.Max(Peak, shift);
			// Allow one displacement and return. Count the remaining travel as oscillation.
			Farthest[i] = Math.Max(Farthest[i], shift);
			Rebound = Math.Max(Rebound, Path[i] - 2 * Farthest[i] + shift);
		}
	}
}

class TP_ImpactLane
{
	string Name;
	IEntity Car;
	TP_ContactsComponent Contacts;
	bool LatePhase;
	ref array<MS_TireBarricadeComponent> Frames = {};
	ref array<ref TP_Motion> Tires = {};
	ref array<ref TP_Motion> Bases = {};
	vector Start, Direction;
	float Speed, Peak, Early, Late, BasePeak, BaseLate;
	bool Valid = true;

	void TP_ImpactLane(string name, vector origin, int count, float spacing, vector offset, float yaw, float speed)
	{
		Name = name;
		Speed = speed;
		Resource prefab = Resource.Load("{808FF3CEDB9BA970}Prefabs/Props/Tires/MS_Tire_BTR70_Barricade_Race_Arrows.et");
		Direction = Vector(Math.Sin(yaw * Math.DEG2RAD), 0, Math.Cos(yaw * Math.DEG2RAD));
		if (name == "bend")
		{
			// Mount2Mount inside row. Drop the car late so it cannot roll downhill before launch.
			Place(prefab, "9343.189 234.557 3112.682", "10.226 13.903 6.866");
			Place(prefab, "9344.367 234.695 3115.811", "24.795 2.498 3.121");
			Place(prefab, "9346.408 234.882 3118.775", "39.575 9.015 8.505");
			origin = Frames[1].GetOwner().GetOrigin() + offset;
			origin[1] = GetGame().GetWorld().GetSurfaceY(origin[0], origin[2]) + offset[1];
			GetGame().GetCallqueue().CallLater(SpawnCar, 6050, false, origin);
			return;
		}
		for (int i; i < count; i++)
			Place(prefab, origin + Vector(0, 0.01, i * spacing), vector.Zero);
		SpawnCar(origin + offset);
	}

	protected void Place(Resource prefab, vector position, vector angles)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(angles, params.Transform);
		params.Transform[3] = position;
		IEntity root = GetGame().SpawnEntityPrefab(prefab, null, params);
		Frames.Insert(MS_TireBarricadeComponent.Cast(root.FindComponent(MS_TireBarricadeComponent)));
	}

	protected void SpawnCar(vector position)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.DirectionAndUpMatrix(Direction, vector.Up, params.Transform);
		params.Transform[3] = position;
		Car = GetGame().SpawnEntityPrefab(Resource.Load("{4C69FF0000000B18}TP_Coast.et"), null, params);
		Car.GetPhysics().SetActive(ActiveState.ACTIVE);
	}

	void Retap(int step)
	{
		SCR_EntityHelper.DeleteEntityAndChildren(Car);
		Name = "retap" + step.ToString();
		Speed = 5;
		BasePeak = 0;
		BaseLate = 0;
		Peak = 0;
		Early = 0;
		Late = 0;
		foreach (TP_Motion tire : Tires)
			tire.Peak = 0;
		IEntity base = Tires[0].Base;
		Direction = base.CoordToParent("1 0 0") - base.GetOrigin();
		SpawnCar(base.CoordToParent("-3.25 0.15 0"));
	}

	void Launch()
	{
		if (Tires.IsEmpty())
		{
			foreach (MS_TireBarricadeComponent frame : Frames)
			{
				if (!frame || frame.TP_Loose(Tires) != 0 || !frame.TP_Intact())
					Valid = false;
				else
					Bases.Insert(new TP_Motion(Tires[Tires.Count() - 1].Base, frame.GetOwner()));
			}
		}
		Contacts = TP_ContactsComponent.Cast(Car.FindComponent(TP_ContactsComponent));
		if (Contacts.Boards.Count() != 0 || Tires.Count() != Frames.Count() * 12)
			Valid = false;
		Sample(0);
		Start = Car.GetOrigin();
		CarControllerComponent ctrl = CarControllerComponent.Cast(Car.FindComponent(CarControllerComponent));
		ctrl.SetPersistentHandBrake(false);
		ctrl.GetSimulation().SetBreak(0, false);
		ctrl.GetSimulation().SetClutch(0);
		Car.GetPhysics().SetActive(ActiveState.ACTIVE);
		Car.GetPhysics().SetVelocity(Direction * Speed);
	}

	void Sample(float now)
	{
		bool late = Contacts.FirstContact > 0 && now - Contacts.FirstContact >= 600;
		bool reset = now == 0 || late != LatePhase;
		LatePhase = late;
		foreach (TP_Motion base : Bases)
		{
			if (!base.Part || !base.Base)
			{
				Valid = false;
				continue;
			}
			if (now == 0)
				base.Peak = 0;
			base.Sample(reset);
			BasePeak = Math.Max(BasePeak, base.Peak);
			if (late)
				BaseLate = Math.Max(BaseLate, base.Rebound);
		}
		foreach (TP_Motion tire : Tires)
		{
			if (!tire.Part || !tire.Base)
			{
				Valid = false;
				continue;
			}
			tire.Sample(reset);
			Peak = Math.Max(Peak, tire.Peak);
			if (late)
				Late = Math.Max(Late, tire.Rebound);
			else
				Early = Math.Max(Early, tire.Rebound);
		}
	}

	bool Check(float coast)
	{
		int boards = Contacts.Boards.Count();
		float travel = vector.Dot(Direction, Car.GetOrigin() - Start);
		bool intact = true;
		int loose;
		foreach (MS_TireBarricadeComponent frame : Frames)
		{
			if (!frame)
				return false;
			int count = frame.TP_Loose();
			if (count < 0)
				Valid = false;
			loose += count;
			if (!frame.TP_Intact())
			{
				intact = false;
				if (count != 12)
					Valid = false;
			}
		}

		bool ok = Valid && boards > 0 && LatePhase;
		if (Frames.IsEmpty())
			ok = Valid && travel > 40 && boards == 0;
		else if (Name == "crash")
			ok = ok && !intact;
		else
		{
			ok = ok && intact && Peak < 0.2 && Early < 0.125 && Late < 0.08;
			foreach (TP_Motion tire : Tires)
			{
				if (!tire.Top && (!tire.Part || tire.Part.GetParent() != tire.Base || tire.Peak >= 0.004))
					ok = false;
			}
			if (Name == "centre" || Name.StartsWith("retap"))
				ok = ok && loose == 3;
			else if (Name == "end")
				ok = ok && (loose == 3 || loose == 6);
			else
				ok = ok && loose == 0 && Peak < 0.004;
			if (Speed > 5 && Direction[2] > 0.9)
				ok = ok && boards >= 2 && travel >= coast * 0.85;
			if (Speed <= 5)
				ok = ok && BasePeak >= 0.004 && BaseLate < 0.025 && Peak < 0.075 && Early < 0.045 && Late < 0.025;
		}
		PrintFormat("TP_IMPACT lane=%1 passed=%2 boards=%3 loose=%4 travel=%5 peak=%6 early=%7 late=%8 baseLate=%9", Name, ok, boards, loose, travel, Peak, Early, Late, BaseLate);
		return ok;
	}

	void Clear()
	{
		SCR_EntityHelper.DeleteEntityAndChildren(Car);
		foreach (MS_TireBarricadeComponent frame : Frames)
		{
			if (frame)
				SCR_EntityHelper.DeleteEntityAndChildren(frame.GetOwner());
		}
	}
}

class TP_ImpactComponentClass : ScriptComponentClass {}

class TP_ImpactComponent : ScriptComponent
{
	protected ref array<ref TP_ImpactLane> m_Lanes = {};
	protected float m_Start;
	protected int m_Samples, m_Hit, m_Checks;
	protected bool m_Passed = true;

	override void OnPostInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode(owner) && !Replication.IsClient())
			GetGame().GetCallqueue().CallLater(Build, 500);
	}

	protected void Build()
	{
		vector p = GetOwner().GetOrigin();
		m_Lanes.Insert(new TP_ImpactLane("coast", p + "-79 0 -62", 0, 0, "-1.68 0.15 -5", 0, 23));
		m_Lanes.Insert(new TP_ImpactLane("brush", p + "-56 0 -62", 6, 3.56, "-1.64 0.15 0", 2, 23));
		m_Lanes.Insert(new TP_ImpactLane("seams", p + "-10 0 -62", 6, 3.46, "-1.64 0.15 0", 2, 23));
		m_Lanes.Insert(new TP_ImpactLane("entry", p + "59 0 -62", 6, 3.56, "-1.9 0.15 -5", 9, 23));
		m_Lanes.Insert(new TP_ImpactLane("tap", p + "-70 0 55", 3, 3.56, "-3.25 0.15 0", 90, 5));
		m_Lanes.Insert(new TP_ImpactLane("centre", p + "0 0 20", 1, 0, "-3.25 0.15 0", 90, 12));
		m_Lanes.Insert(new TP_ImpactLane("end", p + "0 0 55", 3, 3.56, "-3.25 0.15 1.31", 90, 12));
		m_Lanes.Insert(new TP_ImpactLane("crash", p + "-35 0 55", 3, 3.56, "-3.25 0.15 1.31", 90, 30));
		m_Lanes.Insert(new TP_ImpactLane("bend", p, 0, 0, "2.22 0.12 -4.9", -16, 5));
		SpawnPile("10165.314 2.705 1462.604", "0 0.028 0.895", false);
		SpawnPile("10167.918 2.706 1472.83", "0 0.028 0", false);
		SpawnPile(p + "35 0.01 -30", vector.Zero, true);
		TestRelease(0, 12);
		GetGame().GetCallqueue().CallLater(Launch, 6500);
	}

	protected void SpawnPile(vector pos, vector angles, bool stand)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(angles, params.Transform);
		params.Transform[3] = pos;
		ResourceName path = "{E2E3EB6B23894482}Prefabs/Props/Tires/MS_Tire_BTR70_pile.et";
		if (stand)
			path = "{F152EEEF38C2A170}Prefabs/Props/Tires/MS_Tire_BTR70_Stand.et";
		IEntity root = GetGame().SpawnEntityPrefab(Resource.Load(path), null, params);
		GetGame().GetCallqueue().CallLater(CheckPile, 6000, false, root, stand);
	}

	protected void CheckPile(IEntity root, bool stand)
	{
		bool ok = root && MS_LooseTirePileComponent.Cast(root.FindComponent(MS_LooseTirePileComponent)).TP_Stacked(stand);
		m_Checks++;
		m_Passed = m_Passed && ok;
		PrintFormat("TP_IMPACT stand=%1 passed=%2", stand, ok);
		if (root)
			SCR_EntityHelper.DeleteEntityAndChildren(root);
	}

	protected void Launch()
	{
		foreach (TP_ImpactLane lane : m_Lanes)
			lane.Launch();
		if (m_Hit == 0)
		{
			TestRelease(60, 3);
			TestRelease(130, 12);
		}
		m_Samples = 0;
		m_Start = GetOwner().GetWorld().GetWorldTime();
		GetGame().GetCallqueue().CallLater(Step, 1, true);
	}

	// Check the open top in free fall, before any ground contact can break a joint.
	protected void TestRelease(float roll, int expected)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(Vector(0, 0, roll), params.Transform);
		params.Transform[3] = GetOwner().GetOrigin() + Vector(35, 10, expected);
		if (roll == 0)
			params.Transform[3] = GetOwner().GetOrigin() + "35 0.01 -12";
		IEntity root = GetGame().SpawnEntityPrefab(Resource.Load("{6AC8C9138E1FD27E}Prefabs/Props/Tires/MS_Tire_BTR70_Barricade.et"), null, params);
		if (roll == 0)
			GetGame().GetCallqueue().CallLater(RemovePanel, 5500, false, root);
		else
			GetGame().GetCallqueue().CallLater(CheckRelease, 500, false, root, expected, true);
	}

	protected void RemovePanel(IEntity root)
	{
		MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(root.FindComponent(MS_TireBarricadeComponent));
		bool removed = frame.TP_RemoveBoard();
		m_Passed = m_Passed && removed;
		GetGame().GetCallqueue().CallLater(CheckRelease, 500, false, root, 12, false);
	}

	protected void CheckRelease(IEntity root, int expected, bool intact)
	{
		MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(root.FindComponent(MS_TireBarricadeComponent));
		int loose = frame.TP_Loose();
		bool ok = frame.TP_Intact() == intact && loose == expected;
		m_Checks++;
		m_Passed = m_Passed && ok;
		PrintFormat("TP_IMPACT intact=%1 expected=%2 loose=%3 passed=%4", intact, expected, loose, ok);
		SCR_EntityHelper.DeleteEntityAndChildren(root);
	}

	protected void Step()
	{
		float now = GetOwner().GetWorld().GetWorldTime();
		foreach (TP_ImpactLane lane : m_Lanes)
			lane.Sample(now);
		m_Samples++;
		if (now - m_Start < 3800)
			return;

		GetGame().GetCallqueue().Remove(Step);
		float coast = m_Lanes[0].Car.GetOrigin()[2] - m_Lanes[0].Start[2];
		TP_ImpactLane repeat;
		if (m_Samples < 60)
		{
			PrintFormat("TP_IMPACT insufficient samples=%1 minimum=60", m_Samples);
			m_Passed = false;
		}
		foreach (TP_ImpactLane lane : m_Lanes)
		{
			bool passed = lane.Check(coast);
			m_Passed = m_Passed && passed;
			if (passed && (lane.Name == "centre" || lane.Name == "retap1"))
				repeat = lane;
			else
				lane.Clear();
		}
		if (repeat)
		{
			m_Lanes.Clear();
			m_Lanes.Insert(repeat);
			m_Hit++;
			repeat.Retap(m_Hit);
			GetGame().GetCallqueue().CallLater(Launch, 800);
			return;
		}
		GetGame().GetCallqueue().CallLater(SCR_EntityHelper.DeleteEntityAndChildren, 0, false, GetOwner());
		if (m_Passed && m_Checks == 6 && m_Hit == 2)
			Print("TP_IMPACT result=PASS");
		else
			Print(string.Format("TP_IMPACT result=FAIL setup=%1/6 retaps=%2/2", m_Checks, m_Hit), LogLevel.ERROR);
	}
}
