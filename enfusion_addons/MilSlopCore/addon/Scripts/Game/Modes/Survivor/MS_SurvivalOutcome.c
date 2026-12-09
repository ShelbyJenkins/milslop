// A snapshot of eligible contenders and safe survivors. Population owners supply
// their own admission and boundary checks; both vehicle and on-foot rounds use it.
class MS_SurvivalOutcome
{
	protected bool m_bIndividuals;
	protected ref array<string> m_aContenders = {};
	protected ref array<string> m_aWinners = {};
	protected ref array<int> m_aSurvivingPlayers = {};
	protected int m_iLiving;
	protected int m_iSafe;

	void MS_SurvivalOutcome(bool individuals) { m_bIndividuals = individuals; }

	void AddPending(string participantId, string teamKey)
	{
		string contender = teamKey;
		if (m_bIndividuals) contender = participantId;
		if (!m_aContenders.Contains(contender)) m_aContenders.Insert(contender);
	}

	void AddLiving(MS_Participant participant, string teamKey, bool safe = true)
	{
		AddPending(participant.m_sId, teamKey);
		m_iLiving++;
		if (!safe) return;
		m_iSafe++;
		string winner = teamKey;
		if (m_bIndividuals) winner = participant.m_sId;
		if (!m_aWinners.Contains(winner)) m_aWinners.Insert(winner);
		if (m_bIndividuals && participant.m_iPlayerId > 0) m_aSurvivingPlayers.Insert(participant.m_iPlayerId);
	}

	bool ShouldFinish(bool expired, int lastContenders = 0)
	{
		return expired || m_aContenders.IsEmpty()
			|| (m_iSafe > 0 && lastContenders > 0 && m_aContenders.Count() <= lastContenders);
	}

	int GetLivingCount() { return m_iLiving; }
	array<int> GetSurvivingPlayers() { return m_aSurvivingPlayers; }

	MS_MatchResult CreateResult(MS_MatchContext context, bool expired)
	{
		MS_MatchResult result = new MS_MatchResult();
		result.m_iMatchSequence = context.m_iMatchSequence;
		result.m_iGeneration = context.m_iGeneration;
		result.m_sPlaylistEntryId = context.m_sPlaylistEntryId;
		result.m_sWorldId = context.m_sWorldId;
		result.m_sArenaId = context.m_sArenaId;
		result.m_sModeId = context.m_sModeId;
		result.m_sRulesetId = context.m_sRulesetId;
		result.m_eCompletionReason = MS_EMatchCompletionReason.MODE_COMPLETED;
		if (expired) result.m_eCompletionReason = MS_EMatchCompletionReason.TIME_LIMIT;
		result.m_aWinnerIds.Copy(m_aWinners);
		return result;
	}
}
