class NS_SeaHeightCalibrationDialog
{
	[Attribute("4", UIWidgets.Slider, "Calibrate to the upper limit of this state's defined height band. State 0 has a zero upper limit and cannot use a percentage tolerance.", "1 8 1")]
	int m_iSeaState = 4;
	[Attribute("430 0 6900", UIWidgets.Coords, "Southwest corner of the measurement grid. All 64 probes must be offshore; the grid automatically covers one OceanPatchSize.", "inf inf purpose=coords space=world")]
	vector m_vProbeOrigin = "430 0 6900";
	[ButtonAttribute("Start calibration", true)]
	bool Apply() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

[WorkbenchPluginAttribute(name: "Calibrate Sea Height", description: "Adjust and save a sea state's height correction after a stable measurement within its upper-limit tolerance.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_SeaHeightCalibrationPlugin : WorldEditorPlugin
{
	protected ref NS_SeaHeightCalibrationDialog m_Options;
	override void Run()
	{
		if (NS_SeaHeightCalibration.IsRunning())
		{
			Workbench.Dialog("Sea height calibration",NS_SeaHeightCalibration.Status(),"Use Stop Sea Height Calibration to cancel and restore the saved correction.");
			return;
		}
		if (!m_Options) m_Options = new NS_SeaHeightCalibrationDialog();
		if (Workbench.ScriptDialog("Calibrate sea height", "Save any material edits first. Assigns the selected state, then measures and adjusts it in Edit mode. Keep ocean animation running. Clearly excessive height can trigger an early decrease; an early increase requires height below half the lower limit. Early corrections require at least 60 seconds, 100 waves, passing consistency checks and three consecutive readings. Completion needs one stable 180-300 second sample within the target tolerance. Saves only OceanHeightCorrection on success. Stops after 30 minutes if it cannot converge.",m_Options) != 1) return;
		string reason;
		if (!Start(m_Options.m_iSeaState,m_Options.m_vProbeOrigin,reason)) Workbench.Dialog("Cannot calibrate sea height",reason);
	}

	static bool Start(int code, vector origin, out string reason)
	{
		if (NS_SeaHeightCalibration.IsRunning()) { reason = "A calibration is already running."; return false; }
		if (NS_SeaHeightCalibration.Target(code) <= 0) { reason = "Choose State 1-8; other states have no positive, bounded upper limit."; return false; }
		ResourceName simulation, surface;
		if (!NS_SeaMaterialEditorPlugin.GetPreset(code,simulation,surface,reason)
			|| !NS_SeaMaterialEditorPlugin.Preview(code,simulation,surface,reason)) return false;
		IEntitySource source;
		GenericWorldEntity ocean;
		if (!NS_SeaMaterialEditorPlugin.GetOcean(source,ocean,reason)) return false;
		return NS_SeaHeightCalibration.Start(code,ocean,simulation,surface,origin,reason);
	}

	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		NS_SeaHeightCalibration.Stop("Play started; calibration stopped");
	}
}

[WorkbenchPluginAttribute(name: "Sea Height Calibration Status", description: "Show calibration progress or its last result.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_SeaHeightCalibrationStatusPlugin : WorkbenchPlugin
{
	override void Run() { Workbench.Dialog("Sea height calibration",NS_SeaHeightCalibration.Status()); }
}

[WorkbenchPluginAttribute(name: "Stop Sea Height Calibration", description: "Cancel calibration and restore the saved ocean height correction.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_StopSeaHeightCalibrationPlugin : WorkbenchPlugin
{
	override void Run() { NS_SeaHeightCalibration.Stop(); }
}
