[EntityEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Standalone dynamic/kinematic contact and cleanup test.")]
class MS_PhysicsContactsClass : GenericEntityClass {}

class MS_PhysicsContacts : GenericEntity
{
	[Attribute("1024", UIWidgets.EditBox, "Kinematic boxes contacting one dynamic plate.", "1 4096 1")]
	protected int m_iContactBodies;
	[Attribute("50", UIWidgets.EditBox, "Contact batches to create and delete, with two seconds in each state.", "1 100 1")]
	protected int m_iRebuilds;
	[Attribute("10", UIWidgets.EditBox, "Seconds per measurement phase, after one second of settling.", "2 60 1")]
	protected int m_iMeasureSeconds;
	[Attribute("{D12444DDC58A4A31}Prefabs/Testing/MS_ContactKinematic.et", UIWidgets.ResourceNamePicker, "Kinematic contact fixture.", "et")]
	protected ResourceName m_rKinematic;

	static MS_PhysicsContacts Active;
	protected IEntity m_Deck;
	protected ref Resource m_Kinematic;
	protected ref array<IEntity> m_Bodies = {};
	protected ref array<PhysicsBlock> m_Blocks = {};
	protected int m_iPhase;
	protected int m_iGeneration;
	protected int m_iCreated;
	protected int m_iCycle;
	protected int m_iContacts;
	protected int m_iDistinct;
	protected int m_iFrames;
	protected int m_iPhysicsMs;
	protected int m_iMaxPhysicsMs;
	protected int m_iStarted;
	protected int m_iPhaseStart;
	protected int m_iFailures;
	protected bool m_bDone;

	override void EOnInit(IEntity owner)
	{
		if (GetWorld().IsEditMode() || !Replication.IsServer()) return;
		Active = this;
		m_iStarted = System.GetTickCount();
		m_Kinematic = Resource.Load(m_rKinematic);
		if (!m_Kinematic) { Fail("fixture_resource"); return; }
		m_Deck = GetGame().SpawnEntity(MS_ContactDeck, GetWorld());
		m_Deck.SetOrigin(GetOrigin());
		m_Deck.SetFlags(EntityFlags.TRACEABLE | EntityFlags.ACTIVE, false);
		MakeDynamic(m_Deck, Vector(160, 1, 160), 1000000);
		m_Deck.SetEventMask(EntityEvent.CONTACT);
		Phase(0);
	}

	void MS_PhysicsContacts(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	protected void MakeDynamic(IEntity entity, vector size, float mass)
	{
		int layers = EPhysicsLayerDefs.Dynamic | EPhysicsLayerDefs.VehicleComplex | EPhysicsLayerDefs.VehicleSimple;
		PhysicsGeomDef shapes[1];
		shapes[0] = new PhysicsGeomDef("contact-test", PhysicsGeom.CreateBox(size), "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat", layers);
		Physics physics = Physics.CreateDynamicEx(entity, vector.Zero, mass, shapes);
		physics.SetInteractionLayer(layers);
		physics.ChangeSimulationState(SimulationState.SIMULATION);
		physics.EnableGravity(false);
		physics.SetActive(ActiveState.ALWAYS_ACTIVE);
		m_iCreated++;
	}

	protected void Populate(int count)
	{
		ClearBodies();
		for (int i = 0; i < count; i++)
		{
			EntitySpawnParams spawn = new EntitySpawnParams();
			spawn.TransformMode = ETransformMode.WORLD;
			spawn.Transform[3] = BoxPosition(i);
			IEntity body = GetGame().SpawnEntityPrefab(m_Kinematic, GetWorld(), spawn);
			if (!body || !body.GetPhysics() || !body.GetPhysics().IsKinematic())
			{
				if (body) SCR_EntityHelper.DeleteEntityAndChildren(body);
				Fail("kinematic_fixture");
				return;
			}
			body.GetPhysics().SetResponseIndex(m_Deck.GetPhysics().GetResponseIndex());
			body.GetPhysics().SetInteractionLayer(m_Deck.GetPhysics().GetInteractionLayer());
			m_Bodies.Insert(body);
			m_iCreated++;
		}
	}

	protected vector BoxPosition(int index)
	{
		return GetOrigin() + Vector(Math.Mod(index, 64) * 2 - 63, 0.75, (index / 64) * 2 - 63);
	}

	protected void ClearBlocks()
	{
		foreach (PhysicsBlock block : m_Blocks)
			if (block) block.Remove(this);
		m_Blocks.Clear();
	}

	protected void ClearBodies()
	{
		ClearBlocks();
		foreach (IEntity body : m_Bodies)
			if (body) SCR_EntityHelper.DeleteEntityAndChildren(body);
		m_Bodies.Clear();
	}

	protected string PhaseName()
	{
		array<string> names = {"empty", "single", "many", "blocked", "restored", "cycle_empty", "cycle_contact", "final", "cleanup"};
		return names[m_iPhase];
	}

	protected void Phase(int phase)
	{
		m_iPhase = phase;
		if (phase == 1) Populate(1);
		if (phase == 2 || phase == 6 || phase == 7) Populate(m_iContactBodies);
		if (m_bDone) return;
		if (phase == 3)
		{
			foreach (IEntity body : m_Bodies)
			{
				PhysicsBlock block = PhysicsBlock.Create(m_Deck, body);
				if (!block) { Fail("exclusion_creation"); return; }
				m_Blocks.Insert(block);
			}
		}
		if (phase == 4) ClearBlocks();
		if (phase == 5 || phase == 8) ClearBodies();
		m_iGeneration++;
		m_iPhaseStart = System.GetTickCount();
		m_iContacts = 0;
		m_iDistinct = 0;
		m_iFrames = 0;
		m_iPhysicsMs = 0;
		m_iMaxPhysicsMs = 0;
		PrintFormat("MS_CONTACT event=phase phase=%1 tick=%2 bodies=%3 created=%4 blocks=%5 cycle=%6", PhaseName(), m_iPhaseStart, m_Bodies.Count(), m_iCreated, m_Blocks.Count(), m_iCycle);
	}

	void BeforePhysics()
	{
		if (m_bDone) return;
		int now = System.GetTickCount();
		if (now - m_iStarted > 900000) { Fail("runtime_limit"); return; }
		m_Deck.SetOrigin(GetOrigin());
		m_Deck.SetAngles(vector.Zero);
		m_Deck.GetPhysics().SetVelocity("0 5 0");
		m_Deck.GetPhysics().SetAngularVelocity(vector.Zero);
		m_Deck.Update();
		int duration = (m_iMeasureSeconds + 1) * 1000;
		if (m_iPhase == 5 || m_iPhase == 6) duration = 2000;
		if (now - m_iPhaseStart >= duration)
		{
			LogSample("measurement");
			bool expectsContacts = m_iPhase == 1 || m_iPhase == 2 || m_iPhase == 4 || m_iPhase == 6 || m_iPhase == 7;
			if (expectsContacts && m_iDistinct < m_Bodies.Count()) { Fail("missing_contacts"); return; }
			if (!expectsContacts && m_iContacts > 0) { Fail("unexpected_contacts"); return; }
			if (m_iPhase == 8) { Finish(); return; }
			if (m_iPhase == 6)
			{
				m_iCycle++;
				if (m_iCycle < m_iRebuilds) Phase(5);
				else Phase(7);
			}
			else Phase(m_iPhase + 1);
		}
	}

	void Contact(IEntity other)
	{
		if (m_bDone || System.GetTickCount() - m_iPhaseStart < 1000) return;
		m_iContacts++;
		MS_ContactKinematic body = MS_ContactKinematic.Cast(other);
		if (body && body.Generation != m_iGeneration)
		{
			body.Generation = m_iGeneration;
			m_iDistinct++;
		}
	}

	void PhysicsTime(int milliseconds)
	{
		if (m_bDone || System.GetTickCount() - m_iPhaseStart < 1000) return;
		m_iFrames++;
		m_iPhysicsMs += milliseconds;
		m_iMaxPhysicsMs = Math.Max(m_iMaxPhysicsMs, milliseconds);
	}

	protected void LogSample(string eventName)
	{
		string counts = string.Format("created=%1 bodies=%2 callbacks=%3 distinct=%4", m_iCreated, m_Bodies.Count(), m_iContacts, m_iDistinct);
		PrintFormat("MS_CONTACT event=%1 phase=%2 tick=%3 %4 frames=%5 physics_ms=%6 max_physics_ms=%7", eventName, PhaseName(), System.GetTickCount(), counts, m_iFrames, m_iPhysicsMs, m_iMaxPhysicsMs);
	}

	protected void Fail(string reason)
	{
		m_iFailures++;
		PrintFormat("MS_CONTACT event=failure reason=%1", reason, level: LogLevel.ERROR);
		Finish();
	}

	protected void Finish()
	{
		m_bDone = true;
		ClearBodies();
		PrintFormat("MS_CONTACT event=done failures=%1 created=%2", m_iFailures, m_iCreated);
	}

	void ~MS_PhysicsContacts()
	{
		ClearBlocks();
		if (Active == this) Active = null;
	}
}

class MS_ContactKinematicClass : GenericEntityClass {}
class MS_ContactKinematic : GenericEntity
{
	int Generation;
}

class MS_ContactDeckClass : GenericEntityClass {}
class MS_ContactDeck : GenericEntity
{
	override protected void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (MS_PhysicsContacts.Active) MS_PhysicsContacts.Active.Contact(other);
	}
}

modded class FuelConsumptionSystem
{
	protected int m_iContactPhysicsStart;
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.BeforePhysics);
		outInfo.AddPoint(WorldSystemPoint.AfterPhysics);
	}
	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.BeforePhysics)
		{
			if (MS_PhysicsContacts.Active) MS_PhysicsContacts.Active.BeforePhysics();
			m_iContactPhysicsStart = System.GetTickCount();
		}
		else if (args.GetPoint() == WorldSystemPoint.AfterPhysics)
		{
			if (MS_PhysicsContacts.Active) MS_PhysicsContacts.Active.PhysicsTime(System.GetTickCount() - m_iContactPhysicsStart);
		}
		super.OnUpdatePoint(args);
	}
}
