void MS_BotActorReadyInvokerMethod(string botKey, IEntity actor);
typedef func MS_BotActorReadyInvokerMethod;
typedef ScriptInvokerBase<MS_BotActorReadyInvokerMethod> MS_BotActorReadyInvoker;

void MS_BotActorReleasedInvokerMethod(string botKey, IEntity actor);
typedef func MS_BotActorReleasedInvokerMethod;
typedef ScriptInvokerBase<MS_BotActorReleasedInvokerMethod> MS_BotActorReleasedInvoker;

void MS_BotSlotRetiredInvokerMethod(string botKey);
typedef func MS_BotSlotRetiredInvokerMethod;
typedef ScriptInvokerBase<MS_BotSlotRetiredInvokerMethod> MS_BotSlotRetiredInvoker;

class MS_BotActorBinding
{
	string m_sBotKey;
	string m_sTeamKey;
	IEntity m_Actor;

	void MS_BotActorBinding(string botKey, IEntity actor, string teamKey)
	{
		m_sBotKey = botKey;
		m_sTeamKey = teamKey;
		m_Actor = actor;
	}
}

// Optional provider installed by a gameplay module. Shared placement never
// discovers a concrete mode or invokes an inactive population component.
class MS_BotSpawnProviderComponentClass : SCR_BaseGameModeComponentClass {}
class MS_BotSpawnProviderComponent : SCR_BaseGameModeComponent
{
	protected ref MS_DisconnectStandIns m_StandIns;

	void BeginPlayerStandIns(MS_MatchContext context)
	{
		StopPlayerStandIns();
		m_StandIns = new MS_DisconnectStandIns(context, this);
	}
	void StopPlayerStandIns()
	{
		if (m_StandIns) m_StandIns.Stop();
		m_StandIns = null;
	}
	bool ReplaceDisconnectedPlayer(int playerId) { return m_StandIns && m_StandIns.Capture(playerId); }
	bool TryReclaimPlayerStandIn(int playerId) { return m_StandIns && m_StandIns.TryReclaim(playerId); }
	bool HasPlayerStandIn(int playerId) { return m_StandIns && m_StandIns.FindPlayer(playerId); }
	bool IsPlayerStandIn(string botKey, out string identity = "") { return m_StandIns && m_StandIns.IsReserved(botKey, identity); }
	bool CreatePlayerStandIn(MS_DisconnectedPlayer standIn, IEntity body) { return false; }
	bool CanRespawnPlayerStandIn(MS_DisconnectedPlayer standIn) { return true; }
	void OnPlayerStandInReady(MS_DisconnectedPlayer standIn) {}
	void ReleasePlayerStandIn(MS_DisconnectedPlayer standIn, int playerId) {}

	bool NeedsBotForTeam(string teamKey, string excludedBotKey)
	{
		array<string> living = {};
		foreach (MS_BotActorBinding binding : GetManagedBotActorBindings())
		{
			if (binding.m_sBotKey == excludedBotKey || !MS_DisconnectStandIns.IsAlive(binding.m_Actor)) continue;
			if (binding.m_sTeamKey == teamKey) living.Insert(binding.m_sBotKey);
		}
		int present = living.Count();
		int desired;
		MS_VoroSpawnAdapterComponent placement = MS_VoroSpawnAdapterComponent.Cast(GetOwner().FindComponent(MS_VoroSpawnAdapterComponent));
		foreach (SL_BotSlot slot : SL_TeamSelectionComponent.GetInstance().GetBotSlots(teamKey))
		{
			if (!slot.desired) continue;
			desired++;
			if (slot.botKey != excludedBotKey && !living.Contains(slot.botKey) && placement.HasPendingBot(slot.botKey)) present++;
		}
		return present < desired;
	}

	protected ref MS_BotActorReadyInvoker m_OnBotActorReady;
	protected ref MS_BotActorReleasedInvoker m_OnBotActorReleased;
	protected ref MS_BotSlotRetiredInvoker m_OnBotSlotRetired;

	MS_BotActorReadyInvoker GetOnBotActorReady()
	{
		if (!m_OnBotActorReady)
			m_OnBotActorReady = new MS_BotActorReadyInvoker();

		return m_OnBotActorReady;
	}

	MS_BotActorReleasedInvoker GetOnBotActorReleased()
	{
		if (!m_OnBotActorReleased)
			m_OnBotActorReleased = new MS_BotActorReleasedInvoker();

		return m_OnBotActorReleased;
	}

	MS_BotSlotRetiredInvoker GetOnBotSlotRetired()
	{
		if (!m_OnBotSlotRetired)
			m_OnBotSlotRetired = new MS_BotSlotRetiredInvoker();

		return m_OnBotSlotRetired;
	}

	array<ref MS_BotActorBinding> GetManagedBotActorBindings()
	{
		array<ref MS_BotActorBinding> bindings = {};
		return bindings;
	}
	bool IsManagedBotActor(string botKey, IEntity actor) { return false; }

	bool IsActiveForGeneration(int matchSequence) { return false; }
	void OnSaltLineRosterChanged() {}
	string GetSaltLineTeamKeyForVoro(int team) { return ""; }
	FactionKey GetFactionKeyForVoro(int team) { return ""; }
	void AppendVoroParticipants(VDEP_SpawnRequest request, VDEP_SpawnParticipantSnapshot snapshot) {}
	VDEP_ESpawnMaterializeOutcome MaterializeVoroBot(int team, string botKey, int matchSequence, bool initialPlacement,
		bool consumeRefillCredit, VDEP_SpawnResult result, out IEntity committedEntity)
	{
		committedEntity = null;
		return VDEP_ESpawnMaterializeOutcome.CANCELLED;
	}
	void OnVoroBotRequestTerminal(int team, string botKey, string teamKey, int matchSequence,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result) {}
}
