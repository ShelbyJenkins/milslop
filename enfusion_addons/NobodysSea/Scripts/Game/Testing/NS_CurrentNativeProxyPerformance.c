// Native body-mode comparison using the same authored 80 kg sphere on both
// sides. The runner bypasses our client current component in every phase.
class NS_PerformanceNativeProxy
{
	protected static bool s_bEnabled;
	protected static bool s_bSweep;
	protected static bool s_bCollision;

	static void Configure()
	{
		NS_TestSettings settings = NS_TestSettings.Get();
		s_bSweep = settings.IsPerformance() && settings.m_bPerfNativeProxy;
		s_bEnabled = settings.IsPerformance() && (settings.m_iPerfSphereClientPhysics != 0 || s_bSweep);
		s_bCollision = settings.m_iPerfSphereClientPhysics == 2;
	}

	static bool Enabled() { return s_bEnabled; }
	static bool Sweep() { return s_bSweep; }
	static bool CurrentForPhase(int phase) { return phase == 1 || phase == 2 || phase == 5 || phase == 6; }
	static bool CollisionForPhase(int phase)
	{
		if (s_bSweep)
			return phase >= 2 && phase <= 5;
		return s_bEnabled && s_bCollision;
	}
	static int ExpectedState(bool client, int phase)
	{
		if (client && CollisionForPhase(phase))
			return SimulationState.COLLISION;
		return SimulationState.SIMULATION;
	}
}

modded class NS_CurrentPerformanceComponent
{
	override protected int PhaseCount()
	{
		if (NS_PerformanceNativeProxy.Sweep())
			return 8;
		return super.PhaseCount();
	}

	override protected bool PhaseHasCurrent(int phase)
	{
		if (NS_PerformanceNativeProxy.Sweep())
			return NS_PerformanceNativeProxy.CurrentForPhase(phase);
		return super.PhaseHasCurrent(phase);
	}

	override protected void ClearSamples()
	{
		super.ClearSamples();
		// Sphere proxies start collision-only (NS_FloatingSphereComponent); every mode sets its expected state.
		if (!Replication.IsClient() || m_iLocalPhase < 0)
			return;
		int state = NS_PerformanceNativeProxy.ExpectedState(true, m_iLocalPhase);
		int changed;
		foreach (NS_PerformanceFloaterComponent floater : NS_PerformanceFloaterComponent.s_Floaters)
		{
			IEntity entity = floater.GetOwner();
			if (!entity || !entity.GetPhysics())
				continue;
			// A native mode change at the phase boundary, before warmup. Leave
			// NwkPhysicsMovement interpolation and all authority settings alone.
			entity.GetPhysics().ChangeSimulationState(state);
			changed++;
		}
		Print(string.Format("NS_SCENE_PERF_CLIENT event=native_proxy_mode phase=%1 state=%2 bodies=%3", m_iLocalPhase, state, changed), LogLevel.DEBUG);
	}
}
