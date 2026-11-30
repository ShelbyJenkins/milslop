// Non-destructive validation of the compiled scenario assembly against the
// loaded world. MS_EveronRuntimeValidation places it in a copy of Everon, so
// the shipping game mode carries no test component.
//
// It deliberately does not select play zones. Driving RainbowVeil directly
// would switch the arena out from under a running match, and the host starts a
// match the moment the game mode does, so "no match running" is not a state
// this composition can reach. Arena selection through the host is covered by a
// full rotation under -alValidateMatchLifecycle.
//
// It also asserts no arena names or playlist length. The assembly compiler
// exists so that adding a arena needs no source edit; a fixture that pins
// the three shipped IDs would put that coupling straight back. Every check
// here is an invariant that holds for any authored world.
//
// The world-free suites are run by MS_CoreTestRunnerComponent and
// MS_EveronAssemblyTestRunnerComponent, not here.

[EntityEditorProps(category: "GameScripted/Mil Slop/Validation", description: "Non-destructive validation of the compiled scenario assembly against the loaded world, run on the authority after game-mode start and again as each match goes LIVE.")]
class MS_ScenarioAuthoringIntegrationValidationEntityClass : GenericEntityClass
{
}

class MS_ScenarioAuthoringIntegrationValidationEntity : GenericEntity
{
	// The game mode raises no start event outside its own components, so the
	// authority checks for its started state at this interval.
	protected static const int START_POLL_MS = 100;
	protected static const int TEARDOWN_POLL_MS = 500;

	protected int m_iPassed;
	protected int m_iFailed;
	protected int m_iTeardownCheckedSequence;

	void MS_ScenarioAuthoringIntegrationValidationEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	void ~MS_ScenarioAuthoringIntegrationValidationEntity()
	{
		if (!GetGame())
			return;
		GetGame().GetCallqueue().Remove(AwaitGameModeStart);
		GetGame().GetCallqueue().Remove(CheckWarmupTeardown);
	}

	override void EOnInit(IEntity owner)
	{
		if (!GetGame() || !GetGame().InPlayMode() || !Replication.IsServer())
			return;
		GetGame().GetCallqueue().CallLater(AwaitGameModeStart, START_POLL_MS, true);
	}

	protected void AwaitGameModeStart()
	{
		SCR_BaseGameMode gameMode = SCR_BaseGameMode.Cast(GetGame().GetGameMode());
		if (!gameMode || !gameMode.IsRunning())
			return;
		GetGame().GetCallqueue().Remove(AwaitGameModeStart);
		RunValidation();
	}

	protected void RunValidation()
	{
		GetGame().GetCallqueue().CallLater(CheckWarmupTeardown, TEARDOWN_POLL_MS, true);
		CheckSharedRainbowVeilRuntime();
		MS_ScenarioCompiledAuthoring compiled;
		string failureReason;
		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();
		Check(
			MS_ScenarioAssemblyCompiler.Compile(
				world,
				compiled,
				failureReason
			),
			"typed scenario assembly compiles: " + failureReason
		);
		if (!compiled)
		{
			Finish();
			return;
		}

		CheckCompiledArenas(compiled);
		CheckWarmUpAreas(compiled);
		CheckAuthoredPlaylist(compiled);
		CheckAuthoredGarbagePolicy(compiled);
		CheckAuthoredMatchEnvironment(compiled);
		Finish();
	}

	// Checked once per match on reaching LIVE, after the host verified its
	// warm-up disposal. Managed areas retire their originals at startup and the
	// host's cleanup receipt covers the instances it built; an area without
	// content capture leaves its originals standing in every match.
	protected void CheckWarmupTeardown()
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (!state || state.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_LIVE
			|| state.GetMatchSequence() == m_iTeardownCheckedSequence)
			return;
		m_iTeardownCheckedSequence = state.GetMatchSequence();

		BaseWorld world = GetGame().GetWorld();
		array<MS_WarmUpAreaDefEntity> areas = {};
		MS_WarmUpAreaDefEntity.CollectRegisteredAreas(world, areas);
		int placements, survivors, uncaptured;
		foreach (MS_WarmUpAreaDefEntity area : areas)
		{
			MS_ArenaContentSource authored = area.MS_GetAuthoredContent();
			if (!authored)
			{
				uncaptured++;
				continue;
			}
			foreach (MS_ArenaContentSourceEntry entry : authored.m_aEntries)
			{
				placements++;
				IEntity original = world.FindEntityByID(entry.m_SourceId);
				if (!original || original.IsDeleted())
					continue;
				survivors++;
				string prefab;
				if (original.GetPrefabData())
					prefab = original.GetPrefabData().GetPrefabName();
				PrintFormat(
					"MS_WARMUP_TEARDOWN_VALIDATION event=survivor sequence=%1 area=%2 prefab=%3 position=%4",
					m_iTeardownCheckedSequence, area.GetName(), prefab, original.GetOrigin(),
					level: LogLevel.ERROR
				);
			}
		}
		string result = "FAIL";
		LogLevel level = LogLevel.ERROR;
		if (!areas.IsEmpty() && uncaptured == 0 && survivors == 0)
		{
			result = "PASS";
			level = LogLevel.NORMAL;
		}
		PrintFormat(
			"MS_WARMUP_TEARDOWN_VALIDATION event=checked sequence=%1 areas=%2 uncaptured=%3 placements=%4 survivors=%5 result=%6",
			m_iTeardownCheckedSequence, areas.Count(), uncaptured, placements, survivors, result,
			level: level
		);
	}

	// Exercise the consumer's real lookup, not a copy of its implementation.
	// Finding a curtain somewhere in the world is insufficient: prepare and
	// teardown must address the instance owned by the installed shared runtime.
	protected void CheckSharedRainbowVeilRuntime()
	{
		IEntity gameMode = GetGame().GetGameMode();
		RV_RuntimeComponent runtime;
		if (gameMode)
			runtime = RV_RuntimeComponent.Cast(
				gameMode.FindComponent(RV_RuntimeComponent)
			);
		IEntity featureOwner;
		if (runtime)
			featureOwner = runtime.GetRuntimeEntity();
		RV_BoundaryCurtainComponent expected;
		if (featureOwner)
			expected = RV_BoundaryCurtainComponent.Cast(
				featureOwner.FindComponent(RV_BoundaryCurtainComponent)
			);

		MS_ScenarioCurtainLookupValidationProbe probe =
			new MS_ScenarioCurtainLookupValidationProbe();
		RV_BoundaryCurtainComponent actual;
		string failureReason;
		bool resolved = probe.TryResolve(actual, failureReason);
		bool passed = RV_RuntimeEntity.Cast(featureOwner) != null
			&& featureOwner != gameMode && expected && resolved
			&& actual == expected;
		Check(passed, "scenario curtain lookup resolves the shared runtime instance");
		string result = "FAIL";
		if (passed)
			result = "PASS";
		PrintFormat(
			"MS_RV_RUNTIME_VALIDATION event=curtain_lookup result=%1 sharedHost=%2 sharedCurtain=%3 adapterResolved=%4 matches=%5 reason=%6",
			result, featureOwner != null, expected != null,
			resolved, actual != null && actual == expected, failureReason
		);
	}

	protected void CheckAuthoredGarbagePolicy(
		MS_ScenarioCompiledAuthoring compiled)
	{
		string rejectionReason;
		Check(
			compiled.m_Policy
				&& compiled.m_Policy.m_Garbage
				&& compiled.m_Policy.m_Garbage.IsValid(rejectionReason),
			"world configurator publishes one valid native garbage policy: "
				+ rejectionReason
		);
	}

	// Every compiled arena must carry the pieces the host and the mode
	// resolve from ancestry, whichever arenas this world happens to author.
	protected void CheckCompiledArenas(MS_ScenarioCompiledAuthoring compiled)
	{
		if (!compiled.m_Matchups)
			return;

		Check(
			!compiled.m_Matchups.m_aArenas.IsEmpty(),
			"world compiles at least one AL arena"
		);
		foreach (MS_CompiledArenaAuthoring arena :
			compiled.m_Matchups.m_aArenas)
		{
			if (!arena)
				continue;

			string arenaId = arena.GetArenaId();
			Check(
				arena.m_RainbowVeilZone != null,
				arenaId + " compiles its RainbowVeil zone"
			);
			Check(
				!arena.m_aMatchups.IsEmpty(),
				arenaId + " publishes an authored matchup"
			);
			foreach (MS_CompiledMatchupAuthoring matchupAuthoring :
				arena.m_aCompiledMatchups)
			{
				// Each mode sets its own team minimum and whether its bots need a
				// convene or boarding marker.
				MS_MatchupEntity matchup;
				if (matchupAuthoring)
					matchup = matchupAuthoring.m_Matchup;
				Check(
					matchup && matchupAuthoring.m_aTeams.Count()
						>= matchup.GetMinimumTeams(),
					arenaId + " matchups seat their mode's minimum authored teams"
				);
				Check(
					matchup && (!matchup.RequiresBotConvene()
						|| matchupAuthoring.m_BotConveneMarker != null),
					arenaId + " matchups own the bot marker their mode requires"
				);
			}
			Check(
				compiled.m_Arenas.FindArena(arenaId) != null
					&& compiled.m_Arenas.FindBinding(arenaId) != null,
				arenaId + " becomes one selectable MS runtime arena"
			);
		}
	}

	// Warm-up areas are Core world objects; every effective matchup
	// must reference an authored area. When that area has geo markers, each
	// team must map onto a distinct existing one; a markerless area assigns
	// teams automatically. The Core compiler is invoked
	// directly so this validation holds even if a mode's own compile path
	// changes.
	protected void CheckWarmUpAreas(MS_ScenarioCompiledAuthoring compiled)
	{
		array<ref MS_CompiledWorldWarmupArea> coreAreas = {};
		string coreFailure;
		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();
		Check(
			MS_WarmUpAreaCompiler.CompileWorld(world, coreAreas, coreFailure),
			"Core warm-up areas compile: " + coreFailure
		);

		if (!compiled.m_Matchups)
			return;
		foreach (MS_CompiledArenaAuthoring arena :
			compiled.m_Matchups.m_aArenas)
		{
			if (!arena)
				continue;
			string arenaId = arena.GetArenaId();
			foreach (MS_CompiledMatchupAuthoring matchupAuthoring :
				arena.m_aCompiledMatchups)
			{
				if (!matchupAuthoring)
					continue;
				MS_CompiledWorldWarmupArea coreArea = FindCoreWarmUpArea(
					coreAreas,
					matchupAuthoring.m_iWarmupAreaId
				);
				Check(
					coreArea != null,
					arenaId + " matchups stage in an authored Core warm-up area"
				);
				if (!coreArea || coreArea.m_aGeoMarkers.IsEmpty())
					continue;
				array<int> assignedGeoIds = {};
				bool geoAssignmentsValid = true;
				foreach (MS_CompiledMatchupTeamAuthoring team :
					matchupAuthoring.m_aTeams)
				{
					int geoId = team.m_iWarmupAreaTeamGeoId;
					if (geoId <= 0
						|| !coreArea.HasGeoMarkerId(geoId)
						|| assignedGeoIds.Contains(geoId))
					{
						geoAssignmentsValid = false;
						break;
					}
					assignedGeoIds.Insert(geoId);
				}
				Check(
					geoAssignmentsValid,
					arenaId
						+ " teams map onto distinct existing geo markers"
				);
			}
		}
	}

	protected MS_CompiledWorldWarmupArea FindCoreWarmUpArea(
		notnull array<ref MS_CompiledWorldWarmupArea> areas,
		int warmupAreaId)
	{
		foreach (MS_CompiledWorldWarmupArea area : areas)
		{
			if (area && area.m_iWarmupAreaId == warmupAreaId)
				return area;
		}
		return null;
	}

	// Rotation orders may repeat, so the compiled playlist must be sorted by
	// rotation order and then by effective matchup ID, and every compiled
	// entry must carry a distinct matchup ID.
	protected void CheckAuthoredPlaylist(MS_ScenarioCompiledAuthoring compiled)
	{
		Check(
			compiled.m_Playlist.Count()
				== compiled.m_aOrderedEntries.Count(),
			"compiled playlist count matches enabled hierarchy matchups"
		);
		array<string> entryIds = {};
		for (int index = 0; index < compiled.m_aOrderedEntries.Count(); index++)
		{
			MS_ScenarioOrderedPlaylistEntry ordered =
				compiled.m_aOrderedEntries[index];
			MS_PlaylistEntry entry = compiled.m_Playlist.Get(index);
			Check(
				ordered && entry && ordered.m_Entry == entry
					&& (index == 0
						|| FollowsInRotation(
							compiled.m_aOrderedEntries[index - 1],
							ordered
						)),
				string.Format(
					"playlist index %1 follows rotation order then matchup id",
					index
				)
			);
			Check(
				entry && !entryIds.Contains(entry.m_sEntryId),
				string.Format(
					"playlist index %1 carries a unique matchup id",
					index
				)
			);
			if (entry)
				entryIds.Insert(entry.m_sEntryId);
		}
	}

	// Rotation order ascending; equal orders in effective matchup ID order.
	protected bool FollowsInRotation(
		MS_ScenarioOrderedPlaylistEntry previous,
		MS_ScenarioOrderedPlaylistEntry current)
	{
		if (!previous || !previous.m_Entry || !current || !current.m_Entry)
			return false;
		if (previous.m_iOrder != current.m_iOrder)
			return previous.m_iOrder < current.m_iOrder;
		return previous.m_Entry.m_sEntryId.Compare(current.m_Entry.m_sEntryId)
			< 0;
	}

	// Reports the environment every authored rotation entry would run in, so a
	// reviewer can compare the configurator against the sky they observe. This
	// is also the only place an authored weather state can be checked against
	// the states the loaded world actually publishes.
	protected void CheckAuthoredMatchEnvironment(
		MS_ScenarioCompiledAuthoring compiled)
	{
		Check(
			compiled.m_Policy && compiled.m_Policy.m_DefaultEnvironment,
			"world root publishes a global match environment default"
		);
		if (!compiled.m_Policy || !compiled.m_Policy.m_DefaultEnvironment)
			return;

		array<string> availableStates = {};
		CollectWeatherStates(availableStates);
		Check(
			!availableStates.IsEmpty(),
			"loaded world publishes at least one weather state"
		);

		foreach (MS_ScenarioOrderedPlaylistEntry ordered :
			compiled.m_aOrderedEntries)
		{
			if (!ordered || !ordered.m_Entry)
				continue;
			MS_ResolvedMatchEnvironment resolved;
			string rejectionReason;
			bool resolvedOk = MS_MatchEnvironmentResolver.Resolve(
				ordered.m_Entry.m_Environment,
				compiled.m_Policy.m_DefaultEnvironment,
				null,
				resolved,
				rejectionReason
			);
			Check(
				resolvedOk && resolved,
				ordered.m_Entry.m_sArenaId
					+ " resolves an authored match environment: "
					+ rejectionReason
			);
			if (!resolvedOk || !resolved)
				continue;

			MS_ResolvedMatchTime time = resolved.GetTime();
			MS_ResolvedMatchWeather weather = resolved.GetWeather();
			Check(
				time != null && weather != null,
				ordered.m_Entry.m_sArenaId
					+ " resolves both environment axes"
			);
			if (!time || !weather)
				continue;

			if (weather.PinsState())
			{
				Check(
					availableStates.Contains(weather.GetStateId()),
					ordered.m_Entry.m_sArenaId
						+ " pins a weather state this world publishes: "
						+ weather.GetStateId()
				);
			}
		}
	}

	protected void CollectWeatherStates(notnull array<string> outStateIds)
	{
		outStateIds.Clear();
		if (!GetGame())
			return;
		ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
		if (!world)
			return;
		TimeAndWeatherManagerEntity manager = world.GetTimeAndWeatherManager();
		if (!manager)
			return;

		array<ref WeatherState> states = {};
		manager.GetWeatherStatesList(states);
		foreach (WeatherState state : states)
		{
			if (state)
				outStateIds.Insert(state.GetStateName());
		}
	}

	protected void Check(bool condition, string caseName)
	{
		if (condition)
		{
			m_iPassed++;
			return;
		}
		m_iFailed++;
		PrintFormat(
			"MS_AUTHORING_LIVE case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}

	protected void Finish()
	{
		LogLevel level = LogLevel.NORMAL;
		if (m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"MS_AUTHORING_LIVE event=complete passed=%1 failed=%2",
			m_iPassed,
			m_iFailed,
			level: level
		);
	}
}

// Records every placement authored under the area, whether or not its content
// capture is enabled. Each entry keeps the original entity's ID.
modded class MS_WarmUpAreaDefEntity
{
	protected ref MS_ArenaContentSource m_AuthoredContent;

	void MS_WarmUpAreaDefEntity(IEntitySource src, IEntity parent)
	{
		if (GetWorld() && !GetWorld().IsEditMode())
			m_AuthoredContent = MS_ArenaContentSource.Capture(src, GetWorld());
	}

	MS_ArenaContentSource MS_GetAuthoredContent()
	{
		return m_AuthoredContent;
	}
}

// Exposes only the protected read-only lookup. Never starts a second mode,
// binds a match root, selects a zone or stops the active curtain.
class MS_ScenarioCurtainLookupValidationProbe :
	MS_ScenarioGameplayEnvironment
{
	bool TryResolve(
		out RV_BoundaryCurtainComponent curtain,
		out string failureReason)
	{
		bool resolved = ResolveBoundaryCurtain(failureReason);
		curtain = m_BoundaryCurtain;
		return resolved;
	}
}
