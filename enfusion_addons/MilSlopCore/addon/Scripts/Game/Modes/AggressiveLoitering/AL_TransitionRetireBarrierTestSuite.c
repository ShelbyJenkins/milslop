// World-free regression coverage for the asynchronous lethal-transition gate.

class AL_TransitionRetireBarrierTestState
{
	int m_iPassed;
	int m_iFailed;

	void Check(bool condition, string caseName)
	{
		if (condition)
		{
			m_iPassed++;
			return;
		}

		m_iFailed++;
		PrintFormat(
			"AL_TRANSITION_KILL_BARRIER_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}

class AL_TransitionRetireBarrierTestSuite
{
	static bool RunAll()
	{
		AL_TransitionRetireBarrierTestState state =
			new AL_TransitionRetireBarrierTestState();
		TestIssuanceMustBeSealed(state);
		TestWaitsForConfirmation(state);
		TestTerminalPlayerStatesComplete(state);
		TestIssuanceFailureFails(state);
		TestUnexpectedReplacementFails(state);
		TestTimeoutIsBounded(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"AL_TRANSITION_KILL_BARRIER_TEST event=complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	protected static void TestIssuanceMustBeSealed(
		AL_TransitionRetireBarrierTestState state)
	{
		MS_TransitionRetireBarrier barrier = MakeBarrier(1);
		barrier.AddPending(10);
		barrier.ConfirmKilled(10);
		state.Check(
			barrier.Evaluate(100) == MS_ETransitionRetireBarrierStatus.PENDING,
			"synchronous callbacks cannot close an unsealed issuance batch"
		);
		barrier.SealIssuance();
		state.Check(
			barrier.Evaluate(101) == MS_ETransitionRetireBarrierStatus.SUCCEEDED,
			"a confirmed batch completes after issuance is sealed"
		);
	}

	protected static void TestWaitsForConfirmation(
		AL_TransitionRetireBarrierTestState state)
	{
		MS_TransitionRetireBarrier barrier = MakeBarrier(2);
		barrier.AddPending(11);
		barrier.AddPending(12);
		barrier.SealIssuance();
		state.Check(
			barrier.Evaluate(100) == MS_ETransitionRetireBarrierStatus.PENDING,
			"lethal commands remain pending before authoritative confirmation"
		);
		barrier.ConfirmKilled(11);
		state.Check(
			barrier.Evaluate(101) == MS_ETransitionRetireBarrierStatus.PENDING,
			"one confirmation does not release a multi-player barrier"
		);
		barrier.ConfirmKilled(12);
		state.Check(
			barrier.Evaluate(102) == MS_ETransitionRetireBarrierStatus.SUCCEEDED
				&& barrier.GetKilledCount() == 2,
			"all authoritative confirmations release the barrier"
		);
	}

	protected static void TestTerminalPlayerStatesComplete(
		AL_TransitionRetireBarrierTestState state)
	{
		MS_TransitionRetireBarrier barrier = MakeBarrier(4);
		barrier.MarkAlreadyDead();
		barrier.MarkInitiallyBodyless();
		barrier.AddPending(21);
		barrier.AddPending(22);
		barrier.ConfirmBodyless(21);
		barrier.ConfirmDisconnected(22);
		barrier.SealIssuance();
		state.Check(
			barrier.Evaluate(103) == MS_ETransitionRetireBarrierStatus.SUCCEEDED
				&& barrier.GetAlreadyDeadCount() == 1
				&& barrier.GetBodylessCount() == 2
				&& barrier.GetDisconnectedCount() == 1,
			"dead bodyless and disconnected players are terminal"
		);
	}

	protected static void TestIssuanceFailureFails(
		AL_TransitionRetireBarrierTestState state)
	{
		MS_TransitionRetireBarrier barrier = MakeBarrier(1);
		barrier.MarkIssuanceFailed(31, "no_authority_hit_zone");
		barrier.SealIssuance();
		state.Check(
			barrier.Evaluate(104) == MS_ETransitionRetireBarrierStatus.FAILED
				&& barrier.GetFailureReason() == "no_authority_hit_zone",
			"a lethal-command issuance failure fails the barrier"
		);
	}

	protected static void TestUnexpectedReplacementFails(
		AL_TransitionRetireBarrierTestState state)
	{
		MS_TransitionRetireBarrier barrier = MakeBarrier(1);
		barrier.AddPending(41);
		barrier.MarkUnexpectedReplacement(41);
		barrier.SealIssuance();
		state.Check(
			barrier.Evaluate(105) == MS_ETransitionRetireBarrierStatus.FAILED
				&& barrier.GetPendingCount() == 0,
			"a replacement cannot bypass kill confirmation"
		);
	}

	protected static void TestTimeoutIsBounded(
		AL_TransitionRetireBarrierTestState state)
	{
		MS_TransitionRetireBarrier barrier = MakeBarrier(1);
		barrier.AddPending(51);
		barrier.SealIssuance();
		state.Check(
			barrier.Evaluate(5099) == MS_ETransitionRetireBarrierStatus.PENDING
				&& barrier.Evaluate(5100)
					== MS_ETransitionRetireBarrierStatus.FAILED
				&& barrier.GetFailureReason()
					== "transition_retire_confirmation_timeout",
			"an unconfirmed kill fails at the bounded deadline"
		);
	}

	protected static MS_TransitionRetireBarrier MakeBarrier(int connectedCount)
	{
		MS_TransitionRetireBarrier barrier = new MS_TransitionRetireBarrier();
		barrier.Begin(
			7,
			100,
			5000,
			connectedCount,
			"test_transition",
			"test_kill_barrier"
		);
		return barrier;
	}
}
