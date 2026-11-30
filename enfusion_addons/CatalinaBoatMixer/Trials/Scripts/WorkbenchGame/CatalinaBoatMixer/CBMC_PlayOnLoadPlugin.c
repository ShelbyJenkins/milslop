//! Catalina Boat Mixer - Play On Load
//! ===========================
//!
//! Starts Play for the world Workbench was launched with, so a check that needs rendering, such as
//! the shots check, runs from the command line with no one at the editor: -plugin=CBMC_PlayOnLoadPlugin
//! runs RunCommandline once -load has loaded the world.
[WorkbenchPluginAttribute(name: "CBMC Play On Load", description: "Starts Play for the loaded world from the command line.", wbModules: {"WorldEditor"}, category: "CatalinaBoatMixer")]
class CBMC_PlayOnLoadPlugin : WorldEditorPlugin
{
	//------------------------------------------------------------------------------------------------
	override void RunCommandline()
	{
		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor || !worldEditor.GetApi() || !worldEditor.GetApi().GetWorld())
		{
			Print("CBMC event=failed check=play reason=no_world", LogLevel.ERROR);
			return;
		}

		worldEditor.SwitchToGameMode(false, false);
	}

	//------------------------------------------------------------------------------------------------
	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		if (!CBMC_Check.IsRequested())
			return;

		PrintFormat("CBMC event=play_started world=%1 play_from_camera=%2", worldName, playFromCameraPos);
	}
}
