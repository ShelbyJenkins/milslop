// The world binding supplies one environment per match. MS_EnvironmentModeModule
// runs its gameplay effects with the live match; no mode calls it.
class MS_GameplayEnvironment
{
	void BeginWarmup(MS_MatchContext context, int warmupSeconds) {}
	bool Prepare(MS_MatchContext context, out string failureReason) { failureReason = ""; return true; }
	bool Start(MS_MatchContext context, out string failureReason) { failureReason = ""; return true; }
	bool Check(out string failureReason) { failureReason = ""; return true; }
	void Stop(MS_MatchContext context) {}
	void Teardown(MS_MatchContext context) { Stop(context); }
}

class MS_EnvironmentModeModule : MS_ModeModule
{
	protected ref MS_MatchContext m_Context;
	protected ref MS_GameplayEnvironment m_GameplayEnvironment;

	override MS_EOperationStatus BeginPrepare(MS_MatchContext context, out string failureReason)
	{
		m_Context = context;
		if (context) m_GameplayEnvironment = context.m_GameplayEnvironment;
		if (!m_GameplayEnvironment)
		{
			failureReason = "world binding did not supply a gameplay environment";
			return MS_EOperationStatus.FAILED;
		}
		if (!m_GameplayEnvironment.Prepare(context, failureReason))
			return MS_EOperationStatus.FAILED;
		return MS_EOperationStatus.SUCCEEDED;
	}
	override MS_EOperationStatus PollPrepare(out string failureReason) { failureReason = ""; return MS_EOperationStatus.SUCCEEDED; }
	override bool GoLive(out string failureReason) { return m_GameplayEnvironment.Start(m_Context, failureReason); }
	override bool CheckLive(out string failureReason) { return m_GameplayEnvironment.Check(failureReason); }
	override void EndLive() { m_GameplayEnvironment.Stop(m_Context); }
	override MS_EOperationStatus BeginTeardown(out string failureReason)
	{
		ForceTeardown();
		return PollTeardown(failureReason);
	}
	override void ForceTeardown()
	{
		if (m_GameplayEnvironment) m_GameplayEnvironment.Teardown(m_Context);
	}
}
