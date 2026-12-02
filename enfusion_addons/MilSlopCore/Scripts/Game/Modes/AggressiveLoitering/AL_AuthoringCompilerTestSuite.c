// World-free tests for the pure AL authoring contract used by the loaded-world
// hierarchy compiler.

class AL_AuthoringCompilerTestState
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
			"AL_AUTHORING_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}

	// A rejection case: the compile must fail with exactly this code. The
	// actual code is logged so a wrong code is diagnosable from the log alone.
	void CheckFailure(
		notnull array<ref MS_AuthoringContractNode> nodes,
		notnull array<ref MS_WarmupAreaInput> inputs,
		string expectedFailure,
		string caseName)
	{
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		bool succeeded = MS_AuthoringContractCompiler.Compile(
			nodes,
			inputs,
			compiled,
			failureReason
		);
		if (!succeeded && failureReason == expectedFailure)
		{
			m_iPassed++;
			return;
		}
		m_iFailed++;
		PrintFormat(
			"AL_AUTHORING_TEST case=%1 result=failed expected=%2 actual=%3",
			caseName,
			expectedFailure,
			failureReason,
			level: LogLevel.ERROR
		);
	}
}

class AL_AuthoringCompilerTestSuite
{
	// Fixture node indices; see MakeValidGraph.
	static const int MODE_ROOT = 0;
	static const int WORLD = 1;
	static const int ALPHA = 2;
	static const int ALPHA_BOT = 3;
	static const int ALPHA_FOLDER = 4;
	static const int ALPHA_MATCHUP = 5;
	static const int ALPHA_US = 6;
	static const int ALPHA_USSR = 7;
	static const int BRAVO = 8;
	static const int BRAVO_BOT = 9;
	static const int BRAVO_MATCHUP = 10;
	static const int BRAVO_US = 11;
	static const int BRAVO_USSR = 12;
	static const string ALPHA_TDM = "alpha-timed-team-deathmatch";
	static const string BRAVO_TDM = "bravo-timed-team-deathmatch";

	static bool RunAll()
	{
		AL_AuthoringCompilerTestState state =
			new AL_AuthoringCompilerTestState();
		TestOwnershipThroughTransparentNodes(state);
		TestArenasAnywhere(state);
		TestNestedArenasAndMatchupsFail(state);
		TestOrphansFail(state);
		TestUsedArenaValidation(state);
		TestBotConveneMarkers(state);
		TestMatchupIdentity(state);
		TestRotationOrderTiesAllowed(state);
		TestWarmupInputContract(state);
		TestMatchupWarmupAreaSelection(state);
		TestTeamContract(state);
		TestEffectiveSpawnBoundsRequirement(state);
		TestTeamFailures(state);
		TestRandomSpawnFilters(state);
		TestDisabledSubtreesAreInert(state);
		TestNamesAreIrrelevant(state);
		TestOverlappingArenasPass(state);
		TestHostContextContract(state);
		TestShapePrefabsShipNoPoints(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"AL_AUTHORING_TEST event=complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	// The shipped outline prefabs must carry no points: an instance owns every
	// point it draws, so deleting or reordering never diverges from the load.
	protected static void TestShapePrefabsShipNoPoints(
		AL_AuthoringCompilerTestState state)
	{
		state.Check(
			MS_ShapePrefabAudit.CountResourceShapePoints(
				"{B07A58CFEF9B77FA}Prefabs/Authoring/MS_TeamSpawnZone.et"
			) == 0,
			"AL_TeamSpawnZone.et ships no outline points"
		);
		state.Check(
			MS_ShapePrefabAudit.CountResourceShapePoints(
				"{69C6BDC33F2089C0}Prefabs/Authoring/MS_NoSpawnZone.et"
			) == 0,
			"AL_NoSpawnZone.et ships no outline points"
		);
		// The audit must actually see points, or the checks above prove
		// nothing: RainbowVeil's test-world polygon starter ships four.
		state.Check(
			MS_ShapePrefabAudit.CountResourceShapePoints(
				"{C235DA1A6B7A4364}Prefabs/Authoring/RV_PlayZonePolygon.et"
			) == 4,
			"shape prefab audit counts the points a prefab ships"
		);
		state.Check(
			MS_ShapePrefabAudit.CountResourceShapePoints(
				"{0000000000000000}Prefabs/Authoring/Missing.et"
			) < 0,
			"shape prefab audit reports an unloadable prefab"
		);
	}

	protected static void TestOwnershipThroughTransparentNodes(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		bool succeeded = CompileGraph(nodes, compiled, failureReason);
		MS_CompiledAuthoringContractArena alpha;
		MS_CompiledAuthoringContractArena bravo;
		if (compiled)
		{
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
			bravo = compiled.FindArenaByNodeIndex(BRAVO);
		}
		state.Check(
			succeeded && compiled
				&& compiled.m_iModeRootNodeIndex == MODE_ROOT
				&& compiled.m_aArenas.Count() == 2 && alpha && bravo,
			"used arenas compile under the sole mode root"
		);
		state.Check(
			alpha && alpha.m_aMatchups.Count() == 1
				&& alpha.m_aMatchups[0].m_iBotConveneNodeIndex == ALPHA_BOT,
			"matchup owns its bot marker through ancestry"
		);
		state.Check(
			alpha && alpha.m_aMatchupNodeIndices.Count() == 1
				&& alpha.m_aMatchupNodeIndices[0] == ALPHA_MATCHUP,
			"a matchup beneath a transparent folder belongs to the arena above it"
		);
		state.Check(
			alpha && alpha.m_aMatchups.Count() == 1
				&& alpha.m_aMatchups[0].m_aTeams.Count() == 2
				&& alpha.m_aMatchups[0].m_aTeams[0].m_sTeamKey == "US"
				&& alpha.m_aMatchups[0].m_aTeams[0].m_iTeamNodeIndex
					== ALPHA_US
				&& alpha.m_aMatchups[0].m_aTeams[1].m_sTeamKey == "USSR",
			"teams belong to the nearest matchup in node order"
		);

		// Move alpha's bot marker under bravo's matchup. The canonical ids
		// are untouched; bravo's own marker is disabled so the move does not
		// make a duplicate, and alpha's ruleset requirement is covered
		// elsewhere.
		nodes = MakeValidGraph();
		nodes[ALPHA_BOT].m_iParentIndex = BRAVO_MATCHUP;
		nodes[BRAVO_BOT].m_bEnabled = false;
		nodes[ALPHA_MATCHUP].m_bRulesetRequiresBotConvene = false;
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		bravo = null;
		if (compiled)
		{
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
			bravo = compiled.FindArenaByNodeIndex(BRAVO);
		}
		state.Check(
			succeeded && alpha && bravo
				&& alpha.m_aMatchups.Count() == 1
				&& alpha.m_aMatchups[0].m_iBotConveneNodeIndex == -1
				&& bravo.m_aMatchups.Count() == 1
				&& bravo.m_aMatchups[0].m_iBotConveneNodeIndex == ALPHA_BOT,
			"moving a bot marker changes its inherited matchup owner"
		);

		// Moving a matchup moves it to the new arena and leaves the old one
		// unused. The explicit id keeps it from colliding with bravo's own
		// derived id.
		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iParentIndex = BRAVO;
		nodes[ALPHA_MATCHUP].m_sMatchupId = "bravo-second";
		succeeded = CompileGraph(nodes, compiled, failureReason);
		bravo = null;
		if (compiled)
			bravo = compiled.FindArenaByNodeIndex(BRAVO);
		state.Check(
			succeeded && compiled && compiled.m_aArenas.Count() == 1
				&& !compiled.FindArenaByNodeIndex(ALPHA)
				&& bravo && bravo.m_aMatchupNodeIndices.Count() == 2,
			"moving a matchup changes its arena and leaves the old arena unused"
		);

		nodes = MakeValidGraph();
		int teamFolder = nodes.Count();
		nodes.Insert(MakeNode(
			MS_EAuthoringContractNodeKind.GENERIC,
			ALPHA_MATCHUP
		));
		nodes[ALPHA_USSR].m_iParentIndex = teamFolder;
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha && alpha.m_aMatchups[0].m_aTeams.Count() == 2,
			"a team beneath a transparent folder belongs to the matchup above it"
		);
	}

	protected static void TestArenasAnywhere(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[ALPHA].m_iParentIndex = -1;
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 2,
			"a top-level arena compiles"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA].m_iParentIndex = MODE_ROOT;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 2,
			"an arena beneath the mode root compiles"
		);

		nodes = MakeValidGraph();
		nodes[MODE_ROOT].m_iParentIndex = WORLD;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_iModeRootNodeIndex == MODE_ROOT,
			"the mode root's parent is irrelevant"
		);
	}

	protected static void TestNestedArenasAndMatchupsFail(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[BRAVO].m_iParentIndex = ALPHA;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"nested_arena_root:bravo",
			"one arena beneath another arena fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO].m_iParentIndex = ALPHA;
		nodes[BRAVO_MATCHUP].m_bEnabled = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"nested_arena_root:bravo",
			"an unused arena beneath another arena still fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO_MATCHUP].m_iParentIndex = ALPHA_MATCHUP;
		nodes[BRAVO_MATCHUP].m_sMatchupId = "inner";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"nested_matchup:inner",
			"one matchup beneath another matchup fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO_MATCHUP].m_iParentIndex = ALPHA_MATCHUP;
		nodes[BRAVO_MATCHUP].m_bEnabled = false;
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 1,
			"a disabled matchup beneath another matchup is inert"
		);
	}

	protected static void TestOrphansFail(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iParentIndex = WORLD;
		nodes[ALPHA_MATCHUP].m_sEditorLabel = "Alpha TDM";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_matchup:Alpha TDM",
			"an enabled matchup outside every arena fails by label"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iParentIndex = WORLD;
		nodes[ALPHA_MATCHUP].m_sMatchupId = "alpha-tdm";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_matchup:alpha-tdm",
			"an enabled matchup outside every arena fails by explicit id"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iParentIndex = WORLD;
		nodes[ALPHA_MATCHUP].m_bEnabled = false;
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 1,
			"a disabled matchup outside every arena is inert"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_iParentIndex = ALPHA;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_team:US",
			"a team outside every matchup fails by key"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_iParentIndex = WORLD;
		nodes[ALPHA_US].m_sTeamKey = "";
		nodes[ALPHA_US].m_bTeamReferenceValid = false;
		nodes[ALPHA_US].m_sEditorLabel = "Stray";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_team:Stray",
			"an unresolved team outside every matchup fails by label"
		);

		nodes = MakeValidGraph();
		int zoneIndex = AppendSpawnZone(nodes, ALPHA_MATCHUP, true);
		nodes[zoneIndex].m_sEditorLabel = "Zone";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_spawn_zone:Zone",
			"an enabled spawn zone outside every team fails"
		);

		nodes = MakeValidGraph();
		AppendSpawnZone(nodes, ALPHA_MATCHUP, false);
		state.Check(
			CompileGraph(nodes, compiled, failureReason),
			"a disabled spawn zone outside every team is inert"
		);

		nodes = MakeValidGraph();
		int noSpawnIndex = AppendNoSpawnZone(nodes, ALPHA, true);
		nodes[noSpawnIndex].m_sEditorLabel = "Keep out";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_no_spawn_zone:Keep out",
			"an active no-spawn zone outside every matchup fails"
		);

		nodes = MakeValidGraph();
		AppendNoSpawnZone(nodes, ALPHA, false);
		state.Check(
			CompileGraph(nodes, compiled, failureReason),
			"an inactive no-spawn zone outside every matchup is inert"
		);

		nodes = MakeValidGraph();
		int markerIndex = nodes.Count();
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.BOT_CONVENE, WORLD));
		nodes[markerIndex].m_sEditorLabel = "Marker";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_bot_convene:Marker",
			"an enabled bot marker outside every matchup fails"
		);

		// The arena-owned marker of the previous model is now an orphan: it
		// would serve no matchup, so it fails loudly instead of going inert.
		nodes = MakeValidGraph();
		markerIndex = nodes.Count();
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.BOT_CONVENE, ALPHA));
		nodes[markerIndex].m_sEditorLabel = "ArenaMarker";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"orphan_bot_convene:ArenaMarker",
			"an enabled bot marker beneath an arena but no matchup fails"
		);

		nodes = MakeValidGraph();
		markerIndex = nodes.Count();
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.BOT_CONVENE, WORLD));
		nodes[markerIndex].m_bEnabled = false;
		state.Check(
			CompileGraph(nodes, compiled, failureReason),
			"a disabled bot marker outside every matchup is inert"
		);
	}

	protected static void TestUsedArenaValidation(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[BRAVO].m_bMetadataValid = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"arena_metadata_invalid:bravo",
			"a used arena with invalid metadata fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO].m_bGeometryValid = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"arena_geometry_invalid:bravo",
			"a used arena with an invalid polygon fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO].m_bPrefabInstance = true;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"arena_is_prefab_instance:bravo",
			"a used arena placed as a prefab instance fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO].m_sCanonicalArenaId = "";
		nodes[BRAVO].m_sEditorLabel = "Bravo";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"enabled_arena_id_empty:Bravo",
			"a used arena with a blank zone id fails by label"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO].m_sCanonicalArenaId = "Bravo";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"arena_id_invalid:Bravo",
			"a used arena with a non-canonical zone id fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO].m_sCanonicalArenaId = "alpha";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"duplicate_arena_id:alpha",
			"two used arenas sharing a zone id fail"
		);

		nodes = MakeValidGraph();
		nodes.Insert(MakeArena(WORLD, "alpha"));
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"duplicate_arena_id:alpha",
			"a used arena sharing its zone id with an unused arena fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO].m_bArenaConfigurationPresent = false;
		nodes[BRAVO].m_sCanonicalArenaId = "";
		nodes[BRAVO].m_sEditorLabel = "Bravo";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"arena_missing_rv_configuration:Bravo",
			"a used arena without an RV configuration fails"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO_MATCHUP].m_bEnabled = false;
		nodes[BRAVO].m_bMetadataValid = false;
		nodes[BRAVO].m_bGeometryValid = false;
		nodes[BRAVO].m_sCanonicalArenaId = "";
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 1
				&& !compiled.FindArenaByNodeIndex(BRAVO),
			"an unused arena is inert and not validated"
		);
	}

	protected static void TestBotConveneMarkers(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[ALPHA_BOT].m_bEnabled = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"enabled_ruleset_requires_bot_convene_marker:" + ALPHA_TDM,
			"timed team deathmatch without an enabled bot marker fails"
		);

		nodes = MakeValidGraph();
		nodes.Insert(MakeNode(
			MS_EAuthoringContractNodeKind.BOT_CONVENE,
			ALPHA_MATCHUP
		));
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"duplicate_bot_convene_marker:" + ALPHA_TDM,
			"two enabled bot markers under one effective matchup fail"
		);

		nodes = MakeValidGraph();
		int markerFolder = nodes.Count();
		nodes.Insert(MakeNode(
			MS_EAuthoringContractNodeKind.GENERIC,
			ALPHA_MATCHUP
		));
		nodes[ALPHA_BOT].m_iParentIndex = markerFolder;
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		bool succeeded = CompileGraph(nodes, compiled, failureReason);
		MS_CompiledAuthoringContractArena alpha;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha && alpha.m_aMatchups.Count() == 1
				&& alpha.m_aMatchups[0].m_iBotConveneNodeIndex == ALPHA_BOT,
			"a bot marker beneath a transparent folder belongs to the matchup above it"
		);

		// Two matchups in one arena each converge on their own marker.
		nodes = MakeValidGraph();
		int secondMatchup = AppendMatchup(nodes, ALPHA, 5);
		nodes[secondMatchup].m_sMatchupId = "alpha-second";
		int secondMarker = secondMatchup + 1;
		nodes.Insert(MakeTeam(secondMatchup, "US", 0.5, 1));
		nodes.Insert(MakeTeam(secondMatchup, "USSR", 0.5, 2));
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha && alpha.m_aMatchups.Count() == 2
				&& alpha.m_aMatchups[0].m_iBotConveneNodeIndex == ALPHA_BOT
				&& alpha.m_aMatchups[1].m_iBotConveneNodeIndex == secondMarker,
			"each matchup of one arena resolves its own bot marker"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_BOT].m_bEnabled = false;
		nodes[ALPHA_MATCHUP].m_sRulesetId = "duel";
		nodes[ALPHA_MATCHUP].m_bRulesetRequiresBotConvene = false;
		state.Check(
			CompileGraph(nodes, compiled, failureReason),
			"a ruleset that needs no bot marker compiles without one"
		);

		nodes = MakeValidGraph();
		nodes[BRAVO_MATCHUP].m_bEnabled = false;
		nodes.Insert(MakeNode(
			MS_EAuthoringContractNodeKind.BOT_CONVENE,
			BRAVO_MATCHUP
		));
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 1,
			"bot markers beneath a disabled matchup are not validated"
		);
	}

	protected static void TestMatchupIdentity(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		bool succeeded = CompileGraph(nodes, compiled, failureReason);
		MS_CompiledAuthoringContractArena alpha;
		MS_CompiledAuthoringContractArena bravo;
		if (compiled)
		{
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
			bravo = compiled.FindArenaByNodeIndex(BRAVO);
		}
		state.Check(
			succeeded && alpha && bravo
				&& alpha.m_aMatchups[0].m_sMatchupId == ALPHA_TDM
				&& alpha.FindMatchupById(ALPHA_TDM)
				&& bravo.m_aMatchups[0].m_sMatchupId == BRAVO_TDM,
			"a blank matchup id derives zone id dash ruleset id"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_sMatchupId = "alpha-classic";
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha
				&& alpha.m_aMatchups[0].m_sMatchupId == "alpha-classic"
				&& !alpha.FindMatchupById(ALPHA_TDM),
			"an explicit matchup id is used as authored"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_sMatchupId = "same";
		nodes[BRAVO_MATCHUP].m_sMatchupId = "same";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"duplicate_matchup_id:same",
			"two matchups with one explicit id fail"
		);

		// One arena running one ruleset twice needs an explicit id on one of
		// them; otherwise both derive the same id.
		nodes = MakeValidGraph();
		int secondMatchup = AppendMatchup(nodes, ALPHA, 5);
		AppendTeam(nodes, secondMatchup, "US", 0.5, 1);
		AppendTeam(nodes, secondMatchup, "USSR", 0.5, 2);
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"duplicate_matchup_id:" + ALPHA_TDM,
			"one arena running one ruleset twice without explicit ids fails"
		);

		nodes = MakeValidGraph();
		secondMatchup = AppendMatchup(nodes, ALPHA, 5);
		nodes[secondMatchup].m_sMatchupId = "alpha-tdm-2";
		AppendTeam(nodes, secondMatchup, "US", 0.5, 1);
		AppendTeam(nodes, secondMatchup, "USSR", 0.5, 2);
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha && alpha.m_aMatchups.Count() == 2
				&& alpha.FindMatchupById(ALPHA_TDM)
				&& alpha.FindMatchupById("alpha-tdm-2"),
			"an explicit id lets one arena run one ruleset twice"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_sMatchupId = "Bad Id";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_id_invalid:Bad Id",
			"an explicit matchup id with invalid characters fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_sMatchupId = "-leading";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_id_invalid:-leading",
			"an explicit matchup id starting with a dash fails"
		);

		nodes = MakeValidGraph();
		string longId = "a";
		for (int index = 0; index < 96; index++)
			longId += "a";
		nodes[ALPHA_MATCHUP].m_sMatchupId = longId;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_id_invalid:" + longId,
			"an explicit matchup id over 96 characters fails"
		);
	}

	protected static void TestRotationOrderTiesAllowed(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[BRAVO_MATCHUP].m_iRotationOrder =
			nodes[ALPHA_MATCHUP].m_iRotationOrder;
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 2,
			"matchups sharing a rotation order compile"
		);

		// Arena alpha is encountered first but deliberately rotates second.
		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iRotationOrder = 20;
		nodes[BRAVO_MATCHUP].m_iRotationOrder = 10;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& nodes[compiled.m_aArenas[0].m_aMatchupNodeIndices[0]]
					.m_iRotationOrder == 20
				&& nodes[compiled.m_aArenas[1].m_aMatchupNodeIndices[0]]
					.m_iRotationOrder == 10,
			"rotation order is explicit data independent of node order"
		);
	}

	protected static void TestWarmupInputContract(
		AL_AuthoringCompilerTestState state)
	{
		// The Core warm-up inputs are re-checked defensively: duplicate area
		// ids, invalid ids, and duplicate geo ids within an area all fail.
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		array<ref MS_WarmupAreaInput> inputs = MakeWarmupInputs();
		inputs.Insert(MakeWarmupInput(1, 2));
		state.CheckFailure(
			nodes,
			inputs,
			"warmup_area_input_invalid:id_duplicate:1",
			"duplicate warm-up area ids in the Core input fail"
		);

		nodes = MakeValidGraph();
		inputs = MakeWarmupInputs();
		inputs[0].m_iWarmupAreaId = 0;
		state.CheckFailure(
			nodes,
			inputs,
			"warmup_area_input_invalid:id_invalid:0",
			"an unset warm-up area id in the Core input fails"
		);

		nodes = MakeValidGraph();
		inputs = MakeWarmupInputs();
		inputs[0].m_aGeoMarkerIds.Insert(2);
		state.CheckFailure(
			nodes,
			inputs,
			"warmup_area_input_invalid:1:id_duplicate:2",
			"duplicate geo marker ids within one area fail"
		);

		// A markerless area is valid even when no enabled matchup uses it.
		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_bEnabled = false;
		nodes[BRAVO_MATCHUP].m_bEnabled = false;
		inputs = MakeWarmupInputs();
		inputs[0].m_aGeoMarkerIds.Clear();
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			MS_AuthoringContractCompiler.Compile(
				nodes,
				inputs,
				compiled,
				failureReason
			) && compiled.m_aWarmupAreas.Count() == 1
				&& compiled.m_aWarmupAreas[0].m_aGeoMarkerIds.IsEmpty()
				&& compiled.m_aArenas.IsEmpty(),
			"an unused markerless warm-up area compiles"
		);
	}

	protected static void TestMatchupWarmupAreaSelection(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iWarmupAreaId = 0;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_warmup_area_id_invalid:alpha:0",
			"an unset warm-up area id on a matchup fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iWarmupAreaId = 9;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_warmup_area_unknown:alpha:9",
			"a matchup naming an unauthored warm-up area fails"
		);

		// Explicit selection between two authored areas compiles to the chosen
		// area's index. Area 2's geo ids repeat area 1's deliberately: each
		// area's marker set is independent.
		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_iWarmupAreaId = 2;
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			MS_AuthoringContractCompiler.Compile(
				nodes,
				MakeTwoWarmupInputs(),
				compiled,
				failureReason
			) && compiled.m_aArenas[0].m_aMatchups[0].m_iWarmupAreaIndex == 1
				&& compiled.m_aArenas[1].m_aMatchups[0].m_iWarmupAreaIndex
					== 0,
			"explicit selection between two areas compiles to that area"
		);

		// Areas with markers reject unset, unknown, and duplicate assignments.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_iWarmupAreaTeamGeoId = 0;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"team_geo_id_invalid:alpha:US",
			"a team without a geo marker assignment fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_iWarmupAreaTeamGeoId = 9;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"team_geo_unknown:alpha:1:9",
			"a team assigned to a missing geo marker fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_USSR].m_iWarmupAreaTeamGeoId = 1;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"team_geo_duplicate:alpha:1:1",
			"two teams sharing one geo marker fail"
		);

		array<ref MS_WarmupAreaInput> teamlessInputs = MakeWarmupInputs();
		teamlessInputs[0].m_aGeoMarkerIds.Clear();
		nodes = MakeValidGraph();
		state.Check(
			MS_AuthoringContractCompiler.Compile(nodes, teamlessInputs, compiled, failureReason)
				&& compiled.m_aArenas[0].m_aMatchups[0]
					.FindTeamByKey("US").m_iWarmupAreaTeamGeoId == 0
				&& compiled.m_aArenas[0].m_aMatchups[0]
					.FindTeamByKey("USSR").m_iWarmupAreaTeamGeoId == 0,
			"a markerless warm-up area compiles without geographic assignments"
		);

		// The compiled teams carry their geo assignments for the runtime.
		nodes = MakeValidGraph();
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas[0].m_aMatchups[0]
					.FindTeamByKey("US").m_iWarmupAreaTeamGeoId == 1
				&& compiled.m_aArenas[0].m_aMatchups[0]
					.FindTeamByKey("USSR").m_iWarmupAreaTeamGeoId == 2,
			"compiled matchup teams carry their geo marker assignments"
		);
	}

	protected static void TestEffectiveSpawnBoundsRequirement(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		AppendSpawnZone(nodes, ALPHA_US, true);
		state.Check(CompileGraph(nodes, compiled, failureReason)
			&& compiled.FindArenaByNodeIndex(ALPHA).RequiresArenaSpawnBounds(),
			"one random team still requires bounds beside an explicit-zones team");

		nodes[ALPHA_USSR].m_bRandomSpawnInArena = false;
		AppendSpawnZone(nodes, ALPHA_USSR, true);
		state.Check(CompileGraph(nodes, compiled, failureReason)
			&& !compiled.FindArenaByNodeIndex(ALPHA).RequiresArenaSpawnBounds(),
			"all explicit team zones make arena-wide spawn bounds optional");

		nodes[ALPHA_USSR].m_eSpawnCapacityBehavior = VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM;
		state.Check(CompileGraph(nodes, compiled, failureReason)
			&& compiled.FindArenaByNodeIndex(ALPHA).RequiresArenaSpawnBounds(),
			"explicit team zones with overall-random capacity fallback require bounds");
	}

	protected static void TestTeamContract(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		bool succeeded = CompileGraph(nodes, compiled, failureReason);
		MS_CompiledAuthoringContractArena alpha;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha
				&& alpha.m_aMatchups.Count() == 1
				&& alpha.m_aMatchups[0].m_aTeams.Count() == 2
				&& alpha.m_aMatchups[0].FindTeamByKey("USSR"),
			"an authored two-team matchup compiles"
		);

		// Both FIA pairings are valid too; AL does not require all three keys.
		array<string> opponents = {"US", "USSR"};
		foreach (string opponent : opponents)
		{
			nodes = MakeValidGraph();
			nodes[ALPHA_US].m_sTeamKey = opponent;
			nodes[ALPHA_USSR].m_sTeamKey = "FIA";
			state.Check(
				CompileGraph(nodes, compiled, failureReason),
				"a supported two-team subset compiles: " + opponent + "/FIA"
			);
		}

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_fPlayerRatio = 0.34;
		nodes[ALPHA_USSR].m_fPlayerRatio = 0.33;
		AppendTeam(nodes, ALPHA_MATCHUP, "FIA", 0.33, 3);
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas[0].m_aMatchups[0].m_aTeams.Count() == 3,
			"all three supported teams compile together"
		);

		// A team may own authored zones; one enabled zone publishes its node index.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		AppendSpawnZone(nodes, ALPHA_US, true);
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha
				&& alpha.m_aMatchups[0].FindTeamByKey("US")
					.m_aSpawnZoneNodeIndices.Count() == 1,
			"a zones team with one enabled zone compiles and publishes it"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		int zoneFolder = nodes.Count();
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.GENERIC, ALPHA_US));
		AppendSpawnZone(nodes, zoneFolder, true);
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha
				&& alpha.m_aMatchups[0].FindTeamByKey("US")
					.m_aSpawnZoneNodeIndices.Count() == 1,
			"a spawn zone beneath a transparent folder belongs to the team above it"
		);

		// The matchup's own no-spawn shapes compile, through a transparent folder
		// as well.
		nodes = MakeValidGraph();
		AppendNoSpawnZone(nodes, ALPHA_MATCHUP, true);
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha
				&& alpha.m_aMatchups[0].m_aNoSpawnNodeIndices.Count() == 1,
			"an active matchup no-spawn zone compiles and publishes"
		);

		nodes = MakeValidGraph();
		int noSpawnFolder = nodes.Count();
		nodes.Insert(MakeNode(
			MS_EAuthoringContractNodeKind.GENERIC,
			ALPHA_MATCHUP
		));
		AppendNoSpawnZone(nodes, noSpawnFolder, true);
		succeeded = CompileGraph(nodes, compiled, failureReason);
		alpha = null;
		if (compiled)
			alpha = compiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			succeeded && alpha
				&& alpha.m_aMatchups[0].m_aNoSpawnNodeIndices.Count() == 1,
			"a no-spawn zone beneath a transparent folder belongs to the matchup above it"
		);
	}

	protected static void TestTeamFailures(
		AL_AuthoringCompilerTestState state)
	{
		// A random team owning any authored zone is contradictory, even a
		// disabled one: the starter must be deleted or the mode switched.
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		AppendSpawnZone(nodes, ALPHA_US, false);
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"random_team_has_authored_zones:alpha:US",
			"a random team with an authored zone fails"
		);

		// A zones team with no enabled zone has nowhere to spawn.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"authored_zones_team_has_no_enabled_zones:alpha:US",
			"a zones team without an enabled zone fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		int zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bRespawnEligible = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"authored_zones_team_has_no_respawn_zone:alpha:US",
			"a zones team without an ordinary-respawn zone fails"
		);

		// A team that fields bots needs an ordinary zone that allows them;
		// a humans-only zone alone would send its bots to random placement.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		nodes[ALPHA_US].m_iReplacementBotCount = 3;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bAllowsBotSpawns = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"authored_zones_team_has_no_bot_zone:alpha:US",
			"a bot-fielding zones team whose only zone is humans-only fails"
		);

		// A round-start-only zone open to bots does not count: bots respawn.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		nodes[ALPHA_US].m_iReplacementBotCount = 1;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bAllowsBotSpawns = false;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bRespawnEligible = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"authored_zones_team_has_no_bot_zone:alpha:US",
			"a round-start-only bot zone does not cover bot respawns"
		);

		// A humans-only zone compiles beside a zone open to bots and stays a
		// destination for the team's humans.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		nodes[ALPHA_US].m_iReplacementBotCount = 3;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bAllowsBotSpawns = false;
		AppendSpawnZone(nodes, ALPHA_US, true);
		MS_CompiledAuthoringContract botCompiled;
		string botFailure;
		MS_CompiledAuthoringContractArena botAlpha;
		if (CompileGraph(nodes, botCompiled, botFailure))
			botAlpha = botCompiled.FindArenaByNodeIndex(ALPHA);
		state.Check(
			botAlpha
				&& botAlpha.m_aMatchups[0].FindTeamByKey("US")
					.m_aSpawnZoneNodeIndices.Count() == 2,
			"a humans-only zone compiles beside a zone open to bots"
		);

		// A team without bots may use humans-only zones alone.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bAllowsBotSpawns = false;
		state.Check(
			CompileGraph(nodes, botCompiled, botFailure),
			"a team without bots may use humans-only zones alone"
		);

		// Any team can take a player, so a bots-only zone alone fails.
		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		nodes[ALPHA_US].m_iReplacementBotCount = 3;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bAllowsPlayerSpawns = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"authored_zones_team_has_no_player_zone:alpha:US",
			"a zones team whose only zone is bots-only fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bGeometryValid = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"spawn_zone_geometry_invalid:alpha:US",
			"an enabled spawn zone with invalid geometry fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		zoneIndex = AppendSpawnZone(nodes, ALPHA_US, true);
		nodes[zoneIndex].m_bInheritsPrefabPoints = true;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"spawn_zone_inherits_prefab_points:alpha:US",
			"an enabled spawn zone whose prefab ships outline points fails"
		);

		// Ratios must describe the whole connected-player pool.
		nodes = MakeValidGraph();
		nodes[ALPHA_USSR].m_fPlayerRatio = 0.4;
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			!CompileGraph(nodes, compiled, failureReason)
				&& failureReason.IndexOf(
					"matchup_team_ratio_sum_invalid:alpha:" + ALPHA_TDM
				) == 0,
			"team ratios that do not sum to one fail"
		);

		// One team cannot form a match, none cannot either, and seven is past
		// the score policy's ceiling.
		nodes = MakeValidGraph();
		int duelIndex = AppendDuelMatchup(nodes, ALPHA);
		AppendTeam(nodes, duelIndex, "US", 1.0, 1);
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_team_count_out_of_range:alpha:alpha-duel:1",
			"a single-team matchup fails"
		);

		nodes = MakeValidGraph();
		AppendDuelMatchup(nodes, ALPHA);
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_team_count_out_of_range:alpha:alpha-duel:0",
			"an effective matchup without teams fails"
		);

		nodes = MakeValidGraph();
		for (int extra = 3; extra <= 7; extra++)
		{
			AppendTeam(
				nodes,
				ALPHA_MATCHUP,
				"team-" + extra.ToString(),
				0.1,
				extra
			);
		}
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_team_count_out_of_range:alpha:" + ALPHA_TDM + ":7",
			"a seven-team matchup fails"
		);

		// Duplicate team references and unresolved references fail closed.
		nodes = MakeValidGraph();
		nodes[ALPHA_USSR].m_sTeamKey = "US";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"duplicate_team:alpha:US",
			"two teams referencing one team prefab fail"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_USSR].m_bTeamReferenceValid = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"team_reference_invalid:alpha:" + ALPHA_TDM,
			"an unresolved team prefab reference fails"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bPopulationValuesValid = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"team_population_invalid:alpha:US",
			"a team with invalid population values fails"
		);

		nodes = MakeValidGraph();
		int noSpawnIndex = AppendNoSpawnZone(nodes, ALPHA_MATCHUP, true);
		nodes[noSpawnIndex].m_bGeometryValid = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"no_spawn_geometry_invalid:alpha:" + ALPHA_TDM,
			"an active no-spawn zone with invalid geometry fails"
		);

		nodes = MakeValidGraph();
		noSpawnIndex = AppendNoSpawnZone(nodes, ALPHA_MATCHUP, true);
		nodes[noSpawnIndex].m_bInheritsPrefabPoints = true;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"no_spawn_inherits_prefab_points:alpha:" + ALPHA_TDM,
			"an active no-spawn zone whose prefab ships outline points fails"
		);

		nodes = MakeValidGraph();
		MS_MatchTimeSpec timeSpec;
		nodes[ALPHA_MATCHUP].m_bMatchupValuesValid = MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
			MS_EPlaylistTimeOverride.RANDOM_TIME, "", "7", "19", timeSpec, nodes[ALPHA_MATCHUP].m_sMatchupFailure);
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_invalid:" + ALPHA_TDM + ": entry random earliest start \"7\" requires HH:MM (for example 07:00). "
				+ "entry random latest start \"19\" requires HH:MM (for example 19:00)",
			"a matchup reports its ID and validation failure"
		);

		nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_sRulesetId = "";
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"matchup_invalid:alpha",
			"a matchup without a ruleset fails"
		);
	}

	protected static void TestDisabledSubtreesAreInert(
		AL_AuthoringCompilerTestState state)
	{
		// A disabled matchup is inert with its whole team subtree, however
		// malformed; its arena simply goes unused.
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		nodes[ALPHA_MATCHUP].m_bEnabled = false;
		nodes[ALPHA_USSR].m_bTeamReferenceValid = false;
		AppendSpawnZone(nodes, ALPHA_US, true);
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 1
				&& !compiled.FindArenaByNodeIndex(ALPHA),
			"a disabled matchup and its team subtree are inert"
		);

		nodes = MakeValidGraph();
		nodes[MODE_ROOT].m_bEnabled = false;
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"expected_one_mode_root:0",
			"a world without an enabled mode root fails"
		);

		nodes = MakeValidGraph();
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.MODE_ROOT, -1));
		state.CheckFailure(
			nodes,
			MakeWarmupInputs(),
			"expected_one_mode_root:2",
			"a world with two enabled mode roots fails"
		);

		nodes = MakeValidGraph();
		int secondRoot = nodes.Count();
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.MODE_ROOT, -1));
		nodes[secondRoot].m_bEnabled = false;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_iModeRootNodeIndex == MODE_ROOT,
			"a disabled second mode root is inert"
		);
	}

	protected static void TestNamesAreIrrelevant(
		AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		foreach (MS_AuthoringContractNode node : nodes)
			node.m_sEditorLabel = "same human label";
		MS_AuthoringContractNode disabledBlank = MakeNode(
			MS_EAuthoringContractNodeKind.MATCHUP,
			WORLD
		);
		disabledBlank.m_bEnabled = false;
		disabledBlank.m_sRulesetId = "";
		disabledBlank.m_bMatchupValuesValid = false;
		disabledBlank.m_sEditorLabel = "same human label";
		nodes.Insert(disabledBlank);
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 2,
			"entity labels and disabled blank starters are inert"
		);
	}

	protected static void TestOverlappingArenasPass(
		AL_AuthoringCompilerTestState state)
	{
		// The contract intentionally receives only per-arena validity. It never
		// compares sibling footprints, so equal, intersecting, and containing
		// valid RV shapes all take this same accepted path.
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			CompileGraph(nodes, compiled, failureReason)
				&& compiled.m_aArenas.Count() == 2,
			"sibling arenas with identical or overlapping geometry pass"
		);
	}

	protected static void TestHostContextContract(
		AL_AuthoringCompilerTestState state)
	{
		MS_MatchContext context = MakeValidHostContext();
		string failureReason;
		state.Check(
			AL_MatchController.ValidateHostContext(context, failureReason),
			"complete host context is accepted"
		);

		context = MakeValidHostContext();
		context.m_iGeneration = 0;
		state.Check(
			!AL_MatchController.ValidateHostContext(context, failureReason),
			"non-positive host generation is rejected"
		);

		context = MakeValidHostContext();
		context.m_iCompleteDurationMs = -1;
		state.Check(
			!AL_MatchController.ValidateHostContext(context, failureReason),
			"negative complete duration is rejected"
		);

		context = MakeValidHostContext();
		context.m_sArenaId = "";
		state.Check(
			!AL_MatchController.ValidateHostContext(context, failureReason),
			"incomplete host identity is rejected"
		);
	}

	protected static MS_MatchContext MakeValidHostContext()
	{
		MS_MatchContext context = new MS_MatchContext();
		context.m_iMatchSequence = 7;
		context.m_iGeneration = 3;
		context.m_iCompleteDurationMs = 1500;
		context.m_sPlaylistEntryId = "alpha-tdm";
		context.m_sWorldId = "everon";
		context.m_sArenaId = "alpha";
		context.m_sModeId = "aggressive-loitering";
		context.m_sRulesetId = "timed-team-deathmatch";
		return context;
	}

	// Two used arenas beneath a transparent world node, beside a mode root
	// that contains nothing. Alpha's matchup sits beneath a transparent folder
	// to prove folders are invisible to ownership. Both matchups are timed
	// team deathmatch staging in Core area 1, US on geo 1 and USSR on geo 2,
	// with blank ids that derive alpha-timed-team-deathmatch and
	// bravo-timed-team-deathmatch. Indices are the fixture constants above.
	protected static array<ref MS_AuthoringContractNode> MakeValidGraph()
	{
		array<ref MS_AuthoringContractNode> nodes = {};
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.MODE_ROOT, -1));
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.GENERIC, -1));
		nodes.Insert(MakeArena(WORLD, "alpha"));
		// Markers sit beneath matchups; the fixture lists alpha's before its
		// matchup because the pure compiler resolves ancestry by index, not
		// declaration order.
		nodes.Insert(MakeNode(
			MS_EAuthoringContractNodeKind.BOT_CONVENE,
			ALPHA_MATCHUP
		));
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.GENERIC, ALPHA));
		nodes.Insert(MakeMatchup(ALPHA_FOLDER, 0));
		nodes.Insert(MakeTeam(ALPHA_MATCHUP, "US", 0.5, 1));
		nodes.Insert(MakeTeam(ALPHA_MATCHUP, "USSR", 0.5, 2));
		nodes.Insert(MakeArena(WORLD, "bravo"));
		nodes.Insert(MakeNode(
			MS_EAuthoringContractNodeKind.BOT_CONVENE,
			BRAVO_MATCHUP
		));
		nodes.Insert(MakeMatchup(BRAVO, 1));
		nodes.Insert(MakeTeam(BRAVO_MATCHUP, "US", 0.5, 1));
		nodes.Insert(MakeTeam(BRAVO_MATCHUP, "USSR", 0.5, 2));
		return nodes;
	}

	protected static bool CompileGraph(
		notnull array<ref MS_AuthoringContractNode> nodes,
		out MS_CompiledAuthoringContract compiled,
		out string failureReason)
	{
		return MS_AuthoringContractCompiler.Compile(
			nodes,
			MakeWarmupInputs(),
			compiled,
			failureReason
		);
	}

	// The standard Core warm-up input: one area, id 1, geo markers 1 through
	// 7 so team-count cases can assign distinct markers. The fixture matchups
	// use only the first two; extra markers are legal authoring.
	protected static array<ref MS_WarmupAreaInput> MakeWarmupInputs()
	{
		array<ref MS_WarmupAreaInput> inputs = {};
		inputs.Insert(MakeWarmupInput(1, 7));
		return inputs;
	}

	// The standard input plus a second area, id 2, with two geo markers whose
	// ids repeat the first area's deliberately: each area's set is independent.
	protected static array<ref MS_WarmupAreaInput> MakeTwoWarmupInputs()
	{
		array<ref MS_WarmupAreaInput> inputs = MakeWarmupInputs();
		inputs.Insert(MakeWarmupInput(2, 2));
		return inputs;
	}

	protected static MS_WarmupAreaInput MakeWarmupInput(
		int warmupAreaId,
		int geoMarkerCount)
	{
		MS_WarmupAreaInput input = new MS_WarmupAreaInput();
		input.m_iWarmupAreaId = warmupAreaId;
		for (int geoId = 1; geoId <= geoMarkerCount; geoId++)
			input.m_aGeoMarkerIds.Insert(geoId);
		return input;
	}

	protected static MS_AuthoringContractNode MakeNode(
		MS_EAuthoringContractNodeKind kind,
		int parentIndex)
	{
		MS_AuthoringContractNode node = new MS_AuthoringContractNode();
		node.m_iMinimumTeams = 2;
		node.m_iMaximumTeams = 6;
		node.m_eKind = kind;
		node.m_iParentIndex = parentIndex;
		return node;
	}

	protected static MS_AuthoringContractNode MakeArena(
		int parentIndex,
		string arenaId)
	{
		MS_AuthoringContractNode node = MakeNode(
			MS_EAuthoringContractNodeKind.ARENA,
			parentIndex
		);
		node.m_sCanonicalArenaId = arenaId;
		return node;
	}

	// A timed team deathmatch matchup with a blank id, staging in area 1.
	protected static MS_AuthoringContractNode MakeMatchup(
		int parentIndex,
		int rotationOrder)
	{
		MS_AuthoringContractNode node = MakeNode(
			MS_EAuthoringContractNodeKind.MATCHUP,
			parentIndex
		);
		node.m_sRulesetId = "timed-team-deathmatch";
		node.m_iRotationOrder = rotationOrder;
		node.m_iWarmupAreaId = 1;
		node.m_bRulesetRequiresBotConvene = true;
		return node;
	}

	protected static int AppendMatchup(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int parentIndex,
		int rotationOrder)
	{
		int index = nodes.Count();
		nodes.Insert(MakeMatchup(parentIndex, rotationOrder));
		// Timed Team Deathmatch requires a marker beneath the matchup; it is
		// always the node right after the matchup.
		nodes.Insert(MakeNode(MS_EAuthoringContractNodeKind.BOT_CONVENE, index));
		return index;
	}

	// A second enabled matchup with its own ruleset, used by cases that need
	// a matchup whose team authoring differs from the fixture's.
	protected static int AppendDuelMatchup(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int parentIndex)
	{
		int index = AppendMatchup(nodes, parentIndex, 50);
		nodes[index].m_sRulesetId = "duel";
		nodes[index].m_bRulesetRequiresBotConvene = false;
		return index;
	}

	// A random-spawning team with a valid population, so failure cases mutate
	// exactly the aspect under test.
	protected static MS_AuthoringContractNode MakeTeam(
		int parentIndex,
		string teamKey,
		float ratio,
		int warmupAreaTeamGeoId)
	{
		MS_AuthoringContractNode team = MakeNode(
			MS_EAuthoringContractNodeKind.TEAM,
			parentIndex
		);
		team.m_sTeamKey = teamKey;
		team.m_fPlayerRatio = ratio;
		team.m_iWarmupAreaTeamGeoId = warmupAreaTeamGeoId;
		team.m_bRandomSpawnInArena = true;
		return team;
	}

	protected static int AppendTeam(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int parentIndex,
		string teamKey,
		float ratio,
		int warmupAreaTeamGeoId)
	{
		int index = nodes.Count();
		nodes.Insert(MakeTeam(parentIndex, teamKey, ratio, warmupAreaTeamGeoId));
		return index;
	}

	// A Random In Arena team takes at most one spawn filter; zones carry their own.
	protected static void TestRandomSpawnFilters(AL_AuthoringCompilerTestState state)
	{
		array<ref MS_AuthoringContractNode> nodes = MakeValidGraph();
		AppendRandomSpawnFilter(nodes, ALPHA_US, 0.5, 0.25);
		MS_CompiledAuthoringContract compiled;
		string failureReason;
		MS_CompiledMatchupTeam us;
		if (MS_AuthoringContractCompiler.Compile(nodes, MakeWarmupInputs(), compiled, failureReason))
			us = compiled.FindArenaByNodeIndex(ALPHA).m_aMatchups[0].FindTeamByKey("US");
		state.Check(us && us.m_fRandomSpawnMinimumForest == 0.5 && us.m_fRandomSpawnMinimumCity == 0.25,
			"a random team's spawn filter compiles onto the team");

		nodes = MakeValidGraph();
		nodes[ALPHA_US].m_bRandomSpawnInArena = false;
		AppendSpawnZone(nodes, ALPHA_US, true);
		AppendRandomSpawnFilter(nodes, ALPHA_US, 0.5, 0);
		state.CheckFailure(nodes, MakeWarmupInputs(), "random_spawn_filter_on_zones_team:alpha:US",
			"a spawn filter beneath a zones team fails");

		nodes = MakeValidGraph();
		AppendRandomSpawnFilter(nodes, ALPHA_US, 0.5, 0);
		AppendRandomSpawnFilter(nodes, ALPHA_US, 0, 0.5);
		state.CheckFailure(nodes, MakeWarmupInputs(), "duplicate_random_spawn_filter:alpha:US",
			"two spawn filters on one team fail");

		nodes = MakeValidGraph();
		AppendRandomSpawnFilter(nodes, ALPHA_US, 0, 0);
		state.CheckFailure(nodes, MakeWarmupInputs(), "random_spawn_filter_invalid:alpha:US",
			"a spawn filter that sets no minimum fails");

		nodes = MakeValidGraph();
		nodes[AppendRandomSpawnFilter(nodes, ALPHA_MATCHUP, 0.5, 0)].m_sEditorLabel = "Filter";
		state.CheckFailure(nodes, MakeWarmupInputs(), "orphan_random_spawn_filter:Filter",
			"a spawn filter outside every team fails");
	}

	protected static int AppendRandomSpawnFilter(notnull array<ref MS_AuthoringContractNode> nodes,
		int parentIndex, float minimumForest, float minimumCity)
	{
		MS_AuthoringContractNode filter = MakeNode(MS_EAuthoringContractNodeKind.RANDOM_SPAWN_FILTER, parentIndex);
		filter.m_fMinimumForest = minimumForest;
		filter.m_fMinimumCity = minimumCity;
		return nodes.Insert(filter);
	}

	protected static int AppendSpawnZone(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int parentIndex,
		bool enabled)
	{
		int index = nodes.Count();
		MS_AuthoringContractNode zone = MakeNode(
			MS_EAuthoringContractNodeKind.TEAM_SPAWN_ZONE,
			parentIndex
		);
		zone.m_bEnabled = enabled;
		nodes.Insert(zone);
		return index;
	}

	protected static int AppendNoSpawnZone(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int parentIndex,
		bool active)
	{
		int index = nodes.Count();
		MS_AuthoringContractNode zone = MakeNode(
			MS_EAuthoringContractNodeKind.NO_SPAWN_ZONE,
			parentIndex
		);
		zone.m_bEnabled = active;
		nodes.Insert(zone);
		return index;
	}
}
