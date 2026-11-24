// Opt-in extensions for the performance world. Normal gameplay keeps the
// production loose-body push period, including its 16-step ceiling.
[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Production current with opt-in cadence measurement controls")]
class NS_PerformanceCurrentComponentClass : NS_CurrentComponentClass
{
}

class NS_PerformanceCurrentComponent : NS_CurrentComponent
{
	protected int m_iPerformancePeriod;
	protected float m_fPerformancePeakSpeedChange;
	protected IEntity m_PerformanceProbe;

	void NS_SetPerformancePeriod(int steps)
	{
		if (!GetOwner().FindComponent(NS_CurrentPerformanceComponent))
			return;
		NS_TestSettings settings = NS_TestSettings.Get();
		if (!settings.IsPerformance() || (!settings.HasCadenceSweep() && settings.m_iPerfPeriod <= 0))
			return;
		m_iPerformancePeriod = Math.ClampInt(steps, 1, 60);
		m_iPushPeriod = m_iPerformancePeriod;
		m_fPerformancePeakSpeedChange = 0;
		m_PerformanceProbe = GetOwner().GetWorld().FindEntityByName("NS_Perf_" + NS_PerformanceLayout.ProbeIndex());
		m_World.m_iStep = 0;
		foreach (NS_CurrentTarget target : m_World.m_aWetTargets)
			target.LastVisitSeconds = m_World.m_fPhysicsSeconds;
	}

	float NS_GetPerformancePeakSpeedChange() { return m_fPerformancePeakSpeedChange; }
	float NS_GetPerformanceStepSeconds() { return m_World.m_fLastPhysicsStep; }

	override protected void ServiceTarget(NS_CurrentTarget target, Physics body, vector direction, float speed, float maximumElapsed)
	{
		if (m_iPerformancePeriod == 0 || target.Entity != m_PerformanceProbe)
		{
			super.ServiceTarget(target, body, direction, speed, maximumElapsed);
			return;
		}
		float before = vector.Dot(body.GetVelocity(), direction);
		int count = m_iAppliedImpulseCount;
		super.ServiceTarget(target, body, direction, speed, maximumElapsed);
		if (m_iAppliedImpulseCount > count)
			m_fPerformancePeakSpeedChange = Math.Max(m_fPerformancePeakSpeedChange, vector.Dot(body.GetVelocity(), direction) - before);
	}
}

modded class NS_CurrentPerformanceComponent
{
	protected ref array<int> m_aCadencePlan = {};
	protected int m_iSingleCadence;
	protected bool m_bCadenceCapture;
	protected IEntity m_CadenceProbe;
	protected ref array<float> m_aMotionAge = {};
	protected ref array<vector> m_aMotionPosition = {};

	override void OnPostInit(IEntity owner)
	{
		NS_TestSettings settings = NS_TestSettings.Get();
		if (settings.IsPerformance() && settings.HasCadenceSweep())
		{
			m_aCadencePlan.Insert(0);
			m_aCadencePlan.Insert(16);
			foreach (int steps : settings.m_aPerfCadence)
			{
				int period = Math.ClampInt(steps, 1, 60);
				if (period != 16)
					m_aCadencePlan.Insert(period);
			}
			m_aCadencePlan.Insert(16);
			m_aCadencePlan.Insert(0);
			m_bCadenceCapture = true;
		}
		else if (settings.IsPerformance() && settings.m_iPerfPeriod > 0)
		{
			m_iSingleCadence = Math.ClampInt(settings.m_iPerfPeriod, 1, 60);
			m_bCadenceCapture = true;
		}
		super.OnPostInit(owner);
	}

	protected int CadenceForPhase(int phase)
	{
		if (phase < 0 || phase >= PhaseCount())
			return 0;
		if (!m_aCadencePlan.IsEmpty())
			return m_aCadencePlan[phase];
		if (!super.PhaseHasCurrent(phase))
			return 0;
		return m_iSingleCadence;
	}

	override protected int PhaseCount()
	{
		if (!m_aCadencePlan.IsEmpty())
			return m_aCadencePlan.Count();
		return super.PhaseCount();
	}

	override protected bool PhaseHasCurrent(int phase)
	{
		if (!m_aCadencePlan.IsEmpty())
			return m_aCadencePlan[phase] > 0;
		return super.PhaseHasCurrent(phase);
	}

	protected void SetCadenceForPhase(int phase)
	{
		if (!m_bCadenceCapture)
			return;
		if (!m_Current)
			m_Current = NS_CurrentComponent.Cast(GetOwner().FindComponent(NS_CurrentComponent));
		int period = CadenceForPhase(phase);
		if (period == 0)
			period = 16;
		if (m_Current)
		{
			NS_PerformanceCurrentComponent measured = NS_PerformanceCurrentComponent.Cast(m_Current);
			if (measured)
				measured.NS_SetPerformancePeriod(period);
		}
	}

	override protected void BeginPhase(int phase)
	{
		SetCadenceForPhase(phase);
		super.BeginPhase(phase);
	}

	override protected void OnPhaseReplicated()
	{
		super.OnPhaseReplicated();
		if (m_iLocalPhase >= 0)
			SetCadenceForPhase(m_iLocalPhase);
	}

	override protected void ClearSamples()
	{
		super.ClearSamples();
		m_aMotionAge.Clear();
		m_aMotionPosition.Clear();
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bCadenceCapture && !m_bDone)
		{
			int phase = m_iPhase;
			float age = m_fPhaseAge + timeSlice;
			if (Replication.IsClient())
			{
				phase = m_iLocalPhase;
				age = m_fLocalPhaseAge + timeSlice;
			}
			if (phase >= 0 && age <= PhaseSeconds())
			{
				if (!m_CadenceProbe)
					m_CadenceProbe = NS_PerformanceFloaterComponent.FindFloater(NS_PerformanceLayout.ProbeIndex());
				if (m_CadenceProbe)
				{
					m_aMotionAge.Insert(age);
					m_aMotionPosition.Insert(m_CadenceProbe.GetOrigin());
				}
			}
		}
		super.EOnFrame(owner, timeSlice);
	}

	protected void WriteCadenceMotion(int phase)
	{
		FileIO.MakeDirectory("$profile:NobodysSea");
		FileIO.MakeDirectory("$profile:NobodysSea/CurrentCadence");
		string path = string.Format("$profile:NobodysSea/CurrentCadence/phase_%1_steps_%2.csv", phase, CadenceForPhase(phase));
		FileHandle csv = FileIO.OpenFile(path, FileMode.WRITE);
		if (!csv)
		{
			Fail("motion_csv_unavailable");
			return;
		}
		csv.WriteLine("age_s,x_m,y_m,z_m");
		for (int index = 0; index < m_aMotionAge.Count(); index++)
		{
			vector position = m_aMotionPosition[index];
			csv.WriteLine(string.Format("%1,%2,%3,%4", m_aMotionAge[index].ToString(-1, 6), position[0].ToString(-1, 6), position[1].ToString(-1, 6), position[2].ToString(-1, 6)));
		}
		csv.Close();
		Print(string.Format("NS_SCENE_PERF event=motion_file client=%1 phase=%2 steps=%3 path=%4 rows=%5", Replication.IsClient(), phase, CadenceForPhase(phase), path, m_aMotionAge.Count()), LogLevel.NORMAL);
	}

	override protected void SummarizeServerPhase()
	{
		super.SummarizeServerPhase();
		if (!m_bCadenceCapture)
			return;
		float meanDX;
		for (int index = 0; index < m_aEntities.Count(); index++)
			meanDX += m_aEntities[index].GetOrigin()[0] - m_aInitialTransforms[index * 4 + 3][0];
		meanDX /= m_aEntities.Count();
		NS_PerformanceCurrentComponent measured = NS_PerformanceCurrentComponent.Cast(m_Current);
		Print(string.Format("NS_SCENE_PERF event=server_cadence phase=%1 requested_steps=%2 actual_steps=%3 step_s=%4 peak_push_mps=%5 mean_dx_m=%6 phase_s=%7", m_iPhase, CadenceForPhase(m_iPhase), m_Current.GetCurrentPeriod(), measured.NS_GetPerformanceStepSeconds(), measured.NS_GetPerformancePeakSpeedChange(), meanDX, m_fPhaseAge), LogLevel.NORMAL);
		WriteCadenceMotion(m_iPhase);
		if (CadenceForPhase(m_iPhase) > 0 && m_Current.GetCurrentPeriod() != CadenceForPhase(m_iPhase))
			Fail("requested_cadence_not_applied");
	}

	override protected void SummarizeClientPhase()
	{
		if (m_bCadenceCapture && m_iLocalPhase >= 0)
			WriteCadenceMotion(m_iLocalPhase);
		super.SummarizeClientPhase();
	}
}
