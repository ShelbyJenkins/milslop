enum MS_EScenarioReloadPolicy
{
	DISABLED,
	CYCLE,
	MATCH_COUNT
}

[BaseContainerProps()]
class MS_HostPolicy : JsonApiStruct
{
	[Attribute("30000", UIWidgets.EditBox, "Maximum preparation time in milliseconds.", "1 600000 100", category: "Mil Slop/Host")]
	int m_iPrepareTimeoutMs;

	[Attribute("10000", UIWidgets.EditBox, "Maximum time for warmup retirement, peer cleanup, combat construction and mode start in milliseconds.", "1 600000 100", category: "Mil Slop/Host")]
	int m_iStartTimeoutMs;

	[Attribute("10000", UIWidgets.EditBox, "Result presentation interval in milliseconds.", "0 600000 100", category: "Mil Slop/Host")]
	int m_iCompleteDurationMs;

	[Attribute("15000", UIWidgets.EditBox, "Maximum teardown time in milliseconds.", "1 600000 100", category: "Mil Slop/Host")]
	int m_iTeardownTimeoutMs;

	[Attribute("16", UIWidgets.EditBox, "Recent playlist selections retained for cooldown decisions.", "1 256 1", category: "Mil Slop/Host")]
	int m_iSelectionHistoryLimit;

	bool m_bShufflePlaylist = true;
	MS_EScenarioReloadPolicy m_eScenarioReloadPolicy;
	int m_iScenarioReloadMatches = 10;
	bool m_bHealthLoggingEnabled;
	int m_iHealthLogIntervalSeconds = 10;

	// World-wide match environment. A null or inheriting axis leaves that
	// axis alone for every entry that does not override it.
	[Attribute("", UIWidgets.Object, "World-wide time of day and weather applied when a playlist entry inherits.", category: "Mil Slop/Host")]
	ref MS_MatchEnvironmentSpec m_DefaultEnvironment;

	// Optional for generic Core consumers. Concrete Mil Slop worlds author
	// one policy and Core applies it once for the loaded host.
	ref MS_GarbagePolicy m_Garbage;

	void MS_HostPolicy()
	{
		RegV("m_iPrepareTimeoutMs");
		RegV("m_iStartTimeoutMs");
		RegV("m_iCompleteDurationMs");
		RegV("m_iTeardownTimeoutMs");
		RegV("m_iSelectionHistoryLimit");
		RegV("m_bShufflePlaylist");
		RegV("m_eScenarioReloadPolicy");
		RegV("m_iScenarioReloadMatches");
		RegV("m_bHealthLoggingEnabled");
		RegV("m_iHealthLogIntervalSeconds");
		RegV("m_DefaultEnvironment");
		RegV("m_Garbage");
	}

	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_bHealthLoggingEnabled && (m_iHealthLogIntervalSeconds < 1 || m_iHealthLogIntervalSeconds > 3600))
		{
			rejectionReason = "health log interval must be between 1 and 3600 seconds";
			return false;
		}
		if (m_eScenarioReloadPolicy < MS_EScenarioReloadPolicy.DISABLED
			|| m_eScenarioReloadPolicy > MS_EScenarioReloadPolicy.MATCH_COUNT
			|| (m_eScenarioReloadPolicy == MS_EScenarioReloadPolicy.MATCH_COUNT && m_iScenarioReloadMatches < 1))
		{
			rejectionReason = "scenario reload requires a valid policy and a positive match count";
			return false;
		}
		if (m_iPrepareTimeoutMs <= 0
			|| m_iStartTimeoutMs <= 0
			|| m_iCompleteDurationMs < 0
			|| m_iTeardownTimeoutMs <= 0
			|| m_iSelectionHistoryLimit <= 0)
		{
			rejectionReason = "host policy contains an invalid duration or history limit";
			return false;
		}

		if (m_DefaultEnvironment
			&& !m_DefaultEnvironment.IsValid(rejectionReason))
		{
			return false;
		}

		if (m_Garbage && !m_Garbage.IsValid(rejectionReason))
			return false;

		return true;
	}
}

class MS_HostStateMachine
{
	protected MS_EHostPhase m_ePhase = MS_EHostPhase.LOBBY;
	protected WorldTimestamp m_PhaseEnteredAt;
	protected WorldTimestamp m_PhaseDeadline;

	MS_EHostPhase GetPhase()
	{
		return m_ePhase;
	}

	WorldTimestamp GetPhaseEnteredAt()
	{
		return m_PhaseEnteredAt;
	}

	WorldTimestamp GetPhaseDeadline()
	{
		return m_PhaseDeadline;
	}

	bool IsTimedOut(WorldTimestamp now)
	{
		return m_PhaseDeadline.Greater(m_PhaseEnteredAt) && now.GreaterEqual(m_PhaseDeadline);
	}

	void ExtendDeadline(int extensionMs)
	{
		if (extensionMs > 0 && m_PhaseDeadline.Greater(m_PhaseEnteredAt))
			m_PhaseDeadline = m_PhaseDeadline.PlusMilliseconds(extensionMs);
	}

	bool TryTransition(
		MS_EHostPhase nextPhase,
		WorldTimestamp now,
		int durationMs,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!IsTransitionAllowed(m_ePhase, nextPhase))
		{
			rejectionReason = string.Format(
				"invalid host transition %1 -> %2",
				m_ePhase,
				nextPhase
			);
			return false;
		}

		m_ePhase = nextPhase;
		m_PhaseEnteredAt = now;
		m_PhaseDeadline = null;
		if (durationMs > 0)
			m_PhaseDeadline = now.PlusMilliseconds(durationMs);
		return true;
	}

	static bool IsTransitionAllowed(
		MS_EHostPhase currentPhase,
		MS_EHostPhase nextPhase)
	{
		switch (currentPhase)
		{
			case MS_EHostPhase.LOBBY:
				return nextPhase == MS_EHostPhase.SELECTING;

			case MS_EHostPhase.SELECTING:
				return nextPhase == MS_EHostPhase.PREPARING
					|| nextPhase == MS_EHostPhase.TEARDOWN
					|| nextPhase == MS_EHostPhase.LOBBY;

			case MS_EHostPhase.PREPARING:
				return nextPhase == MS_EHostPhase.STARTING
					|| nextPhase == MS_EHostPhase.TEARDOWN;

			case MS_EHostPhase.STARTING:
				return nextPhase == MS_EHostPhase.LIVE
					|| nextPhase == MS_EHostPhase.TEARDOWN;

			case MS_EHostPhase.LIVE:
				return nextPhase == MS_EHostPhase.COMPLETE
					|| nextPhase == MS_EHostPhase.TEARDOWN;

			case MS_EHostPhase.COMPLETE:
				return nextPhase == MS_EHostPhase.TEARDOWN;

			case MS_EHostPhase.TEARDOWN:
				return nextPhase == MS_EHostPhase.SELECTING
					|| nextPhase == MS_EHostPhase.LOBBY;
		}

		return false;
	}
}
