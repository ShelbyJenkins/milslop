// Each cycle deals every entry turns in line with its weight. Shuffled draws
// pick among the turns left and prefer entries outside cooldown; ordered
// cycles deal one turn each and follow the compiled playlist.

class MS_ArenaCatalog
{
	protected ref array<ref MS_ArenaDefinition> m_aArenas = {};
	protected ref map<string, ref MS_ArenaBinding> m_mBindings = new map<string, ref MS_ArenaBinding>();

	bool Register(
		MS_ArenaDefinition arena,
		MS_ArenaBinding binding,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!arena || !arena.IsValid(rejectionReason))
			return false;
		if (!binding)
		{
			rejectionReason = "arena binding is null";
			return false;
		}

		if (FindArena(arena.m_sArenaId))
		{
			rejectionReason = "arena id is already registered";
			return false;
		}

		m_aArenas.Insert(arena);
		m_mBindings.Set(arena.m_sArenaId, binding);
		return true;
	}

	MS_ArenaDefinition FindArena(string arenaId)
	{
		foreach (MS_ArenaDefinition arena : m_aArenas)
		{
			if (arena && arena.m_sArenaId == arenaId)
				return arena;
		}

		return null;
	}

	MS_ArenaBinding FindBinding(string arenaId)
	{
		MS_ArenaBinding binding;
		if (m_mBindings.Find(arenaId, binding))
			return binding;
		return null;
	}

	int Count()
	{
		return m_aArenas.Count();
	}
}

class MS_Playlist
{
	protected ref array<ref MS_PlaylistEntry> m_aEntries = {};

	void Add(MS_PlaylistEntry entry)
	{
		m_aEntries.Insert(entry);
	}

	MS_PlaylistEntry Get(int index)
	{
		if (index < 0 || index >= m_aEntries.Count())
			return null;

		return m_aEntries[index];
	}

	int Count()
	{
		return m_aEntries.Count();
	}

	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_aEntries.IsEmpty())
		{
			rejectionReason = "playlist is empty";
			return false;
		}

		array<string> observedEntryIds = {};
		foreach (MS_PlaylistEntry entry : m_aEntries)
		{
			if (!entry || !entry.IsValid(rejectionReason))
				return false;

			if (observedEntryIds.Contains(entry.m_sEntryId))
			{
				rejectionReason = "playlist contains a duplicate entry id";
				return false;
			}

			observedEntryIds.Insert(entry.m_sEntryId);
		}

		return true;
	}
}

class MS_SelectionHistory
{
	protected int m_iLimit = 16;
	protected ref array<string> m_aEntryIds = {};
	// One entry ID per turn left in the current cycle.
	protected ref array<string> m_aCycleTurns = {};
	// The fraction of a turn each entry carries into its next cycle.
	protected ref map<string, float> m_mCarriedTurns = new map<string, float>();

	void SetLimit(int limit)
	{
		m_iLimit = Math.Max(limit, 1);
		Trim();
	}

	void Record(string entryId)
	{
		if (entryId.IsEmpty())
			return;

		m_aEntryIds.Insert(entryId);
		// RemoveItem would take every turn the entry has left.
		int turn = m_aCycleTurns.Find(entryId);
		if (turn >= 0)
			m_aCycleTurns.Remove(turn);
		Trim();
	}

	int CountTurns(string entryId)
	{
		int turns;
		foreach (string turnEntryId : m_aCycleTurns)
		{
			if (turnEntryId == entryId)
				turns++;
		}
		return turns;
	}

	// Each entry starts the server with a random fraction, so entries weighted
	// below one neither wait for the same cycle nor all sit out the first cycle
	// after a restart.
	void DealCycle(MS_Playlist playlist, bool weighted)
	{
		m_aCycleTurns.Clear();
		for (int index = 0; index < playlist.Count(); index++)
		{
			MS_PlaylistEntry entry = playlist.Get(index);
			int turns = 1;
			if (weighted)
			{
				float owed;
				if (!m_mCarriedTurns.Find(entry.m_sEntryId, owed))
					owed = Math.RandomFloat(0, 1);
				owed += entry.m_fWeight;
				turns = Math.Floor(owed);
				m_mCarriedTurns.Set(entry.m_sEntryId, owed - turns);
			}
			for (int turn = 0; turn < turns; turn++)
				m_aCycleTurns.Insert(entry.m_sEntryId);
		}
	}

	void SaveRotation(MS_RotationState state)
	{
		state.m_aRecentEntries.Copy(m_aEntryIds);
		state.m_aCycleTurns.Copy(m_aCycleTurns);
		state.m_aCarriedEntries.Clear();
		state.m_aCarriedTurns.Clear();
		foreach (string entryId, float carried : m_mCarriedTurns)
		{
			state.m_aCarriedEntries.Insert(entryId);
			state.m_aCarriedTurns.Insert(carried);
		}
	}

	void RestoreRotation(MS_RotationState state)
	{
		m_aEntryIds.Copy(state.m_aRecentEntries);
		m_aCycleTurns.Copy(state.m_aCycleTurns);
		m_mCarriedTurns.Clear();
		foreach (int index, string entryId : state.m_aCarriedEntries)
			m_mCarriedTurns.Set(entryId, state.m_aCarriedTurns[index]);
		Trim();
	}

	bool IsOnCooldown(string entryId, int cooldownMatches)
	{
		if (entryId.IsEmpty() || cooldownMatches <= 0)
			return false;

		int startIndex = m_aEntryIds.Count() - cooldownMatches;
		if (startIndex < 0)
			startIndex = 0;

		for (int index = startIndex; index < m_aEntryIds.Count(); index++)
		{
			if (m_aEntryIds[index] == entryId)
				return true;
		}

		return false;
	}

	int Count()
	{
		return m_aEntryIds.Count();
	}

	protected void Trim()
	{
		while (m_aEntryIds.Count() > m_iLimit)
			m_aEntryIds.RemoveOrdered(0);
	}
}

class MS_SelectionDecision
{
	bool m_bBeginsCycle;
	bool m_bCooldownRelaxed;
	ref MS_PlaylistEntry m_Entry;
	ref MS_ArenaDefinition m_Arena;
}

class MS_PlaylistSelector
{
	protected bool m_bShuffle = true;
	void SetShuffle(bool shuffle) { m_bShuffle = shuffle; }

	bool TrySelect(
		string worldId,
		int playerCount,
		MS_Playlist playlist,
		MS_ArenaCatalog arenas,
		MS_SelectionHistory history,
		out MS_SelectionDecision decision,
		out string failureReason)
	{
		decision = null;
		failureReason = "";
		if (worldId.IsEmpty() || !playlist || !arenas || playlist.Count() == 0)
		{
			failureReason = "selection inputs are incomplete";
			return false;
		}

		array<ref MS_SelectionDecision> compatible = {};
		for (int index = 0; index < playlist.Count(); index++)
		{
			MS_PlaylistEntry entry = playlist.Get(index);
			MS_ArenaDefinition arena;
			string rejectionReason;
			if (!TryResolveCompatibility(worldId, playerCount, entry, arenas, arena, rejectionReason))
			{
				failureReason = rejectionReason;
				continue;
			}

			MS_SelectionDecision candidate = new MS_SelectionDecision();
			candidate.m_Entry = entry;
			candidate.m_Arena = arena;
			compatible.Insert(candidate);
		}
		if (compatible.IsEmpty())
		{
			if (failureReason.IsEmpty())
				failureReason = "playlist has no compatible entry";
			return false;
		}
		// Incompatible entries must not prevent a new cycle when the player
		// count changes. Keep cooldown history across cycle boundaries. Weights
		// below one can deal a cycle with no compatible turn.
		bool beginsCycle;
		while (history && !HasTurn(compatible, history))
		{
			history.DealCycle(playlist, m_bShuffle);
			beginsCycle = true;
		}

		for (int pass = 0; pass < 2; pass++)
		{
			bool relaxCooldown = pass == 1;
			// One candidate per turn left.
			array<ref MS_SelectionDecision> eligible = {};
			foreach (MS_SelectionDecision candidate : compatible)
			{
				MS_PlaylistEntry entry = candidate.m_Entry;
				if (m_bShuffle && !relaxCooldown
					&& history
					&& history.IsOnCooldown(entry.m_sEntryId, entry.m_iCooldownMatches))
				{
					continue;
				}
				int turns = 1;
				if (history)
					turns = history.CountTurns(entry.m_sEntryId);
				for (int turn = 0; turn < turns; turn++)
					eligible.Insert(candidate);
			}
			if (eligible.IsEmpty())
				continue;
			decision = eligible[ChooseIndex(eligible.Count())];
			decision.m_bBeginsCycle = beginsCycle;
			decision.m_bCooldownRelaxed = relaxCooldown;
			failureReason = "";
			return true;
		}

		if (failureReason.IsEmpty())
			failureReason = "playlist has no compatible entry";
		return false;
	}

	protected int ChooseIndex(int count)
	{
		if (!m_bShuffle)
			return 0;
		return Math.RandomInt(0, count);
	}

	protected static bool HasTurn(array<ref MS_SelectionDecision> candidates, MS_SelectionHistory history)
	{
		foreach (MS_SelectionDecision candidate : candidates)
		{
			if (history.CountTurns(candidate.m_Entry.m_sEntryId) > 0)
				return true;
		}
		return false;
	}

	protected static bool TryResolveCompatibility(
		string worldId,
		int playerCount,
		MS_PlaylistEntry entry,
		MS_ArenaCatalog arenas,
		out MS_ArenaDefinition arena,
		out string rejectionReason)
	{
		arena = null;
		rejectionReason = "";

		if (!entry)
		{
			rejectionReason = "playlist entry is absent";
			return false;
		}

		if (!entry.IsValid(rejectionReason))
			return false;

		if (entry.m_sWorldId != worldId)
		{
			rejectionReason = "playlist entry belongs to another world";
			return false;
		}

		if (!entry.m_Mode)
		{
			rejectionReason = "playlist entry has no mode";
			return false;
		}

		arena = arenas.FindArena(entry.m_sArenaId);
		if (!arena || arena.m_sWorldId != worldId)
		{
			rejectionReason = "playlist arena is missing from the loaded world";
			return false;
		}

		bool playerlessSelection = playerCount == 0 && entry.m_iMinimumPlayers == 0;
		if (!playerlessSelection
			&& (!entry.SupportsPlayerCount(playerCount)
				|| !arena.SupportsPlayerCount(playerCount)))
		{
			rejectionReason = "player count is outside the entry or arena range";
			return false;
		}

		return true;
	}
}
