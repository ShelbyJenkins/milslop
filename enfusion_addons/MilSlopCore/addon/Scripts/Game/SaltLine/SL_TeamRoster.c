// Data-only authoritative roster output. Consumers map team keys to their own
// faction, loadout, spawning, and game-rule systems outside Salt Line.

class SL_RosterEntry
{
	int playerId;
	string playerName;
	string playerIdentityId;
	string teamKey;
	string teamName;
	string resolutionStep;
	float score;
	vector lockPosition;
	bool hasGeographicPosition;
	int geographicChoiceRank;

	void SL_RosterEntry()
	{
		playerName = "";
		playerIdentityId = "";
		teamKey = SL_TeamKey.UNASSIGNED;
		teamName = "";
		resolutionStep = "unresolved";
		lockPosition = vector.Zero;
		geographicChoiceRank = -1;
	}

	void Set(int id, string resolvedTeamKey, string step, float resolvedScore)
	{
		playerId = id;
		teamKey = resolvedTeamKey;
		resolutionStep = step;
		score = resolvedScore;
	}

	// Names and identity IDs are snapshots for server logs and diagnostics.
	// They do not participate in configuration, sorting, or team authority.
	void SetLoggingMetadata(string resolvedPlayerName, string identityId, string resolvedTeamName)
	{
		playerName = resolvedPlayerName;
		playerIdentityId = identityId;
		teamName = resolvedTeamName;
	}

	void SetGeographicDiagnostics(vector resolvedLockPosition, bool hasPosition, int choiceRank)
	{
		lockPosition = resolvedLockPosition;
		hasGeographicPosition = hasPosition;
		geographicChoiceRank = choiceRank;
	}

	SL_RosterEntry CreateRuntimeCopy()
	{
		SL_RosterEntry copy = new SL_RosterEntry();
		copy.Set(playerId, teamKey, resolutionStep, score);
		copy.SetLoggingMetadata(playerName, playerIdentityId, teamName);
		copy.SetGeographicDiagnostics(lockPosition, hasGeographicPosition, geographicChoiceRank);
		return copy;
	}
}

class SL_TeamRoster
{
	ref array<ref SL_RosterEntry> entries = {};
	int mode;
	int eligibleCount;
	int activeRejoinReservationCount;
	int matchSequence;
	bool randomizedAssignmentOrder;
	int randomizationSeed;
	ref array<int> assignmentOrder = {};
	ref map<string, int> resolvedTargets = new map<string, int>();
	ref array<ref SL_TeamPoint> geographicPoints = {};
	ref array<ref SL_TeamBotPopulation> botPopulations = {};
	float operationTimestampMs;

	void SL_TeamRoster()
	{
		mode = SL_SelectionMode.SL_MODE_AUTO_ASSIGN;
	}

	SL_TeamRoster CreateRuntimeCopy()
	{
		SL_TeamRoster copy = new SL_TeamRoster();
		copy.mode = mode;
		copy.eligibleCount = eligibleCount;
		copy.activeRejoinReservationCount = activeRejoinReservationCount;
		copy.matchSequence = matchSequence;
		copy.randomizedAssignmentOrder = randomizedAssignmentOrder;
		copy.randomizationSeed = randomizationSeed;
		copy.operationTimestampMs = operationTimestampMs;
		foreach (int playerId : assignmentOrder)
			copy.assignmentOrder.Insert(playerId);

		foreach (SL_RosterEntry entry : entries)
		{
			if (entry)
				copy.entries.Insert(entry.CreateRuntimeCopy());
		}

		foreach (string teamKey, int target : resolvedTargets)
			copy.resolvedTargets.Set(teamKey, target);

		foreach (SL_TeamPoint point : geographicPoints)
		{
			if (point)
				copy.geographicPoints.Insert(point.CreateRuntimeCopy());
		}

		foreach (SL_TeamBotPopulation population : botPopulations)
		{
			if (population)
				copy.botPopulations.Insert(population.CreateRuntimeCopy());
		}

		return copy;
	}
}
