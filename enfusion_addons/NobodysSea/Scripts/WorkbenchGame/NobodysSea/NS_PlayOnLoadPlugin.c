//! Trial Play launcher and the Play session's ocean material binding.
//! -plugin=NS_PlayOnLoadPlugin starts Play after -load opens the world.
[WorkbenchPluginAttribute(name: "NS Play On Load", description: "Starts Play for the loaded Nobody's Sea trial world.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_PlayOnLoadPlugin : WorldEditorPlugin
{
	override void RunCommandline()
	{
		BaseContainer project = Workbench.GetGameProjectSettings();
		string projectId;
		if (!project || !project.Get("ID", projectId) || (projectId != "NobodysSea" && projectId != "NobodysSeaTrials"))
		{
			Print("NS_TRIAL event=play_failed reason=wrong_project", LogLevel.ERROR);
			return;
		}
		Print("NS_TRIAL event=project_loaded id=" + projectId, LogLevel.NORMAL);

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor || !worldEditor.GetApi() || !worldEditor.GetApi().GetWorld())
		{
			Print("NS_TRIAL event=play_failed reason=no_world", LogLevel.ERROR);
			return;
		}

		Print("NS_TRIAL event=play_requested", LogLevel.DEBUG);
		worldEditor.SwitchToGameMode(false, false);
	}

	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor) api = editor.GetApi();
		IEntitySource ocean;
		bool unique = true;
		for (int i = 0; api && i < api.GetEditorEntityCount(); i++)
		{
			IEntitySource source = api.GetEditorEntity(i);
			if (!source) continue;
			typename entityType = source.GetClassName().ToType();
			if (!entityType || !entityType.IsInherited(GenericWorldEntity)) continue;
			if (ocean) { unique = false; break; }
			ocean = source;
		}
		ResourceName simulation, surface;
		bool known = unique && ocean && ocean.Get("OceanSimulation", simulation) && ocean.Get("OceanMaterial", surface);
		BaseWorld world;
		if (GetGame()) world = GetGame().GetWorld();
		NS_OceanMaterialBinding.SetWorldSource(world, simulation, surface, known);
		PrintFormat("NS_TRIAL event=play_started world=%1 play_from_camera=%2", worldName, playFromCameraPos);
	}

	override void OnGameModeEnded()
	{
		NS_OceanMaterialBinding.ClearWorldSource();
	}
}
