// World-free deterministic fixtures for the Core contracts and host model.
// MS_CoreTestRunnerComponent runs these; call RunAll() directly from a
// Workbench script or a command-line harness that loads the Game script
// module.

class MS_CoreTestState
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
			"MS_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}

class MS_TestModeBehavior
{
	bool m_bFailPrepare;
	bool m_bFailStart;
	bool m_bFailLive;
	bool m_bTeardownNeverCompletes;
	int m_iPreparePollsBeforeReady;
	int m_iStartPollsBeforeLive;
	int m_iLivePollsBeforeComplete;
	int m_iTeardownPollsBeforeDone;
	int m_iCreatedModes;
	int m_iForcedTeardowns;
}

class MS_TestArenaBinding : MS_ArenaBinding
{
	bool m_bFailActivation;
	bool m_bFailDeactivation;
	int m_iActivations;
	int m_iDeactivations;
	int m_iForcedDeactivations;
	// A world assembly reads the resolved match environment from the context
	// it is activated with; the fixture keeps the last one for assertions.
	ref MS_ResolvedMatchEnvironment m_ActivatedEnvironment;

	override bool Activate(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		if (!context)
		{
			failureReason = "fixture context is missing";
			return false;
		}
		m_ActivatedEnvironment = context.m_Environment;
		m_iActivations++;
		if (m_bFailActivation)
		{
			failureReason = "fixture arena activation failure";
			return false;
		}
		return true;
	}

	override bool Deactivate(out string failureReason)
	{
		failureReason = "";
		m_iDeactivations++;
		if (m_bFailDeactivation)
		{
			failureReason = "fixture arena deactivation failure";
			return false;
		}
		return true;
	}

	override void ForceDeactivate()
	{
		m_iForcedDeactivations++;
	}
}

// Replaces the nondeterministic inputs in environment resolution so a random
// time window resolves to a known value.
class MS_TestMatchEnvironmentRandomSource : MS_MatchEnvironmentRandomSource
{
	int m_iOffset;
	int m_iRequestedSpan = -1;
	int m_iMinuteCalls;

	void MS_TestMatchEnvironmentRandomSource(int offset)
	{
		m_iOffset = offset;
	}

	override int NextMinuteOffset(int spanMinutes)
	{
		m_iRequestedSpan = spanMinutes;
		m_iMinuteCalls++;
		return m_iOffset;
	}
}

class MS_TestModeModule : MS_ModeModule
{
	protected ref MS_TestModeBehavior m_Behavior;
	protected ref MS_MatchContext m_Context;
	protected int m_iPreparePolls;
	protected int m_iStartPolls;
	protected int m_iLivePolls;
	protected int m_iTeardownPolls;

	void MS_TestModeModule(MS_TestModeBehavior behavior)
	{
		m_Behavior = behavior;
	}

	override MS_EOperationStatus BeginPrepare(
		MS_MatchContext context,
		out string failureReason)
	{
		m_Context = context;
		failureReason = "";
		if (m_Behavior.m_bFailPrepare)
		{
			failureReason = "fixture prepare failure";
			return MS_EOperationStatus.FAILED;
		}

		if (m_Behavior.m_iPreparePollsBeforeReady > 0)
			return MS_EOperationStatus.PENDING;
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollPrepare(out string failureReason)
	{
		failureReason = "";
		m_iPreparePolls++;
		if (m_iPreparePolls < m_Behavior.m_iPreparePollsBeforeReady)
			return MS_EOperationStatus.PENDING;
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		failureReason = "";
		if (m_Behavior.m_bFailStart)
		{
			failureReason = "fixture start failure";
			return MS_EOperationStatus.FAILED;
		}

		if (m_Behavior.m_iStartPollsBeforeLive > 0)
			return MS_EOperationStatus.PENDING;
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollStart(out string failureReason)
	{
		failureReason = "";
		m_iStartPolls++;
		if (m_iStartPolls < m_Behavior.m_iStartPollsBeforeLive)
			return MS_EOperationStatus.PENDING;
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollMatch(
		out MS_MatchResult result,
		out string failureReason)
	{
		result = null;
		failureReason = "";
		if (m_Behavior.m_bFailLive)
		{
			failureReason = "fixture live failure";
			return MS_EOperationStatus.FAILED;
		}

		m_iLivePolls++;
		if (m_iLivePolls <= m_Behavior.m_iLivePollsBeforeComplete)
			return MS_EOperationStatus.PENDING;

		result = CreateResult();
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus BeginTeardown(out string failureReason)
	{
		failureReason = "";
		if (m_Behavior.m_bTeardownNeverCompletes
			|| m_Behavior.m_iTeardownPollsBeforeDone > 0)
		{
			return MS_EOperationStatus.PENDING;
		}

		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollTeardown(out string failureReason)
	{
		failureReason = "";
		if (m_Behavior.m_bTeardownNeverCompletes)
			return MS_EOperationStatus.PENDING;

		m_iTeardownPolls++;
		if (m_iTeardownPolls < m_Behavior.m_iTeardownPollsBeforeDone)
			return MS_EOperationStatus.PENDING;
		return MS_EOperationStatus.SUCCEEDED;
	}

	override void ForceTeardown()
	{
		m_Behavior.m_iForcedTeardowns++;
	}

	override MS_ModeJoinInProgressState BuildJoinInProgressState()
	{
		MS_ModeJoinInProgressState state = new MS_ModeJoinInProgressState();
		if (m_Context)
			state.Set("generation", m_Context.m_iGeneration.ToString());
		state.Set("fixture", "true");
		return state;
	}

	protected MS_MatchResult CreateResult()
	{
		MS_MatchResult result = new MS_MatchResult();
		result.m_iMatchSequence = m_Context.m_iMatchSequence;
		result.m_iGeneration = m_Context.m_iGeneration;
		result.m_sPlaylistEntryId = m_Context.m_sPlaylistEntryId;
		result.m_sWorldId = m_Context.m_sWorldId;
		result.m_sArenaId = m_Context.m_sArenaId;
		result.m_sModeId = m_Context.m_sModeId;
		result.m_sRulesetId = m_Context.m_sRulesetId;
		result.m_eCompletionReason = MS_EMatchCompletionReason.MODE_COMPLETED;
		result.m_aWinnerIds.Insert("fixture-winner");
		result.m_aMetrics.Insert(MS_ResultMetric.Create(
			"fixture-winner",
			"fixture-score",
			1
		));
		return result;
	}
}

class MS_TestModeFactory : MS_ModeFactory
{
	protected ref MS_TestModeBehavior m_Behavior;

	void MS_TestModeFactory(MS_TestModeBehavior behavior)
	{
		m_Behavior = behavior;
	}

	override MS_ModeModule CreateMode(MS_MatchContext context)
	{
		m_Behavior.m_iCreatedModes++;
		return new MS_TestModeModule(m_Behavior);
	}
}

class MS_CoreTestFixture
{
	ref MS_HostPolicy m_Policy;
	ref MS_Playlist m_Playlist;
	ref MS_ArenaCatalog m_Arenas;
	ref MS_HostCoordinator m_Host;

	void MS_CoreTestFixture()
	{
		m_Policy = new MS_HostPolicy();
		m_Policy.m_iPrepareTimeoutMs = 10;
		m_Policy.m_iStartTimeoutMs = 10;
		m_Policy.m_iCompleteDurationMs = 5;
		m_Policy.m_iTeardownTimeoutMs = 10;
		m_Playlist = new MS_Playlist();
		m_Arenas = new MS_ArenaCatalog();
		m_Host = new MS_HostCoordinator();
	}

	// A fixture's first ticks cross the signed 32-bit world-millisecond boundary.
	static WorldTimestamp Time(int offsetMs)
	{
		WorldTimestamp zero;
		return zero.PlusMilliseconds(2147483648.0).PlusMilliseconds(offsetMs - 8);
	}

	bool Start(int nowMs, out string rejectionReason)
	{
		return m_Host.Start(Time(nowMs), 8, rejectionReason);
	}

	void Tick(int nowMs)
	{
		m_Host.Tick(Time(nowMs), 8);
	}

	bool Configure(out string rejectionReason)
	{
		return m_Host.Configure(
			"everon",
			m_Policy,
			m_Playlist,
			m_Arenas,
			rejectionReason
		);
	}

	// Wait for the requested phase within a bounded fixture clock. Startup
	// includes warmup retirement, disposal and combat construction ticks.
	bool AdvanceToPhase(MS_EHostPhase phase, inout int nowMs, int maxTicks = 20)
	{
		for (int tick; tick < maxTicks && m_Host.GetPhase() != phase; tick++)
		{
			nowMs++;
			Tick(nowMs);
		}
		return m_Host.GetPhase() == phase;
	}
}

class MS_CoreTestSuite
{
	static bool RunAll()
	{
		MS_CoreTestState state = new MS_CoreTestState();
		TestGarbagePolicy(state);
		TestStateTransitions(state);
		TestMinimumHumansAtSelection(state);
		TestRepeatPrevention(state);
		TestMatchVotes(state);
		TestArenaBindingLifecycle(state);
		TestArenaActivationFailure(state);
		TestArenaDeactivationFailure(state);
		TestLifecycleAndSnapshots(state);
		TestInitializationFailureSkips(state);
		TestTeardownTimeoutBlocksRotation(state);
		TestScenarioReload(state);
		TestNoCompatibleEntryRecovery(state);
		TestMatchEnvironmentResolution(state);
		TestMatchEnvironmentLifecycle(state);
		TestWarmUpAreaIdValidation(state);
		MS_RaceLifecycleTestSuite.Run(state);
		MS_RaceCheckpointTestSuite.Run(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"MS_TEST event=core_complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	protected static bool CompleteReloadTestMatch(MS_CoreTestFixture fixture, inout int nowMs)
	{
		return fixture.AdvanceToPhase(MS_EHostPhase.LIVE, nowMs)
			&& fixture.AdvanceToPhase(MS_EHostPhase.SELECTING, nowMs);
	}

	protected static void TestScenarioReload(MS_CoreTestState state)
	{
		MS_CoreTestFixture fixture = CreateTwoEntryFixture();
		string reason;
		fixture.m_Policy.m_iMatchesBetweenReloads = 0;
		state.Check(!fixture.Configure(reason), "reload: zero cannot disable reloads");
		fixture.m_Policy.m_iMatchesBetweenReloads = 10001;
		state.Check(!fixture.Configure(reason), "reload: reject an interval above the editor range");
		fixture.m_Policy.m_iMatchesBetweenReloads = 3;
		state.Check(fixture.Configure(reason) && fixture.Start(0, reason), "reload: match-count host starts");
		int nowMs;
		for (int completed = 0; completed < 3; completed++)
		{
			state.Check(CompleteReloadTestMatch(fixture, nowMs), "reload: counted match completes");
			state.Check(fixture.m_Host.IsReloadDue() == (completed == 2), "reload: N-match threshold counts retired results");
		}
		fixture.Tick(++nowMs);
		state.Check(fixture.m_Host.GetGeneration() == 3, "reload: pending request prevents new match construction");
		MS_RotationState saved = fixture.m_Host.SaveRotation();
		state.Check(saved && saved.m_iMatchSequence == 3 && saved.m_iCompletedMatches == 3
			&& saved.m_aEntryIds.Count() == 2 && Math.Floor(saved.m_aTurns[0]) + Math.Floor(saved.m_aTurns[1]) == 1,
			"reload: mid-cycle snapshot retains the remaining turn and counters");
		if (!saved) return;
		saved.m_iEpoch = 2;
		saved.m_aExpectedPeers.Insert("8cba849c-3cdc-4f49-9555-832403fa1930");
		saved.Pack();
		MS_RotationState restored = new MS_RotationState();
		restored.ExpandFromRAW(saved.AsString());
		state.Check(restored.m_sWorldId == "everon" && restored.m_iEpoch == 2
			&& restored.m_iGeneration == 3 && restored.m_sLastEntryId == saved.m_sLastEntryId
			&& restored.m_aExpectedPeers.Count() == 1
			&& restored.m_aExpectedPeers[0] == saved.m_aExpectedPeers[0], "reload: engine JSON round-trip preserves session values");
		fixture = CreateTwoEntryFixture();
		fixture.m_Policy.m_iMatchesBetweenReloads = 3;
		state.Check(fixture.Configure(reason), "reload: replacement host configures");
		fixture.m_Host.RestoreRotation(restored);
		fixture.Start(0, reason);
		fixture.Tick(1);
		state.Check(fixture.m_Host.GetCurrentEntryId() != saved.m_sLastEntryId && fixture.m_Host.GetGeneration() == 4,
			"reload: replacement host resumes the unfinished cycle and generation");
		nowMs = 1;
		for (int next = 0; next < 3; next++)
		{
			state.Check(CompleteReloadTestMatch(fixture, nowMs), "reload: restored host completes another match");
			state.Check(fixture.m_Host.IsReloadDue() == (next == 2), "reload: N-match interval restarts in the new world");
		}
		saved = fixture.m_Host.SaveRotation();
		state.Check(saved && saved.m_iCompletedMatches == 6 && saved.m_iMatchSequence == 6, "reload: lifetime match counters survive reload");
		fixture.m_Host.RequestStop(MS_CoreTestFixture.Time(++nowMs));
		state.Check(fixture.m_Host.GetPhase() == MS_EHostPhase.LOBBY && !fixture.m_Host.IsReloadDue()
			&& !fixture.m_Host.SaveRotation(), "reload: stopping cancels a pending restart");
		fixture.Start(++nowMs, reason);
		fixture.Tick(++nowMs);
		state.Check(fixture.m_Host.GetGeneration() == 7, "reload: restart after stop is not blocked by an old request");

		MS_TestModeBehavior behavior = new MS_TestModeBehavior();
		behavior.m_bFailPrepare = true;
		fixture = CreateSingleEntryFixture("mode", behavior);
		fixture.m_Policy.m_iMatchesBetweenReloads = 1;
		fixture.Configure(reason);
		fixture.Start(0, reason);
		nowMs = 0;
		state.Check(fixture.AdvanceToPhase(MS_EHostPhase.TEARDOWN, nowMs)
			&& fixture.AdvanceToPhase(MS_EHostPhase.SELECTING, nowMs)
			&& !fixture.m_Host.IsReloadDue(), "reload: failed starts do not count as completed matches");
		behavior.m_bFailPrepare = false;
		nowMs += 1000;
		state.Check(CompleteReloadTestMatch(fixture, nowMs), "reload: healthy match follows failed start");
		saved = fixture.m_Host.SaveRotation();
		state.Check(saved && saved.m_iCompletedMatches == 1 && saved.m_iMatchSequence == 2, "reload: only the successful match counts toward N");
		fixture.m_Host.CancelReload();
		fixture.Tick(++nowMs);
		state.Check(fixture.m_Host.GetGeneration() == 3 && !fixture.m_Host.IsReloadDue(), "reload: rejected restart resumes rotation without a request loop");

		behavior = new MS_TestModeBehavior();
		behavior.m_bTeardownNeverCompletes = true;
		fixture = CreateSingleEntryFixture("mode", behavior);
		fixture.m_Policy.m_iMatchesBetweenReloads = 1;
		fixture.Configure(reason);
		fixture.Start(0, reason);
		nowMs = 0;
		state.Check(fixture.AdvanceToPhase(MS_EHostPhase.TEARDOWN, nowMs)
			&& !fixture.m_Host.IsReloadDue() && !fixture.m_Host.SaveRotation(), "reload: unfinished retirement cannot request or save a restart");
		fixture.m_Host.Shutdown();
	}

	protected static void TestGarbagePolicy(MS_CoreTestState state)
	{
		MS_GarbagePolicy policy = new MS_GarbagePolicy();
		policy.m_fCorpseLifetimeSeconds = 30;
		policy.m_fLooseItemLifetimeSeconds = 300;
		policy.m_fVehicleLifetimeSeconds = 1200;
		string rejectionReason;
		state.Check(
			policy.IsValid(rejectionReason),
			"positive world garbage lifetimes are accepted"
		);

		MS_GarbagePolicy copy = policy.Copy();
		state.Check(
			copy
				&& copy != policy
				&& copy.m_fCorpseLifetimeSeconds == 30
				&& copy.m_fLooseItemLifetimeSeconds == 300
				&& copy.m_fVehicleLifetimeSeconds == 1200,
			"garbage runtime takes an isolated policy snapshot"
		);

		policy.m_fLooseItemLifetimeSeconds = 0;
		state.Check(
			!policy.IsValid(rejectionReason),
			"non-positive garbage lifetimes fail closed"
		);
	}

	protected static void TestArenaBindingLifecycle(MS_CoreTestState state)
	{
		MS_TestModeBehavior behavior = new MS_TestModeBehavior();
		MS_TestArenaBinding binding = new MS_TestArenaBinding();
		MS_CoreTestFixture fixture = CreateSingleEntryFixture(
			"mode",
			behavior,
			binding
		);
		string rejectionReason;
		fixture.Configure(rejectionReason);
		fixture.Start(0, rejectionReason);
		fixture.Tick(0);
		state.Check(
			binding.m_iActivations == 1,
			"host activates the selected world arena before mode preparation"
		);
		int nowMs;
		state.Check(fixture.AdvanceToPhase(MS_EHostPhase.TEARDOWN, nowMs),
			"arena lifecycle reaches teardown after all startup stages");
		fixture.Tick(nowMs + 1);
		state.Check(
			binding.m_iDeactivations == 1
				&& binding.m_iForcedDeactivations == 0,
			"host deactivates the arena after successful mode teardown"
		);
	}

	protected static void TestArenaActivationFailure(MS_CoreTestState state)
	{
		MS_TestModeBehavior behavior = new MS_TestModeBehavior();
		MS_TestArenaBinding binding = new MS_TestArenaBinding();
		binding.m_bFailActivation = true;
		MS_CoreTestFixture fixture = CreateSingleEntryFixture(
			"mode",
			behavior,
			binding
		);
		string rejectionReason;
		fixture.Configure(rejectionReason);
		fixture.Start(0, rejectionReason);
		fixture.Tick(0);
		MS_HostSnapshot snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(
			snapshot.m_ePhase == MS_EHostPhase.TEARDOWN
				&& snapshot.m_eLastFailure
					== MS_EHostFailure.ARENA_ACTIVATION_FAILED,
			"arena activation failure enters teardown with a stable failure"
		);
		state.Check(
			behavior.m_iCreatedModes == 0
				&& binding.m_iForcedDeactivations == 1,
			"failed arena activation is force-cleaned before mode creation"
		);
	}

	protected static void TestArenaDeactivationFailure(MS_CoreTestState state)
	{
		MS_TestModeBehavior behavior = new MS_TestModeBehavior();
		MS_TestArenaBinding binding = new MS_TestArenaBinding();
		MS_CoreTestFixture fixture = CreateSingleEntryFixture(
			"mode",
			behavior,
			binding
		);
		string rejectionReason;
		fixture.Configure(rejectionReason);
		fixture.Start(0, rejectionReason);
		fixture.Tick(0);
		int nowMs;
		state.Check(fixture.AdvanceToPhase(MS_EHostPhase.TEARDOWN, nowMs),
			"arena deactivation fixture reaches teardown");
		binding.m_bFailDeactivation = true;
		fixture.Tick(nowMs + 1);
		MS_HostSnapshot snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(
			snapshot.m_ePhase == MS_EHostPhase.SELECTING
				&& snapshot.m_eLastFailure
					== MS_EHostFailure.ARENA_TEARDOWN_FAILED,
			"arena deactivation failure is reported without blocking rotation"
		);
		state.Check(
			binding.m_iDeactivations == 1
				&& binding.m_iForcedDeactivations == 1,
			"failed arena deactivation receives forced cleanup"
		);
	}

	protected static void TestStateTransitions(MS_CoreTestState state)
	{
		MS_HostStateMachine machine = new MS_HostStateMachine();
		string rejectionReason;
		state.Check(
			!machine.TryTransition(MS_EHostPhase.STARTING, MS_CoreTestFixture.Time(0), 10, rejectionReason),
			"lobby rejects direct starting transition"
		);
		state.Check(
			machine.TryTransition(MS_EHostPhase.SELECTING, MS_CoreTestFixture.Time(0), 0, rejectionReason),
			"lobby accepts selecting"
		);
		state.Check(
			!machine.TryTransition(MS_EHostPhase.LIVE, MS_CoreTestFixture.Time(1), 0, rejectionReason),
			"selecting rejects direct live transition"
		);
		state.Check(
			machine.TryTransition(MS_EHostPhase.PREPARING, MS_CoreTestFixture.Time(1), 10, rejectionReason),
			"selecting accepts preparing"
		);
		state.Check(!machine.IsTimedOut(MS_CoreTestFixture.Time(10)), "phase deadline is exclusive before deadline");
		state.Check(machine.IsTimedOut(MS_CoreTestFixture.Time(11)), "phase deadline expires at deadline");
	}

	protected static void TestMinimumHumansAtSelection(MS_CoreTestState state)
	{
		MS_CoreTestFixture fixture = CreateSingleEntryFixture("mode", new MS_TestModeBehavior());
		fixture.m_Playlist.Get(0).m_iMinimumPlayers = 1;
		string reason;
		state.Check(fixture.Configure(reason) && fixture.Start(0, reason), "minimum-human fixture starts");
		fixture.m_Host.Tick(MS_CoreTestFixture.Time(1), 0);
		state.Check(fixture.m_Host.GetPhase() == MS_EHostPhase.LOBBY, "human-only matchup waits on an empty server");
		fixture.m_Host.Start(MS_CoreTestFixture.Time(2), 1, reason);
		fixture.m_Host.Tick(MS_CoreTestFixture.Time(3), 1);
		for (int tick = 4; tick < 24 && fixture.m_Host.GetPhase() != MS_EHostPhase.COMPLETE; tick++)
			fixture.m_Host.Tick(MS_CoreTestFixture.Time(tick), 0);
		state.Check(fixture.m_Host.GetPhase() == MS_EHostPhase.COMPLETE, "a selected match finishes after the last human leaves");
	}

	protected static void TestRepeatPrevention(MS_CoreTestState state)
	{
		MS_CoreTestFixture fixture = CreateTwoEntryFixture();
		fixture.m_Playlist.Get(0).m_fWeight = 2;
		fixture.m_Playlist.Get(1).m_sArenaId = "arena-a";
		fixture.m_Playlist.Get(1).m_iMinimumPlayers = 8;
		MS_SelectionHistory history = new MS_SelectionHistory();
		MS_SelectionDecision decision;
		string failureReason;
		array<string> expected = {"entry-a", "entry-b", "entry-a"};
		array<int> players = {0, 8, 8};
		foreach (int index, string entryId : expected)
		{
			state.Check(MS_PlaylistSelector.TrySelect("everon", players[index], fixture.m_Playlist, fixture.m_Arenas, history, decision, failureReason)
				&& decision.m_Entry.m_sEntryId == entryId,
				"weighted turns avoid a repeat within the cycle");
			if (!decision) return;
			history.Record(decision.m_Entry.m_sEntryId);
			state.Check(history.TurnsLeft("entry-a") + history.TurnsLeft("entry-b") == 2 - index, "one weighted turn consumed per match");
		}

		MS_RotationState saved = new MS_RotationState();
		history.SaveRotation(saved);
		history = new MS_SelectionHistory();
		history.RestoreRotation(saved);
		state.Check(MS_PlaylistSelector.TrySelect("everon", 8, fixture.m_Playlist, fixture.m_Arenas, history, decision, failureReason)
			&& decision.m_Entry.m_sEntryId == "entry-b",
			"the next cycle avoids the last matchup across a reload");

		state.Check(MS_PlaylistSelector.TrySelect("everon", 8, fixture.m_Playlist, fixture.m_Arenas, history, decision, failureReason, "entry-a", true)
			&& decision.m_Entry.m_sEntryId == "entry-a", "an admin can request a repeat");
		state.Check(MS_PlaylistSelector.TrySelect("everon", 7, fixture.m_Playlist, fixture.m_Arenas, history, decision, failureReason, "entry-b")
			&& decision.m_Entry.m_sEntryId == "entry-a", "a player vote cannot bypass the minimum");
		state.Check(MS_PlaylistSelector.TrySelect("everon", 7, fixture.m_Playlist, fixture.m_Arenas, history, decision, failureReason, "entry-b", true)
			&& decision.m_Entry.m_sEntryId == "entry-b", "an admin pick survives a drop below the minimum");

		state.Check(MS_PlaylistSelector.TrySelect("everon", 7, fixture.m_Playlist, fixture.m_Arenas, history, decision, failureReason)
			&& decision.m_Entry.m_sEntryId == "entry-a", "the only compatible matchup can repeat");
	}

	protected static void TestMatchVotes(MS_CoreTestState state)
	{
		MS_MatchVotes votes = new MS_MatchVotes();
		array<string> choices = {"", "entry-a", "entry-b"};
		array<int> counts = {};
		votes.Set(4, "entry-a");
		votes.Set(17, "entry-b");
		votes.Tally(3, choices, choices.Count(), counts);
		state.Check(counts[0] == 1 && counts[1] == 1 && counts[2] == 1
			&& votes.ChoiceAt(0) != votes.ChoiceAt(1) && votes.ChoiceAt(2).IsEmpty(),
			"two different votes split two slots and a third player leaves one slot to rotation");
		votes.Set(17, "entry-a");
		votes.Tally(2, choices, choices.Count(), counts);
		state.Check(counts[0] == 0 && counts[1] == 2 && counts[2] == 0
			&& votes.Resolve(2, "") == "entry-a", "changing a vote can make a matchup unanimous");
		state.Check(votes.Resolve(2, "").IsEmpty(), "votes expire after one draw");
		votes.Set(4, "entry-b");
		votes.Set(4, "");
		state.Check(votes.Resolve(1, "").IsEmpty(), "a withdrawn vote leaves normal rotation");
		votes.Set(17, "entry-b");
		state.Check(votes.Resolve(1, "entry-a") == "entry-a", "an admin pick takes precedence");

		MS_CoreTestFixture fixture = CreateTwoEntryFixture();
		string reason;
		int nowMs;
		fixture.m_Policy.m_iMatchesBetweenReloads = 1;
		state.Check(fixture.Configure(reason) && fixture.Start(0, reason)
			&& fixture.AdvanceToPhase(MS_EHostPhase.LIVE, nowMs), "vote fixture reaches live play");
		string current = fixture.m_Host.GetCurrentEntryId();
		fixture.m_Host.GetVotes().Set(4, current);
		fixture.m_Host.Tick(MS_CoreTestFixture.Time(++nowMs), 1);
		fixture.AdvanceToPhase(MS_EHostPhase.SELECTING, nowMs);
		MS_RotationState saved = fixture.m_Host.SaveRotation();
		state.Check(saved && saved.m_sQueuedEntry == current,
			"a solo repeat vote resolves at live end before the scenario reload");
		if (!saved) return;
		saved.Pack();
		MS_RotationState restored = new MS_RotationState();
		restored.ExpandFromRAW(saved.AsString());
		fixture = CreateTwoEntryFixture();
		fixture.Configure(reason);
		fixture.m_Host.RestoreRotation(restored);
		fixture.Start(0, reason);
		fixture.Tick(1);
		state.Check(fixture.m_Host.GetCurrentEntryId() == current && fixture.m_Host.GetQueuedEntry().IsEmpty(),
			"the voted repeat overrides repeat prevention once across reload");
		nowMs = 1;
		CompleteReloadTestMatch(fixture, nowMs);
		fixture.Tick(++nowMs);
		state.Check(fixture.m_Host.GetCurrentEntryId() != current, "no votes resumes normal rotation with repeat prevention");

		fixture.m_Policy.m_iMatchesBetweenReloads = 1;
		fixture.m_Playlist.Get(0).m_iMinimumPlayers = 8;
		fixture.AdvanceToPhase(MS_EHostPhase.LIVE, nowMs);
		fixture.m_Host.RequestNextMatch("entry-a", false);
		fixture.m_Host.Tick(MS_CoreTestFixture.Time(++nowMs), 1);
		choices = {""};
		array<string> labels = {"Random match"};
		int votingChoices = fixture.m_Host.GetMatchChoices(choices, labels);
		state.Check(votingChoices == 2 && choices.Count() == 3 && choices[2] == "entry-a",
			"below-minimum matchups are reserved for admins");
		fixture.AdvanceToPhase(MS_EHostPhase.SELECTING, nowMs);
		saved = fixture.m_Host.SaveRotation();
		state.Check(saved && saved.m_bAdminPick && saved.m_sQueuedEntry == "entry-a",
			"reload preserves admin authority for a queued match");
	}

	protected static void TestLifecycleAndSnapshots(MS_CoreTestState state)
	{
		MS_TestModeBehavior behavior = new MS_TestModeBehavior();
		MS_CoreTestFixture fixture = CreateSingleEntryFixture("mode", behavior);
		string rejectionReason;
		state.Check(fixture.Configure(rejectionReason), "basic host configures");
		MS_HostSnapshot snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(snapshot.m_ePhase == MS_EHostPhase.LOBBY, "lobby snapshot");

		state.Check(fixture.Start(0, rejectionReason), "host starts");
		snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(snapshot.m_ePhase == MS_EHostPhase.SELECTING, "selecting snapshot");

		fixture.Tick(0);
		snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(
			snapshot.m_ePhase == MS_EHostPhase.PREPARING
				&& snapshot.m_sModeId == "mode"
				&& snapshot.m_ModeState.Get("generation").IsEmpty(),
			"preparing snapshot identifies the match without activating gameplay"
		);
		state.Check(
			fixture.m_Host.AcceptsGeneration(1),
			"active host accepts current generation"
		);

		fixture.Tick(1);
		state.Check(
			fixture.m_Host.BuildSnapshot().m_ePhase == MS_EHostPhase.STARTING,
			"starting snapshot"
		);

		int nowMs = 1;
		state.Check(
			fixture.AdvanceToPhase(MS_EHostPhase.LIVE, nowMs),
			"live snapshot"
		);

		nowMs++;
		fixture.Tick(nowMs);
		snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(
			snapshot.m_ePhase == MS_EHostPhase.COMPLETE && snapshot.m_Result,
			"complete snapshot contains result"
		);
		state.Check(
			!fixture.m_Host.AcceptsGeneration(1),
			"completed host rejects late match callbacks"
		);

		nowMs += fixture.m_Policy.m_iCompleteDurationMs;
		fixture.Tick(nowMs);
		snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(
			snapshot.m_ePhase == MS_EHostPhase.TEARDOWN && snapshot.m_Result,
			"teardown snapshot retains result"
		);

		nowMs++;
		fixture.Tick(nowMs);
		state.Check(
			fixture.m_Host.BuildSnapshot().m_ePhase == MS_EHostPhase.SELECTING,
			"successful teardown returns to selecting"
		);
		nowMs++;
		fixture.Tick(nowMs);
		state.Check(
			fixture.m_Host.GetGeneration() == 2
				&& fixture.m_Host.GetPhase() == MS_EHostPhase.PREPARING,
			"host begins a new generation without scenario restart"
		);
	}

	protected static void TestInitializationFailureSkips(MS_CoreTestState state)
	{
		MS_CoreTestFixture fixture = new MS_CoreTestFixture();
		string rejectionReason;
		MS_TestModeBehavior broken = new MS_TestModeBehavior();
		broken.m_bFailPrepare = true;
		MS_TestModeBehavior healthy = new MS_TestModeBehavior();
		fixture.m_Arenas.Register(
			CreateArena("arena"),
			new MS_TestArenaBinding(),
			rejectionReason
		);
		fixture.m_Playlist.Add(CreateEntry("broken-entry", "arena", new MS_TestModeFactory(broken), "broken"));
		fixture.m_Playlist.Add(CreateEntry("healthy-entry", "arena", new MS_TestModeFactory(healthy), "healthy"));
		fixture.m_Playlist.Get(1).m_iMinimumPlayers = 1;
		fixture.Configure(rejectionReason);
		fixture.Start(0, rejectionReason);
		fixture.m_Host.Tick(MS_CoreTestFixture.Time(0), 0);
		int nowMs;
		state.Check(
			fixture.AdvanceToPhase(MS_EHostPhase.TEARDOWN, nowMs),
			"prepare failure enters teardown"
		);
		fixture.Tick(nowMs + 1);
		fixture.Tick(nowMs + 2);
		state.Check(
			fixture.m_Host.GetPhase() == MS_EHostPhase.SELECTING,
			"host pauses before selecting after a failed match"
		);
		fixture.Tick(nowMs + 1001);
		state.Check(
			fixture.m_Host.GetPhase() == MS_EHostPhase.PREPARING
				&& fixture.m_Host.GetCurrentEntryId() == "healthy-entry",
			"host skips failed entry and prepares next entry"
		);
	}

	protected static void TestTeardownTimeoutBlocksRotation(MS_CoreTestState state)
	{
		MS_TestModeBehavior behavior = new MS_TestModeBehavior();
		behavior.m_bTeardownNeverCompletes = true;
		MS_CoreTestFixture fixture = CreateSingleEntryFixture("mode", behavior);
		fixture.m_Policy.m_iTeardownTimeoutMs = 3;
		string rejectionReason;
		fixture.Configure(rejectionReason);
		fixture.Start(0, rejectionReason);
		fixture.Tick(0);
		int nowMs;
		state.Check(fixture.AdvanceToPhase(MS_EHostPhase.TEARDOWN, nowMs),
			"timeout fixture reaches teardown");
		fixture.Tick(nowMs + fixture.m_Policy.m_iTeardownTimeoutMs);
		MS_HostSnapshot snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(
			snapshot.m_ePhase == MS_EHostPhase.TEARDOWN
				&& snapshot.m_eLastFailure == MS_EHostFailure.TEARDOWN_TIMEOUT,
			"teardown timeout blocks rotation"
		);
		state.Check(
			behavior.m_iForcedTeardowns == 0,
			"teardown timeout preserves ownership without forced cleanup"
		);
	}

	protected static void TestNoCompatibleEntryRecovery(MS_CoreTestState state)
	{
		MS_TestModeBehavior behavior = new MS_TestModeBehavior();
		MS_CoreTestFixture fixture = CreateSingleEntryFixture("mode", behavior);
		fixture.m_Playlist.Get(0).m_sWorldId = "arland";
		string rejectionReason;
		fixture.Configure(rejectionReason);
		fixture.Start(0, rejectionReason);
		fixture.Tick(0);
		MS_HostSnapshot snapshot = fixture.m_Host.BuildSnapshot();
		state.Check(
			snapshot.m_ePhase == MS_EHostPhase.LOBBY
				&& snapshot.m_eLastFailure == MS_EHostFailure.NO_COMPATIBLE_ENTRY,
			"fully filtered playlist recovers to lobby"
		);
	}

	protected static void TestMatchEnvironmentResolution(
		MS_CoreTestState state)
	{
		TestTimeAxisResolution(state);
		TestWeatherAxisResolution(state);
		TestAxesResolveIndependently(state);
	}

	protected static void TestTimeAxisResolution(MS_CoreTestState state)
	{
		MS_MatchTimeSpec worldDefault = MS_MatchTimeSpec.CreateFixed(18, 0);
		MS_ResolvedMatchTime resolved;
		string rejectionReason;
		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateFixed(17, 0),
				worldDefault,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetSource()
					== MS_EMatchEnvironmentSource.PLAYLIST_ENTRY
				&& resolved.GetMinuteOfDay() == 1020,
			"playlist entry time overrides the world default"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateInherit(),
				worldDefault,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetSource()
					== MS_EMatchEnvironmentSource.WORLD_DEFAULT
				&& resolved.GetHour() == 18
				&& resolved.GetMinute() == 0,
			"inheriting entry takes the world default time"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				null,
				null,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& !resolved.AppliesTimeOfDay()
				&& resolved.GetSource() == MS_EMatchEnvironmentSource.NONE,
			"an unconfigured match leaves the running world clock alone"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateContinue(),
				worldDefault,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& !resolved.AppliesTimeOfDay()
				&& resolved.GetSource()
					== MS_EMatchEnvironmentSource.PLAYLIST_ENTRY,
			"an entry may continue the current time against a fixed default"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateFixed(6, 5),
				null,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetHour() == 6
				&& resolved.GetMinute() == 5
				&& Math.AbsFloat(resolved.GetHours24() - 6.0833) < 0.001
				&& resolved.Describe() == "06:05",
			"a fixed clock value converts to engine hours and a padded label"
		);

		MS_TestMatchEnvironmentRandomSource dayWindow =
			new MS_TestMatchEnvironmentRandomSource(90);
		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateRandom(6, 0, 18, 0),
				null,
				dayWindow,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetMinuteOfDay() == 450
				&& dayWindow.m_iRequestedSpan == 721,
			"a random window offsets from its earliest included minute"
		);

		MS_TestMatchEnvironmentRandomSource nightWindow =
			new MS_TestMatchEnvironmentRandomSource(180);
		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateRandom(22, 0, 2, 0),
				null,
				nightWindow,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetMinuteOfDay() == 60
				&& nightWindow.m_iRequestedSpan == 241,
			"a night window wraps past midnight instead of inverting"
		);

		MS_TestMatchEnvironmentRandomSource overrunWindow =
			new MS_TestMatchEnvironmentRandomSource(5000);
		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateRandom(6, 0, 18, 0),
				null,
				overrunWindow,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetMinuteOfDay() == 1034,
			"an out-of-range random draw stays inside the authored window"
		);

		MS_TestMatchEnvironmentRandomSource instantWindow =
			new MS_TestMatchEnvironmentRandomSource(17);
		state.Check(
			MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateRandom(3, 15, 3, 15),
				null,
				instantWindow,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetMinuteOfDay() == 195
				&& instantWindow.m_iMinuteCalls == 0,
			"a single-minute window resolves without consuming randomness"
		);

		resolved = null;
		state.Check(
			!MS_MatchEnvironmentResolver.ResolveTime(
				MS_MatchTimeSpec.CreateFixed(41, 0),
				worldDefault,
				null,
				resolved,
				rejectionReason
			)
				&& !resolved
				&& rejectionReason == "match fixed time is invalid",
			"an invalid time override fails closed instead of using the default"
		);
	}

	protected static void TestWeatherAxisResolution(MS_CoreTestState state)
	{
		MS_MatchWeatherSpec worldDefault =
			MS_MatchWeatherSpec.CreateFixed("MS_216F4BEB17304212");
		MS_ResolvedMatchWeather resolved;
		string rejectionReason;
		state.Check(
			MS_MatchEnvironmentResolver.ResolveWeather(
				MS_MatchWeatherSpec.CreateFixed("MS_FD587AF8D15B4636"),
				worldDefault,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetSource()
					== MS_EMatchEnvironmentSource.PLAYLIST_ENTRY
				&& resolved.PinsState()
				&& resolved.GetStateId() == "MS_FD587AF8D15B4636",
			"playlist entry weather overrides the world default"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveWeather(
				MS_MatchWeatherSpec.CreateInherit(),
				worldDefault,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetSource()
					== MS_EMatchEnvironmentSource.WORLD_DEFAULT
				&& resolved.GetStateId() == "MS_216F4BEB17304212",
			"inheriting entry takes the world default weather"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveWeather(
				null,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& !resolved.PinsState()
				&& !resolved.ReleasesToAutomatic()
				&& resolved.GetSource() == MS_EMatchEnvironmentSource.NONE,
			"an unconfigured match leaves the running weather alone"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveWeather(
				MS_MatchWeatherSpec.CreateContinue(),
				worldDefault,
				resolved,
				rejectionReason
			)
				&& resolved
				&& !resolved.PinsState()
				&& !resolved.ReleasesToAutomatic()
				&& resolved.Describe() == "continue",
			"continuing weather is distinct from releasing it to automatic"
		);

		state.Check(
			MS_MatchEnvironmentResolver.ResolveWeather(
				MS_MatchWeatherSpec.CreateAutomatic(),
				worldDefault,
				resolved,
				rejectionReason
			)
				&& resolved
				&& !resolved.PinsState()
				&& resolved.ReleasesToAutomatic()
				&& resolved.Describe() == "automatic",
			"an entry may release a pinned world default back to automatic"
		);

		resolved = null;
		state.Check(
			!MS_MatchEnvironmentResolver.ResolveWeather(
				MS_MatchWeatherSpec.CreateFixed(""),
				worldDefault,
				resolved,
				rejectionReason
			)
				&& !resolved
				&& rejectionReason == "match fixed weather state is empty",
			"a blank fixed weather state fails closed"
		);

	}

	// The whole point of one environment spec is that its two axes still
	// inherit separately.
	protected static void TestAxesResolveIndependently(MS_CoreTestState state)
	{
		MS_MatchEnvironmentSpec worldDefault = MS_MatchEnvironmentSpec.Create(
			MS_MatchTimeSpec.CreateFixed(18, 0),
			MS_MatchWeatherSpec.CreateFixed("MS_216F4BEB17304212")
		);
		MS_ResolvedMatchEnvironment resolved;
		string rejectionReason;

		MS_MatchEnvironmentSpec weatherOnly = MS_MatchEnvironmentSpec.Create(
			MS_MatchTimeSpec.CreateInherit(),
			MS_MatchWeatherSpec.CreateFixed("MS_FD587AF8D15B4636")
		);
		state.Check(
			MS_MatchEnvironmentResolver.Resolve(
				weatherOnly,
				worldDefault,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetTime().GetMinuteOfDay() == 1080
				&& resolved.GetTime().GetSource()
					== MS_EMatchEnvironmentSource.WORLD_DEFAULT
				&& resolved.GetWeather().GetStateId() == "MS_FD587AF8D15B4636"
				&& resolved.GetWeather().GetSource()
					== MS_EMatchEnvironmentSource.PLAYLIST_ENTRY,
			"an entry overriding only weather still takes the world time"
		);

		MS_MatchEnvironmentSpec timeOnly = MS_MatchEnvironmentSpec.Create(
			MS_MatchTimeSpec.CreateFixed(17, 0),
			null
		);
		state.Check(
			MS_MatchEnvironmentResolver.Resolve(
				timeOnly,
				worldDefault,
				null,
				resolved,
				rejectionReason
			)
				&& resolved
				&& resolved.GetTime().GetMinuteOfDay() == 1020
				&& resolved.GetWeather().GetStateId() == "MS_216F4BEB17304212"
				&& resolved.GetWeather().GetSource()
					== MS_EMatchEnvironmentSource.WORLD_DEFAULT
				&& resolved.Describe() == "17:00/MS_216F4BEB17304212",
			"an entry overriding only time still takes the world weather"
		);

		resolved = null;
		MS_MatchEnvironmentSpec brokenWeather = MS_MatchEnvironmentSpec.Create(
			MS_MatchTimeSpec.CreateFixed(17, 0),
			MS_MatchWeatherSpec.CreateFixed("")
		);
		state.Check(
			!MS_MatchEnvironmentResolver.Resolve(
				brokenWeather,
				worldDefault,
				null,
				resolved,
				rejectionReason
			)
				&& !resolved
				&& rejectionReason == "match fixed weather state is empty",
			"one invalid axis fails the whole environment closed"
		);
	}

	protected static void TestMatchEnvironmentLifecycle(MS_CoreTestState state)
	{
		MS_TestArenaBinding defaultBinding = new MS_TestArenaBinding();
		MS_CoreTestFixture defaultFixture = CreateSingleEntryFixture(
			"mode",
			new MS_TestModeBehavior(),
			defaultBinding
		);
		defaultFixture.m_Policy.m_DefaultEnvironment =
			MS_MatchEnvironmentSpec.Create(
				MS_MatchTimeSpec.CreateFixed(18, 0),
				MS_MatchWeatherSpec.CreateFixed("MS_216F4BEB17304212")
			);
		string rejectionReason;
		defaultFixture.Configure(rejectionReason);
		defaultFixture.Start(0, rejectionReason);
		defaultFixture.Tick(0);
		state.Check(
			defaultBinding.m_iActivations == 1
				&& defaultBinding.m_ActivatedEnvironment
				&& defaultBinding.m_ActivatedEnvironment.GetTime()
					.GetMinuteOfDay() == 1080
				&& defaultBinding.m_ActivatedEnvironment.GetWeather()
					.GetStateId() == "MS_216F4BEB17304212"
				&& defaultBinding.m_ActivatedEnvironment.GetWeather()
					.GetSource() == MS_EMatchEnvironmentSource.WORLD_DEFAULT,
			"arena activation receives the world default environment"
		);

		MS_TestArenaBinding overrideBinding = new MS_TestArenaBinding();
		MS_CoreTestFixture overrideFixture = CreateSingleEntryFixture(
			"mode",
			new MS_TestModeBehavior(),
			overrideBinding
		);
		overrideFixture.m_Policy.m_DefaultEnvironment =
			MS_MatchEnvironmentSpec.Create(
				MS_MatchTimeSpec.CreateFixed(18, 0),
				MS_MatchWeatherSpec.CreateFixed("MS_216F4BEB17304212")
			);
		overrideFixture.m_Playlist.Get(0).m_Environment =
			MS_MatchEnvironmentSpec.Create(
				MS_MatchTimeSpec.CreateFixed(17, 0),
				MS_MatchWeatherSpec.CreateAutomatic()
			);
		overrideFixture.Configure(rejectionReason);
		overrideFixture.Start(0, rejectionReason);
		overrideFixture.Tick(0);
		state.Check(
			overrideBinding.m_ActivatedEnvironment
				&& overrideBinding.m_ActivatedEnvironment.GetTime()
					.GetMinuteOfDay() == 1020
				&& overrideBinding.m_ActivatedEnvironment.GetWeather()
					.ReleasesToAutomatic()
				&& overrideBinding.m_ActivatedEnvironment.GetWeather()
					.GetSource() == MS_EMatchEnvironmentSource.PLAYLIST_ENTRY,
			"arena activation receives the entry override environment"
		);

		MS_TestArenaBinding randomBinding = new MS_TestArenaBinding();
		MS_CoreTestFixture randomFixture = CreateSingleEntryFixture(
			"mode",
			new MS_TestModeBehavior(),
			randomBinding
		);
		randomFixture.m_Policy.m_DefaultEnvironment =
			MS_MatchEnvironmentSpec.Create(
				MS_MatchTimeSpec.CreateRandom(6, 0, 18, 0),
				MS_MatchWeatherSpec.CreateFixed("MS_FD587AF8D15B4636")
			);
		randomFixture.m_Host.SetEnvironmentRandomSource(
			new MS_TestMatchEnvironmentRandomSource(90)
		);
		randomFixture.Configure(rejectionReason);
		randomFixture.Start(0, rejectionReason);
		randomFixture.Tick(0);
		state.Check(
			randomBinding.m_ActivatedEnvironment
				&& randomBinding.m_ActivatedEnvironment.GetTime()
					.GetMinuteOfDay() == 450
				&& randomBinding.m_ActivatedEnvironment.GetWeather()
					.GetStateId() == "MS_FD587AF8D15B4636"
				&& randomFixture.m_Host.GetCurrentEnvironment()
					== randomBinding.m_ActivatedEnvironment,
			"the host resolves one environment and shares it with the world"
		);

		MS_CoreTestFixture invalidFixture = CreateSingleEntryFixture(
			"mode",
			new MS_TestModeBehavior()
		);
		invalidFixture.m_Playlist.Get(0).m_Environment =
			MS_MatchEnvironmentSpec.Create(
				null,
				MS_MatchWeatherSpec.CreateFixed("")
			);
		string invalidReason;
		state.Check(
			!invalidFixture.Configure(invalidReason)
				&& invalidReason == "match fixed weather state is empty",
			"a blank authored entry weather state is rejected before start"
		);

		MS_TestArenaBinding guardBinding = new MS_TestArenaBinding();
		MS_CoreTestFixture guardFixture = CreateSingleEntryFixture(
			"mode",
			new MS_TestModeBehavior(),
			guardBinding
		);
		guardFixture.m_Policy.m_DefaultEnvironment =
			MS_MatchEnvironmentSpec.Create(
				MS_MatchTimeSpec.CreateFixed(18, 0),
				MS_MatchWeatherSpec.CreateFixed("MS_216F4BEB17304212")
			);
		guardFixture.Configure(rejectionReason);
		guardFixture.m_Policy.m_DefaultEnvironment.m_Time.m_iFixedHour = 41;
		guardFixture.Start(0, rejectionReason);
		guardFixture.Tick(0);
		MS_HostSnapshot guardSnapshot = guardFixture.m_Host.BuildSnapshot();
		state.Check(
			guardSnapshot.m_ePhase == MS_EHostPhase.TEARDOWN
				&& guardSnapshot.m_eLastFailure
					== MS_EHostFailure.INVALID_CONFIGURATION
				&& guardBinding.m_iActivations == 0,
			"an unresolvable environment fails closed before arena activation"
		);
	}

	protected static MS_CoreTestFixture CreateSingleEntryFixture(
		string modeId,
		MS_TestModeBehavior behavior,
		MS_TestArenaBinding binding = null)
	{
		MS_CoreTestFixture fixture = new MS_CoreTestFixture();
		string rejectionReason;
		ref MS_TestArenaBinding resolvedBinding = binding;
		if (!resolvedBinding)
			resolvedBinding = new MS_TestArenaBinding();
		fixture.m_Arenas.Register(
			CreateArena("arena"),
			resolvedBinding,
			rejectionReason
		);
		fixture.m_Playlist.Add(CreateEntry("entry", "arena", new MS_TestModeFactory(behavior), modeId));
		return fixture;
	}

	protected static MS_CoreTestFixture CreateTwoEntryFixture()
	{
		MS_TestModeFactory mode = new MS_TestModeFactory(new MS_TestModeBehavior());
		MS_CoreTestFixture fixture = new MS_CoreTestFixture();
		string rejectionReason;
		fixture.m_Arenas.Register(
			CreateArena("arena-a"),
			new MS_TestArenaBinding(),
			rejectionReason
		);
		fixture.m_Arenas.Register(
			CreateArena("arena-b"),
			new MS_TestArenaBinding(),
			rejectionReason
		);
		fixture.m_Playlist.Add(CreateEntry("entry-a", "arena-a", mode));
		fixture.m_Playlist.Add(CreateEntry("entry-b", "arena-b", mode));
		return fixture;
	}

	protected static MS_ArenaDefinition CreateArena(string arenaId)
	{
		MS_ArenaDefinition arena = new MS_ArenaDefinition();
		arena.m_sArenaId = arenaId;
		arena.m_sWorldId = "everon";
		arena.m_sDisplayName = arenaId;
		return arena;
	}

	protected static MS_PlaylistEntry CreateEntry(
		string entryId,
		string arenaId,
		MS_ModeFactory mode,
		string modeId = "mode")
	{
		MS_PlaylistEntry entry = new MS_PlaylistEntry();
		entry.m_sEntryId = entryId;
		entry.m_sWorldId = "everon";
		entry.m_sArenaId = arenaId;
		entry.m_Mode = mode;
		entry.m_sModeId = modeId;
		entry.m_sRulesetId = "rules";
		entry.m_iMaximumPlayers = 32;
		return entry;
	}

	protected static void TestWarmUpAreaIdValidation(MS_CoreTestState state)
	{
		string detail;
		array<int> validIds = {1, 2, 7};
		state.Check(
			MS_WarmUpAreaCompiler.ValidateIdSet(validIds, detail),
			"distinct positive warm-up ids validate"
		);

		array<int> emptyIds = {};
		state.Check(
			MS_WarmUpAreaCompiler.ValidateIdSet(emptyIds, detail),
			"an empty warm-up id set validates"
		);

		array<int> zeroIds = {1, 0};
		state.Check(
			!MS_WarmUpAreaCompiler.ValidateIdSet(zeroIds, detail)
				&& detail == "id_invalid:0",
			"a zero warm-up id is rejected as unset"
		);

		array<int> negativeIds = {-3};
		state.Check(
			!MS_WarmUpAreaCompiler.ValidateIdSet(negativeIds, detail)
				&& detail == "id_invalid:-3",
			"a negative warm-up id is rejected"
		);

		array<int> duplicateIds = {4, 9, 4};
		state.Check(
			!MS_WarmUpAreaCompiler.ValidateIdSet(duplicateIds, detail)
				&& detail == "id_duplicate:4",
			"a repeated warm-up id is rejected"
		);
	}
}
