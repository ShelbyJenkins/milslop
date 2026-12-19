// Pure, deterministic arithmetic for Phase 1. This file intentionally has no
// IEntity, world, component, replication, or Roadblock Runners dependency.

class SL_TeamMath
{
	protected static const int SL_RANDOM_MODULUS = 2147483647;
	protected static const int SL_RANDOM_MULTIPLIER = 16807;
	protected static const int SL_RANDOM_QUOTIENT = 127773;
	protected static const int SL_RANDOM_REMAINDER = 2836;
	protected static const int SL_RANDOM_SEED_LIMIT = 1000000;

	static SL_TeamDefinition FindTeam(array<ref SL_TeamDefinition> teams, string teamKey)
	{
		if (!teams)
			return null;

		foreach (SL_TeamDefinition team : teams)
		{
			if (team && team.enabled && team.teamKey == teamKey)
				return team;
		}

		return null;
	}

	static int GetTeamCount(map<string, int> counts, string teamKey)
	{
		if (!counts || !counts.Contains(teamKey))
			return 0;

		return counts.Get(teamKey);
	}

	static float GetTotalRatio(array<ref SL_TeamDefinition> teams)
	{
		float totalRatio = 0.0;
		if (!teams)
			return totalRatio;

		foreach (SL_TeamDefinition team : teams)
		{
			if (team && team.enabled)
				totalRatio += team.ratio;
		}

		return totalRatio;
	}

	static float GetIdealShare(SL_TeamDefinition team, int eligibleCount, float totalRatio)
	{
		if (!team || !team.enabled || eligibleCount <= 0 || totalRatio <= 0.0)
			return 0.0;

		return (eligibleCount * team.ratio) / totalRatio;
	}

	// Bot population is deliberately separate from human selection targets. The
	// caller supplies assigned humans only; active rejoin reservations do not
	// keep a replacement actor alive while the player is absent. Replacement
	// bots backfill the human soft limit, while the hard limit remains available
	// as bot-free padding for additional players.
	static int GetDesiredReplacementBotCount(
		int softLimit,
		int replacementBotCount,
		int assignedHumanCount)
	{
		int availableReplacementSlots = Math.Max(0, softLimit - assignedHumanCount);
		return Math.Min(replacementBotCount, availableReplacementSlots);
	}

	// A geographic batch may stack a team past its target up to its soft limit
	// when replacement bots back every soft-limit seat: those humans only take
	// bot seats, so team sizes stay even.
	static map<string, int> BuildGeographicSeatLimits(
		array<ref SL_TeamDefinition> teams,
		map<string, int> targets)
	{
		map<string, int> limits = new map<string, int>();
		foreach (string teamKey, int target : targets)
		{
			int limit = target;
			SL_TeamDefinition team = FindTeam(teams, teamKey);
			if (team && team.replacementBotCount >= team.softLimit)
				limit = Math.Max(target, team.softLimit);
			limits.Set(teamKey, limit);
		}
		return limits;
	}

	// Generates uncapped largest-remainder targets first. Any target over a hard
	// limit is then redistributed as a separate largest-remainder operation over
	// only the teams that still have capacity.
	static bool BuildTargets(
		array<ref SL_TeamDefinition> teams,
		int eligibleCount,
		out map<string, int> targets)
	{
		targets = new map<string, int>();
		if (!teams || eligibleCount < 0)
			return false;

		float totalRatio = GetTotalRatio(teams);
		if (totalRatio <= 0.0)
			return false;

		int assignedSeats = 0;
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || !team.enabled)
				continue;

			float idealShare = GetIdealShare(team, eligibleCount, totalRatio);
			int initialTarget = Math.Floor(idealShare);
			targets.Set(team.teamKey, initialTarget);
			assignedSeats += initialTarget;
		}

		while (assignedSeats < eligibleCount)
		{
			SL_TeamDefinition bestTeam;
			float bestDeficit = 0.0;
			foreach (SL_TeamDefinition team : teams)
			{
				if (!team || !team.enabled)
					continue;

				int currentTarget = GetTeamCount(targets, team.teamKey);
				float deficit = GetIdealShare(team, eligibleCount, totalRatio) - currentTarget;
				if (!bestTeam || IsBetterScore(team, deficit, bestTeam, bestDeficit))
				{
					bestTeam = team;
					bestDeficit = deficit;
				}
			}

			targets.Set(bestTeam.teamKey, GetTeamCount(targets, bestTeam.teamKey) + 1);
			assignedSeats++;
		}

		int overflowSeats = 0;
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || !team.enabled)
				continue;

			int target = GetTeamCount(targets, team.teamKey);
			if (target <= team.hardLimit)
				continue;

			overflowSeats += target - team.hardLimit;
			targets.Set(team.teamKey, team.hardLimit);
		}

		RedistributeOverflowSeats(teams, overflowSeats, targets);

		return true;
	}

	protected static void RedistributeOverflowSeats(
		array<ref SL_TeamDefinition> teams,
		int overflowSeats,
		map<string, int> targets)
	{
		while (overflowSeats > 0)
		{
			float openRatio = 0.0;
			foreach (SL_TeamDefinition team : teams)
			{
				if (team && team.enabled && GetTeamCount(targets, team.teamKey) < team.hardLimit)
					openRatio += team.ratio;
			}

			if (openRatio <= 0.0)
				return;

			int roundSeats = overflowSeats;
			int floorSeats = 0;
			map<string, int> requestedSeats = new map<string, int>();
			map<string, float> remainders = new map<string, float>();
			foreach (SL_TeamDefinition team : teams)
			{
				if (!team || !team.enabled || GetTeamCount(targets, team.teamKey) >= team.hardLimit)
					continue;

				float idealAdditionalSeats = (roundSeats * team.ratio) / openRatio;
				int requested = Math.Floor(idealAdditionalSeats);
				requestedSeats.Set(team.teamKey, requested);
				remainders.Set(team.teamKey, idealAdditionalSeats - requested);
				floorSeats += requested;
			}

			int remainderSeats = roundSeats - floorSeats;
			while (remainderSeats > 0)
			{
				SL_TeamDefinition bestTeam;
				float bestRemainder = 0.0;
				foreach (SL_TeamDefinition team : teams)
				{
					if (!team || !team.enabled || !requestedSeats.Contains(team.teamKey))
						continue;

					int projectedTarget = GetTeamCount(targets, team.teamKey) + requestedSeats.Get(team.teamKey);
					if (projectedTarget >= team.hardLimit)
						continue;

					float remainder = remainders.Get(team.teamKey);
					if (!bestTeam || IsBetterScore(team, remainder, bestTeam, bestRemainder))
					{
						bestTeam = team;
						bestRemainder = remainder;
					}
				}

				if (!bestTeam)
					break;

				requestedSeats.Set(bestTeam.teamKey, requestedSeats.Get(bestTeam.teamKey) + 1);
				remainderSeats--;
			}

			int carriedSeats = roundSeats;
			foreach (SL_TeamDefinition team : teams)
			{
				if (!team || !team.enabled || !requestedSeats.Contains(team.teamKey))
					continue;

				int capacity = team.hardLimit - GetTeamCount(targets, team.teamKey);
				int grantedSeats = Math.Min(requestedSeats.Get(team.teamKey), capacity);
				if (grantedSeats <= 0)
					continue;

				targets.Set(team.teamKey, GetTeamCount(targets, team.teamKey) + grantedSeats);
				carriedSeats -= grantedSeats;
			}

			if (carriedSeats >= overflowSeats)
				return;

			overflowSeats = carriedSeats;
		}
	}

	// Finds the automatic-assignment team whose capacity-adjusted roster target
	// has the greatest remaining deficit. With no hard clamp this is equivalent
	// to choosing by the ordinary live ratio deficit.
	static bool FindBestTargetDeficitTeam(
		array<ref SL_TeamDefinition> teams,
		map<string, int> counts,
		map<string, int> targets,
		string excludedTeamKey,
		out string selectedTeamKey,
		out float selectedDeficit)
	{
		selectedTeamKey = SL_TeamKey.UNASSIGNED;
		selectedDeficit = 0.0;
		if (!teams || !targets)
			return false;

		SL_TeamDefinition bestTeam;
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || !team.enabled || team.teamKey == excludedTeamKey)
				continue;

			int currentCount = GetTeamCount(counts, team.teamKey);
			if (currentCount >= team.hardLimit)
				continue;

			float deficit = GetTeamCount(targets, team.teamKey) - currentCount;
			if (!bestTeam || IsBetterScore(team, deficit, bestTeam, selectedDeficit))
			{
				bestTeam = team;
				selectedDeficit = deficit;
			}
		}

		if (!bestTeam)
			return false;

		selectedTeamKey = bestTeam.teamKey;
		return true;
	}

	static void SortPlayerIds(array<int> playerIds)
	{
		if (!playerIds)
			return;

		for (int index = 0; index < playerIds.Count(); index++)
		{
			int bestIndex = index;
			for (int candidateIndex = index + 1; candidateIndex < playerIds.Count(); candidateIndex++)
			{
				if (playerIds[candidateIndex] < playerIds[bestIndex])
					bestIndex = candidateIndex;
			}

			if (bestIndex == index)
				continue;

			int swap = playerIds[index];
			playerIds[index] = playerIds[bestIndex];
			playerIds[bestIndex] = swap;
		}
	}

	// Fisher-Yates driven by a local Park-Miller stream. The caller owns and
	// records the seed, so replaying a roster never mutates Enfusion's global
	// random state and produces the same order on every authority instance.
	static void ShufflePlayerIds(array<int> playerIds, int seed)
	{
		if (!playerIds || playerIds.Count() < 2)
			return;

		int randomState = seed;
		if (randomState <= 0 || randomState >= SL_RANDOM_MODULUS)
			randomState = 1;

		for (int index = playerIds.Count() - 1; index > 0; index--)
		{
			randomState = NextShuffleRandom(randomState);
			int swapIndex = randomState % (index + 1);
			if (swapIndex == index)
				continue;

			int swap = playerIds[index];
			playerIds[index] = playerIds[swapIndex];
			playerIds[swapIndex] = swap;
		}
	}

	// Enfusion's large-range Math.RandomInt path can wrap to zero near the
	// signed 32-bit limit. Mix a bounded draw with wall-clock and process-time
	// fragments without mutating the engine's shared random stream seed.
	static int CreateShuffleSeed()
	{
		int seed = PositiveSeedFragment(System.GetUnixTime());
		seed += PositiveSeedFragment(System.GetTickCount());
		int randomFragment = Math.RandomInt(1, SL_RANDOM_SEED_LIMIT);
		if (randomFragment > 0)
			seed += randomFragment;
		else
			seed++;
		if (seed <= 0 || seed >= SL_RANDOM_MODULUS)
			return 1;

		return seed;
	}

	protected static int PositiveSeedFragment(int value)
	{
		int fragment = value % SL_RANDOM_SEED_LIMIT;
		if (fragment < 0)
			fragment = -fragment;

		return fragment;
	}

	// Schrage's method keeps every intermediate value inside a signed 32-bit
	// integer while advancing the minimal-standard generator.
	protected static int NextShuffleRandom(int state)
	{
		int high = state / SL_RANDOM_QUOTIENT;
		int low = state % SL_RANDOM_QUOTIENT;
		int next = SL_RANDOM_MULTIPLIER * low - SL_RANDOM_REMAINDER * high;
		if (next <= 0)
			next += SL_RANDOM_MODULUS;

		return next;
	}

	protected static bool IsBetterScore(
		SL_TeamDefinition candidate,
		float candidateScore,
		SL_TeamDefinition current,
		float currentScore)
	{
		if (candidateScore > currentScore)
			return true;

		if (candidateScore < currentScore)
			return false;

		if (candidate.declarationIndex != current.declarationIndex)
			return candidate.declarationIndex < current.declarationIndex;

		return candidate.teamKey.Compare(current.teamKey) < 0;
	}
}
