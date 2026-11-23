class VDEP_PlayerSpawnTestState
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
			"VDEP_PLAYER_SPAWN_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}

class VDEP_PlayerSpawnDelayTestListener : VDEP_PlayerRespawnDelayListener
{
	int m_iCallCount;
	int m_iLastPlayerId;
	int m_iLastGeneration;

	override void OnRespawnDelayElapsed(int playerId, int generation)
	{
		m_iCallCount++;
		m_iLastPlayerId = playerId;
		m_iLastGeneration = generation;
	}
}

class VDEP_PlayerSpawnFinalizationTestSuite
{
	static bool RunAll()
	{
		VDEP_PlayerSpawnTestState state = new VDEP_PlayerSpawnTestState();
		TestDelayGeneration(state);
		TestDelayCancellation(state);
		TestImmediateRelease(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"VDEP_PLAYER_SPAWN_TEST event=complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	static bool RunLoadedWorld(IEntity gameMode)
	{
		VDEP_PlayerSpawnTestState state = new VDEP_PlayerSpawnTestState();
		VDEP_PlayerSpawnFinalizationHandlerComponent derived = null;
		SCR_SpawnPointSpawnHandlerComponent resolvedBase = null;
		if (gameMode)
		{
			derived = VDEP_PlayerSpawnFinalizationHandlerComponent.Cast(
				gameMode.FindComponent(
					VDEP_PlayerSpawnFinalizationHandlerComponent
				)
			);
			resolvedBase = SCR_SpawnPointSpawnHandlerComponent.Cast(
				gameMode.FindComponent(SCR_SpawnPointSpawnHandlerComponent)
			);
		}
		SCR_SpawnHandlerComponent routedHandler =
			VDEP_PlayerSpawnHandlerRouting.ResolveHandlerComponent(
				gameMode,
				resolvedBase
			);
		state.Check(derived && resolvedBase && resolvedBase != derived,
			"stock base lookup remains distinct from the authored derived handler");
		state.Check(routedHandler == derived,
			"opt-in request routing selects the authored VoroDeploy handler");
		state.Check(
			VDEP_PlayerSpawnHandlerRouting.ResolveHandlerComponent(
				null,
				resolvedBase
			) == resolvedBase,
			"request routing preserves the stock handler without an opt-in game mode"
		);

		VDEP_SpawnAnchor anchor = new VDEP_SpawnAnchor();
		anchor.m_iRequestId = 31;
		anchor.m_Entity = gameMode;
		state.Check(anchor.MatchesIdentity(31, gameMode)
			&& !anchor.MatchesIdentity(30, gameMode)
			&& !anchor.MatchesIdentity(31, null),
			"committed anchor identity requires exact request and entity");

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"VDEP_PLAYER_SPAWN_TEST event=loaded_world_complete result=%1 passed=%2 failed=%3 derived=%4 resolvedBase=%5",
			state.m_iFailed == 0,
			state.m_iPassed,
			state.m_iFailed,
			derived,
			resolvedBase,
			level: level
		);
		return state.m_iFailed == 0;
	}

	protected static void TestDelayGeneration(
		VDEP_PlayerSpawnTestState state)
	{
		VDEP_PlayerRespawnDelayController controller =
			new VDEP_PlayerRespawnDelayController();
		VDEP_PlayerSpawnDelayTestListener listener =
			new VDEP_PlayerSpawnDelayTestListener();
		int first = controller.BeginOrReuse(7, "ordinary_death", 1000, listener);
		int duplicate = controller.BeginOrReuse(
			7,
			"entity_loss",
			1000,
			listener
		);
		VDEP_PlayerRespawnDelaySnapshot snapshot = controller.GetSnapshot(7);
		state.Check(first > 0 && duplicate == first
			&& controller.IsPendingGeneration(7, first),
			"duplicate lifecycle events reuse one delay generation");
		state.Check(snapshot && snapshot.m_iGeneration == first
			&& snapshot.m_sContext == "ordinary_death"
			&& snapshot.m_iDeadlineMs - snapshot.m_iStartedAtMs == 1000,
			"delay snapshot retains first event and authoritative duration");
		state.Check(controller.CompleteGeneration(7, first, "test")
			&& listener.m_iCallCount == 1
			&& listener.m_iLastPlayerId == 7
			&& listener.m_iLastGeneration == first
			&& !controller.IsPending(7),
			"elapsed generation notifies once and removes the gate");
		state.Check(!controller.CompleteGeneration(7, first, "stale_test")
			&& listener.m_iCallCount == 1,
			"stale elapsed callback cannot notify twice");
	}

	protected static void TestDelayCancellation(
		VDEP_PlayerSpawnTestState state)
	{
		VDEP_PlayerRespawnDelayController controller =
			new VDEP_PlayerRespawnDelayController();
		VDEP_PlayerSpawnDelayTestListener listener =
			new VDEP_PlayerSpawnDelayTestListener();
		int generation = controller.BeginOrReuse(
			11,
			"ordinary_death",
			2000,
			listener
		);
		int remainingGeneration = controller.BeginOrReuse(
			12,
			"ordinary_death",
			2000,
			listener
		);
		state.Check(controller.Cancel(11, "disconnect")
			&& !controller.IsPending(11)
			&& controller.IsPendingGeneration(12, remainingGeneration)
			&& !controller.CompleteGeneration(11, generation, "late_callback")
			&& listener.m_iCallCount == 0,
			"cancelled generation rejects its callback and preserves others");
		state.Check(
			controller.CompleteGeneration(12, remainingGeneration, "test")
				&& listener.m_iCallCount == 1
				&& listener.m_iLastPlayerId == 12,
			"remaining delay generation can still complete after reschedule"
		);
	}

	protected static void TestImmediateRelease(
		VDEP_PlayerSpawnTestState state)
	{
		VDEP_PlayerRespawnDelayController controller =
			new VDEP_PlayerRespawnDelayController();
		VDEP_PlayerSpawnDelayTestListener listener =
			new VDEP_PlayerSpawnDelayTestListener();
		int generation = controller.BeginOrReuse(
			23,
			"ordinary_death",
			3000,
			listener
		);
		state.Check(controller.ReleaseNow(23, "round_start")
			&& listener.m_iCallCount == 1
			&& listener.m_iLastGeneration == generation
			&& !controller.IsPending(23),
			"phase release opens the existing generation immediately");
	}
}
