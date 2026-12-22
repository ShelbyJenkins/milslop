#ifdef WORKBENCH
// The engine loads its native weather state machine before Game scripts run.
// Bake references to custom variants into the world's catalog in edit mode so
// authority, clients and late joiners all use the same native state indices.
[WorkbenchPluginAttribute(name: "Refresh Weather Catalog", description: "Register the open world's selected weather configs in its native weather catalog. Includes every shared Mil Slop preset. Save the world after completion; no script reload required.", wbModules: {"WorldEditor"}, category: "Mil Slop Weather")]
class MS_WeatherCatalogPlugin : WorldEditorPlugin
{
	protected TimeAndWeatherManagerEntity m_Manager;
	protected string m_Output;
	protected int m_Started;
	protected ref array<ResourceName> m_Configs;
	protected ref array<ResourceName> m_Allowed;
	protected ProcessHandle m_Publisher;
	protected string m_Staging, m_Contents;
	protected string m_WorldPath;

	static const ResourceName VANILLA = "{145430BBF1620448}Terrains/Common/WeatherPresets/StateMachine/WeatherStates.conf";


	override void Run()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor) api = editor.GetApi();
		string worldPath;
		if (api) api.GetWorldPath(worldPath);
		if (!m_WorldPath.IsEmpty() && worldPath != m_WorldPath) Cancel();
		if (TimeAndWeatherManagerEntity.s_MSWeatherCatalogStep) { Workbench.Dialog("Weather catalog", "A refresh is already in progress."); return; }
		string reason;
		if (!Refresh(api, reason)) Workbench.Dialog("Weather catalog", reason);
	}

	protected bool Refresh(WorldEditorAPI api, out string reason)
	{
		reason = "Open a saved world in edit mode first.";
		if (!api || !api.GetWorld() || api.IsGameMode() || api.IsPrefabEditMode() || api.IsDoingEditAction() || api.UndoOrRedoIsRestoring()) return false;
		IEntitySource managerSource;
		array<ResourceName> configs = {};
		AddSharedPresets(configs);
		m_Allowed = {MS_MatchWeatherPresets.CLEAR, MS_MatchWeatherPresets.CLOUDY, MS_MatchWeatherPresets.OVERCAST, MS_MatchWeatherPresets.RAIN};
		for (int i; i < api.GetEditorEntityCount(); i++)
		{
			IEntitySource source = api.GetEditorEntity(i);
			if (TimeAndWeatherManagerEntity.Cast(api.SourceToEntity(source)))
			{
				if (managerSource) { reason = "The world must have exactly one time and weather manager."; return false; }
				managerSource = source;
			}
			if (source.GetVarIndex("m_aAllowedAutomaticPresets") >= 0)
			{
				m_Allowed = {};
				source.Get("m_aAllowedAutomaticPresets", m_Allowed);
			}
			Collect(source, configs);
			for (int component; component < source.GetComponentCount(); component++)
				Collect(source.GetComponent(component), configs);
		}
		if (!m_Allowed || m_Allowed.IsEmpty()) { reason = "Choose at least one Allowed Automatic Preset before refreshing."; return false; }
		array<ResourceName> uniqueAllowed = {};
		foreach (ResourceName allowed : m_Allowed)
		{
			if (!MS_MatchWeatherPresets.Validate(allowed, reason)) return false;
			if (!uniqueAllowed.Contains(allowed)) uniqueAllowed.Insert(allowed);
			if (!configs.Contains(allowed)) configs.Insert(allowed);
		}
		m_Allowed = uniqueAllowed;
		if (!MS_MatchWeatherPresets.ValidateRotation(m_Allowed, reason)) return false;
		if (!managerSource) { reason = "The world has no time and weather manager."; return false; }
		if (api.IsEntityLayerLockedHierarchy(managerSource.GetSubScene(), managerSource.GetLayerID()))
		{
			reason = "Unlock the weather manager's layer first.";
			return false;
		}
		string worldPath, absoluteWorld;
		api.GetWorldPath(worldPath);
		if (!Workbench.GetAbsolutePath(worldPath, absoluteWorld, true)) return false;
		string output = FilePath.StripExtension(absoluteWorld) + "_Weather.conf";
		ResourceManager resources = Workbench.GetModule(ResourceManager);
		if (!resources) { reason = "Resource Manager is unavailable."; return false; }
		string marker = "// MS weather catalog: " + worldPath + "\n";
		if (FileIO.FileExists(output))
		{
			string existing = ReadText(output);
			array<ResourceName> previous = {};
			ReadPresets(existing, previous);
			ResourceName current;
			managerSource.Get("WeatherStateMachine", current);
			string currentPath;
			Workbench.GetAbsolutePath(current.GetPath(), currentPath, true);
			currentPath.Replace("\\", "/"); currentPath.ToLower();
			string outputPath = output;
			outputPath.Replace("\\", "/"); outputPath.ToLower();
			// Recover an interrupted first refresh only when the complete file is
			// exactly our generated format. Never adopt arbitrary hand-authored data.
			if (currentPath != outputPath && !existing.StartsWith(marker) && existing != BuildCatalog(previous))
			{
				reason = "A different config occupies the catalog output path: " + output;
				return false;
			}
			foreach (ResourceName previousConfig : previous)
			{
				if (configs.Contains(previousConfig)) continue;
				// Only unused registrations may be dropped. Selected presets below
				// must still fail validation if their resource is missing or invalid.
				string previousReason;
				if (MS_MatchWeatherPresets.Validate(previousConfig, previousReason)) configs.Insert(previousConfig);
				else Print("MS_WEATHER_CATALOG removed unused invalid preset: " + previousReason, LogLevel.WARNING);
			}
		}
		// Follow authored exits so custom destination states are registered too.
		for (int index; index < configs.Count(); index++)
		{
			ResourceName config = configs[index];
			if (!MS_MatchWeatherPresets.Validate(config, reason)) return false;
			Resource configResource = Resource.Load(config);
			BaseContainer container = configResource.GetResource().ToBaseContainer();
			BaseContainerList exits;
			if (container.GetVarIndex("m_aAutomaticTransitions") >= 0) exits = container.GetObjectArray("m_aAutomaticTransitions");
			if (!exits) continue;
			for (int exitIndex; exitIndex < exits.Count(); exitIndex++)
			{
				ResourceName destination;
				exits.Get(exitIndex).Get("m_rConfig", destination);
				if (!configs.Contains(destination)) configs.Insert(destination);
			}
		}
		configs.Sort();
		string catalog = BuildCatalog(configs);
		if (catalog.IsEmpty()) { reason = "Could not build a valid weather catalog."; return false; }
		string contents = marker + catalog;
		m_Staging = string.Format("$profile:MS_WeatherCatalog_%1_%2.conf", System.GetTickCount(), Math.RandomInt(0, 1000000));
		FileHandle file = FileIO.OpenFile(m_Staging, FileMode.WRITE);
		if (!file) { reason = "Could not stage the weather catalog."; return false; }
		int written = file.Write(contents);
		file.Close();
		Resource staged = BaseContainerTools.LoadContainer(m_Staging);
		if (written != contents.Length() || ReadText(m_Staging) != contents || !staged || !staged.IsValid())
		{
			reason = "Could not validate the staged weather catalog; existing catalog retained.";
			FileIO.DeleteFile(m_Staging);
			return false;
		}
		string project, publisher, stagingPath;
		if (Workbench.GetAbsolutePath("$MilSlopCore:MilSlopCore.gproj", project, true))
			publisher = FilePath.StripFileName(project) + "../tools/Publish-MSWeatherCatalog.ps1";
		if (!FileIO.FileExists(publisher) || !Workbench.GetAbsolutePath(m_Staging, stagingPath, true))
		{ reason = "Could not locate the weather catalog publisher; existing catalog retained."; FileIO.DeleteFile(m_Staging); return false; }
		// FileIO has no atomic replacement. The helper publishes a validated file
		// without touching the catalog's metadata or blocking the editor update.
		m_Publisher = Workbench.RunProcess("powershell.exe -NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File \"" + publisher + "\" -Source \"" + stagingPath + "\" -Destination \"" + output + "\"");
		if (!m_Publisher) { reason = "Could not start the catalog publisher; existing catalog retained."; FileIO.DeleteFile(m_Staging); return false; }
		m_Contents = contents;
		m_Manager = TimeAndWeatherManagerEntity.Cast(api.SourceToEntity(managerSource));
		m_Output = output;
		m_Configs = configs;
		m_Started = System.GetTickCount();
		m_WorldPath = worldPath;
		TimeAndWeatherManagerEntity.s_MSWeatherCatalogStep = new ScriptInvoker();
		TimeAndWeatherManagerEntity.s_MSWeatherCatalogStep.Insert(Complete);
		return true;
	}

	protected void Complete()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api = editor.GetApi();
		string worldPath;
		if (api) api.GetWorldPath(worldPath);
		if (!api || !api.GetWorld() || api.IsGameMode() || worldPath != m_WorldPath) { Cancel(); return; }
		if (api.IsDoingEditAction() || api.UndoOrRedoIsRestoring()) return;
		ResourceManager resources = Workbench.GetModule(ResourceManager);
		if (m_Publisher)
		{
			if (Workbench.IsRunningProcess(m_Publisher))
			{
				if (System.GetTickCount(m_Started) < 15000) return;
				Cancel();
				Print("MS_WEATHER_CATALOG Publication timed out; refresh again to retry.", LogLevel.ERROR);
				return;
			}
			Workbench.FinishProcess(m_Publisher);
			m_Publisher = null;
			if (ReadText(m_Output) != m_Contents)
			{
				Cancel();
				Print("MS_WEATHER_CATALOG Could not publish the staged catalog. The existing catalog was not opened for writing.", LogLevel.ERROR);
				return;
			}
			FileIO.DeleteFile(m_Staging);
			if (!resources.GetMetaFile(m_Output) && !resources.RegisterResourceFile(m_Output, false))
			{ Cancel(); Print("MS_WEATHER_CATALOG Could not register the published catalog; refresh again to retry.", LogLevel.ERROR); return; }
			m_Started = System.GetTickCount();
		}
		MetaFile meta = resources.GetMetaFile(m_Output);
		// This runs during world update: do not enter native waits or modal dialogs.
		if (!meta || meta.GetResourceID().IsEmpty() || Workbench.GetResourceName(m_Output) != meta.GetResourceID())
		{
			if (System.GetTickCount(m_Started) < 15000) return;
			Cancel();
			Print("MS_WEATHER_CATALOG Resource registration timed out. Run Refresh Weather Catalog again to resume.", LogLevel.ERROR);
			return;
		}
		m_Manager = null;
		for (int i; i < api.GetEditorEntityCount(); i++)
		{
			m_Manager = TimeAndWeatherManagerEntity.Cast(api.SourceToEntity(api.GetEditorEntity(i)));
			if (m_Manager) break;
		}
		if (!m_Manager) { Cancel(); Print("MS_WEATHER_CATALOG Weather manager disappeared during refresh.", LogLevel.ERROR); return; }
		IEntitySource source = api.EntityToSource(m_Manager);
		ResourceName catalog = meta.GetResourceID();
		ResourceName original;
		source.Get("WeatherStateMachine", original);
		if (source.GetSubScene() != api.GetCurrentSubScene() && original != catalog)
		{
			Cancel();
			Print("MS_WEATHER_CATALOG The weather manager belongs to the inherited terrain. Its prefab must reference this catalog through an override in the owning add-on: " + catalog + ". Editing the inherited entity only lasts until the world reloads.", LogLevel.ERROR);
			return;
		}
		if (!api.BeginEntityAction("Refresh weather catalog")) return;
		// Detach callbacks before the native property edit recreates the manager.
		Cancel();
		// Rebuild saved config data, then force a property change even when the
		// catalog's resource identity is unchanged. No script reload is involved.
		resources.RebuildResourceFile(catalog.GetPath(), "PC", false);
		bool applied = api.SetVariableValue(source, null, "WeatherStateMachine", VANILLA);
		if (applied) applied = api.SetVariableValue(source, null, "WeatherStateMachine", catalog);
		if (!applied) api.SetVariableValue(source, null, "WeatherStateMachine", original);
		api.EndEntityAction();
		if (!applied) { Print("MS_WEATHER_CATALOG Could not assign the catalog to the weather manager.", LogLevel.ERROR); return; }
		TimeAndWeatherManagerEntity manager = TimeAndWeatherManagerEntity.Cast(api.SourceToEntity(source));
		array<ref WeatherState> states = {};
		if (manager) manager.GetWeatherStatesList(states);
		array<string> loaded = {};
		foreach (WeatherState state : states)
			if (state) loaded.Insert(state.GetStateName());
		foreach (ResourceName config : m_Configs)
		{
			if (loaded.Contains(MS_MatchWeatherPresets.StateId(config))) continue;
			Print("MS_WEATHER_CATALOG The catalog was assigned, but the editor still has stale weather data. Save and reopen this world before Play. No script reload is needed. Missing: " + config, LogLevel.WARNING);
			return;
		}
		Print("MS_WEATHER_CATALOG ready: " + catalog + ". Save the world before Play. All shared Mil Slop presets and valid previously registered custom presets remain available. Refresh after adding or deleting a custom preset; no script reload is needed.");
	}

	protected void Cancel()
	{
		if (m_Publisher)
		{
			if (Workbench.IsRunningProcess(m_Publisher)) Workbench.KillProcess(m_Publisher);
			else Workbench.FinishProcess(m_Publisher);
			m_Publisher = null;
		}
		if (!m_Staging.IsEmpty()) FileIO.DeleteFile(m_Staging);
		TimeAndWeatherManagerEntity.s_MSWeatherCatalogStep = null;
		m_Manager = null;
		m_WorldPath = "";
	}

	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		Cancel();
	}

	protected string BuildCatalog(array<ResourceName> configs)
	{
		string text;
		text += "WeatherStateMachine {\n States {\n";
		foreach (ResourceName preset : configs)
		{
			string reason;
			if (!MS_MatchWeatherPresets.Validate(preset, reason)) return "";
			Resource presetResource = Resource.Load(preset);
			string variantName;
			presetResource.GetResource().ToBaseContainer().Get("VariantName", variantName);
			variantName.Replace("\\", "\\\\");
			variantName.Replace("\"", "\\\"");
			text += "  SCR_WeatherState \"" + preset.Substring(0, 18) + "\" {\n";
			text += "   StateName \"" + MS_MatchWeatherPresets.StateId(preset) + "\"\n";
			text += "   StartVariant \"" + variantName + "\"\n";
			float holdMinimum = 6, holdMaximum = 10;
			BaseContainer presetContainer = presetResource.GetResource().ToBaseContainer();
			string displayName;
			ResourceName icon = "{E72405E0209CB3CC}UI/Textures/Editor/Attributes/Weather/Attribute_Weather_Overcast.edds";
			if (presetContainer.GetVarIndex("m_sDisplayName") >= 0) presetContainer.Get("m_sDisplayName", displayName);
			if (presetContainer.GetVarIndex("m_rIcon") >= 0) presetContainer.Get("m_rIcon", icon);
			if (SCR_StringHelper.IsEmptyOrWhiteSpace(displayName)) displayName = FilePath.StripExtension(FilePath.StripPath(preset));
			if (icon.IsEmpty()) icon = "{E72405E0209CB3CC}UI/Textures/Editor/Attributes/Weather/Attribute_Weather_Overcast.edds";
			displayName.Replace("\\", "\\\\");
			displayName.Replace("\"", "\\\"");
			text += "   UiLocalizedName \"" + displayName + "\"\n";
			text += "   UiIcon \"" + icon + "\"\n";
			if (presetContainer.GetVarIndex("m_fAutomaticHoldMinimumHours") >= 0)
			{
				presetContainer.Get("m_fAutomaticHoldMinimumHours", holdMinimum);
				presetContainer.Get("m_fAutomaticHoldMaximumHours", holdMaximum);
			}
			text += string.Format("   StateDurationHoursMin %1\n   StateDurationHoursMax %2\n", holdMinimum, holdMaximum);
			text += "   WeatherVariant0 " + presetResource.GetResource().ToBaseContainer().GetClassName() + " : \"" + preset + "\" {}\n";
			text += AllowedExits(preset, presetContainer);
			text += "  }\n";
		}
		text += " }\n StartState \"" + MS_MatchWeatherPresets.StateId(m_Allowed[0]) + "\"\n}\n";
		return text;
	}

	protected string AllowedExits(ResourceName source, BaseContainer preset)
	{
		array<ResourceName> destinations = MS_MatchWeatherPresets.AllowedTargets(source, m_Allowed);
		BaseContainerList exits;
		if (preset.GetVarIndex("m_aAutomaticTransitions") >= 0) exits = preset.GetObjectArray("m_aAutomaticTransitions");
		array<float> weights = {}, minimums = {}, maximums = {};
		float total;
		foreach (ResourceName destination : destinations)
		{
			float weight = 1, minimum = 2, maximum = 4;
			for (int e; exits && e < exits.Count(); e++)
			{
				BaseContainer rule = exits.Get(e);
				ResourceName target;
				rule.Get("m_rConfig", target);
				if (target != destination) continue;
				rule.Get("m_fWeight", weight);
				rule.Get("m_fMinimumHours", minimum);
				rule.Get("m_fMaximumHours", maximum);
				break;
			}
			Resource targetResource = Resource.Load(destination);
			BaseContainer targetPreset = targetResource.GetResource().ToBaseContainer();
			float selectionWeight = 1;
			if (targetPreset.GetVarIndex("m_fAutomaticSelectionWeight") >= 0) targetPreset.Get("m_fAutomaticSelectionWeight", selectionWeight);
			weight *= selectionWeight;
			weights.Insert(weight); minimums.Insert(minimum); maximums.Insert(maximum); total += weight;
		}
		string text = "   Transitions {\n";
		for (int i; i < destinations.Count(); i++)
			text += string.Format("    WeatherTransition { DestName \"%1\" TransitionProbability %2 TransitionDurationHoursMin %3 TransitionDurationHoursMax %4 }\n", MS_MatchWeatherPresets.StateId(destinations[i]), weights[i] / total, minimums[i], maximums[i]);
		return text + "   }\n";
	}

	protected string ReadText(string path)
	{
		FileHandle file = FileIO.OpenFile(path, FileMode.READ);
		if (!file) return "";
		string text;
		file.Read(text, file.GetLength());
		file.Close();
		text.Replace("\r\n", "\n");
		return text;
	}

	protected void ReadPresets(string text, array<ResourceName> configs)
	{
		array<string> lines = {};
		text.Split("\n", lines, true);
		foreach (string line : lines)
		{
			if (!line.StartsWith("   WeatherVariant0 ")) continue;
			int start = line.IndexOf("\"{");
			int end = line.LastIndexOf("\"");
			if (start < 0 || end <= start) continue;
			ResourceName config = line.Substring(start + 1, end - start - 1);
			if (!configs.Contains(config)) configs.Insert(config);
		}
	}

	protected void AddSharedPresets(array<ResourceName> configs)
	{
		configs.Insert("{AEF21D8B1C14C0D2}Configs/Weather/MS_CloudyWithTallClouds.conf");
		configs.Insert("{C802CD24EBFD409C}Configs/Weather/MS_Blizzard.conf");
		configs.Insert("{B381AEDBB19D4658}Configs/Weather/MS_ClearDayFlurries.conf");
		configs.Insert("{C65DA6C985829A16}Configs/Weather/MS_ClearWithLightFog.conf");
		configs.Insert("{2FAB8FC50B7D6B64}Configs/Weather/MS_OvercastWithDenseFog.conf");
		configs.Insert("{7DF3D4399E1A4D3F}Configs/Weather/MS_SunnyWithMediumFog.conf");
		configs.Insert("{5CB5FE49BDFE1C49}Configs/Weather/MS_OvercastWithLightRainAndFog.conf");
		configs.Insert("{C92C8037C871CA27}Configs/Weather/MS_DryThunderstorm.conf");
		configs.Insert("{8EB4B25522A0E0E5}Configs/Weather/MS_Gale.conf");
		configs.Insert("{C333B40F67155583}Configs/Weather/MS_LightShowers.conf");
		configs.Insert("{6A1E9596236C4C38}Configs/Weather/MS_OvercastSnow.conf");
		configs.Insert("{AE9EB327DB176247}Configs/Weather/MS_Squall.conf");
		configs.Insert("{244C47675482BC6E}Configs/Weather/MS_Thunderstorm.conf");
		configs.Insert("{4FE0EFC864294BD2}Configs/Weather/MS_VanillaClear.conf");
		configs.Insert("{B4F45051A2424601}Configs/Weather/MS_VanillaCloudy.conf");
		configs.Insert("{216F4BEB17304212}Configs/Weather/MS_VanillaOvercast.conf");
		configs.Insert("{FD587AF8D15B4636}Configs/Weather/MS_VanillaRainy.conf");
	}

	// Traverse only Mil Slop's weather fields, never unrelated resource pickers.
	protected void Collect(BaseContainer source, array<ResourceName> configs)
	{
		if (!source) return;
		array<string> keys = {"m_rDefaultFixed", "m_rFixedWeatherConfig"};
		if (source.GetClassName() == "MS_MatchWeatherTransition")
			keys.Insert("m_rStartingWeatherConfig");
		if (source.GetClassName() == "MS_MatchWeatherPeriod"
			|| source.GetClassName() == "MS_MatchWeatherCandidate")
			keys.Insert("m_rConfig");
		foreach (string key : keys)
		{
			ResourceName config;
			if (source.GetVarIndex(key) >= 0 && source.Get(key, config) && !config.IsEmpty() && !configs.Contains(config))
				configs.Insert(config);
		}
		array<string> lists = {"m_aWeatherTransitions", "m_aGlobalWeatherCandidates", "m_aWeatherCandidates", "m_aCandidates"};
		if (source.GetClassName() == "MS_MatchWeatherTransition") lists.Insert("m_aPeriods");
		foreach (string list : lists)
		{
			if (source.GetVarIndex(list) < 0) continue;
			BaseContainerList entries = source.GetObjectArray(list);
			for (int i; entries && i < entries.Count(); i++) Collect(entries.Get(i), configs);
		}
		if (source.GetVarIndex("m_Weather") >= 0) Collect(source.GetObject("m_Weather"), configs);
	}
}
#endif
