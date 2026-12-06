// Runtime match data intentionally avoids concrete scoring models. Modes can
// publish stable string keys and numeric metrics without teaching Core what a
// kill, lap, capture, or objective is.

class MS_StateValue : JsonApiStruct
{
	string m_sKey;
	string m_sValue;

	void MS_StateValue()
	{
		RegV("m_sKey");
		RegV("m_sValue");
	}

	static MS_StateValue Create(string key, string value)
	{
		MS_StateValue stateValue = new MS_StateValue();
		stateValue.m_sKey = key;
		stateValue.m_sValue = value;
		return stateValue;
	}

	MS_StateValue CreateRuntimeCopy()
	{
		return Create(m_sKey, m_sValue);
	}
}

class MS_ModeJoinInProgressState : JsonApiStruct
{
	ref array<ref MS_StateValue> m_aValues = {};

	void MS_ModeJoinInProgressState()
	{
		RegV("m_aValues");
	}

	void Set(string key, string value)
	{
		if (key.IsEmpty())
			return;

		foreach (MS_StateValue stateValue : m_aValues)
		{
			if (stateValue && stateValue.m_sKey == key)
			{
				stateValue.m_sValue = value;
				return;
			}
		}

		m_aValues.Insert(MS_StateValue.Create(key, value));
	}

	string Get(string key)
	{
		foreach (MS_StateValue stateValue : m_aValues)
		{
			if (stateValue && stateValue.m_sKey == key)
				return stateValue.m_sValue;
		}

		return "";
	}

	MS_ModeJoinInProgressState CreateRuntimeCopy()
	{
		MS_ModeJoinInProgressState copy = new MS_ModeJoinInProgressState();
		foreach (MS_StateValue stateValue : m_aValues)
		{
			if (stateValue)
				copy.m_aValues.Insert(stateValue.CreateRuntimeCopy());
		}
		return copy;
	}
}

class MS_ResultMetric : JsonApiStruct
{
	string m_sSubjectId;
	string m_sMetricId;
	float m_fValue;

	void MS_ResultMetric()
	{
		RegV("m_sSubjectId");
		RegV("m_sMetricId");
		RegV("m_fValue");
	}

	static MS_ResultMetric Create(
		string subjectId,
		string metricId,
		float value)
	{
		MS_ResultMetric metric = new MS_ResultMetric();
		metric.m_sSubjectId = subjectId;
		metric.m_sMetricId = metricId;
		metric.m_fValue = value;
		return metric;
	}

	MS_ResultMetric CreateRuntimeCopy()
	{
		return Create(m_sSubjectId, m_sMetricId, m_fValue);
	}
}

class MS_MatchResult : JsonApiStruct
{
	int m_iMatchSequence;
	int m_iGeneration;
	string m_sPlaylistEntryId;
	string m_sWorldId;
	string m_sArenaId;
	string m_sModeId;
	string m_sRulesetId;
	MS_EMatchCompletionReason m_eCompletionReason;
	ref array<string> m_aWinnerIds = {};
	ref array<ref MS_ResultMetric> m_aMetrics = {};
	ref array<ref MS_StateValue> m_aSummaryValues = {};

	void MS_MatchResult()
	{
		RegV("m_iMatchSequence");
		RegV("m_iGeneration");
		RegV("m_sPlaylistEntryId");
		RegV("m_sWorldId");
		RegV("m_sArenaId");
		RegV("m_sModeId");
		RegV("m_sRulesetId");
		RegV("m_eCompletionReason");
		RegV("m_aWinnerIds");
		RegV("m_aMetrics");
		RegV("m_aSummaryValues");
	}

	bool IsFor(MS_MatchContext context, out string rejectionReason)
	{
		rejectionReason = "";
		if (!context)
		{
			rejectionReason = "match context is missing";
			return false;
		}

		if (m_iMatchSequence != context.m_iMatchSequence
			|| m_iGeneration != context.m_iGeneration
			|| m_sPlaylistEntryId != context.m_sPlaylistEntryId
			|| m_sWorldId != context.m_sWorldId
			|| m_sArenaId != context.m_sArenaId
			|| m_sModeId != context.m_sModeId
			|| m_sRulesetId != context.m_sRulesetId)
		{
			rejectionReason = "match result identity does not match its context";
			return false;
		}

		return true;
	}

	MS_MatchResult CreateRuntimeCopy()
	{
		MS_MatchResult copy = new MS_MatchResult();
		copy.m_iMatchSequence = m_iMatchSequence;
		copy.m_iGeneration = m_iGeneration;
		copy.m_sPlaylistEntryId = m_sPlaylistEntryId;
		copy.m_sWorldId = m_sWorldId;
		copy.m_sArenaId = m_sArenaId;
		copy.m_sModeId = m_sModeId;
		copy.m_sRulesetId = m_sRulesetId;
		copy.m_eCompletionReason = m_eCompletionReason;
		foreach (string winnerId : m_aWinnerIds)
			copy.m_aWinnerIds.Insert(winnerId);
		foreach (MS_ResultMetric metric : m_aMetrics)
		{
			if (metric)
				copy.m_aMetrics.Insert(metric.CreateRuntimeCopy());
		}
		foreach (MS_StateValue summaryValue : m_aSummaryValues)
		{
			if (summaryValue)
				copy.m_aSummaryValues.Insert(summaryValue.CreateRuntimeCopy());
		}
		return copy;
	}
}

class MS_MatchContext
{
	int m_iMatchSequence;
	int m_iGeneration;
	int m_iSelectedPlayerCount;
	int m_iMaximumPlayers;
	WorldTimestamp m_CreatedAt;
	int m_iCompleteDurationMs;
	string m_sPlaylistEntryId;
	string m_sWorldId;
	string m_sArenaId;
	string m_sModeId;
	string m_sRulesetId;
	// Time of day and weather this match resolved to, already reduced from
	// the world default and the selected entry's optional overrides. The
	// world assembly applies them; Core never touches the engine.
	ref MS_ResolvedMatchEnvironment m_Environment;
	// Installed by the world binding; prepared only after warm-up retirement.
	ref MS_GameplayEnvironment m_GameplayEnvironment;
	// Available before arena activation. These are logical organization, never
	// physical parents for characters or vehicles. Null in world-free fixtures.
	IEntity m_MatchRoot;
	IEntity m_ArenaLayer;
	IEntity m_WarmupLayer;
	IEntity m_ActorsLayer;
	ref MS_MatchEntityRegistry m_Entities;
	// Closed and disposed before combat construction. It is never reused for
	// combat actors, even when both stages occupy the same world coordinates.
	ref MS_MatchEntityRegistry m_WarmupEntities;
}

class MS_HostSnapshot : JsonApiStruct
{
	MS_EHostPhase m_ePhase;
	int m_iMatchSequence;
	int m_iGeneration;
	// Keep the serialized millisecond field names for snapshot readers.
	float m_iPhaseEnteredAtMs;
	float m_iPhaseDeadlineAtMs;
	string m_sPlaylistEntryId;
	string m_sWorldId;
	string m_sArenaId;
	string m_sModeId;
	string m_sRulesetId;
	bool m_bCooldownRelaxed;
	MS_EHostFailure m_eLastFailure;
	string m_sLastFailureReason;
	ref MS_MatchResult m_Result;
	ref MS_ModeJoinInProgressState m_ModeState;

	void MS_HostSnapshot()
	{
		RegV("m_ePhase");
		RegV("m_iMatchSequence");
		RegV("m_iGeneration");
		RegV("m_iPhaseEnteredAtMs");
		RegV("m_iPhaseDeadlineAtMs");
		RegV("m_sPlaylistEntryId");
		RegV("m_sWorldId");
		RegV("m_sArenaId");
		RegV("m_sModeId");
		RegV("m_sRulesetId");
		RegV("m_bCooldownRelaxed");
		RegV("m_eLastFailure");
		RegV("m_sLastFailureReason");
		RegV("m_Result");
		RegV("m_ModeState");
	}

	MS_HostSnapshot CreateRuntimeCopy()
	{
		MS_HostSnapshot copy = new MS_HostSnapshot();
		copy.m_ePhase = m_ePhase;
		copy.m_iMatchSequence = m_iMatchSequence;
		copy.m_iGeneration = m_iGeneration;
		copy.m_iPhaseEnteredAtMs = m_iPhaseEnteredAtMs;
		copy.m_iPhaseDeadlineAtMs = m_iPhaseDeadlineAtMs;
		copy.m_sPlaylistEntryId = m_sPlaylistEntryId;
		copy.m_sWorldId = m_sWorldId;
		copy.m_sArenaId = m_sArenaId;
		copy.m_sModeId = m_sModeId;
		copy.m_sRulesetId = m_sRulesetId;
		copy.m_bCooldownRelaxed = m_bCooldownRelaxed;
		copy.m_eLastFailure = m_eLastFailure;
		copy.m_sLastFailureReason = m_sLastFailureReason;
		if (m_Result)
			copy.m_Result = m_Result.CreateRuntimeCopy();
		if (m_ModeState)
			copy.m_ModeState = m_ModeState.CreateRuntimeCopy();
		return copy;
	}
}
