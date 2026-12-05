// Startup checks shared by the server's host configuration and Workbench's
// Validate Server Startup action. A setting that would fail a match must fail
// here instead, against every effective playlist entry, so a server with
// invalid authoring refuses to start rather than failing matches later.
class MS_StartupContext
{
	BaseWorld m_World;
	IEntity m_GameMode;
	FactionManager m_Factions;
	SCR_LoadoutManager m_Loadouts;
	MS_ScenarioCompiledAuthoring m_Compiled;
	ref array<string> m_aErrors = {};
	// The configurator's Salt Line definitions, and the enabled teams of the
	// entry being validated as its warm-up will configure them.
	ref array<ref SL_TeamDefinition> m_aMilSlopTeams = {};
	ref array<ref SL_TeamDefinition> m_aSeatedTeams = {};
	bool m_bSeatedTeamsValid;
	// Set on a loaded server: RainbowVeil has registered the arenas' zones
	// and the mission and server limits exist. Workbench's edit world has
	// neither.
	bool m_bServer;
	// On a server, the boundary the entry being validated plays in, with its
	// settings override.
	ref RV_ZoneShape m_ZoneShape;

#ifdef WORKBENCH
	protected ref VDEP_TeamSpawnAreaRouter m_EditorSpawnRouter;
	protected string m_sEditorSpawnError;

	VDEP_TeamSpawnAreaRouter GetEditorSpawnRouter(out string reason)
	{
		if (!m_EditorSpawnRouter && m_sEditorSpawnError.IsEmpty())
		{
			VDEP_SpawnServiceComponent service = VDEP_SpawnServiceComponent.Cast(m_GameMode.FindComponent(VDEP_SpawnServiceComponent));
			if (service)
				m_EditorSpawnRouter = service.CompilePlacementValidationRouter(
					new MS_VoroRainbowVeilArenaAuthoringSource(m_Compiled.m_Matchups), m_sEditorSpawnError);
			else
				m_sEditorSpawnError = "spawn service missing";
		}
		reason = m_sEditorSpawnError;
		return m_EditorSpawnRouter;
	}
#endif

	void MS_StartupContext(BaseWorld world, IEntity gameMode, FactionManager factions,
		SCR_LoadoutManager loadouts, MS_ScenarioCompiledAuthoring compiled)
	{
		m_World = world;
		m_GameMode = gameMode;
		m_Factions = factions;
		m_Loadouts = loadouts;
		m_Compiled = compiled;
	}

	void Fail(string error)
	{
		m_aErrors.Insert(error);
	}

	bool HasFailed()
	{
		return !m_aErrors.IsEmpty();
	}

	void RequireComponent(typename component, string owner = "runtime")
	{
		if (!m_GameMode || !m_GameMode.FindComponent(component))
			Fail(owner + ": game mode is missing " + component.ToString());
	}

	void RequireResource(ResourceName resource, typename type, string owner)
	{
		if (!MS_StartupValidator.IsPrefabOf(resource, type))
			Fail(owner + ": " + resource + " is not a loadable " + type.ToString() + " prefab");
	}

	void RequireLayout(ResourceName layout, string owner)
	{
		Resource resource = Resource.Load(layout);
		if (!resource || !resource.IsValid())
			Fail(owner + ": layout could not load: " + layout);
	}

	void RequireNamedEntity(string name, typename type, string owner)
	{
		IEntity entity;
		if (m_World)
			entity = m_World.FindEntityByName(name);
		if (!entity || !entity.IsInherited(type))
			Fail(owner + ": world has no " + type.ToString() + " named " + name);
	}

	void RequireSelfHostileFaction(FactionKey key, string owner)
	{
		Faction faction;
		if (m_Factions)
			faction = m_Factions.GetFactionByKey(key);
		if (!faction || faction.IsFactionFriendly(faction))
			Fail(owner + ": native faction " + key + " must exist and be hostile to itself");
	}

	// Runs for every arena and warm-up content prefab and every race pad vehicle.
	// A project adds its own prefab checks by modding this class.
	void ValidatePrefab(string owner, Resource prefab)
	{
		ValidateAssetTree(owner + ": " + prefab.GetResource().GetResourceName(), prefab.GetResource().ToEntitySource());
	}

	protected void ValidateAssetTree(string owner, IEntitySource source)
	{
		if (!source) return;
		ValidateAssetComponents(owner, source);
		for (int child = 0; child < source.GetNumChildren(); child++)
			ValidateAssetTree(owner, source.GetChild(child));
	}

	protected void ValidateAssetComponents(string owner, IEntitySource source)
	{
		BaseContainer gunfire = SCR_BaseContainerTools.FindComponentSource(source, MP_VehicleGunfireComponent);
		if (gunfire)
		{
			string slot;
			gunfire.Get("m_sWeaponSlot", slot);
			if (!slot.IsEmpty() && !HasEntitySlot(source, slot))
				Fail(owner + ": automatic gunfire weapon slot '" + slot + "' does not exist");
		}
		BaseContainer generator = SCR_BaseContainerTools.FindComponentSource(source, NS_BeachBallGeneratorComponent);
		if (generator)
		{
			string problem = NS_BeachBallGeneratorComponent.SettingsProblem(generator);
			if (!problem.IsEmpty()) Fail(owner + ": beach ball generator " + problem);
			Resource ball = Resource.Load(NS_BeachBallGeneratorComponent.BALL_PREFAB);
			if (!ball || !ball.IsValid() || !SCR_BaseContainerTools.FindComponentSource(ball, NS_BeachBallComponent))
				Fail(owner + ": generator requires its beach ball prefab " + NS_BeachBallGeneratorComponent.BALL_PREFAB);
			else ValidateBeachBall(owner + ": " + NS_BeachBallGeneratorComponent.BALL_PREFAB, ball.GetResource().ToEntitySource());
		}
		ValidateBeachBall(owner, source);
	}

	protected void ValidateBeachBall(string owner, IEntitySource source)
	{
		BaseContainer ball = SCR_BaseContainerTools.FindComponentSource(source, NS_BeachBallComponent);
		if (!ball) return;
		bool enabled = true;
		ball.Get("Enabled", enabled);
		if (!enabled) return;
		string problem = NS_BeachBallComponent.SettingsProblem(ball);
		if (!problem.IsEmpty()) Fail(owner + ": beach ball " + problem);
		if (!SCR_BaseContainerTools.FindComponentSource(source, NS_FloatingSphereComponent))
			Fail(owner + ": beach ball requires NS_FloatingSphereComponent for replicated physics");
		vector scale, offset;
		problem = NS_BeachBallComponent.ReadBuoyancy(SCR_BaseContainerTools.FindComponentSource(source, BuoyancyComponent), scale, offset);
		if (!problem.IsEmpty()) Fail(owner + ": beach ball " + problem);
	}

	protected bool HasEntitySlot(IEntitySource source, string name)
	{
		BaseContainer manager = SCR_BaseContainerTools.FindComponentSource(source, SlotManagerComponent);
		if (!manager) return false;
		BaseContainerList slots = manager.GetObjectArray("Slots");
		for (int i = 0; slots && i < slots.Count(); i++)
		{
			if (slots.Get(i).GetName() == name) return true;
		}
		return false;
	}

	// A prefab with the component must also have the required one.
	void RequireComponentWith(string owner, Resource prefab, typename component, typename required)
	{
		if (SCR_BaseContainerTools.FindComponentSource(prefab, component)
			&& !SCR_BaseContainerTools.FindComponentSource(prefab, required))
			Fail(owner + ": " + prefab.GetResource().GetResourceName() + " has " + component.ToString()
				+ " without " + required.ToString());
	}
}

class MS_StartupValidator
{
	static void Validate(MS_StartupContext context)
	{
		ValidateGameMode(context);
		ValidateArenaContentSettings(context);
		MS_ScenarioCompiledAuthoring compiled = context.m_Compiled;
		if (!compiled || !compiled.m_Matchups)
			return;
		foreach (MS_AuthoredModeFactory mode : compiled.m_aModes)
			mode.ValidateServices(context);
		ValidateHostTiming(context);
		ValidateWorldSettings(context);
		ValidateContent(context);
		ValidateContentPads(context);
		bool teamsBuilt = BuildMilSlopTeams(context);
		foreach (MS_CompiledArenaAuthoring arena : compiled.m_Matchups.m_aArenas)
		{
			foreach (MS_CompiledMatchupAuthoring entry : arena.m_aCompiledMatchups)
			{
				ValidateZone(context, arena, entry);
				ValidateBoarding(context, arena, entry);
				context.m_bSeatedTeamsValid = teamsBuilt && ValidateSeatedTeams(context, entry);
				compiled.ModeOf(entry.m_Matchup).ValidateEntry(context, arena, entry);
			}
		}
	}

	// Slack each host phase deadline needs beyond the fixed waits it contains,
	// for content builds, placement and peer acknowledgements.
	protected static const int PHASE_MARGIN_MS = 10000;

	// A deadline shorter than the fixed waits inside its phase times out
	// every match that uses it.
	protected static void ValidateHostTiming(MS_StartupContext context)
	{
		MS_HostPolicy policy = context.m_Compiled.m_Policy;
		MS_WorldRootEntity root = context.m_Compiled.m_Matchups.m_WorldRoot;
		int barrierMs = MS_BodyRetirement.MS_TRANSITION_RETIRE_BARRIER_TIMEOUT_MS;
		foreach (MS_ScenarioOrderedPlaylistEntry ordered : context.m_Compiled.m_aOrderedEntries)
		{
			string owner = "entry " + ordered.m_Entry.m_sEntryId;
			int prepareMs = ordered.m_Source.ResolveWarmupSeconds(root.GetWarmupSeconds()) * 1000 + PHASE_MARGIN_MS;
			if (policy.m_iPrepareTimeoutMs < prepareMs)
				context.Fail(string.Format("%1: prepare timeout %2 ms is shorter than its warm-up countdown and %3 ms margin (%4 ms)",
					owner, policy.m_iPrepareTimeoutMs, PHASE_MARGIN_MS, prepareMs));
			MS_AuthoredModeFactory mode = MS_AuthoredModeFactory.Cast(ordered.m_Entry.m_Mode);
			int startMs = barrierMs + PHASE_MARGIN_MS + Math.Max(mode.ResolveStartDelaySeconds(ordered.m_Source), 0) * 1000;
			if (policy.m_iStartTimeoutMs < startMs)
				context.Fail(string.Format("%1: start timeout %2 ms is shorter than the retirement barrier, mode start delay and %3 ms margin (%4 ms)",
					owner, policy.m_iStartTimeoutMs, PHASE_MARGIN_MS, startMs));
		}
		if (policy.m_iTeardownTimeoutMs < barrierMs + PHASE_MARGIN_MS)
			context.Fail(string.Format("host: teardown timeout %1 ms is shorter than the retirement barrier and %2 ms margin; a teardown that overruns it stops rotation for good",
				policy.m_iTeardownTimeoutMs, PHASE_MARGIN_MS));
	}

	// World-wide settings and constant resources every match reads.
	protected static void ValidateWorldSettings(MS_StartupContext context)
	{
		MS_ScenarioCompiledAuthoring compiled = context.m_Compiled;
		context.RequireResource(MS_MatchOwnershipService.MATCH_ROOT_PREFAB, GenericEntity, "host");
		context.RequireResource(RV_ZoneSettings.SHARED_DEFAULTS, RV_ZoneSettingsEntity, "RainbowVeil");
		context.RequireLayout(MS_ScreenText.LOCATION_LAYOUT, "host");
		ValidateWarmupReturnImages(context, compiled.m_Matchups.m_WorldRoot.GetWarmupReturnImages());
		// Team capacities derive from the world maximum, which the scenario's
		// advertised player count must match.
		SCR_MissionHeader header;
		if (context.m_bServer)
			header = SCR_MissionHeader.Cast(GetGame().GetMissionHeader());
		if (header && header.m_iPlayerCount != compiled.m_iMaximumPlayers)
			context.Fail(string.Format("host: mission header player count %1 differs from the world maximum %2",
				header.m_iPlayerCount, compiled.m_iMaximumPlayers));
		// With more players connected than the world seats, no entry accepts
		// the count and the host waits in the lobby until some leave.
		ServerConfig server;
		if (context.m_bServer)
			server = ServerLobbyApi.GetServerConfig();
		if (server && server.GetMaxPlayers() > compiled.m_iMaximumPlayers)
			context.Fail(string.Format("host: the server admits %1 players but the world seats %2; set the server's maxPlayers to %2",
				server.GetMaxPlayers(), compiled.m_iMaximumPlayers));
		ChimeraWorld world = ChimeraWorld.CastFrom(context.m_World);
		TimeAndWeatherManagerEntity manager;
		if (world)
			manager = world.GetTimeAndWeatherManager();
		if (manager)
			ValidateFixedDate(context, manager, "world default", compiled.m_Policy.m_DefaultEnvironment);
		foreach (MS_ScenarioOrderedPlaylistEntry ordered : compiled.m_aOrderedEntries)
		{
			string owner = "entry " + ordered.m_Entry.m_sEntryId;
			if (!ordered.m_Entry.m_rStartMessageLayout.IsEmpty())
				context.RequireLayout(ordered.m_Entry.m_rStartMessageLayout, owner);
			if (manager)
				ValidateFixedDate(context, manager, owner, ordered.m_Entry.m_Environment);
		}
	}

	protected static void ValidateWarmupReturnImages(MS_StartupContext context, array<ResourceName> images)
	{
		if (!images || images.IsEmpty()) return;
		SearchResourcesFilter filter = new SearchResourcesFilter();
		filter.fileExtensions = {"edds"};
		set<ResourceName> missing = new set<ResourceName>();
		foreach (ResourceName image : images)
			missing.Insert(image);
		ResourceDatabase.SearchResources(filter, missing.RemoveItem);
		foreach (int index, ResourceName image : images)
		{
			if (missing.Contains(image))
				context.Fail(string.Format("world: Warmup Return Images entry %1 must reference a registered .edds texture: %2", index + 1, image));
		}
	}

	// Compile accepts any month/day pair; the engine rejects a date the
	// world's year lacks, such as February 29 outside a leap year.
	protected static void ValidateFixedDate(MS_StartupContext context, TimeAndWeatherManagerEntity manager,
		string owner, MS_MatchEnvironmentSpec environment)
	{
		if (!environment || !environment.m_Time || environment.m_Time.m_eDateBehavior != MS_EMatchDateBehavior.FIXED_DATE)
			return;
		int year = manager.GetYear();
		if (!manager.CheckValidDate(year, environment.m_Time.m_iMonth, environment.m_Time.m_iDay))
			context.Fail(string.Format("%1: fixed date %2-%3 does not exist in the world's year %4",
				owner, environment.m_Time.m_iMonth, environment.m_Time.m_iDay, year));
	}

	protected static void ValidateArenaContentSettings(MS_StartupContext context)
	{
		array<IEntity> authored = {};
		MS_AuthoringSemanticRegistry.Collect(context.m_World, authored);
		foreach (IEntity entity : authored)
		{
			MS_ArenaEntity arena = MS_ArenaEntity.Cast(entity);
			if (arena && arena.MS_HasUnmanagedProps())
				context.Fail(string.Format("arena %1 has authored props without enabled Arena Content. Enable MS_ArenaAutoContentComponent and refresh and save the arena snapshot.", arena.GetName()));
		}
	}

	// Every placement MS_ArenaContentBuild spawns must load as an independent
	// replicated root.
	protected static void ValidateContent(MS_StartupContext context)
	{
		foreach (string arenaId, MS_ArenaContentDefinition content : context.m_Compiled.m_mArenaContent)
			ValidatePlacements(context, "arena " + arenaId, content);
		foreach (int areaId, MS_ArenaContentDefinition warmup : context.m_Compiled.m_mWarmupContent)
			ValidatePlacements(context, "warm-up area " + areaId.ToString(), warmup);
	}

	protected static void ValidatePlacements(MS_StartupContext context, string owner, MS_ArenaContentDefinition content)
	{
		array<ResourceName> checked = {};
		foreach (MS_ArenaPrefabPlacement placement : content.m_aPlacements)
		{
			if (checked.Contains(placement.m_rPrefab))
				continue;
			checked.Insert(placement.m_rPrefab);
			Resource resource = Resource.Load(placement.m_rPrefab);
			if (!resource || !resource.IsValid())
				context.Fail(owner + ": content prefab could not load: " + placement.m_rPrefab);
			else if (!SCR_BaseContainerTools.FindComponentSource(resource, RplComponent))
				context.Fail(owner + ": content prefab needs an RplComponent to be a replicated root: " + placement.m_rPrefab);
			else
				context.ValidatePrefab(owner, resource);
		}
	}

	// A VoroDeploy arena among an arena's props is a MotorPool pad root. Matches
	// serve a copy built from the snapshot, so the authored original is checked
	// here, before it is retired.
	protected static void ValidateContentPads(MS_StartupContext context)
	{
		MP_PadVehicleSpawnComponent pads;
		if (context.m_GameMode)
			pads = MP_PadVehicleSpawnComponent.Cast(context.m_GameMode.FindComponent(MP_PadVehicleSpawnComponent));
		if (!pads)
			return;
		foreach (string arenaId, MS_ArenaContentDefinition content : context.m_Compiled.m_mArenaContent)
		{
			foreach (MS_ArenaPrefabPlacement placement : content.m_aPlacements)
			{
				IEntity root = context.m_World.FindEntityByID(placement.m_SourceEntityId);
				if (!root || !root.FindComponent(VDEP_SpawnArenaConfigurationComponent))
					continue;
				array<ref MP_PadCrewRecord> records = {};
				array<string> errors = {};
				string reason;
				if (pads.ValidatePadRoot(root, records, reason, null, errors))
					continue;
				if (errors.IsEmpty())
					errors.Insert(reason);
				foreach (string problem : errors)
					context.Fail("arena " + arenaId + ": " + problem);
			}
		}
	}

	// A boarding marker's bots board match-owned vehicles built from its
	// arena's content; MS_BotVehicleBoarding fails the match without one.
	protected static void ValidateBoarding(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry)
	{
		MS_BotBoardVehicleMarkerEntity marker = entry.m_BotBoardVehicleMarker;
		if (marker && marker != entry.m_BotConveneMarker && context.m_ZoneShape
			&& context.m_ZoneShape.SignedDistance(marker.GetOrigin()) > 0)
			context.Fail("entry " + entry.m_sMatchupId + ": boarding marker " + marker.GetName() + " is outside the arena boundary");
		MS_ArenaContentDefinition content;
		if (!marker || !context.m_Compiled.m_mArenaContent.Find(arena.GetArenaId(), content))
			return;
		foreach (MS_ArenaPrefabPlacement placement : content.m_aPlacements)
		{
			Resource resource = Resource.Load(placement.m_rPrefab);
			if (resource && resource.IsValid() && InheritsPrefab(resource, marker.m_rVehiclePrefab)
				&& IsPrefabOf(placement.m_rPrefab, Vehicle)
				&& SCR_BaseContainerTools.FindComponentSource(resource, BaseCompartmentManagerComponent)
				&& SCR_BaseContainerTools.FindComponentSource(resource, SCR_AIVehicleUsageComponent))
				return;
		}
		context.Fail(string.Format("entry %1: boarding marker %2 needs an arena content vehicle inheriting %3 with compartments and AI vehicle usage",
			entry.m_sMatchupId, marker.GetName(), marker.m_rVehiclePrefab));
	}

	// Arena activation selects the zone and the matchup's settings override;
	// a shape either produces only fails there.
	protected static void ValidateZone(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry)
	{
		context.m_ZoneShape = null;
		RV_PlayZoneComponent playZone;
		if (context.m_bServer && context.m_GameMode)
			playZone = RV_PlayZoneComponent.Cast(context.m_GameMode.FindComponent(RV_PlayZoneComponent));
		if (!playZone)
			return;
		IEntity overrideHost;
		if (RV_SettingsComponent.HasAny(entry.m_Matchup))
			overrideHost = entry.m_Matchup;
		string reason;
		RV_ZoneShape shape;
		if (!playZone.ValidateZoneSelection(arena.GetArenaId(), overrideHost, shape, reason))
			context.Fail("entry " + entry.m_sMatchupId + ": RainbowVeil cannot select arena " + arena.GetArenaId() + ": " + reason);
		context.m_ZoneShape = shape;
	}

	static bool InheritsPrefab(Resource resource, ResourceName ancestor)
	{
		BaseContainer source = resource.GetResource().ToBaseContainer();
		while (source)
		{
			if (source.GetResourceName().GetPath() == ancestor.GetPath())
				return true;
			source = source.GetAncestor();
		}
		return false;
	}

	// The configurator teams Salt Line starts with. Every warm-up seats its
	// entry's teams from this list.
	protected static bool BuildMilSlopTeams(MS_StartupContext context)
	{
		string reason;
		if (!MS_TeamSelectionComponent.BuildMilSlopTeams(
			MS_FactionConfiguratorEntity.Cast(context.m_Factions), context.m_aMilSlopTeams, reason))
		{
			context.Fail("teams: " + reason);
			return false;
		}
		if (!SL_TeamSelectionComponent.ValidateTeamConfiguration(context.m_aMilSlopTeams, context.m_aMilSlopTeams.Count(), reason))
		{
			context.Fail("teams: Salt Line rejects the configurator's teams: " + reason);
			return false;
		}
		return true;
	}

	// Seats the entry's teams as its warm-up will, then checks what Salt Line
	// and every human spawn need from them.
	protected static bool ValidateSeatedTeams(MS_StartupContext context, MS_CompiledMatchupAuthoring entry)
	{
		context.m_aSeatedTeams.Clear();
		string owner = "entry " + entry.m_sMatchupId;
		array<ref SL_TeamDefinition> available = {};
		foreach (SL_TeamDefinition team : context.m_aMilSlopTeams)
			available.Insert(team.CreateRuntimeCopy());
		array<ref SL_TeamDefinition> configured = {};
		string reason;
		if (!MS_MatchTeamPolicy.BuildEntryTeams(entry, context.m_Compiled.m_iMaximumPlayers, available, configured, reason)
			|| !SL_TeamSelectionComponent.ValidateTeamConfiguration(configured, context.m_aMilSlopTeams.Count(), reason))
		{
			context.Fail(owner + ": teams: " + reason);
			return false;
		}
		foreach (int index, MS_CompiledMatchupTeamAuthoring authored : entry.m_aTeams)
		{
			SL_TeamDefinition seated = configured[index];
			context.m_aSeatedTeams.Insert(seated);
			// The policy clamps these to the team's seat share, which would
			// quietly play a different population than the one authored.
			if (authored.m_iReplacementBotCount > seated.hardLimit || authored.m_iBotBackfillLimit > seated.hardLimit)
				context.Fail(string.Format("%1: team %2 authors more replacement or backfill bots than its %3 seats",
					owner, seated.teamKey, seated.hardLimit));
			if (!authored.m_rMenCharacterPrefab.IsEmpty() || !authored.m_rWomenCharacterPrefab.IsEmpty())
			{
				context.RequireResource(authored.m_rMenCharacterPrefab, SCR_ChimeraCharacter, string.Format("%1: team %2 men's character", owner, seated.teamKey));
				context.RequireResource(authored.m_rWomenCharacterPrefab, SCR_ChimeraCharacter, string.Format("%1: team %2 women's character", owner, seated.teamKey));
			}
		}
		if (!AL_FactionResourceValidation.ValidateTeamLoadouts(context.m_aSeatedTeams, context.m_Factions, context.m_Loadouts, reason))
		{
			context.Fail(owner + ": loadouts: " + reason);
			return false;
		}
		return true;
	}

	// Checks that read VoroDeploy's compiled arenas, run once its service is
	// ready: every entry's combat arena, and the warm-up contract
	// MS_VoroSpawnAdapterComponent enforces when a warm-up opens.
	static void ValidateSpawnArenas(MS_StartupContext context, VDEP_SpawnServiceComponent service)
	{
		array<int> warmupAreaIds = {};
		foreach (MS_CompiledArenaAuthoring arena : context.m_Compiled.m_Matchups.m_aArenas)
		{
			foreach (MS_CompiledMatchupAuthoring entry : arena.m_aCompiledMatchups)
			{
				string combatKey = MS_MatchupCompiler.BuildCombatArenaKey(entry.m_sMatchupId);
				if (!service.HasArena(combatKey))
					context.Fail("entry " + entry.m_sMatchupId + ": VoroDeploy compiled no combat arena " + combatKey);
				context.m_Compiled.ModeOf(entry.m_Matchup).ValidateSpawnAreas(context, arena, entry);
				if (!warmupAreaIds.Contains(entry.m_iWarmupAreaId))
					warmupAreaIds.Insert(entry.m_iWarmupAreaId);
			}
		}
		foreach (int areaId : warmupAreaIds)
		{
			MS_CompiledWarmupAreaAuthoring area = context.m_Compiled.m_Matchups.FindWarmupAreaById(areaId);
			string owner = "warm-up area " + areaId.ToString();
			if (!area)
			{
				context.Fail(owner + ": not compiled");
				continue;
			}
			string key = area.GetVoroArenaKey();
			PolylineShapeEntity target;
			if (!service.TryGetArenaOverallPolylineTargetEntity(key, target) || target != area.m_Area)
				context.Fail(owner + ": VoroDeploy arena " + key + " does not use the area's polygon as its overall area");
			else if (!service.HasArenaAffiliationBinding(key, VDEP_ESpawnAffiliation.TEAMLESS))
				context.Fail(owner + ": VoroDeploy arena " + key + " has no teamless spawn zone");
		}
	}

	static void ValidateGameMode(MS_StartupContext context)
	{
		// Services every Mil Slop match uses, whatever its mode.
		array<typename> shared = {MS_ScenarioHostComponent, RplComponent, MS_DeploymentStateComponent,
			MS_GeoDeploymentComponent, MS_VoroSpawnAdapterComponent, MS_TeamSelectionComponent,
			MS_FactionIntegrationComponent, RV_PlayZoneComponent, RV_PlayZoneSelectionComponent,
			RV_VeilMotionComponent, VDEP_SpawnServiceComponent, VDEP_SpawnGeometryComponent, MS_WarmupLoadoutComponent,
			MS_SpectatorComponent, MS_PersonalRadioComponent};
		foreach (typename component : shared)
			context.RequireComponent(component);
		context.RequireResource(MS_PersonalRadioComponent.RADIO_PREFAB, GenericEntity, "warm-up");
		if (!context.m_GameMode)
			return;
		SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.Cast(
			context.m_GameMode.FindComponent(SCR_RespawnSystemComponent));
		if (!respawn || !MS_SpawnLogic.Cast(respawn.GetSpawnLogic()))
			context.Fail("runtime: game mode requires SCR_RespawnSystemComponent with MS_SpawnLogic");
		MS_TeamSelectionComponent teams = MS_TeamSelectionComponent.Cast(
			context.m_GameMode.FindComponent(MS_TeamSelectionComponent));
		if (teams && teams.UsesProfileConfigOverride())
			context.Fail("teams: Salt Line's profile override would replace the faction configurator's teams; turn Use Profile Config Override off");
		MS_WarmupLoadoutComponent warmup = MS_WarmupLoadoutComponent.Cast(
			context.m_GameMode.FindComponent(MS_WarmupLoadoutComponent));
		MS_OPZOIdentityAdapterComponent identity = MS_OPZOIdentityAdapterComponent.Cast(
			context.m_GameMode.FindComponent(MS_OPZOIdentityAdapterComponent));
		bool requirePlayerPrefab = warmup && warmup.IsEnabled() && warmup.RequiresPlayerCharacterPrefab();
		if (identity)
			identity.ValidateCharacters(context, requirePlayerPrefab);
		else if (requirePlayerPrefab)
			context.Fail("identity: warm-up requires a per-player character, which only MS_OPZOIdentityAdapterComponent supplies");
		ValidateBoundaryRuntime(context);
	}

	// The shared RainbowVeil runtime owns the boundary curtain and zone
	// membership every arena activation uses.
	protected static void ValidateBoundaryRuntime(MS_StartupContext context)
	{
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(context.m_GameMode.FindComponent(RV_RuntimeComponent));
		if (!runtime)
		{
			context.RequireComponent(RV_BoundaryCurtainComponent);
			return;
		}
		Resource resource = Resource.Load(runtime.GetRuntimePrefab());
		IEntitySource source;
		if (resource && resource.IsValid())
			source = resource.GetResource().ToEntitySource();
		typename type;
		if (source)
			type = source.GetClassName().ToType();
		if (!type || !type.IsInherited(RV_RuntimeEntity))
		{
			context.Fail("boundary runtime: invalid RV_RuntimeEntity prefab: " + runtime.GetRuntimePrefab());
			return;
		}
		if (!HasComponentSource(source, RV_BoundaryCurtainComponent))
			context.Fail("boundary runtime: prefab is missing RV_BoundaryCurtainComponent");
		if (!HasComponentSource(source, RV_ZoneMembershipComponent))
			context.Fail("boundary runtime: prefab is missing RV_ZoneMembershipComponent");
	}

	static bool HasComponentSource(IEntitySource source, typename component)
	{
		for (int index = 0; index < source.GetComponentCount(); index++)
		{
			typename candidate = source.GetComponent(index).GetClassName().ToType();
			if (candidate && candidate.IsInherited(component))
				return true;
		}
		return false;
	}

	static bool IsPrefabOf(ResourceName prefab, typename type)
	{
		if (prefab.IsEmpty())
			return false;
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return false;
		IEntitySource source = resource.GetResource().ToEntitySource();
		if (!source)
			return false;
		typename prefabType = source.GetClassName().ToType();
		return prefabType && prefabType.IsInherited(type);
	}
}
