// Dense, match-local records. Team identity is the configured native key,
// never the record's position or a stock faction name.
class AL_TeamScoreRecord
{
	string m_sTeamKey;
	int m_iScore;
	int m_iAttainmentOrder;

	void AL_TeamScoreRecord(string teamKey, int score = 0, int attainmentOrder = 0)
	{
		m_sTeamKey = teamKey;
		m_iScore = score;
		m_iAttainmentOrder = attainmentOrder;
	}
}

class AL_TeamScorePolicy
{
	static const int MIN_TEAMS = 2;
	static const int MAX_TEAMS = 6;
	static const float HEALTH_EPSILON = 0.0001;

	// Includes disabled definitions when validating the world's available set.
	// Callers validating participation pass enabled definitions only.
	static bool ValidateSupportedRoster(
		notnull array<ref SL_TeamDefinition> teams,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (teams.Count() < MIN_TEAMS || teams.Count() > MAX_TEAMS)
		{
			rejectionReason = "AL requires two through six distinct roster teams";
			return false;
		}
		array<string> keys = {};
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || team.teamKey.IsEmpty())
			{
				rejectionReason = "AL roster contains an invalid team definition";
				return false;
			}
			if (keys.Contains(team.teamKey))
			{
				rejectionReason = "AL roster contains duplicate team: " + team.teamKey;
				return false;
			}
			keys.Insert(team.teamKey);
		}
		return true;
	}

	// Actual health loss, capped at the pre-hit health, is worth 100 points
	// per full health pool. Round each accepted hit up exactly once.
	static int CalculateDamagePoints(
		float healthBefore,
		float healthAfter,
		float maximumHealthBefore,
		float maximumHealthAfter)
	{
		float effectiveHealthRemoved = Math.Clamp(
			healthBefore - healthAfter,
			0,
			Math.Max(healthBefore, 0)
		);
		if (effectiveHealthRemoved <= HEALTH_EPSILON)
			return 0;

		float normalizationHealth = maximumHealthBefore;
		if (normalizationHealth <= HEALTH_EPSILON)
			normalizationHealth = maximumHealthAfter;
		if (normalizationHealth <= HEALTH_EPSILON)
			return 0;

		return Math.Ceil(effectiveHealthRemoved / normalizationHealth * 100.0);
	}

	static string ResolveTimeoutResult(notnull array<ref AL_TeamScoreRecord> teams)
	{
		int highest;
		foreach (AL_TeamScoreRecord team : teams)
			highest = Math.Max(highest, team.m_iScore);
		if (highest <= 0)
			return "";

		int tiedCount;
		string winner;
		string soleLeader;
		int earliestOrder = int.MAX;
		int earliestCount;
		foreach (AL_TeamScoreRecord candidate : teams)
		{
			if (candidate.m_iScore != highest)
				continue;
			tiedCount++;
			soleLeader = candidate.m_sTeamKey;
			if (candidate.m_iAttainmentOrder > 0
				&& candidate.m_iAttainmentOrder < earliestOrder)
			{
				winner = candidate.m_sTeamKey;
				earliestOrder = candidate.m_iAttainmentOrder;
				earliestCount = 1;
			}
			else if (candidate.m_iAttainmentOrder == earliestOrder)
			{
				earliestCount++;
			}
		}
		if (tiedCount == 1)
			return soleLeader;
		if (!winner.IsEmpty())
		{
			if (earliestCount > 1) return "";
			return winner;
		}

		Print("AL_MATCH event=timeout_tiebreak_failed reason=missing_attainment_order", LogLevel.ERROR);
		return "";
	}
}
