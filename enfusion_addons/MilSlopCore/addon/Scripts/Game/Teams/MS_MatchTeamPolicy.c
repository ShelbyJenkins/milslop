class MS_MatchTeamPolicy
{
	static bool Apply(MS_CompiledMatchupAuthoring entry, int maximumPlayers, out string rejectionReason)
	{
		rejectionReason = "";
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!entry || !saltLine || !saltLine.IsServerAuthoritative())
		{
			rejectionReason = "match team services unavailable";
			return false;
		}
		array<ref SL_TeamDefinition> activeTeams =
			saltLine.GetActiveTeamConfig();
		if (!activeTeams || activeTeams.IsEmpty())
		{
			rejectionReason = "SaltLine authored teams are not ready";
			return false;
		}

		array<ref SL_TeamDefinition> configuredTeams = {};
		if (!BuildEntryTeams(entry, maximumPlayers, activeTeams, configuredTeams, rejectionReason))
			return false;

		string arenaId = entry.m_Matchup.ResolveEffectiveMatchupId();
		string rulesetId = entry.m_Matchup.GetRulesetId();
		for (int index = 0; index < entry.m_aTeams.Count(); index++)
		{
			SL_TeamDefinition seated = configuredTeams[index];
			PrintFormat(
				"MS_TEAMS event=entry_team_selected arenaId=%1 rulesetId=%2 teamKey=%3 ratio=%4 hardLimit=%5 softLimit=%6 replacementBotCount=%7",
				arenaId,
				rulesetId,
				seated.teamKey,
				seated.ratio,
				seated.hardLimit,
				seated.softLimit,
				seated.replacementBotCount,
				level: LogLevel.DEBUG
			);
		}

		if (!saltLine.ConfigureTeams(configuredTeams))
		{
			rejectionReason = "SaltLine rejected teams: "
				+ saltLine.GetLastConfigurationRejectionReason();
			return false;
		}
		return true;
	}

	// The entry's seated teams first, in authored team order, then every other
	// definition disabled. Startup validation checks the same list that SaltLine
	// is later asked to configure.
	static bool BuildEntryTeams(MS_CompiledMatchupAuthoring entry, int maximumPlayers,
		notnull array<ref SL_TeamDefinition> activeTeams,
		notnull array<ref SL_TeamDefinition> configuredTeams, out string rejectionReason)
	{
		rejectionReason = "";
		array<int> hardLimits = {};
		if (!entry.DeriveTeamHardLimits(
			maximumPlayers,
			hardLimits,
			rejectionReason
		))
		{
			return false;
		}

		array<string> seatedTeamKeys = {};
		foreach (int participantIndex, MS_CompiledMatchupTeamAuthoring participant : entry.m_aTeams)
		{
			SL_TeamDefinition activeTeam = null;
			foreach (SL_TeamDefinition available : activeTeams)
			{
				if (available.teamKey == participant.m_sTeamKey)
				{
					activeTeam = available;
					break;
				}
			}
			if (!activeTeam || seatedTeamKeys.Contains(participant.m_sTeamKey))
			{
				rejectionReason = "playlist_team_missing_or_duplicate:" + participant.m_sTeamKey;
				return false;
			}

			int hardLimit = hardLimits[participantIndex];
			int botSeats;
			if (!entry.ResolveBotSeats(hardLimit, botSeats, rejectionReason))
				return false;
			if (botSeats > 0 && !participant.m_bRandomSpawnInArena && !participant.m_bHasBotRespawnZone)
			{
				rejectionReason = "authored_zones_team_has_no_bot_zone:" + participant.m_sTeamKey;
				return false;
			}
			activeTeam.ratio = participant.m_fPlayerRatio;
			activeTeam.hardLimit = hardLimit;
			activeTeam.softLimit = botSeats;
			activeTeam.replacementBotCount = botSeats;
			activeTeam.enabled = true;
			seatedTeamKeys.Insert(activeTeam.teamKey);
			configuredTeams.Insert(activeTeam);
		}

		foreach (SL_TeamDefinition unused : activeTeams)
		{
			if (seatedTeamKeys.Contains(unused.teamKey))
				continue;
			unused.enabled = false;
			configuredTeams.Insert(unused);
		}
		return true;
	}
}
