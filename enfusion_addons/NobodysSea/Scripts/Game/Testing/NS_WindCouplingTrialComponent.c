[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Checks wind-sea/current coupling and replication on a dedicated server")]
class NS_WindCouplingTrialComponentClass : ScriptComponentClass
{
}

class NS_WindCouplingTrialComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Hold the template sea with the weather link off; current still follows global wind.")]
	protected bool m_bCurrentOnly;

	// A wind change reaches a client's sea at its flash: up to a second for the wind to hold still, then the
	// flash's 1.5 s lead.
	protected static const float PHASE_SECONDS = 4;
	protected static const float CLIENT_SETTLE_SECONDS = 3;
	protected static const float WAVE_SETTLE_SECONDS = 60;
	protected static const float WAVE_SAMPLE_SECONDS = 60;
	protected static const float WAVE_SAMPLE_INTERVAL = 0.1;

	[RplProp()]
	protected int m_iNetworkPhase = -1;
	[RplProp()]
	protected int m_iNetworkRevision;

	protected NS_SeaStateComponent m_Sea;
	protected BaseWeatherManagerEntity m_Weather;
	protected ref NS_TrialWeather m_WindOverride = new NS_TrialWeather();
	protected bool m_bServerReadyLogged;
	protected bool m_bDone;
	protected bool m_bClientFirstPassed;
	protected bool m_bClientSecondPassed;
	protected bool m_bClientThirdPassed;
	protected bool m_bClientFourthPassed;
	protected float m_fPhaseStart;
	protected float m_fClientPhaseStart;
	protected int m_iClientObservedPhase = -2;
	protected bool m_bCapture;
	protected bool m_bMeasureWaves;
	protected bool m_bShot0Requested;
	protected bool m_bShot1Requested;
	protected float m_fNextShotAttempt;
	protected ref NS_TrialCamera m_Camera = new NS_TrialCamera();
	protected string m_sShotDirectory;
	protected string m_sShot0;
	protected string m_sShot1;
	protected float m_fNextWaveSample;
	protected ref NS_RunningHs m_Waves = new NS_RunningHs();

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!NS_TrialUtils.Begin(this, owner, false))
			return;
		m_bCapture = Replication.IsClient() && NS_TestSettings.Get().m_bCouplingCapture;
		m_bMeasureWaves = NS_TestSettings.Get().m_bCouplingMeasureWaves;
		Print(string.Format("NS_COUPLING event=world_ready client=%1", Replication.IsClient()), LogLevel.DEBUG);
	}

	override void OnDelete(IEntity owner)
	{
		m_Camera.Release();
		RestoreWeather();
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bDone)
			return;
		if (!m_Sea)
			m_Sea = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
		if (!m_Sea)
		{
			Fail("sea_component_missing");
			return;
		}
		if (Replication.IsClient())
		{
			if (m_bCapture)
				EnsureCamera(owner);
			ObserveClient(owner);
		}
		else
			DriveServer(owner);
	}

	protected void DriveServer(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_iNetworkPhase < 0)
		{
			if (m_Sea.GetTargetSeaState() < 0)
				return;
			if (!m_bServerReadyLogged)
			{
				m_bServerReadyLogged = true;
				Print("NS_COUPLING event=server_ready", LogLevel.NORMAL);
			}
			if (!NS_TrialUtils.FirstPlayer())
				return;
			m_Weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(owner.GetWorld()));
			if (!m_Weather)
			{
				Fail("weather_manager_missing");
				return;
			}
			m_WindOverride.Capture(m_Weather);
			if (!StartPhase(0, 0, 90, now))
				return;
			Print(string.Format("NS_COUPLING event=start selected_code=%1 previous_speed=%2 previous_direction=%3", m_Sea.GetTargetSeaState(), m_WindOverride.GetPreviousSpeed(), m_WindOverride.GetPreviousDirection()), LogLevel.DEBUG);
			return;
		}

		float phaseSeconds = PHASE_SECONDS;
		if (m_bMeasureWaves && m_iNetworkPhase == 2)
		{
			phaseSeconds = WAVE_SETTLE_SECONDS + WAVE_SAMPLE_SECONDS;
			SampleWave(owner, now);
		}
		if (now - m_fPhaseStart < phaseSeconds)
			return;
		if (m_iNetworkPhase == 0)
		{
			if (!CheckSea("server", 0))
				return;
			StartPhase(1, 6, 90, now);
			return;
		}
		if (m_iNetworkPhase == 1)
		{
			if (!CheckSea("server", 1))
				return;
			StartPhase(2, 12, 180, now);
			return;
		}
		if (m_iNetworkPhase == 2)
		{
			if (!CheckSea("server", 2))
				return;
			if (m_bMeasureWaves && !CheckWaveHeight())
				return;
			StartPhase(3, 100, 270, now);
			return;
		}
		if (m_iNetworkPhase == 3)
		{
			if (!CheckSea("server", 3))
				return;
			RestoreWeather();
			m_iNetworkPhase = 4;
			m_iNetworkRevision++;
			Replication.BumpMe();
			Print("NS_COUPLING event=complete", LogLevel.NORMAL);
			m_bDone = true;
		}
	}

	protected bool StartPhase(int phase, float windSpeed, float windAngle, float now)
	{
		if (!m_WindOverride.Apply(windSpeed, windAngle))
		{
			Fail("weather_override_rejected");
			return false;
		}
		m_iNetworkPhase = phase;
		m_iNetworkRevision++;
		m_fPhaseStart = now;
		Replication.BumpMe();
		Print(string.Format("NS_COUPLING event=phase_start phase=%1 weather_speed=%2 weather_direction=%3", phase, m_Weather.GetWindSpeed(), m_Weather.GetWindDirection()), LogLevel.DEBUG);
		return true;
	}

	protected void ObserveClient(IEntity owner)
	{
		if (m_iNetworkPhase < 0)
			return;
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_iClientObservedPhase != m_iNetworkPhase)
		{
			m_iClientObservedPhase = m_iNetworkPhase;
			m_fClientPhaseStart = now;
			Print(string.Format("NS_COUPLING_CLIENT event=phase phase=%1 revision=%2", m_iNetworkPhase, m_iNetworkRevision), LogLevel.DEBUG);
		}
		if (m_iNetworkPhase == 0 && !m_bClientFirstPassed && now - m_fClientPhaseStart >= CLIENT_SETTLE_SECONDS)
			m_bClientFirstPassed = CheckSea("client", 0);
		if (m_iNetworkPhase == 1 && !m_bClientSecondPassed && now - m_fClientPhaseStart >= CLIENT_SETTLE_SECONDS)
			m_bClientSecondPassed = CheckSea("client", 1);
		if (m_iNetworkPhase == 2 && !m_bClientThirdPassed && now - m_fClientPhaseStart >= CLIENT_SETTLE_SECONDS)
			m_bClientThirdPassed = CheckSea("client", 2);
		if (m_iNetworkPhase == 3 && !m_bClientFourthPassed && now - m_fClientPhaseStart >= CLIENT_SETTLE_SECONDS)
			m_bClientFourthPassed = CheckSea("client", 3);
		if (m_bCapture && now >= m_fNextShotAttempt && !m_Sea.IsFlashShowing())
		{
			if (m_iNetworkPhase == 0 && m_bClientFirstPassed && !m_bShot0Requested)
				RequestShot(0, now);
			float highShotAge = CLIENT_SETTLE_SECONDS;
			if (m_bMeasureWaves)
				highShotAge = 70;
			if (m_iNetworkPhase == 2 && m_bClientThirdPassed && !m_bShot1Requested && now - m_fClientPhaseStart >= highShotAge)
				RequestShot(1, now);
		}
		if (m_iNetworkPhase != 4)
			return;
		if (!m_bClientFirstPassed || !m_bClientSecondPassed || !m_bClientThirdPassed || !m_bClientFourthPassed)
		{
			Fail("client_missed_or_rejected_phase");
			return;
		}
		if (m_bCapture)
		{
			bool shot0Exists = m_sShot0 != "" && FileIO.FileExists(m_sShot0);
			bool shot1Exists = m_sShot1 != "" && FileIO.FileExists(m_sShot1);
			if ((!shot0Exists || !shot1Exists) && now - m_fClientPhaseStart < 2)
				return;
			Print(string.Format("NS_COUPLING_CLIENT event=shot_result first=%1 second=%2 directory=%3", shot0Exists, shot1Exists, m_sShotDirectory), LogLevel.NORMAL);
		}
		Print("NS_COUPLING_CLIENT event=complete", LogLevel.NORMAL);
		m_bDone = true;
	}

	protected void EnsureCamera(IEntity owner)
	{
		bool existed = m_Camera.Exists();
		if (!m_Camera.Show(owner.GetWorld(), 2000) || existed)
			return;
		vector position = Vector(1930, 12, 6900);
		vector aim = Vector(1730, 1, 6900);
		m_Camera.Aim(position, aim, 50);
		FileIO.MakeDirectory("$profile:NobodysSea");
		FileIO.MakeDirectory("$profile:NobodysSea/WindCouplingTrial");
		m_sShotDirectory = "$profile:NobodysSea/WindCouplingTrial/run-" + System.GetUnixTime().ToString();
		FileIO.MakeDirectory(m_sShotDirectory);
		Print(string.Format("NS_COUPLING_CLIENT event=camera position=%1 aim=%2 directory=%3", position, aim, m_sShotDirectory), LogLevel.DEBUG);
	}

	protected void RequestShot(int phase, float now)
	{
		if (!m_Camera.Exists() || m_sShotDirectory == "")
			return;
		string stem = m_sShotDirectory + "/phase_" + phase.ToString();
		bool requested = System.MakeScreenshot(stem);
		m_fNextShotAttempt = now + 0.5;
		if (!requested)
			return;
		if (phase == 0)
		{
			m_bShot0Requested = true;
			m_sShot0 = stem + ".bmp";
		}
		else
		{
			m_bShot1Requested = true;
			m_sShot1 = stem + ".bmp";
		}
		Print(string.Format("NS_COUPLING_CLIENT event=shot_requested phase=%1 path=%2", phase, stem + ".bmp"), LogLevel.DEBUG);
	}

	protected void SampleWave(IEntity owner, float now)
	{
		float elapsed = now - m_fPhaseStart;
		if (elapsed < WAVE_SETTLE_SECONDS || now < m_fNextWaveSample)
			return;
		m_fNextWaveSample = now + WAVE_SAMPLE_INTERVAL;
		m_Waves.Add(owner.GetWorld().GetOceanHeight(1930, 6900));
	}

	protected bool CheckWaveHeight()
	{
		if (m_Waves.Count() < 400)
		{
			Fail("too_few_wave_samples");
			return false;
		}
		Print(string.Format("NS_COUPLING event=wave_height measured_hs=%1 sea_state=%2 samples=%3", m_Waves.Hs().ToString(-1, 4), m_Sea.GetEstimatedSeaState().ToString(-1, 4), m_Waves.Count()), LogLevel.NORMAL);
		return true;
	}

	protected bool CheckSea(string side, int phase)
	{
		float expectedState = 0;
		float expectedAngle = 0;
		float expectedWeather = 0;
		int expectedSeaCode = 0;
		int expectedEffectiveCode = 0;
		if (phase == 1)
		{
			expectedState = 1.8;
			expectedWeather = 6;
			expectedSeaCode = 2;
			expectedEffectiveCode = 2;
		}
		if (phase == 2)
		{
			expectedAngle = 270;
			expectedState = 3.6667;
			expectedWeather = 12;
			expectedSeaCode = 4;
			expectedEffectiveCode = 4;
		}
		if (phase == 3)
		{
			expectedAngle = 180;
			// Wind beyond the storm anchor holds sea state 8.
			expectedState = 8;
			expectedWeather = 100;
			expectedSeaCode = 8;
			expectedEffectiveCode = 8;
		}
		if (m_bCurrentOnly)
		{
			expectedAngle = 0;
			expectedState = 0;
			expectedEffectiveCode = 3;
		}
		float presetState = expectedState;
		if (m_bCurrentOnly) presetState = 3;
		NS_SeaStateTemplate lower = NS_TrialUtils.ReadPreset(Math.Floor(presetState));
		NS_SeaStateTemplate upper = NS_TrialUtils.ReadPreset(Math.Ceil(presetState));
		if (!lower || !upper)
		{
			Fail("material_presets_unreadable");
			return false;
		}
		float expectedSpeed = Math.Lerp(lower.m_fWindSpeed, upper.m_fWindSpeed, presetState - Math.Floor(presetState));
		if (m_bCurrentOnly) expectedAngle = lower.m_fWindAngleDegrees;
		float oceanSpeed = m_Sea.GetCurrentOceanWindSpeed();
		float oceanAngle = m_Sea.GetCurrentOceanWindAngle();
		vector current = m_Sea.GetCurrentVelocity();
		float currentSpeed = Math.Sqrt(current[0] * current[0] + current[2] * current[2]);
		float expectedCurrentSpeed = expectedWeather * 0.02;
		float expectedCurrentX = expectedCurrentSpeed;
		float expectedCurrentZ = 0;
		if (phase == 2)
		{
			expectedCurrentX = 0;
			expectedCurrentZ = -expectedCurrentSpeed;
		}
		if (phase == 3)
			expectedCurrentX = -expectedCurrentSpeed;
		string sample = string.Format("NS_COUPLING event=sample side=%1 phase=%2 weather_target=%3 ocean_speed=%4 ocean_angle=%5", side, phase, expectedWeather, oceanSpeed.ToString(-1, 4), oceanAngle.ToString(-1, 3));
		sample += string.Format(" current_x=%1 current_z=%2 current_speed=%3 expected_state=%4 code=%5", current[0].ToString(-1, 4), current[2].ToString(-1, 4), currentSpeed.ToString(-1, 4), expectedState, m_Sea.GetTargetSeaState());
		Print(sample, LogLevel.DEBUG);
		bool speedMatches = Math.AbsFloat(oceanSpeed - expectedSpeed) <= 0.25;
		bool angleMatches = Math.AbsFloat(NS_SeaStateValues.ShortestAngleDelta(oceanAngle, expectedAngle)) <= 3;
		bool currentSpeedMatches = Math.AbsFloat(currentSpeed - expectedCurrentSpeed) <= 0.02;
		bool currentXMatches = Math.AbsFloat(current[0] - expectedCurrentX) <= 0.03;
		bool currentZMatches = Math.AbsFloat(current[2] - expectedCurrentZ) <= 0.03;
		if (m_Sea.GetTargetSeaState() != expectedEffectiveCode || !speedMatches || !angleMatches || !currentSpeedMatches || !currentXMatches || !currentZMatches)
		{
			Print(sample, LogLevel.ERROR);
			Fail(string.Format("derived_values_mismatch_phase_%1", phase));
			return false;
		}
		if (side == "server")
		{
			bool weatherMatches = Math.AbsFloat(m_Weather.GetWindSpeed() - expectedWeather) <= 0.2;
			bool stateMatches = true;
			bool codeMatches = true;
			if (!m_bCurrentOnly)
			{
				stateMatches = Math.AbsFloat(m_Sea.GetEstimatedSeaState() - expectedState) <= 0.02;
				codeMatches = m_Sea.GetEstimatedWindSeaCode() == expectedSeaCode;
			}
			if (!stateMatches || !codeMatches || !weatherMatches)
			{
				Print(sample, LogLevel.ERROR);
				Fail(string.Format("wind_sea_model_mismatch_phase_%1", phase));
				return false;
			}
		}
		Print(string.Format("NS_COUPLING event=phase_pass side=%1 phase=%2", side, phase), LogLevel.NORMAL);
		return true;
	}

	protected void RestoreWeather()
	{
		if (m_WindOverride.Restore())
			Print("NS_COUPLING event=weather_restored", LogLevel.DEBUG);
	}

	protected void Fail(string reason)
	{
		if (m_bDone)
			return;
		m_bDone = true;
		RestoreWeather();
		Print(string.Format("NS_COUPLING event=error client=%1 reason=%2", Replication.IsClient(), reason), LogLevel.ERROR);
	}
}
