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

	array<ref MS_PlaylistEntry> GetEntries() { return m_aEntries; }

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
	protected string m_sLastEntryId;
	// Whole turns remain playable. Only the fraction carries into the next cycle.
	protected ref map<string, float> m_mTurns = new map<string, float>();

	string GetLastEntryId() { return m_sLastEntryId; }
	int TurnsLeft(string entryId) { return Math.Floor(m_mTurns.Get(entryId)); }

	void Record(string entryId)
	{
		if (entryId.IsEmpty())
			return;

		m_sLastEntryId = entryId;
		float turns;
		if (m_mTurns.Find(entryId, turns) && turns >= 1) m_mTurns.Set(entryId, turns - 1);
	}

	// Each entry starts the server with a random fraction, so entries weighted
	// below one neither wait for the same cycle nor all sit out the first cycle
	// after a restart.
	void DealCycle(MS_Playlist playlist)
	{
		foreach (MS_PlaylistEntry entry : playlist.GetEntries())
		{
			float owed;
			if (!m_mTurns.Find(entry.m_sEntryId, owed))
				owed = Math.RandomFloat(0, 1);
			m_mTurns.Set(entry.m_sEntryId, (owed - Math.Floor(owed)) + entry.m_fWeight);
		}
	}

	void SaveRotation(MS_RotationState state)
	{
		state.m_sLastEntryId = m_sLastEntryId;
		state.m_aEntryIds.Clear();
		state.m_aTurns.Clear();
		foreach (string entryId, float turns : m_mTurns)
		{
			state.m_aEntryIds.Insert(entryId);
			state.m_aTurns.Insert(turns);
		}
	}

	void RestoreRotation(MS_RotationState state)
	{
		m_sLastEntryId = state.m_sLastEntryId;
		m_mTurns.Clear();
		foreach (int index, string entryId : state.m_aEntryIds)
			m_mTurns.Set(entryId, state.m_aTurns[index]);
	}
}

// Each connected human owns one slot. The unfilled slots use the usual rotation.
class MS_MatchVotes
{
	protected ref map<int, string> m_ByPlayer = new map<int, string>();

	void Set(int playerId, string entryId)
	{
		if (entryId.IsEmpty()) m_ByPlayer.Remove(playerId);
		else m_ByPlayer.Set(playerId, entryId);
	}

	void Tally(int players, notnull array<string> choices, int votingChoices, notnull array<int> counts)
	{
		counts.Clear();
		counts.Resize(votingChoices);
		counts[0] = players;
		foreach (int playerId, string entryId : m_ByPlayer)
		{
			int index = choices.Find(entryId);
			if (index <= 0 || index >= votingChoices) continue;
			counts[index] = counts[index] + 1;
			counts[0] = counts[0] - 1;
		}
	}

	string ChoiceAt(int slot)
	{
		if (slot >= m_ByPlayer.Count()) return "";
		return m_ByPlayer.GetElement(slot);
	}

	string Resolve(int players, string adminChoice)
	{
		string choice = adminChoice;
		if (choice.IsEmpty() && players > 0 && !m_ByPlayer.IsEmpty())
			choice = ChoiceAt(Math.RandomInt(0, players));
		m_ByPlayer.Clear();
		return choice;
	}
}

class MS_SelectionDecision
{
	ref MS_PlaylistEntry m_Entry;
	ref MS_ArenaDefinition m_Arena;
}

class MS_PlaylistSelector
{
	static bool TrySelect(
		string worldId,
		int playerCount,
		MS_Playlist playlist,
		MS_ArenaCatalog arenas,
		notnull MS_SelectionHistory history,
		out MS_SelectionDecision decision,
		out string failureReason,
		string preferredId = "",
		bool adminPick = false)
	{
		decision = null;
		failureReason = "";
		if (worldId.IsEmpty() || !playlist || !arenas || playlist.Count() == 0)
		{
			failureReason = "selection inputs are incomplete";
			return false;
		}

		array<ref MS_SelectionDecision> compatible = {};
		foreach (MS_PlaylistEntry entry : playlist.GetEntries())
		{
			MS_ArenaDefinition arena;
			string rejectionReason;
			bool preferred = entry && entry.m_sEntryId == preferredId;
			if (!TryResolveCompatibility(worldId, playerCount, entry, arenas, arena, rejectionReason, preferred && adminPick))
			{
				failureReason = rejectionReason;
				continue;
			}

			MS_SelectionDecision candidate = new MS_SelectionDecision();
			candidate.m_Entry = entry;
			candidate.m_Arena = arena;
			if (preferred)
			{
				decision = candidate;
				failureReason = "";
				return true;
			}
			compatible.Insert(candidate);
		}
		if (compatible.IsEmpty())
		{
			if (failureReason.IsEmpty())
				failureReason = "playlist has no compatible entry";
			return false;
		}

		string previous = history.GetLastEntryId();
		while (!decision)
		{
			int total = 0;
			MS_SelectionDecision repeat;
			foreach (MS_SelectionDecision option : compatible)
			{
				string id = option.m_Entry.m_sEntryId;
				int turns = history.TurnsLeft(id);
				if (turns <= 0) continue;
				if (id == previous)
				{
					repeat = option;
					continue;
				}
				// Draw uniformly from the remaining turns without expanding them into a list.
				total += turns;
				if (Math.RandomInt(0, total) < turns) decision = option;
			}
			if (!decision) decision = repeat;

			// Fractional weights can leave every compatible entry without a turn.
			if (!decision)
				history.DealCycle(playlist);
		}
		failureReason = "";
		return true;
	}

	static bool TryResolveCompatibility(
		string worldId,
		int playerCount,
		MS_PlaylistEntry entry,
		MS_ArenaCatalog arenas,
		out MS_ArenaDefinition arena,
		out string rejectionReason,
		bool ignoreMinimum = false)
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

		if (!entry.SupportsPlayerCount(playerCount, ignoreMinimum))
		{
			rejectionReason = "player count is outside the matchup range";
			return false;
		}

		return true;
	}
}
