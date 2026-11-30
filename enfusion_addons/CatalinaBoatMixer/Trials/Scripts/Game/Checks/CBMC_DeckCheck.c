//! Catalina Boat Mixer - Deck Check
//! ===========================
//!
//! Beaches the boat as the beach check does, closes the throttle, then stands a character at each
//! point of -cbmcDeckPoints (x,y,z;x,y,z in the boat's model space) on the tilted deck, one at a
//! time. Each point is a case: the character must be alive after STAND_SECONDS and still standing
//! at its point, so nothing on the deck kills it. The log also reports the momentary physics
//! linking state for diagnosis. With -cbmcDeckUnderway, cruises instead of beaching, then walks
//! each character briefly forward and backward. Also checks for collisions and impact sounds
//! between the ship and its attached parts while no character is aboard.
class CBMC_DeckCheck : CBMC_Check
{
	static const float STAND_SECONDS = 15;
	//! How far a character may end from its point along the deck and up or down, and still stand there.
	static const float STAND_ACROSS = 3;
	static const float STAND_UP = 1.5;
	//! Walking along a steep stair can change height by several metres while remaining aboard.
	static const float WALK_UP = 3;
	//! Log interval of a standing character; its first seconds are logged every frame.
	static const float LOG_INTERVAL = 0.25;
	static const float DENSE_LOG_SECONDS = 3;

	protected ref CBMC_Beaching m_Beaching = new CBMC_Beaching();
	protected ref array<vector> m_aDeckPoints = {};
	protected bool m_bBeached;
	protected int m_iPoint;
	protected IEntity m_Character;
	protected bool m_bStanding;
	protected float m_fCharacterStart;
	protected float m_fNext;
	protected float m_fNextLog;
	protected bool m_bUnderway;
	protected bool m_bWaves;
	protected static int s_iOwnPartContacts;
	protected static int s_iEmptyImpactSounds;
	protected static bool s_bOccupied;
	protected ref array<IEntity> m_aUnderwayCharacters = {};
	protected ref array<vector> m_aWalkStarts = {};
	protected ref array<float> m_aWalkDistances = {};
	protected float m_fCruiseStart = -1;
	protected bool m_bUnderwayCasesDone;

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		m_bUnderway = System.IsCLIParam("cbmcDeckUnderway");
		m_bWaves = System.IsCLIParam("cbmcDeckWaves");
		if (!m_Beaching.ReadArguments(this))
			return false;

		string points;
		if (!RequireArgument("cbmcDeckPoints", points))
			return false;

		ParseVectors(points, m_aDeckPoints);
		if (m_aDeckPoints.IsEmpty())
		{
			Fail("no_deck_points");
			return false;
		}

		return true;
	}

	override protected void CalmSea()
	{
		super.CalmSea();
		if (m_bWaves && !m_bFinished)
		{
			if (!m_Ocean.SetParam("OceanWindSpeed", m_fAuthoredWindSpeed))
				Fail("authored_waves_not_set");
			Log(string.Format("event=sea check=deck waves=1 wind=%1", m_fAuthoredWindSpeed));
		}
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		if (m_bUnderway)
		{
			s_iOwnPartContacts = 0;
			s_iEmptyImpactSounds = 0;
			s_bOccupied = false;
			m_Helm.SetHandling(3);
			m_Helm.StartEngine();
			m_Helm.SetThrottle(0);
			foreach (vector point : m_aDeckPoints)
			{
				m_aUnderwayCharacters.Insert(SpawnCharacter(point));
				m_aWalkStarts.Insert(point);
				m_aWalkDistances.Insert(0);
			}
			s_bOccupied = true;
			Log("event=drive check=deck underway=1");
			return;
		}

		m_Beaching.Start(m_World, m_Boat, m_Helm, m_fFloatDepth);
	}

	static void RecordContact(IEntity owner, IEntity other, Contact contact)
	{
		if (!System.IsCLIParam("cbmcDeckUnderway") || !other || other.GetRootParent() != owner.GetRootParent())
			return;
		s_iOwnPartContacts++;
		if (s_iOwnPartContacts <= 12 && other.GetPrefabData())
			Log(string.Format("event=deck_self_contact other=%1 relative=%2 position=%3", other.GetPrefabData().GetPrefabName(), contact.GetRelativeNormalVelocityBefore(), owner.CoordToLocal(contact.Position)));
	}

	static void RecordImpactSound(IEntity owner, vector position, float collisionDM)
	{
		if (!System.IsCLIParam("cbmcDeckUnderway") || s_bOccupied || !CBM_HelmComponent.Find(owner))
			return;
		if (!owner.GetPhysics() || owner.GetPhysics().GetVelocity().Length() < 3)
			return;
		s_iEmptyImpactSounds++;
		if (s_iEmptyImpactSounds <= 12)
			Log(string.Format("event=deck_empty_impact position=%1 collision_dm=%2", owner.CoordToLocal(position), collisionDM));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (m_bUnderway)
		{
			UpdateUnderway(t);
			return;
		}
		if (!m_bBeached)
		{
			if (!m_Beaching.Update(t))
				return;
			m_Beaching.LogSummary();
			m_Helm.SetThrottle(0);
			m_bBeached = true;
			m_fNext = t + 3;
			return;
		}

		if (!m_bStanding)
		{
			if (t < m_fNext)
				return;

			if (m_iPoint >= m_aDeckPoints.Count())
			{
				Finish();
				return;
			}

			m_Character = SpawnCharacter(m_aDeckPoints[m_iPoint]);
			m_bStanding = true;
			m_fCharacterStart = t;
			m_fNextLog = t;
			vector angles = m_Boat.GetAngles();
			Log(string.Format("event=deck_spawn index=%1 point=%2 boat_pitch=%3 boat_roll=%4", m_iPoint, m_aDeckPoints[m_iPoint], angles[0].ToString(-1, 2), angles[2].ToString(-1, 2)));
			return;
		}

		float standing = t - m_fCharacterStart;
		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, m_Boat);
		if (t >= m_fNextLog)
		{
			if (standing >= DENSE_LOG_SECONDS)
				m_fNextLog = t + LOG_INTERVAL;

			Log(string.Format("event=deck_character index=%1 t=%2 %3", m_iPoint, standing.ToString(-1, 2), state.Describe()));
		}

		if (standing < STAND_SECONDS && !state.IsDead())
			return;

		vector point = m_aDeckPoints[m_iPoint];
		Case("point_" + m_iPoint.ToString(), state.IsAlive() && state.IsNear(point, STAND_ACROSS, STAND_UP), string.Format("point=%1 stood_s=%2 %3", point, standing.ToString(-1, 1), state.Describe()));
		if (m_Character)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Character);

		m_Character = null;
		m_bStanding = false;
		m_iPoint++;
		m_fNext = t + 1;
	}

	//! Board at rest, then accelerate: dropping a character over a moving platform can miss it
	//! before the first ground contact, which is a spawning failure rather than a walking test.
	protected void UpdateUnderway(float t)
	{
		if (m_bUnderwayCasesDone)
		{
			if (t < m_fNext)
				return;
			Case("no_self_contacts", s_iOwnPartContacts == 0, "contacts=" + s_iOwnPartContacts.ToString());
			Case("no_empty_impact_sounds", s_iEmptyImpactSounds == 0, "events=" + s_iEmptyImpactSounds.ToString());
			m_Helm.SetThrottle(0);
			Finish();
			return;
		}
		if (t < 3)
			return;
		m_Helm.SetThrottle(1);
		if (m_fCruiseStart < 0)
		{
			if (m_Boat.GetPhysics().GetVelocity().Length() < 9)
			{
				if (t > 60)
					Fail("underway_speed_not_reached");
				return;
			}
			m_fCruiseStart = t;
		}
		float cruising = t - m_fCruiseStart;
		foreach (int index, IEntity character : m_aUnderwayCharacters)
		{
			CBMC_CharacterState state = CBMC_CharacterState.Read(character, m_Boat);
			if (cruising < 4)
				m_aWalkStarts[index] = state.m_vLocal;
			if (character)
			{
				CharacterControllerComponent controller = CharacterControllerComponent.Cast(character.FindComponent(CharacterControllerComponent));
				if (controller)
				{
					float walk = 0;
					vector direction = vector.Forward;
					if (cruising >= 4 && cruising < 5)
						walk = 1;
					if (cruising >= 6 && cruising < 7)
					{
						walk = 1;
						direction = -vector.Forward;
					}
					controller.SetMovement(walk, direction);
				}
			}
			if (cruising >= 4 && cruising < 6)
				m_aWalkDistances[index] = Math.Max(m_aWalkDistances[index], Math.AbsFloat(state.m_vLocal[2] - m_aWalkStarts[index][2]));
			if (cruising >= STAND_SECONDS)
			{
				bool pass = state.IsAlive() && state.IsNear(m_aDeckPoints[index], STAND_ACROSS, WALK_UP) && state.m_bLinked && !state.m_bRagdoll && state.m_fHealth >= 99.9 && m_aWalkDistances[index] > 0.4;
				Case("point_" + index.ToString(), pass, string.Format("point=%1 walked_m=%2 speed=%3 %4", m_aDeckPoints[index], m_aWalkDistances[index].ToString(-1, 2), m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 2), state.Describe()));
				if (character)
					SCR_EntityHelper.DeleteEntityAndChildren(character);
			}
		}
		if (cruising >= STAND_SECONDS)
		{
			m_aUnderwayCharacters.Clear();
			m_bUnderwayCasesDone = true;
			s_bOccupied = false;
			s_iEmptyImpactSounds = 0;
			m_fNext = t + 10;
		}
	}
}
