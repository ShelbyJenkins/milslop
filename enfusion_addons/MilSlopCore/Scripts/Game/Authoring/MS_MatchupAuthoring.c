enum MS_EPlaylistTimeOverride
{
	INHERIT = 0,
	CONTINUE_CURRENT_TIME,
	FIXED_TIME,
	RANDOM_TIME
}

// Inherit applies the global weather; other choices author this matchup's weather.
enum MS_EPlaylistWeatherOverride
{
	INHERIT = 0,
	FIXED_STATE = 3,
	RANDOM_STATE = 4,
	TRANSITIONS = 5
}

// Authoring entities are not guaranteed to participate in BaseWorld's active
// spatial-entity query (PolylineShapeEntity is a notable example). Every Mil Slop
// semantic entity registers here instead, and the compiler builds its node
// tree from this list without scanning the entire world.
class MS_AuthoringSemanticRegistry
{
	protected static ref array<IEntity> s_aRuntimeEntities = {};

	static void Register(IEntity entity)
	{
		if (entity && s_aRuntimeEntities.Find(entity) == -1)
			s_aRuntimeEntities.Insert(entity);
	}

	static void Unregister(IEntity entity)
	{
		if (!entity)
			return;
		int index = s_aRuntimeEntities.Find(entity);
		if (index != -1)
			s_aRuntimeEntities.Remove(index);
	}

	static int Collect(
		BaseWorld world,
		notnull array<IEntity> outEntities)
	{
		outEntities.Clear();
		for (int index = s_aRuntimeEntities.Count() - 1; index >= 0; index--)
		{
			IEntity entity = s_aRuntimeEntities[index];
			if (!entity || entity.IsDeleted())
			{
				s_aRuntimeEntities.Remove(index);
				continue;
			}
			if (world && entity.GetWorld() != world)
				continue;
			outEntities.Insert(entity);
		}
		return outEntities.Count();
	}
}

// Workbench unlinks the prefab parts of everything placed below a prefab
// instance whenever it reloads a file that instance uses, so the areas that
// hold matchups and props are never prefab instances.
class MS_AreaPrefabGuard
{
	static bool IsPrefabInstance(IEntity area, IEntitySource src)
	{
		if (!src || !src.GetAncestor())
			return false;
		PrintFormat("MS_AUTHORING event=area_is_prefab_instance area=%1: arenas and warm-up areas must not be prefab instances. Copy an existing one or place its class from the Create tab.",
			area.GetName(), level: LogLevel.ERROR);
		return true;
	}
}

[EntityEditorProps(visible: false)]
class MS_ArenaEntityClass : RV_ZonePolylineEntityClass
{
}

// Shared arena identity and ownership. Place one of the two concrete variants.
class MS_ArenaEntity : RV_ZonePolylineEntity
{
	[Attribute("", UIWidgets.EditBox, "Player-facing arena name. Required once the arena has an effective matchup; not runtime identity.", category: "Mil Slop/Arena")]
	protected string m_sDisplayName;

	[Attribute("1", UIWidgets.EditBox, "Minimum supported participant count. Maximum capacity is inherited from the host.", "0 128 1", category: "Mil Slop/Arena")]
	protected int m_iMinimumPlayers;

	protected bool m_bPrefabInstance;

	void MS_ArenaEntity(IEntitySource src, IEntity parent)
	{
		MS_AuthoringSemanticRegistry.Register(this);
		m_bPrefabInstance = MS_AreaPrefabGuard.IsPrefabInstance(this, src);
	}

	void ~MS_ArenaEntity()
	{
		MS_AuthoringSemanticRegistry.Unregister(this);
	}

	string GetDisplayName()
	{
		return m_sDisplayName;
	}

	int GetMinimumPlayers()
	{
		return m_iMinimumPlayers;
	}

	bool IsPrefabInstance()
	{
		return m_bPrefabInstance;
	}

	RV_ZoneConfigurationComponent GetZoneConfiguration()
	{
		return RV_ZoneConfigurationComponent.Cast(
			FindComponent(RV_ZoneConfigurationComponent)
		);
	}

	// The Zone ID on this entity's RV configuration; empty when it has none.
	string GetZoneId()
	{
		RV_ZoneConfigurationComponent configuration = GetZoneConfiguration();
		if (!configuration)
			return "";
		return configuration.GetZoneId();
	}

	bool IsMetadataValid()
	{
		return !m_sDisplayName.IsEmpty() && m_iMinimumPlayers >= 0;
	}

	// The arena that owns an entity: its nearest MS_ArenaEntity ancestor.
	static MS_ArenaEntity FindOwningArena(IEntity descendant)
	{
		IEntity ancestor;
		if (descendant)
			ancestor = descendant.GetParent();
		while (ancestor)
		{
			MS_ArenaEntity arena = MS_ArenaEntity.Cast(ancestor);
			if (arena)
				return arena;
			ancestor = ancestor.GetParent();
		}
		return null;
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Closed Mil Slop arena. Is Closed must be checked. The polygon is its RainbowVeil boundary.", color: "255 155 70 255")]
class MS_ArenaEntityClosedClass : MS_ArenaEntityClass {}

class MS_ArenaEntityClosed : MS_ArenaEntity {}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Path Mil Slop arena. Is Closed must be unchecked. Draw the line along the route; its RainbowVeil walls stand Half Width either side, with flat ends at the first and last points.", color: "255 155 70 255")]
class MS_ArenaEntityPathClass : MS_ArenaEntityClass {}

class MS_ArenaEntityPath : MS_ArenaEntity
{
	override bool IsPath() { return true; }
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Straight Mil Slop arena. Is Closed must be unchecked. Two points set a world-spanning wall's position and heading. Use MS_SpawnAreaStraight for finite spawn bounds.", color: "255 120 200 255")]
class MS_ArenaEntityStraightClass : MS_ArenaEntityClass {}

class MS_ArenaEntityStraight : MS_ArenaEntity
{
	override bool IsStraightWall() { return true; }

	bool BuildSpawnArea(out RV_ZoneShape shape, out string failure, bool required = true)
	{
		MS_SpawnAreaStraightEntity area;
		IEntity child = GetChildren();
		while (child)
		{
			MS_SpawnAreaStraightEntity candidate = MS_SpawnAreaStraightEntity.Cast(child);
			if (candidate)
			{
				if (area)
				{
					failure = "straight_arena_has_multiple_spawn_areas";
					return false;
				}
				area = candidate;
			}
			child = child.GetSibling();
		}
		// Explicit team regions already bound their searches. A supplied arena
		// area still constrains them and must remain valid, even when optional.
		if (!area && !required)
			return true;
		RV_ZonePolygon polygon;
		if (!area || !RV_PolygonFootprint.BuildShape(area, polygon))
		{
			failure = "straight_arena_requires_valid_MS_SpawnAreaStraight";
			return false;
		}
		shape = polygon.CreateSnapshot();
		return shape && shape.IsValid();
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Closed spawn-area polygon for a straight arena. Bounds spawn searches only; never creates RainbowVeil walls or rule edges.", color: "120 220 110 255")]
class MS_SpawnAreaStraightEntityClass : PolylineShapeEntityClass {}

class MS_SpawnAreaStraightEntity : PolylineShapeEntity {}

enum MS_EPlaylistEntryActivation
{
	DISABLED = 0,
	ENABLED = 1
}

// Maps RainbowVeil's replicated override key back to the matchup entity that
// hosts the override. The key is the effective matchup id, scoped to the
// owning arena's zone id; proxies resolve through this while the authority
// hands RainbowVeil the entity directly.
class MS_MatchupOverrideResolver : RV_OverrideHostResolver
{
	override IEntity Resolve(BaseWorld world, string zoneId, string overrideKey)
	{
		if (zoneId.IsEmpty() || overrideKey.IsEmpty())
			return null;
		array<IEntity> semanticEntities = {};
		MS_AuthoringSemanticRegistry.Collect(world, semanticEntities);
		foreach (IEntity entity : semanticEntities)
		{
			MS_MatchupEntity matchup = MS_MatchupEntity.Cast(entity);
			if (!matchup)
				continue;
			MS_ArenaEntity arena = matchup.FindOwningArena();
			if (!arena || arena.GetZoneId() != zoneId)
				continue;
			if (matchup.ResolveEffectiveMatchupId() == overrideKey)
				return matchup;
		}
		return null;
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Settings every matchup shares. Place a game mode's matchup instead: its type is the mode the enclosing arena rotates to, with its teams, warm-up area and environment beneath it. Edit the RainbowVeil Settings child to override individual arena settings; reset a property to inherit again.", color: "90 190 255 255", style: "box", insertable: false)]
class MS_MatchupEntityClass : GenericEntityClass
{
}

class MS_MatchupEntity : GenericEntity
{
	protected static bool s_bOverrideResolverRegistered;

	[Attribute("", UIWidgets.EditBox, "Optional stable matchup ID: lowercase letters and digits, with dashes or underscores after the first character; unique world-wide. Blank derives <zone id>-<mode rules name>, such as argent-timed-team-deathmatch. Set it only when one arena runs the same mode twice.", category: "Mil Slop/Matchup")]
	protected string m_sMatchupId;

	[Attribute("", UIWidgets.ResourceNamePicker, "Complete start announcement: content, formatting and timing are authored in this layout. Create an inheriting layout to override them. Blank shows no announcement.", params: "layout", category: "Mil Slop/Matchup")]
	protected ResourceName m_rStartMessageLayout;
	ResourceName GetStartMessageLayout() { return m_rStartMessageLayout; }

	[Attribute("", UIWidgets.ResourceNamePicker, "Full-screen image behind the match intro during loading. Leave blank to use the shared loading screen.", params: "edds", category: "Mil Slop/Matchup")]
	protected ResourceName m_rLoadingScreenImage;
	ResourceName GetLoadingScreenImage() { return m_rLoadingScreenImage; }

	[Attribute("", UIWidgets.EditBox, "Optional place name above the coordinates on the loading screen. Leave blank to omit the name.", category: "Mil Slop/Matchup")]
	protected string m_sLoadingScreenLocation;
	string GetLoadingScreenLocation() { return m_sLoadingScreenLocation.Trim(); }

	[Attribute("0", UIWidgets.ComboBox, "Disabled matchups and everything beneath them are excluded from normal rotation. Use Play Matchup to launch a selection without changing activation.", "", ParamEnumArray.FromEnum(MS_EPlaylistEntryActivation), category: "Mil Slop/Matchup")]
	protected MS_EPlaylistEntryActivation m_eActivation;

	[Attribute("0", UIWidgets.EditBox, "Playlist order, ascending, then Matchup ID. Disable Shuffle Playlist on the world root to play in this order.", "0 100000 1", category: "Mil Slop/Matchup")]
	protected int m_iRotationOrder;

	[Attribute("1", UIWidgets.EditBox, "Turns this matchup gets per shuffled cycle, which sets its odds against the others: 2 plays twice per cycle, 0.5 every other cycle. Ignored when Shuffle Playlist is off.", "0.01 100 0.01", category: "Mil Slop/Matchup")]
	protected float m_fWeight;

	[Attribute("1", UIWidgets.EditBox, "Completed selections before this matchup is preferred again. Relaxed when every remaining compatible matchup in the cycle is cooling down.", "0 100 1", category: "Mil Slop/Matchup")]
	protected int m_iCooldownMatches;

	[Attribute("0", UIWidgets.EditBox, "Minimum connected humans required, including on an empty server. Zero uses the arena's limit.", "0 128 1", category: "Mil Slop/Matchup")]
	protected int m_iMinimumPlayers;

	[Attribute("1", UIWidgets.EditBox, "Core warm-up area (MS_WarmUpArea id) this matchup stages in. Required: zero or an unauthored id fails compilation.", "0 100000 1", category: "Mil Slop/Matchup")]
	protected int m_iWarmupAreaId;

	[Attribute("-1", UIWidgets.EditBox, "Preparing countdown in seconds. -1 inherits the world warm-up duration; zero skips the countdown.", "-1 300 1", category: "Mil Slop/Matchup/Timing")]
	protected int m_iWarmupSeconds;

	[Attribute("-1", UIWidgets.EditBox, "Live match length in seconds. -1 uses the mode's standard length; otherwise use 1 to 7200.", "-1 7200 1", category: "Mil Slop/Matchup/Timing")]
	protected int m_iTimeLimitSeconds;

	[Attribute("0", UIWidgets.ComboBox, "Match time of day for this matchup. Inherit uses the host world's global default.", "", ParamEnumArray.FromEnum(MS_EPlaylistTimeOverride), category: "Mil Slop/Matchup/Time")]
	protected MS_EPlaylistTimeOverride m_eTimeOverride;

	[Attribute("12:00", UIWidgets.EditBox, "Clock time, as HH:MM, for Fixed time.", category: "Mil Slop/Matchup/Time")]
	protected string m_sFixedTime;

	[Attribute("06:00", UIWidgets.EditBox, "Earliest start, as HH:MM, for Random time.", category: "Mil Slop/Matchup/Time")]
	protected string m_sRandomEarliestStart;

	[Attribute("18:00", UIWidgets.EditBox, "Latest start, as HH:MM, for Random time. A latest start before the earliest wraps past midnight.", category: "Mil Slop/Matchup/Time")]
	protected string m_sRandomLatestStart;

	[Attribute("0", UIWidgets.ComboBox, "Calendar date, independent of the clock-time override. Inherit uses the global date; Fixed date changes month/day and keeps the world's year.", "", ParamEnumArray.FromEnum(MS_EMatchDateBehavior), category: "Mil Slop/Matchup/Time")]
	protected MS_EMatchDateBehavior m_eDateOverride;

	[Attribute("6", UIWidgets.EditBox, "Month used for Fixed date (January = 1, December = 12).", "1 12 1", category: "Mil Slop/Matchup/Time")]
	protected int m_iTimeMonth;

	[Attribute("1", UIWidgets.EditBox, "Day of the month used for Fixed date. Must exist in the selected month and the world's year.", "1 31 1", category: "Mil Slop/Matchup/Time")]
	protected int m_iTimeDay;

	[Attribute("0", UIWidgets.CheckBox, "Enable this matchup's Time scale. Otherwise use the global rate, independently of clock time and date.", category: "Mil Slop/Matchup/Time")]
	protected bool m_bOverrideTimeScale;

	[Attribute("1", UIWidgets.EditBox, "World clock speed when Override time scale is enabled: 0 freezes time, 0.5 is half speed, 1 is real time, and 12 is twelve times real time. Match countdowns are unaffected.", "0 12 0.1", category: "Mil Slop/Matchup/Time")]
	protected float m_fTimeScale;

	[Attribute("0", UIWidgets.ComboBox, "Match weather for this matchup. Inherit uses the host world's global default.", "", ParamEnumArray.FromEnum(MS_EPlaylistWeatherOverride), category: "Mil Slop/Matchup/Weather")]
	protected MS_EPlaylistWeatherOverride m_eWeatherOverride;

	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Weather for Fixed state. In Transitions, this weather holds from warm-up until the first period starts. New custom files require Plugins > Mil Slop Weather > Refresh Weather Catalog, then save. Shared Mil Slop presets are included after the first refresh.", "conf", category: "Mil Slop/Matchup/Weather")]
	protected ResourceName m_rWeatherConfig;

	[Attribute("", UIWidgets.Object, "Weighted presets for Random state. Drawn once when this matchup is selected and held through warm-up and play.", category: "Mil Slop/Matchup/Weather")]
	protected ref array<ref MS_MatchWeatherCandidate> m_aWeatherCandidates;
	array<ref MS_MatchWeatherCandidate> GetWeatherCandidates() { return m_aWeatherCandidates; }

	[Attribute("-1", UIWidgets.EditBox, "Wind FROM compass degrees: 0 North, 90 East, 180 South, 270 West, held for the whole round. An explicit direction overrides the global direction even when weather is Inherit. -1 inherits the global direction with Inherit weather, otherwise takes the weather config's direction at round start. Wind speed remains weather-driven.", "-1 359 1", category: "Mil Slop/Matchup/Weather")]
	protected int m_iWeatherWindDirection;
	int GetWeatherWindDirection() { return m_iWeatherWindDirection; }

	[Attribute("", UIWidgets.Object, "List weather changes by increasing Start Seconds. Each target holds until the next change or match end.", category: "Mil Slop/Matchup/Weather")]
	protected ref array<ref MS_MatchWeatherPeriod> m_aWeatherPeriods;

	ResourceName GetWeatherConfig() { return m_rWeatherConfig; }
	array<ref MS_MatchWeatherPeriod> GetWeatherPeriods() { return m_aWeatherPeriods; }

	[Attribute("", UIWidgets.Object, "Sea conditions for this matchup. Inherit uses the global sea default independently of sky weather. Choose an authored static condition or live-match transitions to override it.", category: "Mil Slop/Matchup/Weather/Sea")]
	protected ref MS_MatchSeaSpec m_Sea;

	MS_MatchSeaSpec GetSea() { return m_Sea; }

	void MS_MatchupEntity(IEntitySource src, IEntity parent)
	{
		MS_AuthoringSemanticRegistry.Register(this);
		// One resolver serves every matchup; the registry is idempotent per
		// instance, so guard here instead of registering once per entity.
		if (!s_bOverrideResolverRegistered)
		{
			RV_OverrideHostRegistry.Register(new MS_MatchupOverrideResolver());
			s_bOverrideResolverRegistered = true;
		}
	}

	void ~MS_MatchupEntity()
	{
		MS_AuthoringSemanticRegistry.Unregister(this);
	}

	MS_EPlaylistEntryActivation GetActivation()
	{
		return m_eActivation;
	}

	bool IsAuthoringEnabled()
	{
		return GetActivation() != MS_EPlaylistEntryActivation.DISABLED;
	}

	// The explicit id only; blank means the compiler derives one.
	string GetMatchupId() { return m_sMatchupId; }
	// The mode this matchup's type plays.
	MS_AuthoredModeFactory CreateModeFactory() { return null; }
	// Names of the mode and its rules for logs, results and derived matchup IDs.
	string GetModeId() { return ""; }
	string GetRulesetId() { return ""; }
	int GetMinimumTeams() { return 1; }
	int GetMaximumTeams() { return 256; }
	bool RequiresBotConvene() { return false; }
	bool UsesIndividualSpawns() { return false; }
	bool ValidateModeAuthoring(out string failureReason) { failureReason = ""; return true; }
	int GetRotationOrder() { return m_iRotationOrder; }
	float GetWeight() { return m_fWeight; }
	int GetCooldownMatches() { return m_iCooldownMatches; }
	int GetMinimumPlayers() { return m_iMinimumPlayers; }
	int GetWarmupAreaId() { return m_iWarmupAreaId; }
	int ResolveWarmupSeconds(int globalSeconds)
	{
		if (m_iWarmupSeconds == -1)
			return globalSeconds;
		return m_iWarmupSeconds;
	}
	int ResolveTimeLimitSeconds(int globalSeconds)
	{
		if (m_iTimeLimitSeconds == -1)
			return globalSeconds;
		return m_iTimeLimitSeconds;
	}
	MS_EPlaylistTimeOverride GetTimeOverride() { return m_eTimeOverride; }
	string GetFixedTime() { return m_sFixedTime; }
	string GetRandomEarliestStart() { return m_sRandomEarliestStart; }
	string GetRandomLatestStart() { return m_sRandomLatestStart; }
	MS_EMatchDateBehavior GetDateOverride() { return m_eDateOverride; }
	int GetTimeMonth() { return m_iTimeMonth; }
	int GetTimeDay() { return m_iTimeDay; }
	bool HasTimeScaleOverride() { return m_bOverrideTimeScale; }
	float GetTimeScale() { return m_fTimeScale; }
	MS_EPlaylistWeatherOverride GetWeatherOverride()
	{
		return m_eWeatherOverride;
	}
	string GetWeatherStateId() { return MS_MatchWeatherPresets.StateId(m_rWeatherConfig); }
	// The arena this matchup belongs to: its nearest MS_ArenaEntity ancestor.
	MS_ArenaEntity FindOwningArena()
	{
		return MS_ArenaEntity.FindOwningArena(this);
	}

	// The explicit id, or <zoneId>-<rules name> from the owning arena. Empty
	// for an orphan without an explicit id.
	string ResolveEffectiveMatchupId()
	{
		if (!m_sMatchupId.IsEmpty())
			return m_sMatchupId;
		MS_ArenaEntity arena = FindOwningArena();
		if (!arena)
			return "";
		return MS_AuthoringContractCompiler.BuildDerivedMatchupId(
			arena.GetZoneId(),
			GetRulesetId()
		);
	}

	bool IsValid(out string reason)
	{
		reason = "";
		if ((!m_sMatchupId.IsEmpty()
				&& !MS_AuthoringContractCompiler.IsValidMatchupId(m_sMatchupId))
			|| GetModeId().IsEmpty() || GetRulesetId().IsEmpty()
			|| m_iRotationOrder < 0
			|| m_iCooldownMatches < 0
			|| m_iMinimumPlayers < 0
			|| m_iWarmupSeconds < -1 || m_iWarmupSeconds > 300
			|| (m_iTimeLimitSeconds != -1
				&& (m_iTimeLimitSeconds < 1 || m_iTimeLimitSeconds > 7200)))
		{
			return false;
		}
		if (!MS_PlaylistEntry.IsWeightValid(m_fWeight))
		{
			reason = string.Format("Weight %1 must be between 0.01 and 100", m_fWeight);
			return false;
		}
		if (m_bOverrideTimeScale && !MS_MatchEnvironmentResolver.IsTimeScaleValid(m_fTimeScale))
		{
			reason = string.Format("Time scale %1 must be between 0 and 12", m_fTimeScale);
			return false;
		}
		if (!MS_MatchEnvironmentResolver.IsDateSpecValid(m_eDateOverride, m_iTimeMonth, m_iTimeDay))
		{
			reason = string.Format("Invalid date override %1 (month %2, day %3)", m_eDateOverride, m_iTimeMonth, m_iTimeDay);
			return false;
		}
		MS_MatchTimeSpec time;
		if (!MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistTimeOverride(
			m_eTimeOverride, m_sFixedTime, m_sRandomEarliestStart, m_sRandomLatestStart, time, reason))
			return false;

		MS_MatchWeatherSpec weather;
		return MS_ScenarioMatchEnvironmentAuthoring.CompilePlaylistWeatherOverride(
			m_eWeatherOverride, GetWeatherStateId(), weather, reason, m_aWeatherPeriods, m_aWeatherCandidates);
	}
}

// Resolves the faction key of a reusable Mil Slop team prefab without
// importing Mil Slop types: generic container reads only, mirroring the
// mechanics of MS_TeamEntity.TryReadFactionKey. Results are cached per
// resource because the compiler re-runs on every world invalidation.
class MS_TeamPrefabIdentity
{
	protected static ref map<string, string> s_mResolvedTeamKeys =
		new map<string, string>();

	static bool TryReadTeamKey(ResourceName teamPrefab, out string teamKey)
	{
		teamKey = "";
		if (teamPrefab.IsEmpty())
			return false;
		if (s_mResolvedTeamKeys.Find(teamPrefab, teamKey))
			return !teamKey.IsEmpty();

		string resolvedKey = "";
		ResourceName factionConfig;
		Resource prefabResource = BaseContainerTools.LoadContainer(teamPrefab);
		if (prefabResource && prefabResource.IsValid())
		{
			BaseContainer prefabContainer =
				prefabResource.GetResource().ToBaseContainer();
			if (prefabContainer)
				prefabContainer.Get("m_rNativeFactionConfig", factionConfig);
		}
		if (!factionConfig.IsEmpty())
		{
			Resource factionResource = BaseContainerTools.LoadContainer(
				factionConfig
			);
			if (factionResource && factionResource.IsValid())
			{
				BaseContainer factionContainer =
					factionResource.GetResource().ToBaseContainer();
				if (factionContainer)
					factionContainer.Get("FactionKey", resolvedKey);
			}
		}

		s_mResolvedTeamKeys.Set(teamPrefab, resolvedKey);
		teamKey = resolvedKey;
		return !teamKey.IsEmpty();
	}
}

// Where a team's members spawn during combat. The dropdown makes the choice
// explicit: random-in-arena is a deliberate setting, never a silent fallback
// from missing zone authoring.
enum MS_ETeamSpawnMode
{
	AUTHORED_ZONES = 0,
	RANDOM_IN_ARENA = 1
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "One participating team for the enclosing matchup: its reusable Mil Slop team prefab, population share, warm-up geo marker and spawn policy. Team identity is the prefab's faction key.", color: "90 190 255 255", style: "box")]
class MS_MatchupTeamEntityClass : GenericEntityClass
{
}

class MS_MatchupTeamEntity : GenericEntity
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Reusable Mil Slop team prefab this team seats. Required; its faction key is the team's identity and must be unique within the matchup.", "et", category: "Mil Slop/Team")]
	protected ResourceName m_rTeamPrefab;

	[Attribute("0", UIWidgets.EditBox, "Geo marker id within the matchup's warm-up area. Required and distinct per team when the area has markers; ignored for markerless areas, which assign teams automatically.", "0 100000 1", category: "Mil Slop/Team")]
	protected int m_iWarmupAreaTeamGeoId;

	[Attribute("0.5", UIWidgets.EditBox, "Fraction of the connected players this team seats. All team ratios of one matchup must sum to 1.", "0.01 1 0.01", category: "Mil Slop/Team")]
	protected float m_fPlayerRatio;

	[Attribute("7", UIWidgets.EditBox, "Stable bot slots that backfill vacant human seats.", "0 128 1", category: "Mil Slop/Team")]
	protected int m_iReplacementBotCount;

	[Attribute("0", UIWidgets.EditBox, "Cap on the human seats replacement bots may backfill. Zero backfills up to the team's derived hard limit.", "0 128 1", category: "Mil Slop/Team")]
	protected int m_iBotBackfillLimit;

	[Attribute("1", UIWidgets.ComboBox, "Authored zones spawns this team only in its enabled spawn-zone descendants, which it then requires; random-in-arena spawns it anywhere in the arena and forbids spawn zones. Mismatched authoring fails compilation.", "", ParamEnumArray.FromEnum(MS_ETeamSpawnMode), category: "Mil Slop/Team")]
	protected MS_ETeamSpawnMode m_eSpawnMode;

	[Attribute("0", UIWidgets.ComboBox, "What to do when every spawn zone is temporarily full. Waiting is the safe default.", "", ParamEnumArray.FromEnum(VDEP_ETeamSpawnCapacityBehavior), category: "Mil Slop/Team")]
	protected VDEP_ETeamSpawnCapacityBehavior m_eCapacityBehavior;

	[Attribute("", UIWidgets.ResourceNamePicker, "Character the men on this team spawn as, players and bots, with their own face. Blank uses the team's faction kit. Set both characters or neither.", "et", category: "Mil Slop/Team/Loadout")]
	protected ResourceName m_rMenCharacterPrefab;

	[Attribute("", UIWidgets.ResourceNamePicker, "Character the women on this team spawn as.", "et", category: "Mil Slop/Team/Loadout")]
	protected ResourceName m_rWomenCharacterPrefab;

	void MS_MatchupTeamEntity(IEntitySource src, IEntity parent)
	{
		MS_AuthoringSemanticRegistry.Register(this);
	}

	void ~MS_MatchupTeamEntity()
	{
		MS_AuthoringSemanticRegistry.Unregister(this);
	}

	bool TryResolveTeamKey(out string teamKey)
	{
		return MS_TeamPrefabIdentity.TryReadTeamKey(m_rTeamPrefab, teamKey);
	}

	int GetWarmupAreaTeamGeoId() { return m_iWarmupAreaTeamGeoId; }
	float GetPlayerRatio() { return m_fPlayerRatio; }
	int GetReplacementBotCount() { return m_iReplacementBotCount; }
	int GetBotBackfillLimit() { return m_iBotBackfillLimit; }
	MS_ETeamSpawnMode GetSpawnMode() { return m_eSpawnMode; }
	VDEP_ETeamSpawnCapacityBehavior GetCapacityBehavior()
	{
		return m_eCapacityBehavior;
	}
	ResourceName GetMenCharacterPrefab() { return m_rMenCharacterPrefab; }
	ResourceName GetWomenCharacterPrefab() { return m_rWomenCharacterPrefab; }

	bool IsPopulationValid()
	{
		return m_fPlayerRatio > 0
			&& m_fPlayerRatio <= 1
			&& m_iReplacementBotCount >= 0
			&& m_iBotBackfillLimit >= 0;
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Closed spawn-zone polygon for the enclosing team, which must use Authored Zones. Team association is hierarchy alone.", color: "255 190 80 255")]
class MS_TeamSpawnZoneEntityClass : VDEP_TeamSpawnRegionEntityClass
{
}

class MS_TeamSpawnZoneEntity : VDEP_TeamSpawnRegionEntity
{
	[Attribute("0", UIWidgets.CheckBox, "Enable this spawn zone. Disabled starter zones are inert; an enabled zone needs a team above it.", category: "Spawn Settings")]
	protected bool m_bEnabled;

	void MS_TeamSpawnZoneEntity(IEntitySource src, IEntity parent)
	{
		MS_AuthoringSemanticRegistry.Register(this);
	}

	void ~MS_TeamSpawnZoneEntity()
	{
		MS_AuthoringSemanticRegistry.Unregister(this);
	}

	bool IsEnabled()
	{
		return m_bEnabled;
	}

	bool ValidateAuthoringZone()
	{
		VDEP_TeamSpawnRegionBinding binding;
		string bindingFailure;
		if (!TryBuildBinding(0, binding, bindingFailure)
			|| !binding || !binding.m_Area)
		{
			return false;
		}
		binding.m_Area.BeginQuery();
		return binding.m_Area.IsValid();
	}

	bool SupportsOrdinaryRespawns()
	{
		VDEP_TeamSpawnRegionBinding binding;
		string failureReason;
		return TryBuildBinding(0, binding, failureReason) && binding
			&& binding.IsEligibleForTiming(VDEP_ESpawnTiming.STANDARD);
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Closed no-spawn polygon for the enclosing matchup. Choose whether it blocks general-random routes or every spawn route; an active zone needs a matchup above it.", color: "255 215 40 255")]
class MS_NoSpawnZoneEntityClass : VDEP_NoSpawnRegionEntityClass
{
}

class MS_NoSpawnZoneEntity : VDEP_NoSpawnRegionEntity
{
	void MS_NoSpawnZoneEntity(IEntitySource src, IEntity parent)
	{
		MS_AuthoringSemanticRegistry.Register(this);
	}

	void ~MS_NoSpawnZoneEntity()
	{
		MS_AuthoringSemanticRegistry.Unregister(this);
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Sound-map spawn filter for the enclosing Random In Arena team, including a Free for All team: its humans and bots spawn only where the arena meets every minimum set. At most one per team. The server stops at start if no valid spawn passes.", color: "120 200 90 255")]
class MS_RandomSpawnFilterEntityClass : GenericEntityClass
{
}

class MS_RandomSpawnFilterEntity : GenericEntity
{
	[Attribute("0.5", UIWidgets.EditBox, "Minimum forest value, 0 to 1, from the world's sound map. Dense woods read 1; open ground, bushes and scattered trees read 0. 0 turns this off.", "0 1 0.05", category: "Spawn Settings")]
	protected float m_fMinimumForest;

	[Attribute("0", UIWidgets.EditBox, "Minimum town value, 0 to 1, from the world's sound map. Dense town reads 1. 0 turns this off.", "0 1 0.05", category: "Spawn Settings")]
	protected float m_fMinimumCity;

	void MS_RandomSpawnFilterEntity(IEntitySource src, IEntity parent)
	{
		MS_AuthoringSemanticRegistry.Register(this);
	}

	void ~MS_RandomSpawnFilterEntity()
	{
		MS_AuthoringSemanticRegistry.Unregister(this);
	}

	float GetMinimumForest() { return m_fMinimumForest; }
	float GetMinimumCity() { return m_fMinimumCity; }
}

// Runtime mirror of one compiled matchup team: identity, population policy,
// and its resolved spawn authoring entities.
class MS_CompiledMatchupTeamAuthoring
{
	string m_sTeamKey;
	int m_iWarmupAreaTeamGeoId;
	float m_fPlayerRatio;
	int m_iReplacementBotCount;
	int m_iBotBackfillLimit;
	bool m_bRandomSpawnInArena;
	int m_eSpawnCapacityBehavior;
	float m_fRandomSpawnMinimumForest;
	float m_fRandomSpawnMinimumCity;
	// The team's authored loadout; both empty when it uses its faction kit.
	ResourceName m_rMenCharacterPrefab;
	ResourceName m_rWomenCharacterPrefab;
	ref array<MS_TeamSpawnZoneEntity> m_aSpawnZones = {};
}

// Runtime mirror of one effective matchup. Every effective matchup authors
// at least its mode's minimum team count; the contract fails compilation
// otherwise.
class MS_CompiledMatchupAuthoring
{
	MS_MatchupEntity m_Matchup;
	// The effective id: explicit, or <zoneId>-<rulesetId>.
	string m_sMatchupId;
	// The Core warm-up area this matchup stages in, resolved by the contract.
	int m_iWarmupAreaId;
	// The point this matchup's bots converge on; null only for rulesets that
	// need none.
	MS_BotConveneMarkerEntity m_BotConveneMarker;
	MS_BotBoardVehicleMarkerEntity m_BotBoardVehicleMarker;
	ref array<ref MS_CompiledMatchupTeamAuthoring> m_aTeams = {};
	ref array<MS_NoSpawnZoneEntity> m_aNoSpawnShapes = {};

	bool DeriveTeamHardLimits(int maximumPlayers,
		notnull array<int> hardLimits, out string failureReason)
	{
		array<float> ratios = {};
		foreach (MS_CompiledMatchupTeamAuthoring team : m_aTeams)
			ratios.Insert(team.m_fPlayerRatio);
		return MS_TeamPopulationPolicy.DeriveHardLimits(
			ratios, maximumPlayers, hardLimits, failureReason);
	}
}

class MS_CompiledArenaAuthoring
{
	ref RV_CompiledZoneAuthoring m_RainbowVeilZone;
	MS_ArenaEntity m_Arena;
	ref RV_ZoneShape m_SpawnArea;
	ref array<MS_MatchupEntity> m_aMatchups = {};
	// Parallel to m_aMatchups.
	ref array<ref MS_CompiledMatchupAuthoring> m_aCompiledMatchups = {};

	string GetArenaId()
	{
		if (m_RainbowVeilZone)
			return m_RainbowVeilZone.GetZoneId();
		if (m_Arena)
			return m_Arena.GetZoneId();
		return "";
	}

	string GetDisplayName()
	{
		if (!m_Arena)
			return "";
		return m_Arena.GetDisplayName();
	}

	int GetMinimumPlayers()
	{
		if (!m_Arena)
			return 0;
		return m_Arena.GetMinimumPlayers();
	}

	MS_CompiledMatchupAuthoring FindCompiledMatchupById(string matchupId)
	{
		foreach (MS_CompiledMatchupAuthoring matchup : m_aCompiledMatchups)
		{
			if (matchup && matchup.m_sMatchupId == matchupId)
				return matchup;
		}
		return null;
	}
}

// One resolved Core warm-up area: its footprint entity, addressable id, geo
// markers in authored order. Empty markers is a
// valid teamless area.
class MS_CompiledWarmupAreaAuthoring
{
	MS_WarmUpAreaDefEntity m_Area;
	int m_iWarmupAreaId;
	ref array<MS_WarmUpAreaTeamGeoMarkerEntity> m_aGeoMarkers = {};

	MS_WarmUpAreaTeamGeoMarkerEntity FindGeoMarkerById(int geoId)
	{
		foreach (MS_WarmUpAreaTeamGeoMarkerEntity marker : m_aGeoMarkers)
		{
			if (marker && marker.GetWarmupAreaTeamGeoId() == geoId)
				return marker;
		}
		return null;
	}

	// Stable VoroDeploy arena key for this area. Namespaced so a warm-up ID can
	// never collide with an arena's RainbowVeil zone ID.
	string GetVoroArenaKey()
	{
		return MS_MatchupCompiler.WARMUP_ARENA_KEY_PREFIX
			+ m_iWarmupAreaId.ToString();
	}
}

class MS_CompiledMatchupCatalog
{
	MS_WorldRootEntity m_WorldRoot;
	// Every authored warm-up area, in declaration order.
	ref array<ref MS_CompiledWarmupAreaAuthoring> m_aWarmupAreas = {};
	// Used arenas only; an arena without an effective matchup is inert.
	ref array<ref MS_CompiledArenaAuthoring> m_aArenas = {};

	MS_CompiledWarmupAreaAuthoring FindWarmupAreaById(int warmupAreaId)
	{
		foreach (MS_CompiledWarmupAreaAuthoring area : m_aWarmupAreas)
		{
			if (area && area.m_iWarmupAreaId == warmupAreaId)
				return area;
		}
		return null;
	}
}

class MS_MatchupCompiler
{
	// Warm-up VoroDeploy arena keys are the area's own ID under this prefix, so
	// each area owns a distinct spawn arena instead of sharing one constant.
	static const string WARMUP_ARENA_KEY_PREFIX = "ms_warmup:";

	// A matchup owns its spawn set independently of its arena and ruleset.
	static string BuildCombatArenaKey(string matchupId)
	{
		return "ms_entry:" + matchupId;
	}

	// The server host keeps the catalog its startup accepted for the life of
	// the world, so matches read that compile instead of compiling again and
	// cannot fail on authoring the startup accepted. Without a host, as in the
	// editor, every call compiles the live authoring.
	protected static ref MS_CompiledMatchupCatalog s_HostCatalog;
	protected static BaseWorld s_HostWorld;

	static void KeepHostCatalog(BaseWorld world, MS_CompiledMatchupCatalog compiled)
	{
		s_HostWorld = world;
		s_HostCatalog = compiled;
	}

	static void ReleaseHostCatalog()
	{
		s_HostWorld = null;
		s_HostCatalog = null;
	}

	static bool CompileWorld(
		BaseWorld world,
		out MS_CompiledMatchupCatalog compiled,
		out string failureReason)
	{
		compiled = null;
		failureReason = "";
		if (s_HostCatalog && world && world == s_HostWorld)
		{
			compiled = s_HostCatalog;
			return true;
		}
		array<MS_WorldRootEntity> roots = {};
		MS_WorldRootEntity.CollectRegisteredRoots(world, roots);
		if (roots.Count() != 1)
		{
			failureReason = "expected_one_milslop_world_root";
			return false;
		}
		MS_WorldRootEntity root = roots[0];

		// Core owns and validates the warm-up areas; a Core failure fails the
		// whole mode compile so server start rejects incompatible authoring.
		array<ref MS_CompiledWorldWarmupArea> coreWarmupAreas = {};
		string coreFailure;
		if (!MS_WarmUpAreaCompiler.CompileWorld(
			world,
			coreWarmupAreas,
			coreFailure
		))
		{
			failureReason = string.Format(
				"core_warmup_compile_failed:%1",
				coreFailure
			);
			return false;
		}
		array<ref MS_WarmupAreaInput> warmupInputs = {};
		foreach (MS_CompiledWorldWarmupArea coreArea : coreWarmupAreas)
		{
			MS_WarmupAreaInput warmupInput = new MS_WarmupAreaInput();
			warmupInput.m_iWarmupAreaId = coreArea.m_iWarmupAreaId;
			foreach (MS_WarmUpAreaTeamGeoMarkerEntity coreMarker :
				coreArea.m_aGeoMarkers)
			{
				warmupInput.m_aGeoMarkerIds.Insert(
					coreMarker.GetWarmupAreaTeamGeoId()
				);
			}
			warmupInputs.Insert(warmupInput);
		}

		array<ref MS_AuthoringContractNode> nodes = {};
		BuildContractNodes(world, nodes);
#ifdef WORKBENCH
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		if (request && !request.IsPreview() && world == GetGame().GetWorld())
		{
			MS_MatchupEntity target = MS_MatchupEntity.Cast(request.GetTarget());
			if (!target || !target.FindOwningArena())
			{
				failureReason = "selected matchup is missing or has no owning arena";
				return false;
			}
			foreach (MS_AuthoringContractNode node : nodes)
			{
				if (node.m_eKind == MS_EAuthoringContractNodeKind.MATCHUP)
					node.m_bEnabled = node.m_Entity == target;
			}
		}
#endif
		MS_CompiledAuthoringContract contract;
		if (!MS_AuthoringContractCompiler.Compile(
			nodes,
			warmupInputs,
			contract,
			failureReason
		))
		{
			return false;
		}

		// RainbowVeil validates only the arenas the contract found in use.
		array<IEntity> zoneOwners = {};
		foreach (MS_CompiledAuthoringContractArena requestedArena :
			contract.m_aArenas)
		{
			zoneOwners.Insert(nodes[requestedArena.m_iArenaNodeIndex].m_Entity);
		}
		array<ref RV_CompiledZoneAuthoring> rvZones = {};
		if (!RV_ZoneAuthoringCompiler.CompileZones(
			world,
			zoneOwners,
			rvZones,
			failureReason
		))
		{
			return false;
		}

		compiled = new MS_CompiledMatchupCatalog();
		compiled.m_WorldRoot = root;
		foreach (MS_CompiledWorldWarmupArea mirrorSource : coreWarmupAreas)
		{
			MS_CompiledWarmupAreaAuthoring area =
				new MS_CompiledWarmupAreaAuthoring();
			area.m_iWarmupAreaId = mirrorSource.m_iWarmupAreaId;
			area.m_Area = mirrorSource.m_Area;
			foreach (MS_WarmUpAreaTeamGeoMarkerEntity mirrorMarker :
				mirrorSource.m_aGeoMarkers)
			{
				area.m_aGeoMarkers.Insert(mirrorMarker);
			}
			compiled.m_aWarmupAreas.Insert(area);
		}

		foreach (MS_CompiledAuthoringContractArena contractArena :
			contract.m_aArenas)
		{
			MS_ArenaEntity arenaEntity = MS_ArenaEntity.Cast(
				nodes[contractArena.m_iArenaNodeIndex].m_Entity
			);
			RV_CompiledZoneAuthoring rvZone = FindRVZone(rvZones, arenaEntity);
			if (!arenaEntity || !rvZone)
			{
				failureReason = "compiled_arena_missing_rv_zone";
				compiled = null;
				return false;
			}

			MS_CompiledArenaAuthoring arena = new MS_CompiledArenaAuthoring();
			arena.m_RainbowVeilZone = rvZone;
			arena.m_Arena = arenaEntity;
			MS_ArenaEntityStraight straight = MS_ArenaEntityStraight.Cast(arenaEntity);
			if (straight && !straight.BuildSpawnArea(arena.m_SpawnArea, failureReason,
				contractArena.RequiresArenaSpawnBounds()))
			{
				compiled = null;
				return false;
			}
			foreach (int compiledMatchupIndex, int matchupNodeIndex :
				contractArena.m_aMatchupNodeIndices)
			{
				MS_MatchupEntity matchupEntity = MS_MatchupEntity.Cast(
					nodes[matchupNodeIndex].m_Entity
				);
				if (!matchupEntity)
				{
					failureReason = "compiled_matchup_missing_entity";
					compiled = null;
					return false;
				}
				if (!matchupEntity.ValidateModeAuthoring(failureReason))
				{
					failureReason = matchupEntity.GetRulesetId() + ": " + failureReason;
					compiled = null;
					return false;
				}
				arena.m_aMatchups.Insert(matchupEntity);
				MS_CompiledMatchup contractMatchup =
					contractArena.m_aMatchups[compiledMatchupIndex];
				MS_CompiledMatchupAuthoring matchupAuthoring =
					new MS_CompiledMatchupAuthoring();
				matchupAuthoring.m_Matchup = matchupEntity;
				matchupAuthoring.m_sMatchupId = contractMatchup.m_sMatchupId;
				matchupAuthoring.m_iWarmupAreaId = contract
					.m_aWarmupAreas[contractMatchup.m_iWarmupAreaIndex]
					.m_iWarmupAreaId;
				if (contractMatchup.m_iBotConveneNodeIndex != -1)
				{
					matchupAuthoring.m_BotConveneMarker =
						MS_BotConveneMarkerEntity.Cast(
							nodes[contractMatchup.m_iBotConveneNodeIndex]
								.m_Entity
						);
					MS_BotBoardVehicleMarkerEntity boarding;
					if (contractMatchup.m_iBotBoardVehicleNodeIndex != -1)
						boarding = MS_BotBoardVehicleMarkerEntity.Cast(nodes[contractMatchup.m_iBotBoardVehicleNodeIndex].m_Entity);
					matchupAuthoring.m_BotBoardVehicleMarker = boarding;
					if (boarding && !boarding.Validate(failureReason))
					{
						compiled = null;
						return false;
					}
					MS_BotWalkAboardMarkerEntity walkAboard = MS_BotWalkAboardMarkerEntity.Cast(matchupAuthoring.m_BotConveneMarker);
					if (boarding && walkAboard)
					{
						failureReason = "bot_board_vehicle_conflicts_with_walk_aboard:" + matchupAuthoring.m_sMatchupId;
						compiled = null;
						return false;
					}
					if (walkAboard && !walkAboard.Validate(failureReason))
					{
						compiled = null;
						return false;
					}
				}
				foreach (MS_CompiledMatchupTeam contractTeam :
					contractMatchup.m_aTeams)
				{
					MS_CompiledMatchupTeamAuthoring teamAuthoring =
						new MS_CompiledMatchupTeamAuthoring();
					teamAuthoring.m_sTeamKey = contractTeam.m_sTeamKey;
					teamAuthoring.m_iWarmupAreaTeamGeoId =
						contractTeam.m_iWarmupAreaTeamGeoId;
					teamAuthoring.m_fPlayerRatio = contractTeam.m_fPlayerRatio;
					teamAuthoring.m_iReplacementBotCount =
						contractTeam.m_iReplacementBotCount;
					teamAuthoring.m_iBotBackfillLimit =
						contractTeam.m_iBotBackfillLimit;
					teamAuthoring.m_bRandomSpawnInArena =
						contractTeam.m_bRandomSpawnInArena;
					teamAuthoring.m_eSpawnCapacityBehavior =
						contractTeam.m_eSpawnCapacityBehavior;
					teamAuthoring.m_fRandomSpawnMinimumForest = contractTeam.m_fRandomSpawnMinimumForest;
					teamAuthoring.m_fRandomSpawnMinimumCity = contractTeam.m_fRandomSpawnMinimumCity;
					MS_MatchupTeamEntity teamEntity = MS_MatchupTeamEntity.Cast(nodes[contractTeam.m_iTeamNodeIndex].m_Entity);
					if (teamEntity)
					{
						teamAuthoring.m_rMenCharacterPrefab = teamEntity.GetMenCharacterPrefab();
						teamAuthoring.m_rWomenCharacterPrefab = teamEntity.GetWomenCharacterPrefab();
					}
					foreach (int zoneNodeIndex :
						contractTeam.m_aSpawnZoneNodeIndices)
					{
						MS_TeamSpawnZoneEntity zoneEntity =
							MS_TeamSpawnZoneEntity.Cast(
								nodes[zoneNodeIndex].m_Entity
							);
						if (!zoneEntity)
						{
							failureReason =
								"compiled_spawn_zone_missing_entity";
							compiled = null;
							return false;
						}
						teamAuthoring.m_aSpawnZones.Insert(zoneEntity);
					}
					matchupAuthoring.m_aTeams.Insert(teamAuthoring);
				}
				foreach (int noSpawnNodeIndex :
					contractMatchup.m_aNoSpawnNodeIndices)
				{
					MS_NoSpawnZoneEntity noSpawnEntity =
						MS_NoSpawnZoneEntity.Cast(
							nodes[noSpawnNodeIndex].m_Entity
						);
					if (!noSpawnEntity)
					{
						failureReason = "compiled_no_spawn_missing_entity";
						compiled = null;
						return false;
					}
					matchupAuthoring.m_aNoSpawnShapes.Insert(noSpawnEntity);
				}
				arena.m_aCompiledMatchups.Insert(matchupAuthoring);
			}
			compiled.m_aArenas.Insert(arena);
		}
		return true;
	}

	static bool FindArenaById(
		BaseWorld world,
		string arenaId,
		out MS_CompiledArenaAuthoring arena,
		out string failureReason)
	{
		arena = null;
		MS_CompiledMatchupCatalog mode;
		if (!CompileWorld(world, mode, failureReason))
			return false;
		foreach (MS_CompiledArenaAuthoring candidate : mode.m_aArenas)
		{
			if (candidate && candidate.GetArenaId() == arenaId)
			{
				arena = candidate;
				return true;
			}
		}
		failureReason = string.Format("arena_not_found:%1", arenaId);
		return false;
	}

	// The matchup named by its effective id declares the warm-up area its
	// matches stage in and how each participating team maps onto that area's
	// geo markers. The contract has already validated the selection, so this
	// resolver only reads the compiled result.
	static bool ResolveMatchupWarmupSelection(
		BaseWorld world,
		string arenaId,
		string matchupId,
		out int warmupAreaId,
		notnull map<string, int> outTeamGeoAssignments,
		out string failureReason)
	{
		warmupAreaId = 0;
		outTeamGeoAssignments.Clear();
		MS_CompiledArenaAuthoring arena;
		if (!FindArenaById(world, arenaId, arena, failureReason))
			return false;
		MS_CompiledMatchupAuthoring matchup =
			arena.FindCompiledMatchupById(matchupId);
		if (!matchup)
		{
			failureReason = string.Format(
				"matchup_not_found:%1:%2",
				arenaId,
				matchupId
			);
			return false;
		}
		warmupAreaId = matchup.m_iWarmupAreaId;
		foreach (MS_CompiledMatchupTeamAuthoring team : matchup.m_aTeams)
		{
			if (team.m_iWarmupAreaTeamGeoId <= 0)
				continue;
			outTeamGeoAssignments.Set(
				team.m_sTeamKey,
				team.m_iWarmupAreaTeamGeoId
			);
		}
		return true;
	}

	protected static RV_CompiledZoneAuthoring FindRVZone(
		notnull array<ref RV_CompiledZoneAuthoring> zones,
		IEntity entity)
	{
		foreach (RV_CompiledZoneAuthoring zone : zones)
		{
			if (zone && zone.m_ZoneEntity == entity)
				return zone;
		}
		return null;
	}

	// Every registered semantic entity becomes a node whose parent is its
	// nearest registered ancestor; plain entities between them are transparent
	// and never become nodes. Nodes are emitted depth-first in authored order:
	// Enfusion prepends created siblings, so each child list is reversed
	// before it becomes the match's score/bot/replication slot order.
	protected static void BuildContractNodes(
		BaseWorld world,
		notnull array<ref MS_AuthoringContractNode> nodes)
	{
		nodes.Clear();
		array<IEntity> semanticEntities = {};
		MS_AuthoringSemanticRegistry.Collect(world, semanticEntities);
		array<MS_WorldRootEntity> roots = {};
		MS_WorldRootEntity.CollectRegisteredRoots(world, roots);
		foreach (MS_WorldRootEntity root : roots) semanticEntities.Insert(root);
		foreach (IEntity entity : semanticEntities)
		{
			if (FindNearestSemanticAncestor(entity, semanticEntities))
				continue;
			AppendSubtreeNodes(entity, -1, semanticEntities, nodes);
		}
	}

	protected static IEntity FindNearestSemanticAncestor(
		IEntity entity,
		notnull array<IEntity> semanticEntities)
	{
		IEntity ancestor = entity.GetParent();
		while (ancestor)
		{
			if (semanticEntities.Contains(ancestor))
				return ancestor;
			ancestor = ancestor.GetParent();
		}
		return null;
	}

	protected static void AppendSubtreeNodes(
		IEntity entity,
		int parentIndex,
		notnull array<IEntity> semanticEntities,
		notnull array<ref MS_AuthoringContractNode> nodes)
	{
		int ownerIndex = parentIndex;
		if (semanticEntities.Contains(entity))
		{
			ownerIndex = nodes.Count();
			nodes.Insert(CreateContractNode(entity, parentIndex));
		}
		array<IEntity> authoredChildren = {};
		IEntity child = entity.GetChildren();
		while (child)
		{
			authoredChildren.InsertAt(child, 0);
			child = child.GetSibling();
		}
		foreach (IEntity authoredChild : authoredChildren)
			AppendSubtreeNodes(authoredChild, ownerIndex, semanticEntities, nodes);
	}

	protected static MS_AuthoringContractNode CreateContractNode(
		IEntity entity,
		int parentIndex)
	{
		MS_AuthoringContractNode node = new MS_AuthoringContractNode();
		node.m_Entity = entity;
		node.m_iParentIndex = parentIndex;
		node.m_sEditorLabel = entity.GetName();
		MS_WorldRootEntity modeRoot = MS_WorldRootEntity.Cast(entity);
		MS_ArenaEntity arena = MS_ArenaEntity.Cast(entity);
		MS_BotConveneMarkerEntity botMarker =
			MS_BotConveneMarkerEntity.Cast(entity);
		MS_MatchupEntity matchup = MS_MatchupEntity.Cast(entity);
		MS_MatchupTeamEntity team = MS_MatchupTeamEntity.Cast(entity);
		MS_TeamSpawnZoneEntity spawnZone = MS_TeamSpawnZoneEntity.Cast(entity);
		MS_NoSpawnZoneEntity noSpawnZone = MS_NoSpawnZoneEntity.Cast(entity);
		MS_RandomSpawnFilterEntity spawnFilter = MS_RandomSpawnFilterEntity.Cast(entity);
		if (modeRoot)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.MODE_ROOT;
			node.m_bEnabled = true;
		}
		else if (arena)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.ARENA;
			node.m_bArenaConfigurationPresent =
				arena.GetZoneConfiguration() != null;
			node.m_sCanonicalArenaId = arena.GetZoneId();
			node.m_bPrefabInstance = arena.IsPrefabInstance();
			RV_ZoneShape ignoredShape;
			node.m_bGeometryValid = RV_ZoneAuthoringCompiler.TryBuildZoneShape(
				arena,
				ignoredShape,
				node.m_sGeometryFailure
			);
			node.m_bMetadataValid = arena.IsMetadataValid();
		}
		else if (botMarker)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.BOT_CONVENE;
			if (MS_BotBoardVehicleMarkerEntity.Cast(botMarker))
				node.m_eKind = MS_EAuthoringContractNodeKind.BOT_BOARD_VEHICLE;
			node.m_bEnabled = botMarker.IsAuthoringEnabled();
		}
		else if (matchup)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.MATCHUP;
			node.m_bEnabled = matchup.IsAuthoringEnabled();
			node.m_sMatchupId = matchup.GetMatchupId();
			node.m_sRulesetId = matchup.GetRulesetId();
			node.m_iRotationOrder = matchup.GetRotationOrder();
			node.m_iWarmupAreaId = matchup.GetWarmupAreaId();
			node.m_bMatchupValuesValid = matchup.IsValid(node.m_sMatchupFailure);
			node.m_iMinimumTeams = matchup.GetMinimumTeams();
			node.m_iMaximumTeams = matchup.GetMaximumTeams();
			node.m_bRulesetRequiresBotConvene =
				matchup.RequiresBotConvene();
		}
		else if (team)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.TEAM;
			string resolvedTeamKey;
			node.m_bTeamReferenceValid = team.TryResolveTeamKey(resolvedTeamKey);
			node.m_sTeamKey = resolvedTeamKey;
			node.m_iWarmupAreaTeamGeoId = team.GetWarmupAreaTeamGeoId();
			node.m_fPlayerRatio = team.GetPlayerRatio();
			node.m_iReplacementBotCount = team.GetReplacementBotCount();
			node.m_iBotBackfillLimit = team.GetBotBackfillLimit();
			node.m_bPopulationValuesValid = team.IsPopulationValid();
			node.m_bRandomSpawnInArena =
				team.GetSpawnMode() == MS_ETeamSpawnMode.RANDOM_IN_ARENA;
			node.m_eSpawnCapacityBehavior = team.GetCapacityBehavior();
		}
		else if (spawnZone)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.TEAM_SPAWN_ZONE;
			node.m_bEnabled = spawnZone.IsEnabled();
			if (node.m_bEnabled)
			{
				node.m_bInheritsPrefabPoints =
					MS_ShapePrefabAudit.EntityInheritsShapePoints(spawnZone);
				node.m_bGeometryValid = spawnZone.ValidateAuthoringZone();
				node.m_bRespawnEligible = spawnZone.SupportsOrdinaryRespawns();
				node.m_bAllowsBotSpawns = spawnZone.GetAllowedSpawns() != VDEP_ERegionSpawners.PLAYERS_ONLY;
				node.m_bAllowsPlayerSpawns = spawnZone.GetAllowedSpawns() != VDEP_ERegionSpawners.BOTS_ONLY;
			}
		}
		else if (noSpawnZone)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.NO_SPAWN_ZONE;
			node.m_bEnabled = noSpawnZone.IsActive();
			if (node.m_bEnabled)
			{
				node.m_bInheritsPrefabPoints =
					MS_ShapePrefabAudit.EntityInheritsShapePoints(noSpawnZone);
				node.m_bGeometryValid = noSpawnZone.ValidateAuthoring();
			}
		}
		else if (spawnFilter)
		{
			node.m_eKind = MS_EAuthoringContractNodeKind.RANDOM_SPAWN_FILTER;
			node.m_fMinimumForest = spawnFilter.GetMinimumForest();
			node.m_fMinimumCity = spawnFilter.GetMinimumCity();
		}
		else
			node.m_eKind = MS_EAuthoringContractNodeKind.GENERIC;
		return node;
	}
}
