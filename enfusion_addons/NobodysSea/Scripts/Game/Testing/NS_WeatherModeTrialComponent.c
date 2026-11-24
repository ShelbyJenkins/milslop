[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Checks the weather/sea authority modes and current independence")]
class NS_WeatherModeTrialComponentClass : ScriptComponentClass
{
}

class NS_WeatherModeTrialComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.EditBox, "Expected weather coupling mode: 0 independent, 1 weather drives sea, 2 independent sea with weather direction.")]
	protected int m_iExpectedMode;

	protected static const float STAGE_SECONDS = 4.5;
	protected int m_iNetworkStage = -1;
	protected NS_SeaStateComponent m_Sea;
	protected BaseWeatherManagerEntity m_Weather;
	protected ref NS_TrialWeather m_WindOverride = new NS_TrialWeather();
	protected bool m_bServerReadyLogged;
	protected bool m_bInitialPassed;
	protected bool m_bClientInitialPassed;
	protected bool m_bClientChangedPassed;
	protected bool m_bClientExternalPassed;
	protected bool m_bDone;
	protected float m_fStageStart;
	protected float m_fClientStageStart;
	protected int m_iDirectionCheck;
	protected float m_fDirectionCheckAt = -1;
	protected float m_fDirectionCheckHeight;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (NS_TrialUtils.Begin(this, owner, false))
			Print(string.Format("NS_MODE event=world_ready mode=%1 client=%2", m_iExpectedMode, Replication.IsClient()), LogLevel.DEBUG);
	}

	override void OnDelete(IEntity owner)
	{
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
			ObserveClient(owner);
		else
			DriveServer(owner);
	}

	protected void DriveServer(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_iNetworkStage == 3 && m_iExpectedMode != 0)
		{
			CheckLatestDirection(now);
			return;
		}
		if (m_iNetworkStage < 0)
		{
			if (m_Sea.GetTargetSeaState() < 0)
				return;
			if (!m_bServerReadyLogged)
			{
				m_bServerReadyLogged = true;
				Print(string.Format("NS_MODE event=server_ready mode=%1", m_iExpectedMode), LogLevel.NORMAL);
			}
			if (!NS_TrialUtils.FirstPlayer())
				return;
			if (m_Sea.GetWeatherCouplingMode() != m_iExpectedMode)
			{
				Fail("prefab_mode_mismatch");
				return;
			}
			m_Weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(owner.GetWorld()));
			if (!m_Weather)
			{
				Fail("weather_manager_missing");
				return;
			}
			m_WindOverride.Capture(m_Weather);
			if (!OverrideWeather(6, 45))
				return;
			if (m_iExpectedMode != 1 && !m_Sea.SetSeaState(3, 0))
			{
				Fail("schedule_reset_rejected");
				return;
			}
			SetStage(0, now);
			Print(string.Format("NS_MODE event=start mode=%1 previous_speed=%2 previous_direction=%3", m_iExpectedMode, m_WindOverride.GetPreviousSpeed(), m_WindOverride.GetPreviousDirection()), LogLevel.DEBUG);
			return;
		}

		if (m_iNetworkStage == 0)
		{
			if (!m_bInitialPassed && now - m_fStageStart >= 2)
			{
				m_bInitialPassed = CheckState("server", 0);
				if (!m_bInitialPassed)
					return;
			}
			if (m_iExpectedMode == 1)
			{
				// This wait crosses the code-3 hold time. Auto-cycle must not
				// seize authority from world weather in this mode.
				if (now - m_fStageStart < 6)
					return;
				if (!CheckState("server", 0))
					return;
				if (m_Sea.SetSeaState(4, 0))
				{
					Fail("weather_mode_accepted_manual_schedule");
					return;
				}
				if (!OverrideWeather(12, 180))
					return;
				SetStage(1, now);
				return;
			}
			if (now - m_fStageStart < 7)
				return;
			if (!CheckState("server", 1))
				return;
			SetStage(1, now);
			return;
		}

		// A client shows a held weather change at its flash, 2.5 s in, and checks once a second, so each weather
		// stage lasts long enough for two checks before the next one changes the wind.
		if (m_iNetworkStage == 1 && now - m_fStageStart >= STAGE_SECONDS)
		{
			if (!CheckState("server", 1))
				return;
			if (m_iExpectedMode != 1)
			{
				if (!OverrideWeather(12, 180))
					return;
				SetStage(2, now);
				return;
			}
			SetStage(3, now);
			m_fDirectionCheckHeight = m_Sea.GetCurrentOceanHeightCorrection();
			return;
		}
		if (m_iNetworkStage == 2 && now - m_fStageStart >= STAGE_SECONDS)
		{
			if (!CheckState("server", 2))
				return;
			SetStage(3, now);
			m_fDirectionCheckHeight = m_Sea.GetCurrentOceanHeightCorrection();
			if (m_iExpectedMode == 0) Complete();
		}
	}

	protected void CheckLatestDirection(float now)
	{
		// A direction change reaches the sea once the wind has held still for a second. Two seconds apart, each
		// millidegree change and wraparound gets its own flash instead of merging into the next.
		array<float> directions = {90.001, 90.002, 89.999, 89.998, 90.0001};
		if (m_fDirectionCheckAt < 0)
		{
			if (!OverrideWeather(12, directions[m_iDirectionCheck])) return;
			m_fDirectionCheckAt = now + 2;
		}
		if (now < m_fDirectionCheckAt) return;
		float expected = NS_SeaStateValues.WrapDegrees(90 - m_Weather.GetWindDirection());
		float error = Math.AbsFloat(NS_SeaStateValues.ShortestAngleDelta(m_Sea.GetCurrentOceanWindAngle(), expected));
		if (error > 0.00005 || Math.AbsFloat(m_Sea.GetCurrentOceanHeightCorrection() - m_fDirectionCheckHeight) > 0.00001)
		{
			Fail("latest_direction_target_not_applied");
			return;
		}
		m_fDirectionCheckAt = -1;
		m_iDirectionCheck++;
		if (m_iDirectionCheck == directions.Count())
		{
			Print(string.Format("NS_MODE event=direction_targets_pass mode=%1 samples=%2", m_iExpectedMode, m_iDirectionCheck), LogLevel.NORMAL);
			Complete();
		}
	}

	protected void Complete()
	{
		Print(string.Format("NS_MODE event=complete mode=%1", m_iExpectedMode), LogLevel.NORMAL);
		m_bDone = true;
	}

	protected void ObserveClient(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (now < m_fClientStageStart)
			return;
		m_fClientStageStart = now + 1;
		// RplProps on this added component are outside the inherited prefab's
		// replication layout, so the client observes the sea component and weather.
		if (!m_bClientInitialPassed)
		{
			m_bClientInitialPassed = CheckState("client", 0, true);
			return;
		}
		if (!m_bClientChangedPassed)
		{
			m_bClientChangedPassed = CheckState("client", 1, true);
			return;
		}
		if ((m_iExpectedMode == 0 || m_iExpectedMode == 2) && !m_bClientExternalPassed)
		{
			m_bClientExternalPassed = CheckState("client", 2, true);
			return;
		}
		Print(string.Format("NS_MODE_CLIENT event=complete mode=%1", m_iExpectedMode), LogLevel.NORMAL);
		m_bDone = true;
	}

	protected void SetStage(int stage, float now)
	{
		m_iNetworkStage = stage;
		m_fStageStart = now;
		Print(string.Format("NS_MODE event=stage mode=%1 stage=%2", m_iExpectedMode, stage), LogLevel.DEBUG);
	}

	protected bool OverrideWeather(float speed, float direction)
	{
		if (m_WindOverride.Apply(speed, direction))
			return true;
		Fail("weather_override_rejected");
		return false;
	}

	protected bool CheckState(string side, int stage, bool quiet = false)
	{
		float expectedOceanSpeed;
		float expectedOceanAngle;
		float expectedHeightCorrection;
		float expectedWeatherSpeed = 6;
		float expectedWeatherAngle = 45;
		int expectedCode = 3;
		if (m_iExpectedMode == 1)
		{
			if (stage > 0)
			{
				expectedWeatherSpeed = 12;
				expectedWeatherAngle = 180;
			}
			float state = NS_WindSeaModel.SeaStateForWeatherWind(expectedWeatherSpeed, 10, 25);
			int lowerCode = Math.Floor(state);
			int upperCode = Math.Ceil(state);
			NS_SeaStateTemplate lower = NS_TrialUtils.ReadPreset(lowerCode);
			NS_SeaStateTemplate upper = NS_TrialUtils.ReadPreset(upperCode);
			if (!lower || !upper)
			{
				Fail("material_presets_unreadable");
				return false;
			}
			expectedOceanSpeed = Math.Lerp(lower.m_fWindSpeed, upper.m_fWindSpeed, state - lowerCode);
			expectedHeightCorrection = Math.Lerp(lower.m_aSimulation[0], upper.m_aSimulation[0], state - lowerCode);
			expectedCode = NS_WindSeaModel.CodeForSeaState(state);
			expectedOceanAngle = NS_SeaStateValues.WrapDegrees(90 - expectedWeatherAngle);
		}
		else
		{
			if (stage > 0) expectedCode = 4;
			if (stage == 2)
			{
				expectedWeatherSpeed = 12;
				expectedWeatherAngle = 180;
			}
			NS_SeaStateTemplate preset = NS_TrialUtils.ReadPreset(expectedCode);
			if (!preset)
			{
				Fail("material_presets_unreadable");
				return false;
			}
			expectedOceanSpeed = preset.m_fWindSpeed;
			expectedHeightCorrection = preset.m_aSimulation[0];
			expectedOceanAngle = preset.m_fWindAngleDegrees;
			if (m_iExpectedMode == 2)
				expectedOceanAngle = NS_SeaStateValues.WrapDegrees(90 - expectedWeatherAngle);
		}
		float oceanSpeed = m_Sea.GetCurrentOceanWindSpeed();
		float oceanAngle = m_Sea.GetCurrentOceanWindAngle();
		float heightCorrection = m_Sea.GetCurrentOceanHeightCorrection();
		vector current = m_Sea.GetCurrentVelocity();
		int code = m_Sea.GetTargetSeaState();
		if (!m_Weather)
			m_Weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(m_Sea.GetOwner().GetWorld()));
		float weatherSpeed = -1;
		float weatherAngle = -1;
		if (m_Weather)
		{
			weatherSpeed = m_Weather.GetWindSpeed();
			weatherAngle = m_Weather.GetWindDirection();
		}
		string sample = string.Format("NS_MODE event=sample side=%1 mode=%2 stage=%3 code=%4 ocean_speed=%5 ocean_angle=%6", side, m_iExpectedMode, stage, code, oceanSpeed.ToString(-1, 4), oceanAngle.ToString(-1, 3));
		sample += string.Format(" weather_speed=%1 weather_angle=%2 current_x=%3 current_z=%4", weatherSpeed.ToString(-1, 4), weatherAngle.ToString(-1, 3), current[0].ToString(-1, 4), current[2].ToString(-1, 4));
		Print(sample, LogLevel.DEBUG);
		Print(string.Format("NS_MODE height_correction=%1 expected=%2", heightCorrection, expectedHeightCorrection), LogLevel.DEBUG);
		float weatherAngleDelta = NS_SeaStateValues.ShortestAngleDelta(weatherAngle, expectedWeatherAngle);
		float oceanAngleDelta = NS_SeaStateValues.ShortestAngleDelta(oceanAngle, expectedOceanAngle);
		bool correct = m_Sea.GetWeatherCouplingMode() == m_iExpectedMode;
		correct = correct && code == expectedCode;
		correct = correct && Math.AbsFloat(oceanSpeed - expectedOceanSpeed) <= 0.3;
		correct = correct && Math.AbsFloat(heightCorrection - expectedHeightCorrection) <= 0.001;
		correct = correct && Math.AbsFloat(oceanAngleDelta) <= 4;
		correct = correct && Math.AbsFloat(current[0] - 0.3) <= 0.02;
		correct = correct && Math.AbsFloat(current[2] - 0.1) <= 0.02;
		correct = correct && Math.AbsFloat(weatherSpeed - expectedWeatherSpeed) <= 0.5;
		correct = correct && Math.AbsFloat(weatherAngleDelta) <= 5;
		if (!correct)
		{
			if (!quiet)
			{
				Print(sample, LogLevel.ERROR);
				Fail(string.Format("state_mismatch_side_%1_stage_%2", side, stage));
			}
			return false;
		}
		Print(string.Format("NS_MODE event=stage_pass side=%1 mode=%2 stage=%3", side, m_iExpectedMode, stage), LogLevel.NORMAL);
		LogNativeSway(side, stage);
		return true;
	}

	protected void LogNativeSway(string side, int stage)
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(m_Sea.GetOwner().GetWorld());
		if (!world)
			return;
		TimeAndWeatherManagerEntity manager = world.GetTimeAndWeatherManager();
		if (!manager)
			return;
		ref LocalWeatherSituation situation = new LocalWeatherSituation();
		if (!manager.TryGetCompleteLocalWeather(situation, 1, m_Sea.GetOwner().GetOrigin()))
			return;
		vector sway = situation.GetLocalWindSway();
		Print(string.Format("NS_MODE_WIND side=%1 mode=%2 stage=%3 angle=%4 sway=%5", side, m_iExpectedMode, stage, m_Weather.GetWindDirection(), sway), LogLevel.DEBUG);
	}

	protected void RestoreWeather()
	{
		if (m_WindOverride.Restore())
			Print(string.Format("NS_MODE event=weather_restored mode=%1", m_iExpectedMode), LogLevel.DEBUG);
	}

	protected void Fail(string reason)
	{
		if (m_bDone)
			return;
		m_bDone = true;
		RestoreWeather();
		Print(string.Format("NS_MODE event=error mode=%1 client=%2 reason=%3", m_iExpectedMode, Replication.IsClient(), reason), LogLevel.ERROR);
	}
}
