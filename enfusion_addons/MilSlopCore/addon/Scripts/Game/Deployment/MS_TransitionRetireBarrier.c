enum MS_ETransitionRetireBarrierStatus
{
	INACTIVE = 0,
	PENDING,
	SUCCEEDED,
	FAILED
}

// Pure state for a body-retiring player transition. MS_SpawnLogic owns the matching
// engine entities; this object owns the bounded, testable completion contract.
class MS_TransitionRetireBarrier
{
	protected int m_iMatchSequence;
	protected int m_iDeadlineAtMs;
	protected int m_iConnectedCount;
	protected int m_iKilledCount;
	protected int m_iAlreadyDeadCount;
	protected int m_iBodylessCount;
	protected int m_iDisconnectedCount;
	protected int m_iFailedCount;
	protected string m_sContext;
	protected string m_sBarrierEvent;
	protected string m_sFailureReason;
	protected MS_ETransitionRetireBarrierStatus m_eStatus;
	protected bool m_bIssuanceComplete;
	protected ref set<int> m_sPendingPlayerIds = new set<int>();

	void Begin(
		int matchSequence,
		int startedAtMs,
		int timeoutMs,
		int connectedCount,
		string context,
		string barrierEvent)
	{
		Reset();
		m_iMatchSequence = matchSequence;
		m_iConnectedCount = Math.Max(connectedCount, 0);
		m_sContext = context;
		m_sBarrierEvent = barrierEvent;
		m_eStatus = MS_ETransitionRetireBarrierStatus.PENDING;
		if (matchSequence <= 0 || timeoutMs <= 0 || context.IsEmpty()
			|| barrierEvent.IsEmpty())
		{
			FailInfrastructure("invalid_transition_retire_barrier_configuration");
			return;
		}

		m_iDeadlineAtMs = startedAtMs + timeoutMs;
	}

	void Reset()
	{
		m_iMatchSequence = 0;
		m_iDeadlineAtMs = 0;
		m_iConnectedCount = 0;
		m_iKilledCount = 0;
		m_iAlreadyDeadCount = 0;
		m_iBodylessCount = 0;
		m_iDisconnectedCount = 0;
		m_iFailedCount = 0;
		m_sContext = "";
		m_sBarrierEvent = "";
		m_sFailureReason = "";
		m_eStatus = MS_ETransitionRetireBarrierStatus.INACTIVE;
		m_bIssuanceComplete = false;
		m_sPendingPlayerIds.Clear();
	}

	bool Matches(int matchSequence, string context)
	{
		return m_eStatus != MS_ETransitionRetireBarrierStatus.INACTIVE
			&& m_iMatchSequence == matchSequence
			&& m_sContext == context;
	}

	bool AddPending(int playerId)
	{
		if (m_eStatus != MS_ETransitionRetireBarrierStatus.PENDING
			|| playerId <= 0 || m_sPendingPlayerIds.Contains(playerId))
		{
			return false;
		}

		m_sPendingPlayerIds.Insert(playerId);
		return true;
	}

	void SealIssuance()
	{
		if (m_eStatus == MS_ETransitionRetireBarrierStatus.PENDING)
			m_bIssuanceComplete = true;
	}

	void MarkAlreadyDead()
	{
		if (m_eStatus == MS_ETransitionRetireBarrierStatus.PENDING)
			m_iAlreadyDeadCount++;
	}

	void MarkInitiallyBodyless()
	{
		if (m_eStatus == MS_ETransitionRetireBarrierStatus.PENDING)
			m_iBodylessCount++;
	}

	void MarkInitiallyDisconnected()
	{
		if (m_eStatus == MS_ETransitionRetireBarrierStatus.PENDING)
			m_iDisconnectedCount++;
	}

	bool ConfirmKilled(int playerId)
	{
		if (!RemovePending(playerId))
			return false;

		m_iKilledCount++;
		return true;
	}

	bool ConfirmBodyless(int playerId)
	{
		if (!RemovePending(playerId))
			return false;

		m_iBodylessCount++;
		return true;
	}

	bool ConfirmDisconnected(int playerId)
	{
		if (!RemovePending(playerId))
			return false;

		m_iDisconnectedCount++;
		return true;
	}

	void MarkIssuanceFailed(int playerId, string reason)
	{
		RemovePending(playerId);
		m_iFailedCount++;
		SetFailureReason(reason);
	}

	void MarkUnexpectedReplacement(int playerId)
	{
		if (!RemovePending(playerId))
			return;

		m_iFailedCount++;
		SetFailureReason("unexpected_replacement_before_retire_confirmation");
	}

	void FailInfrastructure(string reason)
	{
		if (m_eStatus != MS_ETransitionRetireBarrierStatus.PENDING)
			return;

		m_iFailedCount++;
		SetFailureReason(reason);
	}

	void ForceFail(string reason)
	{
		if (m_eStatus == MS_ETransitionRetireBarrierStatus.SUCCEEDED)
			return;
		if (m_eStatus == MS_ETransitionRetireBarrierStatus.INACTIVE)
			m_eStatus = MS_ETransitionRetireBarrierStatus.PENDING;
		if (m_iFailedCount <= 0)
			m_iFailedCount = Math.Max(m_sPendingPlayerIds.Count(), 1);
		SetFailureReason(reason);
		m_eStatus = MS_ETransitionRetireBarrierStatus.FAILED;
	}

	MS_ETransitionRetireBarrierStatus Evaluate(int nowMs)
	{
		if (m_eStatus != MS_ETransitionRetireBarrierStatus.PENDING)
			return m_eStatus;
		if (!m_bIssuanceComplete)
			return m_eStatus;

		if (m_iFailedCount > 0)
		{
			m_eStatus = MS_ETransitionRetireBarrierStatus.FAILED;
			return m_eStatus;
		}
		if (m_sPendingPlayerIds.Count() == 0)
		{
			m_eStatus = MS_ETransitionRetireBarrierStatus.SUCCEEDED;
			return m_eStatus;
		}
		if (m_iDeadlineAtMs > 0 && nowMs >= m_iDeadlineAtMs)
		{
			m_iFailedCount += m_sPendingPlayerIds.Count();
			SetFailureReason("transition_retire_confirmation_timeout");
			m_eStatus = MS_ETransitionRetireBarrierStatus.FAILED;
		}

		return m_eStatus;
	}

	void GetPendingPlayerIds(notnull array<int> outPlayerIds)
	{
		outPlayerIds.Clear();
		foreach (int playerId : m_sPendingPlayerIds)
			outPlayerIds.Insert(playerId);
	}

	MS_ETransitionRetireBarrierStatus GetStatus()
	{
		return m_eStatus;
	}

	int GetMatchSequence()
	{
		return m_iMatchSequence;
	}

	int GetConnectedCount()
	{
		return m_iConnectedCount;
	}

	int GetKilledCount()
	{
		return m_iKilledCount;
	}

	int GetAlreadyDeadCount()
	{
		return m_iAlreadyDeadCount;
	}

	int GetBodylessCount()
	{
		return m_iBodylessCount;
	}

	int GetDisconnectedCount()
	{
		return m_iDisconnectedCount;
	}

	int GetFailedCount()
	{
		return m_iFailedCount;
	}

	int GetPendingCount()
	{
		return m_sPendingPlayerIds.Count();
	}

	bool IsPending(int playerId)
	{
		return m_eStatus == MS_ETransitionRetireBarrierStatus.PENDING
			&& m_sPendingPlayerIds.Contains(playerId);
	}

	string GetContext()
	{
		return m_sContext;
	}

	string GetBarrierEvent()
	{
		return m_sBarrierEvent;
	}

	string GetFailureReason()
	{
		return m_sFailureReason;
	}

	string BuildDetails()
	{
		return string.Format(
			"connected=%1 killed=%2 alreadyDead=%3 bodyless=%4 disconnected=%5 pending=%6 failed=%7 reason=%8",
			m_iConnectedCount,
			m_iKilledCount,
			m_iAlreadyDeadCount,
			m_iBodylessCount,
			m_iDisconnectedCount,
			m_sPendingPlayerIds.Count(),
			m_iFailedCount,
			m_sFailureReason
		);
	}

	protected bool RemovePending(int playerId)
	{
		if (m_eStatus != MS_ETransitionRetireBarrierStatus.PENDING
			|| !m_sPendingPlayerIds.Contains(playerId))
		{
			return false;
		}

		m_sPendingPlayerIds.RemoveItem(playerId);
		return true;
	}

	protected void SetFailureReason(string reason)
	{
		if (m_sFailureReason.IsEmpty())
			m_sFailureReason = reason;
	}
}
