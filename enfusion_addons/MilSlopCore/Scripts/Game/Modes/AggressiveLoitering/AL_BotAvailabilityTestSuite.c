// World-free regression coverage for the optional bot subsystem.  The loaded
// world validator still proves actual actor materialization and teardown.

class AL_BotAvailabilityTestState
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
			"AL_BOT_AVAILABILITY_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}

class AL_BotAvailabilityTestSuite
{
	static bool RunAll()
	{
		AL_BotAvailabilityTestState state =
			new AL_BotAvailabilityTestState();
		TestStaticDormancyDoesNotNeedArena(state);
		TestCoreMatchReadinessExcludesBots(state);
		TestModeFailureIsStickyForConfiguration(state);
		TestGenerationFailureRecoversOnNextGeneration(state);
		TestPolicyDisabledIsNonErrorState(state);
		TestHumanVoroReadinessExcludesBots(state);
		TestBotReadinessReportingDoesNotInferSpawn(state);
		TestActiveSpawnFailureDegradesWithoutRetry(state);
		TestBotReadinessReportingRequiresRealPopulation(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"AL_BOT_AVAILABILITY_TEST event=complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	protected static void TestStaticDormancyDoesNotNeedArena(
		AL_BotAvailabilityTestState state)
	{
		AL_BotAvailabilityTracker tracker = new AL_BotAvailabilityTracker();
		tracker.MarkStaticState(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DORMANT,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			"static_resources_ready",
			"authored:test"
		);
		state.Check(
			tracker.IsDormant()
				&& tracker.GetArenaId().IsEmpty()
				&& tracker.GetGeneration() == 0
				&& tracker.GetActivationAttempts() == 0,
			"static initialization reaches dormant without arena or adapter readiness"
		);
	}

	protected static void TestCoreMatchReadinessExcludesBots(
		AL_BotAvailabilityTestState state)
	{
		state.Check(
			AL_MatchDependencyPolicy.AreCoreMatchServicesReady(
				true,
				true,
				true,
				true,
				true
			),
			"core match readiness has no bot dependency"
		);
		state.Check(
			!AL_MatchDependencyPolicy.AreCoreMatchServicesReady(
				true,
				true,
				true,
				true,
				false
			),
			"human Voro routing remains a core dependency"
		);
	}

	protected static void TestModeFailureIsStickyForConfiguration(
		AL_BotAvailabilityTestState state)
	{
		AL_BotAvailabilityTracker tracker = MakeDormantTracker();
		AL_BotGenerationContext first = MakeContext(1, 11, "config:a");
		bool attempted = tracker.BeginGenerationAttempt(first);
		tracker.CompleteGenerationAttempt(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_MODE,
			"mode_contract_invalid"
		);
		AL_BotGenerationContext nextGeneration = MakeContext(
			2,
			12,
			"config:a"
		);
		AL_BotGenerationContext revisedConfiguration = MakeContext(
			2,
			12,
			"config:b"
		);
		state.Check(
			attempted
				&& tracker.GetActivationAttempts() == 1
				&& !tracker.CanAttemptGeneration(first)
				&& !tracker.CanAttemptGeneration(nextGeneration)
				&& tracker.CanAttemptGeneration(revisedConfiguration),
			"mode failure is attempted once until configuration revision changes"
		);
	}

	protected static void TestGenerationFailureRecoversOnNextGeneration(
		AL_BotAvailabilityTestState state)
	{
		AL_BotAvailabilityTracker tracker = MakeDormantTracker();
		AL_BotGenerationContext first = MakeContext(4, 21, "config:a");
		tracker.BeginGenerationAttempt(first);
		tracker.CompleteGenerationAttempt(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_GENERATION,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_GENERATION,
			"convene_marker_missing"
		);
		AL_BotGenerationContext second = MakeContext(5, 22, "config:a");
		bool secondAttempted = tracker.BeginGenerationAttempt(second);
		tracker.CompleteGenerationAttempt(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			"generation_validated"
		);
		state.Check(
			secondAttempted
				&& tracker.GetActivationAttempts() == 2
				&& tracker.IsActiveForSequence(22)
				&& !tracker.IsActiveForSequence(21),
			"generation failure is scoped and a later valid generation activates"
		);
	}

	protected static void TestPolicyDisabledIsNonErrorState(
		AL_BotAvailabilityTestState state)
	{
		AL_BotAvailabilityTracker tracker = MakeDormantTracker();
		AL_BotGenerationContext context = MakeContext(7, 31, "config:a");
		tracker.BeginGenerationAttempt(context);
		tracker.CompleteGenerationAttempt(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DISABLED_BY_POLICY,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_POLICY,
			"configuration_disables_bots"
		);
		state.Check(
			tracker.GetState()
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DISABLED_BY_POLICY
				&& tracker.GetFailureScope()
					== AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_POLICY
				&& !tracker.CanAttemptGeneration(context),
			"policy-disabled bots are explicit and attempted once without failure state"
		);
	}

	protected static void TestHumanVoroReadinessExcludesBots(
		AL_BotAvailabilityTestState state)
	{
		state.Check(
			AL_MatchDependencyPolicy.IsHumanVoroReady(
				true,
				true,
				true,
				true,
				true,
				true,
				true,
				true
			),
			"human Voro request readiness has no bot component or state input"
		);
	}

	protected static void TestBotReadinessReportingDoesNotInferSpawn(
		AL_BotAvailabilityTestState state)
	{
		bool reportedSpawn =
			AL_MatchDependencyPolicy.DidInitialBotsActuallySpawn(
				false,
				false
			);
		state.Check(
			!reportedSpawn,
			"disabled bots do not report false initial population success"
		);
	}

	protected static void TestBotReadinessReportingRequiresRealPopulation(
		AL_BotAvailabilityTestState state)
	{
		bool reportedBeforeReady =
			AL_MatchDependencyPolicy.DidInitialBotsActuallySpawn(true, false);
		bool reportedSpawn =
			AL_MatchDependencyPolicy.DidInitialBotsActuallySpawn(true, true);
		AL_BotAvailabilityTracker tracker = MakeDormantTracker();
		AL_BotGenerationContext context = MakeContext(9, 41, "config:a");
		tracker.BeginGenerationAttempt(context);
		tracker.CompleteGenerationAttempt(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			"generation_validated"
		);
		tracker.ResetToDormant("teardown", "config:a");
		state.Check(
			!reportedBeforeReady && reportedSpawn && tracker.IsDormant(),
			"bot readiness requires actual population and teardown returns dormant"
		);
	}

	protected static void TestActiveSpawnFailureDegradesWithoutRetry(
		AL_BotAvailabilityTestState state)
	{
		AL_BotAvailabilityTracker tracker = MakeDormantTracker();
		AL_BotGenerationContext context = MakeContext(8, 36, "config:a");
		tracker.BeginGenerationAttempt(context);
		tracker.CompleteGenerationAttempt(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			"generation_validated"
		);
		tracker.CompleteGenerationAttempt(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_GENERATION,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_GENERATION,
			"coordinated_spawn_failed"
		);
		state.Check(
			tracker.IsDegradedForSequence(36)
				&& !tracker.CanAttemptGeneration(context),
			"active spawn failure degrades once without retry"
		);
	}

	protected static AL_BotAvailabilityTracker MakeDormantTracker()
	{
		AL_BotAvailabilityTracker tracker = new AL_BotAvailabilityTracker();
		tracker.MarkStaticState(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DORMANT,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			"static_resources_ready",
			"config:a"
		);
		return tracker;
	}

	protected static AL_BotGenerationContext MakeContext(
		int generation,
		int sequence,
		string configRevision)
	{
		return AL_BotGenerationContext.Create(
			"vanilla",
			generation,
			sequence,
			"aggressive-loitering",
			"timed-team-deathmatch",
			configRevision
		);
	}
}
