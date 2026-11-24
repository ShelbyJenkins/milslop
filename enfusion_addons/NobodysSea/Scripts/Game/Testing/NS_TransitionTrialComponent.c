// The fixture's controller is configured for code 3, auto-cycle, 0.1 timing scale and a 1 m Flash Height Step, so
// no flash step of the short return comes within 1.5 s of the last. Its first hold is 12 s and its automatic code-4
// transition is 15 s.
[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Validates timed sea-state interpolation, automatic hold/cycle, and a timed return to calm on a dedicated server.")]
class NS_TransitionTrialComponentClass : ScriptComponentClass
{
}

class NS_TransitionTrialComponent : ScriptComponent
{
	protected static const float SAMPLE_SECONDS = 1;
	protected static const float RETURN_SECONDS = 8;
	protected ref array<float> m_aHeights = {};
	protected ref NS_SeaTransitionStats m_Stats = new NS_SeaTransitionStats();

	protected NS_SeaStateComponent m_Sea;
	protected int m_iStage;
	protected int m_iRiseIntermediates;
	protected int m_iReturnIntermediates;
	protected float m_fStartedAt = -1;
	protected float m_fCycleAt;
	protected float m_fReachedAt;
	protected float m_fReturnAt;
	protected float m_fNextSample;
	protected float m_fPreviousState;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (NS_TrialUtils.Begin(this, owner, true))
			Print("NS_TRANSITION event=probe_ready expected_initial=3 expected_cycle=4 timing_scale=0.1", LogLevel.DEBUG);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_iStage == 5 || m_iStage == 6)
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
			for (int presetCode = 0; presetCode <= 4; presetCode++)
			{
				NS_SeaStateTemplate preset = NS_TrialUtils.ReadPreset(presetCode);
				if (!preset)
				{
					Fail("material_presets_unreadable");
					return;
				}
				m_aHeights.Insert(preset.m_aSimulation[0]);
			}
		}

		float now = owner.GetWorld().GetWorldTime() / 1000;
		int code = m_Sea.GetTargetSeaState();
		float height = m_Sea.GetShownOceanHeightCorrection();
		if (m_iStage == 0 && code < 0)
			return;
		m_Sea.Describe(m_Stats);
		float state = m_Stats.m_fState;
		if (!HeightMatchesState(height, state))
		{
			Fail("material_does_not_match_shown_state");
			return;
		}
		if (m_iStage == 0)
		{
			if (code != 3 || state != 3 || Math.AbsFloat(height - m_aHeights[3]) > 0.000001)
			{
				Fail("unexpected_initial_state");
				return;
			}
			m_fStartedAt = now;
			m_fNextSample = now + SAMPLE_SECONDS;
			m_fPreviousState = state;
			m_iStage = 1;
			Print(string.Format("NS_TRANSITION event=initial code=%1 height_correction=%2 world_s=%3", code, height, now), LogLevel.NORMAL);
			return;
		}

		if (m_iStage == 1)
		{
			if (code == 3)
			{
				if (state != 3 || Math.AbsFloat(height - m_aHeights[3]) > 0.000001)
					Fail("hold_value_changed");
				else if (now - m_fStartedAt > 20)
					Fail("automatic_cycle_missing");
				return;
			}
			if (code != 4 || now - m_fStartedAt < 10 || now - m_fStartedAt > 20)
			{
				Fail("unexpected_cycle_or_hold_duration");
				return;
			}
			m_fCycleAt = now;
			m_fNextSample = now + SAMPLE_SECONDS;
			m_fPreviousState = state;
			m_iStage = 2;
			Print(string.Format("NS_TRANSITION event=auto_cycle from=3 to=4 held_s=%1 height_correction=%2", now - m_fStartedAt, height), LogLevel.NORMAL);
			return;
		}

		if (m_iStage == 2)
		{
			if (code != 4)
			{
				Fail("rise_target_changed");
				return;
			}
			if (now >= m_fNextSample)
			{
				LogSample("rise", now - m_fCycleAt, code, state, height);
				if (state > 3 + 0.00001 && state < 4 - 0.00001)
					m_iRiseIntermediates++;
				if (!StateProgresses(state, m_fPreviousState, 3, 4))
				{
					Fail("rise_not_monotonic");
					return;
				}
				m_fPreviousState = state;
				m_fNextSample = now + SAMPLE_SECONDS;
			}
			if (now - m_fCycleAt > 22)
			{
				Fail("rise_never_completed");
				return;
			}
			if (now - m_fCycleAt >= 15 && state == 4 && Math.AbsFloat(height - m_aHeights[4]) < 0.000001)
			{
				if (m_iRiseIntermediates < 3)
				{
					Fail("too_few_rise_intermediates");
					return;
				}
				m_fReachedAt = now;
				m_iStage = 3;
				Print(string.Format("NS_TRANSITION event=rise_complete code=4 height_correction=%1 elapsed_s=%2 intermediates=%3", height, now - m_fCycleAt, m_iRiseIntermediates), LogLevel.NORMAL);
			}
			return;
		}

		if (m_iStage == 3)
		{
			if (code != 4 || state != 4 || Math.AbsFloat(height - m_aHeights[4]) > 0.000001)
			{
				Fail("code4_hold_changed");
				return;
			}
			if (now - m_fReachedAt < 2)
				return;
			if (!m_Sea.SetSeaState(0, RETURN_SECONDS))
			{
				Fail("return_command_rejected");
				return;
			}
			m_fReturnAt = now;
			m_fNextSample = now + SAMPLE_SECONDS;
			m_fPreviousState = state;
			m_iStage = 4;
			Print(string.Format("NS_TRANSITION event=return_requested from=4 to=0 seconds=%1 height_correction=%2", RETURN_SECONDS, height), LogLevel.DEBUG);
			return;
		}

		if (code != 0)
		{
			Fail("return_target_changed");
			return;
		}
		if (now >= m_fNextSample)
		{
			LogSample("return", now - m_fReturnAt, code, state, height);
			if (state > 0.00001 && state < 4 - 0.00001)
				m_iReturnIntermediates++;
			if (!StateProgresses(state, m_fPreviousState, 4, 0))
			{
				Fail("return_not_monotonic");
				return;
			}
			m_fPreviousState = state;
			m_fNextSample = now + SAMPLE_SECONDS;
		}
		if (now - m_fReturnAt > 12)
		{
			Fail("return_never_completed");
			return;
		}
		if (now - m_fReturnAt >= RETURN_SECONDS && state == 0 && Math.AbsFloat(height - m_aHeights[0]) < 0.000001)
		{
			if (m_iReturnIntermediates < 3)
			{
				Fail("too_few_return_intermediates");
				return;
			}
			m_iStage = 5;
			Print(string.Format("NS_TRANSITION event=done result=PASS rise_intermediates=%1 return_intermediates=%2 elapsed_s=%3", m_iRiseIntermediates, m_iReturnIntermediates, now - m_fStartedAt), LogLevel.NORMAL);
		}
	}

	protected bool HeightMatchesState(float height, float state)
	{
		if (state < 0 || state > 4)
			return false;
		// Height Correction is not monotonic across presets; each leg must match its own blend.
		int lower = Math.Floor(state);
		int upper = Math.Ceil(state);
		float expected = Math.Lerp(m_aHeights[lower], m_aHeights[upper], state - lower);
		return Math.AbsFloat(height - expected) <= 0.000001;
	}

	protected bool StateProgresses(float state, float previous, float from, float to)
	{
		return state >= Math.Min(from, to) - 0.000001 && state <= Math.Max(from, to) + 0.000001
			&& Math.AbsFloat(state - to) <= Math.AbsFloat(previous - to) + 0.000001;
	}

	protected void LogSample(string phase, float elapsed, int code, float state, float height)
	{
		// The controller's last write to the simulation material; Material has no GetParam API for runtime readback.
		Print(string.Format("NS_TRANSITION event=sample phase=%1 code=%2 elapsed_s=%3 shown_state=%4 shown_height_correction=%5", phase, code, elapsed, state, height), LogLevel.DEBUG);
	}

	protected void Fail(string reason)
	{
		m_iStage = 6;
		Print("NS_TRANSITION event=failed reason=" + reason, LogLevel.ERROR);
	}
}
