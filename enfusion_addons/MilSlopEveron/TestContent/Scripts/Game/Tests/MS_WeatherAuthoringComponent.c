[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Weather authoring preview using Mil Slop's production resolver and transition controller. Edit configs in Resource Manager; stop and replay after saving.")]
class MS_WeatherAuthoringComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_WeatherAuthoringComponent : SCR_BaseGameModeComponent
{
	[Attribute("", UIWidgets.Object, "Fixed state previews one file. Transitions previews the same rules used by Mil Slop matchups.")]
	protected ref MS_MatchWeatherSpec m_Weather;
	[Attribute("12", UIWidgets.EditBox, "Hour at the beginning of each preview.", "0 23 1")]
	protected int m_iHour;
	[Attribute("0", UIWidgets.EditBox, "World-clock speed, independent of weather transition timing. Zero holds the lighting time.", "0 12 0.1")]
	protected float m_fTimeScale;
	[Attribute("5", UIWidgets.EditBox, "Seconds to inspect the initial condition before the live timeline starts.", "0 120 1")]
	protected int m_iWarmupSeconds;
	[Attribute("120", UIWidgets.EditBox, "Live preview duration. Every rule and transition must fit.", "1 7200 1")]
	protected int m_iMatchSeconds;
	[Attribute("1", UIWidgets.CheckBox, "Repeat the preview, including the initial condition, at the end of the live timeline.")]
	protected bool m_bRepeat;
	protected ref MS_MatchContext m_Context;
	protected MS_ScenarioWeatherComponent m_Controller;
	protected int m_iGeneration;
	protected ref DebugTextScreenSpace m_WeatherReadout;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!GetGame().InPlayMode()) return;
		GetGame().GetCallqueue().CallLater(ObserveWeather, 2000, true);
		if (Replication.IsServer()) GetGame().GetCallqueue().CallLater(BeginPreview, 1500, false);
	}

	protected void ObserveWeather()
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(GetOwner().GetWorld());
		if (!world) return;
		TimeAndWeatherManagerEntity manager = world.GetTimeAndWeatherManager();
		if (!manager) return;
		WeatherState current = manager.GetCurrentWeatherState();
		if (!current) return;
		BaseWeatherStateTransitionManager transitions = manager.GetTransitionManager();
		string nextName;
		if (transitions && transitions.GetNextState()) nextName = transitions.GetNextState().GetStateName();
		string side = "client";
		if (Replication.IsServer()) side = "authority";
		string reading = string.Format("state=%1 next=%2 rain=%3 rainOverride=%4 fog=%5 wind=%6 wetness=%7",
			current.GetStateName(), nextName, manager.GetRainIntensity(), manager.IsRainIntensityOverridden(),
			manager.GetFogAmount(), manager.GetWindSpeed(), manager.GetCurrentWetness());
		Print("MS_WEATHER_OBSERVED side=" + side + " " + reading);
		if (System.IsConsoleApp()) return;
		if (!m_WeatherReadout)
			m_WeatherReadout = DebugTextScreenSpace.Create(world, "", DebugTextFlags.FACE_CAMERA, 16, 48, 16, 0xFFFFFFFF, 0xB0000000);
		if (m_WeatherReadout) m_WeatherReadout.SetText(reading);
	}

	protected void BeginPreview()
	{
		string reason;
		m_Controller = MS_ScenarioWeatherComponent.Resolve(reason);
		if (!m_Controller || !MS_ScenarioWeatherComponent.ValidateSpec(m_Weather, m_iMatchSeconds, reason))
		{
			Fail(reason);
			return;
		}
		MS_MatchTimeSpec time = MS_MatchTimeSpec.CreateFixed(m_iHour, 0);
		time.m_bOverrideTimeScale = true;
		time.m_fTimeScale = m_fTimeScale;
		MS_ResolvedMatchEnvironment environment;
		if (!MS_MatchEnvironmentResolver.Resolve(null, MS_MatchEnvironmentSpec.Create(time, m_Weather), null, environment, reason))
		{
			Fail(reason);
			return;
		}
		m_Context = new MS_MatchContext();
		m_Context.m_iGeneration = ++m_iGeneration;
		m_Context.m_sWorldId = "weather-authoring";
		m_Context.m_Environment = environment;
		MS_ScenarioMatchEnvironment application = new MS_ScenarioMatchEnvironment();
		if (!application.ApplyMatchTime(m_Context, reason) || !application.ApplyMatchTimeScale(m_Context, reason)
			|| !application.ApplyMatchWeather(m_Context, reason) || !m_Controller.Apply(m_Context, reason))
		{
			Fail(reason);
			return;
		}
		PrintFormat("MS_WEATHER_PREVIEW event=initial generation=%1 holdSeconds=%2", m_iGeneration, m_iWarmupSeconds);
		GetGame().GetCallqueue().CallLater(StartTimeline, m_iWarmupSeconds * 1000, false);
	}

	protected void StartTimeline()
	{
		string reason;
		if (!m_Controller.Start(m_Context, reason)) { Fail(reason); return; }
		PrintFormat("MS_WEATHER_PREVIEW event=live generation=%1 duration=%2", m_iGeneration, m_iMatchSeconds);
		GetGame().GetCallqueue().CallLater(EndTimeline, m_iMatchSeconds * 1000, false);
	}

	protected void EndTimeline()
	{
		m_Controller.Stop(m_Context);
		PrintFormat("MS_WEATHER_PREVIEW event=ended generation=%1", m_iGeneration);
		if (m_bRepeat) BeginPreview();
	}

	protected void Fail(string reason)
	{
		Print("MS_WEATHER_PREVIEW event=failed reason=" + reason, LogLevel.ERROR);
		Cancel();
	}

	protected void Cancel()
	{
		if (m_Controller) m_Controller.Stop(m_Context);
		if (!GetGame()) return;
		GetGame().GetCallqueue().Remove(ObserveWeather);
		m_WeatherReadout = null;
		GetGame().GetCallqueue().Remove(BeginPreview);
		GetGame().GetCallqueue().Remove(StartTimeline);
		GetGame().GetCallqueue().Remove(EndTimeline);
	}

	override void OnDelete(IEntity owner)
	{
		Cancel();
		super.OnDelete(owner);
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		Cancel();
		super.OnGameModeEnd(data);
	}
}
