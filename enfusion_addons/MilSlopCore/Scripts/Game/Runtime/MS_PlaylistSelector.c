// Each compatible entry is selected once per cycle. Shuffled cycles prefer
// entries outside cooldown; ordered cycles follow the compiled playlist.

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
	protected ref array<string> m_aCycleEntryIds = {};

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
		if (!m_aCycleEntryIds.Contains(entryId))
			m_aCycleEntryIds.Insert(entryId);
		Trim();
	}

	bool WasSelectedThisCycle(string entryId)
	{
		return m_aCycleEntryIds.Contains(entryId);
	}

	void BeginNextCycle()
	{
		m_aCycleEntryIds.Clear();
	}

	void SaveRotation(MS_RotationState state)
	{
		state.m_aRecentEntries.Copy(m_aEntryIds);
		state.m_aCycleEntries.Copy(m_aCycleEntryIds);
	}

	void RestoreRotation(MS_RotationState state)
	{
		m_aEntryIds.Copy(state.m_aRecentEntries);
		m_aCycleEntryIds.Copy(state.m_aCycleEntries);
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
		bool hasUnplayedEntry;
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
			if (!history || !history.WasSelectedThisCycle(entry.m_sEntryId))
				hasUnplayedEntry = true;
		}
		if (compatible.IsEmpty())
		{
			if (failureReason.IsEmpty())
				failureReason = "playlist has no compatible entry";
			return false;
		}
		// Incompatible entries must not prevent a new cycle when the player
		// count changes. Keep cooldown history across cycle boundaries.
		if (!hasUnplayedEntry && history)
			history.BeginNextCycle();

		for (int pass = 0; pass < 2; pass++)
		{
			bool relaxCooldown = pass == 1;
			array<ref MS_SelectionDecision> eligible = {};
			foreach (MS_SelectionDecision candidate : compatible)
			{
				MS_PlaylistEntry entry = candidate.m_Entry;
				if (history && history.WasSelectedThisCycle(entry.m_sEntryId))
					continue;

				if (m_bShuffle && !relaxCooldown
					&& history
					&& history.IsOnCooldown(entry.m_sEntryId, entry.m_iCooldownMatches))
				{
					continue;
				}
				eligible.Insert(candidate);
			}
			if (eligible.IsEmpty())
				continue;
			decision = eligible[ChooseIndex(eligible.Count())];
			decision.m_bBeginsCycle = !hasUnplayedEntry;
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
