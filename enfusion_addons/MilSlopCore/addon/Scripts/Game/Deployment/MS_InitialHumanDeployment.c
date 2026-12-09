// One match's initial human placement. Modes retain their own population,
// vehicle readiness, and countdown gates around this operation.
class MS_InitialHumanDeployment
{
	protected MS_SpawnLogic m_Spawn;
	protected MS_VoroSpawnAdapterComponent m_Placement;
	protected int m_iMatchSequence;
	protected bool m_bScopeStarted;
	protected bool m_bIssued;

	void MS_InitialHumanDeployment(MS_SpawnLogic spawn, MS_VoroSpawnAdapterComponent placement, int matchSequence)
	{
		m_Spawn = spawn;
		m_Placement = placement;
		m_iMatchSequence = matchSequence;
	}

	bool Begin(string arenaKey, string arenaId, out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		if (m_bScopeStarted) return true;
		if (!m_Placement.BeginCombatScope(arenaKey, arenaId, m_iMatchSequence, failure))
			return false;
		m_bScopeStarted = true;
		m_Placement.BeginRoundStartPlacements(m_iMatchSequence);
		return true;
	}

	void Issue()
	{
		if (!m_bScopeStarted || m_bIssued) return;
		m_Spawn.ReleaseTransitionSpawnHold();
		m_bIssued = m_Spawn.RespawnAllPlayersForRoundStart(m_iMatchSequence) >= 0;
	}

	string GetBlockReason(int playerId)
	{
		if (!m_bIssued) return "round_start_respawn_unavailable";
		if (!playerId || !m_Placement) return "spawn_adapter_unavailable";
		return m_Placement.GetHumanPlacementBlockReason(playerId);
	}

	// Recheck the current cohort, including humans who joined during a countdown.
	bool AreCommitted(out int blockingPlayerId = 0)
	{
		blockingPlayerId = 0;
		return m_bIssued && m_Placement && m_Placement.AreCurrentHumansCommitted(m_iMatchSequence, blockingPlayerId);
	}
}
