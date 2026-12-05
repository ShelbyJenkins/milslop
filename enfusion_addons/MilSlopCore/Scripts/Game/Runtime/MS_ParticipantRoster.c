// Match-scoped competitor identity, independent of faction and current body.
class MS_Participant
{
	string m_sId;
	int m_iPlayerId;
	string m_sBotKey;
	IEntity m_Actor;
}

class MS_ParticipantLife
{
	MS_Participant m_Participant;
	IEntity m_Actor;
	bool m_bDeathRecorded;
}

class MS_ParticipantRoster
{
	protected ref map<string, ref MS_Participant> m_Participants = new map<string, ref MS_Participant>();
	protected ref map<EntityID, ref MS_ParticipantLife> m_Lives = new map<EntityID, ref MS_ParticipantLife>();

	MS_Participant BindPlayer(int playerId, IEntity actor)
	{
		string id = GetPlayerParticipantId(playerId);
		if (id.IsEmpty()) return null;
		MS_Participant participant = Bind(id, actor);
		if (participant)
		{
			participant.m_iPlayerId = playerId;
			participant.m_sBotKey = "";
		}
		return participant;
	}

	// A player's participant before any body is bound, created on first use.
	MS_Participant AddPlayer(int playerId)
	{
		string id = GetPlayerParticipantId(playerId);
		if (id.IsEmpty()) return null;
		MS_Participant participant = Add(id);
		participant.m_iPlayerId = playerId;
		return participant;
	}

	MS_Participant BindBot(string botKey, IEntity actor)
	{
		if (botKey.IsEmpty()) return null;
		MS_Participant participant = Bind("bot:" + botKey, actor);
		if (participant) participant.m_sBotKey = botKey;
		return participant;
	}

	MS_Participant BindDisconnectedPlayer(string identity, string botKey, IEntity actor)
	{
		MS_Participant participant = Bind("player:" + identity, actor);
		if (!participant) return null;
		participant.m_iPlayerId = 0;
		participant.m_sBotKey = botKey;
		FindLife(actor).m_Participant = participant;
		m_Participants.Remove("bot:" + botKey);
		return participant;
	}

	// A completed result can retain the bot identity after its body changes hands.
	MS_Participant TransferBotToPlayer(string botKey, int playerId, IEntity actor, bool retainBot = false)
	{
		MS_Participant bot;
		if (!m_Participants.Find("bot:" + botKey, bot) || bot.m_Actor != actor) return null;
		MS_Participant player = BindPlayer(playerId, actor);
		if (!player) return null;
		MS_DeploymentStateComponent.GetInstance().m_RiflemanKits.CopyAssignment(bot.m_sId, player.m_sId);
		MS_ParticipantLife life = FindLife(actor);
		life.m_Participant = player;
		bot.m_Actor = null;
		if (!retainBot)
			m_Participants.Remove(bot.m_sId);
		return player;
	}

	protected string GetPlayerParticipantId(int playerId)
	{
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		int generation, revision;
		string identity;
		SL_ConnectorIdentityScope scope;
		if (!teams || !teams.TryGetConnectorIdentity(playerId, generation, revision, identity, scope))
			return "";
		return "player:" + identity;
	}

	protected MS_Participant Add(string id)
	{
		MS_Participant participant;
		if (!m_Participants.Find(id, participant))
		{
			participant = new MS_Participant();
			participant.m_sId = id;
			m_Participants.Set(id, participant);
		}
		return participant;
	}

	protected MS_Participant Bind(string id, IEntity actor)
	{
		if (!actor) return null;
		MS_Participant participant = Add(id);
		participant.m_Actor = actor;
		MS_ParticipantLife life = FindLife(actor);
		if (!life)
		{
			life = new MS_ParticipantLife();
			life.m_Participant = participant;
			life.m_Actor = actor;
			m_Lives.Set(actor.GetID(), life);
		}
		return participant;
	}

	MS_ParticipantLife FindLife(IEntity actor)
	{
		if (!actor) return null;
		MS_ParticipantLife life;
		if (m_Lives.Find(actor.GetID(), life) && life.m_Actor == actor) return life;
		return null;
	}

	array<MS_Participant> GetParticipants()
	{
		array<MS_Participant> participants = {};
		foreach (MS_Participant participant : m_Participants) participants.Insert(participant);
		return participants;
	}
}
