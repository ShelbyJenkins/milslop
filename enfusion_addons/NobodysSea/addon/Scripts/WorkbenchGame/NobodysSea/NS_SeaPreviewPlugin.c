class NS_SwitchSeaStateDialog
{
	[Attribute("4", UIWidgets.Slider, "Sea state to assign to the open world's ocean.", "0 9 1")]
	int m_iTargetSeaState = 4;
	[ButtonAttribute("Switch sea state", true)]
	bool Apply() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

[WorkbenchPluginAttribute(name: "Switch Sea State", description: "Assign a sea state in Edit mode without opening materials. Undo restores the scene.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_SwitchSeaStatePlugin : WorkbenchPlugin
{
	protected ref NS_SwitchSeaStateDialog m_Options;
	override void Run()
	{
		if (!m_Options) m_Options = new NS_SwitchSeaStateDialog();
		if (Workbench.ScriptDialog("Switch sea state", "Assign an ocean preset to this scene. The change is undoable; save the world to keep it.",m_Options) != 1) return;
		ResourceName simulation, surface; string reason;
		if (!NS_SeaMaterialEditorPlugin.GetPreset(m_Options.m_iTargetSeaState,simulation,surface,reason)
			|| !NS_SeaMaterialEditorPlugin.Preview(m_Options.m_iTargetSeaState,simulation,surface,reason))
			Workbench.Dialog("Cannot switch sea state",reason);
	}
}

class NS_SeaTransitionDialog
{
	[Attribute("0", UIWidgets.Slider, "Sea state the ocean jumps to when the preview starts.", "0 9 1")]
	int m_iStartingSeaState;
	[Attribute("4", UIWidgets.Slider, "Sea state the preview transitions to.", "0 9 1")]
	int m_iTargetSeaState = 4;
	[Attribute("10", UIWidgets.EditBox, "Total transition duration in seconds, shared across consecutive sea states without intermediate holds.")]
	float m_fTransitionSeconds = 10;
	[Attribute("0.5", UIWidgets.EditBox, "Most wave height, in metres, one flash step may change, like the sea controller's Flash Height Step. The preview jumps at each step, using the templates' Wave Height, and shows no flash.")]
	float m_fFlashHeightStep = 0.5;
	[ButtonAttribute("Preview transition", true)]
	bool Apply() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

[WorkbenchPluginAttribute(name: "Preview Sea Transition", description: "Run a temporary sea-state transition in flash steps in Edit mode, without Play.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_SeaTransitionPlugin : WorldEditorPlugin
{
	protected ref NS_SeaTransitionDialog m_Options;
	override void Run()
	{
		if (!m_Options) m_Options = new NS_SeaTransitionDialog();
		if (Workbench.ScriptDialog("Preview sea transition", "Preview only: material files and world assignments stay authored. Use Restore Sea Preview when finished, or Switch Sea State to keep a preset.",m_Options) != 1) return;
		string reason;
		if (!Start(m_Options,reason)) Workbench.Dialog("Cannot preview sea transition",reason);
	}

	static bool Start(NS_SeaTransitionDialog options, out string reason)
	{
		IEntitySource source;
		GenericWorldEntity ocean;
		if (!NS_SeaMaterialEditorPlugin.GetOcean(source,ocean,reason)) return false;
		ResourceName simulation, surface;
		if (!source.Get("OceanSimulation",simulation) || !source.Get("OceanMaterial",surface))
		{ reason = "Assign both ocean materials before previewing a transition."; return false; }
		array<ref NS_SeaStateTemplate> presets = {};
		for (int code = 0; code <= 9; code++)
		{
			NS_SeaStateTemplate preset = new NS_SeaStateTemplate();
			preset.m_iCode = code;
			if (!NS_SeaMaterialEditorPlugin.GetPreset(code,preset.m_rSimulationPreset,preset.m_rSurfacePreset,reason)) return false;
			preset.m_fWaveHeight = NS_SeaMaterialEditorPlugin.GetPresetWaveHeight(code);
			presets.Insert(preset);
		}
		return NS_EditorSeaTransition.Start(ocean,simulation,surface,presets,options.m_iStartingSeaState,options.m_iTargetSeaState,options.m_fTransitionSeconds,options.m_fFlashHeightStep,reason);
	}

	//! Also tells Play which ocean materials the world authored; only World Editor plugins see Play start.
	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		NS_EditorSeaTransition.Restore();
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
	}

	override void OnGameModeEnded()
	{
		NS_OceanMaterialBinding.ClearWorldSource();
	}
}

class NS_OceanWindDirectionDialog
{
	[Attribute("0", UIWidgets.Slider, "Ocean material wind angle in degrees. Preview only; the world's weather wind is unchanged.", "0 360 1")]
	float m_fOceanWindDirection;
	[ButtonAttribute("Preview direction", true)]
	bool Apply() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

[WorkbenchPluginAttribute(name: "Set Ocean Wind Direction", description: "Preview an ocean wind direction in Edit mode. Restore Sea Preview returns to the assigned material values.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_OceanWindDirectionPlugin : WorkbenchPlugin
{
	protected ref NS_OceanWindDirectionDialog m_Options;
	override void Run()
	{
		if (!m_Options) m_Options = new NS_OceanWindDirectionDialog();
		if (Workbench.ScriptDialog("Set ocean wind direction", "Preview only. The angle also applies during sea transition previews. Restore Sea Preview, switching presets, or starting Play ends the preview.",m_Options) != 1) return;
		string reason;
		if (!Preview(m_Options.m_fOceanWindDirection,reason)) Workbench.Dialog("Cannot preview ocean wind direction",reason);
	}

	static bool Preview(float degrees, out string reason)
	{
		IEntitySource source;
		GenericWorldEntity ocean;
		if (!NS_SeaMaterialEditorPlugin.GetOcean(source,ocean,reason)) return false;
		ResourceName simulation, surface;
		if (!source.Get("OceanSimulation",simulation) || !source.Get("OceanMaterial",surface))
		{ reason = "Assign both ocean materials before previewing wind direction."; return false; }
		return NS_EditorSeaTransition.SetWindDirection(ocean,simulation,surface,degrees,reason);
	}
}

[WorkbenchPluginAttribute(name: "Restore Sea Preview", description: "Stop editor sea and direction previews and restore the scene's assigned material values.", wbModules: {"WorldEditor"}, category: "Nobody's Sea")]
class NS_RestoreSeaPreviewPlugin : WorkbenchPlugin
{
	override void Run() { NS_SeaHeightCalibration.Stop(); NS_EditorSeaTransition.Restore(); }
}
