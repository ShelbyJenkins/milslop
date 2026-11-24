// Opt-in isolation of our current script. Native buoyancy, physics, ownership,
// movement replication, and streaming are never changed by this experiment.
modded class NS_PerformanceCurrentComponent
{
	protected bool m_bClientScriptAudit;
	protected int m_iClientScriptPhysicsCalls;

	override void OnPostInit(IEntity owner)
	{
		NS_TestSettings settings = NS_TestSettings.Get();
		m_bClientScriptAudit = settings.IsPerformance() && (settings.m_bPerfClientScript || settings.m_bPerfBypassClientCurrent);
		if (!SCR_Global.IsEditMode() && Replication.IsClient() && settings.IsPerformance() && settings.m_bPerfBypassClientCurrent)
		{
			Print("NS_SCENE_PERF_CLIENT event=current_script_startup_bypassed", LogLevel.DEBUG);
			return;
		}
		super.OnPostInit(owner);
	}

	override protected void OnPhysicsStep(float timeSlice)
	{
		if (m_bClientScriptAudit)
			m_iClientScriptPhysicsCalls++;
		super.OnPhysicsStep(timeSlice);
	}

	void NS_ResetClientScriptAudit() { m_iClientScriptPhysicsCalls = 0; }
	int NS_GetClientScriptPhysicsCalls() { return m_iClientScriptPhysicsCalls; }
	bool NS_IsCurrentScriptSubscribed() { return m_bSubscribed; }
	bool NS_IsCurrentScriptRegistered() { return m_World != null; }

	void NS_SeedClientScriptReference()
	{
		if (!Replication.IsClient() || !m_bSubscribed || !NS_TestSettings.Get().IsPerformance() || !NS_TestSettings.Get().m_bPerfClientScript)
			return;
		// Startup discovery can finish before the proxies stream in. Force a
		// complete seed during each reference warmup, including current-off.
		m_World.m_iCensusIndex = 0;
		m_World.m_iCompletedCensusCount = 0;
		m_World.m_fSinceCensus = 0;
	}

	void NS_SetClientScriptBypassed(bool bypass)
	{
		if (!Replication.IsClient() || !NS_TestSettings.Get().IsPerformance() || !NS_TestSettings.Get().m_bPerfClientScript)
			return;
		if (bypass == !m_bSubscribed)
			return;
		if (bypass)
		{
			StopServing();
			UnregisterController();
			m_World = null;
		}
		else
		{
			m_bWasCurrentActive = false;
			RegisterController();
		}
	}
}

modded class NS_CurrentPerformanceComponent
{
	protected bool m_bClientScriptComparison;
	protected bool m_bBypassClientCurrent;

	override void OnPostInit(IEntity owner)
	{
		NS_TestSettings settings = NS_TestSettings.Get();
		m_bClientScriptComparison = settings.IsPerformance() && settings.m_bPerfClientScript;
		m_bBypassClientCurrent = settings.IsPerformance() && settings.m_bPerfBypassClientCurrent;
		super.OnPostInit(owner);
	}

	override protected int PhaseCount()
	{
		if (m_bClientScriptComparison)
			return 6;
		return super.PhaseCount();
	}

	override protected bool PhaseHasCurrent(int phase)
	{
		if (m_bClientScriptComparison)
			return phase > 0 && phase < 5;
		return super.PhaseHasCurrent(phase);
	}

	protected bool ClientScriptBypassedForPhase(int phase)
	{
		return m_bBypassClientCurrent || (m_bClientScriptComparison && (phase == 2 || phase == 3));
	}

	override protected void ClearSamples()
	{
		super.ClearSamples();
		if (!m_bClientScriptComparison && !m_bBypassClientCurrent)
			return;
		NS_PerformanceCurrentComponent measured = NS_PerformanceCurrentComponent.Cast(GetOwner().FindComponent(NS_CurrentComponent));
		if (!measured)
		{
			Fail("client_script_component_missing");
			return;
		}
		if (Replication.IsClient() && m_bClientScriptComparison)
		{
			measured.NS_SetClientScriptBypassed(ClientScriptBypassedForPhase(m_iLocalPhase));
			measured.NS_SeedClientScriptReference();
		}
		measured.NS_ResetClientScriptAudit();
	}

	protected void AuditClientScript(int phase)
	{
		if (phase < 0 || (!m_bClientScriptComparison && !m_bBypassClientCurrent))
			return;
		NS_PerformanceCurrentComponent measured = NS_PerformanceCurrentComponent.Cast(GetOwner().FindComponent(NS_CurrentComponent));
		if (!measured)
		{
			Fail("client_script_component_missing");
			return;
		}
		bool client = Replication.IsClient();
		bool bypass = client && ClientScriptBypassedForPhase(phase);
		int calls = measured.NS_GetClientScriptPhysicsCalls();
		int roster = measured.GetRegisteredBodyCount();
		int indexed = measured.GetIndexedCandidateCount();
		bool subscribed = measured.NS_IsCurrentScriptSubscribed();
		bool registered = measured.NS_IsCurrentScriptRegistered();
		Print(string.Format("NS_SCENE_PERF event=current_script phase=%1 client=%2 bypass=%3 subscribed=%4 registered=%5 physics_calls=%6 roster=%7 indexed=%8", phase, client, bypass, subscribed, registered, calls, roster, indexed), LogLevel.NORMAL);
		int expectedRoster = BODY_COUNT;
		if (client)
			expectedRoster = NS_PerformanceLayout.GROUP_BODIES;
		if (bypass)
		{
			if (subscribed || registered || calls || roster || indexed)
				Fail("client_script_bypass_did_not_stop_all_work");
		}
		else if (!subscribed || !registered || calls <= 0 || roster != expectedRoster || indexed != expectedRoster)
			Fail("current_script_reference_not_running");
	}

	override protected void SummarizeServerPhase()
	{
		AuditClientScript(m_iPhase);
		super.SummarizeServerPhase();
	}

	override protected void SummarizeClientPhase()
	{
		AuditClientScript(m_iLocalPhase);
		super.SummarizeClientPhase();
	}
}
