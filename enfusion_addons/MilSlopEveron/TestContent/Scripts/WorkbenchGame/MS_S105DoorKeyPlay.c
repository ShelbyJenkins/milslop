[WorkbenchPluginAttribute(name: "Play S105 door key test", wbModules: {"WorldEditor"}, category: "Mil Slop/Testing")]
class MS_S105DoorKeyPlay : WorldEditorPlugin
{
	override void RunCommandline()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor || !editor.GetApi() || !editor.GetApi().GetWorld())
		{
			Print("S105 door key test requires a loaded world", LogLevel.ERROR);
			return;
		}

		editor.SwitchToGameMode(false, true);
	}
}
