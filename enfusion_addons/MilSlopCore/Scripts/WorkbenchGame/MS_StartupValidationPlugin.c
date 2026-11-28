#ifdef WORKBENCH
class MS_StartupValidationReport : JsonApiStruct
{
	string status = "failed";
	string world;
	int elapsedMs;
	int matchups;
	ref array<string> errors = {};
	ref array<string> warnings = {};

	void MS_StartupValidationReport()
	{
		RegV("status");
		RegV("world");
		RegV("elapsedMs");
		RegV("matchups");
		RegV("errors");
		RegV("warnings");
	}
}

class MS_StartupValidation
{
	static MS_StartupValidationReport Run()
	{
		MS_StartupValidationReport report = new MS_StartupValidationReport();
		int started = System.GetTickCount();
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor) api = editor.GetApi();
		if (!api || !api.GetWorld() || api.IsGameMode() || api.IsPrefabEditMode()
			|| api.IsDoingEditAction() || api.UndoOrRedoIsRestoring())
		{
			report.errors.Insert("Open a Mil Slop world in Edit mode before validating startup.");
			return report;
		}
		api.GetWorldPath(report.world);
		array<IEntity> entities = {};
		map<EntityID, bool> visited = new map<EntityID, bool>();
		for (int rootIndex = 0; rootIndex < api.GetEditorEntityCount(); rootIndex++)
			CollectEntities(api, api.GetEditorEntity(rootIndex), entities, visited);
		IEntity gameMode;
		int gameModes;
		FactionManager factions;
		SCR_LoadoutManager loadouts;
		foreach (IEntity entity : entities)
		{
			if (SCR_BaseGameMode.Cast(entity)) { gameMode = entity; gameModes++; }
			if (FactionManager.Cast(entity)) factions = FactionManager.Cast(entity);
			if (SCR_LoadoutManager.Cast(entity)) loadouts = SCR_LoadoutManager.Cast(entity);
		}
		if (gameModes != 1)
		{
			report.errors.Insert("runtime: expected one game mode, found " + gameModes.ToString());
			gameMode = null;
		}
		MS_ScenarioSeaComponent sea = MS_ScenarioSeaComponent.Cast(FindController(entities, MS_ScenarioSeaComponent, report));
		MS_ScenarioWeatherComponent weather = MS_ScenarioWeatherComponent.Cast(FindController(entities, MS_ScenarioWeatherComponent, report));
		MS_ScenarioCompiledAuthoring compiled;
		string reason;
		if (!MS_ScenarioAssemblyCompiler.Compile(api.GetWorld(), compiled, reason))
			report.errors.Insert("assembly: " + reason);
		// The server runs the same checks after it configures its modes.
		MS_StartupContext startup = new MS_StartupContext(api.GetWorld(), gameMode, factions, loadouts, compiled);
		if (gameMode)
			MS_StartupValidator.Validate(startup);
		report.errors.InsertAll(startup.m_aErrors);
		if (compiled)
		{
			report.matchups = compiled.m_Playlist.Count();
			if (!AL_RuntimeConfigComponent.ValidateConfiguration(compiled.m_Root.CreateTeamMatchConfiguration(), reason))
				report.errors.Insert("team match configuration: " + reason);
			if (!MS_ScenarioAssemblyCompiler.ResolveModeTimeLimits(compiled, reason))
				report.errors.Insert("durations: " + reason);
			else
			{
				if (!MS_ScenarioSeaComponent.ValidateSchedules(compiled, reason))
					report.errors.Insert("sea schedules: " + reason);
				if (weather && !MS_ScenarioWeatherComponent.ValidateConfiguration(compiled, reason, weather))
					report.errors.Insert("weather: " + reason);
			}
			MS_HostCoordinator coordinator = new MS_HostCoordinator();
			if (!coordinator.Configure(compiled.m_sWorldId, compiled.m_Policy, compiled.m_Playlist,
				compiled.m_Arenas, reason)) report.errors.Insert("host: " + reason);
		}
		if (sea) ValidateSea(sea, report);
		if (sea && compiled && !sea.ValidateWeatherDriving(compiled, reason))
			report.errors.Insert("sea: " + reason);
		report.warnings.Insert("Checks authored configuration in the open world. Inland water surfaces require Play; server profile overrides, runtime spawning, networking and resource allocation require a hosted check.");
		if (report.errors.IsEmpty()) report.status = "passed";
		report.elapsedMs = System.GetTickCount() - started;
		foreach (string error : report.errors)
			Print("MS_STARTUP_VALIDATION error=" + error, LogLevel.ERROR);
		PrintFormat("MS_STARTUP_VALIDATION status=%1 errors=%2 matchups=%3 elapsedMs=%4 world=%5",
			report.status, report.errors.Count(), report.matchups, report.elapsedMs, report.world);
		return report;
	}

	protected static void CollectEntities(WorldEditorAPI api, IEntitySource source, array<IEntity> entities, map<EntityID, bool> visited)
	{
		if (!source || visited.Contains(source.GetID())) return;
		visited.Set(source.GetID(), true);
		IEntity entity = api.SourceToEntity(source);
		if (entity && (SCR_BaseGameMode.Cast(entity) || FactionManager.Cast(entity) || SCR_LoadoutManager.Cast(entity)
			|| entity.FindComponent(MS_ScenarioSeaComponent) || entity.FindComponent(MS_ScenarioWeatherComponent)))
			entities.Insert(entity);
		for (int index = 0; index < source.GetNumChildren(); index++)
			CollectEntities(api, source.GetChild(index), entities, visited);
	}

	protected static void RequireComponent(IEntity owner, typename component, MS_StartupValidationReport report)
	{
		if (!owner || !owner.FindComponent(component))
			report.errors.Insert("runtime: missing " + component.ToString());
	}

	protected static ScriptComponent FindController(array<IEntity> entities, typename component, MS_StartupValidationReport report)
	{
		ScriptComponent found;
		int count;
		foreach (IEntity entity : entities)
		{
			ScriptComponent candidate = ScriptComponent.Cast(entity.FindComponent(component));
			if (candidate) { found = candidate; count++; }
		}
		if (count != 1)
		{
			report.errors.Insert("runtime: expected one " + component.ToString() + ", found " + count.ToString());
			return null;
		}
		RequireComponent(found.GetOwner(), RplComponent, report);
		return found;
	}

	protected static void ValidateSea(MS_ScenarioSeaComponent controller, MS_StartupValidationReport report)
	{
		NS_SeaStateComponent sea = NS_SeaStateComponent.Cast(controller.GetOwner().FindComponent(NS_SeaStateComponent));
		if (!sea)
		{
			report.errors.Insert("sea: Mil Slop sea controller requires NS_SeaStateComponent");
			return;
		}
		IEntitySource source;
		GenericWorldEntity ocean;
		ResourceName simulation, surface;
		string reason;
		if (!NS_SeaMaterialEditorPlugin.GetOcean(source, ocean, reason))
			report.errors.Insert("sea: " + reason);
		else if (!source.Get("OceanSimulation", simulation) || !source.Get("OceanMaterial", surface))
			report.errors.Insert("sea: ocean materials unavailable");
		else if (!NS_OceanRebuild.ValidateInputs(source, reason) || !sea.ValidateStateMaterials(simulation, surface, 8, reason))
			report.errors.Insert("sea: " + reason);
	}
}

class MS_ValidateStartup : NetApiHandler
{
	override JsonApiStruct GetRequest() { return new JsonApiStruct(); }
	override JsonApiStruct GetResponse(JsonApiStruct request) { return MS_StartupValidation.Run(); }
}

[WorkbenchPluginAttribute(name: "Validate Server Startup", description: "Check the open world's startup configuration without Play. Reports errors in the log; does not save or change the world.", wbModules: {"WorldEditor"}, category: "Mil Slop")]
class MS_StartupValidationPlugin : WorkbenchPlugin
{
	override void RunCommandline()
	{
		MS_StartupValidationReport report = MS_StartupValidation.Run();
		if (report.status == "passed") Workbench.Exit(0);
		else Workbench.Exit(1);
	}

	override void Run()
	{
		MS_StartupValidationReport report = MS_StartupValidation.Run();
		string message = string.Format("%1: %2 error(s), %3 matchup(s), %4 ms.", report.status,
			report.errors.Count(), report.matchups, report.elapsedMs);
		foreach (string error : report.errors) message += "\n" + error;
		foreach (string warning : report.warnings) message += "\n\n" + warning;
		Workbench.Dialog("Mil Slop startup validation", message);
	}
}
#endif
