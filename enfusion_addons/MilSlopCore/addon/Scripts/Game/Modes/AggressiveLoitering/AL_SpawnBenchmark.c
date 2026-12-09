// Snapshot actual living actors together. Configured capacity, desired slots,
// connected controllers and corpses do not establish a full combat population.
modded class AL_BotPopulationComponent
{
	protected int m_iALBenchmarkPopulationTick;

	override void BeginLivePopulation(int matchSequence)
	{
		super.BeginLivePopulation(matchSequence);
		ALBenchmarkLogPopulation(true);
	}

	override protected void PollPopulation()
	{
		super.PollPopulation();
		ALBenchmarkLogPopulation(false);
	}

	protected void ALBenchmarkLogPopulation(bool force)
	{
		if (!MS_SpawnBenchmark.IsEnabled() || !Replication.IsServer()
			|| !m_TeamScore || !m_SaltLine || !GetGame()
			|| !m_bLivePopulationEnabled
			|| m_TeamScore.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
			return;
		int tick = System.GetTickCount();
		if (!force && tick - m_iALBenchmarkPopulationTick < 1000)
			return;
		m_iALBenchmarkPopulationTick = tick;
		int sequence = m_TeamScore.GetMatchSequence();
		int livingBots;
		foreach (AL_BotRecord record : m_aBots)
		{
			if (record && record.m_iMatchSequence == sequence && IsRecordAlive(record))
				livingBots++;
		}
		int desiredBots;
		int assignedHumans;
		foreach (int team, AL_BotTeamState state : m_aTeams)
		{
			desiredBots += GetDesiredBotCount(team);
			assignedHumans += m_SaltLine.GetAssignedHumanCount(GetSaltLineTeamKey(team));
		}
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;
		array<int> players = {};
		playerManager.GetPlayers(players);
		int livingHumans;
		foreach (int playerId : players)
		{
			if (FindTeamIndex(m_SaltLine.GetAssignedTeam(playerId)) < 0)
				continue;
			IEntity body = playerManager.GetPlayerControlledEntity(playerId);
			if (ChimeraCharacter.Cast(body) && !body.IsDeleted() && !IsEntityDead(body))
				livingHumans++;
		}
		string line = string.Format("AL_SPAWN_BENCH event=population schema=1 side=server playerId=0 body=none tick=%1 logTick=%1 sequence=%2 phase=LIVE livingBots=%3 livingHumans=%4 connectedHumans=%5 assignedHumans=%6 desiredBots=%7 totalLiving=%8",
			tick, sequence, livingBots, livingHumans, players.Count(), assignedHumans,
			desiredBots, livingBots + livingHumans);
		PrintFormat("%1", line, level: LogLevel.DEBUG);
	}
}
