[BaseContainerProps(category: "Nobody's Sea")]
class NS_SeaStateTemplate : NS_SeaStateValues
{
	[Attribute("3", UIWidgets.EditBox, "WMO Sea State Code (0-9).", category: "Sea state")]
	int m_iCode;

	[Attribute("0", UIWidgets.EditBox, "Significant wave height (H1/3) in metres that this state's materials produce, as the wave HUD measures it. A transition's flashes are counted from these heights.", category: "Sea state")]
	float m_fWaveHeight;

	[Attribute("", UIWidgets.ResourceNamePicker, "Simulation material for this state.", "emat", category: "Material presets")]
	ResourceName m_rSimulationPreset;
	[Attribute("", UIWidgets.ResourceNamePicker, "Surface material for this state.", "emat", category: "Material presets")]
	ResourceName m_rSurfacePreset;

	[Attribute("120", UIWidgets.EditBox, "Total seconds to reach this template through each intermediate sea state, without intermediate holds.", category: "Timing")]
	float m_fTransitionSeconds;

	[Attribute("120", UIWidgets.EditBox, "Seconds to hold after arriving before the optional automatic cycle advances.", category: "Timing")]
	float m_fHoldSeconds;

	protected bool m_bPresetsRead, m_bPresetsValid;
	bool m_bIncompatibleLogged;

	//! Parsed once. Live material tuning, which follows Material Editor saves, never reads templates.
	bool ReadMaterialPresets()
	{
		if (!m_bPresetsRead)
			m_bPresetsValid = Read(m_rSimulationPreset, m_rSurfacePreset);
		m_bPresetsRead = true;
		return m_bPresetsValid;
	}
}

// Snapshot a path through consecutive codes, retaining actual starting values on retarget.
class NS_SeaStateTransition
{
	protected ref array<ref NS_SeaStateValues> m_Values = {};
	protected ref array<float> m_States = {};
	protected ref array<float> m_Heights = {};

	void Add(float state, NS_SeaStateValues values, float waveHeight)
	{
		NS_SeaStateValues snapshot = new NS_SeaStateValues();
		snapshot.CopyFrom(values);
		m_Values.Insert(snapshot);
		m_States.Insert(state);
		m_Heights.Insert(waveHeight);
	}

	//! Phases at which flash steps land: equal shares of the wave height the path covers, none larger
	//! than heightStep metres, and always one at the end.
	void FlashPhases(float heightStep, array<float> phases)
	{
		phases.Clear();
		float total = 0;
		for (int i = 1; i < m_Heights.Count(); i++)
			total += Math.AbsFloat(m_Heights[i] - m_Heights[i - 1]);
		int steps = (int)Math.Ceil(total / heightStep - 0.0001);
		for (int step = 1; step < steps; step++)
			phases.Insert(Phase(StateAfter(total * step / steps)));
		phases.Insert(1);
	}

	//! The state on this path once it has covered this much wave height.
	protected float StateAfter(float covered)
	{
		for (int i = 1; i < m_Heights.Count(); i++)
		{
			float leg = Math.AbsFloat(m_Heights[i] - m_Heights[i - 1]);
			if (leg > 0 && covered <= leg)
				return Math.Lerp(m_States[i - 1], m_States[i], covered / leg);
			covered -= leg;
		}
		return m_States[m_States.Count() - 1];
	}

	//! The path's points: its starting state, then each code it visits.
	int GetPointCount() { return m_States.Count(); }
	float GetPointState(int index) { return m_States[index]; }

	float StateAt(float phase)
	{
		return Math.Lerp(m_States[0], m_States[m_States.Count() - 1], Math.Clamp(phase, 0, 1));
	}

	float WaveHeightAt(float phase)
	{
		float state = StateAt(phase);
		int last = m_States.Count() - 1;
		for (int i = 1; i <= last; i++)
		{
			float from = m_States[i - 1], to = m_States[i];
			if (i < last && Math.AbsFloat(state - m_States[0]) > Math.AbsFloat(to - m_States[0])) continue;
			if (to == from) return m_Heights[i];
			return Math.Lerp(m_Heights[i - 1], m_Heights[i], Math.Clamp((state - from) / (to - from), 0, 1));
		}
		return m_Heights[last];
	}

	//! The codes a transition visits from a fractional state, ending with the target.
	static void Path(float state, int target, array<int> codes)
	{
		codes.Clear();
		int code = target;
		if (target > state)
			code = Math.Floor(state) + 1;
		else if (target < state)
			code = Math.Ceil(state) - 1;
		codes.Insert(code);
		while (code != target)
		{
			if (target > code)
				code++;
			else
				code--;
			codes.Insert(code);
		}
	}

	float Evaluate(NS_SeaStateValues result, float phase)
	{
		int last = m_States.Count() - 1;
		if (phase >= 1) { result.CopyFrom(m_Values[last]); return m_States[last]; }
		if (phase <= 0) { result.CopyFrom(m_Values[0]); return m_States[0]; }
		float state = Math.Lerp(m_States[0], m_States[last], phase);
		for (int i = 1; i <= last; i++)
		{
			float from = m_States[i - 1], to = m_States[i];
			if (i < last && Math.AbsFloat(state - m_States[0]) > Math.AbsFloat(to - m_States[0])) continue;
			float localPhase = phase;
			if (to != from) localPhase = Math.Clamp((state - from) / (to - from), 0, 1);
			result.Blend(m_Values[i - 1], m_Values[i], localPhase);
			return state;
		}
		return state;
	}

	//! The transition phase at a state on this path.
	float Phase(float state)
	{
		float first = m_States[0], target = m_States[m_States.Count() - 1];
		if (target == first)
			return 1;
		return Math.Clamp((state - first) / (target - first), 0, 1);
	}
}

//! A sea controller's or editor preview's sea and transition, for the transition panel.
class NS_SeaTransitionStats
{
	string m_sSource;
	float m_fFlashHeightStep;
	// The state and wave height the sea shows, and the code it heads for.
	float m_fState, m_fWaveHeight;
	int m_iTargetCode;
	// The running transition and its clock; null when none runs.
	ref NS_SeaStateTransition m_Transition;
	float m_fElapsed, m_fDuration;
	// Flash steps this machine has shown, those the running transition still has to show, and the seconds from a
	// step's phase to its flash.
	int m_iFlashes, m_iFlashesLeft;
	float m_fFlashLead;
	// Material Editor saves control the ocean, not the controller.
	bool m_bLiveTuning;
	// The weather's sea state and wave height while the weather drives the sea; -1 otherwise.
	float m_fWeatherState = -1, m_fWeatherWaveHeight;
	// The templates by code, with their wave heights and seconds to reach them.
	ref array<int> m_aCodes = {};
	ref array<float> m_aWaveHeights = {}, m_aSeconds = {};
}

[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Transitions between authored WMO sea-state templates and applies the ocean materials on the server and each client.")]
class NS_SeaStateComponentClass : ScriptComponentClass
{
}

//! One global controller per world. The authority chooses a template and publishes
//! the current material values; clients apply the same values to their local ocean.
class NS_SeaStateComponent : ScriptComponent
{
	[Attribute("{824449EC2DE478DD}Terrains/Common/Water/Ocean/Simulation/oceanSimIsland.emat", UIWidgets.ResourceNamePicker, "The ocean simulation material assigned to this world.", "emat", category: "Materials")]
	protected ResourceName m_rSimulationMaterial;

	[Attribute("{5BD82BC098CB7A2C}Terrains/Common/Water/Ocean/ocean.emat", UIWidgets.ResourceNamePicker, "The ocean surface material assigned to this world.", "emat", category: "Materials")]
	protected ResourceName m_rSurfaceMaterial;

	[Attribute("0", UIWidgets.CheckBox, "Workbench Play only: let Material Editor saves control the ocean. Disables scheduled writes and weather/current coupling.", category: "Live material tuning")]
	protected bool m_bLiveMaterialTuning;

	[Attribute("1", UIWidgets.EditBox, "WMO code applied when play starts.", category: "Schedule")]
	protected int m_iInitialCode;

	[Attribute("0", UIWidgets.CheckBox, "Advance through templates in list order after each hold time.", category: "Schedule")]
	protected bool m_bAutoCycle;

	[Attribute("0.5", UIWidgets.EditBox, "Most wave height, in metres of the templates' Wave Height, that one flash may change. The sea changes only under a brief full-screen white flash, every value at once; each machine plays a lightning flash a few hundred metres in front of its camera, and thunder, 0.6 s before. A transition flashes once per Flash Height Step it covers, at least once, and ends exactly on its target. A weather-driven sea flashes each time its wave height has moved Flash Height Step, and once more after the wind has held still for a second. Current keeps following the wind between flashes.", category: "Schedule")]
	protected float m_fFlashHeightStep;

	[Attribute("1", UIWidgets.EditBox, "Multiplier for template transition and hold times. Use a smaller value for short trial runs.", category: "Schedule")]
	protected float m_fTimingScale;

	[Attribute("20", UIWidgets.EditBox, "Maximum accepted OceanWindSpeed. Everon's measured wave growth saturates near 20.", category: "Safety")]
	protected float m_fMaximumWindSpeed;

	[Attribute("0.5", UIWidgets.EditBox, "Maximum accepted OceanAmplitude. Raise only after measuring waves and reviewing crest rendering.", category: "Safety")]
	protected float m_fMaximumAmplitude;

	[Attribute("0", UIWidgets.ComboBox, "How global weather relates to this sea. No mode changes global weather. Choose a dedicated controller prefab for each mode.", category: "Weather relationship", enums: {ParamEnum("Independent", "0"), ParamEnum("Global weather drives sea", "1"), ParamEnum("Independent sea state, global wind direction", "2")})]
	protected int m_iWeatherCouplingMode;

	[Attribute("0", UIWidgets.CheckBox, "Derive current speed and direction from global wind, overriding the independent current.", category: "Linked wind and current")]
	protected bool m_bWindDrivesCurrent;

	[Attribute("0", UIWidgets.EditBox, "Fixed world-X current in metres per second when Wind Drives Current is off.", category: "Current")]
	protected float m_fIndependentCurrentX;

	[Attribute("0", UIWidgets.EditBox, "Fixed world-Z current in metres per second when Wind Drives Current is off.", category: "Current")]
	protected float m_fIndependentCurrentZ;

	[Attribute("0.02", UIWidgets.EditBox, "Current speed as a fraction of global wind speed. Measured wind-driven surface current is 2-3% of the wind 10 m up.", category: "Linked wind and current")]
	protected float m_fCurrentPerWind;

	[Attribute("1", UIWidgets.CheckBox, "In Weather Drives Sea mode, follow global wind direction using the angle mapping. Mode 2 always follows direction. Direction changes can regenerate the wave pattern.", category: "Weather relationship")]
	protected bool m_bWeatherDrivesWaveDirection;

	[Attribute("10", UIWidgets.EditBox, "World wind in metres per second that maps to sea state 3: the strongest wind the stock automatic weather presets reach. Calm wind is sea state 0.", category: "Weather relationship")]
	protected float m_fPresetMaximumWindSpeed;

	[Attribute("25", UIWidgets.EditBox, "World wind in metres per second that maps to sea state 8. Must exceed the preset maximum; stronger wind holds sea state 8.", category: "Weather relationship")]
	protected float m_fStormWindSpeed;

	[Attribute("90", UIWidgets.EditBox, "Degrees added after reversing game weather angle to align its North-zero axis with the ocean material's East-zero axis. Calibrate wave travel sign for the world.", category: "Linked wind and current")]
	protected float m_fWeatherToOceanAngleOffset;

	[Attribute("1", UIWidgets.CheckBox, "Reverse the game's North-zero clockwise weather angle before adding the ocean-axis offset.", category: "Linked wind and current")]
	protected bool m_bInvertWeatherAngle;

	[Attribute("0", UIWidgets.EditBox, "Degrees added to the global wind's ocean angle, after Weather To Ocean Angle Offset, to give the current's world-space direction.", category: "Linked wind and current")]
	protected float m_fOceanToCurrentAngleOffset;

	[Attribute("0", UIWidgets.CheckBox, "Reverse the global wind's ocean angle before adding the ocean-to-current offset.", category: "Linked wind and current")]
	protected bool m_bInvertCurrentAngle;

	[Attribute("", UIWidgets.Object, "Sea-state templates, in automatic-cycle order. Include each WMO code at most once.", category: "Sea states")]
	protected ref array<ref NS_SeaStateTemplate> m_aTemplates;

	[RplProp()] protected ref array<float> m_aNetworkCore = {};
	[RplProp()] protected ref array<float> m_aNetworkSimulation = {};
	[RplProp()] protected ref array<float> m_aNetworkSurface = {};
	[RplProp()] protected ref array<int> m_aNetworkIntegers = {};
	[RplProp()] protected ref array<bool> m_aNetworkBooleans = {};
	[RplProp()] protected string m_sNetworkGridSize;
	[RplProp()] protected int m_iNetworkCode = -1;
	[RplProp(onRplName: "OnSeaReplicated")] protected int m_iNetworkRevision;
	// Shared-clock time of the latest flash step; -1 before the first. A client shows a changed sea then.
	[RplProp()] protected float m_fNetworkFlashTime = -1;

	// A flash step is sent this far ahead so clients have it before its thunder starts.
	protected static const float FLASH_LEAD_SECONDS = 1.5;
	// Each machine's lightning and thunder come this long before its white flash.
	protected static const float THUNDER_LEAD_SECONDS = 0.6;
	protected static const ResourceName THUNDER_SOUND = "{5CAEED5982A24E77}Sounds/NS_Thunder.acp";
	// The screen stays fully white while the ocean rebuilds, then fades.
	protected static const float FLASH_HOLD_SECONDS = 0.15;
	protected static const float FLASH_FADE_SECONDS = 0.5;

	protected ref Material m_Simulation, m_Surface;
	protected ResourceName m_rActiveSimulation;
	protected ref NS_SeaStateValues m_SimulationAuthored;
	protected ref NS_SeaMaterialWriter m_Writer = new NS_SeaMaterialWriter();
	protected bool m_bSurfaceRetryQueued, m_bSurfaceWarningShown;
	protected int m_iSurfaceAttempts;
	protected ref NS_SeaStateValues m_Published = new NS_SeaStateValues();
	protected ref NS_SeaStateValues m_Authored = new NS_SeaStateValues();
	protected ref NS_SeaStateValues m_Current = new NS_SeaStateValues();
	protected ref NS_SeaStateValues m_Template = new NS_SeaStateValues();
	// The values last written to this machine's materials, and on the authority the state they show.
	protected ref NS_SeaStateValues m_Shown = new NS_SeaStateValues();
	protected ref NS_SeaStateValues m_LastBuilt = new NS_SeaStateValues();
	protected float m_fLastBuiltState;
	protected ResourceName m_rLastBuiltSimulation;
	protected float m_fShownState;
	protected ref NS_SeaStateTransition m_Transition;
	protected float m_fSeaState;
	protected float m_fTransitionStart;
	protected float m_fTransitionDuration;
	// World time of the latest weather change no write has covered yet; -1 when there is none.
	protected float m_fWeatherChangedAt = -1;
	protected float m_fHoldUntil = -1;
	protected int m_iTargetCode = -1;
	protected bool m_bMaterialsLoaded;
	protected bool m_bAuthoringInvalid;
	protected bool m_bReady;
	protected bool m_bSeaSelected;
	protected bool m_bTransitioning;
	protected bool m_bHasReplication;
	protected bool m_bWeatherSampleReady;
	protected bool m_bWeatherWarningShown;
	protected float m_fWeatherTargetAngle;
	protected float m_fWeatherWindSpeed;
	protected float m_fIndependentWindAngle = -1;
	protected float m_fEstimatedSeaState;
	// The transition's remaining flash-step phases.
	protected ref array<float> m_aFlashPhases = {};
	// A changed sea waiting for its flash, the shared-clock time it appears, its WMO code and on the authority its
	// state; whether it is a finished transition's last step.
	protected ref NS_SeaStateValues m_FlashValues;
	protected float m_fFlashAt;
	protected int m_iFlashCode;
	protected float m_fFlashState;
	protected bool m_bLastStepPending;
	protected Widget m_wFlash;
	protected float m_fFlashShownAt;
	// Shared-clock time of the step this machine showed last; the next step can arrive before that one shows.
	protected float m_fShownStepAt = -1;
	protected int m_iFlashes;
	protected bool m_bThundered, m_bMergeWarningShown, m_bThunderWarningShown;
	protected float m_fThunderAt = -1;
	protected AudioHandle m_Thunder = AudioHandle.Invalid;
	protected ref RandomGenerator m_Random = new RandomGenerator();
	protected bool m_bClockWarningShown;
	protected static ref array<NS_SeaStateComponent> s_aControllers = {};

	int GetTargetSeaState() { return m_iTargetCode; }
	int GetWeatherCouplingMode() { return m_iWeatherCouplingMode; }
	float GetCurrentOceanWindSpeed() { return m_Current.m_fWindSpeed; }
	float GetCurrentOceanWindAngle() { return m_Current.m_fWindAngleDegrees; }
	float GetCurrentOceanAmplitude() { return m_Current.m_fAmplitude; }
	float GetCurrentOceanHeightCorrection()
	{
		if (m_Current.m_aSimulation.IsEmpty())
			return 0;
		return m_Current.m_aSimulation[0];
	}

	vector GetCurrentVelocity() { return Vector(m_Current.m_fCurrentX, 0, m_Current.m_fCurrentZ); }
	//! The Height Correction this machine's ocean material holds now; it changes only under a flash.
	float GetShownOceanHeightCorrection() { return m_Writer.GetHeightCorrection(); }
	float GetFlashTime() { return m_fShownStepAt; }
	bool IsFlashShowing() { return m_wFlash != null; }
	//! Shared-clock time of this machine's latest thunder; -1 before one, and always on a dedicated server.
	float GetThunderTime() { return m_fThunderAt; }
	bool IsThunderPlaying() { return m_Thunder != AudioHandle.Invalid && !AudioSystem.IsSoundPlayed(m_Thunder); }

	//! The sea controller of a world, for tools that show its state.
	static NS_SeaStateComponent Find(BaseWorld world)
	{
		foreach (NS_SeaStateComponent controller : s_aControllers)
		{
			if (controller && controller.GetOwner() && controller.GetOwner().GetWorld() == world)
				return controller;
		}
		return null;
	}

	//! What the transition panel shows.
	void Describe(NS_SeaTransitionStats stats)
	{
		stats.m_sSource = "Play";
		if (Replication.IsClient())
			stats.m_sSource = "Play client";
		stats.m_fState = m_fShownState;
		stats.m_bLiveTuning = IsLiveMaterialTuning();
		stats.m_fFlashHeightStep = m_fFlashHeightStep;
		stats.m_fFlashLead = FLASH_LEAD_SECONDS;
		// Template checks need the loaded materials.
		stats.m_fWaveHeight = 0;
		if (m_bReady)
			stats.m_fWaveHeight = WaveHeightAt(stats.m_fState);
		stats.m_iTargetCode = m_iTargetCode;
		stats.m_iFlashes = m_iFlashes;
		stats.m_Transition = null;
		// A published step shows at its flash, so the transition lasts until its last step is on screen.
		if (m_bTransitioning || m_bLastStepPending)
		{
			stats.m_Transition = m_Transition;
			stats.m_fElapsed = GetOwner().GetWorld().GetWorldTime() / 1000 - m_fTransitionStart;
			stats.m_fDuration = m_fTransitionDuration;
			stats.m_iFlashesLeft = m_aFlashPhases.Count();
			if (m_FlashValues)
				stats.m_iFlashesLeft++;
		}
		stats.m_fWeatherState = -1;
		if (m_iWeatherCouplingMode == 1 && m_bWeatherSampleReady)
		{
			stats.m_fWeatherState = m_fEstimatedSeaState;
			stats.m_fWeatherWaveHeight = WaveHeightAt(m_fEstimatedSeaState);
		}
		stats.m_aCodes.Clear();
		stats.m_aWaveHeights.Clear();
		stats.m_aSeconds.Clear();
		for (int code = 0; code <= 9; code++)
		{
			NS_SeaStateTemplate entry = FindTemplate(code);
			if (!entry)
				continue;
			stats.m_aCodes.Insert(code);
			stats.m_aWaveHeights.Insert(entry.m_fWaveHeight);
			stats.m_aSeconds.Insert(entry.m_fTransitionSeconds * Math.Max(0.01, m_fTimingScale));
		}
	}

	//! The engine clock the server and every client share, in seconds; -1 without a weather manager.
	float GetSharedTime()
	{
		BaseWeatherManagerEntity weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(GetOwner().GetWorld()));
		if (!weather)
			return -1;
		return weather.GetEngineTime();
	}

	void EnableLiveMaterialTuning()
	{
		if (m_Writer.HasWritten()) return;
		m_bLiveMaterialTuning = true;
		m_iTargetCode = m_iInitialCode;
	}

	//! Playground override of the authored Flash Height Step.
	void OverrideFlashHeightStep(float metres)
	{
		if (metres > 0)
			m_fFlashHeightStep = metres;
	}

	bool IsLiveMaterialTuning()
	{
#ifdef WORKBENCH
		return m_bLiveMaterialTuning && !System.IsConsoleApp();
#else
		return false;
#endif
	}

	//! Authority-only weather model target. GetTargetSeaState reports the replicated effective code.
	float GetEstimatedSeaState()
	{
		if (Replication.IsClient() || m_iWeatherCouplingMode != 1 || !m_bWeatherSampleReady)
			return -1;
		return m_fEstimatedSeaState;
	}

	int GetEstimatedWindSeaCode()
	{
		float state = GetEstimatedSeaState();
		if (state < 0)
			return -1;
		return NS_WindSeaModel.CodeForSeaState(state);
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		s_aControllers.Insert(this);
		if (!ValidateAuthoring())
			return;
		if (IsLiveMaterialTuning()) { m_iTargetCode = m_iInitialCode; return; }

		m_bHasReplication = owner.FindComponent(RplComponent) != null;
		if (!m_bHasReplication)
			Print("NS_SEA controller has no RplComponent; remote clients will not receive the sea", LogLevel.WARNING);

		if (!Replication.IsClient())
			StartUpdates();
		else if (m_iNetworkRevision > 0)
			OnSeaReplicated();
	}

	protected bool ValidateAuthoring()
	{
		string reason;
		if (ValidateAuthoringSettings(reason)) return true;
		Print(string.Format("NS_SEA invalid settings on '%1'; required: %2", GetOwner().GetName(), reason), LogLevel.FATAL);
		m_bAuthoringInvalid = true;
		GetGame().RequestClose();
		return false;
	}

	protected bool ValidateAuthoringSettings(out string reason)
	{
		reason = "";
		string invalid;
		if (m_iWeatherCouplingMode < 0 || m_iWeatherCouplingMode > 2)
			invalid += ", Weather Coupling Mode 0-2";
		if (!(m_fCurrentPerWind >= 0 && m_fCurrentPerWind <= 1))
			invalid += ", Current Per Wind 0-1";
		if (!(m_fFlashHeightStep > 0))
			invalid += ", Flash Height Step > 0";
		if (!WaveHeightsSet())
			invalid += ", Wave Height > 0 on every template above state 0";
		if (m_iInitialCode < 0 || m_iInitialCode > 9 || !FindTemplate(m_iInitialCode))
			invalid += ", Initial Code 0-9 with a template";
		if (!TemplatesSet())
			invalid += ", template codes 0-9 each used once, Transition and Hold Seconds >= 0";
		if (!(m_fPresetMaximumWindSpeed >= 0.1 && m_fPresetMaximumWindSpeed <= 100))
			invalid += ", Preset Maximum Wind Speed 0.1-100";
		if (!(m_fStormWindSpeed >= 0 && m_fStormWindSpeed <= 100))
			invalid += ", Storm Wind Speed 0-100";
		else if (m_iWeatherCouplingMode == 1 && m_fStormWindSpeed <= m_fPresetMaximumWindSpeed)
			invalid += ", Storm Wind Speed > Preset Maximum Wind Speed";
		if (!(m_fWeatherToOceanAngleOffset >= -720 && m_fWeatherToOceanAngleOffset <= 720))
			invalid += ", Weather To Ocean Angle Offset -720 to 720";
		if (!(m_fOceanToCurrentAngleOffset >= -720 && m_fOceanToCurrentAngleOffset <= 720))
			invalid += ", Ocean To Current Angle Offset -720 to 720";
		if (invalid.IsEmpty())
			return true;
		reason = invalid.Substring(2, invalid.Length() - 2);
		return false;
	}

	protected bool WaveHeightsSet()
	{
		if (!m_aTemplates)
			return true;
		foreach (NS_SeaStateTemplate entry : m_aTemplates)
		{
			if (entry && entry.m_iCode > 0 && !(entry.m_fWaveHeight > 0))
				return false;
		}
		return true;
	}

	protected bool TemplatesSet()
	{
		if (!m_aTemplates)
			return true;
		set<int> codes = new set<int>();
		foreach (NS_SeaStateTemplate entry : m_aTemplates)
		{
			if (entry && !(entry.m_iCode >= 0 && entry.m_iCode <= 9 && codes.Insert(entry.m_iCode)
				&& entry.m_fTransitionSeconds >= 0 && entry.m_fHoldSeconds >= 0))
				return false;
		}
		return true;
	}

	// Validate against the world's authored pair without preparing the live
	// controller, changing materials, or retaining cached template values.
	bool ValidateStateMaterials(ResourceName simulation, ResourceName surface, int maximumCode, out string reason)
	{
		if (!ValidateAuthoringSettings(reason)) return false;
		NS_SeaStateValues authored = new NS_SeaStateValues();
		if (!authored.Read(simulation, surface))
		{
			reason = "invalid ocean material resources";
			return false;
		}
		for (int code = 0; code <= maximumCode; code++)
		{
			NS_SeaStateTemplate entry = FindTemplate(code);
			NS_SeaStateValues values = new NS_SeaStateValues();
			if (!entry || !values.Read(entry.m_rSimulationPreset, entry.m_rSurfacePreset))
			{
				reason = "missing sea state or material presets: " + code.ToString();
				return false;
			}
			if (!ValidateTemplateValues(entry, authored, values, reason))
			{
				reason = "sea state " + code.ToString() + ": " + reason;
				return false;
			}
		}
		return true;
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame() && GetGame().GetCallqueue())
		{
			GetGame().GetCallqueue().Remove(RetrySurfaceSettings);
			GetGame().GetCallqueue().Remove(RebuildOcean);
		}
		s_aControllers.RemoveItem(this);
		if (m_wFlash) m_wFlash.RemoveFromHierarchy();
		RestoreMaterials();
		NS_OceanMaterialBinding.ClearWindAngle(owner.GetWorld(),m_rSimulationMaterial);
		m_Surface = null; m_Simulation = null;
		m_Current.m_fCurrentX = 0; m_Current.m_fCurrentZ = 0;
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (IsLiveMaterialTuning())
			return;
		UpdateFlash();
		if (Replication.IsClient())
		{
			// Clients tick only while a flash step waits or shows.
			if (!m_FlashValues && !m_wFlash)
				ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}

		if (!m_bSeaSelected && !SelectSeaState(m_iInitialCode, 0))
		{
			ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}

		float now = owner.GetWorld().GetWorldTime() / 1000;
		if (m_bTransitioning)
			AdvanceTransition(now);
		if (m_iWeatherCouplingMode != 0 || m_bWindDrivesCurrent)
			FollowWeather(now);
		if (m_iWeatherCouplingMode != 1 && m_bAutoCycle && !m_bTransitioning && m_fHoldUntil >= 0 && now >= m_fHoldUntil)
			AdvanceCycle();
	}

	//! Validate a host's sea-state request before its match starts.
	bool CanSetSeaState(int code)
	{
		NS_SeaStateTemplate selected = FindTemplate(code);
		if (!CanCommand() || !IsUsable(selected)) return false;
		if (selected.m_fTransitionSeconds <= 0) return true;
		array<int> path = {};
		NS_SeaStateTransition.Path(m_fSeaState, code, path);
		foreach (int next : path)
		{
			if (!IsUsable(FindTemplate(next))) return false;
		}
		return true;
	}

	//! Hand control between a host-owned schedule and wind following. This cancels
	//! automatic cycling and any unfinished transition, preserving the current sea.
	//! Scheduled seas can follow weather direction or hold an ocean angle; -1 keeps preset angles.
	// SetWeatherDriven(true) refuses otherwise.
	bool CanFollowWeather()
	{
		return m_fStormWindSpeed > m_fPresetMaximumWindSpeed;
	}

	bool SetWeatherDriven(bool enabled, bool followWeatherDirection = false, float oceanWindAngle = -1)
	{
		if (!CanCommand())
			return false;
		if (oceanWindAngle != -1 && !(oceanWindAngle >= 0 && oceanWindAngle <= 360))
			return false;
		if (enabled)
		{
			if (m_fStormWindSpeed <= m_fPresetMaximumWindSpeed)
			{
				Print("NS_SEA rejected Weather Drives Sea: Storm Wind Speed must exceed Preset Maximum Wind Speed", LogLevel.WARNING);
				return false;
			}
			for (int code = 0; code <= 8; code++)
			{
				if (!CanSetSeaState(code))
					return false;
			}
		}
		m_Template.CopyFrom(m_Current);
		m_bAutoCycle = false;
		// A cancelled transition stays at its last step.
		if (m_bTransitioning)
			m_iTargetCode = NS_WindSeaModel.CodeForSeaState(m_fSeaState);
		m_bTransitioning = false;
		m_bLastStepPending = false;
		m_fHoldUntil = -1;
		m_iWeatherCouplingMode = 0;
		if (followWeatherDirection)
			m_iWeatherCouplingMode = 2;
		if (enabled)
		{
			m_iWeatherCouplingMode = 1;
			m_bSeaSelected = true;
		}
		m_fIndependentWindAngle = oceanWindAngle;
		m_bWeatherSampleReady = false;
		StartUpdates();
		ResolveEffectiveValues();
		// Let the initial preset be the first published sea, without an interim authored-material flash.
		if (!m_bSeaSelected)
			return true;
		return PublishSea();
	}

	//! Authority-only update of the independent horizontal current, in metres per second.
	bool SetIndependentCurrent(float x, float z)
	{
		if (m_bWindDrivesCurrent || !CanCommand())
			return false;
		float speedSq = x * x + z * z;
		if (!(speedSq >= 0 && speedSq <= float.MAX))
			return false;
		m_fIndependentCurrentX = x;
		m_fIndependentCurrentZ = z;
		ResolveEffectiveValues();
		// The initial preset publishes this current with the first sea.
		if (!m_bSeaSelected)
			return true;
		return PublishSea();
	}

	//! Authority-only command for a game mode or scenario action. A negative override
	//! uses the destination template's duration; zero applies it immediately.
	bool SetSeaState(int code, float transitionOverrideSeconds = -1)
	{
		if (m_iWeatherCouplingMode == 1)
			return false;
		return SelectSeaState(code, transitionOverrideSeconds);
	}

	//! Also selects the initial sea of a Weather Drives Sea controller.
	protected bool SelectSeaState(int code, float transitionOverrideSeconds)
	{
		if (!CanCommand())
			return false;

		NS_SeaStateTemplate selected = FindTemplate(code);
		if (!IsUsable(selected))
		{
			Print(string.Format("NS_SEA rejected WMO code %1: missing or invalid template", code), LogLevel.WARNING);
			return false;
		}
		// A valid request restarts updates after an invalid initial template cleared the frame event.
		StartUpdates();

		float now = GetOwner().GetWorld().GetWorldTime() / 1000;
		if (m_bTransitioning && !AdvanceTransition(now))
			return false;

		float duration = selected.m_fTransitionSeconds * Math.Max(0.01, m_fTimingScale);
		if (transitionOverrideSeconds >= 0)
			duration = transitionOverrideSeconds;
		// A timed request before any sea is published starts from the initial template, shown at once, rather than
		// from the world's materials.
		if (duration > 0 && m_iNetworkRevision <= 0)
			SelectSeaState(m_iInitialCode, 0);
		NS_SeaStateValues from = new NS_SeaStateValues();
		from.CopyFrom(m_Current);
		from.m_fWindSpeed = m_Template.m_fWindSpeed;
		from.m_fWindAngleDegrees = m_Template.m_fWindAngleDegrees;
		NS_SeaStateTransition transition = new NS_SeaStateTransition();
		transition.Add(m_fSeaState, from, WaveHeightAt(m_fSeaState));
		array<int> path = {code};
		if (duration > 0)
			NS_SeaStateTransition.Path(m_fSeaState, code, path);
		foreach (int next : path)
		{
			NS_SeaStateTemplate waypoint = FindTemplate(next);
			if (!IsUsable(waypoint))
			{
				Print(string.Format("NS_SEA rejected transition to %1: missing or invalid intermediate state %2", code, next), LogLevel.WARNING);
				return false;
			}
			transition.Add(next, waypoint, waypoint.m_fWaveHeight);
		}
		m_Transition = transition;
		transition.FlashPhases(m_fFlashHeightStep, m_aFlashPhases);
		m_fTransitionStart = now;
		m_fTransitionDuration = duration;
		m_fHoldUntil = -1;
		m_iTargetCode = code;
		m_bTransitioning = m_fTransitionDuration > 0;
		m_bLastStepPending = false;
		if (!m_bTransitioning && !AdvanceTransition(now))
			return false;
		m_bSeaSelected = true;
		return true;
	}

	protected bool CanCommand()
	{
		return !IsLiveMaterialTuning() && !Replication.IsClient() && Prepare();
	}

	protected void StartUpdates()
	{
		SetEventMask(GetOwner(), EntityEvent.FRAME);
		GetOwner().SetFlags(EntityFlags.ACTIVE);
	}

	protected bool Prepare()
	{
		if (m_bReady)
			return true;
		if (m_bAuthoringInvalid || !LoadMaterials())
			return false;
		m_Current.CopyFrom(m_Authored);
		m_Template.CopyFrom(m_Authored);
		m_Shown.CopyFrom(m_Authored);
		m_LastBuilt.CopyFrom(m_Authored);
		m_fLastBuiltState = m_iInitialCode;
		m_rLastBuiltSimulation = m_rActiveSimulation;
		m_fSeaState = m_iInitialCode;
		m_fShownState = m_iInitialCode;
		m_bReady = true;
		return true;
	}

	protected NS_SeaStateTemplate FindTemplate(int code)
	{
		if (!m_aTemplates)
			return null;
		foreach (NS_SeaStateTemplate entry : m_aTemplates)
		{
			if (entry && entry.m_iCode == code)
				return entry;
		}
		return null;
	}

	protected bool IsUsable(NS_SeaStateTemplate entry)
	{
		if (!entry || !entry.ReadMaterialPresets() || entry.m_iCode < 0 || entry.m_iCode > 9)
			return false;
		string reason;
		if (!ValidateTemplateValues(entry, m_Authored, entry, reason))
		{
			if (!entry.m_bIncompatibleLogged)
				Print("NS_SEA "+reason,LogLevel.ERROR);
			entry.m_bIncompatibleLogged = true;
			return false;
		}
		return true;
	}

	protected bool ValidateTemplateValues(NS_SeaStateTemplate entry, NS_SeaStateValues authored,
		NS_SeaStateValues values, out string reason)
	{
		if (!authored.Compatible(values, reason, true)) return false;
		if (!(values.m_fWindSpeed <= m_fMaximumWindSpeed && values.m_fAmplitude <= m_fMaximumAmplitude
			&& !(values.m_fScatteringVisibility > 0 && values.m_fScatteringVisibility < 0.001)
			&& entry.m_fTransitionSeconds >= 0 && entry.m_fHoldSeconds >= 0))
		{
			reason = "material values exceed controller limits or timings are negative";
			return false;
		}
		return true;
	}

	protected bool AdvanceTransition(float now)
	{
		float progress = 1;
		if (m_fTransitionDuration > 0)
			progress = Math.Clamp((now - m_fTransitionStart) / m_fTransitionDuration, 0, 1);
		// A flash step lands exactly on its planned phase; steps a long frame passed merge into the latest.
		float phase = -1;
		while (!m_aFlashPhases.IsEmpty() && m_aFlashPhases[0] <= progress)
		{
			phase = m_aFlashPhases[0];
			m_aFlashPhases.RemoveOrdered(0);
		}
		if (phase < 0)
			return true;
		float state = m_Transition.Evaluate(m_Template, phase);
		ResolveEffectiveValues();
		// The published step's state goes with its flash.
		float previous = m_fSeaState;
		if (m_iWeatherCouplingMode != 1) m_fSeaState = state;
		if (!PublishSea())
		{
			m_fSeaState = previous;
			m_iTargetCode = m_iNetworkCode;
			m_bTransitioning = false;
			m_fHoldUntil = -1;
			Print("NS_SEA stopped transition after material write failure", LogLevel.WARNING);
			return false;
		}
		if (phase >= 1)
		{
			m_bTransitioning = false;
			m_bLastStepPending = m_FlashValues != null;
			NS_SeaStateTemplate selected = FindTemplate(m_iTargetCode);
			if (selected)
				m_fHoldUntil = now + Math.Max(1, selected.m_fHoldSeconds * Math.Max(0.01, m_fTimingScale));
		}
		return true;
	}

	protected void AdvanceCycle()
	{
		if (!m_aTemplates || m_aTemplates.IsEmpty())
			return;
		int next = 0;
		foreach (int index, NS_SeaStateTemplate entry : m_aTemplates)
		{
			if (entry && entry.m_iCode == m_iTargetCode)
			{
				next = (index + 1) % m_aTemplates.Count();
				break;
			}
		}
		for (int offset = 0; offset < m_aTemplates.Count(); offset++)
		{
			NS_SeaStateTemplate target = m_aTemplates[(next + offset) % m_aTemplates.Count()];
			if (IsUsable(target) && SetSeaState(target.m_iCode))
				return;
		}
		Print("NS_SEA auto cycle has no usable template", LogLevel.WARNING);
		m_fHoldUntil = GetOwner().GetWorld().GetWorldTime() / 1000 + 30;
	}

	//! Follows the weather like a transition whose target moves. A change under Flash Height Step, or a direction or
	//! current-only change, waits until the wind has held still for a second; the current is published at once.
	protected void FollowWeather(float now)
	{
		float speed = m_fWeatherWindSpeed;
		float angle = m_fWeatherTargetAngle;
		bool sampled = m_bWeatherSampleReady;
		if (!RefreshLinkedWeather())
			return;
		if (sampled && m_fWeatherWindSpeed == speed && m_fWeatherTargetAngle == angle)
		{
			if (m_fWeatherChangedAt < 0 || now < m_fWeatherChangedAt + 1)
				return;
		}
		else if (m_iNetworkRevision > 0 && (m_iWeatherCouplingMode != 1 || Math.AbsFloat(WaveHeightAt(m_fEstimatedSeaState) - WaveHeightAt(m_fSeaState)) < m_fFlashHeightStep))
		{
			m_fWeatherChangedAt = now;
			PublishCurrent();
			return;
		}
		ResolveEffectiveValues();
		if (!PublishSea())
		{
			m_iTargetCode = m_iNetworkCode;
			Print("NS_SEA could not publish linked weather wind", LogLevel.WARNING);
		}
	}

	//! Between flash steps the current keeps following the wind while the sea waits for its flash.
	protected void PublishCurrent()
	{
		if (!m_bWindDrivesCurrent)
			return;
		vector current = WindDrivenCurrent();
		if (current[0] == m_Published.m_fCurrentX && current[2] == m_Published.m_fCurrentZ)
			return;
		m_Current.CopyFrom(m_Published);
		m_Current.m_fCurrentX = current[0];
		m_Current.m_fCurrentZ = current[2];
		if (!PublishSea())
			Print("NS_SEA could not publish linked wind current", LogLevel.WARNING);
	}

	// The modeled wind sea controls the effective WMO code and interpolated visual
	// template parameters in mode 1. Follow the latest target without a second transition.
	// Wind-driven current reads the global wind in every mode.
	protected bool RefreshLinkedWeather()
	{
		BaseWeatherManagerEntity weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(GetOwner().GetWorld()));
		if (!weather)
		{
			if (!m_bWeatherWarningShown)
				Print("NS_SEA weather link has no registered weather manager; using the last valid linked wind or template wind", LogLevel.WARNING);
			m_bWeatherWarningShown = true;
			return m_bWeatherSampleReady;
		}
		float weatherSpeed;
		if (m_iWeatherCouplingMode == 1 || m_bWindDrivesCurrent) weatherSpeed = weather.GetWindSpeed();
		float weatherDirection = weather.GetWindDirection();
		if (weatherSpeed != weatherSpeed || weatherDirection != weatherDirection || weatherSpeed < 0)
		{
			if (!m_bWeatherWarningShown)
				Print("NS_SEA weather link received invalid wind; using the last valid linked wind or template wind", LogLevel.WARNING);
			m_bWeatherWarningShown = true;
			return m_bWeatherSampleReady;
		}
		m_bWeatherWarningShown = false;
		m_fWeatherWindSpeed = weatherSpeed;
		if (m_iWeatherCouplingMode == 1)
			m_fEstimatedSeaState = NS_WindSeaModel.SeaStateForWeatherWind(Math.Min(weatherSpeed,100), m_fPresetMaximumWindSpeed, m_fStormWindSpeed);
		float mappedWeatherAngle = weatherDirection;
		if (m_bInvertWeatherAngle)
			mappedWeatherAngle = -mappedWeatherAngle;
		m_fWeatherTargetAngle = NS_SeaStateValues.WrapDegrees(mappedWeatherAngle + m_fWeatherToOceanAngleOffset);
		m_bWeatherSampleReady = true;
		return true;
	}

	//! In weather-driven mode the latest fractional sea state blends the two neighbouring templates.
	//! Current is resolved separately.
	protected void ApplyWeatherDerivedSeaState()
	{
		NS_SeaStateTemplate lower, upper;
		float phase, state;
		if (!TemplatesAround(m_fEstimatedSeaState, lower, upper, phase, state))
			return;
		m_Current.Blend(lower, upper, phase);
		m_fSeaState = state;
		m_Current.m_fWindSpeed = Math.Min(m_fMaximumWindSpeed, m_Current.m_fWindSpeed);
		m_iTargetCode = NS_WindSeaModel.CodeForSeaState(state);
	}

	//! Wave height between the usable templates either side of a sea state.
	protected float WaveHeightAt(float seaState)
	{
		NS_SeaStateTemplate lower, upper;
		float phase, state;
		if (!TemplatesAround(seaState, lower, upper, phase, state))
			return 0;
		return Math.Lerp(lower.m_fWaveHeight, upper.m_fWaveHeight, phase);
	}

	//! The usable templates either side of a sea state, the phase between them and the state
	//! they reach; a missing template is bridged by the nearest usable one on that side.
	protected bool TemplatesAround(float seaState, out NS_SeaStateTemplate lower, out NS_SeaStateTemplate upper, out float phase, out float state)
	{
		state = Math.Clamp(seaState, 0, 9);
		lower = FindUsableTemplate(Math.Floor(state), -1);
		upper = FindUsableTemplate(Math.Ceil(state), 1);
		if (!lower)
			lower = upper;
		if (!upper)
			upper = lower;
		if (!lower)
			return false;
		phase = 0;
		if (upper.m_iCode > lower.m_iCode)
			phase = Math.Clamp((state - lower.m_iCode) / (upper.m_iCode - lower.m_iCode), 0, 1);
		state = Math.Clamp(state, lower.m_iCode, upper.m_iCode);
		return true;
	}

	//! The usable template with this code, or the nearest usable one stepping
	//! in the given direction (-1 toward calm, +1 toward storm).
	protected NS_SeaStateTemplate FindUsableTemplate(int code, int direction)
	{
		for (int candidate = code; candidate >= 0 && candidate <= 9; candidate += direction)
		{
			NS_SeaStateTemplate entry = FindTemplate(candidate);
			if (IsUsable(entry))
				return entry;
		}
		return null;
	}

	protected void ResolveEffectiveValues()
	{
		// This samples the latest weather, so no held weather change remains to write.
		m_fWeatherChangedAt = -1;
		m_Current.CopyFrom(m_Template);
		bool weatherReady;
		if (m_iWeatherCouplingMode != 0 || m_bWindDrivesCurrent)
			weatherReady = RefreshLinkedWeather();
		if (m_iWeatherCouplingMode != 0 && weatherReady)
		{
			if (m_iWeatherCouplingMode == 1) ApplyWeatherDerivedSeaState();
			bool followDirection = m_iWeatherCouplingMode == 2 || m_bWeatherDrivesWaveDirection;
			if (followDirection)
				m_Current.m_fWindAngleDegrees = m_fWeatherTargetAngle;
		}
		if (m_iWeatherCouplingMode == 0 && m_fIndependentWindAngle >= 0)
			m_Current.m_fWindAngleDegrees = NS_SeaStateValues.WrapDegrees(m_fIndependentWindAngle);
		m_Current.m_fCurrentX = m_fIndependentCurrentX;
		m_Current.m_fCurrentZ = m_fIndependentCurrentZ;
		if (!m_bWindDrivesCurrent)
			return;
		vector current = WindDrivenCurrent();
		m_Current.m_fCurrentX = current[0];
		m_Current.m_fCurrentZ = current[2];
	}

	//! Whole millimetres per second, so slowly changing wind republishes the sea only when the current changes.
	protected vector WindDrivenCurrent()
	{
		float speed = 0;
		if (m_bWeatherSampleReady)
			speed = m_fWeatherWindSpeed * m_fCurrentPerWind;
		vector direction = CurrentDirectionFromOceanAngle(m_fWeatherTargetAngle);
		return Vector(Math.Round(direction[0] * speed * 1000) / 1000, 0, Math.Round(direction[2] * speed * 1000) / 1000);
	}

	protected vector CurrentDirectionFromOceanAngle(float oceanAngle)
	{
		float worldAngle = oceanAngle;
		if (m_bInvertCurrentAngle)
			worldAngle = -worldAngle;
		worldAngle = NS_SeaStateValues.WrapDegrees(worldAngle + m_fOceanToCurrentAngleOffset);
		// Provisional game-world basis: 0 degrees points +X and 90 points +Z.
		// FFT propagation sign is not exposed; authors can invert/offset this
		// mapping after checking waves in their world.
		float radians = worldAngle * Math.DEG2RAD;
		return Vector(Math.Cos(radians), 0, Math.Sin(radians));
	}

	protected void RestorePublishedValues()
	{
		m_Current.CopyFrom(m_Authored);
		if (m_iNetworkRevision <= 0) return;
		if (m_Current.NetworkValues(m_aNetworkCore,m_aNetworkSimulation,m_aNetworkSurface,m_aNetworkIntegers,m_aNetworkBooleans,m_sNetworkGridSize))
			m_Published.CopyFrom(m_Current);
		else
			m_Current.CopyFrom(m_Authored);
	}

	protected bool PublishSea()
	{
		if (m_iNetworkRevision > 0 && m_iNetworkCode == m_iTargetCode && m_Current.Matches(m_Published))
		{
			m_Current.CopyFrom(m_Published);
			return true;
		}
		// A step whose flash time has come shows before the next change is decided, as on clients.
		float now = GetSharedTime();
		if (m_FlashValues && (now < 0 || now >= m_fFlashAt))
			ApplyFlash();
		// A changed sea waits for its flash, which also writes anything published meanwhile. A change back to the sea
		// on screen drops the pending flash, as clients do.
		if (m_iNetworkRevision > 0 && !m_Current.SameLook(m_Shown))
		{
			if ((!m_FlashValues || !m_Current.SameLook(m_Published)) && !ScheduleFlash())
				return false;
		}
		else
		{
			m_FlashValues = null;
			m_bLastStepPending = false;
			if (!WriteMaterials(m_Current))
			{
				RestorePublishedValues();
				WriteMaterials(m_Current);
				return false;
			}
			m_fShownState = m_fSeaState;
		}
		m_Published.CopyFrom(m_Current);
		m_Current.CoreValues(m_aNetworkCore);
		m_aNetworkSimulation.Copy(m_Current.m_aSimulation); m_aNetworkSurface.Copy(m_Current.m_aSurface);
		m_aNetworkIntegers.Copy(m_Current.m_aIntegers); m_aNetworkBooleans.Copy(m_Current.m_aBooleans);
		m_sNetworkGridSize = m_Current.GetGridSize();
		m_iNetworkCode = m_iTargetCode; m_iNetworkRevision++;
		if (m_bHasReplication) Replication.BumpMe();
		return true;
	}

	//! The changed sea appears a moment from now on the shared clock, so every machine flashes and writes it together.
	protected bool ScheduleFlash()
	{
		string reason;
		if (!LoadMaterials() || !m_Current.Valid()) return false;
		if (!m_Authored.Compatible(m_Current,reason,true)) return MaterialError(reason);
		bool merge = m_FlashValues != null;
		if (merge && !m_bMergeWarningShown)
		{
			Print(string.Format("NS_SEA a flash step came within %1 s of the last and merged into it; give the transition more seconds or raise Flash Height Step", FLASH_LEAD_SECONDS), LogLevel.WARNING);
			m_bMergeWarningShown = true;
		}
		if (!merge) m_FlashValues = new NS_SeaStateValues();
		m_FlashValues.CopyFrom(m_Current);
		m_iFlashCode = m_iTargetCode;
		m_fFlashState = m_fSeaState;
		// A merged step shows at the flash already announced, so steps closer
		// than the lead cannot keep postponing it.
		if (merge)
			return true;
		float now = GetSharedTime();
		m_fFlashAt = 0;
		m_bThundered = false;
		if (now >= 0)
			m_fFlashAt = now + FLASH_LEAD_SECONDS;
		else if (!m_bClockWarningShown)
		{
			Print("NS_SEA Flash Steps found no weather manager clock; each machine flashes when a step reaches it", LogLevel.WARNING);
			m_bClockWarningShown = true;
		}
		m_fNetworkFlashTime = m_fFlashAt;
		return true;
	}

	//! Plays a flash step's thunder, then shows the step once its time comes and fades the flash.
	protected void UpdateFlash()
	{
		if (m_FlashValues)
		{
			float now = GetSharedTime();
			if (!m_bThundered && (now < 0 || now >= m_fFlashAt - THUNDER_LEAD_SECONDS))
			{
				m_bThundered = true;
				PlayThunder();
			}
			if (now < 0 || now >= m_fFlashAt)
				ApplyFlash();
		}
		if (!m_wFlash)
			return;
		float opacity = 1 - (GetOwner().GetWorld().GetWorldTime() / 1000 - m_fFlashShownAt - FLASH_HOLD_SECONDS) / FLASH_FADE_SECONDS;
		if (opacity > 0)
		{
			m_wFlash.SetOpacity(Math.Min(1, opacity));
			return;
		}
		m_wFlash.RemoveFromHierarchy();
		m_wFlash = null;
	}

	protected void ApplyFlash()
	{
		m_iFlashes++;
		m_fShownStepAt = m_fFlashAt;
		m_bThundered = false;
		ShowFlash();
		if (Replication.IsClient())
			ApplyReplicated(m_FlashValues, m_iFlashCode);
		else if (!WriteMaterials(m_FlashValues))
			Print("NS_SEA could not write a flash step", LogLevel.WARNING);
		m_fShownState = m_fFlashState;
		m_bLastStepPending = false;
		m_FlashValues = null;
	}

	//! A native lightning flash a few hundred metres in front of this machine's camera and the weather ambience's
	//! thunder at its listener, so the white flash reads as a close strike. The Game Master lightning strike's sound
	//! goes through the explosions mix, which sets off the game's tinnitus and silences the rest.
	protected void PlayThunder()
	{
		if (System.IsConsoleApp())
			return;
		m_fThunderAt = GetSharedTime();
		BaseWorld world = GetOwner().GetWorld();
		vector camera[4];
		world.GetCurrentCamera(camera);
		vector position = camera[3] + vector.FromYaw(camera[2].ToYaw() + m_Random.RandFloatXY(-45, 45)) * m_Random.RandFloatXY(200, 400);
		BaseWeatherManagerEntity weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(world));
		if (weather)
		{
			// The Game Master lightning strike's flashes: 4-8 of 25-150 ms, 30-70 ms apart, seen 3-5 km away.
			WeatherLightning lightning = new WeatherLightning();
			lightning.SetPosition(position);
			lightning.SetRadius(m_Random.RandFloatXY(3, 5));
			float start = weather.GetEngineTime();
			int flashes = m_Random.RandIntInclusive(4, 8);
			for (int i = 0; i < flashes; i++)
			{
				WeatherLightningFlash flash = new WeatherLightningFlash();
				float duration = m_Random.RandFloatXY(0.025, 0.15);
				float cooldown = m_Random.RandFloatXY(0.03, 0.07);
				flash.SetStartTime(start);
				flash.SetDuration(duration);
				flash.SetCooldown(cooldown);
				lightning.AddLightningFlash(flash);
				start += duration + cooldown;
			}
			weather.AddLightning(lightning);
		}
		m_Thunder = AudioSystem.PlayEvent(THUNDER_SOUND, "SOUND_NS_THUNDER", camera);
		if (m_Thunder == AudioHandle.Invalid && !m_bThunderWarningShown)
		{
			Print("NS_SEA could not play the flash step thunder", LogLevel.WARNING);
			m_bThunderWarningShown = true;
		}
	}

	//! Whites out this machine's screen; UpdateFlash fades it after the hold.
	protected void ShowFlash()
	{
		if (System.IsConsoleApp() || !GetGame().GetWorkspace())
			return;
		if (!m_wFlash)
		{
			m_wFlash = GetGame().GetWorkspace().CreateWidget(WidgetType.ImageWidgetTypeID, WidgetFlags.VISIBLE | WidgetFlags.BLEND | WidgetFlags.IGNORE_CURSOR | WidgetFlags.NOFOCUS, Color.White, 1000);
			if (!m_wFlash)
			{
				Print("NS_SEA could not create the flash; the step shows without it", LogLevel.WARNING);
				return;
			}
			FrameSlot.SetAnchorMin(m_wFlash, 0, 0);
			FrameSlot.SetAnchorMax(m_wFlash, 1, 1);
			FrameSlot.SetOffsets(m_wFlash, 0, 0, 0, 0);
		}
		m_wFlash.SetOpacity(1);
		m_fFlashShownAt = GetOwner().GetWorld().GetWorldTime() / 1000;
	}

	protected void OnSeaReplicated()
	{
		if (IsLiveMaterialTuning() || !Replication.IsClient() || m_iNetworkRevision <= 0 || !Prepare()) return;
		// The server showed the pending step before this revision when it comes with a flash at least the lead later; a
		// merge comes with an earlier one. A frame that has not reached the flash time yet must not drop that step.
		if (m_FlashValues && m_fNetworkFlashTime >= m_fFlashAt + FLASH_LEAD_SECONDS - 0.01)
			ApplyFlash();
		NS_SeaStateValues incoming = new NS_SeaStateValues(); incoming.CopyFrom(m_Current);
		if (!incoming.NetworkValues(m_aNetworkCore,m_aNetworkSimulation,m_aNetworkSurface,m_aNetworkIntegers,m_aNetworkBooleans,m_sNetworkGridSize)) return;
		// A changed sea waits for its flash; the first sea a client receives appears at once. Current is not a
		// material value, so it follows at once.
		if (m_fNetworkFlashTime >= 0 && m_iTargetCode >= 0 && !incoming.SameLook(m_Current))
		{
			if (m_fFlashAt != m_fNetworkFlashTime) m_bThundered = false;
			m_FlashValues = incoming; m_fFlashAt = m_fNetworkFlashTime; m_iFlashCode = m_iNetworkCode;
			m_Current.m_fCurrentX = incoming.m_fCurrentX; m_Current.m_fCurrentZ = incoming.m_fCurrentZ;
			StartUpdates();
			return;
		}
		m_FlashValues = null;
		ApplyReplicated(incoming,m_iNetworkCode);
	}

	protected void ApplyReplicated(NS_SeaStateValues values, int code)
	{
		NS_SeaStateValues previous = new NS_SeaStateValues(); previous.CopyFrom(m_Current);
		int previousCode = m_iTargetCode;
		m_Current.CopyFrom(values); m_iTargetCode = code;
		if (WriteMaterials(m_Current)) return;
		m_Current.CopyFrom(previous); m_iTargetCode = previousCode;
		WriteMaterials(m_Current);
		Print("NS_SEA could not apply replicated materials; restored previous values",LogLevel.WARNING);
	}

	protected bool CheckMaterialBinding()
	{
		string reason;
		if (NS_OceanMaterialBinding.CanWrite(GetOwner().GetWorld(),m_rSimulationMaterial,m_rSurfaceMaterial,reason)) return true;
		SurfaceWarning(reason);
		return false;
	}

	protected bool LoadMaterials()
	{
		// Controllers follow the actual world assignment, including late-spawned fixtures.
		if (!m_bMaterialsLoaded)
		{
			ResourceName simulation, surface;
			if (NS_OceanMaterialBinding.GetWorldSource(GetOwner().GetWorld(), simulation, surface))
			{
				m_rSimulationMaterial = simulation;
				m_rSurfaceMaterial = surface;
			}
		}
		if (!CheckMaterialBinding()) return false;
		if (m_bMaterialsLoaded) return true;
		if (!m_Authored.Read(m_rSimulationMaterial,m_rSurfaceMaterial)) return MaterialError("invalid ocean material resources");
		m_Simulation = Material.GetOrLoadMaterial(m_rSimulationMaterial,0);
		if (!m_Simulation) return MaterialError("ocean simulation material did not load");
		m_rActiveSimulation = m_rSimulationMaterial;
		m_SimulationAuthored = m_Authored;
		m_Writer.Seed(m_Authored);
		m_bMaterialsLoaded = true;
		return true;
	}

	protected bool MaterialError(string reason)
	{
		Print("NS_SEA "+reason+"; leaving sea as authored",LogLevel.WARNING);
		return false;
	}

	protected bool WriteMaterials(NS_SeaStateValues values)
	{
		if (IsLiveMaterialTuning() || !LoadMaterials() || !values.Valid()) return false;
		string reason;
		if (!m_Authored.Compatible(values,reason,true)) return MaterialError(reason);
		if (!SelectSimulation(values)) return false;
		// Next frame, once for every write this frame, and never inside world load or a replication callback.
		if (!m_Shown.SameLook(values))
		{
			GetGame().GetCallqueue().Remove(RebuildOcean);
			GetGame().GetCallqueue().Call(RebuildOcean);
		}
		m_Shown.CopyFrom(values);
		bool complete = m_Writer.WriteSimulation(m_Simulation,values);
		NS_OceanMaterialBinding.RecordWindAngle(GetOwner().GetWorld(),m_rSimulationMaterial,m_Writer.GetWindAngle());
		return ApplySurface(values) && complete;
	}

	//! Retail builds read the waves only when they build the ocean.
	protected void RebuildOcean()
	{
		string reason;
		BaseWorld world = GetOwner().GetWorld();
		bool cleared;
		if (NS_OceanRebuild.Rebuild(world, m_rSurfaceMaterial, m_rActiveSimulation, cleared, reason))
		{
			m_LastBuilt.CopyFrom(m_Shown);
			m_fLastBuiltState = m_fShownState;
			m_rLastBuiltSimulation = m_rActiveSimulation;
			return;
		}

		// Materials are mutable even when the failed step used the same resource names.
		bool restored = WriteMaterials(m_LastBuilt);
		GetGame().GetCallqueue().Remove(RebuildOcean);
		if (cleared)
		{
			bool unused;
			string restoreReason;
			if (!NS_OceanRebuild.Rebuild(world, m_rSurfaceMaterial, m_rLastBuiltSimulation, unused, restoreReason, false))
			{
				restored = false;
				reason += "; ocean restoration failed: " + restoreReason;
			}
		}
		if (restored)
			m_fShownState = m_fLastBuiltState;
		PrintFormat("NS_SEA event=rebuild_skipped restored=%1 reason=%2", restored, reason, level: LogLevel.WARNING);
	}

	//! Grid size is fixed on a native material. Rebuild from an authored material with the requested grid.
	protected bool SelectSimulation(NS_SeaStateValues values)
	{
		if (m_SimulationAuthored.GetGridSize() == values.GetGridSize()) return true;
		ResourceName simulation = m_rSimulationMaterial;
		NS_SeaStateValues authored = m_Authored;
		if (authored.GetGridSize() != values.GetGridSize())
		{
			authored = null;
			foreach (NS_SeaStateTemplate entry : m_aTemplates)
			{
				if (!entry || !entry.ReadMaterialPresets() || entry.GetGridSize() != values.GetGridSize()) continue;
				simulation = entry.m_rSimulationPreset;
				authored = entry;
				break;
			}
		}
		if (!authored) return MaterialError("no simulation material for grid " + values.GetGridSize());
		Material material = Material.GetOrLoadMaterial(simulation,0);
		if (!material) return MaterialError("ocean simulation material did not load");
		// Restore before releasing a material so returning to its grid starts from known values.
		if (!m_Writer.WriteSimulation(m_Simulation,m_SimulationAuthored)) return false;
		m_Simulation = material;
		m_rActiveSimulation = simulation;
		m_SimulationAuthored = authored;
		m_Writer.SeedSimulation(authored);
		return true;
	}

	//! Dedicated servers write the surface too: its Shore* values shape every machine's near-shore water heights.
	protected bool ApplySurface(NS_SeaStateValues values)
	{
		if (!m_Surface) m_Surface = Material.GetMaterial(m_rSurfaceMaterial);
		if (!m_Surface)
		{
			if (!m_bSurfaceRetryQueued && m_iSurfaceAttempts++ < 10 && GetGame())
			{
				m_bSurfaceRetryQueued = true;
				GetGame().GetCallqueue().CallLater(RetrySurfaceSettings,1000,false);
			}
			else if (!m_bSurfaceRetryQueued) SurfaceWarning("ocean surface was not loaded");
			return m_bSurfaceRetryQueued;
		}
		bool complete = m_Writer.WriteSurface(m_Surface,values);
		if (m_Writer.WriteColor(m_Surface,values.m_ScatteringColor)) return complete;
		SurfaceWarning("could not write ocean scattering colour");
		return false;
	}

	protected void RetrySurfaceSettings()
	{
		m_bSurfaceRetryQueued = false;
		if (!IsLiveMaterialTuning() && CheckMaterialBinding() && !ApplySurface(m_Current))
			SurfaceWarning("could not apply delayed surface settings");
	}

	protected void RestoreMaterials()
	{
		if (!m_bMaterialsLoaded || !CheckMaterialBinding()) return;
		if (m_Simulation) m_Writer.WriteSimulation(m_Simulation,m_SimulationAuthored);
		if (!m_Surface) return;
		m_Writer.WriteSurface(m_Surface,m_Authored);
		m_Writer.RestoreColor(m_Surface,m_Authored.m_ScatteringColor);
	}

	protected void SurfaceWarning(string reason)
	{
		if (!m_bSurfaceWarningShown) Print("NS_SEA "+reason,LogLevel.WARNING);
		m_bSurfaceWarningShown = true;
	}
}
