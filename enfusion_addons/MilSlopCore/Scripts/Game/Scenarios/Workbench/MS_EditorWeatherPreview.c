#ifdef WORKBENCH
// Native weather runs in Edit mode when UpdateWeather is driven explicitly.
// A private profile catalog admits arbitrary variants without baking the world.
class MS_EditorWeatherPreview
{
	protected static ref MS_EditorWeatherPreview s_Active;
	protected static int s_Serial;
	protected TimeAndWeatherManagerEntity m_Manager;
	protected MS_EditorWeatherPreviewEntity m_Helper;
	protected IEntity m_SnowEffect;
	protected ref Material m_SnowMaterial;
	protected ResourceName m_OriginalCatalog;
	protected string m_Catalog, m_OriginalState;
	protected ref array<string> m_SnapshotFiles = {};
	protected float m_DayDuration, m_Hour, m_Wetness, m_Cracks, m_Puddles;
	protected bool m_AutoTime, m_OriginalLooping;
	protected float m_OriginalStateHours = 24;
	protected int m_Year, m_Month, m_Day;
	protected ref array<float> m_Values = {};
	protected ref array<bool> m_Overrides = {};
	protected vector m_FromSnow, m_ToSnow;
	protected float m_Seconds, m_Elapsed;
	protected int m_LastTick;
	protected string m_FromLabel, m_ToLabel;
	protected bool m_Restoring, m_RestoreFailed;
	protected ref DebugTextScreenSpace m_Readout, m_ConditionReadout, m_ValuesReadout;

	static bool Cleanup()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor) return false;
		WorldEditorAPI api = editor.GetApi();
		if (!api || !api.GetWorld() || api.IsGameMode() || api.IsDoingEditAction() || api.UndoOrRedoIsRestoring()) return false;
		if (!Restore()) return false;
		// Also remove helpers left by script reloads or a saved preview session.
		array<IEntitySource> stale = {};
		for (int i; i < api.GetEditorEntityCount(); i++)
		{
			IEntitySource source = api.GetEditorEntity(i);
			if (MS_EditorWeatherPreviewEntity.Cast(api.SourceToEntity(source))) stale.Insert(source);
		}
		if (!stale.IsEmpty() && api.BeginEntityAction("Remove stale weather previews"))
		{
			api.DeleteEntities(stale);
			api.EndEntityAction();
		}
		return true;
	}

	static bool GetManager(out TimeAndWeatherManagerEntity manager, out string reason)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor) api = editor.GetApi();
		reason = "Open a world and stop Play before previewing weather.";
		if (!api || !api.GetWorld() || api.IsGameMode() || api.IsPrefabEditMode() || api.IsDoingEditAction()) return false;
		for (int i; i < api.GetEditorEntityCount(); i++)
		{
			TimeAndWeatherManagerEntity candidate = TimeAndWeatherManagerEntity.Cast(api.SourceToEntity(api.GetEditorEntity(i)));
			if (!candidate) continue;
			if (manager) { reason = "The world must have exactly one time and weather manager."; return false; }
			manager = candidate;
		}
		if (TimeAndWeatherManagerEntity.s_MSWeatherCatalogStep) { reason = "Wait for the weather catalog refresh to finish."; return false; }
		if (!manager || !manager.GetTransitionManager()) { reason = "The world needs a native time and weather manager."; return false; }
		IEntitySource source = api.EntityToSource(manager);
		if (api.IsEntityLayerLockedHierarchy(source.GetSubScene(), source.GetLayerID()))
		{ reason = "Unlock the weather manager's layer before previewing."; return false; }
		return true;
	}

	static bool Start(ResourceName from, ResourceName to, float seconds, float scale, float hour, bool holdLighting, int wind, out string reason)
	{
		reason = "Use a nonnegative duration, time scale 0.1..3600, hour 0..<24, and a wind bearing -1..359.";
		if (!(seconds >= 0 && seconds <= 7200 && scale >= 0.1 && scale <= 3600 && hour >= 0 && hour < 24
			&& wind >= -1 && wind <= 359)) return false;
		int minimum = Math.Ceil(0.167 * 3600 / scale);
		if (seconds > 0 && seconds < minimum)
		{
			reason = string.Format("At %1x, a native smooth transition needs at least %2 real seconds. Increase duration or time scale, or use zero for an immediate switch.", scale, minimum);
			return false;
		}
		if (!MS_MatchWeatherPresets.Validate(from, reason) || !MS_MatchWeatherPresets.Validate(to, reason)) return false;
		TimeAndWeatherManagerEntity manager;
		if (!GetManager(manager, reason)) return false;
		if (!Cleanup()) { reason = "Could not restore the previous preview. Retry Restore Weather Preview before starting another."; return false; }
		manager = null;
		if (!GetManager(manager, reason)) return false;
		BaseWeatherStateTransitionManager transitions = manager.GetTransitionManager();
		if (transitions.IsPreviewingState() || transitions.IsPreviewingDateTime() || transitions.IsPreviewingWind())
		{ reason = "End the native weather-tool preview before starting a Mil Slop preview."; return false; }
		ref MS_EditorWeatherPreview preview = new MS_EditorWeatherPreview();
		preview.m_Manager = manager;
		preview.Capture();
		preview.m_Catalog = string.Format("$profile:MS_WeatherPreview_%1_%2_%3.conf", System.GetTickCount(), Math.RandomInt(0, 1000000), ++s_Serial);
		if (seconds == 0) from = to;
		string fromSnapshot, toSnapshot;
		if (!preview.Snapshot(from, "from", fromSnapshot, reason))
		{ preview.DeleteCatalog(); return false; }
		toSnapshot = fromSnapshot;
		if (seconds > 0 && !preview.Snapshot(to, "to", toSnapshot, reason))
		{ preview.DeleteCatalog(); return false; }
		if (!preview.WriteCatalog(fromSnapshot, toSnapshot, seconds > 0)) { reason = "Could not create the temporary weather preview catalog."; preview.DeleteCatalog(); return false; }
		s_Active = preview;
		WorldEditorAPI api = manager._WB_GetEditorAPI();
		if (!preview.LoadCatalog(preview.m_Catalog)) { reason = "Could not load the preview catalog."; Restore(); return false; }
		manager = preview.m_Manager;
		if (!manager.SetDayDuration(86400 / scale) || !manager.SetIsDayAutoAdvanced(!holdLighting) || !manager.SetTimeOfTheDay(hour, true))
		{ reason = "The editor rejected the preview clock settings."; Restore(); return false; }
		manager.SetRainIntensityOverride(false);
		manager.SetFogAmountOverride(false);
		manager.SetFogHeightDensityOverride(false);
		manager.SetWindSpeedOverride(false);
		manager.SetWindDirectionOverride(false);
		if (!MS_ScenarioWeatherComponent.TransitionNative(manager, "MS_PreviewFrom", 0, reason))
		{ Restore(); return false; }
		// The zero-duration native transition already holds this state. State preview
		// would freeze its rain interpolation before the new pattern settles.
		manager.UpdateWeather(0, false);
		// Like a round, the preview holds one wind direction throughout.
		float windTarget = manager.GetWindDirection();
		if (wind >= 0) windTarget = Math.Mod(wind + 180, 360);
		manager.SetWindDirectionOverride(true, windTarget);
		preview.m_FromSnow = Snow(fromSnapshot); preview.m_ToSnow = Snow(toSnapshot);
		preview.m_FromLabel = FilePath.StripPath(from.GetPath()); preview.m_ToLabel = FilePath.StripPath(to.GetPath());
		preview.m_Seconds = seconds;
		if (seconds > 0 && !MS_ScenarioWeatherComponent.TransitionNative(manager, "MS_PreviewTo", seconds * scale / 3600, reason))
		{ Restore(); return false; }
		if (!api.BeginEntityAction("Start weather preview")) { reason = "World Editor is processing another edit."; Restore(); return false; }
		IEntitySource helper = api.CreateEntity("MS_EditorWeatherPreviewEntity", "MS_WeatherPreview", api.GetCurrentEntityLayerId(), null, vector.Zero, vector.Zero);
		if (helper) preview.m_Helper = MS_EditorWeatherPreviewEntity.Cast(api.SourceToEntity(helper));
		if (helper && (preview.m_FromSnow[0] > 0 || preview.m_ToSnow[0] > 0))
		{
			IEntitySource snow = api.CreateEntity(MS_ScenarioWeatherComponent.SNOW_PREFAB, "", api.GetCurrentEntityLayerId(), helper, vector.Zero, vector.Zero);
			if (snow) preview.m_SnowEffect = api.SourceToEntity(snow);
			preview.m_SnowMaterial = Material.GetOrLoadMaterial(MS_ScenarioWeatherComponent.SNOW_MATERIAL, 0);
		}
		api.EndEntityAction();
		if (!preview.m_Helper) { reason = "Select an editable layer for the preview helper."; Restore(); return false; }
		if ((preview.m_FromSnow[0] > 0 || preview.m_ToSnow[0] > 0) && (!preview.m_SnowEffect || !preview.m_SnowMaterial))
		{ reason = "Could not create the native snow preview effect."; Restore(); return false; }
		preview.m_LastTick = System.GetTickCount();
		preview.m_Readout = DebugTextScreenSpace.Create(manager.GetWorld(), "", DebugTextFlags.FACE_CAMERA, 16, 48, 16, 0xFFFFFFFF, 0xB0000000);
		string conditionLabel = preview.m_ToLabel;
		if (seconds > 0) conditionLabel = preview.m_FromLabel + " -> " + preview.m_ToLabel;
		preview.m_ConditionReadout = DebugTextScreenSpace.Create(manager.GetWorld(), conditionLabel, DebugTextFlags.FACE_CAMERA, 16, 72, 16, 0xFFFFFFFF, 0xB0000000);
		preview.m_ValuesReadout = DebugTextScreenSpace.Create(manager.GetWorld(), "", DebugTextFlags.FACE_CAMERA, 16, 96, 16, 0xFFFFFFFF, 0xB0000000);
		preview.Advance(0);
		PrintFormat("MS_EDITOR_WEATHER started from=%1 to=%2 seconds=%3 scale=%4", from, to, seconds, scale);
		reason = string.Empty;
		return true;
	}

	protected void Capture()
	{
		IEntitySource source = m_Manager._WB_GetEditorAPI().EntityToSource(m_Manager);
		source.Get("WeatherStateMachine", m_OriginalCatalog);
		WeatherState state = m_Manager.GetCurrentWeatherState();
		if (state) m_OriginalState = state.GetStateName();
		WeatherStateTransitionNode node = m_Manager.GetTransitionManager().GetCurrentStateTransitionNode();
		if (node)
		{
			m_OriginalLooping = node.IsLooping();
			m_OriginalStateHours = node.GetStateDurationHours();
		}
		m_DayDuration = m_Manager.GetDayDuration(); m_AutoTime = m_Manager.GetIsDayAutoAdvanced();
		m_Hour = m_Manager.GetTimeOfTheDay(); m_Manager.GetDate(m_Year, m_Month, m_Day);
		m_Wetness = m_Manager.GetCurrentWetness(); m_Cracks = m_Manager.GetCurrentWaterAccumulationCracks(); m_Puddles = m_Manager.GetCurrentWaterAccumulationPuddles();
		m_Values = {m_Manager.GetRainIntensity(), m_Manager.GetFogAmount(), m_Manager.GetFogHeightDensity(), m_Manager.GetWindSpeed(), m_Manager.GetWindDirection()};
		m_Overrides = {m_Manager.IsRainIntensityOverridden(), m_Manager.IsFogAmountOverridden(), m_Manager.IsFogHeightDensityOverridden(), m_Manager.IsWindSpeedOverridden(), m_Manager.IsWindDirectionOverridden()};
	}

	protected bool LoadCatalog(ResourceName catalog)
	{
		if (!m_Manager) return false;
		WorldEditorAPI api = m_Manager._WB_GetEditorAPI();
		IEntitySource source = api.EntityToSource(m_Manager);
		if (!source || !api.BeginEntityAction("Load weather preview")) return false;
		ResourceName authored;
		source.Get("WeatherStateMachine", authored);
		bool direct = source.IsVariableSetDirectly("WeatherStateMachine");
		// A native property edit reloads the live manager. Restore the source-only
		// value before ending the action so Save/Play never inherit a profile path.
		bool ok = api.SetVariableValue(source, null, "WeatherStateMachine", catalog);
		if (direct) source.Set("WeatherStateMachine", authored);
		else source.ClearVariable("WeatherStateMachine");
		api.EndEntityAction();
		m_Manager = TimeAndWeatherManagerEntity.Cast(api.SourceToEntity(source));
		return ok && m_Manager;
	}

	protected bool WriteCatalog(string from, string to, bool transition)
	{
		FileHandle file = FileIO.OpenFile(m_Catalog, FileMode.WRITE);
		if (!file) return false;
		file.WriteLine("WeatherStateMachine : \"{145430BBF1620448}Terrains/Common/WeatherPresets/StateMachine/WeatherStates.conf\" { States {");
		array<string> vanillaIds = {"5554DA5A67ACC7E5", "5556710B6B2315D0", "55568B9A09118BA8", "5556B626F7F40452"};
		foreach (string id : vanillaIds) file.WriteLine("SCR_WeatherState \"{" + id + "}\" {}");
		string next = "MS_PreviewFrom";
		if (transition) next = "MS_PreviewTo";
		WriteState(file, from, "MS_PreviewFrom", next);
		if (transition) WriteState(file, to, "MS_PreviewTo", "MS_PreviewFrom");
		file.WriteLine("} }");
		file.Close();
		return true;
	}

	protected bool Snapshot(ResourceName config, string suffix, out string snapshot, out string reason)
	{
		// Local source files may have been saved while their native config objects
		// remain cached. A unique source snapshot forces a fresh parse without a build.
		snapshot = config;
		string absolute;
		if (Workbench.GetAbsolutePath(config.GetPath(), absolute, true) && FileIO.FileExists(absolute))
		{
			snapshot = m_Catalog + "." + suffix + ".conf";
			m_SnapshotFiles.Insert(snapshot);
			if (!FileIO.CopyFile(absolute, snapshot)) { reason = "Could not read the saved config: " + config; return false; }
			string snapshotPath;
			ResourceManager resources = Workbench.GetModule(ResourceManager);
			if (!resources || !Workbench.GetAbsolutePath(snapshot, snapshotPath, true) || !resources.RegisterResourceFile(snapshotPath, false))
			{ reason = "Could not register the temporary config snapshot."; return false; }
			MetaFile meta = resources.GetMetaFile(snapshotPath);
			if (!meta) { reason = "The temporary config snapshot is not ready."; return false; }
			snapshot = meta.GetResourceID();
		}
		Resource resource = BaseContainerTools.LoadContainer(snapshot);
		BaseContainer container;
		if (resource && resource.IsValid()) container = resource.GetResource().ToBaseContainer();
		string variant;
		if (!container || !container.GetClassName().ToType().IsInherited(WeatherVariant) || !container.Get("VariantName", variant) || variant.IsEmpty())
		{ reason = "The saved file must be a WeatherVariant with a VariantName: " + config; return false; }
		vector snow = Snow(snapshot);
		if (!(snow[0] >= 0 && snow[0] <= 1 && snow[1] >= 0.1 && snow[1] <= 10))
		{ reason = "Snow density must be 0..1 and speed 0.1..10: " + config; return false; }
		return true;
	}

	protected void WriteState(FileHandle file, string config, string name, string next)
	{
		Resource resource = BaseContainerTools.LoadContainer(config);
		BaseContainer container = resource.GetResource().ToBaseContainer();
		string variant;
		container.Get("VariantName", variant);
		variant.Replace("\\", "\\\\"); variant.Replace("\"", "\\\"");
		file.WriteLine("SCR_WeatherState { StateName \"" + name + "\" StartVariant \"" + variant + "\" StateDurationHoursMin 24 StateDurationHoursMax 24");
		file.WriteLine("WeatherVariant0 " + container.GetClassName() + " : \"" + config + "\" {}");
		file.WriteLine("Transitions { WeatherTransition { DestName \"" + next + "\" TransitionProbability 1 TransitionDurationHoursMin 1 TransitionDurationHoursMax 1 } } }");
	}

	protected static vector Snow(string config)
	{
		Resource resource = BaseContainerTools.LoadContainer(config);
		BaseContainer container = resource.GetResource().ToBaseContainer();
		float density, speed = 1;
		if (container.GetClassName().ToType().IsInherited(MS_SnowWeatherVariant))
		{ container.Get("m_fSnowDensity", density); container.Get("m_fSnowSpeed", speed); }
		return Vector(density, speed, 0);
	}

	static void Update(MS_EditorWeatherPreviewEntity helper)
	{
		if (!s_Active || s_Active.m_Helper != helper) { RemoveHelper(helper); return; }
		if (s_Active.m_Restoring || s_Active.m_RestoreFailed) return;
		if (!s_Active.m_Manager || helper._WB_GetEditorAPI().IsGameMode()) { Restore(); return; }
		float delta = System.GetTickCount(s_Active.m_LastTick) * 0.001;
		s_Active.m_LastTick = System.GetTickCount();
		s_Active.Advance(delta);
	}

	protected void Advance(float delta)
	{
		m_Elapsed += delta;
		m_Manager.UpdateWeather(delta);
		float phase = 1;
		if (m_Seconds > 0) phase = Math.Clamp(m_Elapsed / m_Seconds, 0, 1);
		vector snow = m_FromSnow + (m_ToSnow - m_FromSnow) * phase;
		if (m_SnowEffect) m_SnowMaterial = Material.GetOrLoadMaterial(MS_ScenarioWeatherComponent.SNOW_MATERIAL, 0);
		if (m_SnowMaterial)
		{
			m_SnowMaterial.SetParam("Density", snow[0]);
			m_SnowMaterial.SetParam("Speed", Math.Max(0.1, snow[1]));
			m_SnowMaterial.SetParam("Visibility", Math.Clamp(snow[0] / 0.05, 0, 1));
		}
		WeatherStateTransitionNode active = m_Manager.GetTransitionManager().GetCurrentStateTransitionNode();
		bool blending = m_Seconds > 0 && active && active.IsTransitioning();
		string status = "Holding";
		if (blending) status = "Blending";
		if (m_Readout) m_Readout.SetText(string.Format("Mil Slop Weather | %1 | %2 / %3 s | %4x | Hour %5", status,
			Math.Floor(Math.Min(m_Elapsed, m_Seconds)), m_Seconds, 86400 / m_Manager.GetDayDuration(), m_Manager.GetTimeOfTheDay().ToString(4, 2)));
		if (m_ValuesReadout) m_ValuesReadout.SetText(string.Format("Rain %1 | Wetness %2 | Fog %3 | Wind %4 m/s | Snow %5",
			m_Manager.GetRainIntensity().ToString(4, 3), m_Manager.GetCurrentWetness().ToString(4, 3),
			m_Manager.GetFogAmount().ToString(4, 3), m_Manager.GetWindSpeed().ToString(4, 2), snow[0].ToString(4, 3)));
	}

	static bool Restore(bool removeHelper = true)
	{
		if (!s_Active) return true;
		ref MS_EditorWeatherPreview preview = s_Active;
		if (preview.m_Restoring) return false;
		preview.m_Restoring = true;
		if (preview.m_RestoreFailed && !GetGame().InPlayMode())
		{
			TimeAndWeatherManagerEntity current;
			string managerReason;
			if (!GetManager(current, managerReason)) return preview.RestoreFailed(managerReason);
			preview.m_Manager = current;
		}
		if (preview.m_Manager && !preview.m_Manager._WB_GetEditorAPI().IsGameMode())
		{
			preview.m_Manager.GetTransitionManager().SetStatePreview(false);
			// Source still holds the original catalog. Force a change so the engine
			// actually reloads it even if it skips identical property assignments.
			if (!preview.LoadCatalog("{145430BBF1620448}Terrains/Common/WeatherPresets/StateMachine/WeatherStates.conf")
				|| !preview.LoadCatalog(preview.m_OriginalCatalog))
				return preview.RestoreFailed("could not reload the original weather catalog");
			TimeAndWeatherManagerEntity manager = preview.m_Manager;
			manager.SetDayDuration(preview.m_DayDuration); manager.SetIsDayAutoAdvanced(preview.m_AutoTime);
			manager.SetDate(preview.m_Year, preview.m_Month, preview.m_Day, true); manager.SetTimeOfTheDay(preview.m_Hour, true);
			if (!preview.m_OriginalState.IsEmpty())
			{
				string reason;
				if (MS_ScenarioWeatherComponent.TransitionNative(manager, preview.m_OriginalState, 0, reason))
				{
					WeatherStateTransitionNode restored = manager.GetTransitionManager().GetCurrentStateTransitionNode();
					if (restored)
					{
						restored.SetLooping(preview.m_OriginalLooping);
						restored.SetStateDurationHours(preview.m_OriginalStateHours);
					}
				}
				else return preview.RestoreFailed(reason);
			}
			manager.SetRainIntensityOverride(preview.m_Overrides[0], preview.m_Values[0]);
			manager.SetFogAmountOverride(preview.m_Overrides[1], preview.m_Values[1]);
			manager.SetFogHeightDensityOverride(preview.m_Overrides[2], preview.m_Values[2]);
			manager.SetWindSpeedOverride(preview.m_Overrides[3], preview.m_Values[3]);
			manager.SetWindDirectionOverride(preview.m_Overrides[4], preview.m_Values[4]);
			manager.SetCurrentWetness(preview.m_Wetness); manager.SetCurrentWaterAccumulation(preview.m_Cracks, preview.m_Puddles);
			manager.UpdateWeather(0, false);
		}
		s_Active = null;
		preview.m_Readout = null;
		preview.m_ConditionReadout = null; preview.m_ValuesReadout = null;
		if (preview.m_SnowMaterial)
		{
			preview.m_SnowMaterial.SetParam("Density", 0.0); preview.m_SnowMaterial.SetParam("Visibility", 0.0); preview.m_SnowMaterial.SetParam("Speed", 1.0);
		}
		if (removeHelper) RemoveHelper(preview.m_Helper);
		preview.DeleteCatalog();
		Print("MS_EDITOR_WEATHER restored");
		return true;
	}

	protected bool RestoreFailed(string reason)
	{
		m_Restoring = false;
		m_RestoreFailed = true;
		if (m_Readout) m_Readout.SetText("Weather restore failed. Retry Restore Weather Preview; recovery files retained.");
		Print("MS_EDITOR_WEATHER restore failed: " + reason + "; recovery files retained. Retry Restore Weather Preview.", LogLevel.ERROR);
		return false;
	}

	protected void DeleteCatalog()
	{
		if (!m_Catalog.IsEmpty()) FileIO.DeleteFile(m_Catalog);
		foreach (string file : m_SnapshotFiles) { FileIO.DeleteFile(file); FileIO.DeleteFile(file + ".meta"); }
	}

	protected static void RemoveHelper(MS_EditorWeatherPreviewEntity helper)
	{
		if (!helper) return;
		WorldEditorAPI api = helper._WB_GetEditorAPI();
		if (!api || api.IsDoingEditAction() || api.UndoOrRedoIsRestoring()) return;
		IEntitySource source = api.EntityToSource(helper);
		if (source && !api.IsGameMode() && api.BeginEntityAction("Remove weather preview"))
		{ api.DeleteEntity(source); api.EndEntityAction(); }
	}

	static void OnUnload(MS_EditorWeatherPreviewEntity helper)
	{
		if (s_Active && s_Active.m_Helper == helper) Restore(false);
	}
}
#endif

[EntityEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Temporary editor-only weather preview driver. Restore Weather Preview removes it.")]
class MS_EditorWeatherPreviewEntityClass : GenericEntityClass {}
class MS_EditorWeatherPreviewEntity : GenericEntity
{
	void MS_EditorWeatherPreviewEntity(IEntitySource src, IEntity parent) { SetFlags(EntityFlags.EDITOR_ONLY, false); }
#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }
	override void _WB_AfterWorldUpdate(float timeSlice) { MS_EditorWeatherPreview.Update(this); }
	override void _WB_OnDelete(IEntitySource src) { MS_EditorWeatherPreview.OnUnload(this); }
	void ~MS_EditorWeatherPreviewEntity() { MS_EditorWeatherPreview.OnUnload(this); }
#endif
}
