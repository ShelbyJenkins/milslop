// World-free assembly tests protecting inherited identity, explicit ordering,
// and adapter compatibility. Loaded entity discovery in the production world is
// established by hosting the scenario, not here.
//
// RunAll also invokes the Aggressive Loitering contract suites, which
// currently have no other caller. Give that project its own runner component
// before removing the aggregation, or the suites become unreachable.
// RV_GeometryValidationComponent runs the RainbowVeil suites.

class MS_EveronAssemblyCompilerTestSuite
{
	static bool RunAll()
	{
		int passed;
		int failed;
		TestInheritedPlaylistIdentity(passed, failed);
		TestStablePlaylistIdentity(passed, failed);
		TestExplicitPlaylistOrder(passed, failed);
		TestCompatiblePlayerRange(passed, failed);
		TestArenaBindingContextIdentity(passed, failed);
		TestRuntimePrefabComponents(passed, failed);
		Check(
			MS_EveronMatchEnvironmentIntegrationTestSuite.RunAll(),
			"authored match environment reaches the world",
			passed,
			failed
		);
		Check(
			AL_AuthoringCompilerTestSuite.RunAll(),
			"Aggressive Loitering hierarchy contract suite",
			passed,
			failed
		);
		Check(
			AL_BotAvailabilityTestSuite.RunAll(),
			"Aggressive Loitering optional bot lifecycle suite",
			passed,
			failed
		);
		Check(
			AL_TransitionRetireBarrierTestSuite.RunAll(),
			"Aggressive Loitering transition retire barrier suite",
			passed,
			failed
		);

		LogLevel level = LogLevel.NORMAL;
		if (failed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"MS_TEST event=everon_assembly_compiler_complete passed=%1 failed=%2",
			passed,
			failed,
			level: level
		);
		return failed == 0;
	}

	protected static void TestInheritedPlaylistIdentity(
		inout int passed,
		inout int failed)
	{
		MS_PlaylistEntry entry;
		string rejectionReason;
		Check(
			MS_ScenarioAssemblyCompiler.CompilePlaylistIdentity(
				"everon",
				MS_AggressiveLoiteringModeFactory.MODE_ID,
				"pils-cqb",
				"timed-team-deathmatch",
				"playlist-test-entry",
				17,
				entry,
				rejectionReason
			),
			"world mode and arena hierarchy creates playlist identity",
			passed,
			failed
		);
		Check(
			entry && entry.m_sWorldId == "everon"
				&& entry.m_sModeId
					== MS_AggressiveLoiteringModeFactory.MODE_ID
				&& entry.m_sArenaId == "pils-cqb"
				&& entry.m_sRulesetId == "timed-team-deathmatch"
				&& entry.m_sEntryId
					== "playlist-test-entry",
			"author repeats no world mode or arena ID on playlist data",
			passed,
			failed
		);

		MS_PlaylistEntry invalid;
		rejectionReason = "";
		Check(
			!MS_ScenarioAssemblyCompiler.CompilePlaylistIdentity(
				"everon",
				MS_AggressiveLoiteringModeFactory.MODE_ID,
				"",
				"timed-team-deathmatch",
				"playlist-test-entry",
				0,
				invalid,
				rejectionReason
			) && rejectionReason == "playlist hierarchy identity is incomplete",
			"blank inherited arena identity fails before runtime",
			passed,
			failed
		);
	}

	protected static void TestStablePlaylistIdentity(
		inout int passed,
		inout int failed)
	{
		MS_PlaylistEntry first;
		MS_PlaylistEntry reordered;
		string rejectionReason;
		bool firstCompiled = MS_ScenarioAssemblyCompiler.CompilePlaylistIdentity(
			"everon",
			MS_AggressiveLoiteringModeFactory.MODE_ID,
			"vanilla",
			"timed-team-deathmatch",
			"playlist-test-entry",
			0,
			first,
			rejectionReason
		);
		bool reorderedCompiled =
			MS_ScenarioAssemblyCompiler.CompilePlaylistIdentity(
				"everon",
				MS_AggressiveLoiteringModeFactory.MODE_ID,
				"vanilla",
				"timed-team-deathmatch",
				"playlist-test-entry",
				99,
				reordered,
				rejectionReason
			);
		Check(
			firstCompiled && reorderedCompiled && first && reordered
				&& first.m_sEntryId == reordered.m_sEntryId,
			"mutable rotation order does not change stable playlist identity",
			passed,
			failed
		);

		MS_Playlist duplicateCombination = new MS_Playlist();
		duplicateCombination.Add(first);
		duplicateCombination.Add(reordered);
		rejectionReason = "";
		Check(
			!duplicateCombination.IsValid(rejectionReason)
				&& rejectionReason
					== "playlist contains a duplicate entry id",
			"duplicate authored playlist entry ID fails closed",
			passed,
			failed
		);
	}

	protected static void TestExplicitPlaylistOrder(
		inout int passed,
		inout int failed)
	{
		array<ref MS_ScenarioOrderedPlaylistEntry> entries = {};
		MS_ScenarioAssemblyCompiler.InsertOrdered(entries, MakeOrdered(20, "a"));
		MS_ScenarioAssemblyCompiler.InsertOrdered(entries, MakeOrdered(5, "b"));
		MS_ScenarioAssemblyCompiler.InsertOrdered(entries, MakeOrdered(10, "c"));
		Check(
			entries.Count() == 3
				&& entries[0].m_iOrder == 5
				&& entries[0].m_Entry.m_sEntryId == "b"
				&& entries[1].m_iOrder == 10
				&& entries[1].m_Entry.m_sEntryId == "c"
				&& entries[2].m_iOrder == 20
				&& entries[2].m_Entry.m_sEntryId == "a",
			"explicit rotation order is independent of sibling discovery order",
			passed,
			failed
		);

		// Equal orders are legal; the effective matchup id breaks the tie so
		// the compiled listing is the same regardless of world discovery order.
		array<ref MS_ScenarioOrderedPlaylistEntry> tied = {};
		MS_ScenarioAssemblyCompiler.InsertOrdered(
			tied,
			MakeOrdered(10, "pils-tdm")
		);
		MS_ScenarioAssemblyCompiler.InsertOrdered(
			tied,
			MakeOrdered(10, "vanilla-tdm")
		);
		MS_ScenarioAssemblyCompiler.InsertOrdered(
			tied,
			MakeOrdered(5, "islanded-in-a-stream-of-stars-tdm")
		);
		MS_ScenarioAssemblyCompiler.InsertOrdered(
			tied,
			MakeOrdered(10, "chotain-tdm")
		);
		Check(
			tied.Count() == 4
				&& tied[0].m_Entry.m_sEntryId == "islanded-in-a-stream-of-stars-tdm"
				&& tied[1].m_Entry.m_sEntryId == "chotain-tdm"
				&& tied[2].m_Entry.m_sEntryId == "pils-tdm"
				&& tied[3].m_Entry.m_sEntryId == "vanilla-tdm",
			"equal listing orders sort by matchup id",
			passed,
			failed
		);
	}

	protected static void TestCompatiblePlayerRange(
		inout int passed,
		inout int failed)
	{
		MS_ArenaDefinition arena = new MS_ArenaDefinition();
		arena.m_sArenaId = "test";
		arena.m_sWorldId = "everon";
		arena.m_iMinimumPlayers = 1;
		arena.m_iMaximumPlayers = 30;
		MS_PlaylistEntry entry = new MS_PlaylistEntry();
		entry.m_iMinimumPlayers = 0;
		entry.m_iMaximumPlayers = 0;
		Check(
			MS_ScenarioAssemblyCompiler.HasCompatiblePlayerRange(entry, arena),
			"inherited player range has a selectable intersection",
			passed,
			failed
		);

		entry.m_iMinimumPlayers = 31;
		entry.m_iMaximumPlayers = 40;
		Check(
			!MS_ScenarioAssemblyCompiler.HasCompatiblePlayerRange(entry, arena),
			"playlist range outside the arena maximum fails closed",
			passed,
			failed
		);
	}

	protected static void TestArenaBindingContextIdentity(
		inout int passed,
		inout int failed)
	{
		MS_ScenarioArenaBinding binding = new MS_ScenarioArenaBinding(
			"everon",
			"vanilla"
		);
		MS_MatchContext context = new MS_MatchContext();
		context.m_sWorldId = "another-world";
		context.m_sArenaId = "vanilla";
		string failureReason;
		Check(
			!binding.Activate(context, failureReason)
				&& failureReason
					== "scenario binding received a mismatched match context",
			"arena binding rejects a context from another world before selection",
			passed,
			failed
		);
	}

	protected static MS_ScenarioOrderedPlaylistEntry MakeOrdered(
		int order,
		string entryId)
	{
		MS_ScenarioOrderedPlaylistEntry ordered =
			new MS_ScenarioOrderedPlaylistEntry();
		ordered.m_iOrder = order;
		ordered.m_Entry = new MS_PlaylistEntry();
		ordered.m_Entry.m_sEntryId = entryId;
		return ordered;
	}

	protected static void TestRuntimePrefabComponents(
		inout int passed,
		inout int failed)
	{
		Check(
			PrefabHasComponent(
				"{87298A823B8260E2}Prefabs/Presentation/RV_RuntimeBoundarySurface.et",
				"Hierarchy"
			),
			"RainbowVeil surface prefab is attachable beneath its static spawn parent",
			passed,
			failed
		);
		Check(
			PrefabHasComponent(
				"{F829B6ACFD5C3C61}Prefabs/Presentation/RV_RuntimeWorldOccluder.et",
				"Hierarchy"
			),
			"RainbowVeil occluder prefab is attachable beneath its static spawn parent",
			passed,
			failed
		);
		Check(
			PrefabHasComponent(
				"{6E2B48D1A97C3502}Prefabs/Runtime/MS_MatchRoot.et",
				"RplComponent"
			),
			"MatchRoot prefab replicates",
			passed,
			failed
		);
	}

	// Walks the prefab ancestry because inherited components (for example a
	// character's Hierarchy from Character_Base) live on the base container.
	protected static bool PrefabHasComponent(
		ResourceName prefab,
		string componentClassName)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return false;

		BaseContainer container = resource.GetResource().ToBaseContainer();
		while (container)
		{
			BaseContainerList components =
				container.GetObjectArray("components");
			if (components)
			{
				for (int index = 0; index < components.Count(); index++)
				{
					BaseContainer component = components.Get(index);
					if (component
						&& component.GetClassName() == componentClassName)
					{
						return true;
					}
				}
			}
			container = container.GetAncestor();
		}

		return false;
	}

	protected static void Check(
		bool condition,
		string caseName,
		inout int passed,
		inout int failed)
	{
		if (condition)
		{
			passed++;
			return;
		}
		failed++;
		PrintFormat(
			"MS_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}
