// In-memory, server-owned assignment history. This state is scoped to the
// current game-mode component lifetime; it is deliberately not profile or
// disk persistence. SaltLine supplies and owns the playerIdentityId.

class SL_AssignmentHistoryEntry
{
	int matchSequence;
	int playerId;
	string playerName;
	string playerIdentityId;
	string teamKey;
	string teamName;
	float timestampMs;
	string resolutionStep;

	void Set(
		int sequence,
		int resolvedPlayerId,
		string resolvedPlayerName,
		string identityId,
		string resolvedTeamKey,
		string resolvedTeamName,
		float resolvedTimestampMs,
		string step)
	{
		matchSequence = sequence;
		playerId = resolvedPlayerId;
		playerName = resolvedPlayerName;
		playerIdentityId = identityId;
		teamKey = resolvedTeamKey;
		teamName = resolvedTeamName;
		timestampMs = resolvedTimestampMs;
		resolutionStep = step;
	}

	SL_AssignmentHistoryEntry CreateRuntimeCopy()
	{
		SL_AssignmentHistoryEntry copy = new SL_AssignmentHistoryEntry();
		copy.Set(
			matchSequence,
			playerId,
			playerName,
			playerIdentityId,
			teamKey,
			teamName,
			timestampMs,
			resolutionStep
		);
		return copy;
	}
}

class SL_PlayerMatchHistory
{
	string playerIdentityId;
	string latestPlayerName;
	int activeMatchSequence;
	string activeTeamKey;
	bool activeRejoinReserved;
	ref array<ref SL_AssignmentHistoryEntry> assignments = {};

	void SL_PlayerMatchHistory(string identityId)
	{
		playerIdentityId = identityId;
		latestPlayerName = "";
		activeMatchSequence = 0;
		activeTeamKey = SL_TeamKey.UNASSIGNED;
		activeRejoinReserved = false;
	}

	void SetLatestPlayerName(string playerName)
	{
		if (!playerName.IsEmpty())
			latestPlayerName = playerName;
	}

	// Used only by SaltLine's trusted local-session -> backend transition. Every
	// nested entry is rekeyed with the root object so consumers never observe a
	// mixed identity history.
	void RekeyIdentity(string identityId)
	{
		playerIdentityId = identityId;
		foreach (SL_AssignmentHistoryEntry entry : assignments)
		{
			if (entry)
				entry.playerIdentityId = identityId;
		}
	}

	void RecordAssignment(
		int matchSequence,
		int playerId,
		string playerName,
		string teamKey,
		string teamName,
		float timestampMs,
		string resolutionStep,
		int maximumEntries,
		bool isActiveMatchAssignment)
	{
		if (teamKey.IsEmpty())
			return;

		SetLatestPlayerName(playerName);
		if (maximumEntries < 1)
			maximumEntries = 1;

		while (assignments.Count() >= maximumEntries)
			assignments.Remove(0);

		SL_AssignmentHistoryEntry entry = new SL_AssignmentHistoryEntry();
		entry.Set(
			matchSequence,
			playerId,
			playerName,
			playerIdentityId,
			teamKey,
			teamName,
			timestampMs,
			resolutionStep
		);
		assignments.Insert(entry);

		if (!isActiveMatchAssignment)
			return;

		activeMatchSequence = matchSequence;
		activeTeamKey = teamKey;
		activeRejoinReserved = false;
	}

	bool HasActiveTeamForMatch(int matchSequence)
	{
		return activeMatchSequence == matchSequence
			&& !activeTeamKey.IsEmpty();
	}

	void MarkActiveRejoinReserved()
	{
		if (!activeTeamKey.IsEmpty())
			activeRejoinReserved = true;
	}

	void ClaimActiveRejoin()
	{
		activeRejoinReserved = false;
	}

	void ClearActiveMatchState()
	{
		activeMatchSequence = 0;
		activeTeamKey = SL_TeamKey.UNASSIGNED;
		activeRejoinReserved = false;
	}

	bool RollbackLatestAssignment(
		int matchSequence,
		int playerId,
		string teamKey,
		string resolutionStep)
	{
		if (assignments.IsEmpty())
			return false;

		int index = assignments.Count() - 1;
		SL_AssignmentHistoryEntry latest = assignments[index];
		if (!latest
			|| latest.matchSequence != matchSequence
			|| latest.playerId != playerId
			|| latest.teamKey != teamKey
			|| latest.resolutionStep != resolutionStep)
		{
			return false;
		}

		assignments.Remove(index);
		ClearActiveMatchState();
		for (index = assignments.Count() - 1; index >= 0; index--)
		{
			SL_AssignmentHistoryEntry prior = assignments[index];
			if (!prior || prior.matchSequence != matchSequence)
				continue;

			activeMatchSequence = prior.matchSequence;
			activeTeamKey = prior.teamKey;
			break;
		}
		return true;
	}

	string GetLastAssignedTeamKey()
	{
		for (int index = assignments.Count() - 1; index >= 0; index--)
		{
			SL_AssignmentHistoryEntry entry = assignments[index];
			if (entry && !entry.teamKey.IsEmpty())
				return entry.teamKey;
		}

		return SL_TeamKey.UNASSIGNED;
	}

	SL_PlayerMatchHistory CreateRuntimeCopy()
	{
		SL_PlayerMatchHistory copy = new SL_PlayerMatchHistory(playerIdentityId);
		copy.latestPlayerName = latestPlayerName;
		copy.activeMatchSequence = activeMatchSequence;
		copy.activeTeamKey = activeTeamKey;
		copy.activeRejoinReserved = activeRejoinReserved;
		foreach (SL_AssignmentHistoryEntry entry : assignments)
		{
			if (entry)
				copy.assignments.Insert(entry.CreateRuntimeCopy());
		}
		return copy;
	}
}
