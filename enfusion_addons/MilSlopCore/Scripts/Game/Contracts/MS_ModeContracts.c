// A mode module implements one match instance. Its factory is the mode the
// selected matchup plays.

class MS_ModeModule
{
	MS_EOperationStatus BeginPrepare(
		MS_MatchContext context,
		out string failureReason)
	{
		failureReason = "mode did not implement BeginPrepare";
		return MS_EOperationStatus.FAILED;
	}

	MS_EOperationStatus PollPrepare(out string failureReason)
	{
		failureReason = "mode did not implement PollPrepare";
		return MS_EOperationStatus.FAILED;
	}

	// Called only after shared warm-up retirement and disposal. BeginPrepare
	// configures gameplay; BeginStart follows arena content construction.

	MS_EOperationStatus BeginStart(out string failureReason)
	{
		failureReason = "mode did not implement BeginStart";
		return MS_EOperationStatus.FAILED;
	}

	MS_EOperationStatus PollStart(out string failureReason)
	{
		failureReason = "mode did not implement PollStart";
		return MS_EOperationStatus.FAILED;
	}

	// The host calls these around the live match: once the start has succeeded,
	// before each PollMatch, and once PollMatch has returned the result.
	bool GoLive(out string failureReason)
	{
		failureReason = "";
		return true;
	}

	bool CheckLive(out string failureReason)
	{
		failureReason = "";
		return true;
	}

	void EndLive()
	{
	}

	MS_EOperationStatus PollMatch(
		out MS_MatchResult result,
		out string failureReason)
	{
		result = null;
		failureReason = "mode did not implement PollMatch";
		return MS_EOperationStatus.FAILED;
	}

	// Polled while the results show. People can still see the match, so
	// nothing in it stops until teardown; only scoring and new spawns end.
	void PollResults()
	{
	}

	// Stop producers here without deleting actors. The host releases vehicle
	// occupants and retires players before polling mode-owned cleanup.
	MS_EOperationStatus BeginTeardown(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	MS_EOperationStatus PollTeardown(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	void ForceTeardown()
	{
	}

	MS_ModeJoinInProgressState BuildJoinInProgressState()
	{
		return new MS_ModeJoinInProgressState();
	}
}

class MS_ModeFactory
{
	MS_ModeModule CreateMode(MS_MatchContext context)
	{
		return null;
	}
}
