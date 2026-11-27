//! Exercises the real per-volume test components and authoritative flooding ticks. This check
//! changes override inputs, never the flooding arrays or native hull health. An optional client
//! joins after the held state exists and observes its replication through subsequent changes.
class CBMC_FloodOverrideCheck : CBMC_Check
{
	static const float EPSILON = 0.015;
	protected CBM_FloodingComponent m_Flooding;
	protected HitZone m_Hull;
	protected CBM_FloodCompartmentTestComponent m_First;
	protected CBM_FloodCompartmentTestComponent m_Last;
	protected int m_iLast;
	protected bool m_bObserver;
	protected string m_sStage = "seed";
	protected float m_fStageStart;
	protected float m_fStageSeconds = 1;
	protected float m_fInitialHealth;
	protected bool m_bHealthUnchanged = true;
	protected float m_fHeldError;
	protected float m_fFillSeconds;
	protected float m_fDrainSeconds;
	protected bool m_bReseedChecked;
	protected bool m_bClientHeld;
	protected bool m_bClientFlow;
	protected float m_fClientHeldSince = -1;

	override bool RunsOnClients() { return true; }

	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient()) return 2;
		return super.GetCalmSeconds();
	}

	override protected bool ReadCheckArguments()
	{
		m_bObserver = System.IsCLIParam("cbmcFloodOverrideObserver");
		return true;
	}

	override protected void Begin()
	{
		m_Flooding = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(m_Boat);
		if (damage) m_Hull = damage.GetDefaultHitZone();
		if (!m_Flooding || !m_Flooding.IsReady() || !m_Hull || m_Flooding.GetCompartmentCount() < 2)
		{
			Fail("requires_ready_flooding_hull_and_two_volumes");
			return;
		}
		m_iLast = m_Flooding.GetCompartmentCount() - 1;
		m_fInitialHealth = m_Hull.GetHealth();
		for (int slot = 0; slot <= m_iLast; slot++)
		{
			Log(string.Format("event=stage check=flood-override stage=configuration slot=%1 name=%2 capacity=%3 point=%4 fill_seconds=%5 drain_seconds=%6", slot, m_Flooding.GetCompartmentName(slot), m_Flooding.GetCompartmentCapacity(slot), m_Flooding.GetCompartmentPoint(slot), m_Flooding.GetFloodSeconds(slot), m_Flooding.GetDrainSeconds(slot)));
		}
		if (Replication.IsClient())
		{
			Case("existing_state_on_join", IsHeldState(), Describe());
			return;
		}
		m_First = GetTestComponent(0);
		m_Last = GetTestComponent(m_iLast);
		if (!m_First || !m_Last)
		{
			Fail("first_and_last_volume_need_test_component");
			return;
		}
		CheckAuthoredState();
		m_fFillSeconds = m_Flooding.GetFloodSeconds(0);
		m_fDrainSeconds = m_Flooding.GetDrainSeconds(m_iLast);
		m_First.Configure(true, 60, 20, true);
		m_Last.Configure(true, 60, 20, true);
		Log(string.Format("event=stage check=flood-override stage=seed compartments=%1 first=0 last=%2 fill_seconds=%3 drain_seconds=%4", m_iLast + 1, m_iLast, m_fFillSeconds, m_fDrainSeconds));
	}

	protected CBM_FloodCompartmentTestComponent GetTestComponent(int index)
	{
		CBM_FloodCompartmentComponent volume = m_Flooding.GetCompartmentVolume(index);
		if (!volume) return null;
		return volume.GetTestControls();
	}

	//! Reads serialized fields before Configure changes them. A world with no authored overrides
	//! still exercises the runtime phases, without claiming to have tested an authored override.
	protected void CheckAuthoredState()
	{
		int enabled;
		bool correct = Near(m_Hull.GetHealth(), m_Hull.GetMaxHealth());
		for (int i = 0; i <= m_iLast; i++)
		{
			CBM_FloodCompartmentTestComponent test = GetTestComponent(i);
			if (!test || !test.IsEnabled()) continue;
			enabled++;
			correct = correct && Near(m_Flooding.GetDamage(i), test.GetDamagePercent() * 0.01);
			if (test.GetHoldWaterLevel())
				correct = correct && Near(m_Flooding.GetFlooding(i), test.GetWaterPercent() * 0.01);
			Log(string.Format("event=stage check=flood-override stage=authored slot=%1 damage=%2 water=%3 configured_damage=%4 configured_water=%5 held=%6", i, m_Flooding.GetDamage(i), m_Flooding.GetFlooding(i), test.GetDamagePercent(), test.GetWaterPercent(), test.GetHoldWaterLevel()));
		}
		if (enabled > 0)
			Case("authored_initial_state", correct, string.Format("enabled=%1 health=%2 max_health=%3", enabled, m_Hull.GetHealth(), m_Hull.GetMaxHealth()));
	}

	override protected void Update(float t, float timeSlice)
	{
		m_bHealthUnchanged = m_bHealthUnchanged && Near(m_Hull.GetHealth(), m_fInitialHealth);
		if (Replication.IsClient())
		{
			UpdateClient(t);
			return;
		}
		float elapsed = t - m_fStageStart;
		if (m_sStage == "hold")
		{
			m_fHeldError = Math.Max(m_fHeldError, Math.AbsFloat(m_Flooding.GetFlooding(0) - 0.2));
			m_fHeldError = Math.Max(m_fHeldError, Math.AbsFloat(m_Flooding.GetFlooding(m_iLast) - 0.2));
		}
		if (m_sStage == "flow" && !m_bReseedChecked && elapsed >= 1)
		{
			m_bReseedChecked = true;
			Case("water_reseed", Near(m_Flooding.GetFlooding(m_iLast), Math.Max(0.4, 0.8 - elapsed / m_fDrainSeconds)), string.Format("elapsed=%1 expected=%2 %3", elapsed, Math.Max(0.4, 0.8 - elapsed / m_fDrainSeconds), Describe()));
		}
		if (elapsed < m_fStageSeconds) return;
		switch (m_sStage)
		{
			case "seed":
				Case("override_applied", IsHeldState() && m_bHealthUnchanged, Describe());
				Log(string.Format("event=ready check=flood-override compartments=%1 held_state_applied=1 observer=%2", m_iLast + 1, m_bObserver));
				float holdSeconds = 5;
				if (m_bObserver) holdSeconds = 60;
				Stage("hold", t, holdSeconds);
				break;
			case "hold":
				Case("water_held", IsHeldState() && m_fHeldError <= EPSILON, string.Format("seconds=%1 max_water_error=%2 %3", elapsed, m_fHeldError, Describe()));
				// Disabling retains the current target and releases its held water. The other
				// component stays enabled, gets a new water seed, and drains toward its new target.
				m_First.Configure(false, 60, 20, true);
				m_Last.Configure(true, 40, 80, false);
				Stage("flow", t, Math.Clamp(Math.Max(m_fFillSeconds, m_fDrainSeconds) * 0.15, 10, 30));
				break;
			case "flow":
				float expectedFirst = Math.Min(0.6, 0.2 + elapsed / m_fFillSeconds);
				float expectedLast = Math.Max(0.4, 0.8 - elapsed / m_fDrainSeconds);
				Case("disabled_resumes_filling", Near(m_Flooding.GetDamage(0), 0.6) && Near(m_Flooding.GetFlooding(0), expectedFirst) && m_Flooding.GetFlooding(0) > 0.202, string.Format("elapsed=%1 expected_water=%2 %3", elapsed, expectedFirst, Describe()));
				Case("unheld_water_drains", Near(m_Flooding.GetDamage(m_iLast), 0.4) && Near(m_Flooding.GetFlooding(m_iLast), expectedLast) && m_Flooding.GetFlooding(m_iLast) < 0.798, string.Format("elapsed=%1 expected_water=%2 %3", elapsed, expectedLast, Describe()));
				m_First.Configure(true, 150, -50, true);
				m_Last.Configure(true, -25, 125, true);
				Stage("clamp", t, 5);
				break;
			case "clamp":
				Case("percentages_clamped", IsClampedState(), Describe());
				Case("native_hull_unchanged", m_bHealthUnchanged, string.Format("initial_health=%1 final_health=%2", m_fInitialHealth, m_Hull.GetHealth()));
				Finish();
				break;
		}
	}

	protected void UpdateClient(float t)
	{
		if (!m_bClientHeld && IsHeldState())
		{
			if (m_fClientHeldSince < 0) m_fClientHeldSince = t;
			if (t - m_fClientHeldSince >= 2)
			{
				m_bClientHeld = true;
				Case("replicated_hold", true, Describe());
			}
		}
		else if (!m_bClientHeld) m_fClientHeldSince = -1;
		if (!m_bClientFlow && Near(m_Flooding.GetDamage(0), 0.6) && Near(m_Flooding.GetDamage(m_iLast), 0.4) && m_Flooding.GetFlooding(0) > 0.22 && m_Flooding.GetFlooding(m_iLast) < 0.78 && m_Flooding.GetFlooding(m_iLast) > 0.4)
		{
			m_bClientFlow = true;
			Case("replicated_fill_and_drain", true, Describe());
		}
		if (IsClampedState())
		{
			Case("replicated_clamp", true, Describe());
			Case("replicated_sequence", m_bClientHeld && m_bClientFlow && m_bHealthUnchanged, string.Format("held=%1 flow=%2 health_unchanged=%3", m_bClientHeld, m_bClientFlow, m_bHealthUnchanged));
			Finish();
		}
		else if (t >= 120)
			Fail(string.Format("observer_state_timeout held=%1 flow=%2 %3", m_bClientHeld, m_bClientFlow, Describe()));
	}

	protected bool Near(float actual, float expected) { return Math.AbsFloat(actual - expected) <= EPSILON; }

	protected bool IsHeldState()
	{
		return Near(m_Flooding.GetDamage(0), 0.6) && Near(m_Flooding.GetDamage(m_iLast), 0.6) && Near(m_Flooding.GetFlooding(0), 0.2) && Near(m_Flooding.GetFlooding(m_iLast), 0.2);
	}

	protected bool IsClampedState()
	{
		return Near(m_Flooding.GetDamage(0), 1) && Near(m_Flooding.GetFlooding(0), 0) && Near(m_Flooding.GetDamage(m_iLast), 0) && Near(m_Flooding.GetFlooding(m_iLast), 1);
	}

	protected string Describe()
	{
		return string.Format("first_damage=%1 first_water=%2 last=%3 last_damage=%4 last_water=%5 health=%6", m_Flooding.GetDamage(0), m_Flooding.GetFlooding(0), m_iLast, m_Flooding.GetDamage(m_iLast), m_Flooding.GetFlooding(m_iLast), m_Hull.GetHealth());
	}

	protected void Stage(string stage, float t, float seconds)
	{
		m_sStage = stage;
		m_fStageStart = t;
		m_fStageSeconds = seconds;
		Log(string.Format("event=stage check=flood-override stage=%1 seconds=%2 %3", stage, seconds, Describe()));
	}
}
