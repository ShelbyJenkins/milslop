//! VoroDeploy deck spawn and real-client respawn at rest, underway, and during both turns.
//! Each peer observes the character before the server advances to the next spawn.
class CBMC_SpawnPointCheck : CBMC_Check
{
	static const float STAND_SECONDS = 10;
	static const float DRIVE_SECONDS = 20;
	//! How far a character may end from the spawn point along the deck and up or down.
	static const float AT_SPAWN_ACROSS = 1.5;
	static const float AT_SPAWN_UP = 0.3;
	//! How far from the spawn point a character may be at any time of its stand, metres.
	static const float STRAY_LIMIT = 5;
	static const float LOG_INTERVAL = 0.5;
	//! Seconds after a spawn in which the character is logged every frame.
	static const float FINE_LOG_SECONDS = 1;
	//! Seconds a spawn point has to give a character over.
	static const float GIVE_OVER_SECONDS = 30;
	//! Seconds a player has to deploy, or to respawn.
	static const float PLAYER_WAIT_SECONDS = 180;
	//! Minimum speed before starting a turning respawn.
	static const float UNDER_WAY_SPEED = 3;

	protected CBM_SpawnLogic m_SpawnLogic;
	protected ref CBM_SpawnContext m_BotSpawn;
	protected ref VDEP_SpawnResult m_Result;
	protected vector m_vSpawnLocal;
	protected ref array<string> m_aCases = {"at_rest", "after_death", "under_way", "turn_port", "turn_starboard"};
	protected IEntity m_Corpse;
	protected bool m_bCaseJudged;
	protected bool m_bHurt;
	protected int m_iCase;
	protected bool m_bPlayer;
	protected IEntity m_Character;
	protected float m_fCaseStart = -1;
	protected float m_fSpawnSpeed;
	//! Seconds after the spawn at which the spawn point gave the character over; -1 until it does.
	protected float m_fGivenOver = -1;
	//! The farthest the case's character has been from the spawn point, metres.
	protected float m_fStrayed;
	protected float m_fNext;
	protected float m_fNextLog;
	//! When the server began to wait for the player's character.
	protected float m_fAwaited;

	//------------------------------------------------------------------------------------------------
	override bool RunsOnClients()
	{
		return System.IsCLIParam("cbmcSpawnPlayer");
	}

	//------------------------------------------------------------------------------------------------
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient())
			return 2;

		return super.GetCalmSeconds();
	}

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		m_bPlayer = System.IsCLIParam("cbmcSpawnPlayer");
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		CBM_DeckHierarchyBoatDriveComponent drive = CBM_DeckHierarchyBoatDriveComponent.Cast(m_Boat.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
		if (drive)
			drive.SetPaused(true);
		SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.Cast(GetGame().GetGameMode().FindComponent(SCR_RespawnSystemComponent));
		if (respawn)
			m_SpawnLogic = CBM_SpawnLogic.Cast(respawn.GetSpawnLogic());
		if (!m_SpawnLogic)
		{
			Fail("no_vorodeploy_spawn_logic");
			return;
		}
		if (!Replication.IsClient())
		{
			m_Helm.SetThrottle(0);
			m_Boat.GetPhysics().SetVelocity(vector.Zero);
			m_Helm.CBMC_SetCheckPhase(0);
			CheckSpawnAreas();
		}
		Log("event=spawn_service provider=VoroDeploy");
		if (m_bPlayer && !Replication.IsClient())
			Log("event=ready check=spawnpoint");
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (Replication.IsClient())
		{
			UpdateClient(t);
			return;
		}

		if (m_fCaseStart < 0)
		{
			if (t < m_fNext)
				return;

			if (m_iCase >= m_aCases.Count())
			{
				Finish();
				return;
			}
			if (m_iCase >= 3)
			{
				float direction = -1;
				if (m_iCase == 4) direction = 1;
				float yaw = m_Boat.GetPhysics().GetAngularVelocity()[1] * Math.RAD2DEG;
				if (m_Boat.GetPhysics().GetVelocity().Length() < UNDER_WAY_SPEED || yaw * direction < 1)
				{
					if (t - m_fNext > 30) Fail("turn_not_established case=" + m_aCases[m_iCase]);
					return;
				}
			}

			m_Character = SpawnCase(t);
			if (!m_Character)
				return;

			vector expected = m_Result.m_vPosition;
			if (!m_Result.m_Surface || !m_Result.m_Surface.TryGetCurrentPosition(m_Result.m_vSurfaceLocalPosition, expected))
			{
				Fail("spawn_missing_ship_surface");
				return;
			}
			m_vSpawnLocal = m_Boat.CoordToLocal(expected);
			m_Helm.CBMC_SetReference(m_vSpawnLocal);
			m_fSpawnSpeed = m_Boat.GetPhysics().GetVelocity().Length();
			m_fCaseStart = t;
			m_fGivenOver = -1;
			m_fStrayed = 0;
			m_fNextLog = t;
			m_bCaseJudged = false;
			m_bHurt = false;
			Log(string.Format("event=spawn case=%1 position=%2 rotation=%3 boat_speed=%4", m_aCases[m_iCase], m_Character.GetOrigin(), m_Character.GetAngles(), m_fSpawnSpeed.ToString(-1, 2)));
			return;
		}

		float standing = t - m_fCaseStart;
		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, m_Boat);
		m_bHurt = m_bHurt || !state.IsAlive() || state.m_bRagdoll || state.m_fHealth < 99.9;
		if (m_fGivenOver < 0 && m_Character && IsGivenOver())
		{
			m_fGivenOver = standing;
			Log(string.Format("event=spawn_given_over case=%1 t=%2 %3", m_aCases[m_iCase], standing.ToString(-1, 2), state.Describe()));
		}

		LogCharacter(t, standing, state);
		if (m_Character)
			m_fStrayed = Math.Max(m_fStrayed, vector.Distance(state.m_vLocal, m_vSpawnLocal));

		bool stood = m_fGivenOver >= 0 && standing - m_fGivenOver >= STAND_SECONDS;
		bool kept = m_fGivenOver < 0 && standing >= GIVE_OVER_SECONDS;
		if (!stood && !kept && !state.IsDead())
			return;

		if (!m_bCaseJudged)
		{
			bool pass = !m_bHurt && state.m_bLinked && !state.m_bSeated && m_fGivenOver >= 0 && m_fStrayed <= STRAY_LIMIT && state.IsNear(m_vSpawnLocal, AT_SPAWN_ACROSS, AT_SPAWN_UP);
			Case(m_aCases[m_iCase], pass, string.Format("spawn_local=%1 boat_speed=%2 given_over=%3 strayed=%4 %5", m_vSpawnLocal, m_fSpawnSpeed, m_fGivenOver, m_fStrayed, state.Describe()));
			m_bCaseJudged = true;
		}
		if (m_bPlayer && m_Helm.m_iCBMCClientPhase < m_iCase)
		{
			if (standing > PLAYER_WAIT_SECONDS) Fail("client_did_not_observe_respawn");
			return;
		}
		if (m_iCase == 0)
		{
			m_Corpse = m_Character;
			Case("living_participant", IsParticipant(m_Corpse), "before_death");
			SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(m_Corpse.FindComponent(SCR_DamageManagerComponent));
			damage.GetDefaultHitZone().SetHealth(0);
			m_Character = null;
			m_BotSpawn = null;
		}
		else if (m_iCase == 1)
		{
			Case("corpse_retained", m_Corpse && !m_Corpse.IsDeleted() && CBMC_CharacterState.Read(m_Corpse, m_Boat).IsDead(), "replacement_spawned_at_rest");
			Case("corpse_not_participant", m_Corpse && !IsParticipant(m_Corpse), "after_death");
			SCR_EntityHelper.DeleteEntityAndChildren(m_Corpse);
			m_Corpse = null;
		}
		// A player's live character stays until the next case, whose deletion starts a respawn.
		if (m_Character && !m_bPlayer)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(m_Character);
			m_Character = null;
			m_BotSpawn = null;
		}

		m_fCaseStart = -1;
		m_iCase++;
		m_Helm.CBMC_SetCheckPhase(m_iCase);
		m_fNext = t + 1;
		if (m_iCase < m_aCases.Count() && m_aCases[m_iCase] == "under_way")
		{
			m_Helm.StartEngine();
			m_Helm.SetThrottle(1);
			m_fNext = t + DRIVE_SECONDS;
			Log(string.Format("event=drive throttle=1 seconds=%1 handling=%2", DRIVE_SECONDS, m_Helm.GetHandling()));
		}
		else if (m_iCase == 3 || m_iCase == 4)
		{
			float rudder = -1;
			if (m_iCase == 4) rudder = 1;
			m_Helm.SetRudder(rudder);
			m_fNext = t + 5;
		}
	}

	protected bool IsParticipant(IEntity entity)
	{
		VDEP_PlayAreaRect area = new VDEP_PlayAreaRect();
		area.SetCentre(entity.GetOrigin());
		area.SetHalfExtents(2, 2);
		VDEP_SpawnParticipantSnapshot snapshot;
		CBM_SpawnParticipants participants = new CBM_SpawnParticipants();
		participants.Collect(new VDEP_SpawnRequest(), area, snapshot);
		foreach (VDEP_SpawnParticipant participant : snapshot.m_aEnemies)
			if (participant.m_Entity == entity) return true;
		return false;
	}

	protected void CheckSpawnAreas()
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Boat.GetWorldTransform(params.Transform);
		params.Transform[3] = params.Transform[3] + Vector(500, 0, 0);
		IEntity otherBoat = GetGame().SpawnEntityPrefab(Resource.Load(m_Prefab), m_World, params);
		array<IEntity> areas = {};
		array<IEntity> boats = {m_Boat, otherBoat};
		foreach (IEntity boat : boats)
		{
			if (!boat) continue;
			params.Parent = boat;
			params.TransformMode = ETransformMode.LOCAL;
			Math3D.MatrixIdentity4(params.Transform);
			areas.Insert(GetGame().SpawnEntityPrefab(Resource.Load("{C8629B0F1CF34822}Prefabs/Spawning/CBM_SpawnArea.et"), m_World, params));
		}
		array<ref VDEP_SpawnArenaConfig> configs = {};
		int arenaCount, bindingCount, sameShip, otherShip;
		string failure;
		bool compiled = VDEP_TeamSpawnWorldAuthoring.Apply(m_World, configs, new CBM_SpawnAreas(), arenaCount, bindingCount, failure);
		VDEP_TeamSpawnAreaRouter router = new VDEP_TeamSpawnAreaRouter();
		compiled = compiled && router.Compile(configs);
		foreach (VDEP_SpawnArenaConfig config : configs)
		{
			if (!config.m_aTeamBindings) continue;
			foreach (VDEP_TeamSpawnAreaBinding binding : config.m_aTeamBindings)
			{
				if (!binding) continue;
				foreach (VDEP_TeamSpawnRegionBinding region : binding.m_aRegions)
				{
					if (!region.m_SourceEntity) continue;
					Vehicle ship = region.m_SourceEntity.GetSpawnVehicle();
					if (ship == m_Boat) sameShip++;
					if (otherBoat && ship == otherBoat) otherShip++;
				}
			}
		}
		Case("multiple_spawn_areas", compiled && arenaCount == 1 && sameShip >= 2 && otherShip == 1,
			string.Format("arenas=%1 same_ship=%2 other_ship=%3 reason=%4", arenaCount, sameShip, otherShip, failure));
		foreach (IEntity area : areas) SCR_EntityHelper.DeleteEntityAndChildren(area);
		SCR_EntityHelper.DeleteEntityAndChildren(otherBoat);
	}

	//------------------------------------------------------------------------------------------------
	//! Both bots and players use the scenario's VoroDeploy service; await its committed body.
	//! Players deploy on connecting and again after their previous character is deleted.
	//! \return null while the player's character is awaited, or after failing the check
	protected IEntity SpawnCase(float t)
	{
		if (!m_bPlayer)
		{
			if (!m_BotSpawn)
				m_BotSpawn = m_SpawnLogic.SpawnBot(m_CharacterPrefab);
			if (!m_BotSpawn)
				return null;
			if (m_BotSpawn.m_bFailed)
			{
				Fail("bot_spawn_request_failed");
				return null;
			}
			if (!m_BotSpawn.m_Result)
				return null;
			m_Result = m_BotSpawn.m_Result;
			ChimeraCharacter bot = ChimeraCharacter.Cast(m_BotSpawn.m_Entity);
			AIControlComponent control = AIControlComponent.Cast(bot.FindComponent(AIControlComponent));
			if (control && control.GetAIAgent()) control.GetAIAgent().DeactivateAI();
			if (!s_aWatchedCharacters) s_aWatchedCharacters = {};
			s_aWatchedCharacters.Insert(bot);
			return bot;
		}

		if (m_Character)
		{
			// The spawn logic respawns the player inside the deletion.
			m_fAwaited = t;
			SCR_EntityHelper.DeleteEntityAndChildren(m_Character);
			m_Character = null;
		}

		IEntity actor = GetGame().GetPlayerManager().GetPlayerControlledEntity(CBM_DeckViewRecorderComponent.ActorPlayerId());
		CBM_SpawnContext spawn = m_SpawnLogic.GetPlayerSpawn(CBM_DeckViewRecorderComponent.ActorPlayerId());
		if (!actor || actor == m_Corpse || actor.IsDeleted() || !spawn || !spawn.m_bPossessed || spawn.m_Entity != actor || !spawn.m_Result)
		{
			if (t - m_fAwaited > PLAYER_WAIT_SECONDS)
				Fail("player_never_spawned case=" + m_aCases[m_iCase]);

			return null;
		}

		m_Result = spawn.m_Result;
		if (!s_aWatchedCharacters)
			s_aWatchedCharacters = {};

		s_aWatchedCharacters.Insert(actor);
		return actor;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the case's character has been given over: a bot once its surface would let a
	//! respawn end, a player's once the player controls it.
	protected bool IsGivenOver()
	{
		if (m_bPlayer)
			return GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(m_Character) > 0;

		return m_Result && m_Result.m_Surface && m_Result.m_Surface.IsReadyForPossession(m_Character);
	}

	//------------------------------------------------------------------------------------------------
	protected void LogCharacter(float t, float standing, CBMC_CharacterState state)
	{
		if (t < m_fNextLog)
			return;

		m_fNextLog = t + LOG_INTERVAL;
		if (standing < FINE_LOG_SECONDS)
			m_fNextLog = t;

		Log(string.Format("event=spawn_character case=%1 t=%2 %3", m_aCases[m_iCase], standing.ToString(-1, 2), state.Describe()));
	}

	//------------------------------------------------------------------------------------------------
	//! Each new controlled character is judged before acknowledging the server's next respawn.
	protected void UpdateClient(float t)
	{
		IEntity character = SCR_PlayerController.GetLocalControlledEntity();
		// The server has deleted the character, or its case is judged: the next is awaited.
		bool waiting = !character || (character == m_Character && m_fCaseStart < 0);
		if (waiting)
		{
			m_Character = character;
			m_fCaseStart = -1;
			if (t > PLAYER_WAIT_SECONDS + 120)
				Fail("no_respawn_under_way");

			return;
		}

		if (character != m_Character)
		{
			m_Character = character;
			m_fSpawnSpeed = m_Boat.GetPhysics().GetVelocity().Length();
			m_iCase = m_Helm.CBMC_GetCheckPhase();
			if (m_iCase < 0 || m_iCase >= m_aCases.Count())
			{
				Fail("invalid_respawn_phase");
				return;
			}
			m_bHurt = false;
			m_vSpawnLocal = m_Helm.m_vCBMCReference;

			m_fCaseStart = t;
			m_fStrayed = 0;
			m_fNextLog = t;
			Log(string.Format("event=spawn case=%1 position=%2 rotation=%3 boat_speed=%4", m_aCases[m_iCase], m_Character.GetOrigin(), m_Character.GetAngles(), m_fSpawnSpeed.ToString(-1, 2)));
			return;
		}

		float standing = t - m_fCaseStart;
		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, m_Boat);
		LogCharacter(t, standing, state);
		m_bHurt = m_bHurt || !state.IsAlive() || state.m_bRagdoll || state.m_fHealth < 99.9;
		m_fStrayed = Math.Max(m_fStrayed, vector.Distance(state.m_vLocal, m_vSpawnLocal));
		if (standing < STAND_SECONDS && !state.IsDead())
			return;

		bool pass = !m_bHurt && state.m_bLinked && !state.m_bSeated && m_fStrayed <= STRAY_LIMIT && state.IsNear(m_vSpawnLocal, AT_SPAWN_ACROSS, AT_SPAWN_UP);
		Case(m_aCases[m_iCase], pass, string.Format("spawn_local=%1 boat_speed=%2 strayed=%3 %4", m_vSpawnLocal, m_fSpawnSpeed.ToString(-1, 2), m_fStrayed.ToString(-1, 2), state.Describe()));
		ReportClientPhase(m_iCase);
		m_fCaseStart = -1;
		if (m_iCase == m_aCases.Count() - 1)
			Finish();
	}
}
