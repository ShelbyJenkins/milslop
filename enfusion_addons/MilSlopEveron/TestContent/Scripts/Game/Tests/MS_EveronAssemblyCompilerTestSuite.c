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
				invalid,
				rejectionReason
			) && rejectionReason == "playlist hierarchy identity is incomplete",
			"blank inherited arena identity fails before runtime",
			passed,
			failed
		);

		MS_Playlist duplicate = new MS_Playlist();
		duplicate.Add(entry);
		duplicate.Add(entry);
		Check(!duplicate.IsValid(rejectionReason) && rejectionReason == "playlist contains a duplicate entry id",
			"duplicate matchup IDs fail validation", passed, failed);
		if (!entry) return;
		entry.m_iMaximumPlayers = 30;
		entry.m_iMinimumPlayers = 31;
		Check(!entry.IsValid(rejectionReason), "minimum humans cannot exceed world capacity", passed, failed);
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
