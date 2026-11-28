enum MS_EHumanSpawnState
{
	QUEUED = 0,
	MATERIALIZED,
	READY_FOR_POSSESSION,
	POSSESSION_REQUESTED,
	COMMITTED,
	FAILED,
	RETRY_WAITING,
	RETRY_READY,
	CANCELLED
}

// One adapter-owned deployment, from VoroDeploy submission through engine
// possession. Engine callbacks must match this record before changing it.
class MS_HumanSpawnTransaction
{
	int m_iPlayerId;
	int m_iMatchSequence;
	int m_iRequestHandle;
	int m_iBenchmarkQueuedTick;
	int m_iBenchmarkPossessionTick;
	string m_sArenaKey;
	ref MS_VoroSpawnContext m_Context;
	MS_EHumanSpawnState m_eState = MS_EHumanSpawnState.QUEUED;
	IEntity m_Entity;
	ref VDEP_SpawnResult m_Result;
	MS_VoroSpawnAdapterComponent m_Placement;
	SCR_PossessSpawnRequestComponent m_PossessRequest;
	float m_fPossessionDeadlineMs;
	string m_sFailureReason;
	bool m_bTransitionFailureRetried;
	int m_iFailureRetryCount;

	void MS_HumanSpawnTransaction(
		int playerId,
		int matchSequence,
		string arenaKey,
		MS_VoroSpawnContext context)
	{
		m_iPlayerId = playerId;
		m_iMatchSequence = matchSequence;
		m_sArenaKey = arenaKey;
		m_Context = context;
	}

	bool IsTransition()
	{
		return m_Context
			&& (m_Context.m_bWarmup || m_Context.m_bRoundStart);
	}

	bool IsPending()
	{
		return m_eState == MS_EHumanSpawnState.QUEUED
			|| m_eState == MS_EHumanSpawnState.RETRY_WAITING
			|| HasPendingBody();
	}

	bool HasPendingBody()
	{
		return m_eState == MS_EHumanSpawnState.MATERIALIZED
			|| m_eState == MS_EHumanSpawnState.READY_FOR_POSSESSION
			|| m_eState == MS_EHumanSpawnState.POSSESSION_REQUESTED;
	}

	bool IsCommittedFor(int sequence, IEntity entity)
	{
		return m_eState == MS_EHumanSpawnState.COMMITTED
			&& m_iMatchSequence == sequence && entity && m_Entity == entity;
	}

	bool MatchesRequest(
		VDEP_SpawnRequest request,
		MS_VoroSpawnContext context)
	{
		return request && context && m_Context == context
			&& request.m_Context == context
			&& context.m_iPlayerId == m_iPlayerId
			&& request.m_iSessionId == m_iMatchSequence
			&& request.m_sArenaKey == m_sArenaKey;
	}

	void Materialized(IEntity entity, VDEP_SpawnResult result)
	{
		m_Entity = entity;
		m_Result = result;
		m_eState = MS_EHumanSpawnState.MATERIALIZED;
	}

	bool ReadyForPossession()
	{
		if (m_eState != MS_EHumanSpawnState.MATERIALIZED)
			return false;
		m_eState = MS_EHumanSpawnState.READY_FOR_POSSESSION;
		return true;
	}

	bool PossessionTimedOut()
	{
		return GetGame().GetWorld().GetWorldTime() >= m_fPossessionDeadlineMs;
	}

	bool IsRequestedFor(SCR_SpawnRequestComponent request, IEntity entity)
	{
		return m_eState == MS_EHumanSpawnState.POSSESSION_REQUESTED && m_PossessRequest == request
			&& entity && !entity.IsDeleted() && m_Entity == entity;
	}

	void Commit()
	{
		ClearTransientPlacement();
		m_eState = MS_EHumanSpawnState.COMMITTED;
	}

	void Fail(IEntity entity, string reason)
	{
		MS_SpawnBenchmark.LogTransaction("failed", this);
		ClearTransientPlacement();
		m_Entity = entity;
		m_sFailureReason = reason;
		m_eState = MS_EHumanSpawnState.FAILED;
	}

	void WaitForRetry()
	{
		ClearTransientPlacement();
		m_Entity = null;
		m_eState = MS_EHumanSpawnState.RETRY_WAITING;
	}

	void Rollback()
	{
		MS_SpawnBenchmark.LogTransaction("rollback", this);
		ClearTransientPlacement();
		m_Entity = null;
		m_eState = MS_EHumanSpawnState.QUEUED;
	}

	void Cancel()
	{
		MS_SpawnBenchmark.LogTransaction("cancelled", this);
		// The owner still needs the captured body and result for cleanup.
		m_eState = MS_EHumanSpawnState.CANCELLED;
	}

	protected void ClearTransientPlacement()
	{
		m_PossessRequest = null;
		m_Placement = null;
		m_fPossessionDeadlineMs = 0;
		m_Result = null;
		m_sFailureReason = "";
	}
}
