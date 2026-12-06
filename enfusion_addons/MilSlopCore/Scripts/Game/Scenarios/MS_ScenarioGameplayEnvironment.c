// Shared scenario gameplay environment. Warm-up belongs to the host.
class MS_ScenarioGameplayEnvironment : MS_GameplayEnvironment
{
	protected MS_ScenarioSeaComponent m_Sea;
	protected MS_ScenarioWeatherComponent m_Weather;
	protected RV_BoundaryCurtainComponent m_BoundaryCurtain;
	protected ref MS_ScenarioMatchEnvironment m_MatchEnvironment = new MS_ScenarioMatchEnvironment();

	override void BeginWarmup(MS_MatchContext context, int warmupSeconds)
	{
		string reason;
		m_MatchEnvironment.ApplyForMatch(context, reason, warmupSeconds);
		m_Sea = MS_ScenarioSeaComponent.Resolve(reason);
		if (!m_Sea || !m_Sea.Apply(context, reason))
			PrintFormat("MS_SEA event=apply_skipped generation=%1 reason=%2", context.m_iGeneration, reason, level: LogLevel.WARNING);
		m_Weather = MS_ScenarioWeatherComponent.Resolve(reason);
		if (!m_Weather || !m_Weather.Apply(context, reason))
			PrintFormat("MS_WEATHER event=apply_skipped generation=%1 reason=%2", context.m_iGeneration, reason, level: LogLevel.WARNING);
	}

	override bool Prepare(MS_MatchContext context, out string failureReason)
	{
		if (!context)
		{
			failureReason = "scenario match context unavailable";
			return false;
		}
		return ResolveBoundaryCurtain(failureReason);
	}
	protected bool ResolveBoundaryCurtain(out string failureReason)
	{
		failureReason = "";
		m_BoundaryCurtain = null;
		IEntity owner = RV_RuntimeComponent.ResolveFeatureOwner(GetGame().GetGameMode());
		if (owner) m_BoundaryCurtain = RV_BoundaryCurtainComponent.Cast(owner.FindComponent(RV_BoundaryCurtainComponent));
		if (!m_BoundaryCurtain) failureReason = "scenario boundary curtain unavailable";
		return m_BoundaryCurtain != null;
	}
	override bool Start(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		string reason;
		if (!m_MatchEnvironment.ApplyMatchTime(context, reason))
			PrintFormat("MS_SCENARIO event=match_start_time_failed generation=%1 reason=%2", context.m_iGeneration, reason, level: LogLevel.ERROR);
		if (!MS_ScenarioWallMovement.Trigger(GetGame().GetGameMode(), reason))
			PrintFormat("MS_SCENARIO event=wall_movement_skipped generation=%1 reason=%2", context.m_iGeneration, reason, level: LogLevel.WARNING);
		m_Sea = MS_ScenarioSeaComponent.Resolve(reason);
		if (!m_Sea || !m_Sea.Start(context, reason))
			PrintFormat("MS_SEA event=start_skipped generation=%1 reason=%2", context.m_iGeneration, reason, level: LogLevel.WARNING);
		m_Weather = MS_ScenarioWeatherComponent.Resolve(reason);
		if (!m_Weather || !m_Weather.Start(context, reason))
			PrintFormat("MS_WEATHER event=start_skipped generation=%1 reason=%2", context.m_iGeneration, reason, level: LogLevel.WARNING);
		MS_MatchTimedEffectComponent.StartAll();
		m_MatchEnvironment.LogMatchStart(context);
		return true;
	}
	override void Stop(MS_MatchContext context)
	{
		if (m_Sea) m_Sea.Stop(context);
		if (m_Weather) m_Weather.Stop(context);
	}
	override void Teardown(MS_MatchContext context)
	{
		Stop(context);
		if (m_BoundaryCurtain) m_BoundaryCurtain.StopSpawning();
	}
}
