[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Fixed offshore camera for sea-state trials.")]
class NS_SeaStateTrialCameraComponentClass : ScriptComponentClass
{
}

class NS_SeaStateTrialCameraComponent : ScriptComponent
{
	protected static const float CAMERA_FOV_DEGREES = 50;
	protected static const float CAMERA_FAR_PLANE = 2000;

	protected NS_SeaStateComponent m_Sea;
	protected ref NS_TrialCamera m_Camera = new NS_TrialCamera();
	protected ref Material m_Surface;
	protected string m_sSurfaceParam;
	protected float m_fSurfaceValue;
	protected float m_fOriginalSurfaceValue;
	protected bool m_bSurfaceWritten;
	protected ref Material m_Simulation;
	protected string m_sSimParam;
	protected float m_fSimValue;
	protected float m_fOriginalSimValue;
	protected bool m_bSimulationWritten;
	protected int m_iPerfLastTick;
	protected int m_iPerfFrames;
	protected float m_fPerfSumMs;
	protected float m_fPerfMaxMs;
	protected int m_iStateIndex = -1;
	protected int m_iFirstCode;
	protected int m_iLastCode = 9;
	protected bool m_bUseAuthoredInitialCode;
	protected float m_fStateSeconds = 75;
	protected float m_fCameraHeight = 25;
	protected float m_fHour = 12;
	protected string m_sWeather = "Clear";
	protected float m_fStateStarted;
	protected float m_fOverridesAt = -1;
	protected bool m_bEnvironmentSet;
	protected bool m_bFinished;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!NS_TrialUtils.Begin(this, owner, true))
			return;

		NS_TestSettings settings = NS_TestSettings.Get();
		bool hasFirstCode = settings.m_iSeaFirst >= 0;
		if (hasFirstCode)
			m_iFirstCode = Math.ClampInt(settings.m_iSeaFirst, 0, 9);
		bool hasLastCode = settings.m_iSeaLast >= 0;
		if (hasLastCode)
			m_iLastCode = Math.ClampInt(settings.m_iSeaLast, m_iFirstCode, 9);
		m_bUseAuthoredInitialCode = !hasFirstCode && !hasLastCode;
		m_fStateSeconds = 45 + Math.Clamp(settings.m_fSeaSampleSeconds, 30, 1200);
		if (settings.m_bSeaPeriodSweep)
			m_fStateSeconds = 60;
		else if (settings.m_bSeaQuickHeight || settings.m_bSeaVisualOnly)
			m_fStateSeconds = 20;
		m_fCameraHeight = Math.Clamp(settings.m_fSeaCameraHeight, 2, 100);
		m_fHour = Math.Clamp(settings.m_fSeaHour, 0, 23.99);
		m_sWeather = settings.m_sSeaWeather;
		m_sSurfaceParam = settings.m_sSeaSurfaceParam;
		m_fSurfaceValue = settings.m_fSeaSurfaceValue;
		m_sSimParam = settings.m_sSeaSimParam;
		m_fSimValue = settings.m_fSeaSimValue;
		if (m_sSimParam == "OceanGridSize")
		{
			Print("NS_TRIAL event=error reason=grid_requires_offline_material_edit", LogLevel.ERROR);
			m_bFinished = true;
			return;
		}
	}

	override void OnDelete(IEntity owner)
	{
		m_Camera.Release();
		if (m_Surface && m_bSurfaceWritten)
			m_Surface.SetParam(m_sSurfaceParam, m_fOriginalSurfaceValue);
		m_Surface = null;
		if (m_Simulation && m_bSimulationWritten)
			m_Simulation.SetParam(m_sSimParam, m_fOriginalSimValue);
		m_Simulation = null;
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished)
			return;

		float now = owner.GetWorld().GetWorldTime() / 1000;
		if (!m_bEnvironmentSet)
			FixEnvironment(owner);
		if (!m_bEnvironmentSet || m_bFinished)
			return;
		if (!System.IsConsoleApp())
		{
			EnsureCamera(owner);
			// Do not spend the measured hold waiting for the local player to spawn.
			if (!m_Camera.Exists())
				return;
		}
		DriveSea(owner, now);
	}

	protected void FixEnvironment(IEntity owner)
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
		if (!world)
			return;
		TimeAndWeatherManagerEntity weather = world.GetTimeAndWeatherManager();
		if (!weather)
			return;

		weather.SetTimeOfTheDay(m_fHour, true);
		weather.SetIsDayAutoAdvanced(false);
		weather.SetWindSpeedOverride(true, 7.687);
		weather.SetWindDirectionOverride(true, 140);

		string stateId;
		array<ref WeatherState> states = {};
		weather.GetWeatherStatesList(states);
		foreach (WeatherState state : states)
		{
			if (state && state.GetStateName() == m_sWeather)
			{
				stateId = m_sWeather;
				break;
			}
		}
		if (stateId == "")
		{
			Print("NS_TRIAL event=error reason=weather_not_found requested=" + m_sWeather, LogLevel.ERROR);
			m_bFinished = true;
			return;
		}
		weather.ForceWeatherTo(false, stateId, 0, 0.001);

		ResourceName simulation, surface;
		if ((m_sSurfaceParam != "" || m_sSimParam != "") && !NS_OceanMaterialBinding.GetWorldSource(owner.GetWorld(), simulation, surface))
		{
			Print("NS_TRIAL event=error reason=unverified_material_experiment", LogLevel.ERROR);
			m_bFinished = true;
			return;
		}
		if (m_sSurfaceParam != "")
		{
			m_Surface = Material.GetMaterial(surface);
			if (!ReadAuthoredFloat(surface, m_sSurfaceParam, m_fOriginalSurfaceValue) || !m_Surface || m_Surface.GetParamIndex(m_sSurfaceParam) < 0 || !m_Surface.SetParam(m_sSurfaceParam, m_fSurfaceValue))
			{
				Print(string.Format("NS_TRIAL_SURFACE param=%1 value=%2 applied=0", m_sSurfaceParam, m_fSurfaceValue), LogLevel.ERROR);
				m_bFinished = true;
				return;
			}
			m_bSurfaceWritten = true;
			Print(string.Format("NS_TRIAL_SURFACE param=%1 value=%2 applied=1", m_sSurfaceParam, m_fSurfaceValue), LogLevel.DEBUG);
		}

		if (m_sSimParam != "")
		{
			m_Simulation = Material.GetMaterial(simulation);
			if (!ReadAuthoredFloat(simulation, m_sSimParam, m_fOriginalSimValue) || !m_Simulation || !ApplySimulationOverrides())
			{
				Print(string.Format("NS_TRIAL_SIM param=%1 value=%2 applied=0", m_sSimParam, m_fSimValue), LogLevel.ERROR);
				m_bFinished = true;
				return;
			}
		}

		m_bEnvironmentSet = true;
		Print(string.Format("NS_TRIAL_ENV hour=%1 auto_time=0 weather=%2 weather_wind=7.687 direction=140", m_fHour, stateId), LogLevel.DEBUG);
	}

	protected bool ReadAuthoredFloat(ResourceName materialName, string param, out float value)
	{
		Resource resource = Resource.Load(materialName);
		if (!resource || !resource.IsValid())
			return false;
		BaseContainer source = resource.GetResource().ToBaseContainer();
		return source && source.Get(param, value);
	}

	protected bool ApplySimulationOverrides()
	{
		if (!m_Simulation)
			return true;
		bool applied = m_Simulation.GetParamIndex(m_sSimParam) >= 0 && m_Simulation.SetParam(m_sSimParam, m_fSimValue);
		Print(string.Format("NS_TRIAL_SIM param=%1 value=%2 applied=%3", m_sSimParam, m_fSimValue, applied), LogLevel.NORMAL);
		if (applied)
			m_bSimulationWritten = true;
		return applied;
	}

	protected void AccumulateFrame()
	{
		int tick = System.GetTickCount();
		if (m_iPerfLastTick > 0)
		{
			float ms = tick - m_iPerfLastTick;
			m_iPerfFrames++;
			m_fPerfSumMs += ms;
			if (ms > m_fPerfMaxMs)
				m_fPerfMaxMs = ms;
		}
		m_iPerfLastTick = tick;
	}

	protected void ReportFrames(int code)
	{
		if (m_iPerfFrames > 0)
		{
			float avg = m_fPerfSumMs / m_iPerfFrames;
			Print(string.Format("NS_TRIAL_PERF state=%1 frames=%2 avg_ms=%3 max_ms=%4 fps=%5", code, m_iPerfFrames, avg, m_fPerfMaxMs, 1000 / avg), LogLevel.NORMAL);
		}
		m_iPerfLastTick = 0;
		m_iPerfFrames = 0;
		m_fPerfSumMs = 0;
		m_fPerfMaxMs = 0;
	}

	protected void DriveSea(IEntity owner, float now)
	{
		if (!m_Sea)
		{
			IEntity controller = owner.GetWorld().FindEntityByName("NS_SeaStateController");
			if (controller)
				m_Sea = NS_SeaStateComponent.Cast(controller.FindComponent(NS_SeaStateComponent));
		}
		if (!m_Sea)
			return;

		if (m_iStateIndex < 0)
		{
			if (m_bUseAuthoredInitialCode)
			{
				int initialCode = m_Sea.GetTargetSeaState();
				if (initialCode < 0)
					return;
				m_iFirstCode = Math.ClampInt(initialCode, 0, 9);
				m_iLastCode = m_iFirstCode;
			}
			Print(string.Format("NS_TRIAL event=config first=%1 last=%2 hold_seconds=%3 camera_height=%4", m_iFirstCode, m_iLastCode, m_fStateSeconds, m_fCameraHeight), LogLevel.NORMAL);
			BeginState(m_iFirstCode, now);
			return;
		}
		if (m_fOverridesAt >= 0 && now >= m_fOverridesAt)
		{
			m_fOverridesAt = -1;
			if (m_sSurfaceParam != "" && m_Surface && !m_Surface.SetParam(m_sSurfaceParam, m_fSurfaceValue))
			{
				Print(string.Format("NS_TRIAL_SURFACE param=%1 value=%2 applied=0", m_sSurfaceParam, m_fSurfaceValue), LogLevel.ERROR);
				m_bFinished = true;
				return;
			}
			if (!ApplySimulationOverrides())
			{
				m_bFinished = true;
				return;
			}
		}
		// Skip the first 5 s of each state so the sim rebuild is not counted.
		if (now - m_fStateStarted >= 5)
			AccumulateFrame();
		if (now - m_fStateStarted >= m_fStateSeconds)
		{
			ReportFrames(m_iStateIndex);
			if (m_iStateIndex < m_iLastCode)
				BeginState(m_iStateIndex + 1, now);
			else
			{
				Print("NS_TRIAL event=finished", LogLevel.NORMAL);
				m_bFinished = true;
			}
		}
	}

	protected void BeginState(int code, float now)
	{
		if (!m_Sea.SetSeaState(code, 0))
		{
			Print(string.Format("NS_TRIAL state=%1 applied=0", code), LogLevel.ERROR);
			m_bFinished = true;
			return;
		}
		// The state's flash writes its materials 1.5 s after the request, replacing the trial's overrides.
		m_fOverridesAt = now + 2;
		m_iStateIndex = code;
		m_fStateStarted = now;
		NS_WaveProbeComponent probe = NS_WaveProbeComponent.Cast(m_Sea.GetOwner().FindComponent(NS_WaveProbeComponent));
		if (probe)
			probe.RestartHeldState(code);
		Print(string.Format("NS_TRIAL state=%1 applied=1 hold_seconds=%2", code, m_fStateSeconds), LogLevel.NORMAL);
	}

	protected void EnsureCamera(IEntity owner)
	{
		if (m_Camera.Exists())
			return;
		ArmaReforgerScripted game = GetGame();
		if (!game || !game.GetPlayerManager())
			return;
		SCR_PlayerController player = SCR_PlayerController.Cast(game.GetPlayerManager().GetPlayerController(1));
		// A normal player spawn must finish before replacing the view in Workbench Play.
		if (!player || !ChimeraCharacter.Cast(player.GetControlledEntity()) || !m_Camera.Show(owner.GetWorld(), CAMERA_FAR_PLANE))
			return;
		MoveCamera();
		Print(string.Format("NS_TRIAL_CAMERA ready=1 position=%1 fov=%2", m_Camera.GetOrigin(), CAMERA_FOV_DEGREES), LogLevel.DEBUG);
	}

	//! Places the camera at one station above the owner, aimed west at the sea.
	protected void MoveCamera()
	{
		vector position = GetOwner().GetOrigin();
		BaseWorld world = GetOwner().GetWorld();
		position[1] = world.GetOceanBaseHeight() + m_fCameraHeight;
		m_Camera.Aim(position, position + Vector(-200, -m_fCameraHeight, 0), CAMERA_FOV_DEGREES);
	}
}
