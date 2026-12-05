[BaseContainerProps()]
class MS_SurvivorBotCharacter
{
	[Attribute("", UIWidgets.EditBox, "Native faction key.")]
	string m_sFactionKey;
	[Attribute("", UIWidgets.ResourceNamePicker, "Equipped character prefab belonging to this faction.", "et")]
	ResourceName m_rCharacter;
}

class MS_SurvivorTeam
{
	string m_sKey;
	ref Resource m_Character;
	bool m_bClosed;
	bool m_bBotsClosed;
}

class MS_SurvivorBot : MS_BotActor
{
	string m_sKey;
	int m_iTeam;
	float m_fRespawnAt;
	bool m_bSpawned;
	bool m_bRetired;
	bool m_bEliminated;
	int m_iReservedPlayer;
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Survivor", description: "Survivor population, elimination and spectator selection.")]
class MS_SurvivorComponentClass : MS_BotSpawnProviderComponentClass {}
class MS_SurvivorComponent : MS_BotSpawnProviderComponent
{
	[Attribute("", UIWidgets.Object, "Bot equipment by faction.", category: "Survivor")]
	protected ref array<ref MS_SurvivorBotCharacter> m_aCharacters;
	protected MS_SurvivalPresentationComponent m_Presentation;
	protected ref MS_MatchContext m_Context;
	protected MS_SurvivorMatchupEntity m_Matchup;
	protected MS_DeploymentStateComponent m_State;
	protected MS_VoroSpawnAdapterComponent m_Placement;
	protected SL_TeamSelectionComponent m_Selection;
	protected RV_PlayZoneComponent m_Zone;
	protected RV_VeilMotionComponent m_Motion;
	protected ref RV_ZoneShape m_SafeSide;
	protected string m_sBoundaryOverrideKey;
	protected bool m_bWallClock;
	protected MS_SurvivorWallCamera m_FallbackCamera;
	protected ref array<ref MS_SurvivorTeam> m_aTeams = {};
	protected ref map<string, ref MS_SurvivorBot> m_Bots = new map<string, ref MS_SurvivorBot>();
	protected ref MS_ParticipantRoster m_Roster;
	protected ref map<string, string> m_ParticipantTeams = new map<string, string>();
	protected ref map<int, IEntity> m_Spectating = new map<int, IEntity>();
	protected ref set<string> m_EliminatedPlayers = new set<string>();
	protected ref set<string> m_EnteredPlayers = new set<string>();
	protected ref map<int, ref MS_SurvivorTakeover> m_Takeovers = new map<int, ref MS_SurvivorTakeover>();
	protected ref set<int> m_FailedTakeovers = new set<int>();
	protected ref Resource m_GroupResource;
	protected ref Resource m_WaypointResource;
	protected vector m_vConvene;
	protected ref MS_BotVehicleBoarding m_Boarding;
	protected ref MS_BotWalkAboard m_WalkAboard;
	protected bool m_bActive;
	protected bool m_bLive;
	protected bool m_bDeparted;
	protected float m_fDeadline;
	protected float m_fNextTick;

	bool Begin(MS_MatchContext context, MS_CompiledMatchupAuthoring entry, out string failureReason)
	{
		Stop();
		m_Context = context;
		m_Matchup = MS_SurvivorMatchupEntity.Cast(entry.m_Matchup);
		m_State = MS_DeploymentStateComponent.GetInstance();
		m_Presentation = MS_SurvivalPresentationComponent.Cast(GetOwner().FindComponent(MS_SurvivalPresentationComponent));
		m_Placement = MS_VoroSpawnAdapterComponent.Cast(GetOwner().FindComponent(MS_VoroSpawnAdapterComponent));
		m_Selection = SL_TeamSelectionComponent.GetInstance();
		m_Zone = RV_PlayZoneComponent.Cast(GetOwner().FindComponent(RV_PlayZoneComponent));
		m_Motion = RV_VeilMotionComponent.Cast(GetOwner().FindComponent(RV_VeilMotionComponent));
		m_Roster = new MS_ParticipantRoster();
		m_aTeams.Clear();
		m_Bots.Clear();
		m_ParticipantTeams.Clear();
		m_EliminatedPlayers.Clear();
		m_bDeparted = false;
		m_fNextTick = 0;
		m_GroupResource = Resource.Load(MS_BotActor.GROUP_PREFAB);
		m_WaypointResource = Resource.Load(MS_BotActor.MOVE_WAYPOINT_PREFAB);
		if (!m_Matchup || !m_State || !m_Presentation || !m_Placement || !m_Selection || !m_Zone || !m_Zone.IsReady()
			|| !entry.m_BotConveneMarker || !m_GroupResource || !m_GroupResource.IsValid()
			|| !m_WaypointResource || !m_WaypointResource.IsValid() || !MS_SpectatorComponent.GetInstance())
		{
			failureReason = "survivor_services_or_resources_unavailable";
			return false;
		}
		m_sBoundaryOverrideKey = m_Zone.GetActiveOverrideKey();
		RefreshBoundary();
		m_FallbackCamera = MS_SurvivorWallCamera.Cast(GetGame().GetWorld().FindEntityByName(MS_SurvivorWallCamera.CAMERA_NAME));
		if (!m_FallbackCamera)
		{
			failureReason = "survivor_wall_camera_missing_from_game_mode";
			return false;
		}
		m_vConvene = entry.m_BotConveneMarker.GetOrigin();
		if (!ValidateBotCharacters(entry, failureReason))
			return false;
		foreach (MS_CompiledMatchupTeamAuthoring authored : entry.m_aTeams)
		{
			MS_SurvivorTeam team = new MS_SurvivorTeam();
			team.m_sKey = authored.m_sTeamKey;
			team.m_Character = Resource.Load(FindBotCharacter(team.m_sKey));
			m_aTeams.Insert(team);
		}
		if (UsesIndividualWinners())
		{
			Faction faction = GetGame().GetFactionManager().GetFactionByKey("FFA");
			if (!faction || faction.IsFactionFriendly(faction))
			{
				failureReason = "survivor_FFA_faction_must_be_self_hostile";
				return false;
			}
		}
		if (!ValidateEvacuation(m_Matchup, m_Zone.GetActiveVeilDescriptor(), GetGame().GetWorld(), failureReason)) return false;
		MS_BotBoardVehicleMarkerEntity boarding = entry.m_BotBoardVehicleMarker;
		if (boarding)
		{
			m_Boarding = new MS_BotVehicleBoarding();
			if (!m_Boarding.Begin(boarding, entry.m_BotConveneMarker, context.m_Entities, failureReason)) return false;
			m_WaypointResource = Resource.Load(MS_BotVehicleBoarding.APPROACH_WAYPOINT);
		}
		MS_BotWalkAboardMarkerEntity walkAboard = MS_BotWalkAboardMarkerEntity.Cast(entry.m_BotConveneMarker);
		if (walkAboard)
		{
			m_WalkAboard = new MS_BotWalkAboard();
			if (!m_WalkAboard.Begin(walkAboard, context.m_Entities, failureReason)) return false;
		}
		m_bActive = true;
		BeginPlayerStandIns(context);
		m_Selection.GetOnConnectorIdentityChanged().Insert(OnPlayerIdentityChanged);
		m_Presentation.Publish(context.m_iMatchSequence);
		SyncBotSlots();
		return true;
	}

	bool UsesIndividualWinners() { return m_Matchup && m_Matchup.m_eWinnerScope == MS_ESurvivorWinnerScope.INDIVIDUALS; }
	string GetBoundaryOverrideKey() { return m_sBoundaryOverrideKey; }
	int FindTeam(string key)
	{
		foreach (int index, MS_SurvivorTeam team : m_aTeams) { if (team.m_sKey == key) return index; }
		return -1;
	}
	bool CanEnter(int playerId, MS_EPlayerEntry entry)
	{
		if (!m_bActive) return false;
		if (!m_bLive) return entry == MS_EPlayerEntry.ROUND_START || entry == MS_EPlayerEntry.LATE_JOIN;
		string identity = GetPlayerIdentity(playerId);
		if (identity.IsEmpty() || !m_Matchup.m_bAllowRespawns || m_EliminatedPlayers.Contains(identity) || RoundClockExpired()) return false;
		int team = FindTeam(m_Selection.GetAssignedTeam(playerId));
		return team >= 0 && !m_aTeams[team].m_bClosed;
	}
	protected string GetPlayerIdentity(int playerId)
	{
		int generation, revision;
		string identity;
		SL_ConnectorIdentityScope scope;
		if (!m_Selection || !m_Selection.TryGetConnectorIdentity(playerId, generation, revision, identity, scope)) return "";
		return identity;
	}
	protected void OnPlayerIdentityChanged(int playerId, int connectionGeneration, int identityRevision,
		string previousIdentityId, string currentIdentityId, SL_ConnectorIdentityScope previousScope, SL_ConnectorIdentityScope currentScope)
	{
		// Preserve round history when SaltLine promotes a local identity after audit.
		if (m_EnteredPlayers.Contains(previousIdentityId)) m_EnteredPlayers.Insert(currentIdentityId);
		if (m_EliminatedPlayers.Contains(previousIdentityId)) m_EliminatedPlayers.Insert(currentIdentityId);
		MS_SurvivorTakeover takeover = m_Takeovers.Get(playerId);
		if (takeover) { takeover.m_sIdentity = currentIdentityId; return; }
		if (!m_bLive || IsAlive(GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId))) return;
		MS_SpawnLogic spawn = MS_SpawnLogic.Cast(SCR_RespawnSystemComponent.GetInstance().GetSpawnLogic());
		GetGame().GetCallqueue().CallLater(spawn.RetryFailedVoroSpawn, 0, false, playerId, m_Context.m_iMatchSequence);
	}

	protected MS_SurvivorBot FindTakeoverBot(int playerId)
	{
		if (!m_bActive || !m_bLive || RoundClockExpired() || m_FailedTakeovers.Contains(playerId)) return null;
		PlayerManager players = GetGame().GetPlayerManager();
		if (!players.IsPlayerConnected(playerId) || IsAlive(players.GetPlayerControlledEntity(playerId))) return null;
		string identity = GetPlayerIdentity(playerId);
		if (identity.IsEmpty() || m_EnteredPlayers.Contains(identity) || m_EliminatedPlayers.Contains(identity)) return null;
		int team = FindTeam(m_Selection.GetAssignedTeam(playerId));
		if (team < 0) return null;
		array<string> desired = {};
		foreach (SL_BotSlot slot : m_Selection.GetDesiredBotSlots()) desired.Insert(slot.botKey);
		MS_SurvivorBot candidate;
		foreach (MS_SurvivorBot bot : m_Bots)
		{
			if (bot.m_iTeam != team || bot.m_bRetired || bot.m_iReservedPlayer > 0 || IsPlayerStandIn(bot.m_sKey) || !IsAlive(bot.m_Actor)
				|| players.GetPlayerIdFromControlledEntity(bot.m_Actor) > 0
				|| !m_State.m_RiflemanKits.CanTakeOver(identity, bot.m_sKey)) continue;
			// Prefer the replacement slot removed by this human's team assignment.
			if (!desired.Contains(bot.m_sKey)) return bot;
			if (!candidate) candidate = bot;
		}
		return candidate;
	}

	bool TryTakeover(int playerId, MS_EPlayerEntry entry)
	{
		if (m_Takeovers.Contains(playerId)) return true;
		if (entry != MS_EPlayerEntry.LATE_JOIN) return false;
		MS_SurvivorBot bot = FindTakeoverBot(playerId);
		if (!bot) return false;
		PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(playerId);
		if (!controller) return false;
		SCR_PossessSpawnRequestComponent request = SCR_PossessSpawnRequestComponent.Cast(controller.FindComponent(SCR_PossessSpawnRequestComponent));
		if (!request) { m_FailedTakeovers.Insert(playerId); return false; }
		MS_SurvivorTakeover takeover = new MS_SurvivorTakeover();
		takeover.m_Owner = this;
		takeover.m_Bot = bot;
		takeover.m_Actor = bot.m_Actor;
		takeover.m_Request = request;
		takeover.m_Controller = controller;
		takeover.m_Data = SCR_PossessSpawnData.FromEntity(bot.m_Actor);
		takeover.m_iPlayerId = playerId;
		takeover.m_iSequence = m_Context.m_iMatchSequence;
		takeover.m_sIdentity = GetPlayerIdentity(playerId);
		takeover.m_fStartedAt = m_State.GetSynchronizedTimeSeconds();
		bot.m_iReservedPlayer = playerId;
		if (m_Boarding) m_Boarding.Cancel(bot.m_Actor, true);
		m_Takeovers.Set(playerId, takeover);
		m_State.SetWaitingForNextMatch(playerId, false);
		MS_SpectatorComponent.GetInstance().EndSpectating(playerId);
		m_Spectating.Remove(playerId);
		request.MS_RequestTakeover(takeover);
		return true;
	}

	bool CanCompleteTakeover(MS_SurvivorTakeover takeover)
	{
		if (!m_bActive || !m_bLive || !m_Context || m_Context.m_iMatchSequence != takeover.m_iSequence
			|| m_Takeovers.Get(takeover.m_iPlayerId) != takeover || RoundClockExpired()
			|| m_State.GetSynchronizedTimeSeconds() - takeover.m_fStartedAt > 60) return false;
		PlayerManager players = GetGame().GetPlayerManager();
		return players.IsPlayerConnected(takeover.m_iPlayerId)
			&& players.GetPlayerController(takeover.m_iPlayerId) == takeover.m_Controller
			&& !IsAlive(players.GetPlayerControlledEntity(takeover.m_iPlayerId))
			&& GetPlayerIdentity(takeover.m_iPlayerId) == takeover.m_sIdentity
			&& m_State.m_RiflemanKits.CanTakeOver(takeover.m_sIdentity, takeover.m_Bot.m_sKey)
			&& !m_EliminatedPlayers.Contains(takeover.m_sIdentity)
			&& m_Selection.GetAssignedTeam(takeover.m_iPlayerId) == m_aTeams[takeover.m_Bot.m_iTeam].m_sKey
			&& IsAlive(takeover.m_Bot.m_Actor)
			&& players.GetPlayerIdFromControlledEntity(takeover.m_Bot.m_Actor) == 0;
	}

	void OnTakeoverFinished(MS_SurvivorTakeover takeover, bool succeeded)
	{
		int playerId = takeover.m_iPlayerId;
		if (m_Takeovers.Get(playerId) != takeover) return;
		m_Takeovers.Remove(playerId);
		MS_SurvivorBot bot = takeover.m_Bot;
		bot.m_iReservedPlayer = 0;
		MS_SpawnLogic spawn = MS_SpawnLogic.Cast(SCR_RespawnSystemComponent.GetInstance().GetSpawnLogic());
		if (succeeded && GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId) == bot.m_Actor)
		{
			IEntity actor = bot.m_Actor;
			MS_Participant player = m_Roster.TransferBotToPlayer(bot.m_sKey, playerId, actor);
			if (player) m_ParticipantTeams.Set(player.m_sId, m_aTeams[bot.m_iTeam].m_sKey);
			m_ParticipantTeams.Remove("bot:" + bot.m_sKey);
			m_EnteredPlayers.Insert(takeover.m_sIdentity);
			bot.m_bRetired = true;
			bot.m_bEliminated = true;
			ReleaseBot(bot);
			GetOnBotSlotRetired().Invoke(bot.m_sKey);
			// Reuse shared admission bookkeeping; no loadout or placement is applied.
			spawn.OnVoroPlayerPossessed(playerId, actor, takeover.m_iSequence, false);
			return;
		}
		m_FailedTakeovers.Insert(playerId);
		PrintFormat("MS_SURVIVOR event=takeover_failed player=%1 bot=%2 alive=%3", playerId, bot.m_sKey, IsAlive(bot.m_Actor), level: LogLevel.WARNING);
		if (m_bActive && GetGame().GetPlayerManager().GetPlayerController(playerId) == takeover.m_Controller)
			GetGame().GetCallqueue().CallLater(spawn.RetryFailedVoroSpawn, 0, false, playerId, takeover.m_iSequence);
	}

	protected void CancelTakeovers()
	{
		array<ref MS_SurvivorTakeover> pending = {};
		foreach (MS_SurvivorTakeover takeover : m_Takeovers) pending.Insert(takeover);
		foreach (MS_SurvivorTakeover request : pending)
		{
			if (request.m_Request) request.m_Request.MS_CancelTakeover();
			request.m_Bot.m_iReservedPlayer = 0;
		}
		m_Takeovers.Clear();
	}

	override void OnControllableDestroyed(notnull SCR_InstigatorContextData instigatorContextData)
	{
		super.OnControllableDestroyed(instigatorContextData);
		if (!m_bLive || !m_Context.m_Entities.Contains(instigatorContextData.GetVictimEntity())) return;
		int playerId = instigatorContextData.GetVictimPlayerID();
		if (playerId <= 0) return;
		string identity = GetPlayerIdentity(playerId);
		if (identity.IsEmpty()) return;
		m_EnteredPlayers.Insert(identity);
		if (!CanEnter(playerId, MS_EPlayerEntry.RESPAWN))
			m_EliminatedPlayers.Insert(identity);
	}

	protected bool CanRespawnBot(MS_SurvivorBot bot)
	{
		if (bot.m_bRetired || bot.m_bEliminated || !m_bActive) return false;
		SL_BotSlot slot = m_Selection.GetBotSlot(bot.m_sKey);
		if (!slot || !slot.desired || !NeedsBotForTeam(m_aTeams[bot.m_iTeam].m_sKey, bot.m_sKey)) return false;
		if (!m_bLive) return !bot.m_bSpawned;
		return (!bot.m_bSpawned || m_Matchup.m_bAllowRespawns) && !RoundClockExpired()
			&& !m_aTeams[bot.m_iTeam].m_bBotsClosed;
	}

	bool StartRound(out string failureReason)
	{
		failureReason = "";
		RefreshBoundary();
		if (!m_SafeSide)
		{
			failureReason = "survivor_boundary_unavailable";
			return false;
		}
		m_bLive = true;
		m_fDeadline = m_State.GetSynchronizedTimeSeconds() + m_Matchup.ResolveTimeLimitSeconds(600);
		PublishClock();
		PrintFormat("MS_SURVIVOR event=started sequence=%1 arena=%2 wallClock=%3", m_Context.m_iMatchSequence, m_Context.m_sArenaId, m_bWallClock);
		return true;
	}

	protected void RefreshBoundary()
	{
		m_bWallClock = false;
		if (!m_Zone || m_Zone.GetActiveZoneId() != m_Context.m_sArenaId || m_Zone.GetActiveOverrideKey() != m_sBoundaryOverrideKey) return;
		RV_ZoneShape snapshot = m_Zone.GetZoneShape();
		if (!snapshot || !snapshot.IsValid()) return;
		bool moving = m_Motion && m_Motion.IsRunning();
		m_bWallClock = m_Matchup.m_bFinishWithWall && moving;
		// Stopping motion can restore the authored starting wall. Score against
		// the last published position of this round's wall until motion resumes.
		RV_CompiledVeilDescriptor veil = m_Zone.GetActiveVeilDescriptor();
		if (!m_bLive || moving || !veil || !veil.HasMotion()) m_SafeSide = snapshot;
	}

	protected void PublishClock()
	{
		if (m_bWallClock)
			m_fDeadline = m_State.GetSynchronizedTimeSeconds() + m_Motion.GetStraightWallRemainingSeconds();
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_LIVE, m_fDeadline, m_Context.m_sArenaId, GetBoundaryOverrideKey());
	}
	protected bool RoundClockExpired()
	{
		if (!m_bLive) return false;
		if (m_bWallClock && m_Motion && m_Motion.IsRunning()) return m_Motion.IsStraightWallTravelComplete();
		return m_State.GetSynchronizedTimeSeconds() >= m_fDeadline;
	}

	void Tick()
	{
		if (m_bLive) RefreshBoundary();
		float now = m_State.GetSynchronizedTimeSeconds();
		if (now < m_fNextTick) return;
		m_fNextTick = now + 0.25;
		SyncHumans();
		SyncBotSlots();
		// Bots approach before the round goes live.
		if (m_WalkAboard) m_WalkAboard.Update();
		if (m_bLive)
		{
			PublishClock();
			foreach (MS_SurvivorTeam team : m_aTeams)
			{
				if (!team.m_bClosed && m_Placement.GetRespawnAreaAvailability(team.m_sKey, false) == VDEP_ESpawnAreaAvailability.UNUSABLE)
				{
					team.m_bClosed = true;
					PrintFormat("MS_SURVIVOR event=spawns_closed sequence=%1 team=%2 controller=human", m_Context.m_iMatchSequence, team.m_sKey, level: LogLevel.DEBUG);
				}
				if (!team.m_bBotsClosed && m_Placement.GetRespawnAreaAvailability(team.m_sKey, true) == VDEP_ESpawnAreaAvailability.UNUSABLE)
				{
					team.m_bBotsClosed = true;
					PrintFormat("MS_SURVIVOR event=spawns_closed sequence=%1 team=%2 controller=bot", m_Context.m_iMatchSequence, team.m_sKey, level: LogLevel.DEBUG);
				}
			}
			TryEvacuate();
			UpdateBoarding(now);
			UpdateSpectators();
		}
		foreach (MS_SurvivorBot bot : m_Bots)
		{
			if (bot.m_iReservedPlayer > 0) continue;
			if (bot.m_Actor && !IsAlive(bot.m_Actor)) ReleaseBot(bot);
			if (bot.m_bRetired || IsAlive(bot.m_Actor)) continue;
			if (!CanRespawnBot(bot)) { m_Placement.CancelBot(bot.m_sKey); continue; }
			if (now < bot.m_fRespawnAt || m_Placement.HasPendingBot(bot.m_sKey)) continue;
			if (!m_Placement.SubmitBotPlacement(bot.m_iTeam, bot.m_sKey, bot.m_bSpawned, false))
				bot.m_fRespawnAt = now + Math.Max(m_Matchup.m_iRespawnSeconds, 1);
		}
	}

	bool IsPopulationReady()
	{
		foreach (MS_SurvivorBot bot : m_Bots)
		{
			if (!bot.m_bRetired && !bot.m_bSpawned && (m_Placement.IsWaitingForInitialBotPlacement(bot.m_sKey)
				|| m_Roster.GetParticipants().IsEmpty())) return false;
		}
		return true;
	}

	protected void SyncHumans()
	{
		array<int> players = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		foreach (int playerId : players)
		{
			IEntity actor = manager.GetPlayerControlledEntity(playerId);
			if (!actor || !m_Context.m_Entities.Contains(actor)) continue;
			MS_Participant participant = m_Roster.BindPlayer(playerId, actor);
			if (participant) m_ParticipantTeams.Set(participant.m_sId, m_Selection.GetAssignedTeam(playerId));
			string identity = GetPlayerIdentity(playerId);
			if (!identity.IsEmpty()) m_EnteredPlayers.Insert(identity);
		}
	}

	protected void SyncBotSlots()
	{
		array<string> desired = {};
		foreach (SL_BotSlot slot : m_Selection.GetDesiredBotSlots())
		{
			int team = FindTeam(slot.teamKey);
			if (team < 0) continue;
			desired.Insert(slot.botKey);
			MS_SurvivorBot existingSlot;
			if (m_Bots.Find(slot.botKey, existingSlot))
			{
				if (!existingSlot.m_bEliminated && (!m_bLive || (m_Matchup.m_bAllowRespawns && !m_aTeams[team].m_bBotsClosed))) existingSlot.m_bRetired = false;
				continue;
			}
			// New backfill after a disconnect must not undo an elimination.
			if (m_bLive && (!m_Matchup.m_bAllowRespawns || m_aTeams[team].m_bBotsClosed)) continue;
			MS_SurvivorBot bot = new MS_SurvivorBot();
			bot.m_sKey = slot.botKey;
			bot.m_iTeam = team;
			m_Bots.Set(slot.botKey, bot);
		}
		foreach (MS_SurvivorBot existing : m_Bots)
		{
			if (existing.m_bRetired || desired.Contains(existing.m_sKey)) continue;
			// A roster change cannot remove a survivor before a human actually possesses it.
			if (existing.m_iReservedPlayer > 0 || (m_bLive && IsAlive(existing.m_Actor))) continue;
			existing.m_bRetired = true;
			m_Placement.CancelBot(existing.m_sKey);
			IEntity retiredActor = existing.m_Actor;
			ReleaseBot(existing);
			if (retiredActor) SCR_EntityHelper.DeleteEntityAndChildren(retiredActor);
			GetOnBotSlotRetired().Invoke(existing.m_sKey);
		}
	}

	protected bool IsCurrentParticipant(MS_Participant participant)
	{
		if (participant.m_iPlayerId > 0)
			return GetGame().GetPlayerManager().IsPlayerConnected(participant.m_iPlayerId)
				&& GetGame().GetPlayerManager().GetPlayerControlledEntity(participant.m_iPlayerId) == participant.m_Actor;
		MS_SurvivorBot bot;
		return m_Bots.Find(participant.m_sBotKey, bot) && !bot.m_bRetired && bot.m_Actor == participant.m_Actor;
	}
	static bool IsAlive(IEntity actor)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(actor);
		return character && !character.IsDeleted() && character.GetCharacterController()
			&& character.GetCharacterController().GetLifeState() != ECharacterLifeState.DEAD;
	}
	protected MS_SurvivalOutcome CollectSurvivors()
	{
		MS_SurvivalOutcome outcome = new MS_SurvivalOutcome(UsesIndividualWinners());
		foreach (MS_Participant participant : m_Roster.GetParticipants())
		{
			if (!IsCurrentParticipant(participant) || !IsAlive(participant.m_Actor)) continue;
			outcome.AddLiving(participant, m_ParticipantTeams.Get(participant.m_sId),
				m_SafeSide.Contains(participant.m_Actor.GetOrigin()));
		}
		return outcome;
	}

	bool ShouldFinish()
	{
		// Possession can finish between the population ticks, including on the expiry frame.
		SyncHumans();
		if (RoundClockExpired()) return true;
		MS_SurvivalOutcome outcome = CollectSurvivors();
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int playerId : players)
		{
			if (IsAlive(GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId)) || !CanEnter(playerId, MS_EPlayerEntry.RESPAWN)
				|| m_State.IsWaitingForNextMatch(playerId)) continue;
			outcome.AddPending("pending:" + playerId, m_Selection.GetAssignedTeam(playerId));
		}
		foreach (MS_SurvivorBot bot : m_Bots)
		{
			if (IsAlive(bot.m_Actor) || !CanRespawnBot(bot)) continue;
			outcome.AddPending("bot:" + bot.m_sKey, m_aTeams[bot.m_iTeam].m_sKey);
		}
		return outcome.ShouldFinish(false, m_Matchup.m_iLastContenders);
	}

	MS_MatchResult FinishRound()
	{
		StopPlayerStandIns();
		bool expired = RoundClockExpired();
		m_bLive = false;
		m_bActive = false;
		CancelTakeovers();
		array<MS_Participant> participants = m_Roster.GetParticipants();
		// Close respawns before killing. A native death callback cannot enqueue a replacement.
		foreach (MS_Participant subject : participants)
		{
			if (!IsCurrentParticipant(subject) || !IsAlive(subject.m_Actor)) continue;
			if (expired && !m_SafeSide.Contains(subject.m_Actor.GetOrigin()))
			{
				SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(subject.m_Actor);
				if (damage) damage.Kill(Instigator.CreateInstigator(GetGame().GetGameMode()));
			}
		}
		MS_SurvivalOutcome outcome = CollectSurvivors();
		MS_MatchResult result = outcome.CreateResult(m_Context, expired);
		string caption = "NO SURVIVORS";
		if (UsesIndividualWinners())
			caption = string.Format("%1 OUT OF %2 MADE IT", result.m_aWinnerIds.Count(), participants.Count());
		else if (!result.m_aWinnerIds.IsEmpty())
		{
			caption = "WINNING TEAMS";
			foreach (string teamKey : result.m_aWinnerIds)
			{
				string name = teamKey;
				foreach (SL_TeamDisplayInfo info : m_Selection.GetTeamDisplayInfo()) { if (info.teamKey == teamKey) name = info.displayName; }
				caption += "\n" + name;
			}
		}
		m_Presentation.Publish(m_Context.m_iMatchSequence, -1, participants.Count(), caption, outcome.GetSurvivingPlayers());
		CancelPlacements();
		// Native deaths settle next frame; keep following survivors or the fallback throughout results.
		GetGame().GetCallqueue().CallLater(UpdateSpectators, 250, true);
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE,
			m_State.GetSynchronizedTimeSeconds() + m_Context.m_iCompleteDurationMs / 1000.0, m_Context.m_sArenaId, GetBoundaryOverrideKey());
		PrintFormat("MS_SURVIVOR event=result sequence=%1 expired=%2 winners=%3", m_Context.m_iMatchSequence, expired, SCR_StringHelper.Join(",", result.m_aWinnerIds));
		return result;
	}

	protected void CancelPlacements()
	{
		foreach (MS_SurvivorBot bot : m_Bots) m_Placement.CancelBot(bot.m_sKey);
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int playerId : players) m_Placement.CancelHuman(playerId);
	}
	void Stop()
	{
		StopPlayerStandIns();
		GetGame().GetCallqueue().Remove(UpdateSpectators);
		if (m_Selection) m_Selection.GetOnConnectorIdentityChanged().Remove(OnPlayerIdentityChanged);
		m_bActive = false;
		m_bLive = false;
		CancelTakeovers();
		if (m_Placement) CancelPlacements();
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		foreach (int playerId, IEntity target : m_Spectating) { if (spectator) spectator.EndSpectating(playerId); }
		m_Spectating.Clear();
		m_FallbackCamera = null;
		m_SafeSide = null;
		foreach (MS_SurvivorBot bot : m_Bots)
		{
			if (m_Selection) m_Selection.SetBotActorPresent(bot.m_sKey, false);
			if (bot.m_Group && bot.m_Waypoint) bot.m_Group.RemoveWaypoint(bot.m_Waypoint);
		}
		m_aTeams.Clear();
		m_Bots.Clear();
		m_Roster = null;
		if (m_Boarding) m_Boarding.Stop();
		m_Boarding = null;
		m_WalkAboard = null;
		m_Context = null;
		m_ParticipantTeams.Clear();
		m_EliminatedPlayers.Clear();
		m_EnteredPlayers.Clear();
		m_FailedTakeovers.Clear();
		if (m_Presentation) m_Presentation.Clear();
	}

	IEntity GetSpectatorStreamingTarget(int playerId)
	{
		IEntity target = m_Spectating.Get(playerId);
		MS_SpectatorCamera camera = MS_SpectatorCamera.Cast(target);
		if (camera) return camera.GetStreamingTarget();
		return target;
	}

	protected void UpdateSpectators()
	{
		if (m_FallbackCamera) m_FallbackCamera.GetStreamingTarget();
		array<int> players = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		foreach (int playerId : players)
		{
			// Identity and faction assignment can arrive after the connection callback.
			string identity = GetPlayerIdentity(playerId);
			if (identity.IsEmpty() || FindTeam(m_Selection.GetAssignedTeam(playerId)) < 0) continue;
			if (HasPlayerStandIn(playerId) || m_Takeovers.Contains(playerId) || FindTakeoverBot(playerId)) continue;
			bool eligible = CanEnter(playerId, MS_EPlayerEntry.RESPAWN) && !m_State.IsWaitingForNextMatch(playerId);
			if (IsAlive(manager.GetPlayerControlledEntity(playerId)) || (eligible && !m_Placement.IsHumanPlacementRetryBlocked(playerId)))
			{
				if (m_Spectating.Contains(playerId)) { spectator.EndSpectating(playerId); m_Spectating.Remove(playerId); }
				continue;
			}
			if (!eligible)
			{
				m_Placement.CancelHuman(playerId);
				m_EliminatedPlayers.Insert(identity);
				m_State.SetWaitingForNextMatch(playerId, true);
			}
			IEntity target = spectator.SpectateBest(playerId, !UsesIndividualWinners());
			if (!target && m_Spectating.Get(playerId) != m_FallbackCamera
				&& spectator.BeginCameraSpectating(playerId, MS_SurvivorWallCamera.CAMERA_NAME))
			{
				target = m_FallbackCamera;
			}
			if (target) m_Spectating.Set(playerId, target);
		}
	}

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		MS_SurvivorTakeover takeover;
		if (m_Takeovers.Find(playerId, takeover))
		{
			// Remove first so cancellation cannot schedule another entry for this connection.
			m_Takeovers.Remove(playerId);
			takeover.m_Bot.m_iReservedPlayer = 0;
			if (takeover.m_Request) takeover.m_Request.MS_CancelTakeover();
		}
		m_Spectating.Remove(playerId);
		m_FailedTakeovers.RemoveItem(playerId);
		super.OnPlayerDisconnected(playerId, cause, timeout);
	}

	protected void UpdateBoarding(float now)
	{
		if ((!m_Boarding && !m_WalkAboard) || m_bDeparted) return;
		foreach (MS_SurvivorBot bot : m_Bots)
		{
			if (bot.m_bRetired || bot.m_iReservedPlayer > 0) continue;
			if (m_Boarding) m_Boarding.Tick(bot.m_Actor, bot.m_Group, bot.m_Waypoint, now);
			if (m_WalkAboard) m_WalkAboard.Tick(bot.m_Group, bot.m_Waypoint);
		}
	}

	// Every team's bots need an equipped character of its faction.
	bool ValidateBotCharacters(MS_CompiledMatchupAuthoring entry, out string failureReason)
	{
		failureReason = "";
		foreach (MS_CompiledMatchupTeamAuthoring team : entry.m_aTeams)
		{
			Resource character = Resource.Load(FindBotCharacter(team.m_sTeamKey));
			if (!character || !character.IsValid())
			{
				failureReason = "survivor_bot_character_missing:" + team.m_sTeamKey;
				return false;
			}
		}
		return true;
	}

	protected ResourceName FindBotCharacter(string factionKey)
	{
		ResourceName found;
		foreach (MS_SurvivorBotCharacter character : m_aCharacters)
		{
			if (character.m_sFactionKey == factionKey)
				found = character.m_rCharacter;
		}
		return found;
	}

	static bool ValidateEvacuation(MS_SurvivorMatchupEntity matchup, RV_CompiledVeilDescriptor veil, BaseWorld world, out string failureReason)
	{
		failureReason = "";
		if (!matchup.m_Evacuation || !matchup.m_Evacuation.m_bEnabled) return true;
		if (!veil || !veil.IsStraightWall() || !veil.HasMotion())
		{
			failureReason = "survivor_evacuation_requires_wall_destination";
			return false;
		}
		RV_ZoneStraightWall finalWall = new RV_ZoneStraightWall();
		veil.ConfigureStraightShape(finalWall, 1);
		vector destination = matchup.CoordToParent(matchup.m_Evacuation.m_vSafePosition);
		if (finalWall.SignedDistance(destination) > -30 || world.GetSurfaceY(destination[0], destination[2]) <= 0)
		{
			failureReason = "survivor_evacuation_destination_requires_land_30m_beyond_final_inner_boundary";
			return false;
		}
		return true;
	}

	protected void TryEvacuate()
	{
		MS_SurvivorEvacuationSettings settings = m_Matchup.m_Evacuation;
		if (m_bDeparted || !settings || !settings.m_bEnabled) return;
		if (m_SafeSide.SignedDistance(m_vConvene) < -settings.m_fWallClearance) return;
		m_bDeparted = true;
		if (m_Boarding) m_Boarding.Stop();
		int moved;
		foreach (MS_Participant participant : m_Roster.GetParticipants())
		{
			IEntity actor = participant.m_Actor;
			if (!IsCurrentParticipant(participant) || !IsAlive(actor)
				|| vector.DistanceXZ(actor.GetOrigin(), m_vConvene) > settings.m_fPickupRadius) continue;
			vector destination = m_Matchup.CoordToParent(settings.m_vSafePosition);
			int column = moved % 6;
			int row = moved / 6;
			destination += Vector(column * 2 - 5, 0, row * 2);
			destination[1] = GetGame().GetWorld().GetSurfaceY(destination[0], destination[2]) + 0.2;
			vector transform[4];
			actor.GetWorldTransform(transform);
			transform[3] = destination;
			// The native character mover also handles compartment exit on the character's owner.
			SCR_EditableCharacterComponent editable = SCR_EditableCharacterComponent.Cast(actor.FindComponent(SCR_EditableEntityComponent));
			if (!editable || !editable.SetTransform(transform)) continue;
			MS_SurvivorBot bot;
			if (m_Bots.Find(participant.m_sBotKey, bot) && bot.m_Waypoint)
			{
				bot.m_Group.RemoveWaypoint(bot.m_Waypoint);
				bot.m_Waypoint.SetOrigin(destination);
				bot.m_Group.AddWaypointToGroup(bot.m_Waypoint);
			}
			moved++;
		}
	}

	override bool IsActiveForGeneration(int matchSequence) { return m_bActive && m_Context && m_Context.m_iMatchSequence == matchSequence; }
	override bool CreatePlayerStandIn(MS_DisconnectedPlayer standIn, IEntity body)
	{
		int team = FindTeam(standIn.m_sTeamKey);
		float completionRadius = 5;
		if (m_Boarding) completionRadius = Math.Min(completionRadius, m_Boarding.GetArrivalRadius() * 0.5);
		if (team < 0 || !standIn.ReplacePlayer(m_Context.m_Entities, m_GroupResource,
			m_WaypointResource, body, standIn.m_sTeamKey, m_vConvene, completionRadius)) return false;
		standIn.m_iTeam = team;
		MS_SurvivorBot bot = new MS_SurvivorBot();
		bot.m_sKey = standIn.m_sBotKey;
		bot.m_iTeam = team;
		bot.m_bSpawned = true;
		bot.m_Actor = standIn.m_Actor;
		bot.m_Group = standIn.m_Group;
		bot.m_Waypoint = standIn.m_Waypoint;
		m_Bots.Set(bot.m_sKey, bot);
		return true;
	}
	override bool CanRespawnPlayerStandIn(MS_DisconnectedPlayer standIn)
	{
		MS_SurvivorBot bot = m_Bots.Get(standIn.m_sBotKey);
		return m_bActive && m_bLive && m_Matchup.m_bAllowRespawns && !RoundClockExpired()
			&& !m_aTeams[standIn.m_iTeam].m_bBotsClosed && (!bot || !bot.m_bEliminated);
	}
	override void OnPlayerStandInReady(MS_DisconnectedPlayer standIn)
	{
		MS_Participant participant = m_Roster.BindDisconnectedPlayer(standIn.m_sIdentity, standIn.m_sBotKey, standIn.m_Actor);
		m_ParticipantTeams.Set(participant.m_sId, standIn.m_sTeamKey);
	}
	override void ReleasePlayerStandIn(MS_DisconnectedPlayer standIn, int playerId)
	{
		MS_SurvivorBot bot = m_Bots.Get(standIn.m_sBotKey);
		if (!bot) return;
		m_Roster.BindPlayer(playerId, bot.m_Actor);
		bot.m_bRetired = true;
		ReleaseBot(bot);
		m_Spectating.Remove(playerId);
	}
	override string GetSaltLineTeamKeyForVoro(int team) { return m_aTeams[team].m_sKey; }
	override FactionKey GetFactionKeyForVoro(int team) { return m_aTeams[team].m_sKey; }
	override array<ref MS_BotActorBinding> GetManagedBotActorBindings()
	{
		array<ref MS_BotActorBinding> bindings = {};
		foreach (MS_SurvivorBot bot : m_Bots) { if (IsAlive(bot.m_Actor)) bindings.Insert(new MS_BotActorBinding(bot.m_sKey, bot.m_Actor, m_aTeams[bot.m_iTeam].m_sKey)); }
		return bindings;
	}
	override bool IsManagedBotActor(string botKey, IEntity actor)
	{
		MS_SurvivorBot bot;
		return m_Bots.Find(botKey, bot) && bot.m_Actor == actor && !bot.m_bRetired;
	}
	override void AppendVoroParticipants(VDEP_SpawnRequest request, VDEP_SpawnParticipantSnapshot snapshot)
	{
		foreach (MS_SurvivorBot bot : m_Bots)
		{
			if (!IsAlive(bot.m_Actor)) continue;
			string team = m_aTeams[bot.m_iTeam].m_sKey;
			VDEP_SpawnParticipant participant = new VDEP_SpawnParticipant(bot.m_Actor, bot.m_Actor.GetOrigin(), 0.5, 0.25, team);
			if (!UsesIndividualWinners() && team == request.m_sTeamKey) snapshot.m_aFriendlies.Insert(participant);
			else snapshot.m_aEnemies.Insert(participant);
		}
	}
	override VDEP_ESpawnMaterializeOutcome MaterializeVoroBot(int team, string botKey, int matchSequence,
		bool initialPlacement, bool consumeRefillCredit, VDEP_SpawnResult result, out IEntity committedEntity)
	{
		committedEntity = null;
		MS_SurvivorBot bot;
		if (!IsActiveForGeneration(matchSequence) || !m_Bots.Find(botKey, bot) || bot.m_Actor || !CanRespawnBot(bot))
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		float completionRadius = 5;
		if (m_Boarding) completionRadius = Math.Min(completionRadius, m_Boarding.GetArrivalRadius() * 0.5);
		if (m_WalkAboard) completionRadius = MS_BotWalkAboard.COMPLETION_RADIUS;
		Resource character = MS_OPZOIdentityAdapterComponent.ResolveBotCharacter(botKey, m_aTeams[team].m_sKey, m_aTeams[team].m_Character);
		if (!bot.Materialize(m_Context.m_Entities, m_GroupResource, m_WaypointResource,
			character, m_aTeams[team].m_sKey, result, m_vConvene, completionRadius, "survivor"))
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		IEntity actor = bot.m_Actor;
		bot.m_bSpawned = true;
		MS_Participant participant = m_Roster.BindBot(botKey, actor);
		m_ParticipantTeams.Set(participant.m_sId, m_aTeams[team].m_sKey);
		m_Selection.SetBotActorPresent(botKey, true);
		GetOnBotActorReady().Invoke(botKey, actor);
		committedEntity = actor;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}
	override void OnVoroBotRequestTerminal(int team, string botKey, string teamKey, int matchSequence,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		MS_SurvivorBot bot;
		if (IsActiveForGeneration(matchSequence) && state == VDEP_ESpawnRequestState.FAILED && m_Bots.Find(botKey, bot))
			bot.m_fRespawnAt = m_State.GetSynchronizedTimeSeconds() + Math.Max(m_Matchup.m_iRespawnSeconds, 1);
	}
	protected void ReleaseBot(MS_SurvivorBot bot)
	{
		if (m_Boarding) m_Boarding.Cancel(bot.m_Actor);
		if (bot.m_Group) bot.m_Group.DeactivateAI();
		if (bot.m_Actor)
		{
			GetOnBotActorReleased().Invoke(bot.m_sKey, bot.m_Actor);
			if (bot.m_Group) bot.m_Group.RemoveAIEntityFromGroup(bot.m_Actor);
		}
		bot.m_Actor = null;
		bot.m_fRespawnAt = m_State.GetSynchronizedTimeSeconds() + m_Matchup.m_iRespawnSeconds;
		m_Selection.SetBotActorPresent(bot.m_sKey, false);
	}

	override void OnGameEnd()
	{
		if (Replication.IsServer()) Stop();
		super.OnGameEnd();
	}
}
