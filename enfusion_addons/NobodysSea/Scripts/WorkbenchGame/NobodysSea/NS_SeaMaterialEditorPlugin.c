class NS_SeaMaterialEditorDialog
{
	[Attribute("8", UIWidgets.Slider, "Independent sea-state material pair to edit.", "0 9 1")]
	int m_iSeaState = 8;
	[Attribute("1", UIWidgets.CheckBox, "Preview in Edit mode and leave sea controllers in live material tuning. Changes are undoable; the world is not saved.")]
	bool m_bPreview = true;
	[ButtonAttribute("Edit materials", true)]
	bool Apply() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

[WorkbenchPluginAttribute(name: "Edit Sea State Materials", description: "Open and preview a sea state's independent materials without Play.", wbModules: {"WorldEditor", "ResourceManager"}, category: "Nobody's Sea")]
class NS_SeaMaterialEditorPlugin : WorkbenchPlugin
{
	static const ResourceName TEMPLATES = "{43D3EDF0599D456D}Prefabs/NS_SeaStateController.et";
	protected ref NS_SeaMaterialEditorDialog m_Options;
	override void Run()
	{
		if (!m_Options) m_Options = new NS_SeaMaterialEditorDialog();
		if (Workbench.ScriptDialog("Edit sea-state materials", "Choose State 0-9; save changes in the Material Editor.", m_Options) != 1) return;
		ResourceName simulation, surface;
		string reason;
		if (!GetPreset(m_Options.m_iSeaState, simulation, surface, reason)
			|| (m_Options.m_bPreview && !Preview(m_Options.m_iSeaState, simulation, surface, reason)))
		{ Workbench.Dialog("Cannot open sea-state material", reason); return; }
		string unavailable;
		if (!Workbench.OpenResource(simulation.GetPath())) unavailable = simulation;
		if (!Workbench.OpenResource(surface.GetPath())) unavailable += "\n" + surface;
		if (!unavailable.IsEmpty()) Workbench.Dialog("Cannot open sea-state materials", unavailable.Trim());
	}

	static bool GetPreset(int code, out ResourceName simulation, out ResourceName surface, out string reason)
	{
		reason = string.Format("State %1 needs a material pair in NS_SeaStateController.et.", code);
		Resource resource = Resource.Load(TEMPLATES);
		BaseContainer entry = FindPreset(resource, code);
		return entry && entry.Get("m_rSimulationPreset", simulation) && entry.Get("m_rSurfacePreset", surface)
			&& !simulation.IsEmpty() && !surface.IsEmpty();
	}

	//! A state's Wave Height in NS_SeaStateController.et, or 0.
	static float GetPresetWaveHeight(int code)
	{
		Resource resource = Resource.Load(TEMPLATES);
		BaseContainer entry = FindPreset(resource, code);
		float height;
		if (entry) entry.Get("m_fWaveHeight", height);
		return height;
	}

	protected static BaseContainer FindPreset(Resource resource, int code)
	{
		IEntityComponentSource controller = SCR_BaseContainerTools.FindComponentSource(resource, "NS_SeaStateComponent");
		BaseContainerList templates;
		if (controller && code >= 0 && code <= 9) templates = controller.GetObjectArray("m_aTemplates");
		for (int i = 0; templates && i < templates.Count(); i++)
		{
			BaseContainer entry = templates.Get(i);
			int entryCode;
			if (entry.Get("m_iCode", entryCode) && entryCode == code) return entry;
		}
		return null;
	}

	static bool GetOcean(out IEntitySource source, out GenericWorldEntity ocean, out string reason)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor) api = editor.GetApi();
		reason = "Open an ocean world and stop Play before previewing.";
		if (!api || !api.GetWorld() || api.IsGameMode() || api.IsPrefabEditMode()) return false;
		for (int i = 0; i < api.GetEditorEntityCount(); i++)
		{
			IEntitySource candidate = api.GetEditorEntity(i);
			GenericWorldEntity entity = GenericWorldEntity.Cast(api.SourceToEntity(candidate));
			if (!entity) continue;
			if (ocean) { reason = "The world has multiple ocean world entities; choose a scene with one global ocean."; return false; }
			source = candidate; ocean = entity;
		}
		if (!ocean) { reason = "The open world has no native ocean world entity. Rivers and lakes do not use sea states."; return false; }
		return true;
	}

	static bool Preview(int code, ResourceName simulation, ResourceName surface, out string reason)
	{
		IEntitySource ocean;
		GenericWorldEntity entity;
		if (!GetOcean(ocean,entity,reason)) return false;
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api = editor.GetApi();
		array<IEntitySource> roots = {}, sequences = {};
		array<BaseContainer> sources = {};
		array<ref ContainerID> paths = {};
		array<string> keys = {}, values = {}, previous = {};
		array<bool> direct = {};
		for (int entityIndex = 0; entityIndex < api.GetEditorEntityCount(); entityIndex++)
		{
			IEntitySource source = api.GetEditorEntity(entityIndex);
			// Playground controllers are spawned at Play, so configure their owner too.
			if (NS_TestConfiguratorEntity.Cast(api.SourceToEntity(source)))
			{
				BaseContainer settings = source.GetObject("m_Settings");
				if (!settings) { reason = "The test configurator needs its Settings before previewing."; return false; }
				ContainerID settingsPath = {new ContainerIdPathEntry("m_Settings")};
				roots.Insert(source); sources.Insert(settings); paths.Insert(settingsPath);
				keys.Insert("m_bLiveMaterialTuning"); values.Insert("1");
			}
			for (int componentIndex = 0; componentIndex < source.GetComponentCount(); componentIndex++)
			{
				IEntityComponentSource component = source.GetComponent(componentIndex);
				if (component.GetClassName() != "NS_SeaStateComponent") continue;
				ContainerID path = {new ContainerIdPathEntry("components", componentIndex)};
				array<string> controllerKeys = {"m_rSimulationMaterial", "m_rSurfaceMaterial", "m_iInitialCode", "m_bLiveMaterialTuning"};
				foreach (string key : controllerKeys) { roots.Insert(source); sources.Insert(component); paths.Insert(path); keys.Insert(key); }
				values.Insert(simulation); values.Insert(surface); values.Insert(code.ToString()); values.Insert("1");
			}
		}
		roots.Insert(ocean); sources.Insert(ocean); paths.Insert(null); keys.Insert("OceanSimulation"); values.Insert(simulation);
		roots.Insert(ocean); sources.Insert(ocean); paths.Insert(null); keys.Insert("OceanMaterial"); values.Insert(surface);
		for (int index = 0; index < roots.Count(); index++)
		{
			IEntitySource root = roots[index];
			if (api.IsEntityLayerLockedHierarchy(root.GetSubScene(), root.GetLayerID())) { reason = "Unlock the ocean and controller layers before previewing."; return false; }
			if (sequences.Find(root) < 0) sequences.Insert(root);
			string oldValue;
			int oldCode;
			bool oldLive;
			if (keys[index] == "m_iInitialCode") { sources[index].Get(keys[index], oldCode); oldValue = oldCode.ToString(); }
			else if (keys[index] == "m_bLiveMaterialTuning") { sources[index].Get(keys[index], oldLive); oldValue = "0"; if (oldLive) oldValue = "1"; }
			else sources[index].Get(keys[index], oldValue);
			previous.Insert(oldValue); direct.Insert(sources[index].IsVariableSetDirectly(keys[index]));
		}
		NS_SeaHeightCalibration.Stop("Sea state switched; calibration stopped");
		NS_EditorSeaTransition.Restore();
		if (!api.BeginEntityAction("Preview sea state " + code)) { reason = "World Editor is processing another edit."; return false; }
		foreach (IEntitySource begin : sequences) api.BeginEditSequence(begin);
		bool success = true;
		for (int write = 0; write < roots.Count(); write++)
			if (!api.SetVariableValue(roots[write], paths[write], keys[write], values[write])) { success = false; break; }
		if (!success)
		{
			for (int restore = 0; restore < roots.Count(); restore++)
				if (direct[restore]) api.SetVariableValue(roots[restore], paths[restore], keys[restore], previous[restore]);
				else api.ClearVariableValue(roots[restore], paths[restore], keys[restore]);
			reason = "World Editor could not assign the preset; original properties were restored.";
		}
		for (int finish = sequences.Count() - 1; finish >= 0; finish--) api.EndEditSequence(sequences[finish]);
		api.EndEntityAction();
		return success;
	}
}
