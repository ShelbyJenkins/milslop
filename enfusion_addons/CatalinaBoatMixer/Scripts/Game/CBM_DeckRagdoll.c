//! Links a ragdoll to the flight deck it lies on, which the engine does not: it starts a ragdoll
//! without the deck's turn, or at rest in the world for an unconscious or dead character, and ends
//! it only once every bone is still in the world. A ragdoll's bones reach script only as the bodies
//! of a contact, so a feeler touches them once to name them. Only the server and the machine that
//! owns the character keep a link: a client cannot move a body it does not own.
class CBM_DeckRagdoll
{
	protected static const string HIPS = "UCS_Buttocks";
	//! A whole character's body is heavier than any bone's, kg.
	protected static const float BONE_MAX_MASS = 60;
	protected static const int FEEL_TRIES = 8;
	//! Feels after which the correction at the start settles for the bones found.
	protected static const int SEED_TRIES = 4;
	protected static const float FEEL_SECONDS = 0.1;
	//! A start this close to the deck's velocity needs no correction, m/s.
	protected static const float SEED_MIN_SPEED = 1;
	//! How long a link made as a character lost consciousness waits for their ragdoll.
	protected static const float START_SECONDS = 1;
	protected static const float ABOARD_SECONDS = 0.5;
	//! Checks in a row that must find no deck under a ragdoll before its link ends. A body on the
	//! deck's edge is found and lost by turns.
	protected static const int AWAY_CHECKS = 4;
	//! A ragdoll's origin can lie under the deck's surface; look for the deck from this far above it.
	protected static const float DECK_ABOVE = 1;
	//! How long each request keeps an unconscious character limp, and how often it is made, seconds.
	protected static const float LIMP_SECONDS = 3;
	protected static const float LIMP_REFRESH_SECONDS = 1;

	protected static ref array<ref CBM_DeckRagdoll> s_aRagdolls = {};

	protected ChimeraCharacter m_Character;
	protected int m_iBodies;
	protected RplComponent m_Replication;
	protected IEntity m_Ship;
	protected CBM_FlightDeckComponent m_Deck;
	protected bool m_bStarted;
	protected bool m_bAboard = true;
	protected int m_iAway;
	protected float m_fAge;
	protected float m_fNextAboard = ABOARD_SECONDS;
	protected ref array<string> m_aNames = {};
	protected ref array<Physics> m_aBones = {};
	//! The deck velocity each bone gave up after the last physics step.
	protected ref array<vector> m_aTaken = {};
	protected vector m_vTakenTurn;
	protected bool m_bTaken;
	protected int m_iHips;
	protected int m_iFeels;
	protected float m_fNextFeel;
	protected bool m_bSeeded;
	protected bool m_bKeptLimp;
	protected float m_fNextLimp;
	protected bool m_bCarried;
	protected vector m_mOnHull[4];

	//! The link of a character who is a ragdoll or about to become one: the link they have, or a
	//! new one to the flight deck under them.
	static CBM_DeckRagdoll Link(CBM_DeckRagdoll current, notnull ChimeraCharacter character)
	{
		if (current && current.m_Ship)
			return current;
		RplComponent replication = RplComponent.Cast(character.FindComponent(RplComponent));
		if (!CBM_FlightDeckComponent.HasDeck(character.GetWorld()) || (Replication.IsClient() && replication && !replication.IsOwner()))
			return null;
		IEntity ship = CBM_HelmComponent.BoatBelow(character, DECK_ABOVE);
		CBM_FlightDeckComponent deck;
		if (ship)
			deck = CBM_FlightDeckComponent.Cast(ship.FindComponent(CBM_FlightDeckComponent));
		if (!deck || !ship.GetPhysics())
			return null;
		CBM_DeckRagdoll ragdoll = new CBM_DeckRagdoll();
		ragdoll.m_Character = character;
		ragdoll.m_iBodies = CountBodies(character);
		ragdoll.m_Replication = replication;
		ragdoll.m_Ship = ship;
		ragdoll.m_Deck = deck;
		s_aRagdolls.Insert(ragdoll);
		return ragdoll;
	}

	//! The boat whose deck the ragdoll lies on; none while it is off the deck or once the link has ended.
	IEntity GetShip()
	{
		if (m_bAboard)
			return m_Ship;
		return null;
	}

	//! The speed a ragdoll's fall is judged by: its hips' against the deck, in place of the engine's over the world.
	vector FallVelocity(vector world)
	{
		if (!m_bAboard || m_aBones.IsEmpty() || !IsLimp())
			return world;
		Physics hips = m_aBones[m_iHips];
		if (m_bTaken)
			return hips.GetVelocity();
		vector pose[4];
		hips.GetWorldTransform(pose);
		return hips.GetVelocity() - DeckVelocityAt(pose[3]);
	}

	//! A bone handle used after its ragdoll ended crashes the engine, and the engine ends and starts
	//! ragdolls in the character's fixed step. Run before each fixed step and before any use.
	static void DropEnded()
	{
		for (int index = s_aRagdolls.Count() - 1; index >= 0; index--)
		{
			CBM_DeckRagdoll ragdoll = s_aRagdolls[index];
			if (ragdoll.IsLimp())
			{
				ragdoll.m_bStarted = true;
				continue;
			}
			if (!ragdoll.m_bStarted && ragdoll.m_fAge < START_SECONDS && ragdoll.m_Character && ragdoll.m_Ship)
				continue;
			ragdoll.End();
			s_aRagdolls.Remove(index);
		}
	}

	//! Every frame, after ship playback has placed the hulls.
	static void Frame(World world, float timeSlice)
	{
		if (!HasAny(world))
			return;
		foreach (CBM_DeckRagdoll ragdoll : s_aRagdolls)
		{
			ragdoll.m_fAge += timeSlice;
			if (ragdoll.m_bStarted)
				ragdoll.Update(timeSlice);
		}
	}

	//! Before a physics step, after the engine has handled its ragdolls.
	static void BeforeStep(World world)
	{
		if (!HasAny(world))
			return;
		foreach (CBM_DeckRagdoll ragdoll : s_aRagdolls)
		{
			ragdoll.GiveBack();
			if (!ragdoll.m_bStarted || !ragdoll.m_bAboard)
				continue;
			ragdoll.Feel();
			ragdoll.Seed();
		}
	}

	//! After a physics step, before the engine handles its ragdolls.
	static void AfterStep(World world)
	{
		if (!HasAny(world))
			return;
		foreach (CBM_DeckRagdoll ragdoll : s_aRagdolls)
		{
			ragdoll.Take();
		}
	}

	//! A feeler's contact with a character.
	static void Felt(IEntity character, notnull Contact contact)
	{
		foreach (CBM_DeckRagdoll ragdoll : s_aRagdolls)
		{
			if (ragdoll.m_Character != character)
				continue;
			if (ragdoll.IsLimp())
			{
				ragdoll.Harvest(contact.Physics1);
				ragdoll.Harvest(contact.Physics2);
			}
			return;
		}
	}

	protected static bool HasAny(World world)
	{
		if (s_aRagdolls.IsEmpty() || world != GetGame().GetWorld())
			return false;
		DropEnded();
		return !s_aRagdolls.IsEmpty();
	}

	//! GetRagdollBone() reads past a ragdoll's last body unchecked, so the bodies are counted from its
	//! definition: one for each bone.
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
		Print(string.Format("CBM_DECK event=ragdoll_definition_unreadable character=%1: the ragdoll keeps the engine's behavior", character), LogLevel.WARNING);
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

	protected bool IsLimp()
	{
		if (!m_Character || m_Character.IsDeleted() || !m_Ship || m_Ship.IsDeleted())
			return false;
		return m_Character.GetAnimationComponent().IsRagdollActive();
	}

	protected void End()
	{
		// The engine links a character who wakes only a moment after their ragdoll ends, and until
		// then a played-back hull leaves them behind.
		if (m_bCarried && m_Character && !m_Character.IsDeleted() && m_Ship && !m_Ship.IsDeleted())
		{
			CharacterAnimationComponent animation = m_Character.GetAnimationComponent();
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Character.GetCompartmentAccessComponent());
			if (access && Life() == ECharacterLifeState.ALIVE && !animation.IsRagdollActive() && !animation.PhysicsIsLinked())
				access.CBM_BeginDeckPlacement(m_Ship, m_Ship.CoordToLocal(m_Character.GetOrigin()));
		}
		m_Character = null;
		m_Ship = null;
		m_bAboard = false;
		m_bTaken = false;
		m_bCarried = false;
		m_aNames.Clear();
		m_aBones.Clear();
		m_aTaken.Clear();
	}

	protected ECharacterLifeState Life()
	{
		return m_Character.GetCharacterController().GetLifeState();
	}

	protected bool IsMine()
	{
		return !m_Replication || m_Replication.IsOwner();
	}

	protected bool IsPlayedBack()
	{
		return m_Ship.GetPhysics().IsKinematic();
	}

	//! The deck's velocity in this machine's physics.
	protected vector DeckVelocityAt(vector point)
	{
		if (IsPlayedBack())
			return vector.Zero;
		return m_Deck.DeckVelocityAt(point);
	}

	protected void Update(float timeSlice)
	{
		if (m_fAge >= m_fNextAboard)
		{
			m_fNextAboard = m_fAge + ABOARD_SECONDS;
			m_bAboard = CBM_HelmComponent.BoatBelow(m_Character, DECK_ABOVE) == m_Ship;
			if (m_bAboard)
				m_iAway = 0;
			else
				m_iAway++;
			if (m_iAway >= AWAY_CHECKS)
				End();
		}
		if (!m_bAboard)
		{
			m_bCarried = false;
			return;
		}

		if (!IsMine())
		{
			// Placing a player's body is their machine's; a client's link ends with its ownership.
			if (Replication.IsClient())
			{
				m_bCarried = false;
				End();
			}
			return;
		}
		KeepLimp();
		if (IsPlayedBack())
			Carry(timeSlice);
		else
			m_bCarried = false;
	}

	//! The lying pose that an unconscious character's ended ragdoll becomes is neither linked nor
	//! simulated, and the hull runs it down. Their owner keeps them limp until they wake.
	protected void KeepLimp()
	{
		CharacterControllerComponent controller = m_Character.GetCharacterController();
		if (Life() == ECharacterLifeState.INCAPACITATED)
		{
			if (m_fAge >= m_fNextLimp)
			{
				m_fNextLimp = m_fAge + LIMP_REFRESH_SECONDS;
				controller.RefreshRagdoll(LIMP_SECONDS);
			}
			m_bKeptLimp = true;
		}
		else if (m_bKeptLimp)
		{
			m_bKeptLimp = false;
			controller.RefreshRagdoll(0);
		}
	}

	//! A hull that is played back stands still in physics. The body keeps a place on it, moved on by
	//! its hips' own velocity, and where its owner puts it replicates.
	protected void Carry(float timeSlice)
	{
		vector hull[4];
		m_Ship.GetWorldTransform(hull);
		if (!m_bCarried)
		{
			vector body[4];
			m_Character.GetWorldTransform(body);
			Math3D.MatrixInvMultiply4(hull, body, m_mOnHull);
			m_bCarried = true;
			return;
		}
		if (!m_aBones.IsEmpty())
			m_mOnHull[3] = m_mOnHull[3] + m_aBones[m_iHips].GetVelocity().InvMultiply3(hull) * timeSlice;
		vector carried[4];
		Math3D.MatrixMultiply4(hull, m_mOnHull, carried);
		m_Character.Teleport(carried);
	}

	protected void Feel()
	{
		if (m_aBones.Count() >= m_iBodies || m_iFeels >= FEEL_TRIES || m_fAge < m_fNextFeel)
			return;
		vector hips[4];
		CharacterAnimationComponent animation = m_Character.GetAnimationComponent();
		if (!animation.GetRagdollBone(0, hips))
			return;

		m_iFeels++;
		m_fNextFeel = m_fAge + FEEL_SECONDS;
		array<vector> offsets = {};
		for (int bone = 1; bone < m_iBodies; bone++)
		{
			vector pose[4];
			if (animation.GetRagdollBone(bone, pose))
				offsets.Insert(pose[3] - hips[3]);
		}
		// A linked character's bones start with the hull's velocity, an unlinked one's at rest.
		CBM_DeckRagdollFeeler.Spawn(m_Character.GetWorld(), hips[3], offsets, m_Ship.GetPhysics().GetVelocity());
		CBM_DeckRagdollFeeler.Spawn(m_Character.GetWorld(), hips[3], offsets, vector.Zero);
		if (m_iFeels == FEEL_TRIES)
			Print(string.Format("CBM_DECK event=ragdoll_bones_missing ship=%1 found=%2 of=%3: the ragdoll keeps the engine's behavior", m_Ship.GetName(), m_aBones.Count(), m_iBodies), LogLevel.WARNING);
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
		if (name == HIPS)
			m_iHips = m_aBones.Count();
		m_aNames.Insert(name);
		m_aBones.Insert(bone);
		m_aTaken.Insert(vector.Zero);
	}

	//! Once, the bones get the velocity the deck has in this machine's physics.
	protected void Seed()
	{
		if (m_bSeeded || m_aBones.IsEmpty() || (m_aBones.Count() < m_iBodies && m_iFeels < SEED_TRIES))
			return;
		m_bSeeded = true;
		vector mean, centre;
		foreach (Physics bone : m_aBones)
		{
			vector pose[4];
			bone.GetWorldTransform(pose);
			mean += bone.GetVelocity();
			centre += pose[3];
		}
		float share = 1.0 / m_aBones.Count();
		vector missing = DeckVelocityAt(centre * share) - mean * share;
		if (missing.Length() < SEED_MIN_SPEED)
			return;
		foreach (Physics seeded : m_aBones)
		{
			seeded.SetVelocity(seeded.GetVelocity() + missing);
		}
	}

	//! Between physics steps a living character's bones read their velocity against the deck, so the
	//! engine's own test ends the ragdoll.
	protected void Take()
	{
		if (m_bTaken || !m_bAboard || m_aBones.IsEmpty() || IsPlayedBack() || Life() != ECharacterLifeState.ALIVE)
			return;
		m_vTakenTurn = m_Deck.DeckTurn();
		foreach (int index, Physics bone : m_aBones)
		{
			vector pose[4];
			bone.GetWorldTransform(pose);
			vector deck = m_Deck.DeckVelocityAt(pose[3]);
			m_aTaken[index] = deck;
			bone.SetVelocity(bone.GetVelocity() - deck);
			bone.SetAngularVelocity(bone.GetAngularVelocity() - m_vTakenTurn);
		}
		m_bTaken = true;
	}

	protected void GiveBack()
	{
		if (!m_bTaken)
			return;
		foreach (int index, Physics bone : m_aBones)
		{
			bone.SetVelocity(bone.GetVelocity() + m_aTaken[index]);
			bone.SetAngularVelocity(bone.GetAngularVelocity() + m_vTakenTurn);
		}
		m_bTaken = false;
	}
}

class CBM_DeckRagdollFeelerClass : GenericEntityClass {}

//! A 10 g body of spheres put on a ragdoll's bones for a few physics steps: its contacts name the
//! bones' bodies, which bones resting on other bones never report to anything else. A knocked-down
//! character's bones are on the Ragdoll layer and an unlinked character's on the Character layer,
//! which the Dynamic layer touches.
class CBM_DeckRagdollFeeler : GenericEntity
{
	protected static const float RADIUS = 0.1;
	protected static const float MASS = 0.01;
	protected static const int LIFE_MS = 120;
	protected static const string MATERIAL = "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat";

	void CBM_DeckRagdollFeeler(IEntitySource src, IEntity parent)
	{
		SetFlags(EntityFlags.ACTIVE);
		SetEventMask(EntityEvent.CONTACT);
	}

	static void Spawn(World world, vector hips, notnull array<vector> offsets, vector velocity)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = hips;
		CBM_DeckRagdollFeeler feeler = CBM_DeckRagdollFeeler.Cast(GetGame().SpawnEntity(CBM_DeckRagdollFeeler, world, params));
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
		foreach (int index, vector offset : offsets)
		{
			place[3] = offset;
			physics.AddGeom("r" + index.ToString(), PhysicsGeom.CreateSphere(RADIUS), place, MATERIAL, EPhysicsLayerDefs.Ragdoll);
			physics.AddGeom("d" + index.ToString(), PhysicsGeom.CreateSphere(RADIUS), place, MATERIAL, EPhysicsLayerDefs.Dynamic);
		}
		physics.EnableGravity(false);
		physics.SetVelocity(velocity);
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (other && contact)
			CBM_DeckRagdoll.Felt(other, contact);
	}
}
