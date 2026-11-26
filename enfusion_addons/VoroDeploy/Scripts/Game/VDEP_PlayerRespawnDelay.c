class VDEP_PlayerRespawnDelaySnapshot
{
	int m_iPlayerId;
	int m_iGeneration;
	string m_sContext;
	int m_iDurationMs;
	int m_iStartedAtMs;
	int m_iDeadlineMs;

	VDEP_PlayerRespawnDelaySnapshot CreateCopy()
	{
		VDEP_PlayerRespawnDelaySnapshot copy =
			new VDEP_PlayerRespawnDelaySnapshot();
		copy.m_iPlayerId = m_iPlayerId;
		copy.m_iGeneration = m_iGeneration;
		copy.m_sContext = m_sContext;
		copy.m_iDurationMs = m_iDurationMs;
		copy.m_iStartedAtMs = m_iStartedAtMs;
		copy.m_iDeadlineMs = m_iDeadlineMs;
		return copy;
	}
}

class VDEP_PlayerRespawnDelayListener
{
	void OnRespawnDelayElapsed(int playerId, int generation)
	{
	}
}

class VDEP_PlayerRespawnDelayRecord
{
	ref VDEP_PlayerRespawnDelaySnapshot m_Snapshot;
	ref VDEP_PlayerRespawnDelayListener m_Listener;
}

// Optional, server-authoritative pacing primitive. It intentionally runs before
// a consumer invokes DoSpawn_S, so a gameplay delay does not reserve a body,
// engine request lock, VoroDeploy request, or spawn anchor.
class VDEP_PlayerRespawnDelayController
{
	protected ref map<int, ref VDEP_PlayerRespawnDelayRecord> m_mRecords =
		new map<int, ref VDEP_PlayerRespawnDelayRecord>();
	protected int m_iNextGeneration;
	protected bool m_bDiagnostics;

	void VDEP_PlayerRespawnDelayController()
	{
		m_bDiagnostics = System.IsCLIParam("vdepPlayerSpawn");
	}

	int BeginOrReuse(
		int playerId,
		string context,
		int durationMs,
		VDEP_PlayerRespawnDelayListener listener)
	{
		VDEP_PlayerRespawnDelayRecord existing;
		if (m_mRecords.Find(playerId, existing) && existing
			&& existing.m_Snapshot)
		{
			Log("reused", existing.m_Snapshot, "duplicate_lifecycle_event");
			return existing.m_Snapshot.m_iGeneration;
		}

		if (playerId <= 0 || durationMs <= 0 || !listener)
			return 0;

		m_iNextGeneration++;
		if (m_iNextGeneration <= 0)
			m_iNextGeneration = 1;

		int nowMs = GetAuthoritativeTimeMs();
		VDEP_PlayerRespawnDelaySnapshot snapshot =
			new VDEP_PlayerRespawnDelaySnapshot();
		snapshot.m_iPlayerId = playerId;
		snapshot.m_iGeneration = m_iNextGeneration;
		snapshot.m_sContext = context;
		snapshot.m_iDurationMs = durationMs;
		snapshot.m_iStartedAtMs = nowMs;
		snapshot.m_iDeadlineMs = nowMs + durationMs;

		VDEP_PlayerRespawnDelayRecord record =
			new VDEP_PlayerRespawnDelayRecord();
		record.m_Snapshot = snapshot;
		record.m_Listener = listener;
		m_mRecords.Set(playerId, record);
		Log("began", snapshot, "scheduled");

		if (GetGame())
		{
			GetGame().GetCallqueue().CallLater(
				OnScheduledElapsed,
				durationMs,
				false,
				playerId,
				snapshot.m_iGeneration
			);
		}
		return snapshot.m_iGeneration;
	}

	bool IsPending(int playerId)
	{
		return m_mRecords.Contains(playerId);
	}

	bool IsPendingGeneration(int playerId, int generation)
	{
		VDEP_PlayerRespawnDelayRecord record;
		return m_mRecords.Find(playerId, record) && record
			&& record.m_Snapshot
			&& record.m_Snapshot.m_iGeneration == generation;
	}

	VDEP_PlayerRespawnDelaySnapshot GetSnapshot(int playerId)
	{
		VDEP_PlayerRespawnDelayRecord record;
		if (!m_mRecords.Find(playerId, record) || !record
			|| !record.m_Snapshot)
		{
			return null;
		}
		return record.m_Snapshot.CreateCopy();
	}

	bool ReleaseNow(int playerId, string reason)
	{
		VDEP_PlayerRespawnDelayRecord record;
		if (!m_mRecords.Find(playerId, record) || !record
			|| !record.m_Snapshot)
		{
			return false;
		}

		m_mRecords.Remove(playerId);
		Log("released", record.m_Snapshot, reason);
		if (record.m_Listener)
		{
			record.m_Listener.OnRespawnDelayElapsed(
				playerId,
				record.m_Snapshot.m_iGeneration
			);
		}
		ReschedulePendingCallbacks();
		return true;
	}

	bool Cancel(int playerId, string reason)
	{
		VDEP_PlayerRespawnDelayRecord record;
		if (!m_mRecords.Find(playerId, record) || !record)
			return false;
		m_mRecords.Remove(playerId);
		Log("cancelled", record.m_Snapshot, reason);
		ReschedulePendingCallbacks();
		return true;
	}

	void CancelAll(string reason)
	{
		array<int> playerIds = {};
		foreach (int playerId, VDEP_PlayerRespawnDelayRecord record : m_mRecords)
			playerIds.Insert(playerId);
		foreach (int pendingPlayerId : playerIds)
		{
			VDEP_PlayerRespawnDelayRecord pendingRecord;
			if (!m_mRecords.Find(pendingPlayerId, pendingRecord))
				continue;
			m_mRecords.Remove(pendingPlayerId);
			Log("cancelled", pendingRecord.m_Snapshot, reason);
		}
		ReschedulePendingCallbacks();
	}

	// Public for deterministic contract tests. Runtime callers use the scheduled
	// callback, which delegates through this generation check.
	bool CompleteGeneration(int playerId, int generation, string reason)
	{
		VDEP_PlayerRespawnDelayRecord record;
		if (!m_mRecords.Find(playerId, record) || !record
			|| !record.m_Snapshot
			|| record.m_Snapshot.m_iGeneration != generation)
		{
			if (m_bDiagnostics)
			{
				PrintFormat(
					"VDEP_RESPAWN_DELAY event=stale_callback playerId=%1 generation=%2 reason=%3",
					playerId,
					generation,
					reason,
					level: LogLevel.DEBUG
				);
			}
			return false;
		}

		m_mRecords.Remove(playerId);
		Log("elapsed", record.m_Snapshot, reason);
		if (record.m_Listener)
		{
			record.m_Listener.OnRespawnDelayElapsed(
				playerId,
				generation
			);
		}
		ReschedulePendingCallbacks();
		return true;
	}

	protected void OnScheduledElapsed(int playerId, int generation)
	{
		CompleteGeneration(playerId, generation, "deadline");
	}

	protected void ReschedulePendingCallbacks()
	{
		if (!GetGame())
			return;

		GetGame().GetCallqueue().Remove(OnScheduledElapsed);
		int nowMs = GetAuthoritativeTimeMs();
		foreach (int playerId, VDEP_PlayerRespawnDelayRecord record : m_mRecords)
		{
			if (!record || !record.m_Snapshot)
				continue;
			int remainingMs = Math.Max(
				record.m_Snapshot.m_iDeadlineMs - nowMs,
				1
			);
			GetGame().GetCallqueue().CallLater(
				OnScheduledElapsed,
				remainingMs,
				false,
				playerId,
				record.m_Snapshot.m_iGeneration
			);
		}
	}

	protected int GetAuthoritativeTimeMs()
	{
		if (GetGame() && GetGame().GetWorld())
			return GetGame().GetWorld().GetWorldTime();
		return System.GetTickCount();
	}

	protected void Log(
		string eventName,
		VDEP_PlayerRespawnDelaySnapshot snapshot,
		string reason)
	{
		if (!m_bDiagnostics || !snapshot)
			return;
		PrintFormat(
			"VDEP_RESPAWN_DELAY event=%1 playerId=%2 generation=%3 context=%4 durationMs=%5 deadlineMs=%6 reason=%7",
			eventName,
			snapshot.m_iPlayerId,
			snapshot.m_iGeneration,
			snapshot.m_sContext,
			snapshot.m_iDurationMs,
			snapshot.m_iDeadlineMs,
			reason,
			level: LogLevel.DEBUG
		);
	}
}
