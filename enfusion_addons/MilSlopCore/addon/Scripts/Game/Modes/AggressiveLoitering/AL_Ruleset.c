class AL_RuleCompletion
{
	AL_EMatchCompletionReason m_eReason;
	float m_fCompletedAt;
	string m_sWinner;
	string m_sResultDetail;
}

// Match-local decisions; the score component owns subscriptions and replication.
class AL_Ruleset : MS_DeploymentPolicy
{
	int ScoreDamage(float healthBefore, float healthAfter, float maximumBefore, float maximumAfter) { return 0; }
	int ScoreElimination(int configuredBonus) { return 0; }
	bool AllowsBots() { return false; }
	bool CanSpawnBot(string botKey, bool initialPlacement) { return false; }
	// Rules that rank the teams along the standings line show it on the match card in place of the scores.
	bool DrawsStandingsLine() { return false; }
	// A mode that hosts its teams here writes its own match rules over the standard ones.
	void ApplyRules(AL_ServerConfig config) {}
	AL_RuleCompletion EvaluateCompletion(float now, float deadline, array<ref AL_TeamScoreRecord> teams) { return null; }
}

class AL_TimedTeamDeathmatchRules : AL_Ruleset
{
	override int ScoreDamage(float healthBefore, float healthAfter, float maximumBefore, float maximumAfter)
	{
		return AL_TeamScorePolicy.CalculateDamagePoints(healthBefore, healthAfter, maximumBefore, maximumAfter);
	}
	override int ScoreElimination(int configuredBonus) { return Math.Max(configuredBonus, 0); }
	override MS_EPlayerAdmission GetPlayerAdmission(int playerId, MS_EPlayerEntry entry)
	{
		if (entry == MS_EPlayerEntry.RESPAWN) return MS_EPlayerAdmission.RESPAWN;
		return MS_EPlayerAdmission.ENTER;
	}
	override bool AllowsBots() { return true; }
	override bool CanSpawnBot(string botKey, bool initialPlacement) { return true; }
	override AL_RuleCompletion EvaluateCompletion(float now, float deadline, array<ref AL_TeamScoreRecord> teams)
	{
		if (now < deadline) return null;
		AL_RuleCompletion result = new AL_RuleCompletion();
		result.m_eReason = AL_EMatchCompletionReason.AL_MATCH_COMPLETION_TIMEOUT;
		result.m_fCompletedAt = deadline;
		result.m_sWinner = AL_TeamScorePolicy.ResolveTimeoutResult(teams);
		return result;
	}
}
