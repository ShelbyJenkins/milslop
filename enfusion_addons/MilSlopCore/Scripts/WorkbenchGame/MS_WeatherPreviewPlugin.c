#ifdef WORKBENCH
class MS_WeatherConditionDialog
{
	[Attribute("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf", UIWidgets.ResourceNamePicker, "Starting condition. Also used by Preview Weather and Edit Weather Config.", params: "conf")]
	ResourceName m_rFrom = "{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf";
	[Attribute("12", UIWidgets.EditBox, "Game seconds per real second. Determines native weather timing; 1 is real time. At 12x a smooth transition needs at least 51 seconds.", "0.1 3600 0.1")]
	float m_fTimeScale = 12;
	[Attribute("12", UIWidgets.EditBox, "Starting hour for lighting.", "0 23.99 0.1")]
	float m_fHour = 12;
	[Attribute("1", UIWidgets.CheckBox, "Hold the sun at Hour while weather advances at Time Scale.")]
	bool m_bHoldLighting = true;
	[Attribute("-1", UIWidgets.EditBox, "Compass FROM bearing held for the whole preview, as for a round: 0 North, 90 East. -1 holds the native direction.", "-1 359 1")]
	int m_iWind = -1;
	[ButtonAttribute("Apply", true)]
	bool Apply() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

class MS_WeatherPreviewDialog : MS_WeatherConditionDialog
{
	[Attribute("{5CB5FE49BDFE1C49}Configs/Weather/MS_OvercastWithLightRainAndFog.conf", UIWidgets.ResourceNamePicker, "Destination condition for the transition.", params: "conf")]
	ResourceName m_rTo = "{5CB5FE49BDFE1C49}Configs/Weather/MS_OvercastWithLightRainAndFog.conf";
	[Attribute("60", UIWidgets.EditBox, "Transition duration in real seconds, like a Mil Slop weather rule. Zero switches immediately.", "0 7200 1")]
	float m_fSeconds = 60;
}

class MS_EditWeatherDialog
{
	[Attribute("", UIWidgets.ResourceNamePicker, "WeatherVariant config to edit in Resource Manager.", params: "conf")]
	ResourceName m_rConfig;
	[ButtonAttribute("Open config", true)]
	bool Apply() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

// Shared choices let a condition be opened, saved, then previewed again.
class MS_WeatherPreviewOptions
{
	static ref MS_WeatherPreviewDialog s_Options;
	static MS_WeatherPreviewDialog Get()
	{
		if (!s_Options) s_Options = new MS_WeatherPreviewDialog();
		return s_Options;
	}
	static void CopyCondition(MS_WeatherConditionDialog from, MS_WeatherConditionDialog to)
	{
		to.m_rFrom = from.m_rFrom; to.m_fTimeScale = from.m_fTimeScale; to.m_fHour = from.m_fHour;
		to.m_bHoldLighting = from.m_bHoldLighting; to.m_iWind = from.m_iWind;
	}
}

[WorkbenchPluginAttribute(name: "Preview Weather Transition", description: "Preview two weather configs in Edit mode with real seconds and a game-time scale. No catalog refresh or Play required.", wbModules: {"WorldEditor"}, category: "Mil Slop Weather")]
class MS_WeatherTransitionPlugin : WorldEditorPlugin
{
	override void Run()
	{
		MS_EditorWeatherPreview.Cleanup();
		MS_WeatherPreviewDialog options = MS_WeatherPreviewOptions.Get();
		if (Workbench.ScriptDialog("Preview weather transition", "From to To, using native weather blending. Save config edits, then run again to preview them. Restore Weather Preview ends the preview.", options) != 1) return;
		string reason;
		if (!Start(options, true, reason)) Workbench.Dialog("Cannot preview weather", reason);
	}

	static bool Start(MS_WeatherPreviewDialog options, bool transition, out string reason)
	{
		ResourceName target = options.m_rFrom;
		float seconds;
		if (transition) { target = options.m_rTo; seconds = options.m_fSeconds; }
		return MS_EditorWeatherPreview.Start(options.m_rFrom, target, seconds, options.m_fTimeScale,
			options.m_fHour, options.m_bHoldLighting, options.m_iWind, reason);
	}

	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		MS_EditorWeatherPreview.Restore();
	}

	override void OnGameModeEnded()
	{
		MS_EditorWeatherPreview.Cleanup();
	}
}

[WorkbenchPluginAttribute(name: "Preview Weather", description: "Preview From as a fixed weather condition in Edit mode. Does not change the world's authored weather rules.", wbModules: {"WorldEditor"}, category: "Mil Slop Weather")]
class MS_FixedWeatherPreviewPlugin : WorkbenchPlugin
{
	override void Run()
	{
		MS_EditorWeatherPreview.Cleanup();
		MS_WeatherPreviewDialog options = MS_WeatherPreviewOptions.Get();
		MS_WeatherConditionDialog condition = new MS_WeatherConditionDialog();
		MS_WeatherPreviewOptions.CopyCondition(options, condition);
		if (Workbench.ScriptDialog("Preview weather", "Hold this condition in Edit mode. Save config edits and preview again to see the changes.", condition) != 1) return;
		MS_WeatherPreviewOptions.CopyCondition(condition, options);
		string reason;
		if (!MS_WeatherTransitionPlugin.Start(options, false, reason)) Workbench.Dialog("Cannot preview weather", reason);
	}
}

[WorkbenchPluginAttribute(name: "Edit Weather Config", description: "Open a weather variant in Resource Manager. Save changes and run Preview Weather again to see them without a rebuild.", wbModules: {"WorldEditor", "ResourceManager"}, category: "Mil Slop Weather")]
class MS_EditWeatherConfigPlugin : WorkbenchPlugin
{
	override void Run()
	{
		MS_EditorWeatherPreview.Cleanup();
		MS_WeatherPreviewDialog options = MS_WeatherPreviewOptions.Get();
		MS_EditWeatherDialog edit = new MS_EditWeatherDialog();
		edit.m_rConfig = options.m_rFrom;
		if (Workbench.ScriptDialog("Edit weather config", "Save the config in Resource Manager, then run Preview Weather or Preview Weather Transition again.", edit) != 1) return;
		options.m_rFrom = edit.m_rConfig;
		string reason;
		if (!MS_MatchWeatherPresets.Validate(options.m_rFrom, reason)) { Workbench.Dialog("Cannot open weather config", reason); return; }
		if (!Workbench.OpenResource(options.m_rFrom.GetPath())) Workbench.Dialog("Cannot open weather config", options.m_rFrom);
	}
}

[WorkbenchPluginAttribute(name: "Restore Weather Preview", description: "Stop the editor preview and restore the original weather catalog, clock and overrides.", wbModules: {"WorldEditor"}, category: "Mil Slop Weather")]
class MS_RestoreWeatherPreviewPlugin : WorkbenchPlugin
{
	override void Run() { MS_EditorWeatherPreview.Cleanup(); }
}

modded class MS_WeatherCatalogPlugin
{
	override void Run()
	{
		if (!MS_EditorWeatherPreview.Cleanup()) return;
		super.Run();
	}
}
#endif
