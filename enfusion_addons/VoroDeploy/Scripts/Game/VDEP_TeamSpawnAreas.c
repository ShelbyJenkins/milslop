// Published arena-to-team spawn-area configuration and its runtime router.
// The consuming scenario supplies exactly one current overall area. Optional
// ranked team spawn regions are VoroDeploy shapes selected by logical team key
// and intersected with that overall snapshot for each dequeued request.

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_TeamSpawnRegionBinding
{
	[Attribute("", UIWidgets.EditBox, "Stable region key used in diagnostics. Hierarchical world authoring generates this key from structural order; entity names remain labels.", category: "VoroDeploy/Team Spawn Areas")]
	string m_sRegionKey;

	[Attribute("0", UIWidgets.EditBox, "Region preference from 0 through 10. Higher values are tried first while the full enemy-safety distance is available.", "0 10 1", category: "VoroDeploy/Team Spawn Areas")]
	int m_iPriority;

	[Attribute("-1", UIWidgets.EditBox, "Preferred minimum distance from any enemy for spawns in this region, in metres. Relaxation steps scale from it. -1 uses the geometry component's Preferred Threat Distance.", "-1 100000 0.5", category: "VoroDeploy/Team Spawn Areas")]
	float m_fPreferredThreatDistance;

	[Attribute("0", UIWidgets.CheckBox, "Prevent every other logical team from spawning inside this region, including teams using overall-random spawning.", category: "VoroDeploy/Team Spawn Areas")]
	bool m_bExclusive;

	[Attribute("0", UIWidgets.ComboBox, "Ordinary region, reusable round-start region, or round-start-only region. At most one region per affiliation may be designated for round start.", "", ParamEnumArray.FromEnum(VDEP_ERoundStartRegionUsage), category: "VoroDeploy/Team Spawn Areas")]
	VDEP_ERoundStartRegionUsage m_eRoundStartUsage;

	[Attribute("0", UIWidgets.ComboBox, "Who may spawn in this region: bots and players, players only, or bots only. A character the region is closed to is never routed here and never lands here through fallback.", "", ParamEnumArray.FromEnum(VDEP_ERegionSpawners), category: "VoroDeploy/Team Spawn Areas")]
	VDEP_ERegionSpawners m_eAllowedSpawns;

	[Attribute(desc: "VoroDeploy-owned spawn region. An overall-area-only provider is not permitted here.", category: "VoroDeploy/Team Spawn Areas")]
	ref VDEP_PlayArea m_Area;

	[Attribute("0 0 1", UIWidgets.Coords, "World-space solo spawn facing. World-authored regions resolve their Spawn Facing Direction through the zone's horizontal reference frame.", category: "VoroDeploy/Team Spawn Areas")]
	vector m_vFacingDirection;

	[Attribute("0", UIWidgets.EditBox, "Maximum infantry batch size in this region. Zero inherits the arena policy; world-authored zones supply their own count.", "0 32 1", category: "VoroDeploy/Team Spawn Areas")]
	int m_iMaximumBatchSize;

	[Attribute("1.5", UIWidgets.EditBox, "Distance between neighboring infantry centres, in metres. Standard infantry requires at least 1.25 m; larger actor profiles may increase it. Used with a nonzero region batch size.", "1.25 3 0.05", category: "VoroDeploy/Team Spawn Areas", precision: 2)]
	float m_fBatchNeighborDistance;

	// Retain world authoring so each query observes current heading and batch settings.
	VDEP_TeamSpawnRegionEntity m_SourceEntity;
	int m_iRegionRevision;
	// Character sound-map minimums from world authoring; 0 turns one off.
	float m_fMinimumForest;
	float m_fMinimumCity;
	bool m_bMatchAnySoundMapFilter;

	// Whether the router's most recent acquire found this region covered by the
	// overall area. Only gates the dropped/restored diagnostics.
	bool m_bUnavailableAtLastAcquire;

	// Spots that passed every check a session cannot change, kept in the
	// source zone's frame so a zone on a ship carries them. Filled once a
	// session by VDEP_SpawnGeometryComponent.SampleSpawnSpots; searches draw
	// from them once the region is ready.
	ref array<vector> m_aSpawnSpots;
	int m_iSpawnSpotSamples;
	bool m_bSpawnSpotsReady;

	void ConfigureForTests(
		string regionKey,
		VDEP_PlayArea area,
		int priority = 0,
		bool exclusive = false,
		VDEP_ERoundStartRegionUsage roundStartUsage =
			VDEP_ERoundStartRegionUsage.STANDARD,
		VDEP_ERegionSpawners allowedSpawns = VDEP_ERegionSpawners.BOTS_AND_PLAYERS)
	{
		// Attribute defaults reach only authored bindings. A script-built one
		// starts from the same values here, never from field initializers,
		// which would overwrite authored data in the game runtime.
		m_vFacingDirection = Vector(0, 0, 1);
		m_fBatchNeighborDistance = 1.5;
		m_fPreferredThreatDistance = -1;
		m_sRegionKey = regionKey;
		m_Area = area;
		m_iPriority = priority;
		m_bExclusive = exclusive;
		m_eRoundStartUsage = roundStartUsage;
		m_eAllowedSpawns = allowedSpawns;
	}

	vector GetCurrentFacingDirection()
	{
		if (m_SourceEntity && !m_SourceEntity.IsDeleted())
			return m_SourceEntity.GetSpawnFacingDirection();
		vector horizontal = Vector(m_vFacingDirection[0], 0, m_vFacingDirection[2]);
		if (horizontal.Length() <= 0.001)
			return Vector(0, 0, 1);
		horizontal.Normalize();
		return horizontal;
	}

	int GetCurrentMaximumBatchSize()
	{
		if (m_SourceEntity && !m_SourceEntity.IsDeleted())
			return m_SourceEntity.GetMaximumBatchSize();
		return m_iMaximumBatchSize;
	}

	float GetCurrentBatchNeighborDistance()
	{
		if (m_SourceEntity && !m_SourceEntity.IsDeleted())
			return m_SourceEntity.GetBatchNeighborDistance();
		return m_fBatchNeighborDistance;
	}

	bool HasValidBatchSettings()
	{
		int size = GetCurrentMaximumBatchSize();
		return size == 0 || VDEP_SpawnBatchMath.AreZoneSettingsValid(
			size, GetCurrentBatchNeighborDistance());
	}

	VDEP_SpawnBatchPolicy GetCurrentBatchPolicy(VDEP_SpawnBatchPolicy arenaPolicy)
	{
		int size = GetCurrentMaximumBatchSize();
		if (!arenaPolicy || size == 0)
			return arenaPolicy;
		VDEP_SpawnBatchPolicy policy = arenaPolicy.CreateCopy();
		policy.m_iMaximumBatchSize = size;
		policy.m_fMinimumMemberDistance = GetCurrentBatchNeighborDistance();
		// Count and neighbor spacing fully define a zone's ring. The arena's
		// pairwise spread cap still applies to pads and unbound destinations.
		policy.m_fMaximumMemberDistance = float.MAX;
		return policy;
	}

	bool IsEligibleForTiming(VDEP_ESpawnTiming timing)
	{
		if (timing == VDEP_ESpawnTiming.ROUND_START)
			return m_eRoundStartUsage
				!= VDEP_ERoundStartRegionUsage.STANDARD;
		return m_eRoundStartUsage
			!= VDEP_ERoundStartRegionUsage.ROUND_START_ONLY;
	}

	// Whether the requesting character's controller may use this region at
	// all.
	bool AllowsController(bool aiControlled)
	{
		if (aiControlled)
			return m_eAllowedSpawns != VDEP_ERegionSpawners.PLAYERS_ONLY;
		return m_eAllowedSpawns != VDEP_ERegionSpawners.BOTS_ONLY;
	}

	// Timing and controller together decide whether this region is a
	// destination for one request.
	bool IsEligibleForRequest(VDEP_ESpawnTiming timing, bool aiControlled)
	{
		return IsEligibleForTiming(timing) && AllowsController(aiControlled);
	}
}

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_NoSpawnAreaBinding
{
	[Attribute("", UIWidgets.EditBox, "Stable no-spawn area key used in diagnostics.", category: "VoroDeploy/No-Spawn Areas")]
	string m_sAreaKey;

	[Attribute("2", UIWidgets.ComboBox, "Whether this polygon blocks only overall-random routes or every spawn route.", "", ParamEnumArray.FromEnum(VDEP_ENoSpawnAreaMode), category: "VoroDeploy/No-Spawn Areas")]
	VDEP_ENoSpawnAreaMode m_eMode;

	[Attribute(desc: "VoroDeploy-owned no-spawn area.", category: "VoroDeploy/No-Spawn Areas")]
	ref VDEP_PlayArea m_Area;

	int m_iAreaRevision;

	void ConfigureForTests(
		string areaKey,
		VDEP_PlayArea area,
		VDEP_ENoSpawnAreaMode mode =
			VDEP_ENoSpawnAreaMode.BLOCK_ALL_SPAWNS)
	{
		m_sAreaKey = areaKey;
		m_Area = area;
		m_eMode = mode;
	}
}

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_SpawnPadBinding
{
	[Attribute("1", UIWidgets.CheckBox, "Make this exact spawn pad available. Disabled template pads are ignored by world authoring.", category: "VoroDeploy/Spawn Pads")]
	bool m_bEnabled;

	[Attribute("", UIWidgets.EditBox, "Stable pad key used by explicit requests and diagnostics.", category: "VoroDeploy/Spawn Pads")]
	string m_sPadKey;

	[Attribute("0", UIWidgets.ComboBox, "Standard pad, designated round-start pad that remains reusable, or a pad used only at round start.", "", ParamEnumArray.FromEnum(VDEP_ERoundStartRegionUsage), category: "VoroDeploy/Spawn Pads")]
	VDEP_ERoundStartRegionUsage m_eRoundStartUsage;

	[Attribute("1", UIWidgets.CheckBox, "Allow every non-empty named team key.", category: "VoroDeploy/Spawn Pads/Access")]
	bool m_bAllowAllNamedTeams;

	[Attribute("0", UIWidgets.CheckBox, "Allow explicit teamless requests.", category: "VoroDeploy/Spawn Pads/Access")]
	bool m_bAllowTeamless;

	[Attribute(desc: "Named team keys allowed when Allow All Named Teams is disabled.", category: "VoroDeploy/Spawn Pads/Access")]
	ref array<string> m_aAllowedTeamKeys;

	[Attribute("0 0 0", UIWidgets.Coords, "Compiled exact world position. World-authored pads populate this from their entity transform.", category: "VoroDeploy/Spawn Pads")]
	vector m_vPosition;

	[Attribute("0 0 1", UIWidgets.Coords, "Compiled horizontal local +Z facing direction.", category: "VoroDeploy/Spawn Pads")]
	vector m_vFacingDirection;

	// World-authored pads retain their entity so a moved transform is observed by
	// the final recheck. Inline/test bindings use the compiled values above.
	IEntity m_SourceEntity;
	vector m_vSourceOffset;
	int m_iPadRevision;

	VDEP_SpawnSurface CaptureSpawnSurface()
	{
		VDEP_SpawnPadEntity pad = VDEP_SpawnPadEntity.Cast(m_SourceEntity);
		if (!pad || pad.IsDeleted()) return null;
		return pad.CaptureSpawnSurface();
	}

	void ConfigureForTests(
		string padKey,
		vector position,
		vector facingDirection,
		bool allowAllNamedTeams = true,
		bool allowTeamless = false,
		array<string> allowedTeamKeys = null,
		VDEP_ERoundStartRegionUsage roundStartUsage =
			VDEP_ERoundStartRegionUsage.STANDARD)
	{
		m_bEnabled = true;
		m_sPadKey = padKey;
		m_vPosition = position;
		m_vFacingDirection = NormalizeFacing(facingDirection);
		m_bAllowAllNamedTeams = allowAllNamedTeams;
		m_bAllowTeamless = allowTeamless;
		m_eRoundStartUsage = roundStartUsage;
		m_aAllowedTeamKeys = {};
		if (allowedTeamKeys)
		{
			foreach (string teamKey : allowedTeamKeys)
				m_aAllowedTeamKeys.Insert(teamKey);
		}
	}

	bool IsDesignatedForRoundStart()
	{
		return m_eRoundStartUsage
			!= VDEP_ERoundStartRegionUsage.STANDARD;
	}

	bool IsEligibleForStandardTiming()
	{
		return m_eRoundStartUsage
			!= VDEP_ERoundStartRegionUsage.ROUND_START_ONLY;
	}

	bool Allows(VDEP_ESpawnAffiliation affiliation, string teamKey)
	{
		if (!m_bEnabled)
			return false;
		if (affiliation == VDEP_ESpawnAffiliation.TEAMLESS)
			return teamKey.IsEmpty() && m_bAllowTeamless;
		if (affiliation != VDEP_ESpawnAffiliation.NAMED_TEAM
			|| teamKey.IsEmpty())
		{
			return false;
		}
		return m_bAllowAllNamedTeams
			|| (m_aAllowedTeamKeys && m_aAllowedTeamKeys.Contains(teamKey));
	}

	vector GetCurrentPosition()
	{
		if (m_SourceEntity && !m_SourceEntity.IsDeleted())
			return m_SourceEntity.CoordToParent(m_vSourceOffset);
		return m_vPosition;
	}

	vector GetCurrentFacingDirection()
	{
		if (!m_SourceEntity || m_SourceEntity.IsDeleted())
			return NormalizeFacing(m_vFacingDirection);
		return NormalizeFacing(m_SourceEntity.VectorToParent(vector.Forward));
	}

	protected vector NormalizeFacing(vector facingDirection)
	{
		vector horizontal = Vector(
			facingDirection[0],
			0,
			facingDirection[2]
		);
		if (horizontal.Length() <= 0.001)
			return Vector(0, 0, 1);
		horizontal.Normalize();
		return horizontal;
	}
}

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_TeamSpawnAreaBinding
{
	[Attribute("0", UIWidgets.ComboBox, "Named-team or teamless affiliation served by this binding.", "", ParamEnumArray.FromEnum(VDEP_ESpawnAffiliation), category: "VoroDeploy/Team Spawn Areas")]
	VDEP_ESpawnAffiliation m_eAffiliation;

	[Attribute("", UIWidgets.EditBox, "Stable logical team key. Required for NAMED_TEAM and empty for TEAMLESS.", category: "VoroDeploy/Team Spawn Areas")]
	string m_sTeamKey;

	[Attribute("", UIWidgets.Object, "Ranked regions available to this team. Higher priority regions are preferred while enemy-safe.", category: "VoroDeploy/Team Spawn Areas")]
	ref array<ref VDEP_TeamSpawnRegionBinding> m_aRegions;

	[Attribute("", UIWidgets.EditBox, "Semicolon-separated runtime entity names used as additional guaranteed interior seeds.", category: "VoroDeploy/Team Spawn Areas")]
	string m_sInteriorSeedEntityNames;

	[Attribute("", UIWidgets.EditBox, "Semicolon-separated runtime entity names tried in order as hard-valid fallback anchors.", category: "VoroDeploy/Team Spawn Areas")]
	string m_sOrderedFallbackAnchorEntityNames;

	[Attribute("0", UIWidgets.ComboBox, "What to do when this team spawn area is temporarily full. Waiting is the safe default; overall fallback resolves a fresh random position inside the overall play area.", "", ParamEnumArray.FromEnum(VDEP_ETeamSpawnCapacityBehavior), category: "VoroDeploy/Team Spawn Areas")]
	VDEP_ETeamSpawnCapacityBehavior m_eCapacityBehavior;

	int m_iBindingRevision;

	void ConfigureForTests(
		string teamKey,
		array<ref VDEP_TeamSpawnRegionBinding> regions,
		VDEP_ETeamSpawnCapacityBehavior capacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY)
	{
		m_eAffiliation = VDEP_ESpawnAffiliation.NAMED_TEAM;
		m_sTeamKey = teamKey;
		ConfigureRegionsForTests(regions, capacityBehavior);
	}

	void ConfigureTeamlessForTests(
		array<ref VDEP_TeamSpawnRegionBinding> regions,
		VDEP_ETeamSpawnCapacityBehavior capacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY)
	{
		m_eAffiliation = VDEP_ESpawnAffiliation.TEAMLESS;
		m_sTeamKey = "";
		ConfigureRegionsForTests(regions, capacityBehavior);
	}

	bool Matches(
		VDEP_ESpawnAffiliation affiliation,
		string teamKey)
	{
		if (m_eAffiliation != affiliation)
			return false;
		if (m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS)
			return teamKey.IsEmpty();
		return m_sTeamKey == teamKey;
	}

	bool HasRegionForTiming(
		VDEP_ESpawnTiming timing,
		bool aiControlled = false)
	{
		if (!m_aRegions)
			return false;
		foreach (VDEP_TeamSpawnRegionBinding region : m_aRegions)
		{
			if (region && region.IsEligibleForRequest(timing, aiControlled))
				return true;
		}
		return false;
	}

	// The designated round-start region, when the requesting controller may
	// use it. A bot request whose team designated a humans-only region has no
	// designated region and takes the ordinary route instead.
	VDEP_TeamSpawnRegionBinding FindDesignatedRoundStartRegion(
		bool aiControlled = false)
	{
		if (!m_aRegions)
			return null;
		foreach (VDEP_TeamSpawnRegionBinding region : m_aRegions)
		{
			if (region && region.IsEligibleForRequest(
				VDEP_ESpawnTiming.ROUND_START,
				aiControlled))
			{
				return region;
			}
		}
		return null;
	}

	// Binding-level named positions may belong to a sibling region that is not
	// active for this request: wrong timing, or a bot request and a region
	// that disallows bots. Ignore only that intentional case. A position in
	// an active region, or outside every configured region, remains invalid
	// and therefore fails closed in ResolveNamedPositions.
	bool IsPositionOnlyInInactiveRegions(
		VDEP_ESpawnTiming timing,
		bool aiControlled,
		vector position)
	{
		if (!m_aRegions)
			return false;

		bool foundInactiveRegion;
		foreach (VDEP_TeamSpawnRegionBinding region : m_aRegions)
		{
			if (!region || !region.m_Area)
				return false;
			bool eligible = region.IsEligibleForRequest(timing, aiControlled);
			// Eligible regions were latched while the effective query was built.
			// Standard-ineligible ROUND_START_ONLY regions and regions closed to
			// this controller were latched while exclusions were built. Only
			// ordinary sibling regions skipped by a ROUND_START request still
			// need a snapshot here.
			if (!eligible && timing == VDEP_ESpawnTiming.ROUND_START
				&& region.AllowsController(aiControlled))
			{
				region.m_Area.BeginQuery();
			}
			if (!region.m_Area.IsValid())
				return false;
			if (!region.m_Area.Contains(position))
				continue;
			if (eligible)
				return false;
			foundInactiveRegion = true;
		}
		return foundInactiveRegion;
	}

	string GetDiagnosticKey()
	{
		if (m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS)
			return "teamless";
		return m_sTeamKey;
	}

	protected void ConfigureRegionsForTests(
		array<ref VDEP_TeamSpawnRegionBinding> regions,
		VDEP_ETeamSpawnCapacityBehavior capacityBehavior)
	{
		m_aRegions = {};
		if (regions)
		{
			foreach (VDEP_TeamSpawnRegionBinding region : regions)
				m_aRegions.Insert(region);
		}
		m_eCapacityBehavior = capacityBehavior;
	}

	void GetInteriorSeedNames(notnull array<string> names)
	{
		names.Clear();
		if (!m_sInteriorSeedEntityNames.IsEmpty())
			m_sInteriorSeedEntityNames.Split(";", names, true);
	}

	void GetFallbackAnchorNames(notnull array<string> names)
	{
		names.Clear();
		if (!m_sOrderedFallbackAnchorEntityNames.IsEmpty())
			m_sOrderedFallbackAnchorEntityNames.Split(";", names, true);
	}
}

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_SpawnArenaConfig
{
	[Attribute("", UIWidgets.EditBox, "Stable arena key selected by the consuming scenario.", category: "VoroDeploy/Team Spawn Areas")]
	string m_sArenaKey;

	[Attribute("0", UIWidgets.ComboBox, "Whether logical teams use VoroDeploy team spawn areas.", "", ParamEnumArray.FromEnum(VDEP_ETeamSpawnAreaPolicy), category: "VoroDeploy/Team Spawn Areas")]
	VDEP_ETeamSpawnAreaPolicy m_ePolicy;

	[Attribute(desc: "Optional VoroDeploy-owned overall area used instead of the service's active overall-area provider. Intended for staging arenas such as a shared warm-up polygon.", category: "VoroDeploy/Arena")]
	ref VDEP_PlayArea m_OverallAreaOverride;

	[Attribute("3", UIWidgets.EditBox, "Minimum horizontal distance in metres from the spawn origin to the overall play-area boundary. Team and no-spawn polygons may cross that boundary; final positions may not.", "0 100 0.25", category: "VoroDeploy/Arena")]
	float m_fOverallBoundaryBuffer;

	[Attribute("", UIWidgets.Object, "Logical team-to-spawn-area bindings for this arena.", category: "VoroDeploy/Team Spawn Areas")]
	ref array<ref VDEP_TeamSpawnAreaBinding> m_aTeamBindings;

	[Attribute("", UIWidgets.Object, "Hard no-spawn areas applied to every logical team and every fallback path in this arena.", category: "VoroDeploy/No-Spawn Areas")]
	ref array<ref VDEP_NoSpawnAreaBinding> m_aNoSpawnAreas;

	[Attribute("", UIWidgets.Object, "Exact authored spawn pads. Pad access is explicit and independent of layer hierarchy.", category: "VoroDeploy/Spawn Pads")]
	ref array<ref VDEP_SpawnPadBinding> m_aPads;

	[Attribute("", UIWidgets.Object, "Named-team respawn batch policy for this arena.", category: "VoroDeploy/Respawn Batching")]
	ref VDEP_SpawnBatchPolicy m_BatchPolicy;

	[Attribute("0", UIWidgets.CheckBox, "Fail initialization unless this arena receives at least one enabled world-authored team group.", category: "VoroDeploy/Team Spawn Areas")]
	bool m_bRequireWorldAuthoredTeamSpawnAreas;

	[Attribute("", UIWidgets.EditBox, "Optional operator-facing label used only in diagnostics.", category: "VoroDeploy/Team Spawn Areas")]
	string m_sDiagnosticLabel;

	int m_iRevision;

	void ConfigureForTests(
		string arenaKey,
		VDEP_ETeamSpawnAreaPolicy policy,
		array<ref VDEP_TeamSpawnAreaBinding> bindings = null,
		VDEP_PlayArea overallAreaOverride = null,
		array<ref VDEP_NoSpawnAreaBinding> noSpawnAreas = null,
		float overallBoundaryBuffer = 3,
		array<ref VDEP_SpawnPadBinding> pads = null,
		VDEP_SpawnBatchPolicy batchPolicy = null)
	{
		m_sArenaKey = arenaKey;
		m_ePolicy = policy;
		m_OverallAreaOverride = overallAreaOverride;
		m_fOverallBoundaryBuffer = Math.Max(overallBoundaryBuffer, 0);
		m_aTeamBindings = {};
		if (bindings)
		{
			foreach (VDEP_TeamSpawnAreaBinding binding : bindings)
				m_aTeamBindings.Insert(binding);
		}
		m_aNoSpawnAreas = {};
		if (noSpawnAreas)
		{
			foreach (VDEP_NoSpawnAreaBinding noSpawnArea : noSpawnAreas)
				m_aNoSpawnAreas.Insert(noSpawnArea);
		}
		m_aPads = {};
		if (pads)
		{
			foreach (VDEP_SpawnPadBinding pad : pads)
				m_aPads.Insert(pad);
		}
		if (batchPolicy)
			m_BatchPolicy = batchPolicy.CreateCopy();
		else
			m_BatchPolicy = VDEP_SpawnBatchPolicy.Disabled();
	}

	VDEP_TeamSpawnAreaBinding FindBinding(string teamKey)
	{
		return FindBindingForAffiliation(
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			teamKey
		);
	}

	VDEP_TeamSpawnAreaBinding FindBindingForAffiliation(
		VDEP_ESpawnAffiliation affiliation,
		string teamKey)
	{
		if (!m_aTeamBindings)
			return null;

		foreach (VDEP_TeamSpawnAreaBinding binding : m_aTeamBindings)
		{
			if (binding && binding.Matches(affiliation, teamKey))
				return binding;
		}
		return null;
	}

	VDEP_SpawnPadBinding FindPad(string padKey)
	{
		if (!m_aPads || padKey.IsEmpty())
			return null;
		foreach (VDEP_SpawnPadBinding pad : m_aPads)
		{
			if (pad && pad.m_bEnabled && pad.m_sPadKey == padKey)
				return pad;
		}
		return null;
	}

	VDEP_SpawnPadBinding FindDesignatedRoundStartPad(
		VDEP_ESpawnAffiliation affiliation,
		string teamKey)
	{
		if (!m_aPads)
			return null;
		foreach (VDEP_SpawnPadBinding pad : m_aPads)
		{
			if (pad && pad.m_bEnabled && pad.IsDesignatedForRoundStart()
				&& pad.Allows(affiliation, teamKey))
			{
				return pad;
			}
		}
		return null;
	}
}

class VDEP_EffectiveSpawnRegionQuery
{
	ref VDEP_TeamSpawnRegionBinding m_Region;
	ref VDEP_SpawnSurface m_Surface;
	ref VDEP_PlayArea m_Area;
	string m_sRegionKey;
	vector m_vFacingDirection = Vector(0, 0, 1);
	ref VDEP_SpawnBatchPolicy m_InfantryBatchPolicy;
	int m_iPriority;
	float m_fPreferredThreatDistance = -1;
	bool m_bExclusive;
	int m_iAuthoringOrder;
	int m_iAreaSerial;
	// Allies standing in the region, counted for the request being solved.
	int m_iFriendlyCount;
	// The region's own seeds in the query's interior seeds: [first, end).
	int m_iFirstSeed;
	int m_iSeedEnd;
}

class VDEP_EffectiveSpawnAreaQuery
{
	ref VDEP_PlayArea m_Area;
	ref VDEP_TeamSpawnAreaBinding m_Binding;
	VDEP_ESpawnTiming m_eTiming = VDEP_ESpawnTiming.STANDARD;
	bool m_bAIControlled;
	VDEP_ETeamSpawnAreaPolicy m_ePolicy;
	VDEP_ETeamSpawnAreaStatus m_eStatus;
	VDEP_ETeamSpawnCapacityBehavior m_eCapacityBehavior;
	VDEP_ETeamSpawnSelectionRoute m_eSelectionRoute;
	bool m_bTeamSpawnAreaApplied;
	bool m_bOverallCapacityFallbackApplied;
	string m_sSelectedRegionKey;
	int m_iSelectedRegionPriority = -1;
	float m_fSelectedRegionSafetyScore = -1;
	int m_iBindingRevision;
	int m_iOverallAreaSerial;
	int m_iTeamSpawnAreaSerial;
	float m_fOverallBoundaryBuffer;
	ref array<ref VDEP_EffectiveSpawnRegionQuery> m_aRegions = {};
	ref array<ref VDEP_PlayArea> m_aExcludedAreas = {};
	ref array<ref VDEP_PlayArea> m_aGeneralRandomExcludedAreas = {};
	ref array<vector> m_aInteriorSeeds = {};
	ref array<vector> m_aFallbackAnchors = {};
	bool m_bPreferNearAnchor;
	vector m_vPreferredAnchor;

	VDEP_EffectiveSpawnRegionQuery FindRegion(string regionKey)
	{
		foreach (VDEP_EffectiveSpawnRegionQuery region : m_aRegions)
		{
			if (region && region.m_sRegionKey == regionKey)
				return region;
		}
		return null;
	}

	// Pin member checks to the selected region, including with overlapping
	// siblings. Preserve exclusions and the already-latched world snapshot.
	bool RestrictToRegion(string regionKey)
	{
		VDEP_EffectiveSpawnRegionQuery region = FindRegion(regionKey);
		if (!region)
			return false;
		m_aRegions = {region};
		m_Area = region.m_Area;
		m_iTeamSpawnAreaSerial = region.m_iAreaSerial;
		return true;
	}

	bool IsPositionExcluded(vector position)
	{
		foreach (VDEP_PlayArea excludedArea : m_aExcludedAreas)
		{
			if (excludedArea && excludedArea.Contains(position))
				return true;
		}
		return false;
	}
}

class VDEP_EffectiveSpawnPadQuery
{
	ref VDEP_SpawnPadBinding m_Pad;
	ref VDEP_EffectiveSpawnAreaQuery m_AreaQuery;
	string m_sPadKey;
	vector m_vPosition;
	vector m_vFacingDirection = Vector(0, 0, 1);
	int m_iAuthoringOrder;
	int m_iPadRevision;
	bool m_bDesignatedRoundStart;
}

class VDEP_TeamSpawnAreaRouter
{
	protected ref array<ref VDEP_SpawnArenaConfig> m_aArenaConfigs = {};
	protected bool m_bCompiled;
	protected int m_iCompileRevision;

	bool Compile(array<ref VDEP_SpawnArenaConfig> arenaConfigs)
	{
		m_bCompiled = false;
		m_aArenaConfigs.Clear();
		m_iCompileRevision++;
		if (m_iCompileRevision <= 0)
			m_iCompileRevision = 1;

		if (!arenaConfigs || arenaConfigs.IsEmpty())
		{
			Print(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=no_arena_configs",
				LogLevel.ERROR
			);
			return false;
		}

		array<string> arenaKeys = {};
		foreach (int arenaIndex, VDEP_SpawnArenaConfig arena : arenaConfigs)
		{
			if (!arena || arena.m_sArenaKey.IsEmpty())
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=null_or_empty_arena index=%1",
					arenaIndex,
					level: LogLevel.ERROR
				);
				return false;
			}
			if (arenaKeys.Contains(arena.m_sArenaKey))
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=duplicate_arena arena=%1",
					arena.m_sArenaKey,
					level: LogLevel.ERROR
				);
				return false;
			}
			arenaKeys.Insert(arena.m_sArenaKey);
			arena.m_iRevision = m_iCompileRevision * 1000 + arenaIndex + 1;
			if (arena.m_fOverallBoundaryBuffer < 0)
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=negative_overall_boundary_buffer arena=%1 buffer=%2",
					arena.m_sArenaKey,
					arena.m_fOverallBoundaryBuffer,
					level: LogLevel.ERROR
				);
				return false;
			}
			if (arena.m_OverallAreaOverride)
			{
				if (arena.m_OverallAreaOverride.IsOverallAreaProviderOnly())
				{
					PrintFormat(
						"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=provider_only_overall_override arena=%1",
						arena.m_sArenaKey,
						level: LogLevel.ERROR
					);
					return false;
				}
				arena.m_OverallAreaOverride.BeginQuery();
				if (!arena.m_OverallAreaOverride.IsValid())
				{
					if (arena.m_OverallAreaOverride.CanResolveAtRuntime())
					{
						PrintFormat(
							"VDEP_TEAM_SPAWN_AREA event=runtime_overall_override_deferred arena=%1 area=%2",
							arena.m_sArenaKey,
							arena.m_OverallAreaOverride.GetDebugName(),
							level: LogLevel.WARNING
						);
					}
					else
					{
					PrintFormat(
						"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_overall_override arena=%1 area=%2",
						arena.m_sArenaKey,
						arena.m_OverallAreaOverride.GetDebugName(),
						level: LogLevel.ERROR
					);
					return false;
					}
				}
			}

			array<string> affiliationKeys = {};
			if (arena.m_aTeamBindings)
			{
				foreach (int bindingIndex, VDEP_TeamSpawnAreaBinding binding : arena.m_aTeamBindings)
				{
					if (!ValidateBinding(
						arena,
						binding,
						bindingIndex,
						affiliationKeys))
						return false;
					binding.m_iBindingRevision =
						arena.m_iRevision * 1000 + bindingIndex + 1;
				}
			}

			array<string> noSpawnAreaKeys = {};
			if (arena.m_aNoSpawnAreas)
			{
				foreach (int noSpawnIndex, VDEP_NoSpawnAreaBinding noSpawnArea : arena.m_aNoSpawnAreas)
				{
					if (!ValidateNoSpawnArea(
						arena,
						noSpawnArea,
						noSpawnIndex,
						noSpawnAreaKeys))
					{
						return false;
					}
					noSpawnArea.m_iAreaRevision =
						arena.m_iRevision * 1000 + noSpawnIndex + 501;
				}
			}

			if (!arena.m_BatchPolicy)
				arena.m_BatchPolicy = VDEP_SpawnBatchPolicy.Default();
			if (!arena.m_BatchPolicy.IsValid())
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_batch_policy arena=%1",
					arena.m_sArenaKey,
					level: LogLevel.ERROR
				);
				return false;
			}

			array<string> padKeys = {};
			if (arena.m_aPads)
			{
				foreach (int padIndex, VDEP_SpawnPadBinding pad : arena.m_aPads)
				{
					if (!ValidatePad(arena, pad, padIndex, padKeys))
						return false;
					pad.m_iPadRevision = arena.m_iRevision * 1000
						+ padIndex + 701;
				}
			}
			if (!ValidateRoundStartPads(arena))
				return false;

			m_aArenaConfigs.Insert(arena);
			int bindingCount = 0;
			if (arena.m_aTeamBindings)
				bindingCount = arena.m_aTeamBindings.Count();
			int noSpawnAreaCount = 0;
			if (arena.m_aNoSpawnAreas)
				noSpawnAreaCount = arena.m_aNoSpawnAreas.Count();
			int padCount = 0;
			if (arena.m_aPads)
				padCount = arena.m_aPads.Count();

			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=compiled arena=%1 policy=%2 bindings=%3 noSpawnAreas=%4 pads=%5 revision=%6 overallOverride=%7 batching=%8 label=%9",
				arena.m_sArenaKey,
				typename.EnumToString(VDEP_ETeamSpawnAreaPolicy, arena.m_ePolicy),
				bindingCount,
				noSpawnAreaCount,
				padCount,
				arena.m_iRevision,
				arena.m_OverallAreaOverride != null,
				arena.m_BatchPolicy.m_bEnabled,
				arena.m_sDiagnosticLabel,
				level: LogLevel.DEBUG
			);
		}

		m_bCompiled = true;
		return true;
	}

	bool RegisterPadArena(VDEP_SpawnArenaConfig arena)
	{
		if (!m_bCompiled || !arena || FindArena(arena.m_sArenaKey)) return false;
		VDEP_TeamSpawnAreaRouter validation = new VDEP_TeamSpawnAreaRouter();
		if (!validation.Compile({arena})) return false;
		m_aArenaConfigs.Insert(arena);
		return true;
	}

	// Exact pads use the arena boundary plus explicit access/exclusion rules.
	// Team regions do not become pad containment areas: a pad's own access list
	// is authoritative, while other affiliations' exclusive regions still block
	// it. Both active no-spawn modes block pads.
	bool AcquireEligiblePads(
		VDEP_SpawnArenaConfig arena,
		VDEP_ESpawnAffiliation affiliation,
		string teamKey,
		VDEP_ESpawnTiming timing,
		string requiredPadKey,
		VDEP_PlayArea overallArea,
		VDEP_SpawnActorProfile actorProfile,
		out array<ref VDEP_EffectiveSpawnPadQuery> pads,
		out VDEP_ESpawnFailure failure,
		bool aiControlled = false,
		out string reason = "")
	{
		reason = "";
		pads = {};
		failure = VDEP_ESpawnFailure.NONE;
		if (!m_bCompiled || !arena || !overallArea || !actorProfile)
		{
			failure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			return false;
		}
		if ((affiliation != VDEP_ESpawnAffiliation.NAMED_TEAM
				&& affiliation != VDEP_ESpawnAffiliation.TEAMLESS)
			|| (affiliation == VDEP_ESpawnAffiliation.NAMED_TEAM
				&& teamKey.IsEmpty())
			|| (affiliation == VDEP_ESpawnAffiliation.TEAMLESS
				&& !teamKey.IsEmpty())
			|| (timing != VDEP_ESpawnTiming.STANDARD
				&& timing != VDEP_ESpawnTiming.ROUND_START))
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}
		bool exactConstraint = !requiredPadKey.IsEmpty();
		if (!arena.m_aPads || arena.m_aPads.IsEmpty())
		{
			if (exactConstraint)
				failure = VDEP_ESpawnFailure.REQUIRED_PAD_INVALID;
			else
				failure = VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE;
			return false;
		}
		VDEP_SpawnPadBinding requiredPad;
		if (exactConstraint)
		{
			requiredPad = arena.FindPad(requiredPadKey);
			if (!requiredPad || !requiredPad.Allows(affiliation, teamKey))
			{
				failure = VDEP_ESpawnFailure.REQUIRED_PAD_INVALID;
				return false;
			}
		}

		VDEP_PlayArea effectiveOverallArea = BuildEffectiveOverallArea(
			overallArea,
			actorProfile,
			arena.m_fOverallBoundaryBuffer
		);
		effectiveOverallArea.BeginQuery();
		if (!effectiveOverallArea.IsValid())
		{
			failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
			return false;
		}

		VDEP_EffectiveSpawnAreaQuery areaQuery =
			new VDEP_EffectiveSpawnAreaQuery();
		areaQuery.m_Area = effectiveOverallArea;
		areaQuery.m_eTiming = timing;
		areaQuery.m_bAIControlled = aiControlled;
		areaQuery.m_ePolicy = arena.m_ePolicy;
		areaQuery.m_eStatus = VDEP_ETeamSpawnAreaStatus.OVERALL_ONLY;
		areaQuery.m_eSelectionRoute = VDEP_ETeamSpawnSelectionRoute.OVERALL;
		areaQuery.m_iBindingRevision = arena.m_iRevision;
		areaQuery.m_iOverallAreaSerial = overallArea.GetQuerySnapshotSerial();
		areaQuery.m_fOverallBoundaryBuffer = arena.m_fOverallBoundaryBuffer;
		if (arena.m_ePolicy != VDEP_ETeamSpawnAreaPolicy.DISABLED)
		{
			areaQuery.m_Binding = arena.FindBindingForAffiliation(
				affiliation,
				teamKey
			);
		}
		VDEP_TeamSpawnRegionBinding designatedRoundStartRegion;
		if (timing == VDEP_ESpawnTiming.ROUND_START
			&& areaQuery.m_Binding)
		{
			designatedRoundStartRegion = areaQuery.m_Binding
				.FindDesignatedRoundStartRegion(aiControlled);
		}
		VDEP_SpawnPadBinding designatedRoundStartPad;
		if (timing == VDEP_ESpawnTiming.ROUND_START)
		{
			designatedRoundStartPad = arena.FindDesignatedRoundStartPad(
				affiliation,
				teamKey
			);
		}
		if (designatedRoundStartRegion
			&& !ApplyRoundStartPadContainment(
				arena,
				effectiveOverallArea,
				areaQuery,
				failure))
		{
			return false;
		}
		VDEP_ESpawnTiming padExclusionTiming = VDEP_ESpawnTiming.STANDARD;
		if (designatedRoundStartRegion)
			padExclusionTiming = VDEP_ESpawnTiming.ROUND_START;
		if (!BuildPadExclusions(
			arena,
			affiliation,
			teamKey,
			padExclusionTiming,
			aiControlled,
			areaQuery,
			failure))
		{
			return false;
		}

		float boundaryClearance = actorProfile.GetBoundaryClearance();
		foreach (int padIndex, VDEP_SpawnPadBinding pad : arena.m_aPads)
		{
			if (!pad || !pad.m_bEnabled
				|| (!requiredPadKey.IsEmpty()
					&& pad.m_sPadKey != requiredPadKey)
				|| !pad.Allows(affiliation, teamKey)
				|| !IsPadEligibleForTiming(
					pad,
					timing,
					designatedRoundStartPad,
					exactConstraint))
			{
				continue;
			}
			vector position = pad.GetCurrentPosition();
			if (!areaQuery.m_Area.Contains(position))
			{
				if (exactConstraint) reason = "outside the spawn boundary";
				continue;
			}
			if (areaQuery.m_Area.DistanceToEdge(position) + 0.001 < boundaryClearance)
			{
				if (exactConstraint) reason = "insufficient clearance from the spawn boundary";
				continue;
			}
			if (areaQuery.IsPositionExcluded(position))
			{
				if (exactConstraint) reason = "inside a no-spawn area";
				continue;
			}

			VDEP_EffectiveSpawnPadQuery padQuery =
				new VDEP_EffectiveSpawnPadQuery();
			padQuery.m_Pad = pad;
			padQuery.m_AreaQuery = areaQuery;
			padQuery.m_sPadKey = pad.m_sPadKey;
			padQuery.m_vPosition = position;
			padQuery.m_vFacingDirection = pad.GetCurrentFacingDirection();
			padQuery.m_iAuthoringOrder = padIndex;
			padQuery.m_iPadRevision = pad.m_iPadRevision;
			padQuery.m_bDesignatedRoundStart =
				pad == designatedRoundStartPad;
			pads.Insert(padQuery);
		}

		if (pads.IsEmpty())
		{
			if (exactConstraint)
				failure = VDEP_ESpawnFailure.REQUIRED_PAD_INVALID;
			else
				failure = VDEP_ESpawnFailure.PAD_ROUTE_UNAVAILABLE;
			return false;
		}
		return true;
	}

	protected bool IsPadEligibleForTiming(
		VDEP_SpawnPadBinding pad,
		VDEP_ESpawnTiming timing,
		VDEP_SpawnPadBinding designatedRoundStartPad,
		bool exactConstraint)
	{
		if (!pad)
			return false;
		if (timing == VDEP_ESpawnTiming.STANDARD)
			return pad.IsEligibleForStandardTiming();
		// A designated pad is a preference for automatic round-start placement,
		// not permission to replace an advanced caller's exact physical key.
		// The exact pad still has to pass round-start zone containment and every
		// ordinary boundary/access/exclusion check above.
		if (exactConstraint)
			return true;
		if (designatedRoundStartPad)
			return pad == designatedRoundStartPad;
		return pad.IsEligibleForStandardTiming();
	}

	bool IsCompiled()
	{
		return m_bCompiled;
	}

	VDEP_SpawnArenaConfig FindArena(string arenaKey)
	{
		foreach (VDEP_SpawnArenaConfig arena : m_aArenaConfigs)
		{
			if (arena && arena.m_sArenaKey == arenaKey)
				return arena;
		}
		return null;
	}

	bool Acquire(
		VDEP_SpawnArenaConfig arena,
		string teamKey,
		VDEP_PlayArea overallArea,
		VDEP_SpawnActorProfile actorProfile,
		out VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure)
	{
		return AcquireForAffiliation(
			arena,
			VDEP_ESpawnAffiliation.NAMED_TEAM,
			teamKey,
			overallArea,
			actorProfile,
			query,
			failure
		);
	}

	bool AcquireForAffiliation(
		VDEP_SpawnArenaConfig arena,
		VDEP_ESpawnAffiliation affiliation,
		string teamKey,
		VDEP_PlayArea overallArea,
		VDEP_SpawnActorProfile actorProfile,
		out VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure)
	{
		return AcquireForAffiliationAtTiming(
			arena,
			affiliation,
			teamKey,
			VDEP_ESpawnTiming.STANDARD,
			overallArea,
			actorProfile,
			query,
			failure
		);
	}

	bool AcquireForAffiliationAtTiming(
		VDEP_SpawnArenaConfig arena,
		VDEP_ESpawnAffiliation affiliation,
		string teamKey,
		VDEP_ESpawnTiming timing,
		VDEP_PlayArea overallArea,
		VDEP_SpawnActorProfile actorProfile,
		out VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure,
		bool aiControlled = false,
		bool logSelection = true)
	{
		query = null;
		failure = VDEP_ESpawnFailure.NONE;
		if (!m_bCompiled || !arena || !overallArea || !actorProfile)
		{
			failure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			return false;
		}
		if ((affiliation != VDEP_ESpawnAffiliation.NAMED_TEAM
				&& affiliation != VDEP_ESpawnAffiliation.TEAMLESS)
			|| (affiliation == VDEP_ESpawnAffiliation.NAMED_TEAM
				&& teamKey.IsEmpty())
			|| (affiliation == VDEP_ESpawnAffiliation.TEAMLESS
				&& !teamKey.IsEmpty())
			|| (timing != VDEP_ESpawnTiming.STANDARD
				&& timing != VDEP_ESpawnTiming.ROUND_START))
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		VDEP_PlayArea effectiveOverallArea = BuildEffectiveOverallArea(
			overallArea,
			actorProfile,
			arena.m_fOverallBoundaryBuffer
		);
		effectiveOverallArea.BeginQuery();
		if (!effectiveOverallArea.IsValid())
		{
			failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
			return false;
		}

		VDEP_TeamSpawnAreaBinding binding;
		if (arena.m_ePolicy != VDEP_ETeamSpawnAreaPolicy.DISABLED)
		{
			binding = arena.FindBindingForAffiliation(
				affiliation,
				teamKey
			);
		}
		VDEP_TeamSpawnRegionBinding designatedRoundStartRegion;
		if (timing == VDEP_ESpawnTiming.ROUND_START && binding)
		{
			designatedRoundStartRegion =
				binding.FindDesignatedRoundStartRegion(aiControlled);
		}
		VDEP_ESpawnTiming areaTiming = timing;
		if (timing == VDEP_ESpawnTiming.ROUND_START
			&& !designatedRoundStartRegion)
		{
			areaTiming = VDEP_ESpawnTiming.STANDARD;
		}

		if (!binding
			&& arena.m_ePolicy == VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING)
		{
			failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING;
			return false;
		}
		if (binding && !binding.HasRegionForTiming(areaTiming, aiControlled))
		{
			if (arena.m_ePolicy == VDEP_ETeamSpawnAreaPolicy.REQUIRE_BINDING)
			{
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING;
				return false;
			}
			binding = null;
		}

		query = new VDEP_EffectiveSpawnAreaQuery();
		query.m_eTiming = areaTiming;
		query.m_bAIControlled = aiControlled;
		query.m_ePolicy = arena.m_ePolicy;
		query.m_Binding = binding;
		if (timing == VDEP_ESpawnTiming.ROUND_START)
		{
			VDEP_SpawnPadBinding roundStartPad =
				arena.FindDesignatedRoundStartPad(affiliation, teamKey);
			if (roundStartPad)
			{
				query.m_bPreferNearAnchor = true;
				query.m_vPreferredAnchor = roundStartPad.GetCurrentPosition();
			}
		}
		query.m_eSelectionRoute = VDEP_ETeamSpawnSelectionRoute.OVERALL;
		query.m_eCapacityBehavior =
			VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY;
		if (binding)
			query.m_eCapacityBehavior = binding.m_eCapacityBehavior;
		// A round-start request must never escape its designated region through
		// the binding's ordinary capacity-fallback policy.
		if (designatedRoundStartRegion)
		{
			query.m_eCapacityBehavior =
				VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY;
		}
		query.m_iBindingRevision = arena.m_iRevision;
		if (binding)
			query.m_iBindingRevision = binding.m_iBindingRevision;
		query.m_iOverallAreaSerial = overallArea.GetQuerySnapshotSerial();
		query.m_fOverallBoundaryBuffer = arena.m_fOverallBoundaryBuffer;

		if (!BuildExclusions(
			arena,
			affiliation,
			teamKey,
			areaTiming,
			aiControlled,
			query,
			failure))
		{
			query = null;
			return false;
		}

		if (!binding)
		{
			query.m_Area = effectiveOverallArea;
			query.m_eStatus = VDEP_ETeamSpawnAreaStatus.OVERALL_ONLY;
			if (arena.m_ePolicy == VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND)
				query.m_eStatus = VDEP_ETeamSpawnAreaStatus.UNBOUND_RANDOM;
		}
		else
		{
			if (!binding.m_aRegions || binding.m_aRegions.IsEmpty())
			{
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				query = null;
				return false;
			}

			array<ref VDEP_PlayArea> effectiveRegionAreas = {};
			foreach (int regionIndex, VDEP_TeamSpawnRegionBinding region : binding.m_aRegions)
			{
				if (region
					&& !region.IsEligibleForRequest(areaTiming, aiControlled))
				{
					continue;
				}
				if (!region || !region.m_Area || !region.HasValidBatchSettings()
					|| region.m_Area.IsOverallAreaProviderOnly())
				{
					failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
					query = null;
					return false;
				}
				region.m_Area.BeginQuery();
				if (!region.m_Area.IsValid())
				{
					failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
					query = null;
					return false;
				}

				VDEP_PlayAreaIntersection intersection =
					new VDEP_PlayAreaIntersection();
				intersection.Configure(
					effectiveOverallArea,
					region.m_Area,
					region.m_iRegionRevision
				);
				intersection.CaptureLatchedChildren();
				// A region the overall snapshot covers is dropped for this request
				// only; a later snapshot that uncovers it routes it again. A moving
				// overall area makes both routine, so each change is logged once.
				vector regionWitness;
				bool regionAvailable = intersection.IsValid()
					&& AreasMayOverlap(effectiveOverallArea, region.m_Area)
					&& intersection.FindTeamSpawnWitness(
						actorProfile.GetBoundaryClearance(),
						regionWitness
					);
				if (!regionAvailable)
				{
					if (!region.m_bUnavailableAtLastAcquire)
					{
						region.m_bUnavailableAtLastAcquire = true;
						PrintFormat(
							"VDEP_TEAM_SPAWN_AREA event=region_unavailable arena=%1 team=%2 region=%3 priority=%4",
							arena.m_sArenaKey,
							GetAffiliationDiagnosticKey(affiliation, teamKey),
							region.m_sRegionKey,
							region.m_iPriority,
							level: LogLevel.DEBUG
						);
					}
					continue;
				}
				if (region.m_bUnavailableAtLastAcquire)
				{
					region.m_bUnavailableAtLastAcquire = false;
					PrintFormat(
						"VDEP_TEAM_SPAWN_AREA event=region_available arena=%1 team=%2 region=%3 priority=%4",
						arena.m_sArenaKey,
						GetAffiliationDiagnosticKey(affiliation, teamKey),
						region.m_sRegionKey,
						region.m_iPriority,
						level: LogLevel.DEBUG
					);
				}

				VDEP_EffectiveSpawnRegionQuery effectiveRegion =
					new VDEP_EffectiveSpawnRegionQuery();
				effectiveRegion.m_Region = region;
				if (region.m_SourceEntity)
					effectiveRegion.m_Surface = region.m_SourceEntity.CaptureSpawnSurface();
				effectiveRegion.m_Area = intersection;
				effectiveRegion.m_sRegionKey = region.m_sRegionKey;
				effectiveRegion.m_vFacingDirection = region.GetCurrentFacingDirection();
				effectiveRegion.m_InfantryBatchPolicy = region.GetCurrentBatchPolicy(arena.m_BatchPolicy);
				effectiveRegion.m_iPriority = region.m_iPriority;
				effectiveRegion.m_fPreferredThreatDistance =
					region.m_fPreferredThreatDistance;
				effectiveRegion.m_bExclusive = region.m_bExclusive;
				effectiveRegion.m_iAuthoringOrder = regionIndex;
				effectiveRegion.m_iAreaSerial =
					intersection.GetQuerySnapshotSerial();
				query.m_aRegions.Insert(effectiveRegion);
				effectiveRegionAreas.Insert(intersection);
				array<vector> regionSeeds = {};
				region.m_Area.GetInteriorSeeds(regionSeeds);
				int seedCountBeforeRegion = query.m_aInteriorSeeds.Count();
				foreach (vector regionSeed : regionSeeds)
				{
					if (intersection.Contains(regionSeed))
						query.m_aInteriorSeeds.Insert(regionSeed);
				}
				if (regionSeeds.IsEmpty())
					intersection.GetInteriorSeeds(query.m_aInteriorSeeds);
				// A truncated region whose own seeds are covered still gets one.
				if (query.m_aInteriorSeeds.Count() == seedCountBeforeRegion)
					query.m_aInteriorSeeds.Insert(regionWitness);
				effectiveRegion.m_iFirstSeed = seedCountBeforeRegion;
				effectiveRegion.m_iSeedEnd = query.m_aInteriorSeeds.Count();
			}

			if (effectiveRegionAreas.IsEmpty())
			{
				failure = VDEP_ESpawnFailure.NO_PLAYABLE_INTERIOR;
				query = null;
				return false;
			}

			if (effectiveRegionAreas.Count() == 1)
			{
				query.m_Area = effectiveRegionAreas[0];
			}
			else
			{
				VDEP_PlayAreaUnion effectiveUnion = new VDEP_PlayAreaUnion();
				effectiveUnion.Configure(effectiveRegionAreas);
				effectiveUnion.CaptureLatchedChildren();
				query.m_Area = effectiveUnion;
			}
			query.m_eStatus = VDEP_ETeamSpawnAreaStatus.BOUND;
			query.m_bTeamSpawnAreaApplied = true;
			query.m_iTeamSpawnAreaSerial =
				query.m_Area.GetQuerySnapshotSerial();
		}

		if (!query.m_Area || !query.m_Area.IsValid())
		{
			failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
			query = null;
			return false;
		}

		if (binding && !ResolveNamedPositions(binding, query, failure))
		{
			query = null;
			return false;
		}

		if (!logSelection) return true;
		// string.Format resolves only %1-%9; wider diagnostics concatenate.
		string checkpoint = string.Format(
			"VDEP_TEAM_SPAWN_AREA event=selected arena=%1 team=%2 policy=%3 status=%4 regions=%5 exclusions=%6 capacityBehavior=%7 bindingRevision=%8",
			arena.m_sArenaKey,
			GetAffiliationDiagnosticKey(affiliation, teamKey),
			typename.EnumToString(VDEP_ETeamSpawnAreaPolicy, arena.m_ePolicy),
			typename.EnumToString(VDEP_ETeamSpawnAreaStatus, query.m_eStatus),
			query.m_aRegions.Count(),
			query.m_aExcludedAreas.Count(),
			typename.EnumToString(VDEP_ETeamSpawnCapacityBehavior, query.m_eCapacityBehavior),
			query.m_iBindingRevision
		);
		checkpoint += string.Format(
			" overallAreaSerial=%1 teamSpawnAreaSerial=%2 timing=%3 aiControlled=%4",
			query.m_iOverallAreaSerial,
			query.m_iTeamSpawnAreaSerial,
			typename.EnumToString(VDEP_ESpawnTiming, query.m_eTiming),
			aiControlled
		);
		Print(checkpoint, LogLevel.DEBUG);
		return true;
	}

	// Reacquires the current overall snapshot after a bound team spawn area reports
	// temporary capacity exhaustion.  This is deliberately a separate query: no
	// team-spawn-area seeds or fallback anchors leak into the overall random attempt.
	bool AcquireOverallCapacityFallback(
		VDEP_EffectiveSpawnAreaQuery boundQuery,
		VDEP_PlayArea overallArea,
		VDEP_SpawnActorProfile actorProfile,
		out VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure)
	{
		query = null;
		failure = VDEP_ESpawnFailure.NONE;
		if (!m_bCompiled || !boundQuery || !boundQuery.m_Binding
			|| !boundQuery.m_bTeamSpawnAreaApplied || !overallArea
			|| !actorProfile
			|| boundQuery.m_eTiming != VDEP_ESpawnTiming.STANDARD
			|| boundQuery.m_eCapacityBehavior
				!= VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM)
		{
			failure = VDEP_ESpawnFailure.INVALID_REQUEST;
			return false;
		}

		VDEP_PlayArea effectiveOverallArea = BuildEffectiveOverallArea(
			overallArea,
			actorProfile,
			boundQuery.m_fOverallBoundaryBuffer
		);
		effectiveOverallArea.BeginQuery();
		if (!effectiveOverallArea.IsValid())
		{
			failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
			return false;
		}
		query = new VDEP_EffectiveSpawnAreaQuery();
		query.m_Area = effectiveOverallArea;
		query.m_Binding = boundQuery.m_Binding;
		query.m_eTiming = boundQuery.m_eTiming;
		query.m_bAIControlled = boundQuery.m_bAIControlled;
		query.m_ePolicy = boundQuery.m_ePolicy;
		query.m_eStatus =
			VDEP_ETeamSpawnAreaStatus.CAPACITY_FALLBACK_OVERALL;
		query.m_eCapacityBehavior = boundQuery.m_eCapacityBehavior;
		query.m_eSelectionRoute =
			VDEP_ETeamSpawnSelectionRoute.CAPACITY_FALLBACK_OVERALL;
		query.m_bOverallCapacityFallbackApplied = true;
		query.m_iBindingRevision = boundQuery.m_iBindingRevision;
		query.m_iOverallAreaSerial = overallArea.GetQuerySnapshotSerial();
		query.m_iTeamSpawnAreaSerial =
			boundQuery.m_iTeamSpawnAreaSerial;
		query.m_fOverallBoundaryBuffer =
			boundQuery.m_fOverallBoundaryBuffer;
		foreach (VDEP_PlayArea excludedArea : boundQuery.m_aExcludedAreas)
			query.m_aExcludedAreas.Insert(excludedArea);
		foreach (VDEP_PlayArea generalRandomArea :
			boundQuery.m_aGeneralRandomExcludedAreas)
		{
			query.m_aGeneralRandomExcludedAreas.Insert(generalRandomArea);
			query.m_aExcludedAreas.Insert(generalRandomArea);
		}

		return true;
	}

	protected bool ValidateBinding(
		VDEP_SpawnArenaConfig arena,
		VDEP_TeamSpawnAreaBinding binding,
		int bindingIndex,
		notnull array<string> affiliationKeys)
	{
		if (!binding
			|| (binding.m_eAffiliation == VDEP_ESpawnAffiliation.NAMED_TEAM
				&& binding.m_sTeamKey.IsEmpty())
			|| (binding.m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS
				&& !binding.m_sTeamKey.IsEmpty())
			|| (binding.m_eAffiliation != VDEP_ESpawnAffiliation.NAMED_TEAM
				&& binding.m_eAffiliation != VDEP_ESpawnAffiliation.TEAMLESS))
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=null_or_empty_binding arena=%1 index=%2",
				arena.m_sArenaKey,
				bindingIndex,
				level: LogLevel.ERROR
			);
			return false;
		}
		string affiliationKey = string.Format(
			"%1:%2",
			binding.m_eAffiliation,
			binding.m_sTeamKey
		);
		if (affiliationKeys.Contains(affiliationKey))
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=duplicate_team arena=%1 team=%2",
				arena.m_sArenaKey,
				binding.GetDiagnosticKey(),
				level: LogLevel.ERROR
			);
			return false;
		}
		affiliationKeys.Insert(affiliationKey);

		if (!binding.m_aRegions || binding.m_aRegions.IsEmpty())
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=missing_team_regions arena=%1 team=%2",
				arena.m_sArenaKey,
				binding.GetDiagnosticKey(),
				level: LogLevel.ERROR
			);
			return false;
		}

		array<string> regionKeys = {};
		int roundStartRegionCount;
		foreach (int regionIndex, VDEP_TeamSpawnRegionBinding region : binding.m_aRegions)
		{
			if (!region || region.m_sRegionKey.IsEmpty()
				|| !region.m_Area
				|| region.m_Area.IsOverallAreaProviderOnly())
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_region arena=%1 team=%2 index=%3",
					arena.m_sArenaKey,
					binding.GetDiagnosticKey(),
					regionIndex,
					level: LogLevel.ERROR
				);
				return false;
			}
			if (regionKeys.Contains(region.m_sRegionKey))
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=duplicate_region arena=%1 team=%2 region=%3",
					arena.m_sArenaKey,
					binding.GetDiagnosticKey(),
					region.m_sRegionKey,
					level: LogLevel.ERROR
				);
				return false;
			}
			if (!region.HasValidBatchSettings())
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=region_batch_settings_out_of_range arena=%1 team=%2 region=%3",
					arena.m_sArenaKey, binding.GetDiagnosticKey(), region.m_sRegionKey,
					level: LogLevel.ERROR);
				return false;
			}
			if (region.m_iPriority < 0 || region.m_iPriority > 10)
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=region_priority_out_of_range arena=%1 team=%2 region=%3 priority=%4",
					arena.m_sArenaKey,
					binding.GetDiagnosticKey(),
					region.m_sRegionKey,
					region.m_iPriority,
					level: LogLevel.ERROR
				);
				return false;
			}
			if (region.m_eRoundStartUsage
					!= VDEP_ERoundStartRegionUsage.STANDARD
				&& region.m_eRoundStartUsage
					!= VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD
				&& region.m_eRoundStartUsage
					!= VDEP_ERoundStartRegionUsage.ROUND_START_ONLY)
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=round_start_usage_invalid arena=%1 team=%2 region=%3 usage=%4",
					arena.m_sArenaKey,
					binding.GetDiagnosticKey(),
					region.m_sRegionKey,
					region.m_eRoundStartUsage,
					level: LogLevel.ERROR
				);
				return false;
			}
			if (region.m_eRoundStartUsage
				!= VDEP_ERoundStartRegionUsage.STANDARD)
			{
				roundStartRegionCount++;
				if (roundStartRegionCount > 1)
				{
					PrintFormat(
						"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=duplicate_round_start_region arena=%1 team=%2",
						arena.m_sArenaKey,
						binding.GetDiagnosticKey(),
						level: LogLevel.ERROR
					);
					return false;
				}
			}

			regionKeys.Insert(region.m_sRegionKey);
			region.m_Area.BeginQuery();
			if (!region.m_Area.IsValid())
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_region_area arena=%1 team=%2 region=%3 area=%4",
					arena.m_sArenaKey,
					binding.GetDiagnosticKey(),
					region.m_sRegionKey,
					region.m_Area.GetDebugName(),
					level: LogLevel.ERROR
				);
				return false;
			}
			region.m_iRegionRevision = arena.m_iRevision * 100000
				+ (bindingIndex + 1) * 100 + regionIndex + 1;
		}

		return true;
	}

	protected bool ValidateNoSpawnArea(
		VDEP_SpawnArenaConfig arena,
		VDEP_NoSpawnAreaBinding noSpawnArea,
		int areaIndex,
		notnull array<string> areaKeys)
	{
		if (!noSpawnArea || noSpawnArea.m_sAreaKey.IsEmpty()
			|| !noSpawnArea.m_Area
			|| noSpawnArea.m_Area.IsOverallAreaProviderOnly()
			|| (noSpawnArea.m_eMode
					!= VDEP_ENoSpawnAreaMode.BLOCK_GENERAL_RANDOM
				&& noSpawnArea.m_eMode
					!= VDEP_ENoSpawnAreaMode.BLOCK_ALL_SPAWNS))
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_no_spawn_area arena=%1 index=%2",
				arena.m_sArenaKey,
				areaIndex,
				level: LogLevel.ERROR
			);
			return false;
		}
		if (areaKeys.Contains(noSpawnArea.m_sAreaKey))
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=duplicate_no_spawn_area arena=%1 area=%2",
				arena.m_sArenaKey,
				noSpawnArea.m_sAreaKey,
				level: LogLevel.ERROR
			);
			return false;
		}

		areaKeys.Insert(noSpawnArea.m_sAreaKey);
		noSpawnArea.m_Area.BeginQuery();
		if (!noSpawnArea.m_Area.IsValid())
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_no_spawn_geometry arena=%1 area=%2 geometry=%3",
				arena.m_sArenaKey,
				noSpawnArea.m_sAreaKey,
				noSpawnArea.m_Area.GetDebugName(),
				level: LogLevel.ERROR
			);
			return false;
		}

		return true;
	}

	protected bool ValidatePad(
		VDEP_SpawnArenaConfig arena,
		VDEP_SpawnPadBinding pad,
		int padIndex,
		notnull array<string> padKeys)
	{
		if (!pad || !pad.m_bEnabled)
			return pad != null;
		if (pad.m_sPadKey.IsEmpty() || padKeys.Contains(pad.m_sPadKey))
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_or_duplicate_pad_key arena=%1 index=%2 pad=%3",
				arena.m_sArenaKey,
				padIndex,
				pad.m_sPadKey,
				level: LogLevel.ERROR
			);
			return false;
		}
		if (pad.m_eRoundStartUsage
				!= VDEP_ERoundStartRegionUsage.STANDARD
			&& pad.m_eRoundStartUsage
				!= VDEP_ERoundStartRegionUsage.ROUND_START_AND_STANDARD
			&& pad.m_eRoundStartUsage
				!= VDEP_ERoundStartRegionUsage.ROUND_START_ONLY)
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=round_start_pad_usage_invalid arena=%1 pad=%2 usage=%3",
				arena.m_sArenaKey,
				pad.m_sPadKey,
				pad.m_eRoundStartUsage,
				level: LogLevel.ERROR
			);
			return false;
		}

		if (!pad.m_aAllowedTeamKeys)
			pad.m_aAllowedTeamKeys = {};
		array<string> allowedKeys = {};
		foreach (string allowedTeamKey : pad.m_aAllowedTeamKeys)
		{
			if (allowedTeamKey.IsEmpty()
				|| allowedKeys.Contains(allowedTeamKey))
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=invalid_pad_team_key arena=%1 pad=%2 team=%3",
					arena.m_sArenaKey,
					pad.m_sPadKey,
					allowedTeamKey,
					level: LogLevel.ERROR
				);
				return false;
			}
			allowedKeys.Insert(allowedTeamKey);
		}
		if (!pad.m_bAllowAllNamedTeams && !pad.m_bAllowTeamless
			&& allowedKeys.IsEmpty())
		{
			PrintFormat(
				"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=empty_pad_access arena=%1 pad=%2",
				arena.m_sArenaKey,
				pad.m_sPadKey,
				level: LogLevel.ERROR
			);
			return false;
		}

		padKeys.Insert(pad.m_sPadKey);
		pad.m_vFacingDirection = pad.GetCurrentFacingDirection();
		pad.m_vPosition = pad.GetCurrentPosition();
		return true;
	}

	protected bool ValidateRoundStartPads(VDEP_SpawnArenaConfig arena)
	{
		if (!arena || !arena.m_aPads)
			return true;

		array<ref VDEP_SpawnPadBinding> designatedPads = {};
		foreach (VDEP_SpawnPadBinding pad : arena.m_aPads)
		{
			if (!pad || !pad.m_bEnabled || !pad.IsDesignatedForRoundStart())
				continue;
			foreach (VDEP_SpawnPadBinding existing : designatedPads)
			{
				if (RoundStartPadAccessOverlaps(existing, pad))
				{
					PrintFormat(
						"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=duplicate_round_start_pad arena=%1 first=%2 second=%3",
						arena.m_sArenaKey,
						existing.m_sPadKey,
						pad.m_sPadKey,
						level: LogLevel.ERROR
					);
					return false;
				}
			}
			designatedPads.Insert(pad);
		}

		if (arena.m_ePolicy == VDEP_ETeamSpawnAreaPolicy.DISABLED
			|| !arena.m_aTeamBindings)
			return true;
		foreach (VDEP_TeamSpawnAreaBinding binding : arena.m_aTeamBindings)
		{
			if (!binding)
				continue;
			VDEP_TeamSpawnRegionBinding region =
				binding.FindDesignatedRoundStartRegion();
			VDEP_SpawnPadBinding pad = arena.FindDesignatedRoundStartPad(
				binding.m_eAffiliation,
				binding.m_sTeamKey
			);
			if (!region || !pad)
				continue;
			region.m_Area.BeginQuery();
			if (!region.m_Area.IsValid()
				|| !region.m_Area.Contains(pad.GetCurrentPosition()))
			{
				PrintFormat(
					"VDEP_TEAM_SPAWN_AREA event=config_rejected reason=round_start_pad_outside_zone arena=%1 team=%2 pad=%3 region=%4",
					arena.m_sArenaKey,
					binding.GetDiagnosticKey(),
					pad.m_sPadKey,
					region.m_sRegionKey,
					level: LogLevel.ERROR
				);
				return false;
			}
		}
		return true;
	}

	protected bool RoundStartPadAccessOverlaps(
		VDEP_SpawnPadBinding first,
		VDEP_SpawnPadBinding second)
	{
		if (!first || !second)
			return false;
		if (first.m_bAllowTeamless && second.m_bAllowTeamless)
			return true;
		if (first.m_bAllowAllNamedTeams)
		{
			return second.m_bAllowAllNamedTeams
				|| (second.m_aAllowedTeamKeys
					&& !second.m_aAllowedTeamKeys.IsEmpty());
		}
		if (second.m_bAllowAllNamedTeams)
			return first.m_aAllowedTeamKeys
				&& !first.m_aAllowedTeamKeys.IsEmpty();
		if (!first.m_aAllowedTeamKeys || !second.m_aAllowedTeamKeys)
			return false;
		foreach (string teamKey : first.m_aAllowedTeamKeys)
		{
			if (second.m_aAllowedTeamKeys.Contains(teamKey))
				return true;
		}
		return false;
	}

	protected bool BuildPadExclusions(
		VDEP_SpawnArenaConfig arena,
		VDEP_ESpawnAffiliation requestingAffiliation,
		string requestingTeamKey,
		VDEP_ESpawnTiming timing,
		bool aiControlled,
		VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		if (arena.m_aNoSpawnAreas)
		{
			foreach (VDEP_NoSpawnAreaBinding noSpawnArea : arena.m_aNoSpawnAreas)
			{
				if (!noSpawnArea || !noSpawnArea.m_Area)
					continue;
				noSpawnArea.m_Area.BeginQuery();
				if (!noSpawnArea.m_Area.IsValid())
				{
					failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
					return false;
				}
				if (noSpawnArea.m_eMode
					== VDEP_ENoSpawnAreaMode.BLOCK_GENERAL_RANDOM)
				{
					query.m_aGeneralRandomExcludedAreas.Insert(
						noSpawnArea.m_Area
					);
					query.m_aExcludedAreas.Insert(noSpawnArea.m_Area);
				}
				else if (noSpawnArea.m_eMode
					== VDEP_ENoSpawnAreaMode.BLOCK_ALL_SPAWNS)
				{
					query.m_aExcludedAreas.Insert(noSpawnArea.m_Area);
				}
			}
		}

		if (!arena.m_aTeamBindings)
			return true;
		foreach (VDEP_TeamSpawnAreaBinding otherBinding : arena.m_aTeamBindings)
		{
			if (!otherBinding || !otherBinding.m_aRegions)
				continue;
			bool matchingBinding = otherBinding.Matches(
				requestingAffiliation,
				requestingTeamKey
			);
			foreach (VDEP_TeamSpawnRegionBinding otherRegion :
				otherBinding.m_aRegions)
			{
				if (!otherRegion || !otherRegion.m_Area)
					continue;
				bool matchingRoundStartOnly = matchingBinding
					&& timing == VDEP_ESpawnTiming.ROUND_START
					&& otherRegion.m_eRoundStartUsage
						== VDEP_ERoundStartRegionUsage.ROUND_START_ONLY;
				bool excludeRoundStartOnly = arena.m_ePolicy
						!= VDEP_ETeamSpawnAreaPolicy.DISABLED
					&& otherRegion.m_eRoundStartUsage
						== VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
					&& !matchingRoundStartOnly;
				// A region closed to this request's controller is excluded,
				// whichever team owns it, so nobody lands there by fallback.
				bool excludeClosed = arena.m_ePolicy != VDEP_ETeamSpawnAreaPolicy.DISABLED
					&& !otherRegion.AllowsController(aiControlled);
				if (!excludeRoundStartOnly && !excludeClosed
					&& (matchingBinding || !otherRegion.m_bExclusive))
				{
					continue;
				}
				otherRegion.m_Area.BeginQuery();
				if (!otherRegion.m_Area.IsValid())
				{
					failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
					return false;
				}
				query.m_aExcludedAreas.Insert(otherRegion.m_Area);
			}
		}
		return true;
	}

	// ROUND_START is a routing guarantee, even for an exact-pad request. The
	// pad remains explicitly selected, but its complete formation must fit in
	// the affiliation's one designated round-start region.
	protected bool ApplyRoundStartPadContainment(
		VDEP_SpawnArenaConfig arena,
		VDEP_PlayArea effectiveOverallArea,
		VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		if (!arena || !effectiveOverallArea || !query
			|| arena.m_ePolicy == VDEP_ETeamSpawnAreaPolicy.DISABLED
			|| !query.m_Binding || !query.m_Binding.m_aRegions)
		{
			failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING;
			return false;
		}

		VDEP_TeamSpawnRegionBinding designatedRegion;
		int designatedIndex = -1;
		foreach (int regionIndex, VDEP_TeamSpawnRegionBinding region :
			query.m_Binding.m_aRegions)
		{
			if (!region
				|| !region.IsEligibleForRequest(
					VDEP_ESpawnTiming.ROUND_START,
					query.m_bAIControlled))
			{
				continue;
			}
			if (designatedRegion)
			{
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				return false;
			}
			designatedRegion = region;
			designatedIndex = regionIndex;
		}
		if (!designatedRegion || !designatedRegion.m_Area || !designatedRegion.HasValidBatchSettings()
			|| designatedRegion.m_Area.IsOverallAreaProviderOnly())
		{
			failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_MISSING;
			return false;
		}

		designatedRegion.m_Area.BeginQuery();
		if (!designatedRegion.m_Area.IsValid())
		{
			failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
			return false;
		}
		VDEP_PlayAreaIntersection intersection =
			new VDEP_PlayAreaIntersection();
		intersection.Configure(
			effectiveOverallArea,
			designatedRegion.m_Area,
			designatedRegion.m_iRegionRevision
		);
		intersection.CaptureLatchedChildren();
		if (!intersection.IsValid()
			|| !AreasMayOverlap(effectiveOverallArea, designatedRegion.m_Area))
		{
			failure = VDEP_ESpawnFailure.NO_PLAYABLE_INTERIOR;
			return false;
		}

		VDEP_EffectiveSpawnRegionQuery effectiveRegion =
			new VDEP_EffectiveSpawnRegionQuery();
		effectiveRegion.m_Region = designatedRegion;
		if (designatedRegion.m_SourceEntity)
			effectiveRegion.m_Surface = designatedRegion.m_SourceEntity.CaptureSpawnSurface();
		effectiveRegion.m_Area = intersection;
		effectiveRegion.m_sRegionKey = designatedRegion.m_sRegionKey;
		effectiveRegion.m_vFacingDirection = designatedRegion.GetCurrentFacingDirection();
		effectiveRegion.m_InfantryBatchPolicy = designatedRegion.GetCurrentBatchPolicy(arena.m_BatchPolicy);
		effectiveRegion.m_iPriority = designatedRegion.m_iPriority;
		effectiveRegion.m_fPreferredThreatDistance =
			designatedRegion.m_fPreferredThreatDistance;
		effectiveRegion.m_bExclusive = designatedRegion.m_bExclusive;
		effectiveRegion.m_iAuthoringOrder = designatedIndex;
		effectiveRegion.m_iAreaSerial =
			intersection.GetQuerySnapshotSerial();

		query.m_Area = intersection;
		query.m_eStatus = VDEP_ETeamSpawnAreaStatus.BOUND;
		query.m_eSelectionRoute =
			VDEP_ETeamSpawnSelectionRoute.PRIORITY_SAFE;
		query.m_bTeamSpawnAreaApplied = true;
		query.m_iBindingRevision = query.m_Binding.m_iBindingRevision;
		query.m_iTeamSpawnAreaSerial =
			intersection.GetQuerySnapshotSerial();
		query.m_aRegions.Insert(effectiveRegion);
		return true;
	}

	protected bool BuildExclusions(
		VDEP_SpawnArenaConfig arena,
		VDEP_ESpawnAffiliation requestingAffiliation,
		string requestingTeamKey,
		VDEP_ESpawnTiming timing,
		bool aiControlled,
		VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		if (arena.m_aNoSpawnAreas)
		{
			foreach (VDEP_NoSpawnAreaBinding noSpawnArea : arena.m_aNoSpawnAreas)
			{
				if (!noSpawnArea || !noSpawnArea.m_Area)
					continue;
				noSpawnArea.m_Area.BeginQuery();
				if (!noSpawnArea.m_Area.IsValid())
				{
					failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
					return false;
				}
				if (noSpawnArea.m_eMode
					== VDEP_ENoSpawnAreaMode.BLOCK_ALL_SPAWNS)
				{
					query.m_aExcludedAreas.Insert(noSpawnArea.m_Area);
				}
				else if (noSpawnArea.m_eMode
					== VDEP_ENoSpawnAreaMode.BLOCK_GENERAL_RANDOM)
				{
					query.m_aGeneralRandomExcludedAreas.Insert(
						noSpawnArea.m_Area
					);
					if (!query.m_Binding)
						query.m_aExcludedAreas.Insert(noSpawnArea.m_Area);
				}
				else
				{
					failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
					return false;
				}
			}
		}

		if (!arena.m_aTeamBindings)
			return true;

		foreach (VDEP_TeamSpawnAreaBinding otherBinding : arena.m_aTeamBindings)
		{
			if (!otherBinding || !otherBinding.m_aRegions)
			{
				continue;
			}
			bool matchingBinding = otherBinding.Matches(
				requestingAffiliation,
				requestingTeamKey
			);

			foreach (VDEP_TeamSpawnRegionBinding otherRegion : otherBinding.m_aRegions)
			{
				if (!otherRegion || !otherRegion.m_Area)
				{
					continue;
				}
				bool matchingRoundStartOnly = matchingBinding
					&& timing == VDEP_ESpawnTiming.ROUND_START
					&& otherRegion.m_eRoundStartUsage
						== VDEP_ERoundStartRegionUsage.ROUND_START_ONLY;
				bool excludeRoundStartOnly = arena.m_ePolicy
						!= VDEP_ETeamSpawnAreaPolicy.DISABLED
					&& otherRegion.m_eRoundStartUsage
						== VDEP_ERoundStartRegionUsage.ROUND_START_ONLY
					&& !matchingRoundStartOnly;
				// A region closed to this request's controller is excluded,
				// whichever team owns it, so nobody lands there by fallback.
				bool excludeClosed = arena.m_ePolicy != VDEP_ETeamSpawnAreaPolicy.DISABLED
					&& !otherRegion.AllowsController(aiControlled);
				if (!excludeRoundStartOnly && !excludeClosed
					&& (matchingBinding || !otherRegion.m_bExclusive))
				{
					continue;
				}
				otherRegion.m_Area.BeginQuery();
				if (!otherRegion.m_Area.IsValid())
				{
					failure = VDEP_ESpawnFailure.EFFECTIVE_AREA_INVALID;
					return false;
				}
				query.m_aExcludedAreas.Insert(otherRegion.m_Area);
			}
		}

		return true;
	}

	protected string GetAffiliationDiagnosticKey(
		VDEP_ESpawnAffiliation affiliation,
		string teamKey)
	{
		if (affiliation == VDEP_ESpawnAffiliation.TEAMLESS)
			return "teamless";
		return teamKey;
	}

	// The actor profile already enforces its cylinder/tolerance clearance from
	// every effective-area edge. Only the additional inset needed to reach the
	// configured overall spawn-origin buffer is applied here; team-region edges
	// retain the ordinary actor clearance.
	protected VDEP_PlayArea BuildEffectiveOverallArea(
		VDEP_PlayArea overallArea,
		VDEP_SpawnActorProfile actorProfile,
		float overallBoundaryBuffer)
	{
		float actorClearance = actorProfile.GetBoundaryClearance();
		float requiredOverallClearance = Math.Max(
			overallBoundaryBuffer,
			actorClearance
		);
		float additionalInset = Math.Max(
			requiredOverallClearance - actorClearance,
			0
		);
		if (additionalInset <= 0.001)
			return overallArea;

		VDEP_PlayAreaInset insetArea = new VDEP_PlayAreaInset();
		insetArea.Configure(overallArea, additionalInset);
		return insetArea;
	}

	// Bounding circles can only prove that two areas are disjoint.  For
	// ambiguous overlaps a routed team region also needs a witness from
	// FindTeamSpawnWitness; the ordinary area, exclusion, edge-clearance, and
	// physical checks remain authoritative.
	protected bool AreasMayOverlap(VDEP_PlayArea first, VDEP_PlayArea second)
	{
		if (!first || !second)
			return false;

		float enclosingDistance = first.GetBoundingRadius()
			+ second.GetBoundingRadius();
		return vector.DistanceSqXZ(first.GetCentre(), second.GetCentre())
			<= enclosingDistance * enclosingDistance + 0.001;
	}

	protected bool ResolveNamedPositions(
		VDEP_TeamSpawnAreaBinding binding,
		VDEP_EffectiveSpawnAreaQuery query,
		out VDEP_ESpawnFailure failure)
	{
		failure = VDEP_ESpawnFailure.NONE;
		array<string> seedNames = {};
		array<string> anchorNames = {};
		binding.GetInteriorSeedNames(seedNames);
		binding.GetFallbackAnchorNames(anchorNames);
		if (seedNames.IsEmpty() && anchorNames.IsEmpty())
			return true;

		BaseWorld world = null;
		if (GetGame())
			world = GetGame().GetWorld();
		if (!world)
		{
			failure = VDEP_ESpawnFailure.SERVICE_NOT_READY;
			return false;
		}

		foreach (string seedName : seedNames)
		{
			IEntity seed = world.FindEntityByName(seedName);
			if (!seed)
			{
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				return false;
			}
			vector seedPosition = seed.GetOrigin();
			if (!query.m_Area.Contains(seedPosition))
			{
				if (binding.IsPositionOnlyInInactiveRegions(
					query.m_eTiming,
					query.m_bAIControlled,
					seedPosition))
				{
					continue;
				}
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				return false;
			}
			if (query.IsPositionExcluded(seedPosition))
			{
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				return false;
			}
			query.m_aInteriorSeeds.Insert(seedPosition);
		}

		foreach (string anchorName : anchorNames)
		{
			IEntity anchor = world.FindEntityByName(anchorName);
			if (!anchor)
			{
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				return false;
			}
			vector anchorPosition = anchor.GetOrigin();
			if (!query.m_Area.Contains(anchorPosition))
			{
				if (binding.IsPositionOnlyInInactiveRegions(
					query.m_eTiming,
					query.m_bAIControlled,
					anchorPosition))
				{
					continue;
				}
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				return false;
			}
			if (query.IsPositionExcluded(anchorPosition))
			{
				failure = VDEP_ESpawnFailure.TEAM_SPAWN_AREA_INVALID;
				return false;
			}
			query.m_aFallbackAnchors.Insert(anchorPosition);
		}

		return true;
	}
}
