class MS_DisconnectedPlayer : MS_BotActor
{
	string m_sIdentity;
	string m_sBotKey;
	string m_sTeamKey;
	int m_iTeam;
	bool m_bRetired;
	ref MS_StandInTakeover m_Takeover;
}

class MS_StandInTakeover : MS_BotTakeover
{
	MS_DisconnectStandIns m_Owner;
	ref MS_DisconnectedPlayer m_StandIn;
	override bool IsValid() { return m_Owner && m_Owner.CanComplete(this); }
	override void Finish(bool succeeded) { m_Owner.OnFinished(this, succeeded); }
}

// Identity reservations live for one match; the mode owns each bot's population,
// equipment, death and respawn rules just as it does for its other bots.
class MS_DisconnectStandIns
{
	protected ref MS_MatchContext m_Context;
	protected MS_BotSpawnProviderComponent m_Provider;
	protected ref map<string, ref MS_DisconnectedPlayer> m_Players = new map<string, ref MS_DisconnectedPlayer>();

	void MS_DisconnectStandIns(MS_MatchContext context, MS_BotSpawnProviderComponent provider)
	{
		m_Context = context;
		m_Provider = provider;
		provider.GetOnBotActorReady().Insert(OnActorReady);
		provider.GetOnBotActorReleased().Insert(OnActorReleased);
	}

	static bool IsAlive(IEntity actor)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(actor);
		return character && !character.IsDeleted() && character.GetCharacterController()
			&& character.GetCharacterController().GetLifeState() != ECharacterLifeState.DEAD;
	}

	static string GetIdentity(int playerId)
	{
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		int generation, revision;
		string identity;
		SL_ConnectorIdentityScope scope;
		if (!teams || !teams.TryGetConnectorIdentity(playerId, generation, revision, identity, scope)) return "";
		return identity;
	}

	protected bool IsLive()
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		return m_Context && m_Context.m_Entities.IsOpen() && state && !state.HasHostFailed()
			&& !state.IsWarmupRetiring() && state.GetMatchSequence() == m_Context.m_iMatchSequence
			&& state.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_LIVE;
	}

	bool Capture(int playerId)
	{
		foreach (MS_DisconnectedPlayer pending : m_Players)
		{
			if (pending.m_Takeover && pending.m_Takeover.m_iPlayerId == playerId)
			{
				if (pending.m_Takeover.m_Request) pending.m_Takeover.m_Request.MS_CancelTakeover();
				pending.m_Takeover = null;
			}
		}
		if (!IsLive()) return false;
		IEntity body = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		string identity = GetIdentity(playerId);
		if (!IsAlive(body) || identity.IsEmpty() || !m_Context.m_Entities.Contains(body)) return false;
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		MS_DisconnectedPlayer standIn = new MS_DisconnectedPlayer();
		standIn.m_sIdentity = identity;
		standIn.m_sTeamKey = teams.GetAssignedTeam(playerId);
		// Prefer a vacant desired slot; otherwise the next replacement slot can
		// become desired when Salt Line unregisters the departing human.
		foreach (SL_BotSlot slot : teams.GetBotSlots(standIn.m_sTeamKey))
		{
			if (slot.actorPresent || IsReserved(slot.botKey)) continue;
			if (standIn.m_sBotKey.IsEmpty() || slot.desired) standIn.m_sBotKey = slot.botKey;
			if (slot.desired) break;
		}
		if (standIn.m_sBotKey.IsEmpty()) standIn.m_sBotKey = "stand-in:" + identity;
		MS_VoroSpawnAdapterComponent placement = MS_VoroSpawnAdapterComponent.Cast(GetGame().GetGameMode().FindComponent(MS_VoroSpawnAdapterComponent));
		placement.CancelBot(standIn.m_sBotKey);
		m_Players.Set(standIn.m_sBotKey, standIn);
		// The departed player leaves through the ordinary disconnect; the match
		// and every other player continue.
		if (!m_Provider.CreatePlayerStandIn(standIn, body))
		{
			m_Players.Remove(standIn.m_sBotKey);
			PrintFormat("MS_STAND_IN event=create_failed playerId=%1 bot=%2 team=%3", playerId, standIn.m_sBotKey, standIn.m_sTeamKey, level: LogLevel.ERROR);
			return false;
		}
		m_Provider.OnPlayerStandInReady(standIn);
		MS_DeploymentStateComponent.GetInstance().m_RiflemanKits.CopyAssignment("player:" + identity, "bot:" + standIn.m_sBotKey);
		GetGame().GetCallqueue().CallLater(Activate, 0, false, standIn, body);
		return true;
	}

	protected void Activate(MS_DisconnectedPlayer standIn, IEntity body)
	{
		if (!IsLive() || m_Players.Get(standIn.m_sBotKey) != standIn || standIn.m_bRetired
			|| standIn.m_Actor != body || !IsAlive(body)) return;
		// Disconnect notification precedes the controller releasing its entity.
		if (GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(standIn.m_Actor) > 0)
		{
			GetGame().GetCallqueue().CallLater(Activate, 50, false, standIn, body);
			return;
		}
		// Salt Line unregisters the human after Capture returns, making its
		// replacement slot desired. Extra stand-ins may have no desired slot.
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		SL_BotSlot slot = teams.GetBotSlot(standIn.m_sBotKey);
		if (slot && slot.desired)
			teams.SetBotActorPresent(standIn.m_sBotKey, true);
		AIControlComponent control = AIControlComponent.Cast(standIn.m_Actor.FindComponent(AIControlComponent));
		control.ActivateAI();
		standIn.m_Group.ActivateAI();
	}

	bool IsReserved(string botKey)
	{
		MS_DisconnectedPlayer standIn = m_Players.Get(botKey);
		return standIn && !standIn.m_bRetired;
	}

	MS_DisconnectedPlayer FindPlayer(int playerId)
	{
		string identity = GetIdentity(playerId);
		if (identity.IsEmpty()) return null;
		foreach (MS_DisconnectedPlayer standIn : m_Players)
		{
			if (standIn.m_bRetired || standIn.m_sIdentity != identity) continue;
			if (!IsAlive(standIn.m_Actor) && !standIn.m_Takeover)
			{
				SL_BotSlot slot = SL_TeamSelectionComponent.GetInstance().GetBotSlot(standIn.m_sBotKey);
				if (!slot || !slot.desired || !m_Provider.NeedsBotForTeam(standIn.m_sTeamKey, standIn.m_sBotKey)
					|| !m_Provider.CanRespawnPlayerStandIn(standIn))
				{
					standIn.m_bRetired = true;
					continue;
				}
			}
			return standIn;
		}
		return null;
	}

	void OnActorReady(string botKey, IEntity actor)
	{
		MS_DisconnectedPlayer standIn = m_Players.Get(botKey);
		if (!standIn || standIn.m_bRetired) return;
		standIn.m_Actor = actor;
		OPZO_BodyIdentityComponent identity = OPZO_BodyIdentityComponent.Cast(GetGame().GetGameMode().FindComponent(OPZO_BodyIdentityComponent));
		if (identity) identity.ApplyIdentity(standIn.m_sIdentity, actor);
		m_Provider.OnPlayerStandInReady(standIn);
	}

	void OnActorReleased(string botKey, IEntity actor)
	{
		MS_DisconnectedPlayer standIn = m_Players.Get(botKey);
		if (!standIn || standIn.m_Actor != actor) return;
		standIn.m_Actor = null;
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		SL_BotSlot slot = teams.GetBotSlot(botKey);
		if (!slot || !slot.desired)
		{
			foreach (SL_BotSlot vacancy : teams.GetBotSlots(standIn.m_sTeamKey))
			{
				if (!vacancy.desired || vacancy.actorPresent || IsReserved(vacancy.botKey)) continue;
				m_Players.Remove(botKey);
				standIn.m_sBotKey = vacancy.botKey;
				m_Players.Set(vacancy.botKey, standIn);
				MS_DeploymentStateComponent.GetInstance().m_RiflemanKits.CopyAssignment("player:" + standIn.m_sIdentity, "bot:" + vacancy.botKey);
				slot = vacancy;
				break;
			}
		}
		standIn.m_bRetired = !slot || !slot.desired || !m_Provider.NeedsBotForTeam(standIn.m_sTeamKey, standIn.m_sBotKey)
			|| !m_Provider.CanRespawnPlayerStandIn(standIn);
	}

	bool TryReclaim(int playerId)
	{
		if (!IsLive()) return false;
		MS_DisconnectedPlayer standIn = FindPlayer(playerId);
		if (!standIn) return false;
		if (standIn.m_Takeover) return true;
		PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(playerId);
		if (!controller || IsAlive(controller.GetControlledEntity())) return false;
		if (!IsAlive(standIn.m_Actor))
		{
			GetGame().GetCallqueue().CallLater(Retry, 250, false, playerId, controller);
			return true;
		}
		SCR_PossessSpawnRequestComponent request = SCR_PossessSpawnRequestComponent.Cast(controller.FindComponent(SCR_PossessSpawnRequestComponent));
		if (!request) return false;
		MS_StandInTakeover takeover = new MS_StandInTakeover();
		takeover.m_Owner = this;
		takeover.m_StandIn = standIn;
		takeover.m_Actor = standIn.m_Actor;
		takeover.m_Request = request;
		takeover.m_Controller = controller;
		takeover.m_Data = SCR_PossessSpawnData.FromEntity(standIn.m_Actor);
		takeover.m_iPlayerId = playerId;
		takeover.m_iSequence = m_Context.m_iMatchSequence;
		takeover.m_sIdentity = standIn.m_sIdentity;
		takeover.m_fStartedAt = MS_DeploymentStateComponent.GetInstance().GetSynchronizedTimeSeconds();
		standIn.m_Takeover = takeover;
		MS_DeploymentStateComponent.GetInstance().SetWaitingForNextMatch(playerId, false);
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		if (spectator) spectator.EndSpectating(playerId);
		request.MS_RequestTakeover(takeover);
		return true;
	}

	bool CanComplete(MS_StandInTakeover takeover)
	{
		MS_DisconnectedPlayer standIn = takeover.m_StandIn;
		PlayerManager players = GetGame().GetPlayerManager();
		return IsLive() && standIn.m_Takeover == takeover && !standIn.m_bRetired
			&& players.GetPlayerController(takeover.m_iPlayerId) == takeover.m_Controller
			&& GetIdentity(takeover.m_iPlayerId) == takeover.m_sIdentity
			&& SL_TeamSelectionComponent.GetInstance().GetAssignedTeam(takeover.m_iPlayerId) == standIn.m_sTeamKey
			&& IsAlive(takeover.m_Actor) && standIn.m_Actor == takeover.m_Actor
			&& players.GetPlayerIdFromControlledEntity(takeover.m_Actor) == 0
			&& !IsAlive(players.GetPlayerControlledEntity(takeover.m_iPlayerId))
			&& MS_DeploymentStateComponent.GetInstance().GetSynchronizedTimeSeconds() - takeover.m_fStartedAt < 60;
	}

	void OnFinished(MS_StandInTakeover takeover, bool succeeded)
	{
		MS_DisconnectedPlayer standIn = takeover.m_StandIn;
		if (standIn.m_Takeover != takeover) return;
		standIn.m_Takeover = null;
		if (succeeded && GetGame().GetPlayerManager().GetPlayerControlledEntity(takeover.m_iPlayerId) == takeover.m_Actor)
		{
			m_Players.Remove(standIn.m_sBotKey);
			m_Provider.ReleasePlayerStandIn(standIn, takeover.m_iPlayerId);
			MS_SpawnLogic spawn = MS_SpawnLogic.Cast(SCR_RespawnSystemComponent.GetInstance().GetSpawnLogic());
			spawn.OnVoroPlayerPossessed(takeover.m_iPlayerId, takeover.m_Actor, takeover.m_iSequence, false);
			return;
		}
		GetGame().GetCallqueue().CallLater(Retry, 250, false, takeover.m_iPlayerId, takeover.m_Controller);
	}

	protected void Retry(int playerId, PlayerController controller)
	{
		if (!IsLive() || !controller || GetGame().GetPlayerManager().GetPlayerController(playerId) != controller) return;
		MS_SpawnLogic spawn = MS_SpawnLogic.Cast(SCR_RespawnSystemComponent.GetInstance().GetSpawnLogic());
		spawn.RetryFailedVoroSpawn(playerId, m_Context.m_iMatchSequence);
	}

	void Stop()
	{
		m_Context = null;
		GetGame().GetCallqueue().Remove(Activate);
		foreach (MS_DisconnectedPlayer standIn : m_Players)
		{
			if (standIn.m_Takeover && standIn.m_Takeover.m_Request) standIn.m_Takeover.m_Request.MS_CancelTakeover();
			standIn.m_Takeover = null;
		}
		GetGame().GetCallqueue().Remove(Retry);
		m_Provider.GetOnBotActorReady().Remove(OnActorReady);
		m_Provider.GetOnBotActorReleased().Remove(OnActorReleased);
		m_Players.Clear();
	}
}

// The native disconnect path skips character deletion when this returns true.
// Mil Slop owns the reservation lifetime, so retained bodies must not enter the
// vanilla reconnect timeout's deletion queue.
modded class SCR_ReconnectComponent
{
	override bool HandlePlayerDisconnect(int playerId, KickCauseCode cause)
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (state && state.HandlePlayerDisconnect(playerId)) return true;
		return super.HandlePlayerDisconnect(playerId, cause);
	}
}
