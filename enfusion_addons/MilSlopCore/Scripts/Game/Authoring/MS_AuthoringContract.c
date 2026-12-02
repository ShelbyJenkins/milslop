// Pure ownership/validation contract shared by loaded-world Mil Slop compilation and
// world-free regression tests. Ownership is ancestry: every node belongs to
// the nearest ancestor of the owning kind, and the plain entities between them
// are transparent (they never become nodes). Labels are retained only so tests
// can prove that changing them has no semantic effect; they surface solely in
// failure codes for nodes that have no identity of their own.

enum MS_EAuthoringContractNodeKind
{
	GENERIC,
	MODE_ROOT,
	ARENA,
	BOT_CONVENE,
	MATCHUP,
	TEAM,
	TEAM_SPAWN_ZONE,
	NO_SPAWN_ZONE,
	RANDOM_SPAWN_FILTER,
	BOT_BOARD_VEHICLE
}

class MS_AuthoringContractNode
{
	MS_EAuthoringContractNodeKind m_eKind;
	int m_iParentIndex = -1;
	// A disabled node makes its whole subtree inert.
	bool m_bEnabled = true;
	bool m_bGeometryValid = true;
	string m_sGeometryFailure;
	// TEAM_SPAWN_ZONE, NO_SPAWN_ZONE: the entity's prefab chain ships
	// outline points, so the loaded outline is not the drawn one. See
	// MS_ShapePrefabAudit.
	bool m_bInheritsPrefabPoints;
	// ARENA: placed as a prefab instance. See MS_AreaPrefabGuard.
	bool m_bPrefabInstance;
	// ARENA: the Zone ID of the RV configuration on the arena entity, whether
	// that configuration exists, and whether display name and minimum players
	// are usable.
	string m_sCanonicalArenaId;
	bool m_bArenaConfigurationPresent = true;
	bool m_bMetadataValid = true;
	// MATCHUP payload. m_sMatchupId is the explicit id; blank derives
	// <zoneId>-<rulesetId> at compile time.
	string m_sMatchupId;
	string m_sRulesetId;
	bool m_bMatchupValuesValid = true;
	string m_sMatchupFailure;
	int m_iMinimumTeams = 1;
	int m_iMaximumTeams = 256;
	bool m_bRulesetRequiresBotConvene;
	int m_iRotationOrder;
	// The Core warm-up area this matchup stages in.
	int m_iWarmupAreaId;
	// TEAM payload: whether the referenced reusable team prefab resolved to a
	// non-empty key (carried in m_sTeamKey), the Core geo marker (by id,
	// within the matchup's warm-up area) the team is assigned to, its
	// population policy and its spawn policy. Capacity fallback also determines
	// whether the arena needs bounds for an overall random spawn search.
	string m_sTeamKey;
	bool m_bTeamReferenceValid = true;
	int m_iWarmupAreaTeamGeoId;
	float m_fPlayerRatio;
	int m_iReplacementBotCount;
	int m_iBotBackfillLimit;
	bool m_bPopulationValuesValid = true;
	bool m_bRandomSpawnInArena;
	int m_eSpawnCapacityBehavior;
	// TEAM_SPAWN_ZONE: ordinary respawns must have an eligible region.
	bool m_bRespawnEligible = true;
	// TEAM_SPAWN_ZONE: whether bots and players may spawn here. A team needs an
	// enabled ordinary-respawn zone open to players, and one open to bots if
	// it fields them.
	bool m_bAllowsBotSpawns = true;
	bool m_bAllowsPlayerSpawns = true;
	// RANDOM_SPAWN_FILTER: sound-map minimums for the enclosing random team.
	float m_fMinimumForest;
	float m_fMinimumCity;
	string m_sEditorLabel;
	IEntity m_Entity;
}

class MS_CompiledMatchupTeam
{
	int m_iTeamNodeIndex = -1;
	string m_sTeamKey;
	int m_iWarmupAreaTeamGeoId;
	float m_fPlayerRatio;
	int m_iReplacementBotCount;
	int m_iBotBackfillLimit;
	bool m_bRandomSpawnInArena;
	int m_eSpawnCapacityBehavior;
	float m_fRandomSpawnMinimumForest;
	float m_fRandomSpawnMinimumCity;
	ref array<int> m_aSpawnZoneNodeIndices = {};
}

// One effective matchup with its authored team set, in authored order.
class MS_CompiledMatchup
{
	int m_iMatchupNodeIndex = -1;
	// The explicit id, or <zoneId>-<rulesetId> when the author left it blank.
	string m_sMatchupId;
	int m_iWarmupAreaIndex = -1;
	// The enabled bot convene marker beneath this matchup, when its ruleset
	// wants one. Markers are matchup-owned so two rulesets in one arena can
	// fight around different points.
	int m_iBotConveneNodeIndex = -1;
	int m_iBotBoardVehicleNodeIndex = -1;
	ref array<ref MS_CompiledMatchupTeam> m_aTeams = {};
	ref array<int> m_aNoSpawnNodeIndices = {};

	MS_CompiledMatchupTeam FindTeamByKey(string teamKey)
	{
		foreach (MS_CompiledMatchupTeam team : m_aTeams)
		{
			if (team && team.m_sTeamKey == teamKey)
				return team;
		}
		return null;
	}
}

// One Core-authored warm-up area, copied into this contract as pure data. Its
// geo marker set is its own, so two areas may support different team counts,
// and an area with no markers is teamless.
class MS_CompiledWarmupArea
{
	int m_iWarmupAreaId;
	ref array<int> m_aGeoMarkerIds = {};

	bool HasGeoMarkerId(int geoId)
	{
		return m_aGeoMarkerIds.Contains(geoId);
	}
}

// Core warm-up areas as seen by the pure contract compiler: id plus the geo
// marker id set. The loaded-world compiler copies these from the compiled
// MilSlopCore areas; tests author them directly.
class MS_WarmupAreaInput
{
	int m_iWarmupAreaId;
	ref array<int> m_aGeoMarkerIds = {};
}

// One used arena: an arena with at least one effective matchup.
class MS_CompiledAuthoringContractArena
{
	int m_iArenaNodeIndex = -1;
	ref array<int> m_aMatchupNodeIndices = {};
	// Parallel to m_aMatchupNodeIndices.
	ref array<ref MS_CompiledMatchup> m_aMatchups = {};

	// Disabled authoring must not impose unused arena-wide spawn bounds.
	bool RequiresArenaSpawnBounds()
	{
		foreach (MS_CompiledMatchup matchup : m_aMatchups)
		{
			foreach (MS_CompiledMatchupTeam team : matchup.m_aTeams)
			{
				if (team.m_bRandomSpawnInArena
					|| team.m_eSpawnCapacityBehavior == VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM)
					return true;
			}
		}
		return false;
	}

	MS_CompiledMatchup FindMatchupById(string matchupId)
	{
		foreach (MS_CompiledMatchup matchup : m_aMatchups)
		{
			if (matchup && matchup.m_sMatchupId == matchupId)
				return matchup;
		}
		return null;
	}
}

class MS_CompiledAuthoringContract
{
	int m_iModeRootNodeIndex = -1;
	// Every Core warm-up area, in declaration order. Worlds without warm-up
	// staging compile an empty list; every effective matchup must then fail to
	// resolve its required area.
	ref array<ref MS_CompiledWarmupArea> m_aWarmupAreas = {};
	// Used arenas in node order. Unused arenas are inert and absent.
	ref array<ref MS_CompiledAuthoringContractArena> m_aArenas = {};

	int FindWarmupAreaIndexById(int warmupAreaId)
	{
		for (int index = 0; index < m_aWarmupAreas.Count(); index++)
		{
			if (m_aWarmupAreas[index]
				&& m_aWarmupAreas[index].m_iWarmupAreaId == warmupAreaId)
			{
				return index;
			}
		}
		return -1;
	}

	MS_CompiledAuthoringContractArena FindArenaByNodeIndex(
		int nodeIndex)
	{
		foreach (MS_CompiledAuthoringContractArena arena : m_aArenas)
		{
			if (arena && arena.m_iArenaNodeIndex == nodeIndex)
				return arena;
		}
		return null;
	}
}

class MS_AuthoringContractCompiler
{
	// Replicated selection keys carry matchup ids; keep them short.
	static const int MATCHUP_ID_MAX_LENGTH = 96;

	// Matchup ids share the zone id alphabet: lowercase ASCII letters and
	// digits, with dashes or underscores after the first character.
	static bool IsValidMatchupId(string matchupId)
	{
		if (matchupId.IsEmpty()
			|| matchupId.Length() > MATCHUP_ID_MAX_LENGTH)
		{
			return false;
		}
		return RV_AuthoringContractCompiler.IsCanonicalZoneId(matchupId);
	}

	static string BuildDerivedMatchupId(string zoneId, string rulesetId)
	{
		return zoneId + "-" + rulesetId;
	}

	// A blank authored id means "this arena's only matchup of this ruleset";
	// an explicit id exists to run one ruleset twice in one arena.
	static string ResolveEffectiveMatchupId(
		string explicitMatchupId,
		string zoneId,
		string rulesetId)
	{
		if (!explicitMatchupId.IsEmpty())
			return explicitMatchupId;
		return BuildDerivedMatchupId(zoneId, rulesetId);
	}

	static bool Compile(
		notnull array<ref MS_AuthoringContractNode> nodes,
		notnull array<ref MS_WarmupAreaInput> warmupAreas,
		out MS_CompiledAuthoringContract compiled,
		out string failureReason)
	{
		compiled = null;
		failureReason = "";
		if (!ValidateParentGraph(nodes, failureReason))
			return false;

		compiled = new MS_CompiledAuthoringContract();
		if (!CompileModeRoot(nodes, compiled, failureReason)
			|| !CompileWarmupInputs(warmupAreas, compiled, failureReason)
			|| !CompileArenas(nodes, compiled, failureReason))
		{
			compiled = null;
			return false;
		}
		return true;
	}

	// Exactly one enabled mode root anywhere; where it sits is irrelevant.
	protected static bool CompileModeRoot(
		notnull array<ref MS_AuthoringContractNode> nodes,
		MS_CompiledAuthoringContract compiled,
		out string failureReason)
	{
		failureReason = "";
		int modeRootCount;
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (node.m_eKind != MS_EAuthoringContractNodeKind.MODE_ROOT
				|| !IsEnabledBranch(nodes, index))
			{
				continue;
			}
			modeRootCount++;
			compiled.m_iModeRootNodeIndex = index;
		}
		if (modeRootCount != 1)
		{
			failureReason = string.Format(
				"expected_one_mode_root:%1",
				modeRootCount
			);
			return false;
		}
		return true;
	}

	// Core owns warm-up area structure and validates it before this contract
	// runs; the copied inputs are still re-checked defensively so a test or a
	// broken adapter cannot smuggle in an invalid set.
	protected static bool CompileWarmupInputs(
		notnull array<ref MS_WarmupAreaInput> warmupAreas,
		MS_CompiledAuthoringContract compiled,
		out string failureReason)
	{
		failureReason = "";
		string idDetail;
		array<int> areaIds = {};
		foreach (MS_WarmupAreaInput input : warmupAreas)
		{
			if (!input)
			{
				failureReason = "warmup_area_input_invalid";
				return false;
			}
			areaIds.Insert(input.m_iWarmupAreaId);
		}
		if (!MS_WarmUpAreaCompiler.ValidateIdSet(areaIds, idDetail))
		{
			failureReason = string.Format(
				"warmup_area_input_invalid:%1",
				idDetail
			);
			return false;
		}

		foreach (MS_WarmupAreaInput areaInput : warmupAreas)
		{
			if (!MS_WarmUpAreaCompiler.ValidateIdSet(
				areaInput.m_aGeoMarkerIds,
				idDetail
			))
			{
				failureReason = string.Format(
					"warmup_area_input_invalid:%1:%2",
					areaInput.m_iWarmupAreaId,
					idDetail
				);
				return false;
			}
			MS_CompiledWarmupArea area = new MS_CompiledWarmupArea();
			area.m_iWarmupAreaId = areaInput.m_iWarmupAreaId;
			foreach (int geoId : areaInput.m_aGeoMarkerIds)
				area.m_aGeoMarkerIds.Insert(geoId);
			compiled.m_aWarmupAreas.Insert(area);
		}
		return true;
	}

	protected static bool CompileArenas(
		notnull array<ref MS_AuthoringContractNode> nodes,
		MS_CompiledAuthoringContract compiled,
		out string failureReason)
	{
		failureReason = "";
		// Nesting is malformed for every arena, used or not: an inert starter
		// must not hide a second arena that becomes semantic once it is used.
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (node.m_eKind != MS_EAuthoringContractNodeKind.ARENA)
				continue;
			if (FindNearestAncestorOfKind(
				nodes,
				node.m_iParentIndex,
				MS_EAuthoringContractNodeKind.ARENA
			) != -1)
			{
				failureReason = string.Format(
					"nested_arena_root:%1",
					DescribeArena(node)
				);
				return false;
			}
		}

		// Validate the placement of every enabled matchup.
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (node.m_eKind != MS_EAuthoringContractNodeKind.MATCHUP
				|| !IsEnabledBranch(nodes, index))
			{
				continue;
			}
			int arenaIndex = FindNearestAncestorOfKind(
				nodes,
				node.m_iParentIndex,
				MS_EAuthoringContractNodeKind.ARENA
			);
			if (arenaIndex == -1)
			{
				failureReason = string.Format(
					"orphan_matchup:%1",
					DescribeMatchup(node)
				);
				return false;
			}
			if (FindNearestAncestorOfKind(
				nodes,
				node.m_iParentIndex,
				MS_EAuthoringContractNodeKind.MATCHUP
			) != -1)
			{
				failureReason = string.Format(
					"nested_matchup:%1",
					ResolveEffectiveMatchupId(
						node.m_sMatchupId,
						nodes[arenaIndex].m_sCanonicalArenaId,
						node.m_sRulesetId
					)
				);
				return false;
			}
		}
		// An arena is used when at least one of its matchups is effective.
		// Unused arenas are inert and validated for nothing but nesting.
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (node.m_eKind != MS_EAuthoringContractNodeKind.ARENA
				|| !IsArenaUsed(nodes, index))
			{
				continue;
			}
			if (!ValidateUsedArena(nodes, index, failureReason))
				return false;
			MS_CompiledAuthoringContractArena arena =
				new MS_CompiledAuthoringContractArena();
			arena.m_iArenaNodeIndex = index;
			compiled.m_aArenas.Insert(arena);
		}

		if (!CompileStructuralPlacement(nodes, compiled, failureReason))
			return false;

		array<string> matchupIds = {};
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (node.m_eKind != MS_EAuthoringContractNodeKind.MATCHUP
				|| !IsEffectiveMatchup(nodes, index))
			{
				continue;
			}
			MS_CompiledAuthoringContractArena arena =
				compiled.FindArenaByNodeIndex(FindNearestAncestorOfKind(
					nodes,
					node.m_iParentIndex,
					MS_EAuthoringContractNodeKind.ARENA
				));
			// Every effective matchup's arena is used and was compiled above;
			// a miss here is a compiler defect, not authoring.
			if (!arena)
			{
				failureReason = "authoring_contract_arena_missing";
				return false;
			}
			if (!CompileMatchup(
				nodes,
				compiled,
				arena,
				index,
				matchupIds,
				failureReason
			))
			{
				return false;
			}
		}

		return true;
	}

	// A used arena needs an identity the world can address and geometry the
	// runtime can play. A used arena's id must also be unique against every
	// other arena, used or not, because RainbowVeil selects zones by id.
	protected static bool ValidateUsedArena(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int arenaIndex,
		out string failureReason)
	{
		failureReason = "";
		MS_AuthoringContractNode node = nodes[arenaIndex];
		if (!node.m_bArenaConfigurationPresent)
		{
			failureReason = string.Format(
				"arena_missing_rv_configuration:%1",
				DescribeLabel(node)
			);
			return false;
		}
		if (node.m_sCanonicalArenaId.IsEmpty())
		{
			failureReason = string.Format(
				"enabled_arena_id_empty:%1",
				DescribeLabel(node)
			);
			return false;
		}
		if (!RV_AuthoringContractCompiler.IsCanonicalZoneId(
			node.m_sCanonicalArenaId
		))
		{
			failureReason = string.Format(
				"arena_id_invalid:%1",
				node.m_sCanonicalArenaId
			);
			return false;
		}
		for (int otherIndex = 0; otherIndex < nodes.Count(); otherIndex++)
		{
			MS_AuthoringContractNode other = nodes[otherIndex];
			if (otherIndex != arenaIndex
				&& other.m_eKind == MS_EAuthoringContractNodeKind.ARENA
				&& other.m_sCanonicalArenaId == node.m_sCanonicalArenaId)
			{
				failureReason = string.Format(
					"duplicate_arena_id:%1",
					node.m_sCanonicalArenaId
				);
				return false;
			}
		}
		if (node.m_bPrefabInstance)
		{
			failureReason = string.Format(
				"arena_is_prefab_instance:%1",
				node.m_sCanonicalArenaId
			);
			return false;
		}
		if (!node.m_bGeometryValid)
		{
			failureReason = string.Format(
				"arena_geometry_invalid:%1",
				node.m_sCanonicalArenaId
			);
			if (!node.m_sGeometryFailure.IsEmpty()) failureReason += ":" + node.m_sGeometryFailure;
			return false;
		}
		if (!node.m_bMetadataValid)
		{
			failureReason = string.Format(
				"arena_metadata_invalid:%1",
				node.m_sCanonicalArenaId
			);
			return false;
		}
		return true;
	}

	// Teams always need a matchup above them, so a wrongly dragged team
	// subtree cannot silently go inert. Spawn zones, no-spawn zones and bot
	// convene markers carry their own enabled toggles, so only enabled ones
	// are held to placement; bot markers are counted per matchup later.
	protected static bool CompileStructuralPlacement(
		notnull array<ref MS_AuthoringContractNode> nodes,
		MS_CompiledAuthoringContract compiled,
		out string failureReason)
	{
		failureReason = "";
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (node.m_eKind == MS_EAuthoringContractNodeKind.TEAM)
			{
				if (FindNearestAncestorOfKind(
					nodes,
					node.m_iParentIndex,
					MS_EAuthoringContractNodeKind.MATCHUP
				) == -1)
				{
					failureReason = string.Format(
						"orphan_team:%1",
						DescribeTeam(node)
					);
					return false;
				}
				continue;
			}
			if (!IsEnabledBranch(nodes, index))
				continue;
			if (node.m_eKind == MS_EAuthoringContractNodeKind.TEAM_SPAWN_ZONE)
			{
				if (FindNearestAncestorOfKind(
					nodes,
					node.m_iParentIndex,
					MS_EAuthoringContractNodeKind.TEAM
				) == -1)
				{
					failureReason = string.Format(
						"orphan_spawn_zone:%1",
						DescribeLabel(node)
					);
					return false;
				}
			}
			else if (node.m_eKind
				== MS_EAuthoringContractNodeKind.NO_SPAWN_ZONE)
			{
				if (FindNearestAncestorOfKind(
					nodes,
					node.m_iParentIndex,
					MS_EAuthoringContractNodeKind.MATCHUP
				) == -1)
				{
					failureReason = string.Format(
						"orphan_no_spawn_zone:%1",
						DescribeLabel(node)
					);
					return false;
				}
			}
			else if (node.m_eKind == MS_EAuthoringContractNodeKind.RANDOM_SPAWN_FILTER)
			{
				if (FindNearestAncestorOfKind(nodes, node.m_iParentIndex, MS_EAuthoringContractNodeKind.TEAM) == -1)
				{
					failureReason = "orphan_random_spawn_filter:" + DescribeLabel(node);
					return false;
				}
			}
			else if (node.m_eKind == MS_EAuthoringContractNodeKind.BOT_CONVENE
				|| node.m_eKind == MS_EAuthoringContractNodeKind.BOT_BOARD_VEHICLE)
			{
				// A marker directly beneath an arena is a leftover from the
				// arena-owned model and would silently serve no matchup.
				if (FindNearestAncestorOfKind(
					nodes,
					node.m_iParentIndex,
					MS_EAuthoringContractNodeKind.MATCHUP
				) == -1)
				{
					failureReason = string.Format(
						"orphan_bot_convene:%1",
						DescribeLabel(node)
					);
					return false;
				}
			}
		}
		return true;
	}

	// A matchup may pair one convene marker with one boarding marker. Boarding
	// alone also supplies the convene point.
	protected static bool CompileMatchupBotConvene(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int matchupIndex,
		notnull MS_CompiledMatchup matchup,
		out string failureReason)
	{
		failureReason = "";
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if ((node.m_eKind != MS_EAuthoringContractNodeKind.BOT_CONVENE
				&& node.m_eKind != MS_EAuthoringContractNodeKind.BOT_BOARD_VEHICLE)
				|| !IsEnabledBranch(nodes, index)
				|| FindNearestAncestorOfKind(
					nodes,
					node.m_iParentIndex,
					MS_EAuthoringContractNodeKind.MATCHUP
				) != matchupIndex)
			{
				continue;
			}
			if (node.m_eKind == MS_EAuthoringContractNodeKind.BOT_BOARD_VEHICLE)
			{
				if (matchup.m_iBotBoardVehicleNodeIndex != -1)
				{
					failureReason = "duplicate_bot_board_vehicle_marker:" + matchup.m_sMatchupId;
					return false;
				}
				matchup.m_iBotBoardVehicleNodeIndex = index;
			}
			else if (matchup.m_iBotConveneNodeIndex != -1)
			{
				failureReason = string.Format(
					"duplicate_bot_convene_marker:%1",
					matchup.m_sMatchupId
				);
				return false;
			}
			else matchup.m_iBotConveneNodeIndex = index;
		}
		if (matchup.m_iBotConveneNodeIndex == -1)
			matchup.m_iBotConveneNodeIndex = matchup.m_iBotBoardVehicleNodeIndex;
		if (nodes[matchupIndex].m_bRulesetRequiresBotConvene
			&& matchup.m_iBotConveneNodeIndex == -1)
		{
			failureReason = string.Format(
				"enabled_ruleset_requires_bot_convene_marker:%1",
				matchup.m_sMatchupId
			);
			return false;
		}
		return true;
	}

	protected static bool CompileMatchup(
		notnull array<ref MS_AuthoringContractNode> nodes,
		MS_CompiledAuthoringContract compiled,
		notnull MS_CompiledAuthoringContractArena arena,
		int matchupIndex,
		notnull array<string> matchupIds,
		out string failureReason)
	{
		failureReason = "";
		MS_AuthoringContractNode node = nodes[matchupIndex];
		string arenaId = nodes[arena.m_iArenaNodeIndex].m_sCanonicalArenaId;
		string matchupId = ResolveEffectiveMatchupId(
			node.m_sMatchupId,
			arenaId,
			node.m_sRulesetId
		);
		if (!IsValidMatchupId(matchupId))
		{
			failureReason = "matchup_id_invalid:" + matchupId;
			return false;
		}
		if (matchupIds.Contains(matchupId))
		{
			failureReason = "duplicate_matchup_id:" + matchupId;
			return false;
		}
		if (node.m_sRulesetId.IsEmpty() || !node.m_bMatchupValuesValid)
		{
			failureReason = string.Format("matchup_invalid:%1", arenaId);
			if (!node.m_sMatchupFailure.IsEmpty())
				failureReason = string.Format("matchup_invalid:%1: %2", matchupId, node.m_sMatchupFailure);
			return false;
		}
		// The matchup is the right level for the warm-up selection: it is the
		// only node that knows both the arena and the ruleset, and the ruleset
		// fixes the team count the area has to match.
		if (node.m_iWarmupAreaId <= 0)
		{
			failureReason = string.Format(
				"matchup_warmup_area_id_invalid:%1:%2",
				arenaId,
				node.m_iWarmupAreaId
			);
			return false;
		}
		int warmupAreaIndex = compiled.FindWarmupAreaIndexById(
			node.m_iWarmupAreaId
		);
		if (warmupAreaIndex == -1)
		{
			failureReason = string.Format(
				"matchup_warmup_area_unknown:%1:%2",
				arenaId,
				node.m_iWarmupAreaId
			);
			return false;
		}

		MS_CompiledMatchup matchup = new MS_CompiledMatchup();
		matchup.m_iMatchupNodeIndex = matchupIndex;
		matchup.m_sMatchupId = matchupId;
		matchup.m_iWarmupAreaIndex = warmupAreaIndex;
		if (!CompileMatchupTeams(
			nodes,
			compiled,
			arena,
			matchupIndex,
			matchup,
			failureReason
		))
		{
			return false;
		}
		if (!CompileMatchupNoSpawnZones(
			nodes,
			arena,
			matchupIndex,
			matchup,
			failureReason
		))
		{
			return false;
		}
		if (!CompileMatchupBotConvene(
			nodes,
			matchupIndex,
			matchup,
			failureReason
		))
		{
			return false;
		}

		matchupIds.Insert(matchupId);
		arena.m_aMatchupNodeIndices.Insert(matchupIndex);
		arena.m_aMatchups.Insert(matchup);
		return true;
	}

	// A matchup's teams are the TEAM nodes whose nearest matchup is this one,
	// in node order; a team's spawn zones are the zones whose nearest team is
	// that team. Teams choose their spawn source explicitly: a random team
	// with authored zones, or a zones team without an enabled ordinary-respawn
	// zone, is contradictory authoring and fails instead of silently picking a
	// behavior.
	protected static bool CompileMatchupTeams(
		notnull array<ref MS_AuthoringContractNode> nodes,
		MS_CompiledAuthoringContract compiled,
		notnull MS_CompiledAuthoringContractArena arena,
		int matchupIndex,
		notnull MS_CompiledMatchup matchup,
		out string failureReason)
	{
		failureReason = "";
		string arenaId = nodes[arena.m_iArenaNodeIndex].m_sCanonicalArenaId;
		float ratioSum;
		for (int teamIndex = 0; teamIndex < nodes.Count(); teamIndex++)
		{
			MS_AuthoringContractNode teamNode = nodes[teamIndex];
			if (teamNode.m_eKind != MS_EAuthoringContractNodeKind.TEAM
				|| FindNearestAncestorOfKind(
					nodes,
					teamNode.m_iParentIndex,
					MS_EAuthoringContractNodeKind.MATCHUP
				) != matchupIndex)
			{
				continue;
			}
			if (!teamNode.m_bTeamReferenceValid
				|| teamNode.m_sTeamKey.IsEmpty())
			{
				failureReason = string.Format(
					"team_reference_invalid:%1:%2",
					arenaId,
					matchup.m_sMatchupId
				);
				return false;
			}
			if (matchup.FindTeamByKey(teamNode.m_sTeamKey))
			{
				failureReason = string.Format(
					"duplicate_team:%1:%2",
					arenaId,
					teamNode.m_sTeamKey
				);
				return false;
			}
			if (!teamNode.m_bPopulationValuesValid)
			{
				failureReason = string.Format(
					"team_population_invalid:%1:%2",
					arenaId,
					teamNode.m_sTeamKey
				);
				return false;
			}

			MS_CompiledMatchupTeam team = new MS_CompiledMatchupTeam();
			team.m_iTeamNodeIndex = teamIndex;
			team.m_sTeamKey = teamNode.m_sTeamKey;
			team.m_iWarmupAreaTeamGeoId = teamNode.m_iWarmupAreaTeamGeoId;
			team.m_fPlayerRatio = teamNode.m_fPlayerRatio;
			team.m_iReplacementBotCount = teamNode.m_iReplacementBotCount;
			team.m_iBotBackfillLimit = teamNode.m_iBotBackfillLimit;
			team.m_bRandomSpawnInArena = teamNode.m_bRandomSpawnInArena;
			team.m_eSpawnCapacityBehavior = teamNode.m_eSpawnCapacityBehavior;

			int authoredZoneCount;
			int enabledZoneCount;
			int respawnZoneCount;
			int botRespawnZoneCount;
			int playerRespawnZoneCount;
			for (int zoneIndex = 0; zoneIndex < nodes.Count(); zoneIndex++)
			{
				MS_AuthoringContractNode zone = nodes[zoneIndex];
				if (zone.m_eKind
					!= MS_EAuthoringContractNodeKind.TEAM_SPAWN_ZONE
					|| FindNearestAncestorOfKind(
						nodes,
						zone.m_iParentIndex,
						MS_EAuthoringContractNodeKind.TEAM
					) != teamIndex)
				{
					continue;
				}
				authoredZoneCount++;
				if (!IsEnabledBranch(nodes, zoneIndex))
					continue;
				if (zone.m_bInheritsPrefabPoints)
				{
					failureReason = string.Format(
						"spawn_zone_inherits_prefab_points:%1:%2",
						arenaId,
						teamNode.m_sTeamKey
					);
					return false;
				}
				if (!zone.m_bGeometryValid)
				{
					failureReason = string.Format(
						"spawn_zone_geometry_invalid:%1:%2",
						arenaId,
						teamNode.m_sTeamKey
					);
					return false;
				}
				enabledZoneCount++;
				if (zone.m_bRespawnEligible)
					respawnZoneCount++;
				if (zone.m_bRespawnEligible && zone.m_bAllowsBotSpawns)
					botRespawnZoneCount++;
				if (zone.m_bRespawnEligible && zone.m_bAllowsPlayerSpawns)
					playerRespawnZoneCount++;
				team.m_aSpawnZoneNodeIndices.Insert(zoneIndex);
			}

			// A random team owning any authored zone is contradictory, even a
			// disabled one: the starter must be deleted or the mode switched.
			if (team.m_bRandomSpawnInArena && authoredZoneCount > 0)
			{
				failureReason = string.Format(
					"random_team_has_authored_zones:%1:%2",
					arenaId,
					teamNode.m_sTeamKey
				);
				return false;
			}
			if (!team.m_bRandomSpawnInArena && enabledZoneCount == 0)
			{
				failureReason = string.Format(
					"authored_zones_team_has_no_enabled_zones:%1:%2",
					arenaId,
					teamNode.m_sTeamKey
				);
				return false;
			}
			if (!team.m_bRandomSpawnInArena && respawnZoneCount == 0)
			{
				failureReason = string.Format(
					"authored_zones_team_has_no_respawn_zone:%1:%2",
					arenaId,
					teamNode.m_sTeamKey
				);
				return false;
			}
			// Bots take only zones that allow them, and every bot respawns
			// sooner or later, so a team that fields bots needs an ordinary
			// zone open to them; otherwise its bots would silently fall back
			// to random placement anywhere else in the arena.
			if (!team.m_bRandomSpawnInArena && team.m_iReplacementBotCount > 0
				&& botRespawnZoneCount == 0)
			{
				failureReason = string.Format(
					"authored_zones_team_has_no_bot_zone:%1:%2",
					arenaId,
					teamNode.m_sTeamKey
				);
				return false;
			}

			// Players respawn too, and any team can take one.
			if (!team.m_bRandomSpawnInArena && playerRespawnZoneCount == 0)
			{
				failureReason = string.Format(
					"authored_zones_team_has_no_player_zone:%1:%2",
					arenaId,
					teamNode.m_sTeamKey
				);
				return false;
			}

			// A Random In Arena team takes at most one sound-map filter;
			// zones carry their own.
			int filterCount = 0;
			for (int filterIndex = 0; filterIndex < nodes.Count(); filterIndex++)
			{
				MS_AuthoringContractNode filter = nodes[filterIndex];
				if (filter.m_eKind == MS_EAuthoringContractNodeKind.RANDOM_SPAWN_FILTER
					&& FindNearestAncestorOfKind(nodes, filter.m_iParentIndex, MS_EAuthoringContractNodeKind.TEAM) == teamIndex)
				{
					filterCount++;
					team.m_fRandomSpawnMinimumForest = filter.m_fMinimumForest;
					team.m_fRandomSpawnMinimumCity = filter.m_fMinimumCity;
				}
			}
			string filterFailure = "";
			if (filterCount > 0 && !team.m_bRandomSpawnInArena)
				filterFailure = "random_spawn_filter_on_zones_team";
			else if (filterCount > 1)
				filterFailure = "duplicate_random_spawn_filter";
			else if (filterCount == 1 && !VDEP_SoundMap.IsActive(team.m_fRandomSpawnMinimumForest, team.m_fRandomSpawnMinimumCity))
				filterFailure = "random_spawn_filter_invalid";
			if (!filterFailure.IsEmpty())
			{
				failureReason = string.Format("%1:%2:%3", filterFailure, arenaId, teamNode.m_sTeamKey);
				return false;
			}

			ratioSum += team.m_fPlayerRatio;
			matchup.m_aTeams.Insert(team);
		}

		if (matchup.m_aTeams.Count() < nodes[matchupIndex].m_iMinimumTeams
			|| matchup.m_aTeams.Count() > nodes[matchupIndex].m_iMaximumTeams)
		{
			failureReason = string.Format(
				"matchup_team_count_out_of_range:%1:%2:%3",
				arenaId,
				matchup.m_sMatchupId,
				matchup.m_aTeams.Count()
			);
			return false;
		}
		if (Math.AbsFloat(ratioSum - 1.0)
			> MS_TeamPopulationPolicy.RATIO_SUM_EPSILON)
		{
			failureReason = string.Format(
				"matchup_team_ratio_sum_invalid:%1:%2:%3",
				arenaId,
				matchup.m_sMatchupId,
				ratioSum
			);
			return false;
		}

		// Markerless areas use automatic assignment. Areas with markers require
		// a distinct existing signal for every participating team.
		MS_CompiledWarmupArea warmupArea =
			compiled.m_aWarmupAreas[matchup.m_iWarmupAreaIndex];
		array<int> assignedGeoIds = {};
		foreach (MS_CompiledMatchupTeam participatingTeam : matchup.m_aTeams)
		{
			if (warmupArea.m_aGeoMarkerIds.IsEmpty())
			{
				participatingTeam.m_iWarmupAreaTeamGeoId = 0;
				continue;
			}
			int geoId = participatingTeam.m_iWarmupAreaTeamGeoId;
			if (geoId <= 0)
			{
				failureReason = string.Format(
					"team_geo_id_invalid:%1:%2",
					arenaId,
					participatingTeam.m_sTeamKey
				);
				return false;
			}
			if (!warmupArea.HasGeoMarkerId(geoId))
			{
				failureReason = string.Format(
					"team_geo_unknown:%1:%2:%3",
					arenaId,
					warmupArea.m_iWarmupAreaId,
					geoId
				);
				return false;
			}
			if (assignedGeoIds.Contains(geoId))
			{
				failureReason = string.Format(
					"team_geo_duplicate:%1:%2:%3",
					arenaId,
					warmupArea.m_iWarmupAreaId,
					geoId
				);
				return false;
			}
			assignedGeoIds.Insert(geoId);
		}

		return true;
	}

	// The matchup's own no-spawn shapes are independent of team authoring.
	protected static bool CompileMatchupNoSpawnZones(
		notnull array<ref MS_AuthoringContractNode> nodes,
		notnull MS_CompiledAuthoringContractArena arena,
		int matchupIndex,
		notnull MS_CompiledMatchup matchup,
		out string failureReason)
	{
		failureReason = "";
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (node.m_eKind != MS_EAuthoringContractNodeKind.NO_SPAWN_ZONE
				|| FindNearestAncestorOfKind(
					nodes,
					node.m_iParentIndex,
					MS_EAuthoringContractNodeKind.MATCHUP
				) != matchupIndex
				|| !IsEnabledBranch(nodes, index))
			{
				continue;
			}
			if (node.m_bInheritsPrefabPoints)
			{
				failureReason = string.Format(
					"no_spawn_inherits_prefab_points:%1:%2",
					nodes[arena.m_iArenaNodeIndex].m_sCanonicalArenaId,
					matchup.m_sMatchupId
				);
				return false;
			}
			if (!node.m_bGeometryValid)
			{
				failureReason = string.Format(
					"no_spawn_geometry_invalid:%1:%2",
					nodes[arena.m_iArenaNodeIndex].m_sCanonicalArenaId,
					matchup.m_sMatchupId
				);
				return false;
			}
			matchup.m_aNoSpawnNodeIndices.Insert(index);
		}
		return true;
	}

	// Effective: enabled all the way up and
	// owned by an arena. Placement has already rejected enabled orphans.
	protected static bool IsEffectiveMatchup(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int matchupIndex)
	{
		MS_AuthoringContractNode node = nodes[matchupIndex];
		if (node.m_eKind != MS_EAuthoringContractNodeKind.MATCHUP
			|| !IsEnabledBranch(nodes, matchupIndex))
		{
			return false;
		}
		return FindNearestAncestorOfKind(
			nodes,
			node.m_iParentIndex,
			MS_EAuthoringContractNodeKind.ARENA
		) != -1;
	}

	protected static bool IsArenaUsed(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int arenaIndex)
	{
		for (int index = 0; index < nodes.Count(); index++)
		{
			if (!IsEffectiveMatchup(nodes, index))
				continue;
			if (FindNearestAncestorOfKind(
				nodes,
				nodes[index].m_iParentIndex,
				MS_EAuthoringContractNodeKind.ARENA
			) == arenaIndex)
			{
				return true;
			}
		}
		return false;
	}

	protected static bool IsEnabledBranch(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int index)
	{
		while (index != -1)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (!node.m_bEnabled)
				return false;
			index = node.m_iParentIndex;
		}
		return true;
	}

	protected static string DescribeLabel(MS_AuthoringContractNode node)
	{
		if (node.m_sEditorLabel.IsEmpty())
			return "unnamed";
		return node.m_sEditorLabel;
	}

	protected static string DescribeArena(MS_AuthoringContractNode node)
	{
		if (node.m_sCanonicalArenaId.IsEmpty())
			return DescribeLabel(node);
		return node.m_sCanonicalArenaId;
	}

	protected static string DescribeMatchup(MS_AuthoringContractNode node)
	{
		if (node.m_sMatchupId.IsEmpty())
			return DescribeLabel(node);
		return node.m_sMatchupId;
	}

	protected static string DescribeTeam(MS_AuthoringContractNode node)
	{
		if (node.m_sTeamKey.IsEmpty())
			return DescribeLabel(node);
		return node.m_sTeamKey;
	}

	protected static bool ValidateParentGraph(
		notnull array<ref MS_AuthoringContractNode> nodes,
		out string failureReason)
	{
		failureReason = "";
		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			if (!node || node.m_iParentIndex < -1
				|| node.m_iParentIndex >= nodes.Count()
				|| node.m_iParentIndex == index)
			{
				failureReason = "authoring_contract_parent_invalid";
				return false;
			}
		}

		for (int index = 0; index < nodes.Count(); index++)
		{
			MS_AuthoringContractNode node = nodes[index];
			int ancestorIndex = node.m_iParentIndex;
			int visitedCount;
			while (ancestorIndex != -1)
			{
				visitedCount++;
				if (visitedCount > nodes.Count())
				{
					failureReason = "authoring_contract_parent_cycle";
					return false;
				}
				ancestorIndex = nodes[ancestorIndex].m_iParentIndex;
			}
		}
		return true;
	}

	protected static int FindNearestAncestorOfKind(
		notnull array<ref MS_AuthoringContractNode> nodes,
		int ancestorIndex,
		MS_EAuthoringContractNodeKind kind)
	{
		while (ancestorIndex != -1)
		{
			MS_AuthoringContractNode ancestor = nodes[ancestorIndex];
			if (ancestor.m_eKind == kind)
				return ancestorIndex;
			ancestorIndex = ancestor.m_iParentIndex;
		}
		return -1;
	}
}
