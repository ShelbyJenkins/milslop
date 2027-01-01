// Compiles the concrete scenario MS world hierarchy into Core runtime contracts.
// Core compiles shared arenas and matchups, discovered by type
// anywhere in the world; no assembly arena list exists.

class MS_ScenarioCompiledAuthoring
{
	string m_sWorldId;
	int m_iMaximumPlayers;
	ref map<string, ref MS_MatchupSettings> m_mSettings = new map<string, ref MS_MatchupSettings>();
	ref MS_HostPolicy m_Policy;
	ref MS_Playlist m_Playlist;
	MS_ScenarioWorldRootEntity m_Root;
	// One factory per game mode that a matchup in this world plays or needs.
	ref array<ref MS_AuthoredModeFactory> m_aModes = {};
	ref MS_ArenaCatalog m_Arenas;
	ref MS_CompiledMatchupCatalog m_Matchups;
	// Every managed warmup area is validated before originals are retired,
	// including unused or disabled areas that can overlap a combat arena.
	ref array<MS_WarmUpAreaDefEntity> m_aManagedWarmupAreas = {};
	ref map<int, ref MS_ArenaContentDefinition> m_mWarmupContent = new map<int, ref MS_ArenaContentDefinition>();
	ref map<string, ref MS_ArenaContentDefinition> m_mArenaContent = new map<string, ref MS_ArenaContentDefinition>();

	// The world's factory of the candidate's type, adding the candidate when it is the first.
	MS_AuthoredModeFactory ShareMode(MS_AuthoredModeFactory candidate)
	{
		foreach (MS_AuthoredModeFactory mode : m_aModes)
		{
			if (mode.Type() == candidate.Type()) return mode;
		}
		m_aModes.Insert(candidate);
		return candidate;
	}

	MS_AuthoredModeFactory ModeOf(MS_MatchupEntity matchup) { return ShareMode(matchup.CreateModeFactory()); }
}

class MS_ScenarioAssemblyCompiler
{
	// The playlist entry Core rotates to is the matchup: its entry ID is the
	// effective matchup ID, explicit or derived by the shared compiler.
	static bool CompilePlaylistIdentity(
		string worldId,
		string modeId,
		string arenaId,
		string rulesetId,
		string matchupId,
		out MS_PlaylistEntry entry,
		out string rejectionReason)
	{
		entry = null;
		rejectionReason = "";
		if (worldId.IsEmpty() || modeId.IsEmpty() || arenaId.IsEmpty()
			|| rulesetId.IsEmpty()
			|| !MS_AuthoringContractCompiler.IsValidMatchupId(matchupId))
		{
			rejectionReason = "playlist hierarchy identity is incomplete";
			return false;
		}

		entry = new MS_PlaylistEntry();
		entry.m_sEntryId = matchupId;
		entry.m_sWorldId = worldId;
		entry.m_sArenaId = arenaId;
		entry.m_sModeId = modeId;
		entry.m_sRulesetId = rulesetId;
		return entry.IsValid(rejectionReason);
	}

	static bool Compile(
		BaseWorld world,
		out MS_ScenarioCompiledAuthoring compiled,
		out string rejectionReason)
	{
		compiled = null;
		rejectionReason = "";
		array<MS_WorldRootEntity> roots = {};
		MS_WorldRootEntity.CollectRegisteredRoots(world, roots);
		if (roots.Count() != 1)
		{
			rejectionReason = string.Format(
				"expected_one_ms_world_root:%1",
				roots.Count()
			);
			return false;
		}

		MS_ScenarioWorldRootEntity root =
			MS_ScenarioWorldRootEntity.Cast(roots[0]);
		if (!root)
		{
			rejectionReason = "ms_world_root_is_not_scenario_root";
			return false;
		}
		if (!root.IsValid(rejectionReason))
			return false;

		if (!root.IsScenarioConfigurationValid(rejectionReason))
			return false;

		compiled = new MS_ScenarioCompiledAuthoring();
		compiled.m_Root = root;
		compiled.m_sWorldId = root.GetWorldId();
		compiled.m_iMaximumPlayers = root.GetMaximumPlayers();
		compiled.m_Policy = root.CreateHostPolicy();
		compiled.m_Playlist = new MS_Playlist();
		compiled.m_Arenas = new MS_ArenaCatalog();
		if (!MS_MatchupCompiler.CompileWorld(
			world,
			compiled.m_Matchups,
			rejectionReason, compiled))
		{
			compiled = null;
			return false;
		}
		if (!AddModes(compiled, rejectionReason)
			|| !CompileWarmupContent(world, compiled, rejectionReason)
			|| !CompileArenas(compiled, rejectionReason))
		{
			compiled = null;
			return false;
		}
		if (compiled.m_aModes.IsEmpty())
		{
			rejectionReason = "no_enabled_game_modes";
			compiled = null;
			return false;
		}
		if (!compiled.m_Policy || !compiled.m_Policy.IsValid(rejectionReason)
			|| !compiled.m_Playlist.IsValid(rejectionReason))
		{
			compiled = null;
			return false;
		}
		return true;
	}

	static bool ConfigureModes(MS_ScenarioCompiledAuthoring compiled, out string reason)
	{
		reason = "";
		foreach (MS_AuthoredModeFactory factory : compiled.m_aModes)
		{
			if (!factory.ConfigureRuntime(compiled, reason))
				return false;
		}
		return ResolveModeTimeLimits(compiled, reason);
	}

	// Shared by startup and the editor.
	static bool ResolveModeTimeLimits(MS_ScenarioCompiledAuthoring compiled, out string reason)
	{
		reason = "";
		foreach (MS_PlaylistEntry entry : compiled.m_Playlist.GetEntries())
		{
			MS_AuthoredModeFactory mode = MS_AuthoredModeFactory.Cast(entry.m_Mode);
			entry.m_iTimeLimitSeconds = mode.ResolveTimeLimitSeconds(entry.m_Source);
			if (entry.m_iTimeLimitSeconds <= 0)
			{
				reason = "invalid_match_time_limit:" + entry.m_sEntryId;
				return false;
			}
		}
		return true;
	}

	// A matchup's type is its game mode. Each mode checks its own matchups.
	protected static bool AddModes(MS_ScenarioCompiledAuthoring compiled, out string rejectionReason)
	{
		rejectionReason = "";
		foreach (MS_CompiledArenaAuthoring arena : compiled.m_Matchups.m_aArenas)
		{
			foreach (MS_CompiledMatchupAuthoring entry : arena.m_aCompiledMatchups)
			{
				if (!compiled.ModeOf(entry.m_Matchup).AddMatchup(compiled, arena, entry, rejectionReason))
					return false;
			}
		}
		return true;
	}

	protected static bool CompileArenas(
		MS_ScenarioCompiledAuthoring compiled,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!compiled || !compiled.m_Matchups)
		{
			rejectionReason = "compiled_authoring_missing";
			return false;
		}
		foreach (MS_CompiledArenaAuthoring compiledArena :
			compiled.m_Matchups.m_aArenas)
		{
			if (!compiledArena || !compiledArena.m_Arena)
			{
				rejectionReason = "compiled_arena_incomplete";
				return false;
			}
			MS_ArenaDefinition arena = new MS_ArenaDefinition();
			arena.m_sArenaId = compiledArena.GetArenaId();
			arena.m_sWorldId = compiled.m_sWorldId;
			arena.m_sDisplayName = compiledArena.GetDisplayName();
			foreach (MS_CompiledMatchupAuthoring supported : compiledArena.m_aCompiledMatchups)
			{
				IEntity overrideHost = null;
				if (RV_SettingsComponent.HasAny(supported.m_Matchup))
					overrideHost = supported.m_Matchup;
				if (!compiledArena.m_RainbowVeilZone.m_Configuration.ValidateCurtainForOverride(
					compiledArena.m_RainbowVeilZone.m_Veil, overrideHost, rejectionReason))
				{
					rejectionReason = string.Format("invalid_arena_boundary:%1:%2:%3", compiledArena.GetArenaId(),
						supported.m_sMatchupId, rejectionReason);
					return false;
				}
			}
			MS_ArenaContentDefinition content = new MS_ArenaContentDefinition();
			if (!content.AppendAuthoredGroups(compiledArena.m_Arena, rejectionReason))
				return false;
			if (!compiledArena.m_Arena.MS_AppendAutoContent(content, rejectionReason))
				return false;
			if (!content.LinkSpawnSurfaces(compiledArena, rejectionReason))
				return false;
			compiled.m_mArenaContent.Set(arena.m_sArenaId, content);
			if (!compiled.m_Arenas.Register(
				arena,
				new MS_ScenarioArenaBinding(
					compiled.m_sWorldId,
					compiledArena.GetArenaId(),
					content,
					compiled.m_mWarmupContent
				),
				rejectionReason))
			{
				return false;
			}

			foreach (MS_CompiledMatchupAuthoring compiledMatchup :
				compiledArena.m_aCompiledMatchups)
			{
				if (!compiledMatchup || !compiledMatchup.m_Matchup
					|| compiledMatchup.m_sMatchupId.IsEmpty())
				{
					rejectionReason = "compiled_matchup_missing";
					return false;
				}
				MS_MatchupEntity matchup = compiledMatchup.m_Matchup;
				// The effective ID is the playlist identity the host hands
				// back at activation, so it must resolve to this same matchup.
				string matchupId = compiledMatchup.m_sMatchupId;
				if (compiledArena.FindCompiledMatchupById(matchupId)
					!= compiledMatchup)
				{
					rejectionReason = string.Format(
						"compiled_matchup_id_ambiguous:%1",
						matchupId
					);
					return false;
				}

				MS_PlaylistEntry entry;
				if (!CompilePlaylistIdentity(
					compiled.m_sWorldId,
					matchup.GetModeId(),
					compiledArena.GetArenaId(),
					matchup.GetRulesetId(),
					matchupId,
					entry,
					rejectionReason
				))
				{
					return false;
				}
				array<int> teamHardLimits = {};
				string capacityRejection;
				if (!compiledMatchup.DeriveTeamHardLimits(
					compiled.m_iMaximumPlayers, teamHardLimits, capacityRejection))
				{
					rejectionReason = string.Format(
						"matchup_capacity_invalid:%1:%2",
						matchupId,
						capacityRejection
					);
					return false;
				}
				entry.m_Mode = compiled.ModeOf(matchup);
				MS_MatchupSettings settings = compiled.m_mSettings.Get(matchupId);
				entry.m_iMinimumPlayers = settings.m_iMinimumPlayers;
				entry.m_iMaximumPlayers = compiled.m_iMaximumPlayers;
				entry.m_fWeight = settings.m_fWeight;
				entry.m_rStartMessageLayout = matchup.GetStartMessageLayout();
				entry.m_sLoadingScreenLocation = matchup.GetLoadingScreenLocation();
				MS_MatchEnvironmentSpec matchupEnvironment;
				string environmentRejection;
				if (!CompileMatchupEnvironment(
					matchup,
					matchupEnvironment,
					environmentRejection
				))
				{
					rejectionReason = string.Format(
						"invalid_arena_match_environment:%1:%2:%3",
						compiledArena.GetArenaId(),
						matchupId,
						environmentRejection
					);
					return false;
				}
				entry.m_Environment = matchupEnvironment;
				if (!entry.IsValid(rejectionReason))
					return false;
				entry.m_Source = matchup;
				entry.m_sMenuLabel = compiledArena.GetDisplayName() + "   /   " + matchup.GetModeDisplayName(compiledMatchup.m_aTeams.Count());
				compiled.m_Playlist.Add(entry);
			}
		}
		if (compiled.m_Playlist.Count() == 0)
		{
			rejectionReason = "compiled_playlist_empty";
			return false;
		}
		return true;
	}

	protected static bool CompileWarmupContent(BaseWorld world, MS_ScenarioCompiledAuthoring compiled, out string failureReason)
	{
		failureReason = "";
		array<MS_WarmUpAreaDefEntity> areas = {};
		MS_WarmUpAreaDefEntity.CollectRegisteredAreas(world, areas);
		foreach (MS_WarmUpAreaDefEntity area : areas)
		{
			MS_ArenaAutoContentComponent settings = area.GetAutoContentSettings();
			if (!area.IsAuthoringEnabled() && (!settings || !settings.IsEnabled()))
				continue;
			int areaId = area.GetWarmupAreaId();
			if (areaId <= 0 || compiled.m_mWarmupContent.Contains(areaId))
			{
				failureReason = "managed warmup area needs a unique positive id: " + area.GetName();
				return false;
			}
			MS_ArenaContentDefinition content = new MS_ArenaContentDefinition();
			if (!content.AppendAuthoredGroups(area, failureReason)
				|| !area.AppendAutoContent(content, failureReason))
			{
				failureReason = "warmup area " + areaId.ToString() + ": " + failureReason;
				return false;
			}
			compiled.m_mWarmupContent.Set(areaId, content);
			compiled.m_aManagedWarmupAreas.Insert(area);
		}
		return true;
	}

	// Each axis compiles independently, so a matchup may pin weather while it
	// still inherits the world's time of day.
	static bool CompileMatchupEnvironment(
		MS_MatchupEntity matchup,
		out MS_MatchEnvironmentSpec spec,
		out string rejectionReason)
	{
		spec = null;
		rejectionReason = "";
		if (!matchup)
		{
			rejectionReason = "authored matchup is missing";
			return false;
		}

		MS_MatchTimeSpec time;
		if (!MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
			matchup.GetTimeOverride(),
			matchup.GetFixedTime(),
			matchup.GetRandomEarliestStart(),
			matchup.GetRandomLatestStart(),
			time,
			rejectionReason))
		{
			return false;
		}

		time.m_eDateBehavior = matchup.GetDateOverride();
		time.m_iMonth = matchup.GetTimeMonth();
		time.m_iDay = matchup.GetTimeDay();
		time.m_bOverrideTimeScale = matchup.HasTimeScaleOverride();
		time.m_fTimeScale = matchup.GetTimeScale();
		if (!time.IsValid(rejectionReason))
			return false;

		MS_MatchWeatherSpec weather;
		if (!matchup.CompileWeather(weather, rejectionReason))
			return false;

		spec = MS_MatchEnvironmentSpec.Create(time, weather);
		spec.m_Sea = matchup.GetSea();
		array<MS_RiverCurrentOverrideEntity> riverRules = {};
		array<NS_RiverCurrentComponent> riverControllers = {};
		if (!MS_RiverCurrentOverrides.Resolve(matchup, riverRules, riverControllers, rejectionReason))
			return false;
		return spec.IsValid(rejectionReason);
	}
}
