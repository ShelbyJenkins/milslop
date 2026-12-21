// Host-owned preparation. Gameplay factories do not implement warm-up.
class MS_WarmupLifecycle
{
	MS_EOperationStatus Begin(MS_MatchContext context, out string reason) { reason = ""; return MS_EOperationStatus.SUCCEEDED; }
	MS_EOperationStatus Poll(out string reason) { reason = ""; return MS_EOperationStatus.SUCCEEDED; }
	MS_EOperationStatus BeginRetirement(out string reason) { reason = ""; return MS_EOperationStatus.SUCCEEDED; }
	MS_EOperationStatus PollRetirement(out string reason) { reason = ""; return MS_EOperationStatus.SUCCEEDED; }
	void Stop() {}
}

class MS_WarmupService : MS_WarmupLifecycle
{
	// A spawn adapter still waiting on its dependencies this long after
	// warm-up begins fails the match with their names.
	protected static const float ADAPTER_TIMEOUT_MS = 60000;
	// How long an ended warm-up waits for players without a body; they spawn at
	// round start instead.
	protected static const float PLAYER_GRACE_SECONDS = 5;
	protected float m_fAdapterDeadlineMs;
	protected ref MS_MatchContext m_Context;
	protected ref MS_CompiledMatchupAuthoring m_Entry;
	protected MS_DeploymentStateComponent m_State;
	protected MS_SpawnLogic m_Spawn;
	protected MS_VoroSpawnAdapterComponent m_Placement;
	protected RV_PlayZoneComponent m_Zone;
	protected bool m_bTeamsConfigured;
	protected bool m_bStarted;
	protected bool m_bRetiring;
	protected float m_fDeadline;
	protected int m_iWarmupSeconds;
	protected bool m_bSkipWarmup;

	void MS_WarmupService(int seconds)
	{
		m_iWarmupSeconds = seconds;
	}

	override MS_EOperationStatus Begin(MS_MatchContext context, out string reason)
	{
		m_Context = context;
#ifdef WORKBENCH
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		m_bSkipWarmup = request && !request.IsPreview() && !request.IncludesWarmup();
#endif
		m_bTeamsConfigured = false;
		m_bStarted = false;
		m_bRetiring = false;
		MS_CompiledArenaAuthoring arena;
		if (!MS_MatchupCompiler.FindArenaById(GetGame().GetWorld(), context.m_sArenaId, arena, reason))
			return MS_EOperationStatus.FAILED;
		m_Entry = arena.FindCompiledMatchupById(context.m_sPlaylistEntryId);
		m_State = MS_DeploymentStateComponent.GetInstance();
		SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.GetInstance();
		if (respawn) m_Spawn = MS_SpawnLogic.Cast(respawn.GetSpawnLogic());
		IEntity owner = GetGame().GetGameMode();
		m_Placement = MS_VoroSpawnAdapterComponent.Cast(owner.FindComponent(MS_VoroSpawnAdapterComponent));
		m_Zone = RV_PlayZoneComponent.Cast(owner.FindComponent(RV_PlayZoneComponent));
		if (!m_Entry || !m_State || !m_Spawn || !m_Placement || !m_Zone)
		{
			reason = "shared warm-up services unavailable";
			return MS_EOperationStatus.FAILED;
		}
		m_State.ConfigureGameplay(null, 0, 0);
		m_Spawn.SetMatchOwnership(context.m_Entities, context.m_WarmupEntities);
		m_Spawn.EnterBodylessTransition("warmup_prepare");
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int player : players) { if (spectator) spectator.EndSpectating(player); }
		m_fAdapterDeadlineMs = GetGame().GetWorld().GetWorldTime() + ADAPTER_TIMEOUT_MS;
		return Poll(reason);
	}

	override MS_EOperationStatus Poll(out string reason)
	{
		reason = "";
		if (!m_Placement.IsHumanReady())
		{
			if (GetGame().GetWorld().GetWorldTime() < m_fAdapterDeadlineMs) return MS_EOperationStatus.PENDING;
			reason = "VoroDeploy spawn adapter did not become ready: " + m_Placement.GetPendingDependencies();
			return MS_EOperationStatus.FAILED;
		}
		if (!m_bTeamsConfigured)
		{
			array<MS_WorldRootEntity> roots = {};
			MS_WorldRootEntity.CollectRegisteredRoots(GetGame().GetWorld(), roots);
			if (roots.Count() != 1)
			{
				reason = "shared warm-up requires exactly one world root";
				return MS_EOperationStatus.FAILED;
			}
			if (!MS_MatchTeamPolicy.Apply(m_Entry, m_Context.m_iMaximumPlayers, reason))
				return MS_EOperationStatus.FAILED;
			m_State.SetFreeForAllPool(m_Entry.m_aTeams.Count() == 1 && m_Entry.m_aTeams[0].m_sTeamKey == "FFA");
			m_State.ConfigureLoadingScreen(m_Context.m_iMatchSequence, m_Entry.m_Matchup.GetLoadingScreenImage(), roots[0]);
			map<string, int> signals = new map<string, int>();
			foreach (MS_CompiledMatchupTeamAuthoring team : m_Entry.m_aTeams)
			{
				if (team.m_iWarmupAreaTeamGeoId > 0)
					signals.Set(team.m_sTeamKey, team.m_iWarmupAreaTeamGeoId);
			}
			if (!m_Spawn.SelectWarmupArea(m_Entry.m_iWarmupAreaId, signals, reason))
				return MS_EOperationStatus.FAILED;
			m_bTeamsConfigured = true;
		}
		if (!m_bStarted)
		{
			float now = m_State.GetSynchronizedTimeSeconds();
			if (now < 0) return MS_EOperationStatus.PENDING;
			MS_EOperationStatus ready = m_Spawn.PrepareWarmupDeployment(m_Context.m_iMatchSequence, reason);
			if (ready != MS_EOperationStatus.SUCCEEDED) return ready;
			// SaltLine's warm-up reset has settled the round's bot slots, so
			// their colors can issue during warm-up, before any spawn needs one.
			MS_BotIdentityConsumerComponent identity = MS_BotIdentityConsumerComponent.Cast(GetGame().GetGameMode().FindComponent(MS_BotIdentityConsumerComponent));
			if (identity) identity.AcquireRoundBotColors();
			int warmupSeconds;
			if (!m_bSkipWarmup)
			{
				VDEP_ESpawnFailure failure;
				if (!m_Placement.BeginWarmupScope(m_Context.m_iMatchSequence, failure) || !m_Zone.SetRuntimeAvailable(false))
				{
					reason = "could not activate shared warm-up placement";
					return MS_EOperationStatus.FAILED;
				}
				warmupSeconds = m_iWarmupSeconds;
			}
			if (m_Context.m_GameplayEnvironment)
				m_Context.m_GameplayEnvironment.BeginWarmup(m_Context, warmupSeconds);
			m_bStarted = true;
			if (m_bSkipWarmup) return MS_EOperationStatus.SUCCEEDED;
			m_fDeadline = now + warmupSeconds;
			m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_PREPARING,
				m_fDeadline, m_Context.m_sArenaId, m_Zone.GetActiveOverrideKey());
			m_Spawn.EnterWarmupDeployment(m_Context.m_iMatchSequence);
		}
		if (m_bSkipWarmup) return MS_EOperationStatus.SUCCEEDED;
		m_Spawn.UpdateWarmupPlayers(m_Context.m_iMatchSequence);
		float overtime = m_State.GetSynchronizedTimeSeconds() - m_fDeadline;
		if (overtime < 0)
			return MS_EOperationStatus.PENDING;
		if (!m_Spawn.UpdateWarmupPlayers(m_Context.m_iMatchSequence, true))
		{
			if (overtime < PLAYER_GRACE_SECONDS)
				return MS_EOperationStatus.PENDING;
			PrintFormat("MS_WARMUP event=ended_without_all_players sequence=%1", m_Context.m_iMatchSequence, level: LogLevel.WARNING);
		}
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus BeginRetirement(out string reason)
	{
		m_bRetiring = true;
		m_Spawn.HoldForRetirement();
		m_Placement.CloseActiveScope();
		MS_GeoDeploymentComponent geo = MS_GeoDeploymentComponent.Cast(GetGame().GetGameMode().FindComponent(MS_GeoDeploymentComponent));
		if (geo) geo.ClearWarmupPresentation();
		if (!m_bSkipWarmup)
			m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_PREPARING,
				m_fDeadline, m_Context.m_sArenaId, m_Zone.GetActiveOverrideKey(), true);
		return PollRetirement(reason);
	}

	override MS_EOperationStatus PollRetirement(out string reason)
	{
		reason = "";
		if (!m_bRetiring) { reason = "warm-up retirement not started"; return MS_EOperationStatus.FAILED; }
		if (!m_Context.m_WarmupEntities.ReleaseVehicleOccupants()) return MS_EOperationStatus.PENDING;
		if (!m_Spawn.RetireAllPlayersForRoundStart(m_Context.m_iMatchSequence))
		{
			if (m_Spawn.GetTransitionRetireBarrierStatus() == MS_ETransitionRetireBarrierStatus.FAILED)
			{
				reason = m_Spawn.GetTransitionRetireBarrierFailureReason();
				return MS_EOperationStatus.FAILED;
			}
			return MS_EOperationStatus.PENDING;
		}
		MS_EOperationStatus cleanup = m_Spawn.PollWarmupBodyCleanupBeforeCombat(m_Context.m_iMatchSequence, reason);
		if (cleanup != MS_EOperationStatus.SUCCEEDED) return cleanup;
		if (!m_Spawn.PrepareRoundRoster(m_Context.m_iMatchSequence)) return MS_EOperationStatus.PENDING;
		if (!m_Zone.SetRuntimeAvailable(true)) { reason = "arena restore failed"; return MS_EOperationStatus.FAILED; }
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_STARTING, 0,
			m_Context.m_sArenaId, m_Zone.GetActiveOverrideKey(), true);
		return MS_EOperationStatus.SUCCEEDED;
	}

	override void Stop()
	{
		// The host owns admission and retirement across warmup and gameplay.
		// Releasing this service must not mutate a later mode's shared state.
		m_Context = null;
		m_Entry = null;
		m_State = null;
		m_Spawn = null;
		m_Placement = null;
		m_Zone = null;
	}
}
