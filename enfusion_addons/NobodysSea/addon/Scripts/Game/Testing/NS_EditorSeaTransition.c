#ifdef WORKBENCH
// Edit-mode material overrides. The assigned resources and their files stay authored.
class NS_EditorSeaTransition
{
	protected static ref NS_EditorSeaTransition s_Active;
	protected GenericWorldEntity m_Ocean;
	protected NS_EditorSeaPreviewEntity m_Helper;
	protected ResourceName m_SimulationName, m_SurfaceName;
	protected ResourceName m_ActiveSimulationName;
	protected ref Material m_Simulation, m_Surface;
	protected ref NS_SeaStateValues m_Original, m_Current;
	protected ref NS_SeaStateValues m_SimulationAuthored;
	protected ref array<ref NS_SeaStateTemplate> m_Presets;
	protected ref NS_SeaStateTransition m_Transition;
	protected ref NS_SeaMaterialWriter m_Writer = new NS_SeaMaterialWriter();
	protected float m_WindAngle = -1;
	protected int m_StartTime;
	// The state last written, -1 until the transition's first write.
	protected float m_State;
	protected float m_Duration, m_FlashHeightStep;
	protected bool m_Running, m_Rebuilt;
	// The phases of the flash steps still to come, and the steps made.
	protected ref array<float> m_FlashPhases = {};
	protected int m_Flashes;

	//! Jumps in the sea controller's flash steps.
	static bool Start(GenericWorldEntity ocean, ResourceName simulation, ResourceName surface, array<ref NS_SeaStateTemplate> presets, int startingState, int targetState, float seconds, float flashHeightStep, out string reason)
	{
		reason = "Duration and Flash Height Step must be positive.";
		if (!(seconds > 0 && seconds <= float.MAX && flashHeightStep > 0 && flashHeightStep <= float.MAX)) return false;
		ref NS_SeaStateValues authored = new NS_SeaStateValues();
		reason = "The ocean materials could not be read.";
		if (!ocean || !authored.Read(simulation,surface)) return false;
		array<int> path = {};
		NS_SeaStateTransition.Path(startingState,targetState,path);
		path.InsertAt(startingState,0);
		NS_SeaStateTransition transition = new NS_SeaStateTransition();
		foreach (int code : path)
		{
			reason = string.Format("State %1 needs a valid material pair.",code);
			if (code < 0 || code >= presets.Count()) return false;
			NS_SeaStateTemplate preset = presets[code];
			if (!preset.ReadMaterialPresets() || !authored.Compatible(preset,reason,true)) return false;
			transition.Add(code,preset,preset.m_fWaveHeight);
		}
		if (!Prepare(ocean,simulation,surface,authored,reason)) return false;
		s_Active.m_Transition = transition;
		s_Active.m_Presets = presets;
		s_Active.m_Duration = seconds; s_Active.m_FlashHeightStep = flashHeightStep; s_Active.m_Flashes = 0;
		transition.FlashPhases(flashHeightStep,s_Active.m_FlashPhases);
		s_Active.m_State = -1; s_Active.m_StartTime = System.GetTickCount(); s_Active.m_Running = true;
		reason = string.Empty;
		return true;
	}

	static bool SetWindDirection(GenericWorldEntity ocean, ResourceName simulation, ResourceName surface, float degrees, out string reason)
	{
		reason = "Ocean wind direction must be between 0 and 360 degrees.";
		if (!(degrees >= 0 && degrees <= 360)) return false;
		NS_SeaStateValues authored = new NS_SeaStateValues();
		reason = "The ocean materials could not be read.";
		if (!ocean || !authored.Read(simulation,surface) || !Prepare(ocean,simulation,surface,authored,reason)) return false;
		s_Active.m_WindAngle = NS_SeaStateValues.WrapDegrees(degrees);
		s_Active.m_Current.m_fWindAngleDegrees = s_Active.m_WindAngle;
		if (!s_Active.Write(s_Active.m_Current))
		{
			reason = "Could not preview ocean wind direction; restoring the scene.";
			Restore(); return false;
		}
		reason = string.Empty;
		return true;
	}

	protected static bool Prepare(GenericWorldEntity ocean, ResourceName simulation, ResourceName surface, NS_SeaStateValues authored, out string reason)
	{
		NS_SeaHeightCalibration.Stop("Sea preview started; calibration stopped");
		if (s_Active && (s_Active.m_Ocean != ocean || s_Active.m_SimulationName != simulation || s_Active.m_SurfaceName != surface)) Restore();
		if (!s_Active)
		{
			ref NS_EditorSeaTransition preview = new NS_EditorSeaTransition();
			preview.m_Ocean = ocean;
			preview.m_SimulationName = simulation; preview.m_SurfaceName = surface;
			preview.m_ActiveSimulationName = simulation;
			preview.m_Simulation = Material.GetOrLoadMaterial(simulation,0);
			// The surface must use its rendered instance; loading a clone is unsupported.
			preview.m_Surface = Material.GetMaterial(surface);
			reason = "The ocean materials are not rendered yet. Show the ocean in the viewport and retry.";
			if (!preview.m_Simulation || !preview.m_Surface) return false;
			preview.m_Original = authored;
			preview.m_SimulationAuthored = authored;
			preview.m_Current = new NS_SeaStateValues(); preview.m_Current.CopyFrom(authored);
			preview.m_Writer.Seed(authored);
			s_Active = preview;
			WorldEditorAPI api = ocean._WB_GetEditorAPI();
			if (!api || !api.BeginEntityAction("Create sea preview"))
			{ Restore(false); reason = "World Editor is processing another edit."; return false; }
			IEntitySource helperSource = api.CreateEntity("NS_EditorSeaPreviewEntity","NS_SeaPreview",api.GetCurrentEntityLayerId(),null,vector.Zero,vector.Zero);
			if (helperSource) preview.m_Helper = NS_EditorSeaPreviewEntity.Cast(api.SourceToEntity(helperSource));
			api.EndEntityAction();
			if (!preview.m_Helper)
			{ Restore(false); reason = "Select an editable layer for the sea preview helper."; return false; }
		}
		reason = string.Empty;
		return true;
	}

	//! What the transition panel shows for the running or finished preview; false without one.
	static bool Describe(NS_SeaTransitionStats stats)
	{
		if (!s_Active || !s_Active.m_Transition) return false;
		NS_SeaStateTransition transition = s_Active.m_Transition;
		stats.m_sSource = "Edit preview";
		stats.m_fFlashHeightStep = s_Active.m_FlashHeightStep;
		stats.m_Transition = transition;
		stats.m_fDuration = s_Active.m_Duration;
		stats.m_fElapsed = s_Active.m_Duration;
		if (s_Active.m_Running) stats.m_fElapsed = Math.Min(s_Active.m_Duration,System.GetTickCount(s_Active.m_StartTime)*0.001);
		stats.m_fState = s_Active.m_State;
		if (stats.m_fState < 0) stats.m_fState = transition.GetPointState(0);
		stats.m_fWaveHeight = transition.WaveHeightAt(transition.Phase(stats.m_fState));
		stats.m_iTargetCode = (int)transition.GetPointState(transition.GetPointCount()-1);
		stats.m_iFlashes = s_Active.m_Flashes;
		stats.m_iFlashesLeft = s_Active.m_FlashPhases.Count();
		stats.m_fWeatherState = -1;
		return true;
	}

	static void Restore(bool removeHelper = true)
	{
		if (!s_Active) return;
		NS_EditorSeaPreviewEntity helper = s_Active.m_Helper;
		s_Active.RestoreValues();
		s_Active = null;
		if (removeHelper) RemoveHelper(helper);
	}

	static void RemoveHelper(GenericEntity helper, string action = "Remove sea transition preview")
	{
		if (!helper) return;
		WorldEditorAPI api = helper._WB_GetEditorAPI();
		IEntitySource source;
		if (api) source = api.EntityToSource(helper);
		if (source && !api.IsGameMode() && api.BeginEntityAction(action))
		{
			api.DeleteEntity(source);
			api.EndEntityAction();
		}
	}

	static void OnUnload(NS_EditorSeaPreviewEntity helper)
	{
		if (s_Active && s_Active.m_Helper == helper) Restore(false);
	}

	static void Update(NS_EditorSeaPreviewEntity helper)
	{
		// Play, world reloads and Undo can bring back a helper without a session.
		if (!s_Active || s_Active.m_Helper != helper) { RemoveHelper(helper); return; }
		GenericWorldEntity ocean = s_Active.m_Ocean;
		if (!ocean) { Restore(); return; }
		WorldEditorAPI api = ocean._WB_GetEditorAPI();
		IEntitySource source;
		if (api) source = api.EntityToSource(ocean);
		ResourceName simulation, surface;
		if (!api || api.IsGameMode() || !source || !source.Get("OceanSimulation",simulation) || !source.Get("OceanMaterial",surface)
			|| simulation != s_Active.m_SimulationName || surface != s_Active.m_SurfaceName)
		{ Restore(); return; }
		if (!s_Active.m_Running) return;
		float phase = Math.Clamp(System.GetTickCount(s_Active.m_StartTime)*0.001/s_Active.m_Duration,0,1);
		// The preview jumps to the starting state first, then lands exactly on each flash step's phase.
		if (s_Active.m_State < 0) phase = 0;
		else
		{
			float due = -1;
			while (!s_Active.m_FlashPhases.IsEmpty() && s_Active.m_FlashPhases[0] <= phase)
			{
				due = s_Active.m_FlashPhases[0];
				s_Active.m_FlashPhases.RemoveOrdered(0);
			}
			if (due < 0) return;
			phase = due;
			s_Active.m_Flashes++;
		}
		s_Active.m_State = s_Active.m_Transition.Evaluate(s_Active.m_Current,phase);
		if (s_Active.m_WindAngle >= 0) s_Active.m_Current.m_fWindAngleDegrees = s_Active.m_WindAngle;
		if (!s_Active.Write(s_Active.m_Current))
		{
			Print("NS_EDITOR_TRANSITION could not write ocean values; restoring the scene.",LogLevel.ERROR);
			Restore(); return;
		}
		if (phase < 1) return;
		s_Active.m_Running = false;
		Print("NS_EDITOR_TRANSITION complete; Restore Sea Preview returns to the authored scene.",LogLevel.NORMAL);
	}

	protected bool Write(NS_SeaStateValues values)
	{
		// Editor assignments and material saves can replace the native material instance.
		m_Simulation = Material.GetOrLoadMaterial(m_ActiveSimulationName,0);
		m_Surface = Material.GetMaterial(m_SurfaceName);
		if (!m_Simulation || !m_Surface) return false;
		bool rebuild = m_SimulationAuthored.GetGridSize() != values.GetGridSize();
		if (rebuild && !SelectSimulation(values)) return false;
		bool complete = m_Writer.WriteSimulation(m_Simulation,values);
		if (m_Ocean) NS_OceanMaterialBinding.RecordWindAngle(m_Ocean.GetWorld(),m_SimulationName,m_Writer.GetWindAngle());
		complete = m_Writer.WriteSurface(m_Surface,values) && complete;
		complete = m_Writer.WriteColor(m_Surface,values.m_ScatteringColor) && complete;
		if (rebuild && complete)
		{
			m_Rebuilt = true;
			string reason;
			complete = NS_OceanRebuild.RebuildEditor(m_Ocean,m_SurfaceName,m_ActiveSimulationName,reason);
			if (!complete) Print("NS_EDITOR_TRANSITION could not rebuild the ocean; " + reason,LogLevel.ERROR);
		}
		return complete;
	}

	protected bool SelectSimulation(NS_SeaStateValues values)
	{
		ResourceName simulation = m_SimulationName;
		NS_SeaStateValues authored = m_Original;
		if (authored.GetGridSize() != values.GetGridSize())
		{
			authored = null;
			foreach (NS_SeaStateTemplate preset : m_Presets)
			{
				if (!preset.ReadMaterialPresets() || preset.GetGridSize() != values.GetGridSize()) continue;
				simulation = preset.m_rSimulationPreset;
				authored = preset;
				break;
			}
		}
		if (!authored) return false;
		Material material = Material.GetOrLoadMaterial(simulation,0);
		if (!material || !m_Writer.WriteSimulation(m_Simulation,m_SimulationAuthored)) return false;
		m_Simulation = material;
		m_ActiveSimulationName = simulation;
		m_SimulationAuthored = authored;
		m_Writer.SeedSimulation(authored);
		return true;
	}

	protected void RestoreValues()
	{
		if (!m_Original) return;
		m_Simulation = Material.GetOrLoadMaterial(m_ActiveSimulationName,0);
		m_Surface = Material.GetMaterial(m_SurfaceName);
		bool complete = m_Simulation && m_Writer.WriteSimulation(m_Simulation,m_SimulationAuthored);
		complete = m_Surface && m_Writer.WriteSurface(m_Surface,m_Original) && complete;
		complete = m_Surface && m_Writer.WriteColor(m_Surface,m_Original.m_ScatteringColor) && complete;
		WorldEditorAPI api;
		if (m_Ocean) api = m_Ocean._WB_GetEditorAPI();
		IEntitySource source;
		if (api && !api.IsGameMode()) source = api.EntityToSource(m_Ocean);
		ResourceName simulation, surface;
		string reason;
		// An edit may have already assigned another pair. Restore that ocean, never the old assignment.
		if (m_Rebuilt && source && source.Get("OceanSimulation",simulation) && source.Get("OceanMaterial",surface))
			complete = NS_OceanRebuild.RebuildEditor(m_Ocean,surface,simulation,reason) && complete;
		if (!complete) Print("NS_EDITOR_TRANSITION could not restore the ocean; reload the world. " + reason,LogLevel.ERROR);
		if (m_Ocean) NS_OceanMaterialBinding.ClearWindAngle(m_Ocean.GetWorld(),m_SimulationName);
		m_Original = null;
	}

	void ~NS_EditorSeaTransition() { RestoreValues(); }
}

#endif

[EntityEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Editor-only driver for sea transition previews.")]
class NS_EditorSeaPreviewEntityClass : GenericEntityClass {}
class NS_EditorSeaPreviewEntity : GenericEntity
{
	void NS_EditorSeaPreviewEntity(IEntitySource src, IEntity parent) { SetFlags(EntityFlags.EDITOR_ONLY,false); }
#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }
	override void _WB_AfterWorldUpdate(float timeSlice) { NS_EditorSeaTransition.Update(this); }
	override void _WB_OnDelete(IEntitySource src) { NS_EditorSeaTransition.OnUnload(this); }
	void ~NS_EditorSeaPreviewEntity() { NS_EditorSeaTransition.OnUnload(this); }
#endif
}
