// The bodies of an active ragdoll's bones, which a field moves in place of the
// character's own body. They reach script only as the bodies of a contact, so
// a feeler touches them once to name them. Every machine simulates its own
// copy of a ragdoll and moves its own.
//
// A bone's body used after its ragdoll ended crashes the engine, and only
// asking shows that a ragdoll ended. So a field asks Find() about each of its
// characters every physics step, and bodies not asked about for TRUST_MS are
// forgotten: their ragdoll may have ended and another begun. A ragdoll keeps
// its bodies as its character dies or wakes.
class LLG_RagdollBones
{
	// A whole character's body is heavier than any bone's, kg.
	protected static const float BONE_MAX_MASS = 60;
	// A bone's lowest point lies this far below its origin, metres.
	protected static const float BONE_RADIUS = 0.1;
	protected static const int FEEL_TRIES = 8;
	protected static const float FEEL_MS = 100;
	protected static const float TRUST_MS = 150;
	// Each bone's share of a change of gravity varies by up to this much of it.
	protected static const float GRAVITY_SPREAD = 1;

	protected static ref map<IEntity, ref LLG_RagdollBones> s_mRagdolls = new map<IEntity, ref LLG_RagdollBones>();

	protected ChimeraCharacter m_Character;
	protected int m_iBodies;
	protected float m_fAskedAt;
	protected int m_iFeels;
	protected float m_fNextFeel;
	protected vector m_vHips;
	protected float m_fHipsAt;
	protected ref array<string> m_aNames = {};
	protected ref array<Physics> m_aBones = {};
	protected vector m_vCarrier;
	protected float m_fCarriedAt;
	// The velocity the bones have given up to the carrier.
	protected vector m_vHidden;

	// Whether the character is a ragdoll. Its bones, for use within this
	// physics step, are null until they are found.
	static bool Find(notnull ChimeraCharacter character, out LLG_RagdollBones bones)
	{
		bones = null;
		if (!character.GetAnimationComponent().IsRagdollActive())
		{
			if (!s_mRagdolls.IsEmpty())
				s_mRagdolls.Remove(character);
			return false;
		}
		float now = character.GetWorld().GetWorldTime();
		LLG_RagdollBones ragdoll = s_mRagdolls.Get(character);
		if (!ragdoll || now - ragdoll.m_fAskedAt > TRUST_MS)
		{
			Prune();
			ragdoll = new LLG_RagdollBones();
			ragdoll.m_Character = character;
			ragdoll.m_iBodies = CountBodies(character);
			s_mRagdolls.Set(character, ragdoll);
		}
		ragdoll.m_fAskedAt = now;
		if (ragdoll.m_aBones.Count() < ragdoll.m_iBodies)
		{
			ragdoll.Feel(now);
			if (ragdoll.m_iFeels <= FEEL_TRIES)
				return true;
		}
		// Bones never found keep native gravity once the search gives up.
		if (!ragdoll.m_aBones.IsEmpty())
			bones = ragdoll;
		return true;
	}

	// The ragdoll's centre, with its velocity, both weighted by bone mass, and
	// the point under that centre at the height of its lowest bone.
	vector Measure(out vector velocity, out vector bottom)
	{
		vector centre;
		velocity = vector.Zero;
		float mass;
		float lowest = float.MAX;
		foreach (Physics bone : m_aBones)
		{
			vector pose[4];
			bone.GetWorldTransform(pose);
			vector origin = pose[3];
			float share = bone.GetMass();
			centre += origin * share;
			velocity += bone.GetVelocity() * share;
			mass += share;
			lowest = Math.Min(lowest, origin[1]);
		}
		centre = centre * (1 / mass);
		velocity = velocity * (1 / mass) + m_vHidden;
		bottom = centre;
		bottom[1] = lowest - BONE_RADIUS;
		return centre;
	}

	// The same change of velocity for every bone.
	void AddVelocity(vector change)
	{
		foreach (Physics bone : m_aBones)
		{
			bone.SetVelocity(bone.GetVelocity() + change);
		}
	}

	// A field's change of gravity, shared unevenly among the bones each physics
	// step so that a floating body's parts move apart. Weighted by bone mass, the
	// shares add up to the whole change.
	void AddGravity(vector change)
	{
		array<float> shares = {};
		float mean, mass;
		foreach (Physics bone : m_aBones)
		{
			float share = Math.RandomFloat(-GRAVITY_SPREAD, GRAVITY_SPREAD);
			shares.Insert(share);
			mean += share * bone.GetMass();
			mass += bone.GetMass();
		}
		mean = mean / mass;
		foreach (int index, Physics moved : m_aBones)
		{
			moved.SetVelocity(moved.GetVelocity() + change * (1 + shares[index] - mean));
		}
	}

	// The engine ends a ragdoll only once every bone is slow in the world, which
	// a carried body never is. A field names what carries the ragdoll every
	// physics step, and between steps the bones read their velocity against it.
	void Carry(vector velocity)
	{
		m_vCarrier = velocity;
		m_fCarriedAt = m_fAskedAt;
	}

	// After a physics step, before the engine handles its ragdolls.
	static void HideCarriers()
	{
		foreach (IEntity character, LLG_RagdollBones ragdoll : s_mRagdolls)
		{
			if (ragdoll.m_fCarriedAt != ragdoll.m_fAskedAt || ragdoll.m_vHidden != vector.Zero || !ragdoll.Trusted())
				continue;
			ragdoll.m_vHidden = ragdoll.m_vCarrier;
			ragdoll.AddVelocity(-ragdoll.m_vHidden);
		}
	}

	// Before a physics step, after the engine has handled its ragdolls.
	static void ShowCarriers()
	{
		foreach (IEntity character, LLG_RagdollBones ragdoll : s_mRagdolls)
		{
			if (ragdoll.Trusted())
				ragdoll.AddVelocity(ragdoll.m_vHidden);
			ragdoll.m_vHidden = vector.Zero;
		}
	}

	protected bool Trusted()
	{
		return m_Character && !m_Character.IsDeleted() && m_Character.GetAnimationComponent().IsRagdollActive()
			&& m_Character.GetWorld().GetWorldTime() - m_fAskedAt <= TRUST_MS;
	}

	// A feeler's contact with a character.
	static void Felt(IEntity character, notnull Contact contact)
	{
		LLG_RagdollBones ragdoll = s_mRagdolls.Get(character);
		if (!ragdoll || !ragdoll.m_Character.GetAnimationComponent().IsRagdollActive())
			return;
		ragdoll.Harvest(contact.Physics1);
		ragdoll.Harvest(contact.Physics2);
	}

	protected static void Prune()
	{
		for (int index = s_mRagdolls.Count() - 1; index >= 0; index--)
		{
			ChimeraCharacter character = ChimeraCharacter.Cast(s_mRagdolls.GetKey(index));
			// Deleted entity keys can read as null; remove by index.
			if (!character || character.IsDeleted() || !character.GetAnimationComponent().IsRagdollActive())
				s_mRagdolls.RemoveElement(index);
		}
	}

	// GetRagdollBone() reads past a ragdoll's last body unchecked, so the bodies
	// are counted from its definition: one for each bone.
	protected static int CountBodies(ChimeraCharacter character)
	{
		EntityPrefabData prefab = character.GetPrefabData();
		BaseContainer component;
		ResourceName definition;
		if (prefab && prefab.GetPrefab())
			component = SCR_BaseContainerTools.FindComponentSource(prefab.GetPrefab().ToEntitySource(), "RagdollCharacter");
		if (component && component.Get("Definition", definition))
		{
			Resource resource = BaseContainerTools.LoadContainer(definition);
			if (resource && resource.IsValid())
				return CountBones(resource.GetResource().ToBaseContainer());
		}
		PrintFormat("LLG_RAGDOLL event=definition_unreadable character=%1", character, level: LogLevel.WARNING);
		return 0;
	}

	protected static int CountBones(BaseContainer bone)
	{
		int bones = bone.GetNumChildren();
		for (int child = 0; child < bone.GetNumChildren(); child++)
		{
			bones += CountBones(bone.GetChild(child));
		}
		return bones;
	}

	protected void Feel(float now)
	{
		vector hips[4];
		if (now <= m_fHipsAt || !m_Character.GetAnimationComponent().GetRagdollBone(0, hips))
			return;
		// A feeler must travel with the ragdoll to touch it. Two looks at the
		// hips give its velocity.
		if (m_fHipsAt > 0 && m_iFeels <= FEEL_TRIES && now >= m_fNextFeel)
		{
			vector velocity = (hips[3] - m_vHips) * (1000 / (now - m_fHipsAt));
			if (m_iFeels < FEEL_TRIES)
				GetGame().GetCallqueue().CallLater(LLG_RagdollFeeler.Spawn, 0, false, m_Character, m_iBodies, velocity);
			else
				PrintFormat("LLG_RAGDOLL event=bones_missing character=%1 found=%2 of=%3", m_Character, m_aBones.Count(), m_iBodies, level: LogLevel.WARNING);
			m_iFeels++;
			m_fNextFeel = now + FEEL_MS;
		}
		m_vHips = hips[3];
		m_fHipsAt = now;
	}

	protected void Harvest(Physics bone)
	{
		if (!bone || !bone.IsDynamic() || bone.GetMass() >= BONE_MAX_MASS)
			return;
		string name = bone.GetGeomName(0);
		if (!name.StartsWith("UC"))
			return;
		int index = m_aNames.Find(name);
		if (index >= 0)
		{
			m_aBones[index] = bone;
			return;
		}
		m_aNames.Insert(name);
		m_aBones.Insert(bone);
	}
}

class LLG_RagdollFeelerClass : GenericEntityClass {}

// A 10 g body of spheres put on a ragdoll's bones for a few physics steps. Its
// contacts name the bones' bodies, which bones resting on other bones never
// report to anything else. A knocked-down character's bones are on the Ragdoll
// layer; an unconscious or dead character's are on the Character layer, which
// the Dynamic layer touches.
class LLG_RagdollFeeler : GenericEntity
{
	protected static const float RADIUS = 0.1;
	protected static const float MASS = 0.01;
	protected static const int LIFE_MS = 120;
	protected static const string MATERIAL = "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat";

	void LLG_RagdollFeeler(IEntitySource src, IEntity parent)
	{
		SetFlags(EntityFlags.ACTIVE);
		SetEventMask(EntityEvent.CONTACT);
	}

	// Called by the call queue: a body cannot be spawned within a physics step.
	static void Spawn(ChimeraCharacter character, int bodies, vector velocity)
	{
		vector hips[4];
		if (!character || character.IsDeleted())
			return;
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (!animation.IsRagdollActive() || !animation.GetRagdollBone(0, hips))
			return;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = hips[3];
		LLG_RagdollFeeler feeler = LLG_RagdollFeeler.Cast(GetGame().SpawnEntity(LLG_RagdollFeeler, character.GetWorld(), params));
		if (!feeler)
			return;
		GetGame().GetCallqueue().CallLater(SCR_EntityHelper.DeleteEntityAndChildren, LIFE_MS, false, feeler);

		PhysicsGeomDef geoms[] = {PhysicsGeomDef("", PhysicsGeom.CreateSphere(RADIUS), MATERIAL, EPhysicsLayerDefs.Ragdoll)};
		Physics physics = Physics.CreateDynamicEx(feeler, vector.Zero, MASS, geoms);
		if (!physics)
			return;
		vector place[4];
		Math3D.MatrixIdentity4(place);
		physics.AddGeom("d", PhysicsGeom.CreateSphere(RADIUS), place, MATERIAL, EPhysicsLayerDefs.Dynamic);
		for (int bone = 1; bone < bodies; bone++)
		{
			vector pose[4];
			if (!animation.GetRagdollBone(bone, pose))
				continue;
			place[3] = pose[3] - hips[3];
			physics.AddGeom("r" + bone.ToString(), PhysicsGeom.CreateSphere(RADIUS), place, MATERIAL, EPhysicsLayerDefs.Ragdoll);
			physics.AddGeom("d" + bone.ToString(), PhysicsGeom.CreateSphere(RADIUS), place, MATERIAL, EPhysicsLayerDefs.Dynamic);
		}
		physics.EnableGravity(false);
		physics.SetVelocity(velocity);
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (other && contact)
			LLG_RagdollBones.Felt(other, contact);
	}
}

// Entity events cannot bracket the engine's ragdoll handling. GadgetManagersSystem is
// a script system in the base world config whose physics points no add-on takes.
modded class GadgetManagersSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.PostSimulatePhysics);
		outInfo.AddExecuteBefore(HandleRagdollSystem, WorldSystemPoint.PostSimulatePhysics);
		outInfo.AddPoint(WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteAfter(HandleRagdollSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.PostSimulatePhysics)
		{
			LLG_RagdollBones.HideCarriers();
			return;
		}
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
		{
			LLG_RagdollBones.ShowCarriers();
			LLG_LowGravityZoneComponent.StepCars(GetWorld(), args.GetTimeSliceSeconds());
			return;
		}
		super.OnUpdatePoint(args);
	}
}
