//! One character put onto the deck, and how it fares on the machine that watches it.
class CBMC_DeckArrival
{
	string Name;
	//! Where the character is to stand, in the ship's frame, and how far from it along the deck it may end.
	vector Target;
	float Across;
	IEntity Character;
	float From;
	float Health;
	bool Arrived;
	bool Hurt;
	float Strayed;
	float LinkedAfter = -1;
	float NextLog;
}

//! Characters put onto the deck of a ship under way, first on a straight course and then in a turn.
//! A connected player is moved there the ways a session moves one: Game Master's teleport, onto
//! clear deck, out of the sea, beside the parked helicopter and with the cursor on the helicopter
//! itself, and the debug camera's teleport. The server spawns bots there the ways scripts and Game
//! Master do, one of them dropped from above the deck ahead of the helicopter. Each must arrive
//! unhurt, stand on its place and still stand there WATCH_SECONDS on.
//! The player's arrivals are judged on its own machine and on the server.
class CBMC_DeckArrivalsCheck : CBMC_Check
{
	static const float CLIENT_CALM_SECONDS = 2;
	static const float UNDER_WAY_SPEED = 10;
	static const float CRUISE_TIMEOUT_SECONDS = 180;
	static const float TURN_SETTLE_SECONDS = 5;
	static const float SEA_SECONDS = 4;
	static const float WATCH_SECONDS = 6;
	static const float SETTLE_SECONDS = 1;
	static const float GAP_SECONDS = 0.5;
	//! Game Master's first order waits this long after it opens, for the server to know it open.
	static const float OPEN_SECONDS = 1.5;
	static const float STAGE_TIMEOUT_SECONDS = 120;
	static const float FIND_METRES = 5;
	//! How far from its place a character may end along the deck and up or down, and stray meanwhile.
	static const float AT_PLACE_ACROSS = 1.5;
	static const float AT_PLACE_UP = 0.3;
	static const float STRAY_LIMIT = 5;
	//! A cursor on the helicopter asks for the nearest clear deck beside it.
	static const float BESIDE_ACROSS = 6;
	//! A bot dropped from DROP_METRES above the deck falls for two thirds of a second while the ship
	//! runs on. Dropped DROP_AHEAD_METRES ahead of the helicopter, clear of its rotor, it is still in
	//! the air when the ship has carried the helicopter into it.
	static const float ASTERN_ACROSS = 12;
	static const float DROP_AHEAD_METRES = 9;
	static const float DROP_METRES = 2;
	static const float FINE_LOG_SECONDS = 1;
	static const float LOG_INTERVAL = 0.5;
	//! Client reports: CASE_PHASE plus a case's index as it starts, STAGE_PHASE plus a stage once done.
	static const int CASE_PHASE = 10;
	static const int STAGE_PHASE = 100;

	protected ref array<string> m_aPlayerCases = {"game_master_onto_deck", "game_master_from_sea", "game_master_beside_helicopter", "game_master_onto_helicopter", "debug_camera_onto_deck", "game_master_onto_deck_in_turn", "game_master_beside_helicopter_in_turn", "game_master_onto_helicopter_in_turn"};
	static const int STRAIGHT_CASES = 5;
	protected ref array<string> m_aBotCases = {"bot_spawned_on_deck", "bot_dropped_ahead_of_helicopter", "bot_spawned_beside_helicopter", "bot_placed_by_game_master"};

	protected Vehicle m_Helicopter;
	protected int m_iStage;
	protected float m_fStageFrom;
	protected float m_fRudder;
	protected ref array<ref CBMC_DeckArrival> m_aBots = {};
	protected ref CBMC_DeckArrival m_Player;
	protected int m_iClientPhase = -1;
	//! Client: the case in hand and how far it has got.
	protected int m_iCase;
	protected int m_iStep;
	protected float m_fStepFrom;
	protected bool m_bStraightReported;
	protected float m_fNextCase;
	protected float m_fOpenedAt = -1;

	//------------------------------------------------------------------------------------------------
	override bool RunsOnClients() { return true; }

	//------------------------------------------------------------------------------------------------
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient())
			return CLIENT_CALM_SECONDS;

		return 0;
	}

	//------------------------------------------------------------------------------------------------
	override protected void CalmSea()
	{
		// The world keeps its authored sea on both machines.
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		if (Replication.IsClient())
			return;

		CBM_DeckHierarchyBoatDriveComponent drive = CBM_DeckHierarchyBoatDriveComponent.Cast(m_Boat.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
		if (drive)
			drive.SetPaused(true);
		m_Helm.CBMC_SetCheckPhase(0);
		Log(string.Format("event=ready check=%1", m_sName));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (!m_Helicopter)
		{
			m_World.QueryEntitiesBySphere(m_Boat.CoordToParent(GetDeckSettings().m_vHelicopterSpot), FIND_METRES, AddHelicopter, null, EQueryEntitiesFlags.ALL);
			if (!m_Helicopter)
			{
				if (t > CRUISE_TIMEOUT_SECONDS)
					Fail("helicopter_not_found");
				return;
			}
		}
		if (Replication.IsClient())
			UpdateClient(t);
		else
			UpdateServer(t);
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddHelicopter(IEntity entity)
	{
		Vehicle vehicle = Vehicle.Cast(entity);
		if (!vehicle || !vehicle.FindComponent(VehicleHelicopterSimulation))
			return true;

		m_Helicopter = vehicle;
		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateServer(float t)
	{
		m_Helm.StartEngine();
		m_Helm.SetThrottle(1);
		m_Helm.SetRudder(m_fRudder);
		WatchPlayerOnServer(t);
		bool watching = m_Player != null;
		for (int index = m_aBots.Count() - 1; index >= 0; index--)
		{
			if (Watch(m_aBots[index], t, "server"))
			{
				SCR_EntityHelper.DeleteEntityAndChildren(m_aBots[index].Character);
				m_aBots.Remove(index);
			}
			else
				watching = true;
		}

		float speed = vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_Boat.GetTransformAxis(2));
		float yaw = Math.AbsFloat(m_Boat.GetPhysics().GetAngularVelocity()[1]) * Math.RAD2DEG;
		// Stages: 0 gathers way, 1 arrivals on a straight course, 2 turns, 3 arrivals in the turn.
		bool under = speed >= UNDER_WAY_SPEED && GetGame().GetPlayerManager().GetPlayerControlledEntity(CBM_DeckViewRecorderComponent.ActorPlayerId());
		if (m_iStage == 2)
			under = t - m_fStageFrom >= TURN_SETTLE_SECONDS && yaw >= 1;
		if (m_iStage == 0 || m_iStage == 2)
		{
			if (under)
			{
				m_iStage++;
				m_fStageFrom = t;
				SpawnBots(t, m_iStage == 3);
				m_Helm.CBMC_SetCheckPhase((m_iStage + 1) / 2);
				Log(string.Format("event=stage check=%1 stage=%2 t=%3 ship_speed=%4 yaw_dps=%5", m_sName, m_iStage, t.ToString(-1, 2), speed.ToString(-1, 2), yaw.ToString(-1, 2)));
			}
			else if (t - m_fStageFrom > CRUISE_TIMEOUT_SECONDS)
			{
				Case("ship_under_way", false, string.Format("stage=%1 ship_speed=%2 yaw_dps=%3", m_iStage, speed.ToString(-1, 2), yaw.ToString(-1, 2)));
				EndServer();
			}
			return;
		}

		bool clientDone = m_Helm.m_iCBMCClientPhase == STAGE_PHASE + (m_iStage + 1) / 2 || m_Helm.m_bCBMCClientEnded;
		if ((!clientDone || watching) && t - m_fStageFrom < STAGE_TIMEOUT_SECONDS)
			return;

		if (!clientDone)
			Case("client_finished_stage", false, string.Format("stage=%1 client_phase=%2", m_iStage, m_Helm.m_iCBMCClientPhase));
		if (m_iStage == 3 || !clientDone)
		{
			EndServer();
			return;
		}
		m_iStage = 2;
		m_fStageFrom = t;
		m_fRudder = 1;
	}

	//------------------------------------------------------------------------------------------------
	protected void EndServer()
	{
		m_Helm.CBMC_SetCheckPhase(3);
		Finish();
	}

	//------------------------------------------------------------------------------------------------
	//! The player's machine names each arrival as it starts; the server watches its own copy.
	protected void WatchPlayerOnServer(float t)
	{
		int phase = m_Helm.m_iCBMCClientPhase;
		if (phase != m_iClientPhase)
		{
			m_iClientPhase = phase;
			int index = phase - CASE_PHASE;
			if (index >= 0 && index < m_aPlayerCases.Count())
			{
				if (m_Player)
					Judge(m_Player, t, "server", "superseded=1");
				m_Player = StartArrival(m_aPlayerCases[index], GetGame().GetPlayerManager().GetPlayerControlledEntity(CBM_DeckViewRecorderComponent.ActorPlayerId()), t);
			}
		}
		if (m_Player && Watch(m_Player, t, "server"))
			m_Player = null;
	}

	//------------------------------------------------------------------------------------------------
	//! The deck under a point given in the ship's frame, in that frame; the point itself without one.
	protected vector OnDeck(vector local)
	{
		vector point, normal;
		if (CBM_DeckPlacement.Surface(m_World, m_Boat.CoordToParent(local), 4, point, normal))
			return m_Boat.CoordToLocal(point);

		return local;
	}

	//------------------------------------------------------------------------------------------------
	//! Where a case's character is to stand, in the ship's frame.
	protected vector PlaceOf(string name)
	{
		vector clear = GetDeckSettings().m_vArrivalPoint;
		if (name.Contains("bot_spawned_on_deck"))
			clear = clear + Vector(4, 0, 0);
		else if (name.Contains("bot_dropped_ahead_of_helicopter"))
			clear = m_Boat.CoordToLocal(m_Helicopter.CoordToParent(Vector(0, 0, DROP_AHEAD_METRES)));
		else if (name.Contains("bot_placed_by_game_master"))
			clear = clear + Vector(-4, 0, 0);
		else if (name.Contains("bot_spawned_beside_helicopter"))
			clear = m_Boat.CoordToLocal(m_Helicopter.CoordToParent(Vector(-2.5, 0, 1)));
		else if (name.Contains("beside_helicopter"))
			clear = m_Boat.CoordToLocal(m_Helicopter.CoordToParent(Vector(2.5, 0, 1)));
		else if (name.Contains("onto_helicopter"))
			clear = m_Boat.CoordToLocal(m_Helicopter.CoordToParent(Vector(0, 0, 1)));

		return OnDeck(clear);
	}

	//------------------------------------------------------------------------------------------------
	protected CBMC_DeckArrival StartArrival(string name, IEntity character, float t)
	{
		CBMC_DeckArrival arrival = new CBMC_DeckArrival();
		arrival.Name = name;
		arrival.Target = PlaceOf(name);
		arrival.Across = AT_PLACE_ACROSS;
		if (name.Contains("onto_helicopter"))
			arrival.Across = BESIDE_ACROSS;
		// Nothing carries a character a script drops from above the deck: it comes down astern.
		if (name.Contains("dropped"))
			arrival.Across = ASTERN_ACROSS;
		arrival.Character = character;
		arrival.From = t;
		arrival.NextLog = t;
		CBMC_CharacterState state = CBMC_CharacterState.Read(character, m_Boat);
		arrival.Health = state.m_fHealth;
		if (character)
		{
			if (!s_aWatchedCharacters)
				s_aWatchedCharacters = {};
			if (!s_aWatchedCharacters.Contains(character))
				s_aWatchedCharacters.Insert(character);
		}
		Log(string.Format("event=arrival_start check=%1 case=%2 target=%3 ship_speed=%4 %5 character=%6", m_sName, name, arrival.Target, m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 2), state.Describe(), character));
		return arrival;
	}

	//------------------------------------------------------------------------------------------------
	//! Follows an arrival for WATCH_SECONDS, or to its character's death. \return true once judged
	protected bool Watch(CBMC_DeckArrival arrival, float t, string peer)
	{
		float since = t - arrival.From;
		CBMC_CharacterState state = CBMC_CharacterState.Read(arrival.Character, m_Boat);
		float off = vector.Distance(state.m_vLocal, arrival.Target);
		arrival.Hurt = arrival.Hurt || !state.IsAlive() || state.m_bRagdoll || state.m_fHealth < arrival.Health - 0.1;
		// The move takes a network round trip, and the server eases its copy over to the new place.
		arrival.Arrived = arrival.Arrived || since > SETTLE_SECONDS;
		if (arrival.Arrived)
			arrival.Strayed = Math.Max(arrival.Strayed, off);
		// The deck link took them once they stand linked near their place.
		if (state.m_bLinked && arrival.LinkedAfter < 0 && off <= arrival.Across + 3)
			arrival.LinkedAfter = since;
		if (t >= arrival.NextLog)
		{
			arrival.NextLog = t + LOG_INTERVAL;
			if (since < FINE_LOG_SECONDS)
				arrival.NextLog = t;
			Log(string.Format("event=arrival check=%1 case=%2 peer=%3 t=%4 off=%5 %6", m_sName, arrival.Name, peer, since.ToString(-1, 3), off.ToString(-1, 2), state.Describe()));
		}
		if (since < WATCH_SECONDS && !state.IsDead())
			return false;

		Judge(arrival, t, peer, string.Empty);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void Judge(CBMC_DeckArrival arrival, float t, string peer, string note)
	{
		CBMC_CharacterState state = CBMC_CharacterState.Read(arrival.Character, m_Boat);
		bool pass = !arrival.Hurt && state.m_bLinked && !state.m_bSeated && state.IsNear(arrival.Target, arrival.Across, AT_PLACE_UP) && arrival.Strayed <= Math.Max(STRAY_LIMIT, arrival.Across);
		Case(arrival.Name + "_on_" + peer, pass, string.Format("target=%1 hurt=%2 strayed_m=%3 linked_after_s=%4 %5 %6", arrival.Target, arrival.Hurt, arrival.Strayed.ToString(-1, 2), arrival.LinkedAfter.ToString(-1, 2), state.Describe(), note));
	}

	//------------------------------------------------------------------------------------------------
	//! Bots arrive the ways a script puts one on a ship: spawned on the deck, dropped from above it and
	//! beside the helicopter, and spawned and then placed through Game Master's entity transform.
	protected void SpawnBots(float t, bool turning)
	{
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(m_Boat.FindComponent(CBM_DeckColliderComponent));
		foreach (string botCase : m_aBotCases)
		{
			string name = botCase;
			if (turning)
				name = botCase + "_in_turn";
			vector place = PlaceOf(name);
			vector spawn = place + Vector(0, 0.05, 0);
			if (name.Contains("dropped"))
				spawn = place + Vector(0, DROP_METRES, 0);
			IEntity bot = SpawnCharacter(spawn);
			if (!bot)
				return;

			AIControlComponent control = AIControlComponent.Cast(bot.FindComponent(AIControlComponent));
			if (control && control.GetAIAgent())
				control.GetAIAgent().DeactivateAI();
			SCR_EditableEntityComponent editable = SCR_EditableEntityComponent.GetEditableEntity(bot);
			if (name.Contains("placed_by_game_master") && editable && deck)
			{
				vector pose[4];
				bot.GetWorldTransform(pose);
				// Game Master commits a placed entity through this transform, with its deck named.
				SCR_RefPreviewEntity.s_CBMCommitDeck = deck;
				editable.SetTransform(pose, true);
				SCR_RefPreviewEntity.s_CBMCommitDeck = null;
			}
			m_aBots.Insert(StartArrival(name, bot, t));
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateClient(float t)
	{
		int phase = m_Helm.CBMC_GetCheckPhase();
		if (phase < 1)
			return;

		if (m_Player)
		{
			if (Watch(m_Player, t, "client"))
			{
				m_Player = null;
				m_iCase++;
				m_iStep = 0;
				m_fNextCase = t + GAP_SECONDS;
			}
			return;
		}
		// The server's watch of a case starts and ends a network trip after this machine's.
		if (t < m_fNextCase)
			return;
		if (phase >= 3 || m_iCase >= m_aPlayerCases.Count())
		{
			ReportClientPhase(STAGE_PHASE + 2);
			CloseGameMaster();
			Finish();
			return;
		}
		// The turn's cases wait for the server to turn the ship.
		if (phase < 2 && m_iCase >= STRAIGHT_CASES)
		{
			if (!m_bStraightReported)
				ReportClientPhase(STAGE_PHASE + 1);
			m_bStraightReported = true;
			return;
		}

		string name = m_aPlayerCases[m_iCase];
		ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!character || !CBMC_CharacterState.Read(character, m_Boat).IsAlive())
		{
			m_iStep = 0;
			return;
		}
		bool gameMaster = name.Contains("game_master");
		if (gameMaster && !OpenGameMaster(t))
		{
			if (m_fStepFrom == 0)
				m_fStepFrom = t;
			if (t - m_fStepFrom > 20)
			{
				Case(name + "_on_client", false, "game_master_did_not_open");
				m_iCase++;
				m_fStepFrom = 0;
			}
			return;
		}
		if (m_iStep == 0)
		{
			m_iStep = 2;
			m_fStepFrom = t;
			if (name.Contains("from_sea"))
			{
				vector sea = m_Boat.CoordToParent(Vector(-45, 0, 0));
				sea[1] = m_World.GetOceanBaseHeight() + 0.5;
				SCR_Global.TeleportPlayer(SCR_PlayerController.GetLocalPlayerId(), sea);
				m_iStep = 1;
				Log(string.Format("event=arrival_sea check=%1 case=%2 sea=%3", m_sName, name, sea));
			}
		}
		if (m_iStep == 1)
		{
			if (t - m_fStepFrom < SEA_SECONDS)
				return;
			Log(string.Format("event=arrival_sea check=%1 case=%2 swimming=%3 local=%4", m_sName, name, character.GetCharacterController().IsSwimming(), m_Boat.CoordToLocal(character.GetOrigin())));
			m_iStep = 2;
		}

		// The cursor's point, as Game Master reads it off the ship this machine draws.
		vector place = PlaceOf(name);
		vector cursor = m_Boat.CoordToParent(place);
		if (name.Contains("onto_helicopter"))
			cursor = CursorOnHelicopter();
		ReportClientPhase(CASE_PHASE + m_iCase);
		m_Player = StartArrival(name, character, t);
		m_fStepFrom = 0;
		if (gameMaster)
		{
			SCR_PlayersManagerEditorComponent players = SCR_PlayersManagerEditorComponent.Cast(SCR_BaseEditorComponent.GetInstance(SCR_PlayersManagerEditorComponent));
			if (players)
				players.TeleportPlayerToPosition(cursor);
		}
		else
			SCR_Global.TeleportLocalPlayer(cursor);
	}

	//------------------------------------------------------------------------------------------------
	protected bool OpenGameMaster(float t)
	{
		SCR_EditorManagerEntity editor = SCR_EditorManagerEntity.GetInstance();
		if (!editor)
			return false;
		if (editor.IsOpened() && !editor.IsInTransition())
		{
			if (m_fOpenedAt < 0)
				m_fOpenedAt = t;
			return t - m_fOpenedAt >= OPEN_SECONDS;
		}
		if (!editor.IsInTransition())
			editor.Open();
		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Where a cursor over the helicopter rests, read from above as Game Master's camera sees it.
	protected vector CursorOnHelicopter()
	{
		TraceParam trace = new TraceParam();
		trace.Start = m_Helicopter.CoordToParent(Vector(0, 8, 1));
		trace.End = m_Helicopter.CoordToParent(Vector(0, -1, 1));
		trace.Flags = TraceFlags.ENTS;
		trace.LayerMask = TRACE_LAYER_CAMERA;
		float hit = m_World.TraceMove(trace, null);
		return trace.Start + (trace.End - trace.Start) * hit;
	}

	//------------------------------------------------------------------------------------------------
	protected void CloseGameMaster()
	{
		SCR_EditorManagerEntity editor = SCR_EditorManagerEntity.GetInstance();
		if (editor && editor.IsOpened())
			editor.Close();
	}
}
