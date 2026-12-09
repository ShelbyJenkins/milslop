//! Trial Play launcher.
//! -plugin=NS_PlayOnLoadPlugin starts Play after -load opens the world.
[WorkbenchPluginAttribute(name: "NS Play On Load", description: "Starts Play for the loaded Nobody's Sea test world.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_PlayOnLoadPlugin : WorldEditorPlugin
{
	override void RunCommandline()
	{
		BaseContainer project = Workbench.GetGameProjectSettings();
		string projectId;
		if (!project || !project.Get("ID", projectId) || projectId != "NobodysSeaTestContent")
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

		worldEditor.SwitchToGameMode(false, false);
	}

	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		PrintFormat("NS_TRIAL event=play_started world=%1 play_from_camera=%2", worldName, playFromCameraPos);
	}
}
