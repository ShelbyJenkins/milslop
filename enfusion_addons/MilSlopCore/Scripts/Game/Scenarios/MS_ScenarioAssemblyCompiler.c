// Compiles the concrete scenario MS world hierarchy into Core runtime contracts.
// Core compiles shared arenas and matchups, discovered by type
// anywhere in the world; no assembly arena list exists.

class MS_ScenarioOrderedPlaylistEntry
{
	int m_iOrder;
	ref MS_PlaylistEntry m_Entry;
	MS_MatchupEntity m_Source;
	int m_iTimeLimitSeconds;
}

class MS_ScenarioCompiledAuthoring
{
	string m_sWorldId;
	int m_iMaximumPlayers;
	ref MS_HostPolicy m_Policy;
	ref MS_Playlist m_Playlist;
	MS_ScenarioWorldRootEntity m_Root;
	// One factory per game mode that a matchup in this world plays or needs.
	ref array<ref MS_AuthoredModeFactory> m_aModes = {};
	ref MS_ArenaCatalog m_Arenas;
	ref MS_CompiledMatchupCatalog m_Matchups;
	ref array<ref MS_ScenarioOrderedPlaylistEntry> m_aOrderedEntries = {};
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
		int rotationOrder,
		out MS_PlaylistEntry entry,
		out string rejectionReason)
	{
		entry = null;
		rejectionReason = "";
		if (worldId.IsEmpty() || modeId.IsEmpty() || arenaId.IsEmpty()
			|| rulesetId.IsEmpty() || rotationOrder < 0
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
		if (!ResolveMaximumPlayers(root, compiled.m_iMaximumPlayers, rejectionReason))
		{
			compiled = null;
			return false;
		}
		compiled.m_Policy = root.CreateHostPolicy();
		compiled.m_Playlist = new MS_Playlist();
		compiled.m_Arenas = new MS_ArenaCatalog();
		if (!MS_MatchupCompiler.CompileWorld(
			world,
			compiled.m_Matchups,
			rejectionReason))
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
		foreach (MS_ScenarioOrderedPlaylistEntry ordered : compiled.m_aOrderedEntries)
		{
			MS_AuthoredModeFactory mode = MS_AuthoredModeFactory.Cast(ordered.m_Entry.m_Mode);
			ordered.m_iTimeLimitSeconds = mode.ResolveTimeLimitSeconds(ordered.m_Source);
			if (ordered.m_iTimeLimitSeconds <= 0)
			{
				reason = "invalid_match_time_limit:" + ordered.m_Entry.m_sEntryId;
				return false;
			}
		}
		return true;
	}

	// Validation-only process capacity override for performance and load
	// fixtures. Replacing the world-authored maximum here, before any
	// derivation, keeps per-team capacity, mode policy validation, mode
	// registration, and playlist ranges on one consistent value. Production
	// servers must never set the flag; an active override logs a
	// checkpoint so an accidental one is visible, and an invalid one
	// stops the server.
	protected static bool ResolveMaximumPlayers(MS_WorldRootEntity root, out int maximumPlayers, out string rejectionReason)
	{
		rejectionReason = "";
		maximumPlayers = root.GetMaximumPlayers();
		string overrideValue;
		if (!System.GetCLIParam("msMaxPlayersOverride", overrideValue))
			return true;

		int requested = overrideValue.ToInt();
		if (requested < 1 || requested > 128
			|| requested.ToString() != overrideValue)
		{
			rejectionReason = "-msMaxPlayersOverride must be an integer from 1 to 128, not '" + overrideValue + "'";
			return false;
		}

		PrintFormat(
			"MS_ASSEMBLY event=capacity_override authored=%1 override=%2",
			maximumPlayers,
			requested
		);
		maximumPlayers = requested;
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
			arena.m_iMinimumPlayers = compiledArena.GetMinimumPlayers();
			arena.m_iMaximumPlayers = compiled.m_iMaximumPlayers;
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
					matchup.GetRotationOrder(),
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
				entry.m_iMinimumPlayers = matchup.GetMinimumPlayers();
				entry.m_iMaximumPlayers = compiled.m_iMaximumPlayers;
				entry.m_iCooldownMatches = matchup.GetCooldownMatches();
				entry.m_fWeight = matchup.GetWeight();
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
				if (!HasCompatiblePlayerRange(entry, arena))
				{
					rejectionReason = string.Format(
						"unsupported_arena_player_range:%1:%2",
						compiledArena.GetArenaId(),
						matchupId
					);
					return false;
				}

				MS_ScenarioOrderedPlaylistEntry ordered =
					new MS_ScenarioOrderedPlaylistEntry();
				ordered.m_iOrder = matchup.GetRotationOrder();
				ordered.m_Entry = entry;
				ordered.m_Source = matchup;
				InsertOrdered(compiled.m_aOrderedEntries, ordered);
			}
		}

		foreach (MS_ScenarioOrderedPlaylistEntry orderedEntry :
			compiled.m_aOrderedEntries)
		{
			compiled.m_Playlist.Add(orderedEntry.m_Entry);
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
		if (!MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistWeatherOverride(
			matchup.GetWeatherOverride(),
			matchup.GetWeatherStateId(),
			weather,
			rejectionReason,
			matchup.GetWeatherPeriods(),
			matchup.GetWeatherCandidates()))
		{
			return false;
		}

		weather.m_rConfig = matchup.GetWeatherConfig();
		weather.m_iWindDirection = matchup.GetWeatherWindDirection();
		spec = MS_MatchEnvironmentSpec.Create(time, weather);
		spec.m_Sea = matchup.GetSea();
		array<MS_RiverCurrentOverrideEntity> riverRules = {};
		array<NS_RiverCurrentComponent> riverControllers = {};
		if (!MS_RiverCurrentOverrides.Resolve(matchup, riverRules, riverControllers, rejectionReason))
			return false;
		return spec.IsValid(rejectionReason);
	}

	static bool HasCompatiblePlayerRange(MS_PlaylistEntry entry, MS_ArenaDefinition arena)
	{
		if (!entry || !arena)
			return false;

		int minimumPlayers = Math.Max(arena.m_iMinimumPlayers, entry.m_iMinimumPlayers);
		int maximumPlayers = arena.m_iMaximumPlayers;
		if (entry.m_iMaximumPlayers > 0
			&& entry.m_iMaximumPlayers < maximumPlayers)
		{
			maximumPlayers = entry.m_iMaximumPlayers;
		}

		return minimumPlayers <= maximumPlayers;
	}

	static void InsertOrdered(
		notnull array<ref MS_ScenarioOrderedPlaylistEntry> entries,
		MS_ScenarioOrderedPlaylistEntry candidate)
	{
		for (int index = 0; index < entries.Count(); index++)
		{
			if (PrecedesInRotation(candidate, entries[index]))
			{
				entries.InsertAt(candidate, index);
				return;
			}
		}
		entries.Insert(candidate);
	}

	// Rotation order first. Orders may repeat, so equal orders fall back to
	// the effective matchup ID: the playlist is then the same whatever order
	// the world discovered the matchups in.
	static bool PrecedesInRotation(
		MS_ScenarioOrderedPlaylistEntry first,
		MS_ScenarioOrderedPlaylistEntry second)
	{
		if (first.m_iOrder != second.m_iOrder)
			return first.m_iOrder < second.m_iOrder;
		return first.m_Entry.m_sEntryId.Compare(second.m_Entry.m_sEntryId) < 0;
	}
}
