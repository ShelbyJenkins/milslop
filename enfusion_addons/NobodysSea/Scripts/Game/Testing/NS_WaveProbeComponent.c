[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Measures significant wave height at one fixed offshore station during held WMO sea states. Test worlds only.")]
class NS_WaveProbeComponentClass : ScriptComponentClass
{
}

//! Authority-side ocean height logger. Its station is captured at startup, so an
//! entity moved later cannot turn a time series into a spatial transect.
class NS_WaveProbeComponent : ScriptComponent
{
	[Attribute("NS_SeaStateController", UIWidgets.EditBox, "Name of the trial entity with NS_SeaStateComponent. Ignored when this component shares its owner.")]
	protected string m_sControllerName;
	[Attribute("", UIWidgets.EditBox, "Optional buoyant measurement body's entity name. Its vertical motion is recorded beside direct water height.")]
	protected string m_sBuoyName;

	[Attribute("30", UIWidgets.EditBox, "Seconds after a code change before water samples count. At least 30 seconds are always used.")]
	protected float m_fSettleSeconds;

	[Attribute("30", UIWidgets.EditBox, "Seconds of water samples before each Hs report. At least 30 seconds are always used.")]
	protected float m_fReportSeconds;

	[Attribute("0.1", UIWidgets.EditBox, "Seconds between water samples (0.1 gives approximately 10 Hz).")]
	protected float m_fSampleInterval;

	protected static const float WATER_PROBE_DEPTH = 10;

	protected NS_SeaStateComponent m_Controller;
	protected IEntity m_Buoy;
	protected BaseWeatherManagerEntity m_Weather;
	protected vector m_vStation;
	protected int m_iObservedCode = -1;
	protected float m_fCodeStart;
	protected float m_fNextSample;
	protected float m_fNextReport;
	protected ref NS_RunningHs m_WaterStats = new NS_RunningHs();
	protected float m_fMinimum;
	protected float m_fMaximum;
	protected float m_fFirstSample;
	protected float m_fOceanWindAtSample;
	protected float m_fWeatherWindMean;
	protected float m_fWeatherDirectionAtSample;
	protected bool m_bWeatherOverrideAtSample;
	protected int m_iWeatherSamples;
	protected bool m_bMissingControllerLogged;
	protected bool m_bMissingWaterLogged;
	protected bool m_bQuickHeight;
	protected bool m_bPeriodSweep;
	protected string m_sSeriesDirectory;
	protected ref array<float> m_aSampleTimes = {};
	protected ref array<float> m_aSampleHeights = {};
	protected ref array<float> m_aBuoyTimes = {};
	protected ref array<float> m_aBuoyHeights = {};
	protected ref array<float> m_aBuoyWaterHeights = {};
	protected ref array<float> m_aBuoyDrifts = {};
	protected ref NS_RunningHs m_BuoyStats = new NS_RunningHs();
	protected ref NS_RunningHs m_BuoyWaterStats = new NS_RunningHs();
	protected float m_fBuoyMaxDrift;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!NS_TrialUtils.Begin(this, owner, true))
			return;

		NS_TestSettings settings = NS_TestSettings.Get();
		string runId;
		if (settings.m_eSuite == NS_ETestSuite.SeaState)
		{
			m_fReportSeconds = Math.Clamp(settings.m_fSeaSampleSeconds, 30, 1200);
			m_bQuickHeight = settings.m_bSeaQuickHeight;
			m_bPeriodSweep = settings.m_bSeaPeriodSweep;
			runId = settings.m_sRunId;
		}
		if (runId != "")
		{
			FileIO.MakeDirectory("$profile:NobodysSea");
			FileIO.MakeDirectory("$profile:NobodysSea/SeaStateTrial");
			m_sSeriesDirectory = "$profile:NobodysSea/SeaStateTrial/" + runId;
			FileIO.MakeDirectory(m_sSeriesDirectory);
		}

		m_vStation = owner.GetOrigin();
		Print(string.Format("NS_WAVE event=station position=%1 settle_s=%2 report_s=%3", m_vStation, SettleSeconds(), ReportSeconds()), LogLevel.DEBUG);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!FindController(owner))
			return;

		int code = m_Controller.GetTargetSeaState();
		if (code < 0)
			return;

		float now = owner.GetWorld().GetWorldTime() / 1000;
		if (code != m_iObservedCode)
			ChangeCode(code, now);
		if (now < m_fNextSample)
			return;

		TakeSample(now);
		m_fNextSample = now + SampleInterval();
		if (now >= m_fNextReport)
		{
			LogEstimate("hs", now);
			m_fNextReport = now + ReportSeconds();
		}
	}

	protected bool FindController(IEntity owner)
	{
		if (m_Controller)
			return true;

		m_Controller = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
		if (!m_Controller)
		{
			IEntity controllerEntity = owner.GetWorld().FindEntityByName(m_sControllerName);
			if (controllerEntity)
				m_Controller = NS_SeaStateComponent.Cast(controllerEntity.FindComponent(NS_SeaStateComponent));
		}

		if (!m_Controller && !m_bMissingControllerLogged)
		{
			Print("NS_WAVE event=error reason=controller_missing", LogLevel.ERROR);
			m_bMissingControllerLogged = true;
		}
		return m_Controller != null;
	}

	// The first requested code can equal the controller's startup code. Reset
	// explicitly once the camera is ready so both use the same measurement hold.
	void RestartHeldState(int code)
	{
		// The camera can request the first code before this probe's own frame
		// has located the controller.
		if (!FindController(GetOwner()))
			return;
		ChangeCode(code, GetOwner().GetWorld().GetWorldTime() / 1000);
	}

	protected void ChangeCode(int code, float now)
	{
		if (m_iObservedCode >= 0 && m_WaterStats.Count() > 1)
			LogEstimate("final", now);

		m_iObservedCode = code;
		m_fCodeStart = now;
		m_fNextSample = now + SettleSeconds();
		m_fNextReport = m_fNextSample + ReportSeconds();
		ResetSamples();
		Print(string.Format("NS_WAVE event=code_start code=%1 ocean_wind=%2 station=%3", code, m_Controller.GetCurrentOceanWindSpeed(), m_vStation), LogLevel.DEBUG);
	}

	protected void ResetSamples()
	{
		m_WaterStats.Reset();
		m_fMinimum = float.MAX;
		m_fMaximum = -float.MAX;
		m_fFirstSample = -1;
		m_fOceanWindAtSample = 0;
		m_fWeatherWindMean = 0;
		m_fWeatherDirectionAtSample = 0;
		m_bWeatherOverrideAtSample = false;
		m_iWeatherSamples = 0;
		m_bMissingWaterLogged = false;
		m_aSampleTimes.Clear();
		m_aSampleHeights.Clear();
		m_aBuoyTimes.Clear();
		m_aBuoyHeights.Clear();
		m_aBuoyWaterHeights.Clear();
		m_aBuoyDrifts.Clear();
		m_BuoyStats.Reset();
		m_BuoyWaterStats.Reset();
		m_fBuoyMaxDrift = 0;
	}

	protected void TakeSample(float now)
	{
		float height;
		if (!SampleWaterHeight(GetOwner().GetWorld(), m_vStation[0], m_vStation[1], m_vStation[2], height))
		{
			if (!m_bMissingWaterLogged)
			{
				Print(string.Format("NS_WAVE event=error reason=no_water station=%1", m_vStation), LogLevel.ERROR);
				m_bMissingWaterLogged = true;
			}
			return;
		}

		if (m_WaterStats.Count() == 0)
			m_fFirstSample = now;
		// Only the screenshot runner enables raw capture. Buffer up to the
		// 20-minute window, then write once per report rather than per frame.
		if (m_sSeriesDirectory != "" && m_aSampleTimes.Count() < 13000)
		{
			m_aSampleTimes.Insert(now);
			m_aSampleHeights.Insert(height);
		}
		m_WaterStats.Add(height);
		m_fMinimum = Math.Min(m_fMinimum, height);
		m_fMaximum = Math.Max(m_fMaximum, height);
		TakeBuoySample(now);
		m_fOceanWindAtSample = m_Controller.GetCurrentOceanWindSpeed();
		if (!m_Weather)
			m_Weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(GetOwner().GetWorld()));
		if (m_Weather)
		{
			m_iWeatherSamples++;
			m_fWeatherWindMean += (m_Weather.GetWindSpeed() - m_fWeatherWindMean) / m_iWeatherSamples;
			m_fWeatherDirectionAtSample = m_Weather.GetWindDirection();
			m_bWeatherOverrideAtSample = m_Weather.IsWindSpeedOverridden();
		}
	}

	protected void TakeBuoySample(float now)
	{
		if (m_sBuoyName == "")
			return;
		if (!m_Buoy || m_Buoy.IsDeleted())
			m_Buoy = GetOwner().GetWorld().FindEntityByName(m_sBuoyName);
		if (!m_Buoy)
			return;
		vector position = m_Buoy.GetOrigin();
		float localWater;
		if (!SampleWaterHeight(GetOwner().GetWorld(), position[0], position[1], position[2], localWater))
			return;
		float dx = position[0] - m_vStation[0];
		float dz = position[2] - m_vStation[2];
		float drift = Math.Sqrt(dx * dx + dz * dz);
		m_fBuoyMaxDrift = Math.Max(m_fBuoyMaxDrift, drift);
		m_BuoyStats.Add(position[1]);
		m_BuoyWaterStats.Add(localWater);
		if (m_sSeriesDirectory != "" && m_aBuoyTimes.Count() < 13000)
		{
			m_aBuoyTimes.Insert(now);
			m_aBuoyHeights.Insert(position[1]);
			m_aBuoyWaterHeights.Insert(localWater);
			m_aBuoyDrifts.Insert(drift);
		}
	}

	protected void LogEstimate(string eventName, float now)
	{
		if (m_WaterStats.Count() < 2)
		{
			Print(string.Format("NS_WAVE event=error phase=%1 code=%2 reason=insufficient_water_samples count=%3", eventName, m_iObservedCode, m_WaterStats.Count()), LogLevel.ERROR);
			return;
		}

		string message = string.Format("NS_WAVE event=%1 code=%2 station=%3 hs_m=%4 samples=%5 sampled_s=%6 held_s=%7", eventName, m_iObservedCode, m_vStation, m_WaterStats.Hs(), m_WaterStats.Count(), now - m_fFirstSample, now - m_fCodeStart);
		message += string.Format(" mean_m=%1 min_m=%2 max_m=%3 ocean_wind=%4", m_WaterStats.Mean(), m_fMinimum, m_fMaximum, m_fOceanWindAtSample);
		if (m_iWeatherSamples > 0)
			message += string.Format(" weather_wind_mean_mps=%1 weather_direction_deg=%2 weather_override=%3", m_fWeatherWindMean, m_fWeatherDirectionAtSample, m_bWeatherOverrideAtSample);
		else
			message += " weather=unavailable";
		Print(message, LogLevel.NORMAL);
		LogBuoyEstimate(eventName);
		if (eventName == "hs" && m_sSeriesDirectory != "")
			WriteSeries();
	}

	protected void LogBuoyEstimate(string eventName)
	{
		if (m_sBuoyName == "")
			return;
		if (m_BuoyStats.Count() < 2)
		{
			Print(string.Format("NS_BUOY event=error code=%1 reason=insufficient_samples count=%2", m_iObservedCode, m_BuoyStats.Count()), LogLevel.ERROR);
			return;
		}
		Print(string.Format("NS_BUOY event=%1 code=%2 buoy_hs_m=%3 local_water_hs_m=%4 samples=%5 max_drift_m=%6", eventName, m_iObservedCode, m_BuoyStats.Hs(), m_BuoyWaterStats.Hs(), m_BuoyStats.Count(), m_fBuoyMaxDrift), LogLevel.NORMAL);
		if (eventName == "hs" && m_sSeriesDirectory != "")
			WriteBuoySeries();
	}

	protected void WriteBuoySeries()
	{
		string path = m_sSeriesDirectory + "/buoy_" + m_iObservedCode.ToString() + ".csv";
		FileHandle csv = FileIO.OpenFile(path, FileMode.WRITE);
		if (!csv)
		{
			Print("NS_BUOY event=error reason=series_open_failed path=" + path, LogLevel.ERROR);
			return;
		}
		csv.WriteLine("time_s,height_m,water_m,drift_m");
		for (int index = 0; index < m_aBuoyTimes.Count(); index++)
			csv.WriteLine(m_aBuoyTimes[index].ToString(-1, 9) + "," + m_aBuoyHeights[index].ToString(-1, 9) + "," + m_aBuoyWaterHeights[index].ToString(-1, 9) + "," + m_aBuoyDrifts[index].ToString(-1, 9));
		csv.Close();
		Print(string.Format("NS_BUOY event=series code=%1 path=%2 samples=%3", m_iObservedCode, path, m_aBuoyTimes.Count()), LogLevel.NORMAL);
	}

	protected void WriteSeries()
	{
		string path = m_sSeriesDirectory + "/waves_" + m_iObservedCode.ToString() + ".csv";
		FileHandle csv = FileIO.OpenFile(path, FileMode.WRITE);
		if (!csv)
		{
			Print("NS_WAVE event=error reason=series_open_failed path=" + path, LogLevel.ERROR);
			return;
		}
		csv.WriteLine("time_s,height_m");
		for (int index = 0; index < m_aSampleTimes.Count(); index++)
			csv.WriteLine(m_aSampleTimes[index].ToString(-1, 9) + "," + m_aSampleHeights[index].ToString(-1, 9));
		csv.Close();
		Print(string.Format("NS_WAVE event=series code=%1 path=%2 samples=%3", m_iObservedCode, path, m_aSampleTimes.Count()), LogLevel.NORMAL);
	}

	protected float SettleSeconds()
	{
		if (m_bPeriodSweep)
			return 5;
		// Two seconds after the state's flash, which shows it 1.5 s after the request.
		if (m_bQuickHeight)
			return 3.5;
		return Math.Max(30, m_fSettleSeconds);
	}

	protected float ReportSeconds()
	{
		if (m_bPeriodSweep)
			return 50;
		if (m_bQuickHeight)
			return 15;
		return Math.Max(30, m_fReportSeconds);
	}
	protected float SampleInterval() { return Math.Max(0.05, m_fSampleInterval); }

	//! Queries the native water surface from below, falling back to the animated
	//! ocean height when the world reports ocean water.
	protected static bool SampleWaterHeight(BaseWorld world, float x, float referenceY, float z, out float height)
	{
		vector probe = Vector(x, Math.Min(world.GetOceanBaseHeight(), referenceY) - WATER_PROBE_DEPTH, z);
		vector surface;
		EWaterSurfaceType surfaceType;
		vector waterTransform[4];
		vector extents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, waterTransform, extents))
		{
			height = surface[1];
			return true;
		}
		if (world.IsOcean())
		{
			height = world.GetOceanHeight(x, z);
			return true;
		}
		return false;
	}
}
