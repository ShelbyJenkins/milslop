[EntityEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Individual deathmatch. One hostile FFA affiliation pool; everyone spawns separately across the arena.")]
class MS_FreeForAllMatchupEntityClass : MS_MatchupEntityClass {}
class MS_FreeForAllMatchupEntity : MS_MatchupEntity
{
	[Attribute("3", UIWidgets.EditBox, "Respawn delay for humans and bots, in seconds.", "1 30 1", category: "Free for all")]
	int m_iRespawnSeconds;
	override MS_AuthoredModeFactory CreateModeFactory() { return new MS_FreeForAllModeFactory(); }
	override string GetModeId() { return "free-for-all"; }
	override string GetRulesetId() { return "deathmatch"; }
	override string GetModeDisplayName(int teamCount) { return "Free for All"; }
}

class MS_FreeForAllModeFactory : MS_AuthoredModeFactory
{
	static const int DEFAULT_TIME_LIMIT_SECONDS = 180;

	override MS_ModeModule CreateMode(MS_MatchContext context) { return new MS_FreeForAllModeModule(); }
	override int ResolveTimeLimitSeconds(MS_MatchupEntity matchup) { return matchup.ResolveTimeLimitSeconds(DEFAULT_TIME_LIMIT_SECONDS); }

	override void ValidateServices(MS_StartupContext context)
	{
		context.RequireComponent(MS_FreeForAllComponent, "FFA");
		context.RequireComponent(MS_StandingsLineComponent, "FFA");
		context.RequireSelfHostileFaction("FFA", "FFA");
		context.RequireResource(MS_FreeForAllComponent.CHARACTER_PREFAB, SCR_ChimeraCharacter, "FFA");
		context.RequireResource(MS_BotActor.GROUP_PREFAB, SCR_AIGroup, "FFA");
		context.RequireResource(MS_BotActor.MOVE_WAYPOINT_PREFAB, AIWaypoint, "FFA");
	}

	override bool AddMatchup(MS_ScenarioCompiledAuthoring compiled, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry, out string failureReason)
	{
		failureReason = "";
		MS_FreeForAllMatchupEntity matchup = MS_FreeForAllMatchupEntity.Cast(entry.m_Matchup);
		if (matchup.m_iRespawnSeconds < 1 || matchup.m_iRespawnSeconds > 30 || entry.m_aTeams.Count() != 1)
		{
			failureReason = "FFA deathmatch requires one affiliation pool and a respawn delay of 1 to 30 seconds";
			return false;
		}
		MS_CompiledMatchupTeamAuthoring pool = entry.m_aTeams[0];
		if (pool.m_sTeamKey != "FFA" || !pool.m_bRandomSpawnInArena)
		{
			failureReason = "FFA requires the FFA affiliation and random arena spawns";
			return false;
		}
		return true;
	}
}

class MS_FreeForAllModeModule : MS_EnvironmentModeModule
{
	protected MS_FreeForAllComponent m_Gameplay;
	protected MS_DeploymentStateComponent m_State;
	protected MS_VoroSpawnAdapterComponent m_Placement;
	protected MS_SpawnLogic m_Spawn;
	protected MS_FreeForAllMatchupEntity m_Matchup;
	protected float m_fDeadline;
	protected ref MS_InitialHumanDeployment m_HumanDeployment;

	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		MS_CompiledArenaAuthoring arena;
		if (!MS_MatchupCompiler.FindArenaById(GetGame().GetWorld(), m_Context.m_sArenaId, arena, failureReason))
			return MS_EOperationStatus.FAILED;
		MS_CompiledMatchupAuthoring entry = arena.FindCompiledMatchupById(m_Context.m_sPlaylistEntryId);
		if (entry) m_Matchup = MS_FreeForAllMatchupEntity.Cast(entry.m_Matchup);
		IEntity owner = GetGame().GetGameMode();
		m_Gameplay = MS_FreeForAllComponent.Cast(owner.FindComponent(MS_FreeForAllComponent));
		m_State = MS_DeploymentStateComponent.GetInstance();
		m_Placement = MS_VoroSpawnAdapterComponent.Cast(owner.FindComponent(MS_VoroSpawnAdapterComponent));
		m_Spawn = MS_SpawnLogic.Cast(SCR_RespawnSystemComponent.GetInstance().GetSpawnLogic());
		if (!m_Matchup || !m_Gameplay || !m_State || !m_Placement || !m_Spawn)
		{
			failureReason = "FFA deployment services unavailable";
			return MS_EOperationStatus.FAILED;
		}
		int respawnSeconds = m_Matchup.m_iRespawnSeconds;
		if (!m_Gameplay.Begin(m_Context, arena.m_Arena.GetOrigin(), respawnSeconds, failureReason))
			return MS_EOperationStatus.FAILED;
		m_State.ConfigureGameplay(m_Gameplay, respawnSeconds, 0, new MS_IndividualDeploymentPolicy(true, true));
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_STARTING, 0, m_Context.m_sArenaId, "");
		m_HumanDeployment = new MS_InitialHumanDeployment(m_Spawn, m_Placement, m_Context.m_iMatchSequence);
		VDEP_ESpawnFailure failure;
		if (!m_HumanDeployment.Begin(MS_MatchupCompiler.BuildCombatArenaKey(m_Context.m_sPlaylistEntryId),
			m_Context.m_sArenaId, failure))
		{
			failureReason = "FFA spawn scope failed: " + typename.EnumToString(VDEP_ESpawnFailure, failure);
			return MS_EOperationStatus.FAILED;
		}
		return PollStart(failureReason);
	}

	override MS_EOperationStatus PollStart(out string failureReason)
	{
		failureReason = "";
		m_HumanDeployment.Issue();
		m_Gameplay.Tick();
		if (!m_HumanDeployment.AreCommitted()
			|| !m_Gameplay.IsPopulationReady()) return MS_EOperationStatus.PENDING;
		m_fDeadline = m_State.GetSynchronizedTimeSeconds() + m_Matchup.ResolveTimeLimitSeconds(MS_FreeForAllModeFactory.DEFAULT_TIME_LIMIT_SECONDS);
		m_Gameplay.StartScoring(m_fDeadline);
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_LIVE,
			m_fDeadline, m_Context.m_sArenaId, "");
		PrintFormat("MS_FFA event=started matchSequence=%1 endsAt=%2", m_Context.m_iMatchSequence, m_fDeadline, level: LogLevel.DEBUG);
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollMatch(out MS_MatchResult result, out string failureReason)
	{
		result = null;
		failureReason = "";
		m_Gameplay.Tick();
		MS_SpectatorComponent.GetInstance().SpectateWaitingPlayers();
		if (m_State.GetSynchronizedTimeSeconds() < m_fDeadline) return MS_EOperationStatus.PENDING;
		result = m_Gameplay.BuildResult();
		m_Gameplay.StopScoring();
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE,
			m_State.GetSynchronizedTimeSeconds() + m_Context.m_iCompleteDurationMs / 1000.0, m_Context.m_sArenaId, "");
		return MS_EOperationStatus.SUCCEEDED;
	}

	override void PollResults() { MS_SpectatorComponent.GetInstance().SpectateWaitingPlayers(); }

	override void ForceTeardown()
	{
		if (m_Gameplay) m_Gameplay.Stop();
		super.ForceTeardown();
	}
}

class MS_FreeForAllBot : MS_BotActor
{
	string m_sKey;
	float m_fRespawnAt;
	bool m_bSpawned;
}

[ComponentEditorProps(category: "GameScripted/Mil Slop")]
class MS_FreeForAllComponentClass : MS_BotSpawnProviderComponentClass {}
class MS_FreeForAllComponent : MS_BotSpawnProviderComponent
{
	static const ResourceName CHARACTER_PREFAB = MS_FFARiflemanKits.PREFAB;

	protected ref MS_MatchContext m_Context;
	protected ref MS_ParticipantRoster m_Roster;
	protected ref map<string, int> m_Kills = new map<string, int>();
	// Every participant in the order they joined, which the standings line follows.
	protected ref array<MS_Participant> m_aCompetitors = {};
	protected ref map<string, ref MS_FreeForAllBot> m_Bots = new map<string, ref MS_FreeForAllBot>();
	protected MS_VoroSpawnAdapterComponent m_Placement;
	protected SL_TeamSelectionComponent m_Teams;
	protected MS_StandingsLineComponent m_Standings;
	protected vector m_Convene;
	protected int m_iRespawnSeconds;
	protected bool m_bActive;
	protected bool m_bScoring;
	protected float m_fDeadline;
	protected ref Resource m_CharacterResource;
	protected ref Resource m_GroupResource;
	protected ref Resource m_WaypointResource;

	bool Begin(MS_MatchContext context, vector convene, int respawnSeconds, out string failureReason)
	{
		m_Context = context;
		m_Roster = new MS_ParticipantRoster();
		m_Kills.Clear();
		m_aCompetitors.Clear();
		m_Bots.Clear();
		m_bScoring = false;
		m_Convene = convene;
		m_iRespawnSeconds = respawnSeconds;
		m_Placement = MS_VoroSpawnAdapterComponent.Cast(GetOwner().FindComponent(MS_VoroSpawnAdapterComponent));
		m_Teams = SL_TeamSelectionComponent.GetInstance();
		m_CharacterResource = Resource.Load(CHARACTER_PREFAB);
		m_GroupResource = Resource.Load(MS_BotActor.GROUP_PREFAB);
		m_WaypointResource = Resource.Load(MS_BotActor.MOVE_WAYPOINT_PREFAB);
		Faction faction = GetGame().GetFactionManager().GetFactionByKey("FFA");
		if (!m_Placement || !m_Teams || !faction || faction.IsFactionFriendly(faction)
			|| !m_CharacterResource || !m_CharacterResource.IsValid()
			|| !m_GroupResource || !m_GroupResource.IsValid() || !m_WaypointResource || !m_WaypointResource.IsValid())
		{
			failureReason = "FFA requires a self-hostile faction, character, group and waypoint resources";
			return false;
		}
		m_Standings = MS_StandingsLineComponent.Cast(GetOwner().FindComponent(MS_StandingsLineComponent));
		if (!m_Standings)
		{
			failureReason = "FFA requires the standings line component on the game mode";
			return false;
		}
		foreach (SL_BotSlot slot : m_Teams.GetBotSlots("FFA"))
		{
			MS_FreeForAllBot bot = new MS_FreeForAllBot();
			bot.m_sKey = slot.botKey;
			m_Bots.Set(slot.botKey, bot);
		}
		m_bActive = true;
		BeginPlayerStandIns(context);
		failureReason = "";
		return true;
	}

	void StartScoring(float deadline)
	{
		SyncPlayers();
		m_bScoring = true;
		m_fDeadline = deadline;
		PublishStandings();
	}
	bool IsPopulationReady()
	{
		foreach (MS_FreeForAllBot bot : m_Bots)
		{
			if (bot.m_bSpawned) continue;
			SL_BotSlot slot = m_Teams.GetBotSlot(bot.m_sKey);
			if (slot && slot.desired && (m_Placement.IsWaitingForInitialBotPlacement(bot.m_sKey)
				|| m_Roster.GetParticipants().IsEmpty())) return false;
		}
		return true;
	}

	void Tick()
	{
		SyncPlayers();
		float now = MS_DeploymentStateComponent.GetInstance().GetSynchronizedTimeSeconds();
		foreach (MS_FreeForAllBot bot : m_Bots)
		{
			SL_BotSlot slot = m_Teams.GetBotSlot(bot.m_sKey);
			if (!slot || !slot.desired)
			{
				m_Placement.CancelBot(bot.m_sKey);
				continue;
			}
			if (bot.m_Actor || now < bot.m_fRespawnAt || m_Placement.HasPendingBot(bot.m_sKey)
				|| !NeedsBotForTeam("FFA", bot.m_sKey)) continue;
			if (!m_Placement.SubmitBotPlacement(0, bot.m_sKey, m_bScoring || bot.m_bSpawned, false))
				bot.m_fRespawnAt = now + m_iRespawnSeconds;
		}
	}

	override bool CreatePlayerStandIn(MS_DisconnectedPlayer standIn, IEntity body)
	{
		if (standIn.m_sTeamKey != "FFA" || !standIn.ReplacePlayer(m_Context.m_Entities,
			m_GroupResource, m_WaypointResource, body, "FFA", m_Convene, 10)) return false;
		MS_FreeForAllBot bot = new MS_FreeForAllBot();
		bot.m_sKey = standIn.m_sBotKey;
		bot.m_bSpawned = true;
		bot.m_Actor = standIn.m_Actor;
		bot.m_Group = standIn.m_Group;
		bot.m_Waypoint = standIn.m_Waypoint;
		m_Bots.Set(bot.m_sKey, bot);
		return true;
	}

	override void OnPlayerStandInReady(MS_DisconnectedPlayer standIn)
	{
		m_Roster.BindDisconnectedPlayer(standIn.m_sIdentity, standIn.m_sBotKey, standIn.m_Actor);
		if (m_bScoring) PublishStandings();
	}

	override void ReleasePlayerStandIn(MS_DisconnectedPlayer standIn, int playerId)
	{
		MS_FreeForAllBot bot = m_Bots.Get(standIn.m_sBotKey);
		if (!bot) return;
		m_Roster.BindPlayer(playerId, bot.m_Actor);
		GetOnBotActorReleased().Invoke(bot.m_sKey, bot.m_Actor);
		bot.m_Group.DeactivateAI();
		bot.m_Group.RemoveAIEntityFromGroup(bot.m_Actor);
		bot.m_Group.RemoveWaypoint(bot.m_Waypoint);
		bot.m_Actor = null;
		m_Teams.SetBotActorPresent(bot.m_sKey, false);
		PublishStandings();
	}

	protected void SyncPlayers()
	{
		array<int> players = {};
		PlayerManager manager = GetGame().GetPlayerManager();
		manager.GetPlayers(players);
		bool joined;
		foreach (int player : players)
		{
			IEntity actor = manager.GetPlayerControlledEntity(player);
			if (actor && m_Context.m_Entities.Contains(actor) && m_Roster.BindPlayer(player, actor)
				&& m_Standings.FindCompetitor(player) < 0)
				joined = true;
		}
		// A player new to the match, or back with a new player ID, joins the line.
		if (joined && m_bScoring) PublishStandings();
	}

	// Places competitors by kills, with equal kills sharing a place. Positions
	// compare their kills with the leading score; zero kills stay at the left.
	protected void PublishStandings()
	{
		foreach (MS_Participant participant : m_Roster.GetParticipants())
		{
			if (!m_aCompetitors.Contains(participant)) m_aCompetitors.Insert(participant);
		}
		int most;
		foreach (MS_Participant competitor : m_aCompetitors)
		{
			int kills = m_Kills.Get(competitor.m_sId);
			if (kills > most) most = kills;
		}
		array<int> positions = {};
		array<int> places = {};
		array<int> marksPassed = {};
		array<int> marks = {};
		foreach (MS_Participant scorer : m_aCompetitors)
		{
			int score = m_Kills.Get(scorer.m_sId);
			int position = 0;
			if (most > 0)
			{
				float share = score;
				position = Math.Round(share / most * MS_StandingsLineComponent.POSITION_SCALE);
			}
			positions.Insert(position);
			int place = 1;
			foreach (MS_Participant rival : m_aCompetitors)
			{
				if (m_Kills.Get(rival.m_sId) > score) place++;
			}
			places.Insert(place);
			marksPassed.Insert(0);
		}
		m_Standings.Publish(m_aCompetitors, positions, places, marksPassed, marks, true);
	}

	override bool IsActiveForGeneration(int matchSequence) { return m_bActive && m_Context && m_Context.m_iMatchSequence == matchSequence; }
	override array<ref MS_BotActorBinding> GetManagedBotActorBindings()
	{
		array<ref MS_BotActorBinding> bindings = {};
		foreach (MS_FreeForAllBot bot : m_Bots)
		{
			if (bot.m_Actor) bindings.Insert(new MS_BotActorBinding(bot.m_sKey, bot.m_Actor, "FFA"));
		}
		return bindings;
	}
	override string GetSaltLineTeamKeyForVoro(int team) { return "FFA"; }
	override FactionKey GetFactionKeyForVoro(int team) { return "FFA"; }
	override void AppendVoroParticipants(VDEP_SpawnRequest request, VDEP_SpawnParticipantSnapshot snapshot)
	{
		foreach (MS_FreeForAllBot bot : m_Bots)
		{
			if (bot.m_Actor) snapshot.m_aEnemies.Insert(new VDEP_SpawnParticipant(bot.m_Actor, bot.m_Actor.GetOrigin(), 0.5, 0.25, ""));
		}
	}

	override VDEP_ESpawnMaterializeOutcome MaterializeVoroBot(int team, string botKey, int matchSequence,
		bool initialPlacement, bool consumeRefillCredit, VDEP_SpawnResult result, out IEntity committedEntity)
	{
		committedEntity = null;
		MS_FreeForAllBot bot;
		if (!IsActiveForGeneration(matchSequence) || !m_Bots.Find(botKey, bot) || bot.m_Actor)
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		SL_BotSlot slot = m_Teams.GetBotSlot(botKey);
		if (!slot || !slot.desired || !NeedsBotForTeam("FFA", botKey))
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		Resource character = MS_OPZOIdentityAdapterComponent.ResolveBotCharacter(botKey, "FFA", m_CharacterResource);
		if (!bot.Materialize(m_Context.m_Entities, m_GroupResource, m_WaypointResource,
			character, "FFA", result, m_Convene, 10, "ffa"))
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		IEntity actor = bot.m_Actor;
		MS_OPZOIdentityAdapterComponent identity = MS_OPZOIdentityAdapterComponent.Cast(GetOwner().FindComponent(MS_OPZOIdentityAdapterComponent));
		if (identity)
			identity.DressLoadoutBot(botKey, actor);
		bot.m_bSpawned = true;
		if (!IsPlayerStandIn(botKey)) m_Roster.BindBot(botKey, actor);
		m_Teams.SetBotActorPresent(botKey, true);
		GetOnBotActorReady().Invoke(botKey, actor);
		committedEntity = actor;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	override void OnVoroBotRequestTerminal(int team, string botKey, string teamKey, int matchSequence,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		MS_FreeForAllBot bot;
		if (IsActiveForGeneration(matchSequence) && state == VDEP_ESpawnRequestState.FAILED && m_Bots.Find(botKey, bot))
			bot.m_fRespawnAt = MS_DeploymentStateComponent.GetInstance().GetSynchronizedTimeSeconds() + m_iRespawnSeconds;
	}

	override void OnControllableDestroyed(notnull SCR_InstigatorContextData instigatorContextData)
	{
		if (!m_bActive) return;
		if (instigatorContextData.GetVictimPlayerID() > 0 && m_Context.m_Entities.Contains(instigatorContextData.GetVictimEntity()))
			m_Roster.BindPlayer(instigatorContextData.GetVictimPlayerID(), instigatorContextData.GetVictimEntity());
		if (instigatorContextData.GetKillerPlayerID() > 0 && m_Context.m_Entities.Contains(instigatorContextData.GetKillerEntity()))
			m_Roster.BindPlayer(instigatorContextData.GetKillerPlayerID(), instigatorContextData.GetKillerEntity());
		MS_ParticipantLife victim = m_Roster.FindLife(instigatorContextData.GetVictimEntity());
		MS_ParticipantLife killer = m_Roster.FindLife(instigatorContextData.GetKillerEntity());
		if (!victim || victim.m_bDeathRecorded) return;
		victim.m_bDeathRecorded = true;
		float now = MS_DeploymentStateComponent.GetInstance().GetSynchronizedTimeSeconds();
		if (m_bScoring && now < m_fDeadline && killer && killer.m_Participant != victim.m_Participant)
		{
			string id = killer.m_Participant.m_sId;
			int kills = m_Kills.Get(id) + 1;
			m_Kills.Set(id, kills);
			PublishStandings();
		}
		MS_FreeForAllBot bot;
		if (m_Bots.Find(victim.m_Participant.m_sBotKey, bot) && bot.m_Actor == instigatorContextData.GetVictimEntity())
		{
			GetOnBotActorReleased().Invoke(bot.m_sKey, bot.m_Actor);
			bot.m_Group.DeactivateAI();
			bot.m_Group.RemoveAIEntityFromGroup(bot.m_Actor);
			bot.m_Actor = null;
			bot.m_fRespawnAt = now + m_iRespawnSeconds;
			m_Teams.SetBotActorPresent(bot.m_sKey, false);
		}
	}

	MS_MatchResult BuildResult()
	{
		MS_MatchResult result = new MS_MatchResult();
		result.m_iMatchSequence = m_Context.m_iMatchSequence;
		result.m_iGeneration = m_Context.m_iGeneration;
		result.m_sPlaylistEntryId = m_Context.m_sPlaylistEntryId;
		result.m_sWorldId = m_Context.m_sWorldId;
		result.m_sArenaId = m_Context.m_sArenaId;
		result.m_sModeId = m_Context.m_sModeId;
		result.m_sRulesetId = m_Context.m_sRulesetId;
		result.m_eCompletionReason = MS_EMatchCompletionReason.TIME_LIMIT;
		int best;
		foreach (MS_Participant participant : m_Roster.GetParticipants())
		{
			int kills = m_Kills.Get(participant.m_sId);
			result.m_aMetrics.Insert(MS_ResultMetric.Create(participant.m_sId, "kills", kills));
			if (kills > best) { best = kills; result.m_aWinnerIds.Clear(); }
			if (kills > 0 && kills == best) result.m_aWinnerIds.Insert(participant.m_sId);
		}
		PrintFormat("MS_FFA event=result winners=%1 kills=%2 matchSequence=%3", string.Join(",", result.m_aWinnerIds, true), best, m_Context.m_iMatchSequence);
		return result;
	}

	// Results end scoring and new spawns; the bots keep fighting until teardown.
	void StopScoring()
	{
		m_bScoring = false;
		m_Standings.Clear();
		foreach (MS_FreeForAllBot bot : m_Bots) m_Placement.CancelBot(bot.m_sKey);
	}

	void Stop()
	{
		if (!m_bActive) return;
		StopPlayerStandIns();
		m_bActive = false;
		StopScoring();
		foreach (MS_FreeForAllBot bot : m_Bots)
		{
			m_Teams.SetBotActorPresent(bot.m_sKey, false);
			if (bot.m_Group && bot.m_Waypoint) bot.m_Group.RemoveWaypoint(bot.m_Waypoint);
		}
		// Host retirement owns all bodies, groups, waypoints and dropped gear.
	}
}
