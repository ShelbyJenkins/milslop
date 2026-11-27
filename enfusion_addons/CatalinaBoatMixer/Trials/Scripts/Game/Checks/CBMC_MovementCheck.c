//! Catalina Boat Mixer - Movement Check
//! ===========================
//!
//! Proves that people aboard a moving boat stay aboard and unhurt. The boat's test layout, the
//! CBMC_TestMarkerComponent entities under the boat in its free-drive world, says where: a bot
//! stands on every spot, walks every route end to end and back, and gets in and out of every seat
//! while the helm drives the profile every boat gets: at rest, ahead from rest, cruising, hard to
//! port, hard to starboard, a crash stop, and at rest again.
//!
//! A bot passes while it lives, never falls unconscious, never ragdolls, keeps its health and stays
//! where its marker puts it: a spot bot near its spot, a route bot near its route, and a seat bot,
//! JUDGE_SECONDS after it leaves the seat, where the boat put it. The first time a bot breaks one
//! of those rules logs a CBMC event=movement_incident line with the phase and the boat's speed. A
//! spot or route is one case over the whole drive; each exit from a seat is a case of its own,
//! named for its way out and the phase it happened in, so a seat that only hurts at speed shows as
//! such. Seats whose doors let out beside each other take turns, so that each exit is judged with
//! its door clear. Positions are judged in the boat's frame, averaged over SMOOTH_SECONDS: a
//! character and the boat it stands on are read a physics step apart now and then, which at speed
//! moves a single reading by a step's travel.
//!
//! With -cbmcMovementMarkers=<label>[,<label>] only the named markers get a bot, which shows what
//! one seat, spot or route does with nobody else aboard.
//!
//! With -cbmcMovementPlayer=<label> a player's character takes that marker's role instead of a bot.
//! With a player in a seat's role the bot of every other seat gets in once and sits through the
//! drive, so the player leaves the seat of a full boat.
//! The machine that controls the character drives it, by injected movement input and the seat's
//! own actions, and judges it; a dedicated server judges its life and health too, which it owns.
//! The server logs CBMC event=ready and waits for the player before the drive, and replicates the
//! phase through the helm.
class CBMC_MovementCheck : CBMC_Check
{
	//! Seconds into the first phase before the bots spawn; a player first moves to its marker.
	static const float SPAWN_DELAY = 1;
	static const float PLAYER_SPAWN_DELAY = 5;
	//! Seconds a new bot has to land on the deck before it is judged.
	static const float GRACE_SECONDS = 2;
	static const float PLAYER_WAIT_SECONDS = 180;
	//! Seconds after the drive for seat bots to finish the exit they are in.
	static const float WIND_DOWN_SECONDS = 15;
	static const float LOG_INTERVAL = 0.5;
	static const float SMOOTH_SECONDS = 0.2;
	//! Seats whose doors let out within this distance of each other share a door area.
	static const float SHARED_DOOR_DISTANCE = 1;
	//! Seconds a door area stays closed after the bot that was out sits again: the engine puts a
	//! character who leaves a seat on top of one still at the door.
	static const float DOOR_CLEAR_SECONDS = 1;

	protected ref array<string> m_aPhaseNames = {"rest", "ahead", "cruise", "turn_port", "turn_starboard", "crash_stop", "stopped"};
	protected ref array<float> m_aPhaseSeconds = {16, 20, 10, 12, 12, 12, 8};
	protected ref array<float> m_aPhaseThrottle = {0, 1, 1, 1, 1, -1, 0};
	protected ref array<float> m_aPhaseRudder = {0, 0, 0, -1, 1, 0, 0};

	protected ref array<CBMC_TestSpotComponent> m_aSpots = {};
	protected ref array<CBMC_TestRouteComponent> m_aRoutes = {};
	protected ref array<CBMC_TestSeatComponent> m_aSeats = {};
	protected ref array<ref CBMC_MovementActor> m_aActors = {};
	protected ref array<BaseCompartmentSlot> m_aClaimedSlots = {};

	protected string m_sPlayerLabel;
	protected ref array<string> m_aOnlyLabels = {};
	protected IEntity m_Player;
	protected int m_iPhase = -1;
	protected float m_fPhaseStart;
	protected bool m_bActorsSpawned;
	protected float m_fDriveEnd = -1;
	protected float m_fNextLog;

	//------------------------------------------------------------------------------------------------
	override bool RunsOnClients()
	{
		return true;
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
		System.GetCLIParam("cbmcMovementPlayer", m_sPlayerLabel);
		string only;
		System.GetCLIParam("cbmcMovementMarkers", only);
		only.Split(",", m_aOnlyLabels, true);
		if (Replication.IsClient() && m_sPlayerLabel.IsEmpty())
		{
			Fail("client_without_player_marker");
			return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	string GetPhaseName()
	{
		if (m_iPhase < 0)
			return "waiting";

		if (m_iPhase >= m_aPhaseNames.Count())
			return "done";

		return m_aPhaseNames[m_iPhase];
	}

	//------------------------------------------------------------------------------------------------
	float GetBoatSpeed()
	{
		if (!m_Boat || !m_Boat.GetPhysics())
			return 0;

		return m_Boat.GetPhysics().GetVelocity().Length();
	}

	//------------------------------------------------------------------------------------------------
	IEntity GetBoat()
	{
		return m_Boat;
	}

	//------------------------------------------------------------------------------------------------
	bool IsDriveOver()
	{
		return m_iPhase >= m_aPhaseNames.Count();
	}

	//------------------------------------------------------------------------------------------------
	//! Records a case for an actor.
	void Report(string caseName, bool pass, string details)
	{
		Case(caseName, pass, details);
	}

	//------------------------------------------------------------------------------------------------
	//! Deletes a bot and spawns a new one at a boat-local point. \return null after failing the check
	IEntity ReplaceBot(IEntity bot, vector local)
	{
		if (bot)
			SCR_EntityHelper.DeleteEntityAndChildren(bot);

		return SpawnCharacter(local);
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		CBM_DeckHierarchyBoatDriveComponent drive = CBM_DeckHierarchyBoatDriveComponent.Cast(m_Boat.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
		if (drive)
			drive.SetPaused(true);
		CollectMarkers(m_Boat);
		Log(string.Format("event=movement_markers spots=%1 routes=%2 seats=%3 player=%4", m_aSpots.Count(), m_aRoutes.Count(), m_aSeats.Count(), m_sPlayerLabel));
		if (m_aSpots.IsEmpty() && m_aRoutes.IsEmpty() && m_aSeats.IsEmpty())
		{
			Fail("no_test_markers");
			return;
		}

		array<string> named = {};
		named.Copy(m_aOnlyLabels);
		if (!m_sPlayerLabel.IsEmpty())
			named.Insert(m_sPlayerLabel);

		foreach (string label : named)
		{
			if (FindMarker(label))
				continue;

			Fail("no_marker_named label=" + label);
			return;
		}

		if (Replication.IsClient())
			return;

		CBMC_Beaching.s_bDriveUnderCaptain = true;
		m_Helm.StartEngine();
		m_Helm.SetThrottle(0);
		m_Helm.SetRudder(0);
		if (!m_sPlayerLabel.IsEmpty())
		{
			Log("event=ready check=movement player=" + m_sPlayerLabel);
			return;
		}

		StartPhase(0, 0);
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (Replication.IsClient())
		{
			UpdateClient(t);
			return;
		}

		if (m_iPhase < 0)
		{
			m_Player = FindPlayerCharacter();
			CBMC_CharacterState playerState = CBMC_CharacterState.Read(m_Player, m_Boat);
			if (playerState.IsAlive())
				StartPhase(0, t);
			else if (t > PLAYER_WAIT_SECONDS)
				Fail("player_never_deployed");

			return;
		}

		float spawnDelay = SPAWN_DELAY;
		if (!m_sPlayerLabel.IsEmpty())
			spawnDelay = PLAYER_SPAWN_DELAY;

		if (!m_bActorsSpawned && t - m_fPhaseStart >= spawnDelay)
		{
			SpawnActors(t);
			if (m_bFinished)
				return;
		}

		if (!IsDriveOver())
		{
			Drive();
			if (t - m_fPhaseStart >= m_aPhaseSeconds[m_iPhase])
				StartPhase(m_iPhase + 1, t);
		}

		UpdateActors(t);
		if (!IsDriveOver())
			return;

		if (m_fDriveEnd < 0)
			m_fDriveEnd = t;

		// A connected player's machine judges its last exit after the server's drive ends, so the
		// server keeps its bots for the whole wind-down.
		bool actorsDone = AreActorsDone() && m_sPlayerLabel.IsEmpty();
		if (actorsDone || t - m_fDriveEnd >= WIND_DOWN_SECONDS)
		{
			ReportRun();
			Finish();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A player's machine: takes the player marker's role once the server starts the drive, and
	//! ends when the drive is over and the role has finished its last exit.
	protected void UpdateClient(float t)
	{
		m_iPhase = m_Helm.CBMC_GetCheckPhase();
		if (!m_bActorsSpawned)
		{
			if (m_iPhase < 0)
			{
				if (t > PLAYER_WAIT_SECONDS + 60)
					Fail("drive_never_started");

				return;
			}

			IEntity character = SCR_PlayerController.GetLocalControlledEntity();
			if (!character)
			{
				if (t > PLAYER_WAIT_SECONDS + 60)
					Fail("no_local_player");

				return;
			}

			CBMC_MovementActor actor = CreateActor(FindMarker(m_sPlayerLabel), "player_" + m_sPlayerLabel, character, t);
			if (!actor)
			{
				Fail("player_role_not_taken label=" + m_sPlayerLabel);
				return;
			}

			m_bActorsSpawned = true;
		}

		UpdateActors(t);
		if (IsDriveOver() && AreActorsDone())
		{
			ReportRun();
			Finish();
		}
		else if (t > PLAYER_WAIT_SECONDS + 300)
		{
			Fail("client_role_unfinished phase=" + GetPhaseName());
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void StartPhase(int phase, float t)
	{
		m_iPhase = phase;
		m_fPhaseStart = t;
		m_Helm.CBMC_SetCheckPhase(phase);
		vector angles = m_Boat.GetAngles();
		Log(string.Format("event=movement_phase phase=%1 t=%2 speed=%3 heading=%4 pitch=%5 roll=%6", GetPhaseName(), t.ToString(-1, 2), GetBoatSpeed().ToString(-1, 2), angles[1].ToString(-1, 1), angles[0].ToString(-1, 2), angles[2].ToString(-1, 2)));
	}

	//------------------------------------------------------------------------------------------------
	//! Gives the phase's orders every frame; an engine whose start failed is started again.
	protected void Drive()
	{
		float throttle = m_aPhaseThrottle[m_iPhase];
		CarControllerComponent controller = CarControllerComponent.Cast(m_Boat.FindComponent(CarControllerComponent));
		if (throttle != 0 && controller && !controller.IsEngineOn())
			m_Helm.StartEngine();

		m_Helm.SetThrottle(throttle);
		m_Helm.SetRudder(m_aPhaseRudder[m_iPhase]);
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateActors(float t)
	{
		foreach (CBMC_MovementActor actor : m_aActors)
		{
			actor.Update(this, t);
		}

		if (t < m_fNextLog)
			return;

		m_fNextLog = t + LOG_INTERVAL;
		foreach (CBMC_MovementActor logged : m_aActors)
		{
			CBMC_CharacterState state = CBMC_CharacterState.Read(logged.m_Character, m_Boat);
			Log(string.Format("event=movement_actor actor=%1 phase=%2 t=%3 speed=%4 %5", logged.m_sName, GetPhaseName(), t.ToString(-1, 2), GetBoatSpeed().ToString(-1, 2), state.Describe()));
		}
	}

	//------------------------------------------------------------------------------------------------
	protected bool AreActorsDone()
	{
		foreach (CBMC_MovementActor actor : m_aActors)
		{
			if (!actor.IsDone())
				return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The whole-drive cases: every spot and route actor.
	protected void ReportRun()
	{
		foreach (CBMC_MovementActor actor : m_aActors)
		{
			actor.ReportRun(this);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Finds the markers among the boat's descendants, in hierarchy order.
	protected void CollectMarkers(IEntity entity)
	{
		IEntity child = entity.GetChildren();
		while (child)
		{
			CBMC_TestMarkerComponent marker = CBMC_TestMarkerComponent.Cast(child.FindComponent(CBMC_TestMarkerComponent));
			if (CBMC_TestSpotComponent.Cast(marker))
				m_aSpots.Insert(CBMC_TestSpotComponent.Cast(marker));
			else if (CBMC_TestRouteComponent.Cast(marker))
				m_aRoutes.Insert(CBMC_TestRouteComponent.Cast(marker));
			else if (CBMC_TestSeatComponent.Cast(marker))
				m_aSeats.Insert(CBMC_TestSeatComponent.Cast(marker));

			CollectMarkers(child);
			child = child.GetSibling();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A marker's label, or its kind and its place among the boat's markers of that kind.
	string GetMarkerLabel(CBMC_TestMarkerComponent marker)
	{
		if (!marker.GetLabel().IsEmpty())
			return marker.GetLabel();

		if (CBMC_TestSpotComponent.Cast(marker))
			return "spot" + m_aSpots.Find(CBMC_TestSpotComponent.Cast(marker));

		if (CBMC_TestRouteComponent.Cast(marker))
			return "route" + m_aRoutes.Find(CBMC_TestRouteComponent.Cast(marker));

		return "seat" + m_aSeats.Find(CBMC_TestSeatComponent.Cast(marker));
	}

	//------------------------------------------------------------------------------------------------
	protected CBMC_TestMarkerComponent FindMarker(string label)
	{
		foreach (CBMC_TestSpotComponent spot : m_aSpots)
		{
			if (GetMarkerLabel(spot) == label)
				return spot;
		}

		foreach (CBMC_TestRouteComponent route : m_aRoutes)
		{
			if (GetMarkerLabel(route) == label)
				return route;
		}

		foreach (CBMC_TestSeatComponent seat : m_aSeats)
		{
			if (GetMarkerLabel(seat) == label)
				return seat;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! The designated actor; other connected players only observe.
	protected IEntity FindPlayerCharacter()
	{
		return GetGame().GetPlayerManager().GetPlayerControlledEntity(CBM_DeckViewRecorderComponent.ActorPlayerId());
	}

	//------------------------------------------------------------------------------------------------
	//! Spawns a bot for every marker, but the player's, and starts the player's role where its
	//! character is controlled here, or watches its life and health where it is not. With a player
	//! in a seat's role, the bots of the other seats sit through the drive.
	protected void SpawnActors(float t)
	{
		m_bActorsSpawned = true;
		if (!s_aWatchedCharacters)
			s_aWatchedCharacters = {};

		array<CBMC_TestMarkerComponent> markers = {};
		foreach (CBMC_TestSpotComponent spot : m_aSpots)
		{
			markers.Insert(spot);
		}

		foreach (CBMC_TestRouteComponent route : m_aRoutes)
		{
			markers.Insert(route);
		}

		foreach (CBMC_TestSeatComponent seat : m_aSeats)
		{
			markers.Insert(seat);
		}

		bool playerSits = CBMC_TestSeatComponent.Cast(FindMarker(m_sPlayerLabel)) != null;
		foreach (CBMC_TestMarkerComponent marker : markers)
		{
			string label = GetMarkerLabel(marker);
			if (label != m_sPlayerLabel)
			{
				if (!m_aOnlyLabels.IsEmpty() && !m_aOnlyLabels.Contains(label))
					continue;

				CBMC_MovementSeatActor sitter = CBMC_MovementSeatActor.Cast(CreateActor(marker, label, null, t));
				if (m_bFinished)
					return;

				if (sitter && playerSits)
					sitter.m_bStays = true;

				continue;
			}

			if (m_Player == SCR_PlayerController.GetLocalControlledEntity())
			{
				if (!CreateActor(marker, "player_" + label, m_Player, t))
					return;

				continue;
			}

			CBMC_MovementActor watcher = new CBMC_MovementActor();
			watcher.m_sName = "player_" + label + "_server";
			watcher.m_Character = m_Player;
			watcher.m_fSpawnedAt = t;
			watcher.m_bLifeOnly = true;
			m_aActors.Insert(watcher);
			s_aWatchedCharacters.Insert(m_Player);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Starts a marker's role: a new bot when character is null, otherwise the player's character,
	//! which moves to the role's start first. \return null after failing the check
	protected CBMC_MovementActor CreateActor(CBMC_TestMarkerComponent marker, string name, IEntity character, float t)
	{
		CBMC_MovementActor actor;
		vector start;
		CBMC_TestRouteComponent route = CBMC_TestRouteComponent.Cast(marker);
		CBMC_TestSeatComponent seat = CBMC_TestSeatComponent.Cast(marker);
		if (route)
		{
			CBMC_MovementRouteActor walker = new CBMC_MovementRouteActor();
			if (!route.GetBoatPoints(m_Boat, walker.m_aRoute))
			{
				Fail("route_without_two_points route=" + name);
				return null;
			}

			walker.m_fSpeed = route.GetMovementSpeed();
			start = walker.m_aRoute[0];
			actor = walker;
		}
		else if (seat)
		{
			CBMC_MovementSeatActor sitter = new CBMC_MovementSeatActor();
			if (!ChooseSeat(sitter, seat))
			{
				Fail("seat_without_door seat=" + name);
				return null;
			}

			JoinDoorArea(sitter);
			start = m_Boat.CoordToLocal(sitter.GetEntryWorld());
			actor = sitter;
		}
		else
		{
			CBMC_MovementSpotActor stander = new CBMC_MovementSpotActor();
			stander.m_vSpot = marker.GetBoatPoint(m_Boat);
			start = stander.m_vSpot;
			actor = stander;
		}

		actor.m_sName = name;
		actor.m_fSpawnedAt = t;
		actor.m_bDrives = true;
		if (character)
		{
			actor.m_bPlayer = true;
			actor.m_Character = character;
			vector transform[4];
			character.GetWorldTransform(transform);
			transform[3] = m_Boat.CoordToParent(start);
			ChimeraCharacter.Cast(character).Teleport(transform);
			Log(string.Format("event=movement_player actor=%1 start=%2", name, start));
			if (!s_aWatchedCharacters)
				s_aWatchedCharacters = {};

			s_aWatchedCharacters.Insert(character);
		}
		else
		{
			actor.m_Character = SpawnCharacter(start);
			if (!actor.m_Character)
				return null;
		}

		m_aActors.Insert(actor);
		Log(string.Format("event=movement_spawn actor=%1 kind=%2 start=%3 player=%4", name, actor.ClassName(), start, actor.m_bPlayer));
		return actor;
	}

	//------------------------------------------------------------------------------------------------
	//! Gives a seat's bot its door area: one with every seat whose door lets out within
	//! SHARED_DOOR_DISTANCE of its own, and so with the seats beside those.
	protected void JoinDoorArea(CBMC_MovementSeatActor sitter)
	{
		CBMC_MovementDoorArea area = new CBMC_MovementDoorArea();
		vector exit = sitter.GetExitLocal(m_Boat);
		foreach (CBMC_MovementActor actor : m_aActors)
		{
			CBMC_MovementSeatActor other = CBMC_MovementSeatActor.Cast(actor);
			if (!other || other.m_DoorArea == area || vector.Distance(other.GetExitLocal(m_Boat), exit) > SHARED_DOOR_DISTANCE)
				continue;

			CBMC_MovementDoorArea joined = other.m_DoorArea;
			foreach (CBMC_MovementSeatActor member : joined.m_aTurns)
			{
				member.m_DoorArea = area;
				area.m_aTurns.Insert(member);
			}
		}

		sitter.m_DoorArea = area;
		area.m_aTurns.Insert(sitter);
	}

	//------------------------------------------------------------------------------------------------
	//! Picks the boat's seat whose door's entry point lies nearest the marker and that no other seat
	//! marker took. \return false when no seat has a door
	protected bool ChooseSeat(CBMC_MovementSeatActor sitter, CBMC_TestSeatComponent marker)
	{
		vector markerTransform[4];
		marker.GetOwner().GetTransform(markerTransform);
		float nearest = -1;
		array<BaseCompartmentManagerComponent> managers = {};
		CollectCompartmentManagers(m_Boat, managers);
		foreach (BaseCompartmentManagerComponent manager : managers)
		{
			vector ownerTransform[4];
			manager.GetOwner().GetTransform(ownerTransform);
			array<BaseCompartmentSlot> slots = {};
			manager.GetCompartments(slots);
			foreach (BaseCompartmentSlot slot : slots)
			{
				if (m_aClaimedSlots.Contains(slot))
					continue;

				array<int> doors = {};
				slot.GetAvailableDoorIndices(doors);
				foreach (int door : doors)
				{
					CompartmentDoorInfo info = manager.GetDoorInfo(door);
					if (!info || !info.GetEntryPointInfo())
						continue;

					vector entry[4];
					info.GetEntryPointInfo().GetModelTransform(entry);
					float distance = vector.Distance(entry[3].Multiply4(ownerTransform), markerTransform[3]);
					if (nearest >= 0 && distance >= nearest)
						continue;

					nearest = distance;
					sitter.m_Slot = slot;
					sitter.m_DoorOwner = manager.GetOwner();
					sitter.m_vEntry = entry[3];
					sitter.m_vExit = entry[3];
					if (info.GetExitPointInfo())
					{
						vector exit[4];
						info.GetExitPointInfo().GetModelTransform(exit);
						sitter.m_vExit = exit[3];
					}
				}
			}
		}

		if (nearest < 0)
			return false;

		m_aClaimedSlots.Insert(sitter.m_Slot);
		Log(string.Format("event=movement_seat_chosen marker=%1 compartment=%2 door_distance=%3 entry=%4 exit=%5", GetMarkerLabel(marker), sitter.m_Slot.GetCompartmentName(), nearest.ToString(-1, 2), sitter.m_vEntry, sitter.m_vExit));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void CollectCompartmentManagers(IEntity entity, notnull array<BaseCompartmentManagerComponent> managers)
	{
		BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(entity.FindComponent(BaseCompartmentManagerComponent));
		if (manager)
			managers.Insert(manager);

		IEntity child = entity.GetChildren();
		while (child)
		{
			CollectCompartmentManagers(child, managers);
			child = child.GetSibling();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Deletes the bots and stops driving under seated bots.
	override protected void End()
	{
		if (!Replication.IsClient())
		{
			CBMC_Beaching.s_bDriveUnderCaptain = false;
			foreach (CBMC_MovementActor actor : m_aActors)
			{
				if (actor.m_Character && !actor.m_bPlayer && !actor.m_bLifeOnly)
					SCR_EntityHelper.DeleteEntityAndChildren(actor.m_Character);
			}
		}

		super.End();
	}
}

//! One character the movement check watches: a bot it spawned or a player's character. It keeps
//! the first incident of each kind since its window opened: dead, unconscious, ragdoll, hurt, or
//! astray from where its role keeps it.
class CBMC_MovementActor
{
	//! Health a character may lose to rounding before it counts as hurt.
	static const float HURT_MARGIN = 0.5;

	string m_sName;
	IEntity m_Character;
	//! Whether this machine moves the character: true for bots and for the player's own machine.
	bool m_bDrives;
	//! Moved by injected input and the seat's actions rather than by its own controller.
	bool m_bPlayer;
	//! Judged for life and health alone: a dedicated server watching a client's character.
	bool m_bLifeOnly;
	float m_fSpawnedAt;
	float m_fBaseHealth = -1;
	ref array<string> m_aIncidents = {};
	protected vector m_vSmoothed;
	protected float m_fSmoothedAt = -1;

	//------------------------------------------------------------------------------------------------
	void Update(CBMC_MovementCheck check, float t)
	{
		Watch(check, t, ReadState(check, t));
	}

	//------------------------------------------------------------------------------------------------
	//! The character's state with its place in the boat's frame averaged over SMOOTH_SECONDS. A
	//! seated character's place is its seat's, so the average starts afresh once it stands again.
	protected CBMC_CharacterState ReadState(CBMC_MovementCheck check, float t)
	{
		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, check.GetBoat());
		if (m_fSmoothedAt < 0 || state.m_bSeated)
		{
			m_vSmoothed = state.m_vLocal;
		}
		else
		{
			float blend = Math.Clamp((t - m_fSmoothedAt) / CBMC_MovementCheck.SMOOTH_SECONDS, 0, 1);
			m_vSmoothed = m_vSmoothed + (state.m_vLocal - m_vSmoothed) * blend;
		}

		m_fSmoothedAt = t;
		state.m_vLocal = m_vSmoothed;
		return state;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the actor has nothing left to do once the drive is over.
	bool IsDone()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Its whole-drive case, if its role has one.
	void ReportRun(CBMC_MovementCheck check)
	{
		if (!m_bLifeOnly)
			return;

		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, check.GetBoat());
		check.Report(m_sName, m_aIncidents.IsEmpty(), string.Format("incidents=%1 %2", DescribeIncidents(), state.Describe()));
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsAstray(CBMC_MovementCheck check, CBMC_CharacterState state)
	{
		return false;
	}

	//------------------------------------------------------------------------------------------------
	protected void Watch(CBMC_MovementCheck check, float t, CBMC_CharacterState state)
	{
		if (t - m_fSpawnedAt < CBMC_MovementCheck.GRACE_SECONDS)
			return;

		if (m_fBaseHealth < 0)
			m_fBaseHealth = state.m_fHealth;

		if (state.IsDead())
			Note(check, t, "dead", state);
		else if (state.m_eLife == ECharacterLifeState.INCAPACITATED)
			Note(check, t, "unconscious", state);

		if (state.m_fHealth < m_fBaseHealth - HURT_MARGIN)
			Note(check, t, "hurt", state);

		if (m_bLifeOnly)
			return;

		if (state.m_bRagdoll)
			Note(check, t, "ragdoll", state);

		if (!state.IsDead() && IsAstray(check, state))
			Note(check, t, "astray", state);
	}

	//------------------------------------------------------------------------------------------------
	protected void Note(CBMC_MovementCheck check, float t, string kind, CBMC_CharacterState state)
	{
		if (m_aIncidents.Contains(kind))
			return;

		m_aIncidents.Insert(kind);
		CBMC_Check.Log(string.Format("event=movement_incident actor=%1 kind=%2 phase=%3 speed=%4 t=%5 %6", m_sName, kind, check.GetPhaseName(), check.GetBoatSpeed().ToString(-1, 2), t.ToString(-1, 2), state.Describe()));
	}

	//------------------------------------------------------------------------------------------------
	protected string DescribeIncidents()
	{
		if (m_aIncidents.IsEmpty())
			return "none";

		string text = m_aIncidents[0];
		for (int index = 1; index < m_aIncidents.Count(); index++)
		{
			text += "," + m_aIncidents[index];
		}

		return text;
	}

	//------------------------------------------------------------------------------------------------
	protected CharacterControllerComponent GetController()
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(m_Character);
		if (!character)
			return null;

		return character.GetCharacterController();
	}
}

//! A bot or player standing on a spot through the whole drive.
class CBMC_MovementSpotActor : CBMC_MovementActor
{
	//! How far the character may end from its spot along the deck and up or down.
	static const float STAY_ACROSS = 1.5;
	static const float STAY_UP = 1;

	vector m_vSpot;

	//------------------------------------------------------------------------------------------------
	override protected bool IsAstray(CBMC_MovementCheck check, CBMC_CharacterState state)
	{
		return !state.IsNear(m_vSpot, STAY_ACROSS, STAY_UP);
	}

	//------------------------------------------------------------------------------------------------
	override void ReportRun(CBMC_MovementCheck check)
	{
		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, check.GetBoat());
		check.Report(m_sName, m_aIncidents.IsEmpty(), string.Format("spot=%1 incidents=%2 %3", m_vSpot, DescribeIncidents(), state.Describe()));
	}
}

//! A bot or player walking a route end to end and back through the whole drive. It heads straight
//! for the next point; once within ARRIVE_DISTANCE along the deck it turns to the point after,
//! back down the route at either end.
class CBMC_MovementRouteActor : CBMC_MovementActor
{
	static const float ARRIVE_DISTANCE = 0.4;
	//! How far the character may stray from the route along the deck and up or down.
	static const float STAY_ACROSS = 1.5;
	static const float STAY_UP = 1.5;
	//! A route passes only after the character walked this far along the deck.
	static const float MIN_WALKED = 0.5;

	ref array<vector> m_aRoute = {};
	float m_fSpeed = 1;
	protected int m_iTarget = 1;
	protected int m_iStep = 1;
	protected int m_iLegs;
	protected float m_fWalked;
	protected vector m_vLast;
	protected bool m_bHasLast;
	protected bool m_bWalkHeld;

	//------------------------------------------------------------------------------------------------
	override void Update(CBMC_MovementCheck check, float t)
	{
		IEntity boat = check.GetBoat();
		CBMC_CharacterState state = ReadState(check, t);
		Watch(check, t, state);
		if (!m_bDrives || !m_Character)
			return;

		bool landed = t - m_fSpawnedAt >= CBMC_MovementCheck.GRACE_SECONDS;
		bool canWalk = landed && !check.IsDriveOver() && state.IsAlive() && !state.m_bSeated && !state.m_bRagdoll;
		if (!canWalk)
		{
			Steer(boat, vector.Zero, 0);
			return;
		}

		vector flat = state.m_vLocal;
		flat[1] = 0;
		if (m_bHasLast)
			m_fWalked += vector.Distance(flat, m_vLast);

		m_vLast = flat;
		m_bHasLast = true;
		vector offset = m_aRoute[m_iTarget] - state.m_vLocal;
		offset[1] = 0;
		if (offset.Length() < ARRIVE_DISTANCE)
		{
			if (m_iTarget + m_iStep < 0 || m_iTarget + m_iStep >= m_aRoute.Count())
				m_iStep = -m_iStep;

			m_iTarget += m_iStep;
			m_iLegs++;
			offset = m_aRoute[m_iTarget] - state.m_vLocal;
			offset[1] = 0;
		}

		Steer(boat, boat.VectorToParent(offset.Normalized()), m_fSpeed);
	}

	//------------------------------------------------------------------------------------------------
	//! Moves the character along a world direction: a bot by its controller, facing the way it
	//! goes, and a player by injected movement keys relative to its camera, as a player's keys move
	//! it. A zero speed stops it.
	protected void Steer(IEntity boat, vector direction, float speed)
	{
		if (m_bPlayer)
		{
			InputManager input = GetGame().GetInputManager();
			SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
			bool walking = speed > 0 && speed <= 1;
			if (player && walking != m_bWalkHeld)
			{
				if (walking)
					player.OnWalk();
				else
					player.OnEndWalk();
				m_bWalkHeld = walking;
			}
			input.SetActionValue("CharacterSprint", speed >= 3);
			if (speed <= 0)
			{
				input.SetActionValue("CharacterForward", 0);
				input.SetActionValue("CharacterRight", 0);
				return;
			}

			vector view[4];
			CameraManager cameras = GetGame().GetCameraManager();
			CameraBase camera;
			if (cameras)
				camera = cameras.CurrentCamera();

			if (camera)
				camera.GetWorldTransform(view);
			else
				m_Character.GetTransform(view);

			vector forward = view[2];
			forward[1] = 0;
			forward.Normalize();
			vector right = view[0];
			right[1] = 0;
			right.Normalize();
			input.SetActionValue("CharacterForward", vector.Dot(direction, forward));
			input.SetActionValue("CharacterRight", vector.Dot(direction, right));
			return;
		}

		CharacterControllerComponent controller = GetController();
		if (!controller)
			return;

		if (speed <= 0)
		{
			controller.SetMovement(0, vector.Forward);
			return;
		}

		controller.SetHeadingAngle(direction.ToYaw() * Math.DEG2RAD);
		vector local = m_Character.VectorToLocal(direction);
		local[1] = 0;
		controller.SetMovement(speed, local.Normalized());
	}

	//------------------------------------------------------------------------------------------------
	override protected bool IsAstray(CBMC_MovementCheck check, CBMC_CharacterState state)
	{
		float across = -1;
		float up;
		for (int index = 0; index + 1 < m_aRoute.Count(); index++)
		{
			vector start = m_aRoute[index];
			vector leg = m_aRoute[index + 1] - start;
			float along = Math.Clamp(vector.Dot(state.m_vLocal - start, leg) / Math.Max(vector.Dot(leg, leg), 0.0001), 0, 1);
			vector offset = state.m_vLocal - (start + leg * along);
			float height = offset[1];
			offset[1] = 0;
			if (across >= 0 && offset.Length() >= across)
				continue;

			across = offset.Length();
			up = Math.AbsFloat(height);
		}

		return across > STAY_ACROSS || up > STAY_UP;
	}

	//------------------------------------------------------------------------------------------------
	override void ReportRun(CBMC_MovementCheck check)
	{
		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, check.GetBoat());
		bool walked = m_fWalked >= MIN_WALKED && m_iLegs > 0;
		check.Report(m_sName, m_aIncidents.IsEmpty() && walked, string.Format("walked_m=%1 legs=%2 points=%3 incidents=%4 %5", m_fWalked.ToString(-1, 2), m_iLegs, m_aRoute.Count(), DescribeIncidents(), state.Describe()));
	}
}

enum CBMC_EMovementSeatStep
{
	STAND,
	ENTERING,
	SEATED,
	LEFT,
	DONE
}

//! The deck that the doors of one or more seats let out onto. The bots of its seats leave their
//! seats one at a time, in turn, each once the one before sits again. Five bots that left the '79
//! Catalina's seats in the same frame were put down inside each other, at door points 0.25 to
//! 0.3 m apart, and at 20 m/s those lifted off the deck were left behind by the boat.
class CBMC_MovementDoorArea
{
	//! The bots of the area's seats, the next to leave first.
	ref array<CBMC_MovementSeatActor> m_aTurns = {};
	//! The bot that is out of its seat, from its exit until it sits again or has done.
	CBMC_MovementSeatActor m_Out;
	//! When the door is clear of the bot that last sat down.
	float m_fClearAt;
}

//! A bot or player getting in and out of one seat again and again through the drive. Each cycle
//! it stands STAND_SECONDS, gets in by the seat's get-in action, sits SEATED_SECONDS or until its
//! turn at the door, and leaves by the seat's get-out and jump-out actions in turn, taking the
//! other when the action cannot be performed, as the vanilla get-out cannot above 15 km/h.
//! JUDGE_SECONDS after leaving, the exit is its own case: it was seated, it left the seat, no
//! incident since the cycle began, and it stands where the boat put it: at the door's place, or
//! at the clear deck the boat moved the door's place to. A get-in that does not seat it within
//! ENTER_SECONDS is a failed case. A bot seated when the drive ends stays seated.
class CBMC_MovementSeatActor : CBMC_MovementActor
{
	static const float STAND_SECONDS = 2;
	static const float ENTER_SECONDS = 6;
	static const float SEATED_SECONDS = 4;
	static const float JUDGE_SECONDS = 5;
	//! How far from where the boat put it a character that left the seat may stand. The height
	//! fails one that ends on a bench or on another character's shoulders.
	static const float EXIT_ACROSS = 2;
	static const float EXIT_UP = 0.3;
	//! How far from its door's entry point a bot may stand and still be aboard to get in again.
	static const float ABOARD_ACROSS = 6;
	static const float ABOARD_UP = 3;
	//! Seconds after an exit that every frame is logged.
	static const float EXIT_LOG_SECONDS = 1;

	BaseCompartmentSlot m_Slot;
	//! The entity whose compartment manager holds the door, and the door's points in its model space.
	IEntity m_DoorOwner;
	vector m_vEntry;
	vector m_vExit;
	ref CBMC_MovementDoorArea m_DoorArea;
	//! Gets in once and sits through the drive: a bot in another seat while a player has a seat's role.
	bool m_bStays;

	protected CBMC_EMovementSeatStep m_eStep = CBMC_EMovementSeatStep.STAND;
	protected float m_fStateAt = -1;
	protected int m_iCycle;
	protected int m_iWay;
	protected string m_sExitWay;
	protected string m_sExitPhase;
	protected float m_fExitSpeed;
	//! Where this machine had the boat a frame ago, and the speed its origin has moved at since.
	protected vector m_vBoatOrigin;
	protected float m_fBoatReadAt = -1;
	protected float m_fBoatMoved = -1;

	protected ref array<string> m_aWays = {"get_out", "jump_out"};

	//------------------------------------------------------------------------------------------------
	vector GetEntryWorld()
	{
		vector transform[4];
		m_DoorOwner.GetTransform(transform);
		return m_vEntry.Multiply4(transform);
	}

	//------------------------------------------------------------------------------------------------
	//! The door's exit point in the boat's model space.
	vector GetExitLocal(IEntity boat)
	{
		vector transform[4];
		m_DoorOwner.GetTransform(transform);
		return boat.CoordToLocal(m_vExit.Multiply4(transform));
	}

	//------------------------------------------------------------------------------------------------
	bool IsWaitingToLeave(float t)
	{
		return !m_bStays && m_eStep == CBMC_EMovementSeatStep.SEATED && t - m_fStateAt >= SEATED_SECONDS;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the door area is clear and no bot before this one in its turns waits to leave.
	protected bool HasTurn(float t)
	{
		if (m_DoorArea.m_Out || t < m_DoorArea.m_fClearAt)
			return false;

		foreach (CBMC_MovementSeatActor other : m_DoorArea.m_aTurns)
		{
			if (other == this)
				return true;

			if (other.IsWaitingToLeave(t))
				return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Goes to the back of its door area's turns.
	protected void PassTurn()
	{
		m_DoorArea.m_aTurns.RemoveItemOrdered(this);
		m_DoorArea.m_aTurns.Insert(this);
	}

	//------------------------------------------------------------------------------------------------
	override bool IsDone()
	{
		return !m_bDrives || m_eStep == CBMC_EMovementSeatStep.DONE;
	}

	//------------------------------------------------------------------------------------------------
	//! A bot that sits through the drive is one case: still seated at the end, with no incident.
	override void ReportRun(CBMC_MovementCheck check)
	{
		if (!m_bStays)
		{
			super.ReportRun(check);
			return;
		}

		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, check.GetBoat());
		check.Report(m_sName + "_seated", state.m_bSeated && m_aIncidents.IsEmpty(), string.Format("incidents=%1 %2", DescribeIncidents(), state.Describe()));
	}

	//------------------------------------------------------------------------------------------------
	override void Update(CBMC_MovementCheck check, float t)
	{
		IEntity boat = check.GetBoat();
		CBMC_CharacterState state = ReadState(check, t);
		Watch(check, t, state);
		if (m_fBoatReadAt >= 0 && t > m_fBoatReadAt)
			m_fBoatMoved = vector.Distance(boat.GetOrigin(), m_vBoatOrigin) / (t - m_fBoatReadAt);

		m_vBoatOrigin = boat.GetOrigin();
		m_fBoatReadAt = t;
		if (!m_bDrives || m_eStep == CBMC_EMovementSeatStep.DONE)
			return;

		if (m_fStateAt < 0)
			m_fStateAt = t;

		float since = t - m_fStateAt;
		switch (m_eStep)
		{
			case CBMC_EMovementSeatStep.STAND:
				if (check.IsDriveOver() || !state.IsAlive())
				{
					SetState(CBMC_EMovementSeatStep.DONE, t);
					return;
				}

				if (since >= STAND_SECONDS)
					GetIn(check, t);

				return;

			case CBMC_EMovementSeatStep.ENTERING:
				if (state.m_bSeated)
				{
					SetState(CBMC_EMovementSeatStep.SEATED, t);
				}
				else if (since >= ENTER_SECONDS)
				{
					check.Report(string.Format("%1_cycle%2_get_in_%3", m_sName, m_iCycle, check.GetPhaseName()), false, string.Format("seated=0 incidents=%1 %2", DescribeIncidents(), state.Describe()));
					NextCycle(check, t);
				}

				return;

			case CBMC_EMovementSeatStep.SEATED:
				if (check.IsDriveOver())
					SetState(CBMC_EMovementSeatStep.DONE, t);
				else if (!m_bStays && since >= SEATED_SECONDS && HasTurn(t))
					Leave(check, t, state);

				return;

			case CBMC_EMovementSeatStep.LEFT:
				if (since <= EXIT_LOG_SECONDS)
					CBMC_Check.Log(string.Format("event=movement_exit actor=%1 cycle=%2 since=%3 %4 %5", m_sName, m_iCycle, since.ToString(-1, 3), CBMC_CharacterState.Read(m_Character, boat).Describe(), DescribeBoat(boat)));

				if (since >= JUDGE_SECONDS)
					Judge(check, t, state);

				return;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The boat as this machine has it: the speed its physics reports, the speed its origin moved at
	//! over the last frame, and whether this machine simulates it as its owner.
	protected string DescribeBoat(IEntity boat)
	{
		RplComponent rpl = RplComponent.Cast(boat.FindComponent(RplComponent));
		return string.Format("boat_speed=%1 boat_moved=%2 boat_owner=%3", boat.GetPhysics().GetVelocity().Length().ToString(-1, 2), m_fBoatMoved.ToString(-1, 2), rpl && rpl.IsOwner());
	}

	//------------------------------------------------------------------------------------------------
	//! Gets in by the seat's get-in action, with the context nearest the character active, the one a
	//! player looks at to use it. The action's own condition is logged but not required: its door
	//! obstruction trace judges the door from where the character stands, and the bot stands at the
	//! door's entry point rather than where a player would.
	protected void GetIn(CBMC_MovementCheck check, float t)
	{
		CompartmentUserAction action = m_Slot.GetGetInAction();
		string contextName = "none";
		string reason;
		bool offered;
		if (action)
		{
			UserActionContext context = FindNearestContext(action);
			if (context)
			{
				action.SetActiveContext(context);
				contextName = context.GetContextName();
			}

			action.SetCannotPerformReason("");
			offered = action.CanBePerformed(m_Character);
			reason = action.GetCannotPerformReason();
		}

		CBMC_Check.Log(string.Format("event=movement_seat actor=%1 cycle=%2 step=get_in offered=%3 context=%4 reason='%5' phase=%6 speed=%7", m_sName, m_iCycle, offered, contextName, reason, check.GetPhaseName(), check.GetBoatSpeed().ToString(-1, 2)));
		if (action)
			action.PerformAction(m_Slot.GetOwner(), m_Character);

		SetState(CBMC_EMovementSeatStep.ENTERING, t);
	}

	//------------------------------------------------------------------------------------------------
	protected UserActionContext FindNearestContext(BaseUserAction action)
	{
		ActionsManagerComponent manager = action.GetActionsManager();
		if (!manager)
			return null;

		array<UserActionContext> contexts = {};
		manager.GetContextList(contexts);
		UserActionContext nearest;
		float nearestDistance = -1;
		foreach (UserActionContext context : contexts)
		{
			array<BaseUserAction> actions = {};
			context.GetActionsList(actions);
			if (!actions.Contains(action))
				continue;

			vector transform[4];
			context.GetTransformationWorld(transform);
			float distance = vector.Distance(transform[3], m_Character.GetOrigin());
			if (nearestDistance >= 0 && distance >= nearestDistance)
				continue;

			nearest = context;
			nearestDistance = distance;
		}

		return nearest;
	}

	//------------------------------------------------------------------------------------------------
	protected CompartmentUserAction GetExitAction(string way)
	{
		if (way == "get_out")
			return m_Slot.GetGetOutAction();

		return m_Slot.GetJumpOutAction();
	}

	//------------------------------------------------------------------------------------------------
	//! Leaves by this cycle's way, or by the other when this one cannot be performed now.
	protected void Leave(CBMC_MovementCheck check, float t, CBMC_CharacterState state)
	{
		int wayIndex = m_iWay % 2;
		m_iWay++;
		string way = m_aWays[wayIndex];
		CompartmentUserAction action = GetExitAction(way);
		bool offered = action && action.CanBePerformed(m_Character);
		if (!offered)
		{
			string reason = "no_action";
			if (action)
				reason = action.GetCannotPerformReason();

			CBMC_Check.Log(string.Format("event=movement_seat actor=%1 cycle=%2 step=%3 offered=0 reason='%4' phase=%5 speed=%6", m_sName, m_iCycle, way, reason, check.GetPhaseName(), check.GetBoatSpeed().ToString(-1, 2)));
			way = m_aWays[1 - wayIndex];
			action = GetExitAction(way);
			offered = action && action.CanBePerformed(m_Character);
		}

		CBMC_Check.Log(string.Format("event=movement_seat actor=%1 cycle=%2 step=%3 offered=%4 phase=%5 speed=%6", m_sName, m_iCycle, way, offered, check.GetPhaseName(), check.GetBoatSpeed().ToString(-1, 2)));
		if (!offered)
		{
			check.Report(string.Format("%1_cycle%2_no_exit_%3", m_sName, m_iCycle, check.GetPhaseName()), false, string.Format("incidents=%1 %2", DescribeIncidents(), state.Describe()));
			NextCycle(check, t);
			SetState(CBMC_EMovementSeatStep.SEATED, t);
			PassTurn();
			return;
		}

		PassTurn();
		m_DoorArea.m_Out = this;
		m_sExitWay = way;
		m_sExitPhase = check.GetPhaseName();
		m_fExitSpeed = check.GetBoatSpeed();
		action.PerformAction(m_Slot.GetOwner(), m_Character);
		SetState(CBMC_EMovementSeatStep.LEFT, t);
	}

	//------------------------------------------------------------------------------------------------
	protected void Judge(CBMC_MovementCheck check, float t, CBMC_CharacterState state)
	{
		IEntity boat = check.GetBoat();
		vector exit = GetExitLocal(boat);
		vector put = exit;
		CBM_HelmComponent.Find(boat).CBMC_TakeSeatExitPlace(m_Character, put);
		bool atExit = state.IsNear(put, EXIT_ACROSS, EXIT_UP);
		bool pass = !state.m_bSeated && state.IsAlive() && m_aIncidents.IsEmpty() && atExit;
		check.Report(string.Format("%1_cycle%2_%3_%4", m_sName, m_iCycle, m_sExitWay, m_sExitPhase), pass, string.Format("exit_speed=%1 exit_point=%2 put_at=%3 at_exit=%4 incidents=%5 %6", m_fExitSpeed.ToString(-1, 2), exit, put, atExit, DescribeIncidents(), state.Describe()));
		NextCycle(check, t);
	}

	//------------------------------------------------------------------------------------------------
	//! Opens the next cycle's window: incidents and health start afresh. A bot that is down, or
	//! farther from the door's entry point than ABOARD_ACROSS along the deck or ABOARD_UP up or
	//! down, as one in the water astern, is replaced by a new one at the door's entry point, so
	//! each exit is judged on its own; a bot still standing aboard gets in again from where it
	//! stands, since a bot spawned on a deck under way starts at rest and the deck runs out from
	//! under it. A player's character carries on as it is.
	protected void NextCycle(CBMC_MovementCheck check, float t)
	{
		m_iCycle++;
		m_aIncidents.Clear();
		m_fBaseHealth = -1;
		SetState(CBMC_EMovementSeatStep.STAND, t);
		if (m_bPlayer)
			return;

		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, check.GetBoat());
		vector entry = check.GetBoat().CoordToLocal(GetEntryWorld());
		if (state.IsAlive() && !state.m_bRagdoll && state.IsNear(entry, ABOARD_ACROSS, ABOARD_UP))
			return;

		m_Character = check.ReplaceBot(m_Character, entry);
		m_fSpawnedAt = t;
		m_fSmoothedAt = -1;
		CBMC_Check.Log(string.Format("event=movement_spawn actor=%1 kind=%2 start=%3 player=0 cycle=%4 replaced=1", m_sName, ClassName(), entry, m_iCycle));
	}

	//------------------------------------------------------------------------------------------------
	protected void SetState(CBMC_EMovementSeatStep step, float t)
	{
		m_eStep = step;
		m_fStateAt = t;
		bool offTheDeck = step == CBMC_EMovementSeatStep.SEATED || step == CBMC_EMovementSeatStep.DONE;
		if (!offTheDeck || m_DoorArea.m_Out != this)
			return;

		m_DoorArea.m_Out = null;
		if (step == CBMC_EMovementSeatStep.SEATED)
			m_DoorArea.m_fClearAt = t + CBMC_MovementCheck.DOOR_CLEAR_SECONDS;
	}
}

//! Records native seat exit positions for the movement check.
modded class CBM_HelmComponent
{
	//! Where the boat last put each character who left a seat on this machine, in its own space.
	protected ref map<IEntity, vector> m_mCBMCSeatExitPlaces;

	//------------------------------------------------------------------------------------------------
	//! Notes where the boat puts a character who leaves a seat: the place of the seat's door.
	override void AimSeatExit(notnull IEntity character, notnull BaseCompartmentSlot slot)
	{
		super.AimSeatExit(character, slot);
		if (!CBMC_Check.IsRequested() || !m_aSeatExits)
			return;

		array<PointInfo> points = {};
		GetSeatExitPoints(slot, points);
		foreach (CBM_SeatExit exit : m_aSeatExits)
		{
			if (!points.Contains(exit.m_Point))
				continue;

			if (!m_mCBMCSeatExitPlaces)
				m_mCBMCSeatExitPlaces = new map<IEntity, vector>();

			m_mCBMCSeatExitPlaces.Set(character, exit.m_vPlace);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Gives, once, where the boat put a character who left a seat. \return false when it put them nowhere
	bool CBMC_TakeSeatExitPlace(IEntity character, inout vector place)
	{
		vector put;
		if (!m_mCBMCSeatExitPlaces || !m_mCBMCSeatExitPlaces.Find(character, put))
			return false;

		m_mCBMCSeatExitPlaces.Remove(character);
		place = put;
		return true;
	}

}
