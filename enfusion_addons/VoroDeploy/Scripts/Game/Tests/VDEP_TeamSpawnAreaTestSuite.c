// World-free policy, composition, and intersection tests for team spawn areas.
// The suite deliberately uses no named entity seeds, so it can run anywhere the
// existing geometry fixtures run.

class VDEP_TeamSpawnAreaTestState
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
			"VDEP_TEAM_SPAWN_AREA_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}

// Test double for an area supplied by an external authoritative provider.
// Such an area may define the arena boundary, but must never be nested inside
// a team-specific binding or another arena override.
class VDEP_TestOverallAreaProvider : VDEP_PlayAreaCircle
{
	override bool IsOverallAreaProviderOnly()
	{
		return true;
	}
}

class VDEP_TeamSpawnAreaTestSuite
{
	static bool RunAll()
	{
		VDEP_TeamSpawnAreaTestState state = new VDEP_TeamSpawnAreaTestState();
		TestDisabledAndMissingBindings(state);
		TestTeamlessBindingRouting(state);
		TestRoundStartRouting(state);
		TestMixedBoundAndRandomTeams(state);
		TestMultipleRegionsForOneTeam(state);
		TestRankedRegionQueries(state);
		TestOverallBoundaryBufferAndCrossBorderAuthoring(state);
		TestExclusiveAndNoSpawnAreas(state);
		TestBotSpawnRegions(state);
		VDEP_ExactPadRoutingTestSuite.Run(state);
		TestPerTeamCapacityBehavior(state);
		TestArenaOverallOverride(state);
		TestIntersectionFailsClosed(state);
		TestInvalidPublishedConfiguration(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"VDEP_TEAM_SPAWN_AREA_TEST event=complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	protected static void TestTeamlessBindingRouting(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 200);
		array<ref VDEP_TeamSpawnRegionBinding> namedRegions = {};
		namedRegions.Insert(MakeRegion(
			"named-exclusive",
			MakeCircle(Vector(50, 0, 0), 25),
			0,
			true
		));
		VDEP_TeamSpawnAreaBinding named = MakeRegionBinding(
			"1",
			namedRegions
		);
		VDEP_TeamSpawnAreaBinding teamless = MakeTeamlessBinding(
			MakeCircle(Vector(90, 0, 0), 35)
		);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(named);
		bindings.Insert(teamless);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"teamless-routing",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			bindings
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);

		VDEP_EffectiveSpawnAreaQuery teamlessQuery;
		VDEP_ESpawnFailure teamlessFailure;
		state.Check(router.AcquireForAffiliation(
			arena,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			overall,
			MakeActor(),
			teamlessQuery,
			teamlessFailure),
			"teamless request acquires its explicit zone");
		state.Check(teamlessQuery && teamlessQuery.m_bTeamSpawnAreaApplied
			&& teamlessQuery.m_Area.Contains(Vector(90, 0, 0))
			&& teamlessQuery.IsPositionExcluded(Vector(65, 0, 0)),
			"teamless route cannot use a named team's exclusive binding");

		VDEP_EffectiveSpawnAreaQuery namedQuery;
		VDEP_ESpawnFailure namedFailure;
		state.Check(router.AcquireForAffiliation(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"1",
			overall,
			MakeActor(),
			namedQuery,
			namedFailure),
			"named request still acquires only its named-team zone");
		state.Check(namedQuery && namedQuery.m_Area.Contains(Vector(50, 0, 0))
			&& !namedQuery.m_Area.Contains(Vector(90, 0, 0)),
			"named-team and teamless bindings remain isolated");

		VDEP_SpawnArenaConfig missing = MakeArena(
			"teamless-missing",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			null
		);
		VDEP_TeamSpawnAreaRouter missingRouter = CompileOne(missing);
		VDEP_EffectiveSpawnAreaQuery missingQuery;
		VDEP_ESpawnFailure missingFailure;
		state.Check(!missingRouter.AcquireForAffiliation(
			missing,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			overall,
			MakeActor(),
			missingQuery,
			missingFailure)
			&& missingFailure == VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING,
			"required teamless route fails when no teamless zone is authored");
	}

	protected static void TestRoundStartRouting(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 250);
		VDEP_TeamSpawnRegionBinding ordinary = MakeRegion(
			"ordinary",
			MakeCircle(Vector(-80, 0, 0), 30),
			0
		);
		VDEP_TeamSpawnRegionBinding reusableStart = MakeRegion(
			"reusable-start",
			MakeCircle(Vector(80, 0, 0), 30),
			10,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD
		);
		array<ref VDEP_TeamSpawnRegionBinding> reusableRegions = {};
		reusableRegions.Insert(ordinary);
		reusableRegions.Insert(reusableStart);
		VDEP_TeamSpawnAreaBinding reusableBinding = MakeRegionBinding(
			"reusable",
			reusableRegions,
			VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM
		);
		array<ref VDEP_TeamSpawnAreaBinding> reusableBindings = {};
		reusableBindings.Insert(reusableBinding);
		array<ref VDEP_TeamSpawnRegionBinding> otherStartRegions = {};
		otherStartRegions.Insert(MakeRegion(
			"other-start",
			MakeCircle(Vector(160, 0, 0), 20),
			0,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		reusableBindings.Insert(MakeRegionBinding(
			"other-team",
			otherStartRegions
		));
		VDEP_SpawnArenaConfig reusableArena = MakeArena(
			"round-start-reusable",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			reusableBindings
		);
		VDEP_TeamSpawnAreaRouter reusableRouter = CompileOne(reusableArena);

		VDEP_EffectiveSpawnAreaQuery roundStartQuery;
		VDEP_ESpawnFailure roundStartFailure;
		state.Check(reusableRouter.AcquireForAffiliationAtTiming(
			reusableArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"reusable",
			VDEP_ESpawnTiming.ROUND_START,
			overall,
			MakeActor(),
			roundStartQuery,
			roundStartFailure),
			"each team may compile and acquire its own round-start region");
		state.Check(roundStartQuery
			&& roundStartQuery.m_aRegions.Count() == 1
			&& roundStartQuery.m_eTiming == VDEP_ESpawnTiming.ROUND_START
			&& roundStartQuery.m_aRegions[0].m_sRegionKey
				== "reusable-start"
			&& roundStartQuery.m_Area.Contains(Vector(80, 0, 0))
			&& !roundStartQuery.m_Area.Contains(Vector(-80, 0, 0)),
			"round-start route cannot use the team's ordinary regions");
		state.Check(roundStartQuery
			&& roundStartQuery.m_eCapacityBehavior
				== VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY,
			"round-start route cannot fall back outside its designated region");
		VDEP_EffectiveSpawnAreaQuery escapedRoundStartQuery;
		VDEP_ESpawnFailure escapedRoundStartFailure;
		// Prove fallback rejects request timing directly rather than relying on
		// the round-start query's normal WAIT_FOR_CAPACITY override.
		roundStartQuery.m_eCapacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM;
		state.Check(!reusableRouter.AcquireOverallCapacityFallback(
			roundStartQuery,
			overall,
			MakeActor(),
			escapedRoundStartQuery,
			escapedRoundStartFailure)
			&& escapedRoundStartFailure == VDEP_ESpawnFailure.INVALID_REQUEST,
			"round-start capacity fallback is rejected by the router");
		state.Check(reusableBinding.IsPositionOnlyInInactiveRegions(
			VDEP_ESpawnTiming.ROUND_START,
			false,
			Vector(-80, 0, 0))
			&& !reusableBinding.IsPositionOnlyInInactiveRegions(
				VDEP_ESpawnTiming.ROUND_START,
				false,
				Vector(80, 0, 0))
			&& !reusableBinding.IsPositionOnlyInInactiveRegions(
				VDEP_ESpawnTiming.ROUND_START,
				false,
				Vector(220, 0, 0)),
			"binding-wide named positions ignore only inactive sibling regions");

		VDEP_EffectiveSpawnAreaQuery reusableStandardQuery;
		VDEP_ESpawnFailure reusableStandardFailure;
		state.Check(reusableRouter.Acquire(
			reusableArena,
			"reusable",
			overall,
			MakeActor(),
			reusableStandardQuery,
			reusableStandardFailure)
			&& reusableStandardQuery.m_aRegions.Count() == 2,
			"reusable round-start region remains available to standard spawns");

		VDEP_TeamSpawnRegionBinding standardOnly = MakeRegion(
			"standard-only",
			MakeCircle(Vector(-70, 0, 0), 25),
			0
		);
		VDEP_TeamSpawnRegionBinding oneTimeStart = MakeRegion(
			"one-time-start",
			MakeCircle(Vector(70, 0, 0), 25),
			0,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		);
		array<ref VDEP_TeamSpawnRegionBinding> oneTimeRegions = {};
		oneTimeRegions.Insert(standardOnly);
		oneTimeRegions.Insert(oneTimeStart);
		VDEP_TeamSpawnAreaBinding oneTimeBinding = MakeRegionBinding(
			"one-time",
			oneTimeRegions
		);
		array<ref VDEP_TeamSpawnAreaBinding> oneTimeBindings = {};
		oneTimeBindings.Insert(oneTimeBinding);
		VDEP_SpawnArenaConfig oneTimeArena = MakeArena(
			"round-start-one-time",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			oneTimeBindings
		);
		VDEP_TeamSpawnAreaRouter oneTimeRouter = CompileOne(oneTimeArena);

		VDEP_EffectiveSpawnAreaQuery oneTimeStartQuery;
		VDEP_ESpawnFailure oneTimeStartFailure;
		state.Check(oneTimeRouter.AcquireForAffiliationAtTiming(
			oneTimeArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"one-time",
			VDEP_ESpawnTiming.ROUND_START,
			overall,
			MakeActor(),
			oneTimeStartQuery,
			oneTimeStartFailure)
			&& oneTimeStartQuery.m_Area.Contains(Vector(70, 0, 0))
			&& !oneTimeStartQuery.m_Area.Contains(Vector(-70, 0, 0)),
			"one-time region is used for its team's round start");

		VDEP_EffectiveSpawnAreaQuery oneTimeStandardQuery;
		VDEP_ESpawnFailure oneTimeStandardFailure;
		state.Check(oneTimeRouter.Acquire(
			oneTimeArena,
			"one-time",
			overall,
			MakeActor(),
			oneTimeStandardQuery,
			oneTimeStandardFailure)
			&& oneTimeStandardQuery.m_Area.Contains(Vector(-70, 0, 0))
			&& !oneTimeStandardQuery.m_Area.Contains(Vector(70, 0, 0))
			&& oneTimeStandardQuery.IsPositionExcluded(Vector(70, 0, 0)),
			"one-time region is excluded from later standard spawns");
		state.Check(oneTimeBinding.IsPositionOnlyInInactiveRegions(
			VDEP_ESpawnTiming.STANDARD,
			false,
			Vector(70, 0, 0))
			&& !oneTimeBinding.IsPositionOnlyInInactiveRegions(
				VDEP_ESpawnTiming.STANDARD,
				false,
				Vector(-70, 0, 0)),
			"standard named positions ignore only the round-start-only region");

		array<ref VDEP_TeamSpawnRegionBinding> startOnlyRegions = {};
		startOnlyRegions.Insert(MakeRegion(
			"start-only",
			MakeCircle(Vector(100, 0, 0), 20),
			0,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		array<ref VDEP_TeamSpawnAreaBinding> startOnlyBindings = {};
		startOnlyBindings.Insert(MakeRegionBinding(
			"start-only",
			startOnlyRegions
		));
		VDEP_SpawnArenaConfig startOnlyArena = MakeArena(
			"round-start-without-standard-zone",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			startOnlyBindings
		);
		VDEP_TeamSpawnAreaRouter startOnlyRouter = CompileOne(startOnlyArena);
		VDEP_EffectiveSpawnAreaQuery afterStartQuery;
		VDEP_ESpawnFailure afterStartFailure;
		state.Check(startOnlyRouter.Acquire(
			startOnlyArena,
			"start-only",
			overall,
			MakeActor(),
			afterStartQuery,
			afterStartFailure)
			&& afterStartQuery.m_eStatus
				== VDEP_ETeamSpawnAreaStatus.UNBOUND_RANDOM
			&& afterStartQuery.IsPositionExcluded(Vector(100, 0, 0)),
			"start-only binding returns to general random after round start");

		VDEP_TeamSpawnAreaBinding ordinaryOnlyBinding =
			MakeSingleRegionBinding(
				"ordinary-only",
				MakeCircle(vector.Zero, 25)
			);
		array<ref VDEP_TeamSpawnAreaBinding> ordinaryOnlyBindings = {};
		ordinaryOnlyBindings.Insert(ordinaryOnlyBinding);
		VDEP_SpawnArenaConfig ordinaryOnlyArena = MakeArena(
			"round-start-missing",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			ordinaryOnlyBindings
		);
		VDEP_TeamSpawnAreaRouter ordinaryOnlyRouter =
			CompileOne(ordinaryOnlyArena);
		VDEP_EffectiveSpawnAreaQuery missingStartQuery;
		VDEP_ESpawnFailure missingStartFailure;
		state.Check(ordinaryOnlyRouter.AcquireForAffiliationAtTiming(
			ordinaryOnlyArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"ordinary-only",
			VDEP_ESpawnTiming.ROUND_START,
			overall,
			MakeActor(),
			missingStartQuery,
			missingStartFailure)
			&& missingStartQuery
			&& missingStartQuery.m_eTiming == VDEP_ESpawnTiming.STANDARD
			&& missingStartQuery.m_Area.Contains(vector.Zero),
			"round start without a special destination uses normal automatic placement");

		array<string> padOnlyTeamKeys = {};
		padOnlyTeamKeys.Insert("pad-only");
		array<ref VDEP_SpawnPadBinding> padOnlyPads = {};
		padOnlyPads.Insert(MakePad(
			"pad-only-start",
			Vector(70, 0, 0),
			false,
			false,
			padOnlyTeamKeys,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		array<ref VDEP_TeamSpawnAreaBinding> padOnlyBindings = {};
		padOnlyBindings.Insert(MakeSingleRegionBinding(
			"pad-only",
			MakeCircle(Vector(-70, 0, 0), 25)
		));
		VDEP_SpawnArenaConfig padOnlyArena = new VDEP_SpawnArenaConfig();
		padOnlyArena.ConfigureForTests(
			"round-start-pad-only",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			padOnlyBindings,
			null,
			null,
			3,
			padOnlyPads
		);
		VDEP_TeamSpawnAreaRouter padOnlyRouter = CompileOne(padOnlyArena);
		array<ref VDEP_EffectiveSpawnPadQuery> padOnlyQueries;
		VDEP_ESpawnFailure padOnlyPadFailure;
		VDEP_EffectiveSpawnAreaQuery padOnlyOverflowQuery;
		VDEP_ESpawnFailure padOnlyOverflowFailure;
		state.Check(padOnlyRouter.AcquireEligiblePads(
			padOnlyArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"pad-only",
			VDEP_ESpawnTiming.ROUND_START,
			"",
			overall,
			MakeActor(),
			padOnlyQueries,
			padOnlyPadFailure)
			&& padOnlyQueries.Count() == 1
			&& padOnlyQueries[0].m_sPadKey == "pad-only-start",
			"pad-only round start exposes its designated pad");
		state.Check(padOnlyRouter.AcquireForAffiliationAtTiming(
			padOnlyArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"pad-only",
			VDEP_ESpawnTiming.ROUND_START,
			overall,
			MakeActor(),
			padOnlyOverflowQuery,
			padOnlyOverflowFailure)
			&& padOnlyOverflowQuery.m_eTiming == VDEP_ESpawnTiming.STANDARD
			&& padOnlyOverflowQuery.m_bPreferNearAnchor
			&& padOnlyOverflowQuery.m_Area.Contains(Vector(-70, 0, 0)),
			"pad-only round start overflows through the team's normal effective area");
	}

	protected static void TestRankedRegionQueries(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_TeamSpawnRegionBinding preferred = MakeRegion(
			"preferred",
			MakeCircle(Vector(-80, 0, 0), 35),
			10
		);
		VDEP_TeamSpawnRegionBinding fallback = MakeRegion(
			"fallback",
			MakeCircle(Vector(80, 0, 0), 35),
			2
		);
		array<ref VDEP_TeamSpawnRegionBinding> regions = {};
		regions.Insert(preferred);
		regions.Insert(fallback);
		VDEP_TeamSpawnAreaBinding binding = MakeRegionBinding("1", regions);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(binding);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"ranked",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);
		VDEP_EffectiveSpawnAreaQuery query;
		VDEP_ESpawnFailure failure;
		state.Check(router.Acquire(
			arena,
			"1",
			MakeCircle(vector.Zero, 200),
			MakeActor(),
			query,
			failure),
			"ranked team regions acquire as one binding");
		state.Check(query && query.m_aRegions.Count() == 2,
			"ranked query retains each region independently");
		state.Check(query
			&& query.m_aRegions[0].m_iPriority == 10
			&& query.m_aRegions[1].m_iPriority == 2,
			"region priorities survive routing");
		state.Check(query
			&& query.m_Area.Contains(Vector(-80, 0, 0))
			&& query.m_Area.Contains(Vector(80, 0, 0)),
			"ranked regions still expose an all-regions fallback union");
	}

	protected static void TestExclusiveAndNoSpawnAreas(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_TeamSpawnRegionBinding teamOneRegion = MakeRegion(
			"team-one-exclusive",
			MakeCircle(Vector(-80, 0, 0), 35),
			5,
			true
		);
		array<ref VDEP_TeamSpawnRegionBinding> teamOneRegions = {};
		teamOneRegions.Insert(teamOneRegion);
		VDEP_TeamSpawnAreaBinding teamOne = MakeRegionBinding(
			"1",
			teamOneRegions
		);

		VDEP_TeamSpawnRegionBinding teamTwoRegion = MakeRegion(
			"team-two",
			MakeCircle(Vector(80, 0, 0), 35),
			5
		);
		array<ref VDEP_TeamSpawnRegionBinding> teamTwoRegions = {};
		teamTwoRegions.Insert(teamTwoRegion);
		VDEP_TeamSpawnAreaBinding teamTwo = MakeRegionBinding(
			"2",
			teamTwoRegions,
			VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM
		);

		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(teamOne);
		bindings.Insert(teamTwo);
		VDEP_NoSpawnAreaBinding noSpawn = new VDEP_NoSpawnAreaBinding();
		noSpawn.ConfigureForTests(
			"global-no-spawn",
			MakeCircle(vector.Zero, 20),
			VDEP_ENoSpawnAreaMode.BLOCK_ALL_SPAWNS
		);
		VDEP_NoSpawnAreaBinding generalRandomBlock =
			new VDEP_NoSpawnAreaBinding();
		generalRandomBlock.ConfigureForTests(
			"general-random-no-spawn",
			MakeCircle(Vector(80, 0, 0), 20),
			VDEP_ENoSpawnAreaMode.BLOCK_GENERAL_RANDOM
		);
		array<ref VDEP_NoSpawnAreaBinding> noSpawnAreas = {};
		noSpawnAreas.Insert(noSpawn);
		noSpawnAreas.Insert(generalRandomBlock);
		VDEP_SpawnArenaConfig arena = new VDEP_SpawnArenaConfig();
		arena.ConfigureForTests(
			"exclusions",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings,
			null,
			noSpawnAreas
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 200);

		VDEP_EffectiveSpawnAreaQuery teamOneQuery;
		VDEP_ESpawnFailure teamOneFailure;
		state.Check(router.Acquire(
			arena, "1", overall, MakeActor(), teamOneQuery, teamOneFailure),
			"exclusive region owner acquires");
		state.Check(teamOneQuery
			&& !teamOneQuery.IsPositionExcluded(Vector(-80, 0, 0))
			&& teamOneQuery.IsPositionExcluded(vector.Zero)
			&& !teamOneQuery.IsPositionExcluded(Vector(80, 0, 0)),
			"bound spawn ignores general-random blocking while all-route blocking applies");

		VDEP_EffectiveSpawnAreaQuery teamTwoQuery;
		VDEP_ESpawnFailure teamTwoFailure;
		state.Check(router.Acquire(
			arena, "2", overall, MakeActor(), teamTwoQuery, teamTwoFailure),
			"other bound team acquires around exclusions");
		state.Check(teamTwoQuery
			&& teamTwoQuery.IsPositionExcluded(Vector(-80, 0, 0))
			&& teamTwoQuery.IsPositionExcluded(vector.Zero)
			&& !teamTwoQuery.IsPositionExcluded(Vector(80, 0, 0)),
			"other team sees exclusive and global hard exclusions");

		VDEP_EffectiveSpawnAreaQuery unboundQuery;
		VDEP_ESpawnFailure unboundFailure;
		state.Check(router.Acquire(
			arena, "3", overall, MakeActor(), unboundQuery, unboundFailure),
			"overall-random team acquires around exclusions");
		state.Check(unboundQuery
			&& unboundQuery.IsPositionExcluded(Vector(-80, 0, 0))
			&& unboundQuery.IsPositionExcluded(vector.Zero)
			&& unboundQuery.IsPositionExcluded(Vector(80, 0, 0)),
			"exclusive, all-route, and general-random rules constrain random teams");

		VDEP_EffectiveSpawnAreaQuery overallFallback;
		VDEP_ESpawnFailure overallFallbackFailure;
		state.Check(router.AcquireOverallCapacityFallback(
			teamTwoQuery,
			overall,
			MakeActor(),
			overallFallback,
			overallFallbackFailure),
			"capacity fallback reacquires overall area with exclusions");
		state.Check(overallFallback
			&& overallFallback.IsPositionExcluded(Vector(-80, 0, 0))
			&& overallFallback.IsPositionExcluded(vector.Zero)
			&& overallFallback.IsPositionExcluded(Vector(80, 0, 0)),
			"overall fallback cannot bypass general-random, exclusive, or all-route areas");
	}

	// Regions closed to bots: a bot request neither targets nor lands in them
	// (its own team's or another's), a human request never notices them, and a
	// humans-only designated round-start region sends the team's bots down the
	// ordinary route. A team whose every region is humans-only treats bot
	// requests like a team with no ordinary region.
	protected static void TestBotSpawnRegions(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 250);
		VDEP_TeamSpawnRegionBinding humansOnly = MakeRegion(
			"humans-only",
			MakeCircle(Vector(-80, 0, 0), 30),
			10,
			false,
			VDEP_ERoundStartRegionUsage.STANDARD,
			VDEP_ERegionSpawners.PLAYERS_ONLY
		);
		VDEP_TeamSpawnRegionBinding shared = MakeRegion(
			"shared",
			MakeCircle(Vector(80, 0, 0), 30),
			0
		);
		state.Check(shared.m_eAllowedSpawns == VDEP_ERegionSpawners.BOTS_AND_PLAYERS
			&& humansOnly.m_eAllowedSpawns == VDEP_ERegionSpawners.PLAYERS_ONLY
			&& shared.IsEligibleForRequest(VDEP_ESpawnTiming.STANDARD, true)
			&& humansOnly.IsEligibleForRequest(VDEP_ESpawnTiming.STANDARD, false)
			&& !humansOnly.IsEligibleForRequest(VDEP_ESpawnTiming.STANDARD, true),
			"regions allow bot spawns unless told otherwise");

		// A bots-only region is the mirror: bots use it, and players neither
		// target it nor land in it.
		VDEP_TeamSpawnRegionBinding botsOnly = MakeRegion(
			"bots-only",
			MakeCircle(Vector(-80, 0, 0), 30),
			0,
			false,
			VDEP_ERoundStartRegionUsage.STANDARD,
			VDEP_ERegionSpawners.BOTS_ONLY
		);
		state.Check(botsOnly.IsEligibleForRequest(VDEP_ESpawnTiming.STANDARD, true)
			&& !botsOnly.IsEligibleForRequest(VDEP_ESpawnTiming.STANDARD, false),
			"a bots-only region takes bots and refuses players");
		array<ref VDEP_TeamSpawnRegionBinding> splitRegions = {};
		splitRegions.Insert(botsOnly);
		splitRegions.Insert(MakeRegion(
			"players-only",
			MakeCircle(Vector(80, 0, 0), 30),
			0,
			false,
			VDEP_ERoundStartRegionUsage.STANDARD,
			VDEP_ERegionSpawners.PLAYERS_ONLY
		));
		array<ref VDEP_TeamSpawnAreaBinding> splitBindings = {};
		splitBindings.Insert(MakeRegionBinding("split", splitRegions));
		VDEP_SpawnArenaConfig splitArena = MakeArena(
			"split-spawns",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			splitBindings
		);
		VDEP_TeamSpawnAreaRouter splitRouter = CompileOne(splitArena);
		VDEP_EffectiveSpawnAreaQuery splitPlayer;
		VDEP_EffectiveSpawnAreaQuery splitBot;
		VDEP_ESpawnFailure splitFailure;
		state.Check(splitRouter.AcquireForAffiliationAtTiming(
			splitArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"split",
			VDEP_ESpawnTiming.STANDARD,
			overall,
			MakeActor(),
			splitPlayer,
			splitFailure)
			&& splitPlayer.m_aRegions.Count() == 1
			&& splitPlayer.m_aRegions[0].m_sRegionKey == "players-only"
			&& splitPlayer.IsPositionExcluded(Vector(-80, 0, 0))
			&& splitRouter.AcquireForAffiliationAtTiming(
				splitArena,
				VDEP_ESpawnAffiliation.NAMED_TEAM,
				"split",
				VDEP_ESpawnTiming.STANDARD,
				overall,
				MakeActor(),
				splitBot,
				splitFailure,
				true)
			&& splitBot.m_aRegions.Count() == 1
			&& splitBot.m_aRegions[0].m_sRegionKey == "bots-only"
			&& splitBot.IsPositionExcluded(Vector(80, 0, 0)),
			"a team split between a bots-only and a players-only region sends each to its own");
		array<ref VDEP_TeamSpawnRegionBinding> mixedRegions = {};
		mixedRegions.Insert(humansOnly);
		mixedRegions.Insert(shared);
		VDEP_TeamSpawnAreaBinding mixed = MakeRegionBinding(
			"mixed",
			mixedRegions,
			VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM
		);
		array<ref VDEP_TeamSpawnRegionBinding> otherRegions = {};
		otherRegions.Insert(MakeRegion(
			"other-region",
			MakeCircle(Vector(0, 0, 150), 25),
			0
		));
		VDEP_TeamSpawnAreaBinding other = MakeRegionBinding(
			"other",
			otherRegions
		);
		array<ref VDEP_TeamSpawnRegionBinding> startRegions = {};
		startRegions.Insert(MakeRegion(
			"humans-only-start",
			MakeCircle(Vector(0, 0, -150), 25),
			5,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD,
			VDEP_ERegionSpawners.PLAYERS_ONLY
		));
		startRegions.Insert(MakeRegion(
			"ordinary",
			MakeCircle(Vector(-150, 0, -100), 25),
			0
		));
		VDEP_TeamSpawnAreaBinding start = MakeRegionBinding(
			"start",
			startRegions
		);
		array<ref VDEP_TeamSpawnRegionBinding> onlyHumansRegions = {};
		onlyHumansRegions.Insert(MakeRegion(
			"only-humans-region",
			MakeCircle(Vector(150, 0, -100), 25),
			0,
			false,
			VDEP_ERoundStartRegionUsage.STANDARD,
			VDEP_ERegionSpawners.PLAYERS_ONLY
		));
		VDEP_TeamSpawnAreaBinding onlyHumans = MakeRegionBinding(
			"only-humans",
			onlyHumansRegions
		);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(mixed);
		bindings.Insert(other);
		bindings.Insert(start);
		bindings.Insert(onlyHumans);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"bot-spawns",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);

		VDEP_EffectiveSpawnAreaQuery humanQuery;
		VDEP_ESpawnFailure humanFailure;
		state.Check(router.AcquireForAffiliationAtTiming(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"mixed",
			VDEP_ESpawnTiming.STANDARD,
			overall,
			MakeActor(),
			humanQuery,
			humanFailure)
			&& humanQuery.m_aRegions.Count() == 2
			&& !humanQuery.m_bAIControlled
			&& humanQuery.m_Area.Contains(Vector(-80, 0, 0))
			&& humanQuery.m_Area.Contains(Vector(80, 0, 0))
			&& !humanQuery.IsPositionExcluded(Vector(-80, 0, 0)),
			"a human request uses every region of its team");

		VDEP_EffectiveSpawnAreaQuery botQuery;
		VDEP_ESpawnFailure botFailure;
		state.Check(router.AcquireForAffiliationAtTiming(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"mixed",
			VDEP_ESpawnTiming.STANDARD,
			overall,
			MakeActor(),
			botQuery,
			botFailure,
			true)
			&& botQuery.m_bAIControlled
			&& botQuery.m_eStatus == VDEP_ETeamSpawnAreaStatus.BOUND
			&& botQuery.m_aRegions.Count() == 1
			&& botQuery.m_aRegions[0].m_sRegionKey == "shared"
			&& botQuery.m_Area.Contains(Vector(80, 0, 0))
			&& !botQuery.m_Area.Contains(Vector(-80, 0, 0)),
			"a bot request is routed only to regions that allow bots");
		state.Check(botQuery
			&& botQuery.IsPositionExcluded(Vector(-80, 0, 0))
			&& !botQuery.IsPositionExcluded(Vector(80, 0, 0)),
			"a humans-only region is excluded for its own team's bots");

		VDEP_EffectiveSpawnAreaQuery botFallback;
		VDEP_ESpawnFailure botFallbackFailure;
		state.Check(router.AcquireOverallCapacityFallback(
			botQuery,
			overall,
			MakeActor(),
			botFallback,
			botFallbackFailure)
			&& botFallback.m_bAIControlled
			&& botFallback.IsPositionExcluded(Vector(-80, 0, 0))
			&& !botFallback.IsPositionExcluded(vector.Zero),
			"a bot's capacity fallback still never lands in a humans-only region");

		VDEP_EffectiveSpawnAreaQuery otherBotQuery;
		VDEP_ESpawnFailure otherBotFailure;
		VDEP_EffectiveSpawnAreaQuery otherHumanQuery;
		VDEP_ESpawnFailure otherHumanFailure;
		state.Check(router.AcquireForAffiliationAtTiming(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"other",
			VDEP_ESpawnTiming.STANDARD,
			overall,
			MakeActor(),
			otherBotQuery,
			otherBotFailure,
			true)
			&& otherBotQuery.IsPositionExcluded(Vector(-80, 0, 0))
			&& router.AcquireForAffiliationAtTiming(
				arena,
				VDEP_ESpawnAffiliation.NAMED_TEAM,
				"other",
				VDEP_ESpawnTiming.STANDARD,
				overall,
				MakeActor(),
				otherHumanQuery,
				otherHumanFailure)
			&& !otherHumanQuery.IsPositionExcluded(Vector(-80, 0, 0)),
			"a humans-only region keeps out every team's bots but not their humans");

		state.Check(mixed.IsPositionOnlyInInactiveRegions(
			VDEP_ESpawnTiming.STANDARD,
			true,
			Vector(-80, 0, 0))
			&& !mixed.IsPositionOnlyInInactiveRegions(
				VDEP_ESpawnTiming.STANDARD,
				false,
				Vector(-80, 0, 0))
			&& !mixed.IsPositionOnlyInInactiveRegions(
				VDEP_ESpawnTiming.STANDARD,
				true,
				Vector(80, 0, 0)),
			"named positions inside a humans-only region are ignored for bots only");

		VDEP_EffectiveSpawnAreaQuery humanStartQuery;
		VDEP_ESpawnFailure humanStartFailure;
		state.Check(router.AcquireForAffiliationAtTiming(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"start",
			VDEP_ESpawnTiming.ROUND_START,
			overall,
			MakeActor(),
			humanStartQuery,
			humanStartFailure)
			&& humanStartQuery.m_eTiming == VDEP_ESpawnTiming.ROUND_START
			&& humanStartQuery.m_aRegions.Count() == 1
			&& humanStartQuery.m_aRegions[0].m_sRegionKey
				== "humans-only-start",
			"humans start the round in their designated region");
		VDEP_EffectiveSpawnAreaQuery botStartQuery;
		VDEP_ESpawnFailure botStartFailure;
		state.Check(router.AcquireForAffiliationAtTiming(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"start",
			VDEP_ESpawnTiming.ROUND_START,
			overall,
			MakeActor(),
			botStartQuery,
			botStartFailure,
			true)
			&& botStartQuery.m_eTiming == VDEP_ESpawnTiming.STANDARD
			&& botStartQuery.m_aRegions.Count() == 1
			&& botStartQuery.m_aRegions[0].m_sRegionKey == "ordinary"
			&& botStartQuery.IsPositionExcluded(Vector(0, 0, -150)),
			"bots whose designated round-start region is humans-only take the ordinary route");

		VDEP_EffectiveSpawnAreaQuery unboundBotQuery;
		VDEP_ESpawnFailure unboundBotFailure;
		state.Check(router.AcquireForAffiliationAtTiming(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"only-humans",
			VDEP_ESpawnTiming.STANDARD,
			overall,
			MakeActor(),
			unboundBotQuery,
			unboundBotFailure,
			true)
			&& unboundBotQuery.m_eStatus
				== VDEP_ETeamSpawnAreaStatus.UNBOUND_RANDOM
			&& unboundBotQuery.IsPositionExcluded(Vector(150, 0, -100)),
			"a team whose every region is humans-only sends bots to overall random under USE_WHEN_BOUND");

		array<ref VDEP_TeamSpawnRegionBinding> requiredRegions = {};
		requiredRegions.Insert(MakeRegion(
			"required-only-humans-region",
			MakeCircle(Vector(150, 0, -100), 25),
			0,
			false,
			VDEP_ERoundStartRegionUsage.STANDARD,
			VDEP_ERegionSpawners.PLAYERS_ONLY
		));
		array<ref VDEP_TeamSpawnAreaBinding> requiredBindings = {};
		requiredBindings.Insert(MakeRegionBinding(
			"only-humans",
			requiredRegions
		));
		VDEP_SpawnArenaConfig requiredArena = MakeArena(
			"bot-spawns-required",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			requiredBindings
		);
		VDEP_TeamSpawnAreaRouter requiredRouter = CompileOne(requiredArena);
		VDEP_EffectiveSpawnAreaQuery requiredBotQuery;
		VDEP_ESpawnFailure requiredBotFailure;
		state.Check(!requiredRouter.AcquireForAffiliationAtTiming(
			requiredArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"only-humans",
			VDEP_ESpawnTiming.STANDARD,
			overall,
			MakeActor(),
			requiredBotQuery,
			requiredBotFailure,
			true)
			&& requiredBotFailure
				== VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING,
			"a team whose every region is humans-only fails bot requests under REQUIRE_BINDING");
	}

	protected static void TestOverallBoundaryBufferAndCrossBorderAuthoring(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 100);
		VDEP_PlayAreaCircle crossBorderTeam = MakeCircle(
			Vector(90, 0, 0),
			20
		);
		VDEP_TeamSpawnAreaBinding team = MakeSingleRegionBinding(
			"1",
			crossBorderTeam
		);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(team);

		VDEP_PlayAreaCircle crossBorderNoSpawn = MakeCircle(
			Vector(98, 0, 0),
			10
		);
		VDEP_NoSpawnAreaBinding generalRandomBlock =
			new VDEP_NoSpawnAreaBinding();
		generalRandomBlock.ConfigureForTests(
			"cross-border-general-random",
			crossBorderNoSpawn,
			VDEP_ENoSpawnAreaMode.BLOCK_GENERAL_RANDOM
		);
		array<ref VDEP_NoSpawnAreaBinding> noSpawnAreas = {};
		noSpawnAreas.Insert(generalRandomBlock);

		VDEP_SpawnArenaConfig arena = new VDEP_SpawnArenaConfig();
		arena.ConfigureForTests(
			"cross-border",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings,
			null,
			noSpawnAreas,
			3
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);
		VDEP_SpawnActorProfile actor = MakeActor();

		VDEP_EffectiveSpawnAreaQuery boundQuery;
		VDEP_ESpawnFailure boundFailure;
		state.Check(router.Acquire(
			arena,
			"1",
			overall,
			actor,
			boundQuery,
			boundFailure),
			"team region authored across overall border remains usable");
		state.Check(crossBorderTeam.Contains(Vector(105, 0, 0))
			&& boundQuery
			&& !boundQuery.m_Area.Contains(Vector(100.1, 0, 0)),
			"cross-border authoring never permits a spawn outside overall area");

		vector boundWitness;
		bool foundBoundWitness = boundQuery
			&& boundQuery.m_Area.FindNearestInterior(
				Vector(99, 0, 0),
				actor.GetBoundaryClearance(),
				boundWitness
			);
		state.Check(foundBoundWitness
			&& overall.DistanceToEdge(boundWitness) + 0.001 >= 3,
			"bound spawn origin observes configured three-metre overall buffer");
		state.Check(boundQuery
			&& !boundQuery.IsPositionExcluded(Vector(92, 0, 0)),
			"bound team spawn ignores an overlapping general-random block");

		VDEP_EffectiveSpawnAreaQuery randomQuery;
		VDEP_ESpawnFailure randomFailure;
		state.Check(router.Acquire(
			arena,
			"3",
			overall,
			actor,
			randomQuery,
			randomFailure),
			"unbound random route acquires the buffered overall area");
		vector randomWitness;
		bool foundRandomWitness = randomQuery
			&& randomQuery.m_Area.FindNearestInterior(
				Vector(99, 0, 0),
				actor.GetBoundaryClearance(),
				randomWitness
			);
		state.Check(foundRandomWitness
			&& overall.DistanceToEdge(randomWitness) + 0.001 >= 3,
			"overall-random spawn origin observes the same three-metre buffer");
		state.Check(crossBorderNoSpawn.Contains(Vector(105, 0, 0))
			&& randomQuery
			&& randomQuery.IsPositionExcluded(Vector(92, 0, 0)),
			"general-random blocking polygon may cross border without leaving an interior gap");
	}

	protected static void TestDisabledAndMissingBindings(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 200);
		VDEP_SpawnActorProfile actor = MakeActor();

		VDEP_SpawnArenaConfig disabled = MakeArena(
			"disabled",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null
		);
		VDEP_TeamSpawnAreaRouter disabledRouter = CompileOne(disabled);
		VDEP_EffectiveSpawnAreaQuery disabledQuery;
		VDEP_ESpawnFailure disabledFailure;
		bool disabledAcquired = disabledRouter.Acquire(
			disabled,
			"1",
			overall,
			actor,
			disabledQuery,
			disabledFailure
		);
		state.Check(disabledAcquired, "DISABLED acquires overall area");
		state.Check(disabledQuery && disabledQuery.m_Area
			&& disabledQuery.m_Area.Contains(vector.Zero),
			"DISABLED returns the buffered overall play area");
		state.Check(disabledQuery
			&& disabledQuery.m_eStatus == VDEP_ETeamSpawnAreaStatus.OVERALL_ONLY,
			"DISABLED reports OVERALL_ONLY");

		VDEP_SpawnArenaConfig optional = MakeArena(
			"optional",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			null
		);
		VDEP_TeamSpawnAreaRouter optionalRouter = CompileOne(optional);
		VDEP_EffectiveSpawnAreaQuery optionalQuery;
		VDEP_ESpawnFailure optionalFailure;
		state.Check(optionalRouter.Acquire(
			optional,
			"3",
			overall,
			actor,
			optionalQuery,
			optionalFailure),
			"USE_WHEN_BOUND permits an unbound team");
		state.Check(optionalQuery
			&& optionalQuery.m_eStatus == VDEP_ETeamSpawnAreaStatus.UNBOUND_RANDOM
			&& optionalQuery.m_Area.Contains(vector.Zero),
			"unbound optional team retains random overall spawning");

		VDEP_SpawnArenaConfig required = MakeArena(
			"required",
			VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING,
			null
		);
		VDEP_TeamSpawnAreaRouter requiredRouter = CompileOne(required);
		VDEP_EffectiveSpawnAreaQuery requiredQuery;
		VDEP_ESpawnFailure requiredFailure;
		state.Check(!requiredRouter.Acquire(
			required,
			"3",
			overall,
			actor,
			requiredQuery,
			requiredFailure),
			"REQUIRE_BINDING rejects an unbound team");
		state.Check(requiredFailure == VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING,
			"required missing binding has a structured failure");
	}

	protected static void TestMixedBoundAndRandomTeams(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 200);
		VDEP_TeamSpawnAreaBinding bound = MakeSingleRegionBinding(
			"1",
			MakeCircle(Vector(-80, 0, 0), 50)
		);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(bound);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"mixed",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);

		VDEP_EffectiveSpawnAreaQuery teamOne;
		VDEP_ESpawnFailure teamOneFailure;
		state.Check(router.Acquire(
			arena, "1", overall, MakeActor(), teamOne, teamOneFailure),
			"bound team acquires an effective area");
		state.Check(teamOne && teamOne.m_bTeamSpawnAreaApplied
			&& teamOne.m_eStatus == VDEP_ETeamSpawnAreaStatus.BOUND,
			"bound team reports team spawn area application");
		state.Check(teamOne && teamOne.m_Area.Contains(Vector(-80, 0, 0))
			&& !teamOne.m_Area.Contains(Vector(80, 0, 0)),
			"bound team is clipped to its selected area");

		VDEP_EffectiveSpawnAreaQuery teamThree;
		VDEP_ESpawnFailure teamThreeFailure;
		state.Check(router.Acquire(
			arena, "3", overall, MakeActor(), teamThree, teamThreeFailure),
			"unbound team in the same arena still acquires");
		state.Check(teamThree && !teamThree.m_bTeamSpawnAreaApplied
			&& teamThree.m_Area.Contains(vector.Zero),
			"bound and random teams coexist in one arena");
	}

	protected static void TestMultipleRegionsForOneTeam(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle left = MakeCircle(Vector(-80, 0, 0), 35);
		VDEP_PlayAreaCircle right = MakeCircle(Vector(80, 0, 0), 35);
		array<ref VDEP_PlayArea> regions = {};
		regions.Insert(left);
		regions.Insert(right);
		VDEP_PlayAreaUnion multiple = new VDEP_PlayAreaUnion();
		multiple.ConfigureForTests(regions);
		multiple.BeginQuery();

		state.Check(multiple.IsValid(), "two child regions form one valid team spawn area");
		state.Check(multiple.Contains(left.GetCentre())
			&& multiple.Contains(right.GetCentre())
			&& !multiple.Contains(vector.Zero),
			"disconnected regions retain their union containment");
		array<vector> seeds = {};
		multiple.GetInteriorSeeds(seeds);
		state.Check(seeds.Count() == 2,
			"every disconnected region contributes an interior seed");

		array<ref VDEP_TeamSpawnRegionBinding> boundRegions = {};
		boundRegions.Insert(MakeRegion("left", left, 0));
		boundRegions.Insert(MakeRegion("right", right, 0));
		VDEP_TeamSpawnAreaBinding binding =
			MakeRegionBinding("1", boundRegions);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(binding);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"multiple",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);
		VDEP_EffectiveSpawnAreaQuery query;
		VDEP_ESpawnFailure failure;
		state.Check(router.Acquire(
			arena,
			"1",
			MakeCircle(vector.Zero, 200),
			MakeActor(),
			query,
			failure),
			"one team binding accepts multiple regions");
		state.Check(query && query.m_aInteriorSeeds.Count() == 2,
			"router carries all region seeds into structured geometry");
	}

	protected static void TestIntersectionFailsClosed(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_TeamSpawnAreaBinding outside = MakeSingleRegionBinding(
			"1",
			MakeCircle(Vector(500, 0, 0), 25)
		);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(outside);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"outside",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);
		VDEP_EffectiveSpawnAreaQuery query;
		VDEP_ESpawnFailure failure;
		state.Check(!router.Acquire(
			arena,
			"1",
			MakeCircle(vector.Zero, 100),
			MakeActor(),
			query,
			failure),
			"disjoint overall and team spawn areas fail closed");
		state.Check(failure == VDEP_ESpawnFailure.NO_PLAYABLE_INTERIOR,
			"disjoint areas report no playable interior");
	}

	protected static void TestArenaOverallOverride(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle stagingArea = MakeCircle(Vector(400, 0, 400), 60);
		VDEP_SpawnArenaConfig staging = new VDEP_SpawnArenaConfig();
		staging.ConfigureForTests(
			"staging",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null,
			stagingArea
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(staging);
		state.Check(router.IsCompiled(),
			"arena-owned overall staging area compiles");
		state.Check(staging.m_OverallAreaOverride == stagingArea,
			"arena retains its explicit overall-area override");

		VDEP_EffectiveSpawnAreaQuery query;
		VDEP_ESpawnFailure failure;
		state.Check(router.AcquireForAffiliation(
			staging,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			staging.m_OverallAreaOverride,
			MakeActor(),
			query,
			failure),
			"teamless staging request acquires the arena-owned overall area");
		state.Check(query && query.m_Area.Contains(stagingArea.GetCentre())
			&& query.m_eStatus == VDEP_ETeamSpawnAreaStatus.OVERALL_ONLY,
			"staging override remains buffered overall random spawning");
	}

	protected static void TestPerTeamCapacityBehavior(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 200);
		VDEP_TeamSpawnAreaBinding waiting = MakeSingleRegionBinding(
			"1",
			MakeCircle(Vector(-80, 0, 0), 35)
		);
		VDEP_TeamSpawnAreaBinding fallback = MakeSingleRegionBinding(
			"2",
			MakeCircle(Vector(80, 0, 0), 35),
			VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM
		);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(waiting);
		bindings.Insert(fallback);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"capacity",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);

		VDEP_EffectiveSpawnAreaQuery waitingQuery;
		VDEP_ESpawnFailure waitingFailure;
		state.Check(router.Acquire(
			arena, "1", overall, MakeActor(), waitingQuery, waitingFailure),
			"waiting team query acquires");
		state.Check(waitingQuery
			&& waitingQuery.m_eCapacityBehavior
				== VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY,
			"WAIT_FOR_CAPACITY is the per-team default");

		VDEP_EffectiveSpawnAreaQuery fallbackQuery;
		VDEP_ESpawnFailure fallbackFailure;
		state.Check(router.Acquire(
			arena, "2", overall, MakeActor(), fallbackQuery, fallbackFailure),
			"fallback-enabled team query acquires");
		state.Check(fallbackQuery
			&& !fallbackQuery.m_aInteriorSeeds.IsEmpty(),
			"bound fallback query carries team spawn-area seeds");
		if (fallbackQuery)
		{
			// Sentinels prove the separately acquired overall query does not inherit
			// either structured input from the exhausted team spawn area.
			fallbackQuery.m_aInteriorSeeds.Insert(Vector(901, 0, 902));
			fallbackQuery.m_aFallbackAnchors.Insert(Vector(903, 0, 904));
		}
		VDEP_EffectiveSpawnAreaQuery overallFallback;
		VDEP_ESpawnFailure overallFallbackFailure;
		state.Check(router.AcquireOverallCapacityFallback(
			fallbackQuery,
			overall,
			MakeActor(),
			overallFallback,
			overallFallbackFailure),
			"fallback-enabled team can reacquire the overall area");
		state.Check(overallFallback
			&& overallFallback.m_Area.Contains(vector.Zero)
			&& overallFallback.m_bOverallCapacityFallbackApplied
			&& !overallFallback.m_bTeamSpawnAreaApplied
			&& overallFallback.m_aInteriorSeeds.IsEmpty()
			&& overallFallback.m_aFallbackAnchors.IsEmpty()
			&& overallFallback.m_eStatus
				== VDEP_ETeamSpawnAreaStatus.CAPACITY_FALLBACK_OVERALL,
			"capacity fallback is explicit, fresh, and uses overall random geometry");

		VDEP_EffectiveSpawnAreaQuery disallowedFallback;
		VDEP_ESpawnFailure disallowedFailure;
		state.Check(!router.AcquireOverallCapacityFallback(
			waitingQuery,
			overall,
			MakeActor(),
			disallowedFallback,
			disallowedFailure),
			"waiting team cannot silently escape to overall spawning");
	}

	protected static void TestInvalidPublishedConfiguration(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_TestOverallAreaProvider forbidden =
			new VDEP_TestOverallAreaProvider();
		forbidden.SetCentre(vector.Zero);
		forbidden.SetRadius(200);
		VDEP_TeamSpawnAreaBinding invalid =
			MakeSingleRegionBinding("1", forbidden);
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		bindings.Insert(invalid);
		VDEP_SpawnArenaConfig arena = MakeArena(
			"invalid",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings
		);
		array<ref VDEP_SpawnArenaConfig> configs = {};
		configs.Insert(arena);
		VDEP_TeamSpawnAreaRouter router = new VDEP_TeamSpawnAreaRouter();
		state.Check(!router.Compile(configs),
			"overall provider cannot be hidden inside a team spawn binding");

		VDEP_SpawnArenaConfig invalidOverall = new VDEP_SpawnArenaConfig();
		invalidOverall.ConfigureForTests(
			"invalid-overall",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null,
			forbidden
		);
		configs.Clear();
		configs.Insert(invalidOverall);
		state.Check(!router.Compile(configs),
			"overall provider cannot be hidden as an arena override");

		VDEP_SpawnArenaConfig duplicateA = MakeArena(
			"duplicate",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null
		);
		VDEP_SpawnArenaConfig duplicateB = MakeArena(
			"duplicate",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null
		);
		configs.Clear();
		configs.Insert(duplicateA);
		configs.Insert(duplicateB);
		state.Check(!router.Compile(configs),
			"duplicate arena identities fail published configuration");

		array<ref VDEP_TeamSpawnRegionBinding> invalidPriorityRegions = {};
		invalidPriorityRegions.Insert(MakeRegion(
			"priority-eleven",
			MakeCircle(vector.Zero, 30),
			11
		));
		array<ref VDEP_TeamSpawnAreaBinding> invalidPriorityBindings = {};
		invalidPriorityBindings.Insert(MakeRegionBinding(
			"1",
			invalidPriorityRegions
		));
		VDEP_SpawnArenaConfig invalidPriorityArena = MakeArena(
			"invalid-priority",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			invalidPriorityBindings
		);
		configs.Clear();
		configs.Insert(invalidPriorityArena);
		state.Check(!router.Compile(configs),
			"region priority outside 0 through 10 fails configuration");

		VDEP_TeamSpawnAreaBinding missingRegions =
			new VDEP_TeamSpawnAreaBinding();
		missingRegions.m_sTeamKey = "1";
		array<ref VDEP_TeamSpawnAreaBinding> missingRegionBindings = {};
		missingRegionBindings.Insert(missingRegions);
		VDEP_SpawnArenaConfig missingRegionArena = MakeArena(
			"missing-regions",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			missingRegionBindings
		);
		configs.Clear();
		configs.Insert(missingRegionArena);
		state.Check(!router.Compile(configs),
			"binding without an explicit region array fails configuration");

		array<ref VDEP_TeamSpawnAreaBinding> duplicateTeamlessBindings = {};
		duplicateTeamlessBindings.Insert(MakeTeamlessBinding(
			MakeCircle(Vector(-20, 0, 0), 10)
		));
		duplicateTeamlessBindings.Insert(MakeTeamlessBinding(
			MakeCircle(Vector(20, 0, 0), 10)
		));
		VDEP_SpawnArenaConfig duplicateTeamlessArena = MakeArena(
			"duplicate-teamless",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			duplicateTeamlessBindings
		);
		configs.Clear();
		configs.Insert(duplicateTeamlessArena);
		state.Check(!router.Compile(configs),
			"an arena cannot publish two teamless zone bindings");

		VDEP_TeamSpawnAreaBinding syntheticTeamless = MakeTeamlessBinding(
			MakeCircle(vector.Zero, 10)
		);
		syntheticTeamless.m_sTeamKey = "fake-teamless";
		array<ref VDEP_TeamSpawnAreaBinding> syntheticBindings = {};
		syntheticBindings.Insert(syntheticTeamless);
		VDEP_SpawnArenaConfig syntheticArena = MakeArena(
			"synthetic-teamless",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			syntheticBindings
		);
		configs.Clear();
		configs.Insert(syntheticArena);
		state.Check(!router.Compile(configs),
			"teamless binding rejects a synthetic team key");

		array<ref VDEP_TeamSpawnRegionBinding> duplicateStartRegions = {};
		duplicateStartRegions.Insert(MakeRegion(
			"first-start",
			MakeCircle(Vector(-20, 0, 0), 10),
			0,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD
		));
		duplicateStartRegions.Insert(MakeRegion(
			"second-start",
			MakeCircle(Vector(20, 0, 0), 10),
			0,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		array<ref VDEP_TeamSpawnAreaBinding> duplicateStartBindings = {};
		duplicateStartBindings.Insert(MakeRegionBinding(
			"duplicate-start",
			duplicateStartRegions
		));
		VDEP_SpawnArenaConfig duplicateStartArena = MakeArena(
			"duplicate-round-start",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			duplicateStartBindings
		);
		configs.Clear();
		configs.Insert(duplicateStartArena);
		state.Check(!router.Compile(configs),
			"more than one round-start region for a team fails compile");
	}

	protected static VDEP_TeamSpawnAreaRouter CompileOne(
		VDEP_SpawnArenaConfig arena)
	{
		array<ref VDEP_SpawnArenaConfig> configs = {};
		configs.Insert(arena);
		VDEP_TeamSpawnAreaRouter router = new VDEP_TeamSpawnAreaRouter();
		router.Compile(configs);
		return router;
	}

	protected static VDEP_SpawnArenaConfig MakeArena(
		string arenaKey,
		VDEP_ETeamSpawnAreaPolicy policy,
		array<ref VDEP_TeamSpawnAreaBinding> bindings)
	{
		VDEP_SpawnArenaConfig arena = new VDEP_SpawnArenaConfig();
		arena.ConfigureForTests(arenaKey, policy, bindings);
		return arena;
	}

	protected static VDEP_TeamSpawnAreaBinding MakeSingleRegionBinding(
		string teamKey,
		VDEP_PlayArea area,
		VDEP_ETeamSpawnCapacityBehavior capacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY)
	{
		array<ref VDEP_TeamSpawnRegionBinding> regions = {};
		regions.Insert(MakeRegion("only-region", area, 0));
		return MakeRegionBinding(teamKey, regions, capacityBehavior);
	}

	protected static VDEP_TeamSpawnAreaBinding MakeRegionBinding(
		string teamKey,
		array<ref VDEP_TeamSpawnRegionBinding> regions,
		VDEP_ETeamSpawnCapacityBehavior capacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY)
	{
		VDEP_TeamSpawnAreaBinding binding = new VDEP_TeamSpawnAreaBinding();
		binding.ConfigureForTests(teamKey, regions, capacityBehavior);
		return binding;
	}

	protected static VDEP_TeamSpawnAreaBinding MakeTeamlessBinding(
		VDEP_PlayArea area,
		VDEP_ETeamSpawnCapacityBehavior capacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY)
	{
		array<ref VDEP_TeamSpawnRegionBinding> regions = {};
		regions.Insert(MakeRegion("teamless-region", area, 0));
		VDEP_TeamSpawnAreaBinding binding = new VDEP_TeamSpawnAreaBinding();
		binding.ConfigureTeamlessForTests(regions, capacityBehavior);
		return binding;
	}

	protected static VDEP_TeamSpawnRegionBinding MakeRegion(
		string regionKey,
		VDEP_PlayArea area,
		int priority,
		bool exclusive = false,
		VDEP_ERoundStartRegionUsage roundStartUsage =
			VDEP_ERoundStartRegionUsage.STANDARD,
		VDEP_ERegionSpawners allowedSpawns = VDEP_ERegionSpawners.BOTS_AND_PLAYERS)
	{
		VDEP_TeamSpawnRegionBinding region =
			new VDEP_TeamSpawnRegionBinding();
		region.ConfigureForTests(
			regionKey,
			area,
			priority,
			exclusive,
			roundStartUsage,
			allowedSpawns
		);
		return region;
	}

	protected static VDEP_PlayAreaCircle MakeCircle(
		vector centre,
		float radius)
	{
		VDEP_PlayAreaCircle circle = new VDEP_PlayAreaCircle();
		circle.SetCentre(centre);
		circle.SetRadius(radius);
		return circle;
	}

	protected static VDEP_SpawnPadBinding MakePad(
		string padKey,
		vector position,
		bool allowAllNamedTeams,
		bool allowTeamless,
		array<string> allowedTeamKeys = null,
		VDEP_ERoundStartRegionUsage roundStartUsage =
			VDEP_ERoundStartRegionUsage.STANDARD)
	{
		VDEP_SpawnPadBinding pad = new VDEP_SpawnPadBinding();
		pad.ConfigureForTests(
			padKey,
			position,
			Vector(0, 0, 1),
			allowAllNamedTeams,
			allowTeamless,
			allowedTeamKeys,
			roundStartUsage
		);
		return pad;
	}

	protected static bool HasPad(
		array<ref VDEP_EffectiveSpawnPadQuery> pads,
		string padKey)
	{
		if (!pads)
			return false;
		foreach (VDEP_EffectiveSpawnPadQuery pad : pads)
		{
			if (pad && pad.m_sPadKey == padKey)
				return true;
		}
		return false;
	}

	protected static VDEP_SpawnActorProfile MakeActor()
	{
		return VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false);
	}
}

// Test doubles for the frame-paced queue-path revalidation case. Unlike the
// direct ResolveSpawnRequestNow cases above, this one drives the real
// VDEP_SpawnServiceComponent, so it needs a participant provider and
// materializer that actually succeed rather than the VDEP_SpawnApi.c base
// classes, which are FATAL stubs by design.
class VDEP_TestQueueParticipantProvider : VDEP_SpawnParticipantProvider
{
	override VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = new VDEP_SpawnParticipantSnapshot();
		return VDEP_ESpawnParticipantOutcome.READY;
	}
}

class VDEP_TestMutableParticipantProvider : VDEP_SpawnParticipantProvider
{
	protected ref array<ref VDEP_SpawnParticipant> m_aOccupants = {};
	protected int m_iCollectCount;
	protected int m_iBlockStartingAtCollect = -1;

	void SetBlocker(vector position, float radius = 0.5)
	{
		m_aOccupants.Clear();
		m_aOccupants.Insert(new VDEP_SpawnParticipant(
			null,
			position,
			radius,
			0.25,
			"blocker"
		));
	}

	void ClearBlockers()
	{
		m_aOccupants.Clear();
		m_iBlockStartingAtCollect = -1;
		m_iCollectCount = 0;
	}

	void SetDelayedBlocker(
		vector position,
		int blockStartingAtCollect,
		float radius = 0.5)
	{
		SetBlocker(position, radius);
		m_iBlockStartingAtCollect = blockStartingAtCollect;
		m_iCollectCount = 0;
	}

	override VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = new VDEP_SpawnParticipantSnapshot();
		m_iCollectCount++;
		if (m_iBlockStartingAtCollect < 0
			|| m_iCollectCount >= m_iBlockStartingAtCollect)
		{
			foreach (VDEP_SpawnParticipant occupant : m_aOccupants)
				snapshot.m_aOccupants.Insert(occupant);
		}
		return VDEP_ESpawnParticipantOutcome.READY;
	}
}

class VDEP_TestThreatParticipantProvider : VDEP_SpawnParticipantProvider
{
	protected vector m_vEnemyPosition;

	void VDEP_TestThreatParticipantProvider(vector enemyPosition)
	{
		m_vEnemyPosition = enemyPosition;
	}

	override VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = new VDEP_SpawnParticipantSnapshot();
		snapshot.m_aEnemies.Insert(new VDEP_SpawnParticipant(
			null,
			m_vEnemyPosition,
			0.5,
			0.25,
			"enemy"
		));
		return VDEP_ESpawnParticipantOutcome.READY;
	}
}

class VDEP_TestFailingParticipantProvider : VDEP_SpawnParticipantProvider
{
	override VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = null;
		return VDEP_ESpawnParticipantOutcome.RETRY;
	}
}

class VDEP_TestOutcomeParticipantProvider : VDEP_SpawnParticipantProvider
{
	protected VDEP_ESpawnParticipantOutcome m_eOutcome;

	void VDEP_TestOutcomeParticipantProvider(
		VDEP_ESpawnParticipantOutcome outcome)
	{
		m_eOutcome = outcome;
	}

	override VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = null;
		if (m_eOutcome == VDEP_ESpawnParticipantOutcome.READY)
			snapshot = new VDEP_SpawnParticipantSnapshot();
		return m_eOutcome;
	}
}

class VDEP_TestBatchTransactionState
{
	ref array<IEntity> m_aStandIns = {};
	ref array<string> m_aMaterializedRequestKeys = {};
	ref array<string> m_aRolledBackRequestKeys = {};
	int m_iNextStandIn;
	int m_iFailAtMaterialization = -1;
	bool m_bRollbackSucceeds = true;

	void Reset(
		int failAtMaterialization = -1,
		bool rollbackSucceeds = true)
	{
		m_iNextStandIn = 0;
		m_iFailAtMaterialization = failAtMaterialization;
		m_bRollbackSucceeds = rollbackSucceeds;
		m_aMaterializedRequestKeys.Clear();
		m_aRolledBackRequestKeys.Clear();
	}
}

class VDEP_TestBatchMaterializer : VDEP_SpawnMaterializer
{
	protected ref VDEP_TestBatchTransactionState m_State;

	void VDEP_TestBatchMaterializer(VDEP_TestBatchTransactionState state)
	{
		m_State = state;
	}

	override bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		return m_State != null;
	}

	override VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!m_State)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		int materializationIndex = m_State.m_iNextStandIn;
		m_State.m_iNextStandIn++;
		if (materializationIndex == m_State.m_iFailAtMaterialization)
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		if (materializationIndex < 0
			|| materializationIndex >= m_State.m_aStandIns.Count())
		{
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}
		committedEntity = m_State.m_aStandIns[materializationIndex];
		if (!committedEntity || committedEntity.IsDeleted())
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		m_State.m_aMaterializedRequestKeys.Insert(request.m_sRequestKey);
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	override bool Rollback(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		IEntity committedEntity)
	{
		if (!m_State || !request || !committedEntity
			|| committedEntity.IsDeleted())
		{
			return false;
		}
		m_State.m_aRolledBackRequestKeys.Insert(request.m_sRequestKey);
		return m_State.m_bRollbackSucceeds;
	}
}

class VDEP_TestQueueMaterializer : VDEP_SpawnMaterializer
{
	protected IEntity m_StandInEntity;

	void VDEP_TestQueueMaterializer(IEntity standInEntity)
	{
		m_StandInEntity = standInEntity;
	}

	override VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = m_StandInEntity;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}
}

class VDEP_TestQueueObserver : VDEP_SpawnRequestObserver
{
	VDEP_ESpawnRequestState m_eLastState = VDEP_ESpawnRequestState.QUEUED;
	ref VDEP_SpawnResult m_LastResult;
	ref array<string> m_aCommittedRequestKeys = {};
	ref array<string> m_aCommittedPhaseLabels = {};
	ref array<int> m_aCommittedRequestHandles = {};
	ref array<int> m_aCommittedBatchIds = {};
	ref array<int> m_aCommittedBatchSizes = {};
	ref array<string> m_aCommittedPadKeys = {};
	ref array<vector> m_aCommittedPositions = {};
	int m_iDeferredCount;
	int m_iCommittedCount;
	int m_iFailedCount;

	override void OnSpawnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		m_eLastState = state;
		m_LastResult = result;
		if (state == VDEP_ESpawnRequestState.DEFERRED)
			m_iDeferredCount++;
		else if (state == VDEP_ESpawnRequestState.COMMITTED)
		{
			m_iCommittedCount++;
			m_aCommittedRequestHandles.Insert(requestHandle);
			if (request)
			{
				m_aCommittedRequestKeys.Insert(request.m_sRequestKey);
				m_aCommittedPhaseLabels.Insert(request.m_sPhaseLabel);
			}
			if (result)
			{
				m_aCommittedBatchIds.Insert(result.m_iBatchId);
				m_aCommittedBatchSizes.Insert(result.m_iBatchSize);
				m_aCommittedPadKeys.Insert(result.m_sPadKey);
				m_aCommittedPositions.Insert(result.m_vPosition);
			}
		}
		else if (state == VDEP_ESpawnRequestState.FAILED)
			m_iFailedCount++;
	}
}

class VDEP_TestAtomicBatchObserver : VDEP_TestQueueObserver
{
	protected ref VDEP_TestBatchTransactionState m_Transaction;
	protected int m_iExpectedMaterializedCount;
	bool m_bObservedPartialMaterialization;

	void VDEP_TestAtomicBatchObserver(
		VDEP_TestBatchTransactionState transaction,
		int expectedMaterializedCount)
	{
		m_Transaction = transaction;
		m_iExpectedMaterializedCount = expectedMaterializedCount;
	}

	override void OnSpawnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		super.OnSpawnRequestStateChanged(
			requestHandle,
			request,
			state,
			result
		);
		if (state == VDEP_ESpawnRequestState.COMMITTED
			&& m_Transaction
			&& m_Transaction.m_aMaterializedRequestKeys.Count()
				< m_iExpectedMaterializedCount)
		{
			m_bObservedPartialMaterialization = true;
		}
	}
}

class VDEP_ExactPadRoutingTestSuite
{
	static void Run(
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_PlayAreaCircle overall = MakeCircle(vector.Zero, 200);
		array<ref VDEP_TeamSpawnRegionBinding> exclusiveRegions = {};
		exclusiveRegions.Insert(MakeRegion(
			"team-two-exclusive",
			MakeCircle(Vector(70, 0, 0), 12),
			0,
			true
		));
		array<ref VDEP_TeamSpawnAreaBinding> bindings = {};
		array<ref VDEP_TeamSpawnRegionBinding> teamOneRegions = {};
		teamOneRegions.Insert(MakeRegion(
			"team-one-round-start",
			MakeCircle(Vector(-30, 0, 0), 7),
			1,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD
		));
		bindings.Insert(MakeRegionBinding("1", teamOneRegions));
		bindings.Insert(MakeRegionBinding("2", exclusiveRegions));

		VDEP_NoSpawnAreaBinding generalRandomBlock =
			new VDEP_NoSpawnAreaBinding();
		generalRandomBlock.ConfigureForTests(
			"pad-general-random-block",
			MakeCircle(Vector(40, 0, 0), 5),
			VDEP_ENoSpawnAreaMode.BLOCK_GENERAL_RANDOM
		);
		VDEP_NoSpawnAreaBinding allRouteBlock =
			new VDEP_NoSpawnAreaBinding();
		allRouteBlock.ConfigureForTests(
			"pad-all-route-block",
			MakeCircle(Vector(55, 0, 0), 5),
			VDEP_ENoSpawnAreaMode.BLOCK_ALL_SPAWNS
		);
		array<ref VDEP_NoSpawnAreaBinding> noSpawnAreas = {};
		noSpawnAreas.Insert(generalRandomBlock);
		noSpawnAreas.Insert(allRouteBlock);

		array<string> teamOneOnly = {};
		teamOneOnly.Insert("1");
		array<ref VDEP_SpawnPadBinding> pads = {};
		pads.Insert(MakePad(
			"team-one",
			Vector(-30, 0, 0),
			false,
			false,
			teamOneOnly,
			VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD
		));
		pads.Insert(MakePad(
			"team-one-secondary",
			Vector(-32, 0, 0),
			false,
			false,
			teamOneOnly
		));
		pads.Insert(MakePad(
			"all-named",
			Vector(-10, 0, 0),
			true,
			false
		));
		pads.Insert(MakePad(
			"teamless",
			Vector(10, 0, 0),
			false,
			true
		));
		pads.Insert(MakePad(
			"general-random-blocked",
			Vector(40, 0, 0),
			true,
			true
		));
		pads.Insert(MakePad(
			"all-route-blocked",
			Vector(55, 0, 0),
			true,
			true
		));
		pads.Insert(MakePad(
			"other-exclusive-blocked",
			Vector(70, 0, 0),
			true,
			true
		));

		VDEP_SpawnArenaConfig arena = new VDEP_SpawnArenaConfig();
		arena.ConfigureForTests(
			"exact-pad-routing",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			bindings,
			null,
			noSpawnAreas,
			3,
			pads
		);
		VDEP_TeamSpawnAreaRouter router = CompileOne(arena);

		array<ref VDEP_EffectiveSpawnPadQuery> teamOnePads;
		VDEP_ESpawnFailure teamOneFailure;
		state.Check(router.AcquireEligiblePads(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"1",
			VDEP_ESpawnTiming.STANDARD,
			"",
			overall,
			MakeActor(),
			teamOnePads,
			teamOneFailure),
			"named team acquires explicitly allowed exact pads");
		state.Check(HasPad(teamOnePads, "team-one")
			&& HasPad(teamOnePads, "team-one-secondary")
			&& HasPad(teamOnePads, "all-named")
			&& !HasPad(teamOnePads, "teamless")
			&& !HasPad(teamOnePads, "general-random-blocked")
			&& !HasPad(teamOnePads, "all-route-blocked")
			&& !HasPad(teamOnePads, "other-exclusive-blocked"),
			"pad access, both no-spawn modes, and other exclusive regions are enforced");

		array<ref VDEP_EffectiveSpawnPadQuery> roundStartPads;
		VDEP_ESpawnFailure roundStartFailure;
		state.Check(router.AcquireEligiblePads(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"1",
			VDEP_ESpawnTiming.ROUND_START,
			"",
			overall,
			MakeActor(),
			roundStartPads,
			roundStartFailure)
			&& roundStartPads.Count() == 1
			&& roundStartPads[0].m_sPadKey == "team-one"
			&& roundStartPads[0].m_AreaQuery.m_bTeamSpawnAreaApplied,
			"automatic round-start placement exposes only the designated pad inside the start region");
		array<ref VDEP_EffectiveSpawnPadQuery> exactRoundStartPads;
		VDEP_ESpawnFailure exactRoundStartFailure;
		state.Check(router.AcquireEligiblePads(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"1",
			VDEP_ESpawnTiming.ROUND_START,
			"team-one-secondary",
			overall,
			MakeActor(),
			exactRoundStartPads,
			exactRoundStartFailure)
			&& exactRoundStartPads.Count() == 1
			&& exactRoundStartPads[0].m_sPadKey
				== "team-one-secondary"
			&& exactRoundStartPads[0].m_AreaQuery
				.m_bTeamSpawnAreaApplied,
			"an exact round-start constraint keeps its required pad while still obeying the designated start region");
		array<ref VDEP_EffectiveSpawnPadQuery> missingStartPads;
		VDEP_ESpawnFailure missingStartFailure;
		state.Check(router.AcquireEligiblePads(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"2",
			VDEP_ESpawnTiming.ROUND_START,
			"all-named",
			overall,
			MakeActor(),
			missingStartPads,
			missingStartFailure)
			&& missingStartPads.Count() == 1
			&& missingStartPads[0].m_sPadKey == "all-named"
			&& !missingStartPads[0].m_AreaQuery.m_bTeamSpawnAreaApplied,
			"round-start exact pad remains usable when no special start destination is authored");

		array<ref VDEP_EffectiveSpawnPadQuery> teamlessPads;
		VDEP_ESpawnFailure teamlessFailure;
		state.Check(router.AcquireEligiblePads(
			arena,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			VDEP_ESpawnTiming.STANDARD,
			"teamless",
			overall,
			MakeActor(),
			teamlessPads,
			teamlessFailure)
			&& teamlessPads.Count() == 1
			&& teamlessPads[0].m_sPadKey == "teamless",
			"teamless access can select one required exact pad");

		array<ref VDEP_EffectiveSpawnPadQuery> inaccessiblePads;
		VDEP_ESpawnFailure inaccessibleFailure;
		state.Check(!router.AcquireEligiblePads(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"2",
			VDEP_ESpawnTiming.STANDARD,
			"team-one",
			overall,
			MakeActor(),
			inaccessiblePads,
			inaccessibleFailure)
			&& inaccessibleFailure
				== VDEP_ESpawnFailure.REQUIRED_PAD_INVALID,
			"an inaccessible required pad is a terminal exact-constraint error");

		array<ref VDEP_SpawnPadBinding> duplicatePads = {};
		duplicatePads.Insert(MakePad("duplicate", vector.Zero, true, false));
		duplicatePads.Insert(MakePad("duplicate", Vector(10, 0, 0), true, false));
		VDEP_SpawnArenaConfig duplicateArena = new VDEP_SpawnArenaConfig();
		duplicateArena.ConfigureForTests(
			"duplicate-pad-keys",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null,
			null,
			null,
			3,
			duplicatePads
		);
		array<ref VDEP_SpawnArenaConfig> duplicateConfigs = {};
		duplicateConfigs.Insert(duplicateArena);
		VDEP_TeamSpawnAreaRouter duplicateRouter =
			new VDEP_TeamSpawnAreaRouter();
		state.Check(!duplicateRouter.Compile(duplicateConfigs),
			"duplicate exact-pad keys fail configuration compile");

		array<ref VDEP_SpawnPadBinding> emptyAccessPads = {};
		emptyAccessPads.Insert(MakePad(
			"empty-access",
			vector.Zero,
			false,
			false
		));
		VDEP_SpawnArenaConfig emptyAccessArena = new VDEP_SpawnArenaConfig();
		emptyAccessArena.ConfigureForTests(
			"empty-pad-access",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null,
			null,
			null,
			3,
			emptyAccessPads
		);
		array<ref VDEP_SpawnArenaConfig> emptyAccessConfigs = {};
		emptyAccessConfigs.Insert(emptyAccessArena);
		VDEP_TeamSpawnAreaRouter emptyAccessRouter =
			new VDEP_TeamSpawnAreaRouter();
		state.Check(!emptyAccessRouter.Compile(emptyAccessConfigs),
			"an enabled exact pad with no allowed affiliation fails compile");

		array<ref VDEP_TeamSpawnRegionBinding> disabledRegions = {};
		disabledRegions.Insert(MakeRegion(
			"disabled-round-zone",
			MakeCircle(vector.Zero, 10),
			0,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		array<ref VDEP_TeamSpawnAreaBinding> disabledBindings = {};
		disabledBindings.Insert(MakeRegionBinding("disabled-team", disabledRegions));
		array<string> disabledTeamOnly = {};
		disabledTeamOnly.Insert("disabled-team");
		array<ref VDEP_SpawnPadBinding> disabledPolicyPads = {};
		disabledPolicyPads.Insert(MakePad(
			"disabled-policy-pad",
			Vector(40, 0, 0),
			false,
			false,
			disabledTeamOnly
		));
		VDEP_SpawnArenaConfig disabledPolicyArena =
			new VDEP_SpawnArenaConfig();
		disabledPolicyArena.ConfigureForTests(
			"disabled-policy-pad-routing",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			disabledBindings,
			null,
			null,
			3,
			disabledPolicyPads
		);
		VDEP_TeamSpawnAreaRouter disabledPolicyRouter =
			CompileOne(disabledPolicyArena);
		array<ref VDEP_EffectiveSpawnPadQuery> disabledPolicyQueries;
		VDEP_ESpawnFailure disabledPolicyFailure;
		state.Check(disabledPolicyRouter.AcquireEligiblePads(
			disabledPolicyArena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"disabled-team",
			VDEP_ESpawnTiming.ROUND_START,
			"disabled-policy-pad",
			overall,
			MakeActor(),
			disabledPolicyQueries,
			disabledPolicyFailure)
			&& disabledPolicyQueries.Count() == 1
			&& !disabledPolicyQueries[0].m_AreaQuery
				.m_bTeamSpawnAreaApplied,
			"disabled team-zone policy cannot constrain an exact round-start pad");

		array<string> roundTeamOnly = {};
		roundTeamOnly.Insert("round-team");
		array<ref VDEP_TeamSpawnRegionBinding> roundRegions = {};
		roundRegions.Insert(MakeRegion(
			"round-zone",
			MakeCircle(vector.Zero, 20),
			0,
			false,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		array<ref VDEP_TeamSpawnAreaBinding> roundBindings = {};
		roundBindings.Insert(MakeRegionBinding("round-team", roundRegions));
		array<ref VDEP_SpawnPadBinding> containedRoundPads = {};
		containedRoundPads.Insert(MakePad(
			"round-pad",
			vector.Zero,
			false,
			false,
			roundTeamOnly,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		VDEP_SpawnArenaConfig containedRoundArena =
			new VDEP_SpawnArenaConfig();
		containedRoundArena.ConfigureForTests(
			"contained-round-pad",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			roundBindings,
			null,
			null,
			3,
			containedRoundPads
		);
		array<ref VDEP_SpawnArenaConfig> containedRoundConfigs = {};
		containedRoundConfigs.Insert(containedRoundArena);
		VDEP_TeamSpawnAreaRouter containedRoundRouter =
			new VDEP_TeamSpawnAreaRouter();
		state.Check(containedRoundRouter.Compile(containedRoundConfigs),
			"one round-start pad may share a team with one containing round-start zone");

		array<ref VDEP_SpawnPadBinding> duplicateRoundPads = {};
		duplicateRoundPads.Insert(MakePad(
			"round-pad-a",
			Vector(-2, 0, 0),
			false,
			false,
			roundTeamOnly,
			VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD
		));
		duplicateRoundPads.Insert(MakePad(
			"round-pad-b",
			Vector(2, 0, 0),
			false,
			false,
			roundTeamOnly,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		VDEP_SpawnArenaConfig duplicateRoundPadArena =
			new VDEP_SpawnArenaConfig();
		duplicateRoundPadArena.ConfigureForTests(
			"duplicate-round-pads",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			roundBindings,
			null,
			null,
			3,
			duplicateRoundPads
		);
		array<ref VDEP_SpawnArenaConfig> duplicateRoundPadConfigs = {};
		duplicateRoundPadConfigs.Insert(duplicateRoundPadArena);
		VDEP_TeamSpawnAreaRouter duplicateRoundPadRouter =
			new VDEP_TeamSpawnAreaRouter();
		state.Check(!duplicateRoundPadRouter.Compile(
			duplicateRoundPadConfigs),
			"more than one designated round-start pad for a team fails compile");

		array<ref VDEP_SpawnPadBinding> outsideRoundPads = {};
		outsideRoundPads.Insert(MakePad(
			"outside-round-pad",
			Vector(40, 0, 0),
			false,
			false,
			roundTeamOnly,
			VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
		));
		VDEP_SpawnArenaConfig outsideRoundArena =
			new VDEP_SpawnArenaConfig();
		outsideRoundArena.ConfigureForTests(
			"outside-round-pad",
			VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND,
			roundBindings,
			null,
			null,
			3,
			outsideRoundPads
		);
		array<ref VDEP_SpawnArenaConfig> outsideRoundConfigs = {};
		outsideRoundConfigs.Insert(outsideRoundArena);
		VDEP_TeamSpawnAreaRouter outsideRoundRouter =
			new VDEP_TeamSpawnAreaRouter();
		state.Check(!outsideRoundRouter.Compile(outsideRoundConfigs),
			"a designated round-start pad outside its team's designated zone fails compile");
	}

	protected static VDEP_TeamSpawnAreaRouter CompileOne(
		VDEP_SpawnArenaConfig arena)
	{
		array<ref VDEP_SpawnArenaConfig> configs = {};
		configs.Insert(arena);
		VDEP_TeamSpawnAreaRouter router = new VDEP_TeamSpawnAreaRouter();
		router.Compile(configs);
		return router;
	}

	protected static VDEP_TeamSpawnAreaBinding MakeRegionBinding(
		string teamKey,
		array<ref VDEP_TeamSpawnRegionBinding> regions)
	{
		VDEP_TeamSpawnAreaBinding binding = new VDEP_TeamSpawnAreaBinding();
		binding.ConfigureForTests(teamKey, regions);
		return binding;
	}

	protected static VDEP_TeamSpawnRegionBinding MakeRegion(
		string regionKey,
		VDEP_PlayArea area,
		int priority,
		bool exclusive = false,
		VDEP_ERoundStartRegionUsage roundStartUsage =
			VDEP_ERoundStartRegionUsage.STANDARD,
		VDEP_ERegionSpawners allowedSpawns = VDEP_ERegionSpawners.BOTS_AND_PLAYERS)
	{
		VDEP_TeamSpawnRegionBinding region =
			new VDEP_TeamSpawnRegionBinding();
		region.ConfigureForTests(
			regionKey,
			area,
			priority,
			exclusive,
			roundStartUsage,
			allowedSpawns
		);
		return region;
	}

	protected static VDEP_PlayAreaCircle MakeCircle(
		vector centre,
		float radius)
	{
		VDEP_PlayAreaCircle circle = new VDEP_PlayAreaCircle();
		circle.SetCentre(centre);
		circle.SetRadius(radius);
		return circle;
	}

	protected static VDEP_SpawnActorProfile MakeActor()
	{
		return VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false);
	}

	protected static VDEP_SpawnPadBinding MakePad(
		string padKey,
		vector position,
		bool allowAllNamedTeams,
		bool allowTeamless,
		array<string> allowedTeamKeys = null,
		VDEP_ERoundStartRegionUsage roundStartUsage =
			VDEP_ERoundStartRegionUsage.STANDARD)
	{
		VDEP_SpawnPadBinding pad = new VDEP_SpawnPadBinding();
		pad.ConfigureForTests(
			padKey,
			position,
			Vector(0, 0, 1),
			allowAllNamedTeams,
			allowTeamless,
			allowedTeamKeys,
			roundStartUsage
		);
		return pad;
	}

	protected static bool HasPad(
		array<ref VDEP_EffectiveSpawnPadQuery> pads,
		string padKey)
	{
		if (!pads)
			return false;
		foreach (VDEP_EffectiveSpawnPadQuery pad : pads)
		{
			if (pad && pad.m_sPadKey == padKey)
				return true;
		}
		return false;
	}
}

// Test source returning fabricated authoring roots, used to drive
// VDEP_TeamSpawnWorldAuthoring.Apply without scanned world entities.
class VDEP_TestOverrideAuthoringSource : VDEP_SpawnArenaAuthoringSource
{
	ref array<ref VDEP_SpawnArenaAuthoringRoot> m_aRoots = {};

	override void Collect(
		BaseWorld world,
		notnull array<ref VDEP_SpawnArenaAuthoringRoot> roots)
	{
		roots.Clear();
		foreach (VDEP_SpawnArenaAuthoringRoot root : m_aRoots)
			roots.Insert(root);
	}
}

// Loaded-world cases for the seams that cannot be exercised by the pure
// router suite: physical candidate validation, the real queue service, and a
// named, transformed PolylineShapeEntity overall-area override.
class VDEP_StructuredSpawnWorldTestSuite
{
	static bool RunAll(IEntity owner)
	{
		VDEP_TeamSpawnAreaTestState state = new VDEP_TeamSpawnAreaTestState();
		TestAuthoringRootBindingOverrides(state);
		TestAllySeparationTiers(owner, state);
		TestRetryCandidateDiversity(owner, state);
		TestSequentialPopulationConvergence(owner, state);
		TestBoundGeneralRandomRouting(owner, state);
		TestRegionThreatDistance(owner, state);
		TestTopPriorityRegionSampledFirst(owner, state);
		TestEmptiestRegionFirst(owner, state);
		TestStackedRegionsKeepTheirFloor(owner, state);
		TestSpawnSpots(owner, state);
		TestNamedPolylineOverride(state);
		TestQueueReplacementPreservesFIFO(owner, state);
		TestGenericQueueFIFO(owner, state);
		TestPlayerQueueScheduling(owner, state);
		TestRoundStartRequestUsesNormalDestinationWithoutDesignation(owner, state);
		TestRoundStartExactPadWithoutDesignation(owner, state);
		TestFramePacedRevalidatesOnAreaChange(owner, state);
		TestWorldAuthoredTeamlessAndRoundStartRoutes(owner, state);
		TestRoundStartPadOverflowUsesZone(owner, state);
		TestExactPadRouteAndFinalRecheck(owner, state);
		TestAutomaticBlockedPadFallsBackToZone(owner, state);
		TestSaferGeneratedPositionBeatsPad(owner, state);
		TestAutomaticBatchCommitsAtomically(owner, state);
		TestPadBatchUsesOneDestination(owner, state);
		TestBatchRollbackAndDeadlineBreakup(owner, state);
		TestBatchParticipantFailures(owner, state);
		TestBatchStrictFIFO(owner, state);
		TestTeamlessRequestsNeverBatch(owner, state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"VDEP_STRUCTURED_WORLD_TEST event=complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	// The authoring-root override seam: prebuilt bindings and no-spawn areas
	// supplied by an external typed hierarchy compile like scanned world
	// bindings, a non-null empty override list still selects USE_WHEN_BOUND,
	// and malformed or inline-mixed overrides fail closed.
	protected static void TestAuthoringRootBindingOverrides(
		VDEP_TeamSpawnAreaTestState state)
	{
		if (!GetGame())
			return;
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return;
		IEntity rootEntity = GetGame().SpawnEntity(GenericEntity, world);
		state.Check(rootEntity != null,
			"override fixture root entity spawns");
		if (!rootEntity)
			return;

		VDEP_PlayAreaCircle regionArea = new VDEP_PlayAreaCircle();
		regionArea.SetCentre(Vector(40, 0, 0));
		regionArea.SetRadius(25);
		array<ref VDEP_TeamSpawnRegionBinding> regions = {};
		VDEP_TeamSpawnRegionBinding region =
			new VDEP_TeamSpawnRegionBinding();
		region.ConfigureForTests("override-region", regionArea);
		regions.Insert(region);
		VDEP_TeamSpawnAreaBinding overrideBinding =
			new VDEP_TeamSpawnAreaBinding();
		overrideBinding.ConfigureForTests("alpha", regions);

		VDEP_PlayAreaCircle noSpawnArea = new VDEP_PlayAreaCircle();
		noSpawnArea.SetCentre(Vector(-40, 0, 0));
		noSpawnArea.SetRadius(10);
		VDEP_NoSpawnAreaBinding overrideNoSpawn =
			new VDEP_NoSpawnAreaBinding();
		overrideNoSpawn.ConfigureForTests("override-no-spawn", noSpawnArea);

		VDEP_SpawnArenaAuthoringRoot boundRoot =
			new VDEP_SpawnArenaAuthoringRoot(rootEntity, "override-bound");
		boundRoot.m_aTeamBindingOverrides = {};
		boundRoot.m_aTeamBindingOverrides.Insert(overrideBinding);
		boundRoot.m_aNoSpawnOverrides = {};
		boundRoot.m_aNoSpawnOverrides.Insert(overrideNoSpawn);

		VDEP_TestOverrideAuthoringSource source =
			new VDEP_TestOverrideAuthoringSource();
		source.m_aRoots.Insert(boundRoot);
		array<ref VDEP_SpawnArenaConfig> arenaConfigs = {};
		int arenaCount;
		int bindingCount;
		string failureReason;
		bool applied = VDEP_TeamSpawnWorldAuthoring.Apply(
			world,
			arenaConfigs,
			source,
			arenaCount,
			bindingCount,
			failureReason
		);
		VDEP_SpawnArenaConfig boundArena;
		foreach (VDEP_SpawnArenaConfig candidate : arenaConfigs)
		{
			if (candidate && candidate.m_sArenaKey == "override-bound")
				boundArena = candidate;
		}
		state.Check(applied && bindingCount == 1 && boundArena
			&& boundArena.m_ePolicy
				== VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND
			&& boundArena.m_aTeamBindings
			&& boundArena.m_aTeamBindings.Count() == 1
			&& boundArena.m_aTeamBindings[0].Matches(
				VDEP_ESpawnAffiliation.NAMED_TEAM,
				"alpha")
			&& boundArena.m_aNoSpawnAreas
			&& boundArena.m_aNoSpawnAreas.Count() == 1,
			"override bindings and no-spawn areas compile into the arena");

		// A present-but-empty override list marks the arena binding-authored:
		// unbound teams take the explicit unbound-random path.
		VDEP_SpawnArenaAuthoringRoot emptyRoot =
			new VDEP_SpawnArenaAuthoringRoot(rootEntity, "override-empty");
		emptyRoot.m_aTeamBindingOverrides = {};
		source.m_aRoots.Clear();
		source.m_aRoots.Insert(emptyRoot);
		arenaConfigs = {};
		applied = VDEP_TeamSpawnWorldAuthoring.Apply(
			world,
			arenaConfigs,
			source,
			arenaCount,
			bindingCount,
			failureReason
		);
		VDEP_SpawnArenaConfig emptyArena;
		foreach (VDEP_SpawnArenaConfig emptyCandidate : arenaConfigs)
		{
			if (emptyCandidate
				&& emptyCandidate.m_sArenaKey == "override-empty")
			{
				emptyArena = emptyCandidate;
			}
		}
		state.Check(applied && bindingCount == 0 && emptyArena
			&& emptyArena.m_ePolicy
				== VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND
			&& emptyArena.m_aTeamBindings
			&& emptyArena.m_aTeamBindings.IsEmpty(),
			"empty override list still selects the use-when-bound policy");

		// Named override without a team key fails closed.
		array<ref VDEP_TeamSpawnRegionBinding> badKeyRegions = {};
		VDEP_TeamSpawnRegionBinding badKeyRegion =
			new VDEP_TeamSpawnRegionBinding();
		badKeyRegion.ConfigureForTests("bad-key-region", regionArea);
		badKeyRegions.Insert(badKeyRegion);
		VDEP_TeamSpawnAreaBinding badKeyBinding =
			new VDEP_TeamSpawnAreaBinding();
		badKeyBinding.ConfigureForTests("", badKeyRegions);
		VDEP_SpawnArenaAuthoringRoot badKeyRoot =
			new VDEP_SpawnArenaAuthoringRoot(rootEntity, "override-bad-key");
		badKeyRoot.m_aTeamBindingOverrides = {};
		badKeyRoot.m_aTeamBindingOverrides.Insert(badKeyBinding);
		source.m_aRoots.Clear();
		source.m_aRoots.Insert(badKeyRoot);
		arenaConfigs = {};
		applied = VDEP_TeamSpawnWorldAuthoring.Apply(
			world,
			arenaConfigs,
			source,
			arenaCount,
			bindingCount,
			failureReason
		);
		state.Check(!applied
			&& failureReason
				== "override_binding_team_key_empty:override-bad-key",
			"named override without a team key fails closed");

		// An override binding without regions fails closed.
		VDEP_TeamSpawnAreaBinding noRegionBinding =
			new VDEP_TeamSpawnAreaBinding();
		noRegionBinding.ConfigureForTests("beta", null);
		VDEP_SpawnArenaAuthoringRoot noRegionRoot =
			new VDEP_SpawnArenaAuthoringRoot(
				rootEntity,
				"override-no-regions"
			);
		noRegionRoot.m_aTeamBindingOverrides = {};
		noRegionRoot.m_aTeamBindingOverrides.Insert(noRegionBinding);
		source.m_aRoots.Clear();
		source.m_aRoots.Insert(noRegionRoot);
		arenaConfigs = {};
		applied = VDEP_TeamSpawnWorldAuthoring.Apply(
			world,
			arenaConfigs,
			source,
			arenaCount,
			bindingCount,
			failureReason
		);
		state.Check(!applied
			&& failureReason
				== "override_binding_no_regions:override-no-regions:beta",
			"override binding without regions fails closed");

		// Two overrides for one team key fail closed.
		array<ref VDEP_TeamSpawnRegionBinding> duplicateRegions = {};
		VDEP_TeamSpawnRegionBinding duplicateRegion =
			new VDEP_TeamSpawnRegionBinding();
		duplicateRegion.ConfigureForTests("duplicate-region", regionArea);
		duplicateRegions.Insert(duplicateRegion);
		VDEP_TeamSpawnAreaBinding duplicateBinding =
			new VDEP_TeamSpawnAreaBinding();
		duplicateBinding.ConfigureForTests("alpha", duplicateRegions);
		VDEP_SpawnArenaAuthoringRoot duplicateRoot =
			new VDEP_SpawnArenaAuthoringRoot(
				rootEntity,
				"override-duplicate"
			);
		duplicateRoot.m_aTeamBindingOverrides = {};
		duplicateRoot.m_aTeamBindingOverrides.Insert(overrideBinding);
		duplicateRoot.m_aTeamBindingOverrides.Insert(duplicateBinding);
		source.m_aRoots.Clear();
		source.m_aRoots.Insert(duplicateRoot);
		arenaConfigs = {};
		applied = VDEP_TeamSpawnWorldAuthoring.Apply(
			world,
			arenaConfigs,
			source,
			arenaCount,
			bindingCount,
			failureReason
		);
		state.Check(!applied
			&& failureReason == "duplicate_team_group:override-duplicate:alpha",
			"duplicate override team keys fail closed");

		// Overrides may not mix with inline arena bindings.
		VDEP_SpawnArenaConfig inlineArena = new VDEP_SpawnArenaConfig();
		inlineArena.m_sArenaKey = "override-mixed";
		inlineArena.m_aTeamBindings = {};
		inlineArena.m_aTeamBindings.Insert(overrideBinding);
		VDEP_SpawnArenaAuthoringRoot mixedRoot =
			new VDEP_SpawnArenaAuthoringRoot(rootEntity, "override-mixed");
		mixedRoot.m_aTeamBindingOverrides = {};
		mixedRoot.m_aTeamBindingOverrides.Insert(duplicateBinding);
		source.m_aRoots.Clear();
		source.m_aRoots.Insert(mixedRoot);
		arenaConfigs = {};
		arenaConfigs.Insert(inlineArena);
		applied = VDEP_TeamSpawnWorldAuthoring.Apply(
			world,
			arenaConfigs,
			source,
			arenaCount,
			bindingCount,
			failureReason
		);
		state.Check(!applied
			&& failureReason == "mixed_inline_and_world_bindings:override-mixed",
			"override bindings may not mix with inline arena bindings");

		SCR_EntityHelper.DeleteEntityAndChildren(rootEntity);
	}

	protected static void TestWorldAuthoredTeamlessAndRoundStartRoutes(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		IEntity standIn = FindWorldEntity("VDEP_BatchStandInA");
		if (!service || !standIn)
			return;

		int teamlessSessionId = 510;
		VDEP_ESpawnFailure openFailure;
		bool opened = service.OpenSession(
			"pad-batch-test-arena",
			teamlessSessionId,
			openFailure
		);
		state.Check(opened,
			"world-authored pad/batch arena opens for teamless routing");
		if (!opened)
			return;
		VDEP_TestQueueObserver teamlessObserver =
			new VDEP_TestQueueObserver();
		VDEP_SpawnRequest teamless = MakeWorldRequest(
			"VD.World:teamless",
			teamlessSessionId,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(standIn),
			teamlessObserver
		);
		teamless.m_bAllowBatching = false;
		int teamlessHandle;
		VDEP_ESpawnFailure teamlessFailure;
		bool teamlessEnqueued = service.Enqueue(
			teamless,
			teamlessHandle,
			teamlessFailure
		);
		if (teamlessEnqueued)
			service.ProcessOneForTests();
		state.Check(teamlessEnqueued
			&& teamlessObserver.m_iCommittedCount == 1
			&& teamlessObserver.m_LastResult
			&& teamlessObserver.m_LastResult.m_eAffiliation
				== VDEP_ESpawnAffiliation.TEAMLESS
			&& teamlessObserver.m_LastResult.m_ePositionSource
				== VDEP_ESpawnPositionSource.AUTHORED_PAD
			&& teamlessObserver.m_LastResult.m_sPadKey == "teamless-pad",
			"teamless request uses automatic destination selection while remaining solo");
		service.CloseSession("pad-batch-test-arena", teamlessSessionId);

		int roundStartSessionId = 511;
		opened = service.OpenSession(
			"pad-batch-test-arena",
			roundStartSessionId,
			openFailure
		);
		state.Check(opened,
			"world-authored pad/batch arena opens for round-start routing");
		if (!opened)
			return;
		VDEP_TestQueueObserver roundStartObserver =
			new VDEP_TestQueueObserver();
		VDEP_SpawnRequest roundStart = MakeWorldRequest(
			"VD.World:round-start",
			roundStartSessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"batch-team",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(standIn),
			roundStartObserver
		);
		roundStart.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		roundStart.m_bAllowBatching = false;
		int roundStartHandle;
		VDEP_ESpawnFailure roundStartFailure;
		bool roundStartEnqueued = service.Enqueue(
			roundStart,
			roundStartHandle,
			roundStartFailure
		);
		if (roundStartEnqueued)
			service.ProcessOneForTests();
		vector roundStartPosition;
		if (roundStartObserver.m_LastResult)
			roundStartPosition = roundStartObserver.m_LastResult.m_vPosition;
		state.Check(roundStartEnqueued
			&& roundStartObserver.m_iCommittedCount == 1
			&& roundStartObserver.m_LastResult
			&& roundStartObserver.m_LastResult.m_eTiming
				== VDEP_ESpawnTiming.ROUND_START
			&& roundStartObserver.m_LastResult.m_ePositionSource
				== VDEP_ESpawnPositionSource.AUTHORED_PAD
			&& roundStartObserver.m_LastResult.m_sPadKey
				== "round-start-pad"
			&& roundStartPosition[0] >= 91
			&& roundStartPosition[0] <= 107
			&& roundStartPosition[2] >= 95
			&& roundStartPosition[2] <= 111,
			"round-start request prefers the designated pad inside its authored start-only zone");
		service.CloseSession("pad-batch-test-arena", roundStartSessionId);
	}

	protected static void TestRoundStartPadOverflowUsesZone(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		IEntity padEntity = FindWorldEntity("VDEP_PadBatchRoundStartPad");
		if (!service || !transaction || !padEntity)
			return;

		int sessionId = 530;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			sessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestMutableParticipantProvider provider =
			new VDEP_TestMutableParticipantProvider();
		provider.SetBlocker(padEntity.GetOrigin(), 4);
		VDEP_TestAtomicBatchObserver observer =
			new VDEP_TestAtomicBatchObserver(transaction, 2);
		VDEP_SpawnRequest first = MakeBatchRequest(
			"VD.RoundStart.Overflow:first",
			sessionId,
			provider,
			transaction,
			observer
		);
		VDEP_SpawnRequest second = MakeBatchRequest(
			"VD.RoundStart.Overflow:second",
			sessionId,
			provider,
			transaction,
			observer
		);
		first.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		second.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		first.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		second.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		if (enqueued)
			service.ProcessOneForTests();

		bool insideRoundStartZone =
			observer.m_aCommittedPositions.Count() == 2;
		foreach (vector position : observer.m_aCommittedPositions)
		{
			insideRoundStartZone = insideRoundStartZone
				&& position[0] >= 91 && position[0] <= 107
				&& position[2] >= 95 && position[2] <= 111;
		}
		state.Check(enqueued
			&& observer.m_iCommittedCount == 2
			&& !observer.m_bObservedPartialMaterialization
			&& observer.m_aCommittedPadKeys.Count() == 2
			&& observer.m_aCommittedPadKeys[0].IsEmpty()
			&& observer.m_aCommittedPadKeys[1].IsEmpty()
			&& insideRoundStartZone,
			"blocked round-start pad overflows one atomic batch into the designated round-start zone");
		service.CloseSession("pad-batch-test-arena", sessionId);
	}

	protected static void TestExactPadRouteAndFinalRecheck(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		IEntity standIn = FindWorldEntity("VDEP_BatchStandInA");
		IEntity padEntity = FindWorldEntity("VDEP_PadBatchExactPad");
		if (!service || !standIn || !padEntity)
			return;
		vector padPosition = padEntity.GetOrigin();

		int exactSessionId = 512;
		VDEP_ESpawnFailure openFailure;
		bool opened = service.OpenSession(
			"pad-batch-test-arena",
			exactSessionId,
			openFailure
		);
		state.Check(opened, "exact-pad integration session opens");
		if (!opened)
			return;
		VDEP_TestQueueObserver exactObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest exact = MakeWorldRequest(
			"VD.Pad:exact",
			exactSessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"batch-team",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(standIn),
			exactObserver
		);
		exact.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		exact.m_sRequiredPadKey = "batch-pad";
		exact.m_bAllowBatching = false;
		int exactHandle;
		VDEP_ESpawnFailure exactFailure;
		bool exactEnqueued = service.Enqueue(exact, exactHandle, exactFailure);
		if (exactEnqueued)
			service.ProcessOneForTests();
		state.Check(exactEnqueued
			&& exactObserver.m_iCommittedCount == 1
			&& exactObserver.m_LastResult
			&& exactObserver.m_LastResult.m_ePositionSource
				== VDEP_ESpawnPositionSource.AUTHORED_PAD
			&& exactObserver.m_LastResult.m_sPadKey == "batch-pad"
			&& vector.DistanceXZ(
				exactObserver.m_LastResult.m_vPosition,
				padPosition) <= 0.05,
			"single exact-pad request commits at the authored transform");
		service.CloseSession("pad-batch-test-arena", exactSessionId);

		int deniedSessionId = 513;
		opened = service.OpenSession(
			"pad-batch-test-arena",
			deniedSessionId,
			openFailure
		);
		if (!opened)
			return;
		VDEP_TestQueueObserver deniedObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest denied = MakeWorldRequest(
			"VD.Pad:denied-teamless",
			deniedSessionId,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(standIn),
			deniedObserver
		);
		denied.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		denied.m_sRequiredPadKey = "batch-pad";
		denied.m_bAllowBatching = false;
		int deniedHandle;
		VDEP_ESpawnFailure deniedFailure;
		bool deniedEnqueued = service.Enqueue(
			denied,
			deniedHandle,
			deniedFailure
		);
		if (deniedEnqueued)
			service.ProcessOneForTests();
		state.Check(deniedEnqueued
			&& deniedObserver.m_iCommittedCount == 0
			&& deniedObserver.m_iDeferredCount == 0
			&& deniedObserver.m_iFailedCount == 1
			&& deniedObserver.m_LastResult
			&& deniedObserver.m_LastResult.m_eFailure
				== VDEP_ESpawnFailure.REQUIRED_PAD_INVALID
			&& !service.IsRequestPending(deniedHandle),
			"missing or inaccessible required pad fails terminally without zone fallback");
		service.CloseSession("pad-batch-test-arena", deniedSessionId);

		int blockedSessionId = 514;
		opened = service.OpenSession(
			"pad-batch-test-arena",
			blockedSessionId,
			openFailure
		);
		if (!opened)
			return;
		VDEP_TestMutableParticipantProvider blockedProvider =
			new VDEP_TestMutableParticipantProvider();
		blockedProvider.SetBlocker(padPosition, 1);
		VDEP_TestQueueObserver blockedObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest blocked = MakeWorldRequest(
			"VD.Pad:blocked",
			blockedSessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"batch-team",
			blockedProvider,
			new VDEP_TestQueueMaterializer(standIn),
			blockedObserver
		);
		blocked.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		blocked.m_sRequiredPadKey = "batch-pad";
		blocked.m_bAllowBatching = false;
		int blockedHandle;
		VDEP_ESpawnFailure blockedFailure;
		bool blockedEnqueued = service.Enqueue(
			blocked,
			blockedHandle,
			blockedFailure
		);
		if (blockedEnqueued)
			service.ProcessOneForTests();
		state.Check(blockedEnqueued
			&& blockedObserver.m_iCommittedCount == 0
			&& blockedObserver.m_iDeferredCount == 1
			&& service.IsRequestPending(blockedHandle),
			"currently blocked exact pad remains queued for a later retry");
		service.CloseSession("pad-batch-test-arena", blockedSessionId);

		int recheckSessionId = 515;
		opened = service.OpenSession(
			"pad-batch-test-arena",
			recheckSessionId,
			openFailure
		);
		if (!opened)
			return;
		VDEP_TestMutableParticipantProvider recheckProvider =
			new VDEP_TestMutableParticipantProvider();
		VDEP_TestQueueObserver recheckObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest recheck = MakeWorldRequest(
			"VD.Pad:final-recheck",
			recheckSessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"batch-team",
			recheckProvider,
			new VDEP_TestQueueMaterializer(standIn),
			recheckObserver
		);
		recheck.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		recheck.m_sRequiredPadKey = "batch-pad";
		recheck.m_bAllowBatching = false;
		recheck.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
		int recheckHandle;
		VDEP_ESpawnFailure recheckFailure;
		bool recheckEnqueued = service.Enqueue(
			recheck,
			recheckHandle,
			recheckFailure
		);
		if (recheckEnqueued)
			service.ProcessOneForTests();
		recheckProvider.SetBlocker(padPosition, 1);
		if (recheckEnqueued)
			service.ExecutePendingFramePacedMaterializationForTests();
		state.Check(recheckEnqueued
			&& recheckObserver.m_iCommittedCount == 0
			&& recheckObserver.m_iDeferredCount == 1
			&& recheckObserver.m_LastResult
			&& recheckObserver.m_LastResult.m_sDetail
				== "selected_pad_blocked_before_materialization",
			"pad becoming blocked after selection is caught by final recheck");
		service.CloseSession("pad-batch-test-arena", recheckSessionId);
	}

	protected static void TestAutomaticBlockedPadFallsBackToZone(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		IEntity standIn = FindWorldEntity("VDEP_BatchStandInA");
		IEntity padEntity = FindWorldEntity("VDEP_PadBatchExactPad");
		if (!service || !standIn || !padEntity)
			return;

		int sessionId = 529;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			sessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestMutableParticipantProvider provider =
			new VDEP_TestMutableParticipantProvider();
		provider.SetBlocker(padEntity.GetOrigin(), 2);
		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest request = MakeWorldRequest(
			"VD.Automatic.BlockedPadFallback",
			sessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"batch-team",
			provider,
			new VDEP_TestQueueMaterializer(standIn),
			observer
		);
		request.m_bAllowBatching = false;
		int handle;
		VDEP_ESpawnFailure enqueueFailure;
		bool enqueued = service.Enqueue(request, handle, enqueueFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& observer.m_iCommittedCount == 1
			&& observer.m_iDeferredCount == 0
			&& observer.m_LastResult
			&& observer.m_LastResult.m_ePositionSource
				== VDEP_ESpawnPositionSource.GENERATED
			&& observer.m_LastResult.m_sPadKey.IsEmpty()
			&& !service.IsRequestPending(handle),
			"blocked automatic pad is rejected while the same request falls back to a safe generated zone position");
		service.CloseSession("pad-batch-test-arena", sessionId);
	}

	protected static void TestSaferGeneratedPositionBeatsPad(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		IEntity standIn = FindWorldEntity("VDEP_BatchStandInA");
		IEntity padEntity = FindWorldEntity("VDEP_PadBatchExactPad");
		if (!service || !standIn || !padEntity)
			return;

		int sessionId = 531;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			sessionId,
			openFailure))
		{
			return;
		}
		vector enemyPosition = padEntity.GetOrigin() + Vector(5, 0, 0);
		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest request = MakeWorldRequest(
			"VD.Automatic.SaferZone",
			sessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"batch-team",
			new VDEP_TestThreatParticipantProvider(enemyPosition),
			new VDEP_TestQueueMaterializer(standIn),
			observer
		);
		request.m_bAllowBatching = false;
		int handle;
		VDEP_ESpawnFailure enqueueFailure;
		bool enqueued = service.Enqueue(request, handle, enqueueFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& observer.m_iCommittedCount == 1
			&& observer.m_LastResult
			&& observer.m_LastResult.m_ePositionSource
				== VDEP_ESpawnPositionSource.GENERATED
			&& observer.m_LastResult.m_eEnemySafety
				< VDEP_EEnemySafetyTier.BEST_AVAILABLE,
			"safer generated position wins before VoroDeploy relaxes to a less-safe authored pad");
		service.CloseSession("pad-batch-test-arena", sessionId);
	}

	protected static void TestAutomaticBatchCommitsAtomically(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		if (!service || !transaction)
			return;
		int sessionId = 516;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			sessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestAtomicBatchObserver observer =
			new VDEP_TestAtomicBatchObserver(transaction, 2);
		VDEP_SpawnRequest first = MakeBatchRequest(
			"VD.Batch.Automatic:first",
			sessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		VDEP_SpawnRequest second = MakeBatchRequest(
			"VD.Batch.Automatic:second",
			sessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		if (enqueued)
			service.ProcessOneForTests();
		bool spacingValid = observer.m_aCommittedPositions.Count() == 2
			&& vector.DistanceXZ(
				observer.m_aCommittedPositions[0],
				observer.m_aCommittedPositions[1]) + 0.001 >= 2
			&& vector.DistanceXZ(
				observer.m_aCommittedPositions[0],
				observer.m_aCommittedPositions[1]) <= 6.001;
		state.Check(enqueued
			&& observer.m_iCommittedCount == 2
			&& observer.m_aCommittedBatchIds.Count() == 2
			&& observer.m_aCommittedBatchIds[0] > 0
			&& observer.m_aCommittedBatchIds[0]
				== observer.m_aCommittedBatchIds[1]
			&& observer.m_aCommittedBatchSizes[0] == 2
			&& observer.m_aCommittedBatchSizes[1] == 2
			&& !observer.m_bObservedPartialMaterialization
			&& spacingValid
			&& observer.m_aCommittedPadKeys.Count() == 2
			&& observer.m_aCommittedPadKeys[0] == "batch-pad"
			&& observer.m_aCommittedPadKeys[1] == "batch-pad",
			"automatic batch prefers one authored pad at the same safety tier and publishes atomically");
		state.Check(transaction.m_aMaterializedRequestKeys.Count() == 2
			&& transaction.m_aMaterializedRequestKeys[0]
				== "VD.Batch.Automatic:first"
			&& transaction.m_aMaterializedRequestKeys[1]
				== "VD.Batch.Automatic:second",
			"automatic destination choice preserves FIFO order through materialization");
		service.CloseSession("pad-batch-test-arena", sessionId);
	}

	protected static void TestPadBatchUsesOneDestination(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		IEntity padEntity = FindWorldEntity("VDEP_PadBatchExactPad");
		if (!service || !transaction || !padEntity)
			return;
		int sessionId = 517;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			sessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestAtomicBatchObserver observer =
			new VDEP_TestAtomicBatchObserver(transaction, 2);
		VDEP_SpawnRequest first = MakeBatchRequest(
			"VD.Batch.Pad:first",
			sessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer,
			VDEP_ESpawnDestinationPolicy.EXACT_PAD,
			"batch-pad"
		);
		VDEP_SpawnRequest second = MakeBatchRequest(
			"VD.Batch.Pad:second",
			sessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer,
			VDEP_ESpawnDestinationPolicy.EXACT_PAD,
			"batch-pad"
		);
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		if (enqueued)
			service.ProcessOneForTests();
		vector padPosition = padEntity.GetOrigin();
		bool sharedPad = observer.m_aCommittedPadKeys.Count() == 2
			&& observer.m_aCommittedPadKeys[0] == "batch-pad"
			&& observer.m_aCommittedPadKeys[1] == "batch-pad"
			&& observer.m_aCommittedPositions.Count() == 2
			&& vector.DistanceXZ(
				observer.m_aCommittedPositions[0],
				padPosition) <= 3
			&& vector.DistanceXZ(
				observer.m_aCommittedPositions[1],
				padPosition) <= 3;
		state.Check(enqueued
			&& observer.m_iCommittedCount == 2
			&& !observer.m_bObservedPartialMaterialization
			&& sharedPad,
			"one exact pad is the shared destination for the whole pedestrian batch");
		service.CloseSession("pad-batch-test-arena", sessionId);

		int dynamicSessionId = 518;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			dynamicSessionId,
			openFailure))
		{
			return;
		}
		transaction = MakeBatchTransaction();
		VDEP_TestQueueObserver dynamicObserver = new VDEP_TestQueueObserver();
		VDEP_TestMutableParticipantProvider dynamicProvider =
			new VDEP_TestMutableParticipantProvider();
		dynamicProvider.SetDelayedBlocker(padPosition, 2, 4);
		first = MakeBatchRequest(
			"VD.Batch.Dynamic:first",
			dynamicSessionId,
			dynamicProvider,
			transaction,
			dynamicObserver,
			VDEP_ESpawnDestinationPolicy.EXACT_PAD,
			"batch-pad"
		);
		second = MakeBatchRequest(
			"VD.Batch.Dynamic:second",
			dynamicSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			dynamicObserver,
			VDEP_ESpawnDestinationPolicy.EXACT_PAD,
			"batch-pad"
		);
		enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& transaction.m_aMaterializedRequestKeys.IsEmpty()
			&& dynamicObserver.m_iCommittedCount == 0,
			"whole batch is rechecked against a newly appeared blocker before creating anything");
		service.CloseSession("pad-batch-test-arena", dynamicSessionId);
	}

	protected static void TestBatchRollbackAndDeadlineBreakup(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		if (!service || !transaction)
			return;
		int rollbackSessionId = 519;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			rollbackSessionId,
			openFailure))
		{
			return;
		}
		transaction.Reset(1);
		VDEP_TestQueueObserver rollbackObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest first = MakeBatchRequest(
			"VD.Batch.Rollback:first",
			rollbackSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			rollbackObserver
		);
		VDEP_SpawnRequest second = MakeBatchRequest(
			"VD.Batch.Rollback:second",
			rollbackSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			rollbackObserver
		);
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& rollbackObserver.m_iCommittedCount == 0
			&& transaction.m_aMaterializedRequestKeys.Count() == 1
			&& transaction.m_aRolledBackRequestKeys.Count() == 1
			&& transaction.m_aRolledBackRequestKeys[0]
				== "VD.Batch.Rollback:first"
			&& service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle),
			"partial batch materialization rolls back and publishes no commit");
		service.CloseSession("pad-batch-test-arena", rollbackSessionId);

		int rollbackFailureSessionId = 522;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			rollbackFailureSessionId,
			openFailure))
		{
			return;
		}
		transaction = MakeBatchTransaction();
		transaction.Reset(1, false);
		VDEP_TestQueueObserver rollbackFailureObserver =
			new VDEP_TestQueueObserver();
		first = MakeBatchRequest(
			"VD.Batch.RollbackFailure:first",
			rollbackFailureSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			rollbackFailureObserver
		);
		second = MakeBatchRequest(
			"VD.Batch.RollbackFailure:second",
			rollbackFailureSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			rollbackFailureObserver
		);
		enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& rollbackFailureObserver.m_iCommittedCount == 0
			&& rollbackFailureObserver.m_iFailedCount == 2
			&& rollbackFailureObserver.m_LastResult
			&& rollbackFailureObserver.m_LastResult.m_eFailure
				== VDEP_ESpawnFailure.MATERIALIZER_CONTRACT_FAILED
			&& !service.IsRequestPending(firstHandle)
			&& !service.IsRequestPending(secondHandle),
			"a failed batch rollback terminates the transaction instead of duplicating it on retry");
		service.CloseSession(
			"pad-batch-test-arena",
			rollbackFailureSessionId
		);

		int deadlineSessionId = 520;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			deadlineSessionId,
			openFailure))
		{
			return;
		}
		transaction = MakeBatchTransaction();
		VDEP_TestQueueObserver deadlineObserver = new VDEP_TestQueueObserver();
		first = MakeBatchRequest(
			"VD.Batch.Deadline:first",
			deadlineSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			deadlineObserver
		);
		second = MakeBatchRequest(
			"VD.Batch.Deadline:second",
			deadlineSessionId,
			new VDEP_TestFailingParticipantProvider(),
			transaction,
			deadlineObserver
		);
		enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		bool expired = enqueued
			&& service.ExpireBatchWindowForTests(firstHandle);
		if (expired)
			service.ProcessOneForTests();
		state.Check(expired
			&& deadlineObserver.m_iCommittedCount == 1
			&& deadlineObserver.m_aCommittedRequestKeys[0]
				== "VD.Batch.Deadline:first"
			&& deadlineObserver.m_aCommittedBatchSizes[0] == 1
			&& !service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle),
			"expired batch uses the largest safe FIFO prefix and leaves overflow queued");
		service.CloseSession("pad-batch-test-arena", deadlineSessionId);
	}

	protected static void TestBatchParticipantFailures(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		if (!service || !transaction)
			return;

		int cancelledSessionId = 524;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			cancelledSessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestQueueObserver cancelledObserver =
			new VDEP_TestQueueObserver();
		VDEP_SpawnRequest cancelled = MakeBatchRequest(
			"VD.Batch.Participant:cancelled",
			cancelledSessionId,
			new VDEP_TestOutcomeParticipantProvider(
				VDEP_ESpawnParticipantOutcome.CANCELLED),
			transaction,
			cancelledObserver
		);
		VDEP_SpawnRequest cancelledPeer = MakeBatchRequest(
			"VD.Batch.Participant:cancelled-peer",
			cancelledSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			cancelledObserver
		);
		int cancelledHandle;
		int cancelledPeerHandle;
		VDEP_ESpawnFailure cancelledFailure;
		VDEP_ESpawnFailure cancelledPeerFailure;
		bool cancelledEnqueued = service.Enqueue(
			cancelled,
			cancelledHandle,
			cancelledFailure)
			&& service.Enqueue(
				cancelledPeer,
				cancelledPeerHandle,
				cancelledPeerFailure);
		if (cancelledEnqueued)
			service.ProcessOneForTests();
		state.Check(cancelledEnqueued
			&& cancelledObserver.m_eLastState
				== VDEP_ESpawnRequestState.CANCELLED
			&& !service.IsRequestPending(cancelledHandle)
			&& service.IsRequestPending(cancelledPeerHandle)
			&& transaction.m_aMaterializedRequestKeys.IsEmpty(),
			"a cancelled batch-head participant provider terminates that request instead of entering a capacity loop");
		service.CloseSession("pad-batch-test-arena", cancelledSessionId);

		int fatalSessionId = 525;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			fatalSessionId,
			openFailure))
		{
			return;
		}
		transaction = MakeBatchTransaction();
		VDEP_TestQueueObserver fatalObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest fatal = MakeBatchRequest(
			"VD.Batch.Participant:fatal",
			fatalSessionId,
			new VDEP_TestOutcomeParticipantProvider(
				VDEP_ESpawnParticipantOutcome.FATAL),
			transaction,
			fatalObserver
		);
		VDEP_SpawnRequest fatalPeer = MakeBatchRequest(
			"VD.Batch.Participant:fatal-peer",
			fatalSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			fatalObserver
		);
		int fatalHandle;
		int fatalPeerHandle;
		VDEP_ESpawnFailure fatalFailure;
		VDEP_ESpawnFailure fatalPeerFailure;
		bool fatalEnqueued = service.Enqueue(
			fatal,
			fatalHandle,
			fatalFailure)
			&& service.Enqueue(
				fatalPeer,
				fatalPeerHandle,
				fatalPeerFailure);
		if (fatalEnqueued)
			service.ProcessOneForTests();
		state.Check(fatalEnqueued
			&& fatalObserver.m_iFailedCount == 1
			&& fatalObserver.m_LastResult
			&& fatalObserver.m_LastResult.m_eFailure
				== VDEP_ESpawnFailure.PARTICIPANT_PROVIDER_FAILED
			&& fatalObserver.m_LastResult.m_eFailureDisposition
				== VDEP_ESpawnFailureDisposition.TERMINAL
			&& !service.IsRequestPending(fatalHandle)
			&& service.IsRequestPending(fatalPeerHandle)
			&& transaction.m_aMaterializedRequestKeys.IsEmpty(),
			"a fatal batch-head participant provider fails that request instead of entering a capacity loop");
		service.CloseSession("pad-batch-test-arena", fatalSessionId);
	}

	protected static void TestBatchStrictFIFO(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		if (!service || !transaction)
			return;
		int sessionId = 523;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			sessionId,
			openFailure))
		{
			return;
		}

		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest first = MakeBatchRequest(
			"VD.Batch.FIFO:first",
			sessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		VDEP_SpawnRequest second = MakeBatchRequest(
			"VD.Batch.FIFO:second",
			sessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		VDEP_SpawnRequest third = MakeBatchRequest(
			"VD.Batch.FIFO:third",
			sessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		int firstHandle;
		int secondHandle;
		int thirdHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		VDEP_ESpawnFailure thirdFailure;
		bool enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure)
			&& service.Enqueue(third, thirdHandle, thirdFailure);
		bool delayed = enqueued
			&& service.DelayRequestForTests(secondHandle, 10000);
		if (delayed)
			service.ProcessOneForTests();
		bool waitedForPrefix = delayed
			&& observer.m_iCommittedCount == 0
			&& service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle)
			&& service.IsRequestPending(thirdHandle);

		bool expired = waitedForPrefix
			&& service.ExpireBatchWindowForTests(firstHandle);
		if (expired)
			service.ProcessOneForTests();
		state.Check(expired
			&& observer.m_iCommittedCount == 1
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.Batch.FIFO:first"
			&& !service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle)
			&& service.IsRequestPending(thirdHandle),
			"a delayed middle member is a FIFO barrier and cannot be skipped by a later compatible request");
		service.CloseSession("pad-batch-test-arena", sessionId);

		int incompatibleSessionId = 526;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			incompatibleSessionId,
			openFailure))
		{
			return;
		}
		transaction = MakeBatchTransaction();
		observer = new VDEP_TestQueueObserver();
		first = MakeBatchRequest(
			"VD.Batch.FIFO.Incompatible:first",
			incompatibleSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		second = MakeBatchRequest(
			"VD.Batch.FIFO.Incompatible:second",
			incompatibleSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		second.m_sBatchCompatibilityKey = "VD_DIFFERENT_INTENT";
		third = MakeBatchRequest(
			"VD.Batch.FIFO.Incompatible:third",
			incompatibleSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure)
			&& service.Enqueue(third, thirdHandle, thirdFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& observer.m_iCommittedCount == 1
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.Batch.FIFO.Incompatible:first"
			&& !service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle)
			&& service.IsRequestPending(thirdHandle),
			"an incompatible next player releases the head alone and remains a FIFO barrier to later peers");
		service.CloseSession("pad-batch-test-arena", incompatibleSessionId);

		int nonPlayerSessionId = 529;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			nonPlayerSessionId,
			openFailure))
		{
			return;
		}
		transaction = MakeBatchTransaction();
		observer = new VDEP_TestQueueObserver();
		first = MakeBatchRequest(
			"VD.Batch.PlayerFIFO:first",
			nonPlayerSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		second = MakeBatchRequest(
			"VD.Batch.PlayerFIFO:non-player",
			nonPlayerSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		second.m_bPlayerSpawnRequest = false;
		second.m_sBatchCompatibilityKey = "VD_NON_PLAYER_WORK";
		third = MakeBatchRequest(
			"VD.Batch.PlayerFIFO:third",
			nonPlayerSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure)
			&& service.Enqueue(third, thirdHandle, thirdFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& observer.m_iCommittedCount == 2
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.Batch.PlayerFIFO:first"
			&& observer.m_aCommittedRequestKeys[1]
				== "VD.Batch.PlayerFIFO:third"
			&& !service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle)
			&& !service.IsRequestPending(thirdHandle),
			"non-player work is not a barrier between compatible FIFO player spawns");
		service.CloseSession("pad-batch-test-arena", nonPlayerSessionId);
	}

	protected static void TestTeamlessRequestsNeverBatch(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		if (!service || !transaction)
			return;
		int sessionId = 521;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			sessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest first = MakeWorldRequest(
			"VD.Teamless:first",
			sessionId,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestBatchMaterializer(transaction),
			observer
		);
		VDEP_SpawnRequest second = MakeWorldRequest(
			"VD.Teamless:second",
			sessionId,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestBatchMaterializer(transaction),
			observer
		);
		first.m_bAllowBatching = true;
		second.m_bAllowBatching = true;
		first.m_sBatchCompatibilityKey = "TEAMLESS_MUST_BYPASS";
		second.m_sBatchCompatibilityKey = "TEAMLESS_MUST_BYPASS";
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool enqueued = service.Enqueue(first, firstHandle, firstFailure)
			&& service.Enqueue(second, secondHandle, secondFailure);
		if (enqueued)
			service.ProcessOneForTests();
		state.Check(enqueued
			&& observer.m_iCommittedCount == 1
			&& observer.m_aCommittedBatchIds[0] == 0
			&& !service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle),
			"the shared teamless player queue spawns one head at a time without batching");
		service.CloseSession("pad-batch-test-arena", sessionId);
	}

	// These generic queue cases remain separate from the batch-specific coverage
	// above so replacement and FIFO regressions keep narrow failure signals.
	protected static void TestQueueReplacementPreservesFIFO(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		if (!service)
			return;

		int sessionId = 502;
		VDEP_ESpawnFailure openFailure;
		bool sessionOpened = service.OpenSession(
			"test-arena",
			sessionId,
			openFailure
		);
		state.Check(sessionOpened,
			"queue replacement test opens the generic validation arena");
		if (!sessionOpened)
			return;

		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest first = MakeQueueRequest(
			"VD.QueueReplace:first",
			sessionId,
			owner,
			observer
		);
		VDEP_SpawnRequest second = MakeQueueRequest(
			"VD.QueueReplace:second",
			sessionId,
			owner,
			observer
		);
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool firstEnqueued = service.Enqueue(
			first,
			firstHandle,
			firstFailure
		);
		bool secondEnqueued = service.Enqueue(
			second,
			secondHandle,
			secondFailure
		);
		state.Check(firstEnqueued && secondEnqueued,
			"queue replacement test enqueues two FIFO peers");
		if (!firstEnqueued || !secondEnqueued)
		{
			service.CloseSession("test-arena", sessionId);
			return;
		}

		VDEP_SpawnRequest changedQueueClass = MakeQueueRequest(
			"VD.QueueReplace:first",
			sessionId,
			owner,
			observer
		);
		changedQueueClass.m_bPlayerSpawnRequest = true;
		VDEP_ESpawnFailure changedQueueClassFailure;
		bool changedQueueClassAccepted = service.ReplacePending(
			firstHandle,
			changedQueueClass,
			changedQueueClassFailure
		);
		state.Check(!changedQueueClassAccepted
			&& changedQueueClassFailure
				== VDEP_ESpawnFailure.REQUEST_IDENTITY_MISMATCH,
			"pending replacement cannot change a queued handle between generic and player FIFO classes");

		VDEP_SpawnRequest replacement = MakeQueueRequest(
			"VD.QueueReplace:first",
			sessionId,
			owner,
			observer
		);
		replacement.m_sPhaseLabel = "replacement-payload";
		VDEP_ESpawnFailure replaceFailure;
		bool replaced = service.ReplacePending(
			firstHandle,
			replacement,
			replaceFailure
		);
		state.Check(replaced,
			"pending replacement accepts the same request identity");
		if (replaced)
			service.ProcessOneForTests();

		state.Check(observer.m_iCommittedCount == 1
			&& observer.m_aCommittedRequestKeys.Count() == 1
			&& observer.m_aCommittedPhaseLabels.Count() == 1
			&& observer.m_aCommittedRequestHandles.Count() == 1
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.QueueReplace:first"
			&& observer.m_aCommittedPhaseLabels[0]
				== "replacement-payload"
			&& observer.m_aCommittedRequestHandles[0] == firstHandle,
			"replacement keeps its handle and FIFO position while using the new payload");
		state.Check(!service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle),
			"only the original FIFO head commits on the first worker tick");
		service.CloseSession("test-arena", sessionId);
	}

	protected static void TestGenericQueueFIFO(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		if (!service)
			return;

		int sessionId = 503;
		VDEP_ESpawnFailure openFailure;
		bool sessionOpened = service.OpenSession(
			"test-arena",
			sessionId,
			openFailure
		);
		state.Check(sessionOpened,
			"generic FIFO test opens the validation arena");
		if (!sessionOpened)
			return;

		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest first = MakeQueueRequest(
			"VD.GenericFIFO:first",
			sessionId,
			owner,
			observer
		);
		VDEP_SpawnRequest second = MakeQueueRequest(
			"VD.GenericFIFO:second",
			sessionId,
			owner,
			observer
		);
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool firstEnqueued = service.Enqueue(first, firstHandle, firstFailure);
		bool secondEnqueued = service.Enqueue(
			second,
			secondHandle,
			secondFailure
		);
		state.Check(firstEnqueued && secondEnqueued,
			"generic FIFO test enqueues two requests");
		if (!firstEnqueued || !secondEnqueued)
		{
			service.CloseSession("test-arena", sessionId);
			return;
		}

		service.ProcessOneForTests();
		state.Check(observer.m_iCommittedCount == 1
			&& observer.m_aCommittedRequestKeys.Count() == 1
			&& observer.m_aCommittedRequestHandles.Count() == 1
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.GenericFIFO:first"
			&& observer.m_aCommittedRequestHandles[0] == firstHandle,
			"generic requests with the same fairness key commit FIFO");
		state.Check(!service.IsRequestPending(firstHandle)
			&& service.IsRequestPending(secondHandle),
			"the later generic request remains queued after the FIFO head commits");
		service.CloseSession("test-arena", sessionId);
	}

	protected static void TestPlayerQueueScheduling(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		if (!service)
			return;

		VDEP_ESpawnFailure openFailure;
		int roundRobinSessionId = 531;
		if (!service.OpenSession(
			"test-arena",
			roundRobinSessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest teamAFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.RoundRobin:A-human",
			roundRobinSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-a",
			new VDEP_TestQueueParticipantProvider()
		);
		VDEP_SpawnRequest teamASecond = MakePlayerQueueRequest(
			"VD.PlayerQueue.RoundRobin:A-bot",
			roundRobinSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-a",
			new VDEP_TestQueueParticipantProvider()
		);
		VDEP_SpawnRequest teamBFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.RoundRobin:B-bot",
			roundRobinSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-b",
			new VDEP_TestQueueParticipantProvider()
		);
		VDEP_SpawnRequest teamBSecond = MakePlayerQueueRequest(
			"VD.PlayerQueue.RoundRobin:B-human",
			roundRobinSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-b",
			new VDEP_TestQueueParticipantProvider()
		);
		int teamAFirstHandle;
		int teamASecondHandle;
		int teamBFirstHandle;
		int teamBSecondHandle;
		VDEP_ESpawnFailure enqueueFailure;
		bool roundRobinEnqueued = service.Enqueue(
			teamAFirst,
			teamAFirstHandle,
			enqueueFailure)
			&& service.Enqueue(
				teamASecond,
				teamASecondHandle,
				enqueueFailure)
			&& service.Enqueue(
				teamBFirst,
				teamBFirstHandle,
				enqueueFailure)
			&& service.Enqueue(
				teamBSecond,
				teamBSecondHandle,
				enqueueFailure);
		VDEP_SpawnRequest movedTeam = MakePlayerQueueRequest(
			"VD.PlayerQueue.RoundRobin:A-human",
			roundRobinSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-b",
			new VDEP_TestQueueParticipantProvider()
		);
		VDEP_ESpawnFailure moveFailure;
		bool moved = roundRobinEnqueued && service.ReplacePending(
			teamAFirstHandle,
			movedTeam,
			moveFailure
		);
		state.Check(!moved
			&& moveFailure == VDEP_ESpawnFailure.REQUEST_IDENTITY_MISMATCH,
			"pending player replacement cannot move its FIFO position to another team queue");
		if (roundRobinEnqueued)
		{
			service.ProcessOneForTests();
			service.ProcessOneForTests();
			service.ProcessOneForTests();
			service.ProcessOneForTests();
		}
		state.Check(roundRobinEnqueued
			&& observer.m_aCommittedRequestKeys.Count() == 4
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.PlayerQueue.RoundRobin:A-human"
			&& observer.m_aCommittedRequestKeys[1]
				== "VD.PlayerQueue.RoundRobin:B-bot"
			&& observer.m_aCommittedRequestKeys[2]
				== "VD.PlayerQueue.RoundRobin:A-bot"
			&& observer.m_aCommittedRequestKeys[3]
				== "VD.PlayerQueue.RoundRobin:B-human",
			"human and bot characters share named-team FIFO queues scheduled round-robin");
		service.CloseSession("test-arena", roundRobinSessionId);

		int retrySessionId = 532;
		if (!service.OpenSession("test-arena", retrySessionId, openFailure))
			return;
		observer = new VDEP_TestQueueObserver();
		teamAFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.Retry:A1",
			retrySessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-a",
			new VDEP_TestFailingParticipantProvider()
		);
		teamASecond = MakePlayerQueueRequest(
			"VD.PlayerQueue.Retry:A2",
			retrySessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-a",
			new VDEP_TestQueueParticipantProvider()
		);
		teamBFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.Retry:B1",
			retrySessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-b",
			new VDEP_TestQueueParticipantProvider()
		);
		bool retryEnqueued = service.Enqueue(
			teamAFirst,
			teamAFirstHandle,
			enqueueFailure)
			&& service.Enqueue(
				teamASecond,
				teamASecondHandle,
				enqueueFailure)
			&& service.Enqueue(
				teamBFirst,
				teamBFirstHandle,
				enqueueFailure);
		if (retryEnqueued)
		{
			service.ProcessOneForTests();
			service.ProcessOneForTests();
		}
		state.Check(retryEnqueued
			&& observer.m_iDeferredCount == 1
			&& observer.m_aCommittedRequestKeys.Count() == 1
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.PlayerQueue.Retry:B1"
			&& service.IsRequestPending(teamAFirstHandle)
			&& service.IsRequestPending(teamASecondHandle),
			"a retry-delayed queue head blocks its teammates but does not block another player queue");
		service.CloseSession("test-arena", retrySessionId);

		int terminalSessionId = 533;
		if (!service.OpenSession("test-arena", terminalSessionId, openFailure))
			return;
		observer = new VDEP_TestQueueObserver();
		teamAFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.Terminal:A1",
			terminalSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-a",
			new VDEP_TestOutcomeParticipantProvider(
				VDEP_ESpawnParticipantOutcome.FATAL)
		);
		teamASecond = MakePlayerQueueRequest(
			"VD.PlayerQueue.Terminal:A2",
			terminalSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-a",
			new VDEP_TestQueueParticipantProvider()
		);
		teamBFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.Terminal:B1",
			terminalSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-b",
			new VDEP_TestQueueParticipantProvider()
		);
		bool terminalEnqueued = service.Enqueue(
			teamAFirst,
			teamAFirstHandle,
			enqueueFailure)
			&& service.Enqueue(
				teamASecond,
				teamASecondHandle,
				enqueueFailure)
			&& service.Enqueue(
				teamBFirst,
				teamBFirstHandle,
				enqueueFailure);
		if (terminalEnqueued)
		{
			service.ProcessOneForTests();
			service.ProcessOneForTests();
			service.ProcessOneForTests();
		}
		state.Check(terminalEnqueued
			&& observer.m_iFailedCount == 1
			&& observer.m_aCommittedRequestKeys.Count() == 2
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.PlayerQueue.Terminal:B1"
			&& observer.m_aCommittedRequestKeys[1]
				== "VD.PlayerQueue.Terminal:A2"
			&& !service.IsRequestPending(teamAFirstHandle)
			&& !service.IsRequestPending(teamASecondHandle),
			"a terminal player failure removes the head and the queue advances on its next round-robin turn");
		service.CloseSession("test-arena", terminalSessionId);

		int teamlessSessionId = 534;
		if (!service.OpenSession("test-arena", teamlessSessionId, openFailure))
			return;
		observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest teamlessFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.Teamless:T1",
			teamlessSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			new VDEP_TestQueueParticipantProvider()
		);
		VDEP_SpawnRequest teamlessSecond = MakePlayerQueueRequest(
			"VD.PlayerQueue.Teamless:T2",
			teamlessSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.TEAMLESS,
			"",
			new VDEP_TestQueueParticipantProvider()
		);
		teamAFirst = MakePlayerQueueRequest(
			"VD.PlayerQueue.Teamless:A1",
			teamlessSessionId,
			owner,
			observer,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"queue-team-a",
			new VDEP_TestQueueParticipantProvider()
		);
		int teamlessFirstHandle;
		int teamlessSecondHandle;
		bool teamlessEnqueued = service.Enqueue(
			teamlessFirst,
			teamlessFirstHandle,
			enqueueFailure)
			&& service.Enqueue(
				teamlessSecond,
				teamlessSecondHandle,
				enqueueFailure)
			&& service.Enqueue(
				teamAFirst,
				teamAFirstHandle,
				enqueueFailure);
		if (teamlessEnqueued)
		{
			service.ProcessOneForTests();
			service.ProcessOneForTests();
			service.ProcessOneForTests();
		}
		state.Check(teamlessEnqueued
			&& observer.m_aCommittedRequestKeys.Count() == 3
			&& observer.m_aCommittedRequestKeys[0]
				== "VD.PlayerQueue.Teamless:T1"
			&& observer.m_aCommittedRequestKeys[1]
				== "VD.PlayerQueue.Teamless:A1"
			&& observer.m_aCommittedRequestKeys[2]
				== "VD.PlayerQueue.Teamless:T2"
			&& observer.m_aCommittedBatchIds[0] == 0
			&& observer.m_aCommittedBatchIds[2] == 0,
			"all teamless players share one FIFO round-robin queue and always materialize individually");
		service.CloseSession("test-arena", teamlessSessionId);

		int batchSessionId = 535;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			batchSessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		if (!transaction)
		{
			service.CloseSession("pad-batch-test-arena", batchSessionId);
			return;
		}
		observer = new VDEP_TestQueueObserver();
		teamAFirst = MakeBatchRequest(
			"VD.PlayerQueue.Batch:A1",
			batchSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		teamASecond = MakeBatchRequest(
			"VD.PlayerQueue.Batch:A2",
			batchSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			observer
		);
		teamASecond.m_sFairnessKey = "ignored-player-fairness-override";
		VDEP_SpawnRequest otherTeam = MakeWorldRequest(
			"VD.PlayerQueue.Batch:B1",
			batchSessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"other-team",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(owner),
			observer
		);
		otherTeam.m_bPlayerSpawnRequest = true;
		otherTeam.m_bAllowBatching = false;
		int otherTeamHandle;
		bool batchEnqueued = service.Enqueue(
			teamAFirst,
			teamAFirstHandle,
			enqueueFailure)
			&& service.Enqueue(
				otherTeam,
				otherTeamHandle,
				enqueueFailure)
			&& service.Enqueue(
				teamASecond,
				teamASecondHandle,
				enqueueFailure);
		if (batchEnqueued)
			service.ProcessOneForTests();
		state.Check(batchEnqueued
			&& transaction.m_aMaterializedRequestKeys.Count() == 2
			&& transaction.m_aMaterializedRequestKeys[0]
				== "VD.PlayerQueue.Batch:A1"
			&& transaction.m_aMaterializedRequestKeys[1]
				== "VD.PlayerQueue.Batch:A2"
			&& service.IsRequestPending(otherTeamHandle),
			"a named-team batch uses consecutive members of its own queue despite interleaved submissions and a legacy fairness override");
		service.CloseSession("pad-batch-test-arena", batchSessionId);
	}

	protected static void TestRoundStartRequestUsesNormalDestinationWithoutDesignation(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		if (!service)
			return;

		int sessionId = 504;
		VDEP_ESpawnFailure openFailure;
		bool sessionOpened = service.OpenSession(
			"test-arena",
			sessionId,
			openFailure
		);
		state.Check(sessionOpened,
			"round-start failure test opens the generic validation arena");
		if (!sessionOpened)
			return;

		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest request = MakeQueueRequest(
			"VD.RoundStart:missing-designation",
			sessionId,
			owner,
			observer
		);
		request.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		int handle;
		VDEP_ESpawnFailure enqueueFailure;
		bool enqueued = service.Enqueue(request, handle, enqueueFailure);
		state.Check(enqueued,
			"explicit round-start request reaches the real queue path");
		if (enqueued)
			service.ProcessOneForTests();

		state.Check(observer.m_iCommittedCount == 1
			&& observer.m_LastResult
			&& observer.m_LastResult.m_eTiming
				== VDEP_ESpawnTiming.ROUND_START
			&& observer.m_LastResult.m_ePositionSource
				== VDEP_ESpawnPositionSource.GENERATED,
			"round start without special authoring uses the normal automatic destination set");
		state.Check(!service.IsRequestPending(handle),
			"round start without special authoring completes normally");
		service.CloseSession("test-arena", sessionId);
	}

	protected static void TestRoundStartExactPadWithoutDesignation(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = GetQueueService(owner);
		IEntity standIn = FindWorldEntity("VDEP_BatchStandInA");
		if (!service || !standIn)
			return;

		int soloSessionId = 527;
		VDEP_ESpawnFailure openFailure;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			soloSessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestQueueObserver soloObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest solo = MakeWorldRequest(
			"VD.RoundStart.Pad:missing-designation",
			soloSessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"missing-round-start-team",
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(standIn),
			soloObserver
		);
		solo.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		solo.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		solo.m_sRequiredPadKey = "no-start-pad";
		solo.m_bAllowBatching = false;
		int soloHandle;
		VDEP_ESpawnFailure soloFailure;
		bool soloEnqueued = service.Enqueue(solo, soloHandle, soloFailure);
		if (soloEnqueued)
			service.ProcessOneForTests();
		state.Check(soloEnqueued
			&& soloObserver.m_iCommittedCount == 1
			&& soloObserver.m_iFailedCount == 0
			&& soloObserver.m_iDeferredCount == 0
			&& soloObserver.m_LastResult
			&& soloObserver.m_LastResult.m_ePositionSource
				== VDEP_ESpawnPositionSource.AUTHORED_PAD
			&& soloObserver.m_LastResult.m_sPadKey == "no-start-pad"
			&& !service.IsRequestPending(soloHandle),
			"an exact-pad constraint remains usable when no special round-start destination is authored");
		service.CloseSession("pad-batch-test-arena", soloSessionId);

		int batchSessionId = 528;
		if (!service.OpenSession(
			"pad-batch-test-arena",
			batchSessionId,
			openFailure))
		{
			return;
		}
		VDEP_TestBatchTransactionState transaction = MakeBatchTransaction();
		if (!transaction)
		{
			service.CloseSession("pad-batch-test-arena", batchSessionId);
			return;
		}
		VDEP_TestQueueObserver batchObserver = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest first = MakeBatchRequest(
			"VD.RoundStart.Pad.Batch:first",
			batchSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			batchObserver,
			VDEP_ESpawnDestinationPolicy.EXACT_PAD,
			"no-start-pad"
		);
		VDEP_SpawnRequest second = MakeBatchRequest(
			"VD.RoundStart.Pad.Batch:second",
			batchSessionId,
			new VDEP_TestQueueParticipantProvider(),
			transaction,
			batchObserver,
			VDEP_ESpawnDestinationPolicy.EXACT_PAD,
			"no-start-pad"
		);
		first.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		second.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
		first.m_sTeamKey = "missing-round-start-team";
		first.m_sFairnessKey = "missing-round-start-team";
		second.m_sTeamKey = "missing-round-start-team";
		second.m_sFairnessKey = "missing-round-start-team";
		int firstHandle;
		int secondHandle;
		VDEP_ESpawnFailure firstFailure;
		VDEP_ESpawnFailure secondFailure;
		bool batchEnqueued = service.Enqueue(
			first,
			firstHandle,
			firstFailure)
			&& service.Enqueue(
				second,
				secondHandle,
				secondFailure);
		if (batchEnqueued)
			service.ProcessOneForTests();
		state.Check(batchEnqueued
			&& batchObserver.m_iCommittedCount == 2
			&& batchObserver.m_iFailedCount == 0
			&& batchObserver.m_iDeferredCount == 0
			&& !service.IsRequestPending(firstHandle)
			&& !service.IsRequestPending(secondHandle)
			&& transaction.m_aMaterializedRequestKeys.Count() == 2,
			"a round-start exact-pad batch does not require separate round-start authoring");
		service.CloseSession("pad-batch-test-arena", batchSessionId);
	}

	protected static VDEP_SpawnRequest MakeWorldRequest(
		string requestKey,
		int sessionId,
		VDEP_ESpawnAffiliation affiliation,
		string teamKey,
		VDEP_SpawnParticipantProvider participantProvider,
		VDEP_SpawnMaterializer materializer,
		VDEP_SpawnRequestObserver observer)
	{
		VDEP_SpawnActorProfile actor = VDEP_SpawnActorProfile.Create(
			0.5,
			2,
			0.25,
			0.25,
			false
		);
		if (affiliation == VDEP_ESpawnAffiliation.TEAMLESS)
		{
			return VDEP_SpawnRequest.CreateTeamless(
				requestKey,
				"pad-batch-test-arena",
				sessionId,
				actor,
				participantProvider,
				materializer,
				observer
			);
		}
		return VDEP_SpawnRequest.Create(
			requestKey,
			"pad-batch-test-arena",
			sessionId,
			teamKey,
			actor,
			participantProvider,
			materializer,
			observer
		);
	}

	protected static VDEP_SpawnRequest MakeBatchRequest(
		string requestKey,
		int sessionId,
		VDEP_SpawnParticipantProvider participantProvider,
		VDEP_TestBatchTransactionState transaction,
		VDEP_SpawnRequestObserver observer,
		VDEP_ESpawnDestinationPolicy destinationPolicy =
			VDEP_ESpawnDestinationPolicy.AUTOMATIC,
		string requiredPadKey = "")
	{
		VDEP_SpawnRequest request = MakeWorldRequest(
			requestKey,
			sessionId,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			"batch-team",
			participantProvider,
			new VDEP_TestBatchMaterializer(transaction),
			observer
		);
		request.m_bPlayerSpawnRequest = true;
		request.m_bAllowBatching = true;
		request.m_sBatchCompatibilityKey = "VDEP_TEST_PLAYER_BATCH";
		request.m_eDestinationPolicy = destinationPolicy;
		request.m_sRequiredPadKey = requiredPadKey;
		request.m_AllySeparation = VDEP_AllySeparationPolicy.Create(3, 1.8);
		return request;
	}

	protected static VDEP_TestBatchTransactionState MakeBatchTransaction()
	{
		IEntity first = FindWorldEntity("VDEP_BatchStandInA");
		IEntity second = FindWorldEntity("VDEP_BatchStandInB");
		if (!first || !second)
			return null;
		VDEP_TestBatchTransactionState transaction =
			new VDEP_TestBatchTransactionState();
		transaction.m_aStandIns.Insert(first);
		transaction.m_aStandIns.Insert(second);
		return transaction;
	}

	protected static IEntity FindWorldEntity(string entityName)
	{
		if (!GetGame())
			return null;
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return null;
		return world.FindEntityByName(entityName);
	}

	protected static VDEP_SpawnServiceComponent GetQueueService(IEntity owner)
	{
		if (!owner)
			return null;
		return VDEP_SpawnServiceComponent.Cast(
			owner.FindComponent(VDEP_SpawnServiceComponent)
		);
	}

	protected static VDEP_SpawnRequest MakePlayerQueueRequest(
		string requestKey,
		int sessionId,
		IEntity owner,
		VDEP_SpawnRequestObserver observer,
		VDEP_ESpawnAffiliation affiliation,
		string teamKey,
		VDEP_SpawnParticipantProvider participantProvider)
	{
		VDEP_SpawnActorProfile actor = VDEP_SpawnActorProfile.Create(
			0.5,
			2,
			0.25,
			0.25,
			false
		);
		VDEP_SpawnRequest request;
		if (affiliation == VDEP_ESpawnAffiliation.TEAMLESS)
		{
			request = VDEP_SpawnRequest.CreateTeamless(
				requestKey,
				"test-arena",
				sessionId,
				actor,
				participantProvider,
				new VDEP_TestQueueMaterializer(owner),
				observer
			);
		}
		else
		{
			request = VDEP_SpawnRequest.Create(
				requestKey,
				"test-arena",
				sessionId,
				teamKey,
				actor,
				participantProvider,
				new VDEP_TestQueueMaterializer(owner),
				observer
			);
		}
		request.m_bPlayerSpawnRequest = true;
		request.m_bAllowBatching = false;
		request.m_AllySeparation = VDEP_AllySeparationPolicy.Create(3, 1.8);
		return request;
	}

	protected static VDEP_SpawnRequest MakeQueueRequest(
		string requestKey,
		int sessionId,
		IEntity owner,
		VDEP_TestQueueObserver observer)
	{
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
			requestKey,
			"test-arena",
			sessionId,
			"test-team",
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(owner),
			observer
		);
		request.m_AllySeparation = VDEP_AllySeparationPolicy.Create(3, 1.8);
		return request;
	}

	// The direct ResolveSpawnRequestNow cases above never touch
	// VDEP_SpawnServiceComponent, so none of them exercise
	// IsPendingFramePacedPositionStillValid — the check that catches a play
	// area changing between the frame a frame-paced request is selected and
	// the later frame it materializes. This drives the real queue: enqueue,
	// select and stage on one synchronous tick, shrink the area out from under
	// the selected position, then force the staged materialization past its
	// frame gate and confirm it defers specifically because the position left
	// the area, rather than silently committing a stale position.
	protected static void TestFramePacedRevalidatesOnAreaChange(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnServiceComponent service = null;
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			service = VDEP_SpawnServiceComponent.Cast(
				owner.FindComponent(VDEP_SpawnServiceComponent)
			);
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		if (!service || !geometry || !world)
			return;

		VDEP_PlayAreaCircle area = VDEP_PlayAreaCircle.Cast(geometry.GetPlayArea());
		if (!area)
			return;

		area.BeginQuery();
		vector originalCentre = area.GetCentre();
		float originalRadius = area.GetBoundingRadius();

		int sessionId = 501;
		VDEP_ESpawnFailure openFailure;
		bool sessionOpened = service.OpenSession(
			"test-arena",
			sessionId,
			openFailure
		);
		state.Check(sessionOpened,
			"revalidation test opens a session against the authored test arena");
		if (!sessionOpened)
			return;

		VDEP_TestQueueObserver observer = new VDEP_TestQueueObserver();
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
			"VD.Revalidation:frame-paced",
			"test-arena",
			sessionId,
			"test-team",
			VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
			new VDEP_TestQueueParticipantProvider(),
			new VDEP_TestQueueMaterializer(owner),
			observer
		);
		request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;

		int handle;
		VDEP_ESpawnFailure enqueueFailure;
		bool enqueued = service.Enqueue(request, handle, enqueueFailure);
		state.Check(enqueued,
			"revalidation test enqueues a frame-paced request");
		if (!enqueued)
		{
			service.CloseSession("test-arena", sessionId);
			return;
		}

		service.ProcessOneForTests();

		// No terminal notification yet means the request is genuinely staged
		// for a later materialization tick rather than resolved in one step —
		// the precondition the rest of this case depends on. If selection
		// itself had failed, the observer would already show FAILED here.
		state.Check(observer.m_eLastState == VDEP_ESpawnRequestState.QUEUED,
			"frame-paced request stages materialization instead of resolving immediately");

		// Move the area so the selected position now falls outside it — the
		// exact scenario the frame gap between selection and materialization
		// exists to guard against.
		area.SetCentre(
			originalCentre + Vector(originalRadius * 4, 0, 0)
		);
		area.SetRadius(originalRadius);

		service.ExecutePendingFramePacedMaterializationForTests();

		state.Check(observer.m_iCommittedCount == 0
			&& observer.m_eLastState == VDEP_ESpawnRequestState.DEFERRED,
			"an area change between selection and materialization defers rather than commits stale");
		state.Check(observer.m_LastResult
			&& observer.m_LastResult.m_sDetail
				== "selected_position_left_effective_area",
			"the deferral is attributed to the position leaving the area, not an unrelated failure");

		service.CloseSession("test-arena", sessionId);
		area.SetCentre(originalCentre);
		area.SetRadius(originalRadius);
	}

	protected static void TestAllySeparationTiers(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea fixtureArea = null;
		if (geometry)
			fixtureArea = geometry.GetPlayArea();
		if (!geometry || !world || !fixtureArea)
			return;

		fixtureArea.BeginQuery();
		vector preferred = fixtureArea.GetCentre();
		preferred[1] = world.GetSurfaceY(preferred[0], preferred[2]);
		array<ref VDEP_SpawnAnchor> anchors = {};

		VDEP_PlayAreaCircle relaxedArea = new VDEP_PlayAreaCircle();
		relaxedArea.SetCentre(preferred);
		relaxedArea.SetRadius(5);
		relaxedArea.BeginQuery();
		VDEP_EffectiveSpawnAreaQuery relaxedQuery =
			MakeWorldTestAreaQuery(relaxedArea);
		VDEP_SpawnParticipantSnapshot relaxedParticipants =
			new VDEP_SpawnParticipantSnapshot();
		relaxedParticipants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
			null,
			preferred + Vector(11.5, 0, 0),
			0.5,
			0.25,
			"test-team"
		));
		VDEP_SpawnRequest relaxedRequest = MakeRequest("ally-relaxed");
		VDEP_SpawnResult relaxedResult;
		bool relaxed = geometry.ResolveSpawnRequestNow(
			relaxedRequest,
			relaxedParticipants,
			relaxedQuery,
			anchors,
			relaxedResult
		);
		state.Check(relaxed && relaxedResult
			&& relaxedResult.m_eAllySeparation
				== VDEP_EAllySeparationTier.RELAXED
			&& relaxedResult.m_fAchievedFriendlyDistance >= 10.8
			&& relaxedResult.m_fAchievedFriendlyDistance < 18
			&& relaxedResult.m_Diagnostics.m_iPhysicalValidationCount == 1,
			"ally spacing uses 60 percent tier before the hard floor");

		VDEP_PlayAreaCircle minimumArea = new VDEP_PlayAreaCircle();
		minimumArea.SetCentre(preferred);
		minimumArea.SetRadius(3);
		minimumArea.BeginQuery();
		VDEP_EffectiveSpawnAreaQuery minimumQuery =
			MakeWorldTestAreaQuery(minimumArea);
		VDEP_SpawnParticipantSnapshot minimumParticipants =
			new VDEP_SpawnParticipantSnapshot();
		minimumParticipants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
			null,
			preferred + Vector(5, 0, 0),
			0.5,
			0.25,
			"test-team"
		));
		VDEP_SpawnRequest minimumRequest = MakeRequest("ally-minimum");
		VDEP_SpawnResult minimumResult;
		bool minimum = geometry.ResolveSpawnRequestNow(
			minimumRequest,
			minimumParticipants,
			minimumQuery,
			anchors,
			minimumResult
		);
		state.Check(minimum && minimumResult
			&& minimumResult.m_eAllySeparation
				== VDEP_EAllySeparationTier.COLLISION_ONLY
			&& minimumResult.m_fAchievedFriendlyDistance > 1.25
			&& minimumResult.m_fAchievedFriendlyDistance < 10.8
			&& minimumResult.m_Diagnostics.m_iPhysicalValidationCount == 1,
			"ally spacing reaches the hard collision floor only after both soft tiers");
	}

	protected static void TestRetryCandidateDiversity(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea fixtureArea = null;
		if (geometry)
			fixtureArea = geometry.GetPlayArea();
		if (!geometry || !world || !fixtureArea)
			return;

		fixtureArea.BeginQuery();
		vector centre = fixtureArea.GetCentre();
		centre[1] = world.GetSurfaceY(centre[0], centre[2]);
		VDEP_PlayAreaCircle retryArea = new VDEP_PlayAreaCircle();
		retryArea.SetCentre(centre);
		retryArea.SetRadius(30);
		retryArea.BeginQuery();
		VDEP_EffectiveSpawnAreaQuery areaQuery =
			MakeWorldTestAreaQuery(retryArea);
		VDEP_SpawnParticipantSnapshot participants =
			new VDEP_SpawnParticipantSnapshot();
		participants.m_aEnemies.Insert(new VDEP_SpawnParticipant(
			null,
			centre,
			0.5,
			0.25,
			"enemy-team"
		));
		array<ref VDEP_SpawnAnchor> anchors = {};

		VDEP_GroundValidator groundValidator =
			geometry.GetGroundValidatorForTests();
		if (!groundValidator)
			return;
		VDEP_SpawnRequest request = MakeRequest("retry-diversity");
		request.m_iRequestId = 777;
		request.m_iSelectionAttempt = 1;
		request.m_iMaximumPhysicalValidations = 6;
		groundValidator.BeginCapturedCandidateRejectionForTests(6);
		VDEP_SpawnResult firstResult;
		bool firstResolved = geometry.ResolveSpawnRequestNow(
			request,
			participants,
			areaQuery,
			anchors,
			firstResult
		);

		request.m_iSelectionAttempt = 2;
		VDEP_SpawnResult secondResult;
		bool secondResolved = geometry.ResolveSpawnRequestNow(
			request,
			participants,
			areaQuery,
			anchors,
			secondResult
		);
		groundValidator.EndCapturedCandidateRejectionForTests();
		state.Check(!firstResolved && firstResult
			&& firstResult.m_eFailure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED
			&& firstResult.m_Diagnostics.m_iPhysicalValidationCount == 6
			&& secondResolved && secondResult
			&& secondResult.m_Diagnostics.m_iPhysicalValidationCount > 0
			&& secondResult.m_Diagnostics.m_iPhysicalValidationCount <= 6,
			"failed physical budget retries against fresh candidates and recovers");

		request.m_iMaximumPhysicalValidations = 0;
		state.Check(!request.IsValid(),
			"a zero physical-validation budget is rejected before submission");
	}

	protected static void TestSequentialPopulationConvergence(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea fixtureArea = null;
		if (geometry)
			fixtureArea = geometry.GetPlayArea();
		if (!geometry || !world || !fixtureArea)
			return;

		fixtureArea.BeginQuery();
		vector centre = fixtureArea.GetCentre();
		centre[1] = world.GetSurfaceY(centre[0], centre[2]);
		VDEP_PlayAreaCircle populationArea = new VDEP_PlayAreaCircle();
		populationArea.SetCentre(centre);
		populationArea.SetRadius(160);
		populationArea.BeginQuery();
		VDEP_EffectiveSpawnAreaQuery areaQuery =
			MakeWorldTestAreaQuery(populationArea);
		array<ref VDEP_SpawnParticipant> placed = {};
		array<ref VDEP_SpawnAnchor> anchors = {};

		for (int placementIndex = 0; placementIndex < 21; placementIndex++)
		{
			string teamKey = "test-team-" + ((placementIndex % 3) + 1);
			VDEP_SpawnParticipantSnapshot participants =
				new VDEP_SpawnParticipantSnapshot();
			foreach (VDEP_SpawnParticipant participant : placed)
			{
				if (participant.m_sTeamKey == teamKey)
					participants.m_aFriendlies.Insert(participant);
				else
					participants.m_aEnemies.Insert(participant);
			}

			VDEP_SpawnRequest request = MakeRequest(
				"population-" + placementIndex
			);
			request.m_iRequestId = 1000 + placementIndex;
			request.m_sTeamKey = teamKey;
			request.m_sFairnessKey = teamKey;
			VDEP_SpawnResult result;
			bool resolved;
			for (int attempt = 1; attempt <= 6; attempt++)
			{
				request.m_iSelectionAttempt = attempt;
				resolved = geometry.ResolveSpawnRequestNow(
					request,
					participants,
					areaQuery,
					anchors,
					result
				);
				if (resolved)
					break;
				if (!result
					|| (result.m_eFailure != VDEP_ESpawnFailure.NO_VALID_POSITION
						&& result.m_eFailure != VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED))
				{
					break;
				}
			}
			if (!resolved || !result)
				break;
			placed.Insert(new VDEP_SpawnParticipant(
				null,
				result.m_vPosition,
				0.5,
				0.25,
				teamKey
			));
		}

		state.Check(placed.Count() == 21,
			"three teams converge through 21 sequential materialized placements");
	}

	protected static void TestBoundGeneralRandomRouting(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		VDEP_PlayArea area = null;
		if (geometry)
			area = geometry.GetPlayArea();
		if (!geometry || !area)
			return;

		area.BeginQuery();
		VDEP_EffectiveSpawnAreaQuery areaQuery =
			MakeWorldTestAreaQuery(area);
		areaQuery.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND;
		areaQuery.m_eStatus = VDEP_ETeamSpawnAreaStatus.BOUND;
		areaQuery.m_bTeamSpawnAreaApplied = true;
		areaQuery.m_iTeamSpawnAreaSerial = area.GetQuerySnapshotSerial();
		areaQuery.m_aGeneralRandomExcludedAreas.Insert(area);
		VDEP_EffectiveSpawnRegionQuery region =
			new VDEP_EffectiveSpawnRegionQuery();
		region.m_Area = area;
		region.m_sRegionKey = "bound-general-random-test";
		region.m_iPriority = 0;
		region.m_iAreaSerial = area.GetQuerySnapshotSerial();
		areaQuery.m_aRegions.Insert(region);

		VDEP_SpawnParticipantSnapshot participants =
			new VDEP_SpawnParticipantSnapshot();
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnRequest request = MakeRequest("bound-general-random");
		VDEP_SpawnResult result;
		bool resolved = geometry.ResolveSpawnRequestNow(
			request,
			participants,
			areaQuery,
			anchors,
			result
		);
		state.Check(resolved && result
			&& result.m_bTeamSpawnAreaApplied
			&& result.m_Diagnostics.m_iPhysicalValidationCount > 0
			&& result.m_Diagnostics.m_iPhysicalValidationCount
				<= request.m_iMaximumPhysicalValidations,
			"bound zone solver ignores general-random exclusions while retaining physical bounds");
	}

	// An enemy 14 m from the top region's centre blocks the default 60 m
	// there, but not a 10 m region distance.
	protected static void TestRegionThreatDistance(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea area = null;
		if (geometry)
			area = geometry.GetPlayArea();
		if (!geometry || !world || !area)
			return;

		area.BeginQuery();
		vector topCentre = area.GetCentre() + Vector(-40, 0, 0);
		vector lowerCentre = area.GetCentre() + Vector(40, 0, 0);
		topCentre[1] = world.GetSurfaceY(topCentre[0], topCentre[2]);
		lowerCentre[1] = world.GetSurfaceY(lowerCentre[0], lowerCentre[2]);
		VDEP_SpawnParticipantSnapshot participants =
			new VDEP_SpawnParticipantSnapshot();
		participants.m_aEnemies.Insert(new VDEP_SpawnParticipant(
			null,
			topCentre + Vector(0, 0, 14),
			0.5,
			0.25,
			"enemy-team"
		));
		array<ref VDEP_SpawnAnchor> anchors = {};

		VDEP_SpawnRequest defaultRequest = MakeRequest("region-threat-default");
		VDEP_EffectiveSpawnAreaQuery defaultQuery =
			MakeRegionThreatTestQuery(area, topCentre, lowerCentre, -1);
		VDEP_SpawnResult defaultResult;
		bool resolvedDefault = geometry.ResolveSpawnRequestNow(
			defaultRequest,
			participants,
			defaultQuery,
			anchors,
			defaultResult
		);
		state.Check(resolvedDefault && defaultResult
			&& defaultResult.m_sTeamSpawnRegionKey == "lower"
			&& defaultResult.m_eEnemySafety == VDEP_EEnemySafetyTier.PREFERRED,
			"a region left at -1 uses the component's threat distance");

		VDEP_SpawnRequest regionRequest = MakeRequest("region-threat-own");
		VDEP_EffectiveSpawnAreaQuery regionQuery =
			MakeRegionThreatTestQuery(area, topCentre, lowerCentre, 10);
		VDEP_SpawnResult regionResult;
		bool resolvedRegion = geometry.ResolveSpawnRequestNow(
			regionRequest,
			participants,
			regionQuery,
			anchors,
			regionResult
		);
		state.Check(resolvedRegion && regionResult
			&& regionResult.m_sTeamSpawnRegionKey == "top"
			&& regionResult.m_eEnemySafety == VDEP_EEnemySafetyTier.PREFERRED
			&& regionResult.m_fAchievedEnemyDistance >= 10,
			"a region's own threat distance keeps its higher priority");
	}

	// Eight equal regions would leave the top one about two of sixteen
	// candidates. Sampled first, it holds enough to absorb three failed
	// physical checks and still win on the fourth. It stops one candidate
	// short of the six-check budget, so when all five of its spots fail, the
	// last check goes to the next priority.
	protected static void TestTopPriorityRegionSampledFirst(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea area = null;
		if (geometry)
			area = geometry.GetPlayArea();
		if (!geometry || !world || !area || !geometry.GetGroundValidatorForTests())
			return;

		area.BeginQuery();
		VDEP_SpawnResult survived = ResolveTopPriorityRing(
			geometry,
			world,
			area,
			"top-priority-first",
			3
		);
		state.Check(survived
			&& survived.m_sTeamSpawnRegionKey == "top"
			&& survived.m_Diagnostics.m_iPhysicalValidationCount == 4,
			"the top-priority region is sampled first and survives three failed physical checks");
		VDEP_SpawnResult reserved = ResolveTopPriorityRing(
			geometry,
			world,
			area,
			"top-priority-reserve",
			5
		);
		state.Check(reserved
			&& reserved.m_sTeamSpawnRegionKey == "lower"
			&& reserved.m_Diagnostics.m_iPhysicalValidationCount == 6,
			"a top-priority region whose spots all fail leaves the next priority a check");
	}

	// Returns null when the request does not resolve.
	protected static VDEP_SpawnResult ResolveTopPriorityRing(
		VDEP_SpawnGeometryComponent geometry,
		BaseWorld world,
		VDEP_PlayArea area,
		string requestKey,
		int rejectedChecks)
	{
		VDEP_EffectiveSpawnAreaQuery query = MakeWorldTestAreaQuery(area);
		query.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND;
		query.m_eStatus = VDEP_ETeamSpawnAreaStatus.BOUND;
		query.m_bTeamSpawnAreaApplied = true;
		query.m_iTeamSpawnAreaSerial = area.GetQuerySnapshotSerial();
		for (int regionIndex = 0; regionIndex < 8; regionIndex++)
		{
			float angle = regionIndex * Math.PI2 / 8;
			vector centre = area.GetCentre()
				+ Vector(Math.Cos(angle) * 40, 0, Math.Sin(angle) * 40);
			centre[1] = world.GetSurfaceY(centre[0], centre[2]);
			int priority = 5;
			string regionKey = "lower";
			if (regionIndex == 0)
			{
				priority = 10;
				regionKey = "top";
			}
			query.m_aRegions.Insert(
				MakeWorldTestCircleRegion(regionKey, centre, priority));
		}

		VDEP_SpawnParticipantSnapshot participants =
			new VDEP_SpawnParticipantSnapshot();
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnRequest request = MakeRequest(requestKey);
		VDEP_GroundValidator groundValidator =
			geometry.GetGroundValidatorForTests();
		groundValidator.BeginCapturedCandidateRejectionForTests(rejectedChecks);
		VDEP_SpawnResult result;
		bool resolved = geometry.ResolveSpawnRequestNow(
			request,
			participants,
			query,
			anchors,
			result
		);
		groundValidator.EndCapturedCandidateRejectionForTests();
		if (!resolved)
			return null;
		return result;
	}

	// Only "two" is wide enough to offer a spot 18 m from every ally, so ally
	// spacing alone would send each spawn there. Its two allies stand at the
	// edge beside the empty "none"; "one" holds an ally at its centre.
	protected static void TestEmptiestRegionFirst(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_HardeningGeometry geometry = null;
		if (owner)
		{
			geometry = VDEP_HardeningGeometry.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea area = null;
		if (geometry)
			area = geometry.GetPlayArea();
		if (!geometry || !world || !area)
			return;

		area.BeginQuery();
		vector centre = area.GetCentre();
		centre[1] = world.GetSurfaceY(centre[0], centre[2]);
		vector emptyCentre = centre + Vector(11.5, 0, 0);
		VDEP_EffectiveSpawnAreaQuery query = MakeBoundWorldTestAreaQuery(area);
		query.m_aRegions.Insert(
			MakeWorldTestCircleRegion("two", centre + Vector(-20, 0, 0), 5, 25));
		query.m_aRegions.Insert(
			MakeWorldTestCircleRegion("one", centre + Vector(35, 0, 0), 5, 6));
		query.m_aRegions.Insert(MakeWorldTestCircleRegion("none", emptyCentre, 5, 6));
		array<vector> allies = {centre + Vector(3, 0, -2), centre + Vector(3, 0, 2),
			centre + Vector(35, 0, 0)};
		VDEP_SpawnParticipantSnapshot participants =
			new VDEP_SpawnParticipantSnapshot();
		foreach (vector ally : allies)
		{
			participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
				null, ally, 0.5, 0.25, "test-team"));
		}
		state.Check(CountWorldTestSpawnsInRegion(geometry, participants, query, "none") == 8,
			"the region holding no ally takes every spawn");
		participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
			null, emptyCentre, 0.5, 0.25, "test-team"));
		state.Check(CountWorldTestSpawnsInRegion(geometry, participants, query, "two") == 0,
			"regions holding one ally each are taken before the region holding two");

		// A search cut off after its first try must have spent it on the
		// emptiest region, here the last of eight.
		VDEP_EffectiveSpawnAreaQuery ring = MakeBoundWorldTestAreaQuery(area);
		VDEP_SpawnParticipantSnapshot ringParticipants =
			new VDEP_SpawnParticipantSnapshot();
		for (int ringIndex = 0; ringIndex < 8; ringIndex++)
		{
			float ringAngle = ringIndex * Math.PI2 / 8;
			vector ringCentre = area.GetCentre()
				+ Vector(Math.Cos(ringAngle) * 40, 0, Math.Sin(ringAngle) * 40);
			ringCentre[1] = world.GetSurfaceY(ringCentre[0], ringCentre[2]);
			string ringKey = "occupied";
			if (ringIndex == 7)
				ringKey = "open";
			else
			{
				ringParticipants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
					null, ringCentre, 0.5, 0.25, "test-team"));
			}
			ring.m_aRegions.Insert(
				MakeWorldTestCircleRegion(ringKey, ringCentre, 5));
		}
		geometry.m_iForceCandidateStopAt = 1;
		int placed = CountWorldTestSpawnsInRegion(geometry, ringParticipants, ring, "");
		int placedInOpen = CountWorldTestSpawnsInRegion(geometry, ringParticipants, ring, "open");
		geometry.m_iForceCandidateStopAt = 0;
		state.Check(placed > 0 && placedInOpen == placed,
			"a search cut off after one try spent it on the emptiest region");
	}

	// Eight independent first attempts; counts those landing in regionKey, or
	// every resolved one for an empty key.
	protected static int CountWorldTestSpawnsInRegion(
		VDEP_SpawnGeometryComponent geometry,
		VDEP_SpawnParticipantSnapshot participants,
		VDEP_EffectiveSpawnAreaQuery query,
		string regionKey)
	{
		array<ref VDEP_SpawnAnchor> anchors = {};
		int count;
		for (int ordinal = 0; ordinal < 8; ordinal++)
		{
			VDEP_SpawnRequest request = MakeRequest("emptiest-" + ordinal);
			request.m_iRequestId = 2000 + ordinal;
			VDEP_SpawnResult result;
			if (geometry.ResolveSpawnRequestNow(request, participants, query, anchors, result)
				&& (regionKey.IsEmpty() || result.m_sTeamSpawnRegionKey == regionKey))
			{
				count++;
			}
		}
		return count;
	}

	// Two regions share one outline. The first authored has its floor 30 m up,
	// where nothing stands; the second lies on the ground and holds an ally,
	// so the empty upper region is tried first and every spot in it fails.
	protected static void TestStackedRegionsKeepTheirFloor(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea area = null;
		if (geometry)
			area = geometry.GetPlayArea();
		if (!geometry || !world || !area)
			return;
		VDEP_TeamSpawnRegionEntity frame = VDEP_TeamSpawnRegionEntity.Cast(
			GetGame().SpawnEntity(VDEP_TeamSpawnRegionEntity, world));
		state.Check(frame != null, "stacked-region floor frame spawns");
		if (!frame)
			return;

		area.BeginQuery();
		vector ground = area.GetCentre() + Vector(20, 0, 20);
		ground[1] = world.GetSurfaceY(ground[0], ground[2]);
		VDEP_EffectiveSpawnAreaQuery query = MakeBoundWorldTestAreaQuery(area);
		array<string> regionKeys = {"upper", "ground"};
		foreach (int regionIndex, string regionKey : regionKeys)
		{
			vector floor = ground;
			if (regionIndex == 0)
				floor[1] = floor[1] + 30;
			VDEP_EffectiveSpawnRegionQuery region =
				MakeWorldTestCircleRegion(regionKey, floor, 5, 10);
			region.m_iAuthoringOrder = regionIndex;
			region.m_Surface = new VDEP_SpawnSurface();
			region.m_Surface.m_FrameEntity = frame;
			region.m_Surface.m_fSearchHalfHeight = 1;
			Math3D.MatrixIdentity4(region.m_Surface.m_Transform);
			region.m_Surface.m_vPlaneOrigin = floor;
			query.m_aRegions.Insert(region);
		}

		VDEP_SpawnParticipantSnapshot participants =
			new VDEP_SpawnParticipantSnapshot();
		participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
			null, ground, 0.5, 0.25, "test-team"));
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnRequest request = MakeRequest("stacked-regions");
		VDEP_SpawnResult result;
		bool resolved = geometry.ResolveSpawnRequestNow(
			request, participants, query, anchors, result);
		state.Check(resolved && result.m_sTeamSpawnRegionKey == "ground"
			&& Math.AbsFloat(result.m_vPosition[1] - ground[1]) < 0.5
			&& result.m_Diagnostics.m_iPhysicalValidationCount == 6,
			"stacked regions keep their own floors, and an empty one whose spots all fail leaves the fuller one a check");
		SCR_EntityHelper.DeleteEntityAndChildren(frame);
	}

	protected static void TestSpawnSpots(
		IEntity owner,
		VDEP_TeamSpawnAreaTestState state)
	{
		VDEP_SpawnGeometryComponent geometry = null;
		if (owner)
		{
			geometry = VDEP_SpawnGeometryComponent.Cast(
				owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		VDEP_PlayArea area = null;
		if (geometry)
			area = geometry.GetPlayArea();
		if (!geometry || !world || !area)
			return;

		area.BeginQuery();
		vector centre = area.GetCentre() + Vector(-20, 0, 20);
		centre[1] = world.GetSurfaceY(centre[0], centre[2]);
		VDEP_EffectiveSpawnRegionQuery region =
			MakeWorldTestCircleRegion("spots", centre, 5, 10);
		region.m_Region = new VDEP_TeamSpawnRegionBinding();
		region.m_Region.ConfigureForTests("spots", region.m_Area);
		bool cutShort = !geometry.SampleSpawnSpots(region.m_Region, System.GetTickCount());
		bool finished = geometry.SampleSpawnSpots(region.m_Region, System.GetTickCount() + 1000);
		array<vector> spots = region.m_Region.m_aSpawnSpots;
		state.Check(cutShort && finished && region.m_Region.m_bSpawnSpotsReady
			&& spots.Count() > 40,
			"a region's spot pass stops at its deadline, resumes, and keeps the spots a character can stand on");
		if (spots.Count() < 2)
			return;

		// Two spots are kept and an ally stands on the first.
		vector taken = spots[0];
		vector free = spots[1];
		region.m_Region.m_aSpawnSpots = {taken, free};
		VDEP_EffectiveSpawnAreaQuery query = MakeBoundWorldTestAreaQuery(area);
		query.m_aRegions.Insert(region);
		VDEP_SpawnParticipantSnapshot participants =
			new VDEP_SpawnParticipantSnapshot();
		participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
			null, taken, 0.5, 0.25, "test-team"));
		array<ref VDEP_SpawnAnchor> anchors = {};
		VDEP_SpawnRequest request = MakeRequest("spawn-spots");
		request.m_bPlayerSpawnRequest = true;
		VDEP_SpawnResult result;
		bool resolved = geometry.ResolveSpawnRequestNow(
			request, participants, query, anchors, result);
		state.Check(resolved && vector.DistanceXZ(result.m_vPosition, free) < 0.05,
			"a search draws a region's tested spots and takes the one no ally stands on");
		participants.m_aFriendlies.Insert(new VDEP_SpawnParticipant(
			null, free, 0.5, 0.25, "test-team"));
		request = MakeRequest("spawn-spots-taken");
		request.m_bPlayerSpawnRequest = true;
		resolved = geometry.ResolveSpawnRequestNow(
			request, participants, query, anchors, result);
		state.Check(resolved && vector.DistanceXZ(result.m_vPosition, taken) > 1.24
			&& vector.DistanceXZ(result.m_vPosition, free) > 1.24,
			"a region whose tested spots are all taken still places the spawn");

		VDEP_PlayAreaCircle cramped = new VDEP_PlayAreaCircle();
		cramped.SetCentre(centre);
		cramped.SetRadius(0.5);
		VDEP_TeamSpawnRegionBinding noRoom = new VDEP_TeamSpawnRegionBinding();
		noRoom.ConfigureForTests("no-room", cramped);
		state.Check(geometry.SampleSpawnSpots(noRoom, System.GetTickCount() + 1000)
			&& noRoom.m_bSpawnSpotsReady && noRoom.m_aSpawnSpots.IsEmpty(),
			"a region no character can stand in ends its pass with no spot");
	}

	protected static VDEP_EffectiveSpawnAreaQuery MakeBoundWorldTestAreaQuery(
		VDEP_PlayArea area)
	{
		VDEP_EffectiveSpawnAreaQuery query = MakeWorldTestAreaQuery(area);
		query.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND;
		query.m_eStatus = VDEP_ETeamSpawnAreaStatus.BOUND;
		query.m_bTeamSpawnAreaApplied = true;
		query.m_iTeamSpawnAreaSerial = area.GetQuerySnapshotSerial();
		return query;
	}

	protected static VDEP_EffectiveSpawnAreaQuery MakeRegionThreatTestQuery(
		VDEP_PlayArea area,
		vector topCentre,
		vector lowerCentre,
		float topThreatDistance)
	{
		VDEP_EffectiveSpawnAreaQuery query = MakeWorldTestAreaQuery(area);
		query.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND;
		query.m_eStatus = VDEP_ETeamSpawnAreaStatus.BOUND;
		query.m_bTeamSpawnAreaApplied = true;
		query.m_iTeamSpawnAreaSerial = area.GetQuerySnapshotSerial();
		VDEP_EffectiveSpawnRegionQuery top =
			MakeWorldTestCircleRegion("top", topCentre, 10);
		top.m_fPreferredThreatDistance = topThreatDistance;
		query.m_aRegions.Insert(top);
		query.m_aRegions.Insert(MakeWorldTestCircleRegion("lower", lowerCentre, 5));
		return query;
	}

	protected static VDEP_EffectiveSpawnRegionQuery MakeWorldTestCircleRegion(
		string regionKey,
		vector centre,
		int priority,
		float radius = 5)
	{
		VDEP_PlayAreaCircle circle = new VDEP_PlayAreaCircle();
		circle.SetCentre(centre);
		circle.SetRadius(radius);
		circle.BeginQuery();
		VDEP_EffectiveSpawnRegionQuery region =
			new VDEP_EffectiveSpawnRegionQuery();
		region.m_Area = circle;
		region.m_sRegionKey = regionKey;
		region.m_iPriority = priority;
		region.m_iAreaSerial = circle.GetQuerySnapshotSerial();
		return region;
	}

	protected static void TestNamedPolylineOverride(
		VDEP_TeamSpawnAreaTestState state)
	{
		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();

		PolylineShapeEntity target = null;
		if (world)
		{
			target = PolylineShapeEntity.Cast(
				world.FindEntityByName("VDEP_TestPolylineSpawnArea")
			);
		}
		state.Check(target != null,
			"named polyline fixture resolves after world load");
		if (!target)
			return;

		VDEP_PlayAreaPolylineEntity area = new VDEP_PlayAreaPolylineEntity();
		area.ConfigureForTests("VDEP_TestPolylineSpawnArea");
		area.BeginQuery();
		int firstSerial = area.GetQuerySnapshotSerial();
		vector targetWorldTransform[4];
		target.GetTransform(targetWorldTransform);
		vector inside = Vector(19, 0, 0).Multiply4(targetWorldTransform);
		vector outside = Vector(21, 0, 0).Multiply4(targetWorldTransform);
		state.Check(target.GetParent() != null,
			"polyline transform fixture is nested beneath an authoring parent");
		state.Check(area.IsValid() && area.Contains(inside)
			&& !area.Contains(outside),
			"named polyline latches scaled and rotated world footprint");
		area.BeginQuery();
		state.Check(area.GetQuerySnapshotSerial() == firstSerial,
			"unchanged named polyline keeps a stable query serial");

		VDEP_PlayAreaPolylineEntity missing =
			new VDEP_PlayAreaPolylineEntity();
		missing.ConfigureForTests("VDEP_MissingPolylineSpawnArea");
		VDEP_SpawnArenaConfig deferred = new VDEP_SpawnArenaConfig();
		deferred.ConfigureForTests(
			"deferred-world-polygon",
			VDEP_ETeamSpawnAreaPolicy.DISABLED,
			null,
			missing
		);
		array<ref VDEP_SpawnArenaConfig> configs = {};
		configs.Insert(deferred);
		VDEP_TeamSpawnAreaRouter router = new VDEP_TeamSpawnAreaRouter();
		state.Check(router.Compile(configs) && !missing.IsValid()
			&& missing.CanResolveAtRuntime(),
			"unresolved named polyline defers without rejecting arena config");
	}

	protected static VDEP_SpawnRequest MakeRequest(string logicalKey)
	{
		return VDEP_SpawnRequest.Create(
			"VD.StructuredWorldTest:" + logicalKey,
			"world-test",
			1,
			"test-team",
			VDEP_SpawnActorProfile.Create(
				0.5,
				2,
				0.25,
				0.25,
				false
			),
			new VDEP_SpawnParticipantProvider(),
			new VDEP_SpawnMaterializer(),
			new VDEP_SpawnRequestObserver()
		);
	}

	protected static VDEP_EffectiveSpawnAreaQuery MakeWorldTestAreaQuery(
		VDEP_PlayArea area)
	{
		VDEP_EffectiveSpawnAreaQuery query =
			new VDEP_EffectiveSpawnAreaQuery();
		query.m_Area = area;
		query.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.DISABLED;
		query.m_eStatus = VDEP_ETeamSpawnAreaStatus.OVERALL_ONLY;
		query.m_eCapacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY;
		query.m_iOverallAreaSerial = area.GetQuerySnapshotSerial();
		return query;
	}
}
