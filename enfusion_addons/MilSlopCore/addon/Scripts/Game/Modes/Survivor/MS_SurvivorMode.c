class MS_SurvivorModeModule : MS_EnvironmentModeModule
{
	protected MS_SurvivorComponent m_Gameplay;
	protected MS_DeploymentStateComponent m_State;
	protected ref MS_InitialHumanDeployment m_Humans;

	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		MS_CompiledArenaAuthoring arena;
		if (!MS_MatchupCompiler.FindArenaById(GetGame().GetWorld(), m_Context.m_sArenaId, arena, failureReason))
			return MS_EOperationStatus.FAILED;
		MS_CompiledMatchupAuthoring entry = arena.FindCompiledMatchupById(m_Context.m_sPlaylistEntryId);
		IEntity owner = GetGame().GetGameMode();
		m_Gameplay = MS_SurvivorComponent.Cast(owner.FindComponent(MS_SurvivorComponent));
		m_State = MS_DeploymentStateComponent.GetInstance();
		MS_VoroSpawnAdapterComponent placement = MS_VoroSpawnAdapterComponent.Cast(owner.FindComponent(MS_VoroSpawnAdapterComponent));
		MS_SpawnLogic spawn = MS_SpawnLogic.Cast(SCR_RespawnSystemComponent.GetInstance().GetSpawnLogic());
		if (!entry || !m_Gameplay || !m_State || !placement || !spawn)
		{
			failureReason = "survivor_deployment_services_unavailable";
			return MS_EOperationStatus.FAILED;
		}
		if (!m_Gameplay.Begin(m_Context, entry, failureReason)) return MS_EOperationStatus.FAILED;
		MS_SurvivorMatchupEntity matchup = MS_SurvivorMatchupEntity.Cast(entry.m_Matchup);
		m_State.ConfigureGameplay(m_Gameplay, matchup.m_iRespawnSeconds, 0, new MS_SurvivorDeploymentPolicy(m_Gameplay));
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_STARTING, 0, m_Context.m_sArenaId, m_Gameplay.GetBoundaryOverrideKey());
		MS_BotIdentityConsumerComponent identity = MS_BotIdentityConsumerComponent.Cast(owner.FindComponent(MS_BotIdentityConsumerComponent));
		if (identity) identity.SetBotProvider(m_Gameplay);
		m_Humans = new MS_InitialHumanDeployment(spawn, placement, m_Context.m_iMatchSequence);
		VDEP_ESpawnFailure failure;
		if (!m_Humans.Begin(MS_MatchupCompiler.BuildCombatArenaKey(m_Context.m_sPlaylistEntryId), m_Context.m_sArenaId, failure))
		{
			failureReason = "survivor_spawn_scope_failed:" + typename.EnumToString(VDEP_ESpawnFailure, failure);
			return MS_EOperationStatus.FAILED;
		}
		return PollStart(failureReason);
	}

	override MS_EOperationStatus PollStart(out string failureReason)
	{
		m_Humans.Issue();
		m_Gameplay.Tick();
		if (!m_Humans.AreCommitted() || !m_Gameplay.IsPopulationReady()) return MS_EOperationStatus.PENDING;
		return MS_EOperationStatus.SUCCEEDED;
	}

	// The round clock can follow the wall, which starts with the environment.
	override bool GoLive(out string failureReason)
	{
		return super.GoLive(failureReason) && m_Gameplay.StartRound(failureReason);
	}

	override MS_EOperationStatus PollMatch(out MS_MatchResult result, out string failureReason)
	{
		result = null;
		m_Gameplay.Tick();
		if (!m_Gameplay.ShouldFinish()) return MS_EOperationStatus.PENDING;
		result = m_Gameplay.FinishRound();
		return MS_EOperationStatus.SUCCEEDED;
	}

	override void ForceTeardown()
	{
		if (m_Gameplay) m_Gameplay.Stop();
		MS_BotIdentityConsumerComponent identity = MS_BotIdentityConsumerComponent.Cast(GetGame().GetGameMode().FindComponent(MS_BotIdentityConsumerComponent));
		if (identity) identity.SetBotProvider(null);
		super.ForceTeardown();
	}
}
