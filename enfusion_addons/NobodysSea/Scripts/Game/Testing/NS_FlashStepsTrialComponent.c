// The fixture's controller starts at code 3 with 0.5 m Flash Steps and a 0.1 timing scale, and gives codes 3, 4 and 5
// wave heights of 1.25, 2.5 and 4 m, so its 18 s transition to 5 covers 2.75 m in six flashes. The weather phase then
// hands the sea to a 10.6 m/s wind (state 3.2), jumps it to 14.5 m/s (state 4.5, 1.75 m higher) and nudges it to
// 14.8 m/s (state 4.6, 0.15 m higher): one flash each, the last once the wind has held still for a second. A client
// must receive each weather step's current before its flash.
[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Validates that Flash Steps change the sea only under a flash at the shared flash time, after its thunder, on a dedicated server and a client.")]
class NS_FlashStepsTrialComponentClass : ScriptComponentClass
{
}

class NS_FlashStepsTrialComponent : ScriptComponent
{
	protected static const int TRANSITION_FLASHES = 6;
	protected static const int TOTAL_FLASHES = 9;
	protected static const float WIND_DIRECTION = 45;
	// A step must appear within a few frames of its flash time, and on a client its thunder 0.6 s earlier.
	protected static const float LATE_SECONDS = 0.25;
	protected static const float THUNDER_SECONDS = 0.6;
	// A step shows this long after it is published; a small weather change waits HOLD_SECONDS before that.
	protected static const float LEAD_SECONDS = 1.5;
	protected static const float HOLD_SECONDS = 1;
	protected static const float STAGE_SECONDS = 40;
	protected ref array<float> m_aWinds = {10.6, 14.5, 14.8};
	// Height Correction of codes 3, 4 and 5.
	protected ref array<float> m_aHeights = {};
	protected ref NS_TrialWeather m_Weather = new NS_TrialWeather();
	protected NS_SeaStateComponent m_Sea;
	protected float m_fShownHeight = -1;
	protected float m_fStageStart = -1;
	protected float m_fWindAt;
	protected vector m_vCurrentAtWind;
	protected bool m_bCurrentMovedFirst;
	// Each weather step's current arrival; the next step can arrive in the previous flash's frame.
	protected ref array<float> m_aClientCurrentAt = {-1, -1, -1};
	protected int m_iStage;
	protected int m_iFlashes;
	protected bool m_bDone;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		NS_TrialUtils.Begin(this, owner, false);
	}

	override void OnDelete(IEntity owner)
	{
		m_Weather.Restore();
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
			Fail("controller_missing");
			return;
		}
		if (m_aHeights.IsEmpty())
		{
			for (int code = 3; code <= 5; code++)
			{
				NS_SeaStateTemplate preset = NS_TrialUtils.ReadPreset(code);
				if (!preset)
				{
					Fail("material_presets_unreadable");
					return;
				}
				m_aHeights.Insert(preset.m_aSimulation[0]);
			}
		}
		float shown = m_Sea.GetShownOceanHeightCorrection();
		if (m_fShownHeight < 0)
		{
			// Each machine watches from the first sea it shows, State 3.
			if (!Shows(shown, 3))
				return;
			m_fShownHeight = shown;
			if (!Replication.IsClient())
				Print("NS_FLASH event=server_ready", LogLevel.NORMAL);
		}
		if (Replication.IsClient())
		{
			vector current = m_Sea.GetCurrentVelocity();
			foreach (int i, float wind : m_aWinds)
			{
				// The fixture uses a 2% current along its 45-degree wind; network values round to millimetres/s.
				float component = wind * 0.02 / Math.Sqrt(2);
				if (m_aClientCurrentAt[i] < 0 && Math.AbsFloat(current[0] - component) < 0.001 && Math.AbsFloat(current[2] - component) < 0.001)
					m_aClientCurrentAt[i] = m_Sea.GetSharedTime();
			}
		}
		if (shown != m_fShownHeight && !CheckFlash(shown))
			return;
		if (!Replication.IsClient())
			DriveServer(owner.GetWorld().GetWorldTime() / 1000, shown);
		else if (m_iFlashes == TOTAL_FLASHES && Shows(shown, WindState(m_aWinds[2])))
			Complete();
	}

	protected void DriveServer(float now, float shown)
	{
		if (m_fStageStart < 0)
		{
			// The client has played for three seconds before the transition starts.
			if (!NS_TrialUtils.FirstPlayer())
				return;
			m_fStageStart = now;
		}
		if (m_iStage == 0)
		{
			if (now < m_fStageStart + 3)
				return;
			if (!m_Sea.SetSeaState(5))
			{
				Fail("transition_rejected");
				return;
			}
			NextStage(now, "transition from=3 to=5");
			return;
		}
		if (now > m_fStageStart + STAGE_SECONDS)
		{
			Fail("stage_" + m_iStage.ToString() + "_timed_out flashes=" + m_iFlashes.ToString());
			return;
		}
		if (m_iStage == 1)
		{
			if (m_iFlashes != TRANSITION_FLASHES || !Shows(shown, 5))
				return;
			BaseWeatherManagerEntity weather = BaseWeatherManagerEntity.Cast(WeatherManager.GetRegisteredWeatherManagerEntity(GetOwner().GetWorld()));
			if (!weather)
			{
				Fail("weather_manager_missing");
				return;
			}
			m_Weather.Capture(weather);
			if (!m_Weather.Apply(m_aWinds[0], WIND_DIRECTION) || !m_Sea.SetWeatherDriven(true))
			{
				Fail("weather_handover_rejected");
				return;
			}
			NextStage(now, "weather wind=" + m_aWinds[0].ToString());
			return;
		}
		if (m_iStage == 2 || m_iStage == 3)
		{
			if (m_iFlashes != TRANSITION_FLASHES + m_iStage - 1 || !Shows(shown, WindState(m_aWinds[m_iStage - 2])))
				return;
			// A change of Flash Height Step or more flashes without waiting for the wind to hold still.
			if (m_iStage == 3 && now > m_fWindAt + LEAD_SECONDS + LATE_SECONDS)
			{
				Fail("big_change_waited_for_the_wind");
				return;
			}
			if (!m_Weather.Apply(m_aWinds[m_iStage - 1], WIND_DIRECTION))
			{
				Fail("weather_override_rejected");
				return;
			}
			m_fWindAt = now;
			m_vCurrentAtWind = m_Sea.GetCurrentVelocity();
			NextStage(now, "weather wind=" + m_aWinds[m_iStage - 1].ToString());
			return;
		}
		// Below Flash Height Step the current moves at once and the sea waits for the wind to hold still, then its lead.
		if (m_iFlashes < TOTAL_FLASHES)
		{
			vector current = m_Sea.GetCurrentVelocity();
			if (now < m_fWindAt + HOLD_SECONDS && (current[0] != m_vCurrentAtWind[0] || current[2] != m_vCurrentAtWind[2]))
				m_bCurrentMovedFirst = true;
			return;
		}
		if (!Shows(shown, WindState(m_aWinds[2])))
			return;
		if (!m_bCurrentMovedFirst)
			Fail("current_waited_for_the_wind");
		else if (now < m_fWindAt + HOLD_SECONDS + LEAD_SECONDS - LATE_SECONDS)
			Fail("small_change_flashed_before_the_wind_settled");
		else
			Complete();
	}

	protected void NextStage(float now, string started)
	{
		m_iStage++;
		m_fStageStart = now;
		Print(string.Format("NS_FLASH event=stage stage=%1 started=%2 flashes=%3", m_iStage, started, m_iFlashes), LogLevel.NORMAL);
	}

	protected bool CheckFlash(float shown)
	{
		m_iFlashes++;
		m_fShownHeight = shown;
		float late = m_Sea.GetSharedTime() - m_Sea.GetFlashTime();
		float thunder = m_Sea.GetFlashTime() - m_Sea.GetThunderTime();
		Print(string.Format("%1 event=flash count=%2 height_correction=%3 late_s=%4 showing=%5 thunder_lead_s=%6 thunder_playing=%7", Tag(), m_iFlashes, shown, late, m_Sea.IsFlashShowing(), thunder, m_Sea.IsThunderPlaying()), LogLevel.NORMAL);
		if (!(late >= -0.001 && late <= LATE_SECONDS))
			Fail("step_outside_its_flash");
		else if (Replication.IsClient() && !m_Sea.IsFlashShowing())
			Fail("flash_not_shown");
		else if (Replication.IsClient() && !(thunder >= THUNDER_SECONDS - LATE_SECONDS && thunder <= THUNDER_SECONDS + LATE_SECONDS))
			Fail("thunder_not_before_flash");
		else if (Replication.IsClient() && !m_Sea.IsThunderPlaying())
			Fail("thunder_not_playing");
		else if (m_iFlashes > TOTAL_FLASHES)
			Fail("too_many_flashes");
		else if (Replication.IsClient() && m_iFlashes > TRANSITION_FLASHES
			&& (m_aClientCurrentAt[m_iFlashes - TRANSITION_FLASHES - 1] < 0 || m_aClientCurrentAt[m_iFlashes - TRANSITION_FLASHES - 1] > m_Sea.GetFlashTime() - 0.5))
			Fail("client_current_waited_for_the_flash");
		return !m_bDone;
	}

	//! The weather model's sea state for a wind, with the controller's default wind mapping.
	protected float WindState(float wind)
	{
		return NS_WindSeaModel.SeaStateForWeatherWind(wind, 10, 25);
	}

	protected bool Shows(float shown, float state)
	{
		int lower = (int)Math.Floor(state);
		int upper = (int)Math.Ceil(state);
		float expected = Math.Lerp(m_aHeights[lower - 3], m_aHeights[upper - 3], state - lower);
		return Math.AbsFloat(shown - expected) <= 0.000001;
	}

	protected string Tag()
	{
		if (Replication.IsClient())
			return "NS_FLASH_CLIENT";
		return "NS_FLASH";
	}

	protected void Complete()
	{
		m_bDone = true;
		Print(string.Format("%1 event=complete result=PASS flashes=%2", Tag(), m_iFlashes), LogLevel.NORMAL);
	}

	protected void Fail(string reason)
	{
		m_bDone = true;
		Print(string.Format("%1 event=failed reason=%2", Tag(), reason), LogLevel.ERROR);
	}
}
