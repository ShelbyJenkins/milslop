// Authority-only AL lifecycle. Owns preparation, deployment, timing and teardown;
// AL_TeamScoreComponent retains the replicated snapshot and score transactions.
class AL_MatchController
{
	protected AL_TeamScoreComponent m_Score;
	protected IEntity m_Owner;
	protected ResourceName m_rTestLifecycleConfig;
	protected bool m_bRunning;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected AL_BotPopulationComponent m_BotPopulation;
	protected static const int AL_MATCH_INIT_RETRY_MS = 100;
	protected static const int AL_MATCH_INIT_MAX_ATTEMPTS = 600;
	// A service gate still closed this long after prepare fails the match
	// with its name instead of waiting for the host's start timeout.
	protected static const float AL_SERVICES_TIMEOUT_MS = 60000;
	protected float m_fServicesDeadlineMs;
	protected string m_sServicesPending;
	protected int m_iStartDelaySeconds = 5;
	protected int m_iTimeLimitSeconds = 480;
	protected float m_fHostCompleteSeconds;
	protected bool m_bServicesReady;
	protected bool m_bHostTeardownBegun;
	protected bool m_bHostTeardownFinalized;
	protected ref MS_InitialHumanDeployment m_HumanDeployment;
	protected bool m_bCombatPlacementReady;
	protected bool m_bSpawnPlacementTransitionDelayed;
	protected float m_fNextSpawnPlacementBlockLogSeconds;
	protected int m_iInitializationAttempts;
	protected int m_iRoundStartRespawns;
	protected bool m_bLifecycleConfigurationResolved;
	protected bool m_bTestLifecycleConfigApplied;
	protected MS_SpawnLogic m_SpawnLogic;
	protected RV_PlayZoneComponent m_PlayZone;
	protected AL_RuntimeConfigComponent m_RuntimeConfig;
	protected MS_VoroSpawnAdapterComponent m_SpawnAdapter;
	protected ref MS_MatchContext m_HostContext;
	protected ref AL_SpawnZoneFlares m_SpawnZoneFlares = new AL_SpawnZoneFlares();
	protected ref AL_MatchLifecycleDiagnostics m_LifecycleDiagnostics;

	void AL_MatchController(AL_TeamScoreComponent score, IEntity owner, ResourceName testLifecycleConfig)
	{
		m_Score = score;
		m_Owner = owner;
		m_rTestLifecycleConfig = testLifecycleConfig;
		m_RuntimeConfig = AL_RuntimeConfigComponent.Cast(owner.FindComponent(AL_RuntimeConfigComponent));
	}

	void Start()
	{
		m_bRunning = true;
		m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		m_BotPopulation = AL_BotPopulationComponent.Cast(m_Owner.FindComponent(AL_BotPopulationComponent));
		m_PlayZone = RV_PlayZoneComponent.Cast(m_Owner.FindComponent(RV_PlayZoneComponent));
		m_SpawnAdapter = MS_VoroSpawnAdapterComponent.Cast(m_Owner.FindComponent(MS_VoroSpawnAdapterComponent));
	}

	//! The live match's owner for entities a modifier spawns.
	MS_MatchEntityRegistry GetMatchEntities() { return m_HostContext.m_Entities; }

	void Stop()
	{
		if (m_HostContext)
		{
			MS_DeploymentStateComponent deployment = MS_DeploymentStateComponent.GetInstance();
			if (deployment) deployment.ConfigureGameplay(null, 0, 0);
			if (m_SpawnLogic) m_SpawnLogic.CancelMatchGenerationCallbacks("game_end");
			if (m_SpawnAdapter) m_SpawnAdapter.CloseActiveScope();
			m_SpawnZoneFlares.Clear();
			if (m_PlayZone) m_PlayZone.SetRuntimeAvailable(true);
		}
		m_bRunning = false;
		if (m_LifecycleDiagnostics) m_LifecycleDiagnostics.Stop();
		m_LifecycleDiagnostics = null;
		if (GetGame()) GetGame().GetCallqueue().Remove(TryInitializeServices);
	}

	void ApplyServerConfiguration(AL_MatchServerConfig config)
	{
		// The accelerated lifecycle preset keeps its own start delay and time limit.
		if (m_bTestLifecycleConfigApplied)
			return;
		m_iStartDelaySeconds = config.startDelaySeconds;
		m_iTimeLimitSeconds = config.timeLimitSeconds;
	}

	bool IsDamageProbeInProgress()
	{
		return m_LifecycleDiagnostics && m_LifecycleDiagnostics.IsDamageProbeInProgress();
	}

	MS_ModeJoinInProgressState BuildHostJoinInProgressState()
	{
		return m_Score.BuildHostJoinInProgressState();
	}

	static bool ValidateHostContext(notnull MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		if (context.m_iMatchSequence <= 0 || context.m_iGeneration <= 0)
		{
			failureReason = "AL host context sequence or generation is invalid";
			return false;
		}
		if (context.m_iCompleteDurationMs < 0)
		{
			failureReason = "AL host complete duration cannot be negative";
			return false;
		}
		if (context.m_sPlaylistEntryId.IsEmpty() || context.m_sWorldId.IsEmpty()
			|| context.m_sArenaId.IsEmpty() || context.m_sModeId.IsEmpty()
			|| context.m_sRulesetId.IsEmpty())
		{
			failureReason = "AL host context identity is incomplete";
			return false;
		}
		return true;
	}

	MS_EOperationStatus HostBeginGameplay(
		MS_MatchContext context,
		out string failureReason,
		AL_Ruleset hosted = null)
	{
		failureReason = "";
		if (!m_bRunning || !context)
		{
			failureReason = "AL match controller or match context is unavailable";
			return MS_EOperationStatus.FAILED;
		}
		if (!ValidateHostContext(context, failureReason))
			return MS_EOperationStatus.FAILED;
		if (m_Score.IsInitialized())
		{
			failureReason = "AL still has an active match during prepare";
			return MS_EOperationStatus.FAILED;
		}
		if (m_HostContext)
		{
			failureReason = "AL already has a pending host prepare";
			return MS_EOperationStatus.FAILED;
		}

		ResetHostTeardownState();
		// The host owns this context for the match; AL only reads it.
		m_HostContext = context;
		m_Score.SelectRules(hosted);
		m_fHostCompleteSeconds = Math.Max(
			m_HostContext.m_iCompleteDurationMs / 1000.0,
			0
		);
		m_fServicesDeadlineMs = GetGame().GetWorld().GetWorldTime() + AL_SERVICES_TIMEOUT_MS;
		m_sServicesPending = "";
		return TryBeginHostGameplay(failureReason);
	}

	MS_EOperationStatus HostPollGameplay(out string failureReason)
	{
		return TryBeginHostGameplay(failureReason);
	}

	MS_EOperationStatus HostBeginStart(out string failureReason)
	{
		failureReason = "";
		if (!m_HostContext || !m_Score.IsInitialized()
			|| m_Score.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_STARTING)
		{
			failureReason = "AL gameplay start requires host preparation";
			return MS_EOperationStatus.FAILED;
		}

		float now = m_Score.GetSynchronizedTimeSeconds();
		m_fNextSpawnPlacementBlockLogSeconds = now + 5;
		BeginStarting(now);
		return EvaluateHostStartStatus(failureReason);
	}

	MS_EOperationStatus HostPollStart(out string failureReason)
	{
		failureReason = "";
		if (!m_HostContext || !m_Score.IsInitialized())
		{
			failureReason = "AL start lost its match state";
			return MS_EOperationStatus.FAILED;
		}

		float now = m_Score.GetSynchronizedTimeSeconds();
		if (!m_bCombatPlacementReady)
			BeginStarting(now);
		if (m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_STARTING
			&& m_bCombatPlacementReady && now >= m_Score.GetPhaseEndsAtSeconds())
		{
			TryBeginLive(now);
		}
		return EvaluateHostStartStatus(failureReason);
	}

	MS_EOperationStatus HostPollMatch(
		out MS_MatchResult result,
		out string failureReason)
	{
		result = null;
		failureReason = "";
		if (!m_Score.IsInitialized() || !m_HostContext)
		{
			failureReason = "AL live poll has no active match";
			return MS_EOperationStatus.FAILED;
		}

		float now = m_Score.GetSynchronizedTimeSeconds();
		if (m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_LIVE && now >= 0)
		{
			AL_RuleCompletion completion = m_Score.PollScoring(now);
			if (completion)
			{
				CompleteWithResult(completion);
				m_Score.PublishState();
			}
		}

		if (m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
			return MS_EOperationStatus.PENDING;
		if (m_Score.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
		{
			failureReason = "AL live poll observed an invalid phase";
			return MS_EOperationStatus.FAILED;
		}

		result = BuildHostResult();
		return MS_EOperationStatus.SUCCEEDED;
	}

	MS_EOperationStatus HostBeginTeardown(out string failureReason)
	{
		failureReason = "";
		if (m_bHostTeardownBegun) return MS_EOperationStatus.PENDING;
		m_bHostTeardownBegun = true;
		if (m_Score.IsInitialized() && m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE && m_LifecycleDiagnostics)
		{
			m_LifecycleDiagnostics.ValidateCompleteExit(m_Score.GetSynchronizedTimeSeconds());
			m_LifecycleDiagnostics.FinishLifecycleValidationIfReady();
		}
		// Keep actors until the host confirms shared retirement. Only stop
		// gameplay producers and subscriptions at this boundary.
		if (m_BotPopulation) m_BotPopulation.StopMatchPopulation();
		m_Score.StopScoring();
		return MS_EOperationStatus.PENDING;
	}

	MS_EOperationStatus HostPollTeardown(out string failureReason)
	{
		failureReason = "";
		if (!m_bHostTeardownBegun)
		{
			failureReason = "AL teardown requires authority and a preceding begin";
			return MS_EOperationStatus.FAILED;
		}
		if (!FinalizeHostTeardown(failureReason)) return MS_EOperationStatus.FAILED;
		return MS_EOperationStatus.SUCCEEDED;
	}

	void HostForceTeardown()
	{
		string ignoredFailure;
		HostBeginTeardown(ignoredFailure);
		FinalizeHostTeardown(ignoredFailure);
	}

	protected bool FinalizeHostTeardown(out string failureReason)
	{
		failureReason = "";
		if (m_bHostTeardownFinalized)
			return ValidateHostTeardownCleanup(failureReason);

		if (m_BotPopulation)
			m_BotPopulation.DeactivateGameplay(m_Score.GetMatchSequence());
		m_SpawnZoneFlares.Clear();
		if (m_PlayZone && !m_PlayZone.IsRuntimeAvailable()
			&& !m_PlayZone.SetRuntimeAvailable(true))
		{
			Print(
				"AL_MATCH event=teardown_playzone_restore_failed",
				LogLevel.ERROR
			);
		}
		if (m_RuntimeConfig) m_RuntimeConfig.DeactivateGameplay();
		if (m_LifecycleDiagnostics)
			m_LifecycleDiagnostics.CancelPendingProbes();
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TryInitializeServices);
		}
		m_Score.StopScoring();

		m_Score.ResetRound();
		m_HostContext = null;
		MS_DeploymentStateComponent deployment = MS_DeploymentStateComponent.GetInstance();
		if (deployment) deployment.ConfigureGameplay(null, 0, 0);
		m_Score.PublishState();
		m_bHostTeardownFinalized = true;
		return ValidateHostTeardownCleanup(failureReason);
	}

	protected bool ValidateHostTeardownCleanup(out string failureReason)
	{
		failureReason = "";
		if (m_PlayZone && !m_PlayZone.IsRuntimeAvailable())
		{
			failureReason = "AL could not release its play-zone query scope";
			return false;
		}
		return true;
	}

	protected void ResetHostTeardownState()
	{
		m_bHostTeardownBegun = false;
		m_bHostTeardownFinalized = false;
	}

	protected MS_EOperationStatus TryBeginHostGameplay(out string failureReason)
	{
		failureReason = "";
		if (!m_HostContext) { failureReason = "AL gameplay has no context"; return MS_EOperationStatus.FAILED; }
		if (m_Score.IsInitialized()) return MS_EOperationStatus.SUCCEEDED;
		if (m_BotPopulation) m_BotPopulation.ActivateGameplay();
		if (m_RuntimeConfig) m_RuntimeConfig.ActivateGameplay();
		if (m_RuntimeConfig && m_RuntimeConfig.HasStartupFailed())
		{
			failureReason = m_RuntimeConfig.GetStartupFailureReason();
			return MS_EOperationStatus.FAILED;
		}
		TryInitializeServices();
		if (!m_bServicesReady) return WaitForServices(failureReason);
		if (!ApplyHostPlaylistSelection(failureReason)) return MS_EOperationStatus.FAILED;
		if (!HasRequiredSaltLineTeams())
		{
			m_sServicesPending = "Salt Line teams";
			return WaitForServices(failureReason);
		}
		MS_DeploymentStateComponent deployment = MS_DeploymentStateComponent.GetInstance();
		if (!deployment)
		{
			failureReason = "AL gameplay requires MS_DeploymentStateComponent";
			return MS_EOperationStatus.FAILED;
		}
		deployment.ConfigureGameplay(m_BotPopulation, m_RuntimeConfig.GetRespawnDelaySeconds(),
			m_RuntimeConfig.GetRespawnBatchWindowMs(), m_Score.GetRules());
		if (!InitializeGameplay(m_Score.GetSynchronizedTimeSeconds(), m_HostContext.m_iMatchSequence))
		{
			failureReason = "AL could not initialize gameplay";
			return MS_EOperationStatus.FAILED;
		}
		return MS_EOperationStatus.SUCCEEDED;
	}

	protected MS_EOperationStatus WaitForServices(out string failureReason)
	{
		if (GetGame().GetWorld().GetWorldTime() < m_fServicesDeadlineMs)
			return MS_EOperationStatus.PENDING;
		failureReason = "AL services did not become ready: " + m_sServicesPending;
		return MS_EOperationStatus.FAILED;
	}

	protected bool ApplyHostPlaylistSelection(out string failureReason)
	{
		failureReason = "";
		if (!GetGame() || !GetGame().GetWorld())
		{
			failureReason = "AL playlist selection is missing its world";
			return false;
		}
		if (!m_SpawnLogic || !m_RuntimeConfig)
		{
			failureReason = "AL playlist selection is missing its configuration consumers";
			return false;
		}

		MS_CompiledArenaAuthoring arena;
		if (!MS_MatchupCompiler.FindArenaById(
			GetGame().GetWorld(),
			m_HostContext.m_sArenaId,
			arena,
			failureReason))
		{
			return false;
		}
		MS_CompiledMatchupAuthoring entry =
			arena.FindCompiledMatchupById(m_HostContext.m_sPlaylistEntryId);
		if (!entry)
		{
			failureReason = string.Format(
				"playlist_entry_not_found:%1:%2",
				m_HostContext.m_sArenaId,
				m_HostContext.m_sPlaylistEntryId
			);
			return false;
		}
		array<ref SL_TeamDefinition> teams = {};
		foreach (SL_TeamDefinition team : m_SaltLine.GetActiveTeamConfig())
			if (team && team.enabled) teams.Insert(team);
		if (!AL_TeamScorePolicy.ValidateSupportedRoster(teams, failureReason)
			|| !AL_FactionResourceValidation.ValidateHumanLoadouts(teams, failureReason)
			|| (m_BotPopulation && !m_BotPopulation.ValidateTeamCharacterResources(teams, failureReason)))
			return false;
		m_RuntimeConfig.SelectMatchup(AL_MatchupEntity.Cast(entry.m_Matchup), m_Score.GetRules());
		// The explicit accelerated lifecycle preset remains authoritative during
		// validation; ordinary matches resolve each duration independently.
		if (!m_bTestLifecycleConfigApplied)
		{
			m_iTimeLimitSeconds = entry.m_Matchup.ResolveTimeLimitSeconds(m_RuntimeConfig.GetTimeLimitSeconds());
		}
		if (!m_Score.SelectModifiers(entry.m_Matchup, failureReason)) return false;
		m_SpawnZoneFlares.SelectMatchup(entry, GetGame().GetWorld());
		PrintFormat(
			"AL_MATCH event=playlist_configured sequence=%1 generation=%2 entry=%3 teams=%4 timeLimitSeconds=%5 startDelaySeconds=%6 respawnDelaySeconds=%7 eliminationBonus=%8",
			m_HostContext.m_iMatchSequence,
			m_HostContext.m_iGeneration,
			m_HostContext.m_sPlaylistEntryId,
			entry.m_aTeams.Count(),
			m_iTimeLimitSeconds,
			m_iStartDelaySeconds,
			m_RuntimeConfig.GetRespawnDelaySeconds(),
			m_Score.GetEliminationBonus(),
			level: LogLevel.DEBUG
		);
		return true;
	}

	protected MS_EOperationStatus EvaluateHostStartStatus(
		out string failureReason)
	{
		failureReason = "";
		if (m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
			return MS_EOperationStatus.SUCCEEDED;
		if (m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING
			|| m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_STARTING)
		{
			// A failed round-start kill barrier can never complete this
			// transition. Surface the barrier's reason immediately instead of
			// returning PENDING until the host's generic start timeout.
			if (m_SpawnLogic
				&& m_SpawnLogic.IsTransitionRetireBarrierFor(
					m_Score.GetMatchSequence(),
					"round_start_warmup_retire")
				&& m_SpawnLogic.GetTransitionRetireBarrierStatus()
					== MS_ETransitionRetireBarrierStatus.FAILED)
			{
				failureReason =
					m_SpawnLogic.GetTransitionRetireBarrierFailureReason();
				if (failureReason.IsEmpty())
					failureReason = "AL round-start kill barrier failed";
				return MS_EOperationStatus.FAILED;
			}
			return MS_EOperationStatus.PENDING;
		}

		failureReason = "AL entered an invalid phase while starting";
		return MS_EOperationStatus.FAILED;
	}

	protected MS_MatchResult BuildHostResult()
	{
		if (!m_HostContext)
			return null;

		MS_MatchResult result = new MS_MatchResult();
		result.m_eCompletionReason = MS_EMatchCompletionReason.MODE_COMPLETED;
		if (m_Score.GetCompletionReason() == AL_EMatchCompletionReason.AL_MATCH_COMPLETION_TIMEOUT)
			result.m_eCompletionReason = MS_EMatchCompletionReason.TIME_LIMIT;
		result.m_iMatchSequence = m_HostContext.m_iMatchSequence;
		result.m_iGeneration = m_HostContext.m_iGeneration;
		result.m_sPlaylistEntryId = m_HostContext.m_sPlaylistEntryId;
		result.m_sWorldId = m_HostContext.m_sWorldId;
		result.m_sArenaId = m_HostContext.m_sArenaId;
		result.m_sModeId = m_HostContext.m_sModeId;
		result.m_sRulesetId = m_HostContext.m_sRulesetId;
		if (!m_Score.IsMatchDraw() && !m_Score.GetWinningTeam().IsEmpty())
			result.m_aWinnerIds.Insert(m_Score.GetWinningTeam());
		array<string> teamKeys = {};
		m_Score.CollectScoredTeamKeys(teamKeys);
		foreach (string teamKey : teamKeys)
			result.m_aMetrics.Insert(MS_ResultMetric.Create(teamKey, "score", m_Score.GetTeamScore(teamKey)));
		string draw = "0";
		if (m_Score.IsMatchDraw()) draw = "1";
		result.m_aSummaryValues.Insert(MS_StateValue.Create("draw", draw));
		return result;
	}

	protected bool ApplyRequestedLifecycleConfig()
	{
		bool testConfigRequested = System.IsCLIParam("alUseTestLifecycleConfig")
			|| System.IsCLIParam("alValidateMatchLifecycle");
		if (!testConfigRequested)
		{
			m_bTestLifecycleConfigApplied = false;
			string source = "authored";
			string configId = "production";
			if (m_RuntimeConfig && m_RuntimeConfig.IsReady())
			{
				source = m_RuntimeConfig.GetConfigSource();
				configId = m_RuntimeConfig.GetConfigId();
			}
			PrintFormat(
				"AL_MATCH event=lifecycle_config source=%1 id=%2 startDelaySeconds=%3 timeLimitSeconds=%4 eliminationBonus=%5",
				source,
				configId,
				m_iStartDelaySeconds,
				m_iTimeLimitSeconds,
				m_Score.GetEliminationBonus(),
				level: LogLevel.DEBUG
			);
			return true;
		}

		if (m_rTestLifecycleConfig == "")
		{
			Print(
				"AL_MATCH event=lifecycle_config_rejected source=test reason=missing_resource",
				LogLevel.ERROR
			);
			return false;
		}

		AL_MatchLifecycleConfig config =
			SCR_ConfigHelperT<AL_MatchLifecycleConfig>.GetConfigObject(
				m_rTestLifecycleConfig
			);
		if (!config)
		{
			PrintFormat(
				"AL_MATCH event=lifecycle_config_rejected source=test reason=load_failed resource=%1",
				m_rTestLifecycleConfig,
				level: LogLevel.ERROR
			);
			return false;
		}

		bool valid = config.m_sSchemaVersion
			== AL_MatchLifecycleConfig.SCHEMA_VERSION
			&& !config.m_sConfigId.IsEmpty()
			&& config.m_iStartDelaySeconds >= 0
			&& config.m_iStartDelaySeconds <= 60
			&& config.m_iTimeLimitSeconds >= 1
			&& config.m_iTimeLimitSeconds <= 7200;
		if (!valid)
		{
			PrintFormat(
				"AL_MATCH event=lifecycle_config_rejected source=test reason=invalid_values resource=%1 schema=%2 id=%3 startDelaySeconds=%4 timeLimitSeconds=%5",
				m_rTestLifecycleConfig,
				config.m_sSchemaVersion,
				config.m_sConfigId,
				config.m_iStartDelaySeconds,
				config.m_iTimeLimitSeconds,
				level: LogLevel.ERROR
			);
			return false;
		}

		m_iStartDelaySeconds = config.m_iStartDelaySeconds;
		m_iTimeLimitSeconds = config.m_iTimeLimitSeconds;
		m_bTestLifecycleConfigApplied = true;
		PrintFormat(
			"AL_MATCH event=lifecycle_config source=test id=%1 startDelaySeconds=%2 timeLimitSeconds=%3 resource=%4",
			config.m_sConfigId,
			m_iStartDelaySeconds,
			m_iTimeLimitSeconds,
			m_rTestLifecycleConfig,
			level: LogLevel.DEBUG
		);
		return true;
	}

	protected void TryInitializeServices()
	{
		if (!m_bRunning || m_bServicesReady || !m_HostContext)
			return;
		if (m_RuntimeConfig && m_RuntimeConfig.HasStartupFailed())
			return;

		if (!m_RuntimeConfig || !m_RuntimeConfig.IsReady())
		{
			m_sServicesPending = "AL runtime configuration";
			if (m_RuntimeConfig)
				m_sServicesPending += " (" + m_RuntimeConfig.GetStartupPendingReason() + ")";
			GetGame().GetCallqueue().CallLater(
				TryInitializeServices,
				AL_MATCH_INIT_RETRY_MS,
				false
			);
			return;
		}

		if (!m_bLifecycleConfigurationResolved)
		{
			if (!ApplyRequestedLifecycleConfig())
			{
				Print(
					"AL_MATCH event=initialization_blocked reason=lifecycle_config_rejected",
					LogLevel.ERROR
				);
				m_sServicesPending = "lifecycle configuration was rejected";
				return;
			}
			m_bLifecycleConfigurationResolved = true;
		}

		if (!m_SaltLine)
			m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		if (!m_BotPopulation && m_Owner)
		{
			m_BotPopulation = AL_BotPopulationComponent.Cast(
				m_Owner.FindComponent(AL_BotPopulationComponent)
			);
		}
		if (!m_PlayZone && m_Owner)
		{
			m_PlayZone = RV_PlayZoneComponent.Cast(
				m_Owner.FindComponent(RV_PlayZoneComponent)
			);
		}
		if (!m_SpawnAdapter && m_Owner)
		{
			m_SpawnAdapter = MS_VoroSpawnAdapterComponent.Cast(
				m_Owner.FindComponent(MS_VoroSpawnAdapterComponent)
			);
		}
		if (!m_SpawnLogic)
		{
			SCR_RespawnSystemComponent respawnSystem =
				SCR_RespawnSystemComponent.GetInstance();
			if (respawnSystem)
				m_SpawnLogic = MS_SpawnLogic.Cast(respawnSystem.GetSpawnLogic());
		}

		bool saltLineReady = m_SaltLine && m_SaltLine.IsServerAuthoritative();
		bool playZoneReady = m_PlayZone && m_PlayZone.IsReady();
		bool humanVoroReady = m_SpawnAdapter && m_SpawnAdapter.IsHumanReady();
		bool coreServicesReady = saltLineReady && m_SpawnLogic
			&& playZoneReady && humanVoroReady;
		if (!coreServicesReady)
		{
			m_sServicesPending = string.Format("saltLine=%1 spawnLogic=%2 playZone=%3 humanVoro=%4",
				saltLineReady, m_SpawnLogic != null, playZoneReady, humanVoroReady);
			m_iInitializationAttempts++;
			// Repeat every 60 attempts after the cap: a persistently false gate
			// must stay visible in the log, and the per-gate values name it.
			if (m_iInitializationAttempts >= AL_MATCH_INIT_MAX_ATTEMPTS
				&& (m_iInitializationAttempts == AL_MATCH_INIT_MAX_ATTEMPTS
					|| (m_iInitializationAttempts % 60) == 0))
			{
				PrintFormat(
					"AL_MATCH event=initialization_waiting attempts=%1 saltLine=%2 spawnLogic=%3 playZone=%4 humanVoro=%5",
					m_iInitializationAttempts,
					saltLineReady,
					m_SpawnLogic != null,
					playZoneReady,
					humanVoroReady,
					level: LogLevel.WARNING
				);
			}

			int retryDelay = AL_MATCH_INIT_RETRY_MS;
			if (m_iInitializationAttempts >= AL_MATCH_INIT_MAX_ATTEMPTS)
				retryDelay = 1000;
			GetGame().GetCallqueue().CallLater(
				TryInitializeServices,
				retryDelay,
				false
			);
			return;
		}

		m_Score.SetScoringServices(m_SaltLine, m_BotPopulation);
		m_bServicesReady = true;
	}

	protected bool HasRequiredSaltLineTeams()
	{
		if (!m_SaltLine || !m_SaltLine.IsServerAuthoritative())
			return false;

		int enabledTeamCount;
		array<ref SL_TeamDefinition> teams = m_SaltLine.GetActiveTeamConfig();
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || !team.enabled)
				continue;
			if (team.teamKey.IsEmpty()
				|| team.displayName.IsEmpty())
			{
				return false;
			}
			enabledTeamCount++;
		}

		return enabledTeamCount >= AL_TeamScorePolicy.MIN_TEAMS
			&& enabledTeamCount <= AL_TeamScorePolicy.MAX_TEAMS
			&& m_Score.HasConfiguredTeamDisplayMetadata();
	}

	protected string ResolveCombatArenaKey()
	{
		string zoneId = m_PlayZone.GetActiveZoneId();
		if (!m_HostContext)
			return zoneId;
		return MS_MatchupCompiler.BuildCombatArenaKey(
			m_HostContext.m_sPlaylistEntryId
		);
	}

	protected bool InitializeGameplay(float now, int matchSequence)
	{
		if (now < 0 || matchSequence <= 0
			|| !m_Score.InitializeRound(matchSequence, m_HostContext.m_sArenaId,
				m_HostContext.m_sPlaylistEntryId, m_PlayZone.GetActiveOverrideKey(), Math.Max(m_iTimeLimitSeconds, 1), now)) return false;
		m_iRoundStartRespawns = 0;
		m_HumanDeployment = new MS_InitialHumanDeployment(m_SpawnLogic, m_SpawnAdapter, matchSequence);
		m_bCombatPlacementReady = false;
		m_bSpawnPlacementTransitionDelayed = false;
		if (System.IsCLIParam("alValidateMatchLifecycle"))
		{
			if (!m_LifecycleDiagnostics)
				m_LifecycleDiagnostics = new AL_MatchLifecycleDiagnostics(m_Score, m_SaltLine, m_SpawnLogic, m_BotPopulation, m_PlayZone, m_SpawnAdapter);
			if (!m_LifecycleDiagnostics.Arm(m_bTestLifecycleConfigApplied, m_iStartDelaySeconds, m_iTimeLimitSeconds, m_fHostCompleteSeconds))
				return false;
		}
		m_Score.StartScoring();
		m_Score.PublishState();
		return true;
	}

	protected void BeginStarting(float now)
	{
		if (now < 0 || m_Score.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_STARTING || m_bCombatPlacementReady)
			return;
		if (!m_PlayZone || !m_PlayZone.IsRuntimeAvailable() || !m_PlayZone.IsReady())
		{
			LogPlacementBlock("start_blocked", 0, now, "play_zone_not_ready");
			return;
		}

		VDEP_ESpawnFailure failure;
		if (!m_HumanDeployment.Begin(ResolveCombatArenaKey(), m_PlayZone.GetActiveZoneId(), failure))
		{
			if (now >= m_fNextSpawnPlacementBlockLogSeconds)
				LogPlacementBlock("start_blocked", 0, now, typename.EnumToString(VDEP_ESpawnFailure, failure));
			return;
		}
		m_HumanDeployment.Issue();
		int blockingPlayerId;
		if (!m_HumanDeployment.AreCommitted(blockingPlayerId))
		{
			LogPlacementBlock("start_blocked", blockingPlayerId, now);
			return;
		}

		// Gameplay's delay begins only after the initial human placement barrier.
		m_iRoundStartRespawns = m_SpawnLogic.GetRoundStartIssuedCount(m_Score.GetMatchSequence());
		m_bCombatPlacementReady = true;
		m_Score.SetPhase(MS_EMatchPhase.MS_MATCH_PHASE_STARTING, now, now + Math.Max(m_iStartDelaySeconds, 0));
		m_fNextSpawnPlacementBlockLogSeconds = Math.Max(m_fNextSpawnPlacementBlockLogSeconds, m_Score.GetPhaseEndsAtSeconds());
		if (m_BotPopulation)
		{
			m_BotPopulation.ActivateGeneration(m_HostContext);
			m_BotPopulation.BeginStartingPopulation(m_Score.GetMatchSequence());
		}
		m_SpawnZoneFlares.Drop(m_SaltLine, m_Score.GetMatchSequence());
		m_Score.RebaselineAllDamageSubjects(true);
		m_Score.PublishState();
		if (m_LifecycleDiagnostics)
			m_LifecycleDiagnostics.ValidateStartingEntry(m_iRoundStartRespawns, m_Score.GetRoundTimeLimitSeconds());
		PrintFormat("AL_MATCH event=starting sequence=%1 startsAt=%2 liveAt=%3 roundStartRespawns=%4 scoring=0",
			m_Score.GetMatchSequence(), now, m_Score.GetPhaseEndsAtSeconds(), m_iRoundStartRespawns, level: LogLevel.DEBUG);
	}

	protected void TryBeginLive(float observedAt)
	{
		int blockingPlayerId;
		if (!m_HumanDeployment.AreCommitted(blockingPlayerId))
		{
			m_bSpawnPlacementTransitionDelayed = true;
			LogPlacementBlock("live_blocked", blockingPlayerId, observedAt);
			return;
		}

		float exactStart = m_Score.GetPhaseEndsAtSeconds();
		if (m_bSpawnPlacementTransitionDelayed)
			exactStart = observedAt;

		if (m_LifecycleDiagnostics)
			m_LifecycleDiagnostics.ValidateStartingExit(exactStart);
		// STARTING damage never scores and must not affect the first LIVE damage
		// baseline. The match clock begins only after this reset.
		m_Score.RebaselineAllDamageSubjects(true);
		m_Score.SetPhase(MS_EMatchPhase.MS_MATCH_PHASE_LIVE, exactStart, exactStart + m_Score.GetRoundTimeLimitSeconds());
		m_Score.BeginLiveModifiers(exactStart);
		m_bSpawnPlacementTransitionDelayed = false;
		if (m_BotPopulation)
			m_BotPopulation.BeginLivePopulation(m_Score.GetMatchSequence());
		m_Score.RunFractionalInputValidation();
		m_Score.PublishState();
		if (m_LifecycleDiagnostics)
			m_LifecycleDiagnostics.ValidateLiveEntry(m_Score.GetRoundTimeLimitSeconds());
		PrintFormat(
			"AL_MATCH event=live sequence=%1 startsAt=%2 deadline=%3 roundStartRespawns=%4",
			m_Score.GetMatchSequence(),
			m_Score.GetPhaseStartedAtSeconds(),
			m_Score.GetPhaseEndsAtSeconds(),
			m_iRoundStartRespawns,
			level: LogLevel.DEBUG
		);
	}

	protected void LogPlacementBlock(string eventName, int playerId, float now, string reason = "")
	{
		if (now < m_fNextSpawnPlacementBlockLogSeconds) return;
		m_fNextSpawnPlacementBlockLogSeconds = now + 5;
		if (reason.IsEmpty()) reason = m_HumanDeployment.GetBlockReason(playerId);
		string countdown;
		if (m_bCombatPlacementReady) countdown = string.Format(" configuredLiveAt=%1", m_Score.GetPhaseEndsAtSeconds());
		PrintFormat("AL_MATCH event=%1 entry=%2 sequence=%3 playerId=%4 reason=%5%6 observedAt=%7",
			eventName, m_HostContext.m_sPlaylistEntryId, m_Score.GetMatchSequence(), playerId, reason, countdown, now, level: LogLevel.WARNING);
	}

	protected void CompleteWithResult(AL_RuleCompletion completion)
	{
		float completedAt = completion.m_fCompletedAt;
		if (m_Score.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
			return;

		if (m_LifecycleDiagnostics)
			m_LifecycleDiagnostics.ValidateLiveExit(completion, m_Score.GetRoundTimeLimitSeconds());
		m_Score.SetPhase(MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE, completedAt, completedAt + Math.Max(m_fHostCompleteSeconds, 0));
		if (m_BotPopulation)
			m_BotPopulation.CancelPendingSpawns();
		m_Score.SetResult(completion);
		if (m_LifecycleDiagnostics)
			m_LifecycleDiagnostics.ValidateCompleteEntry(completion);

		PrintFormat(
			"AL_MATCH event=complete reason=%6 winner=%1 draw=%2 completedAt=%3 hostTeardownAt=%4 scores=%5",
			m_Score.GetTeamDisplayName(m_Score.GetWinningTeam()),
			m_Score.IsMatchDraw(),
			completedAt,
			m_Score.GetPhaseEndsAtSeconds(),
			m_Score.DescribeTeamScores(),
			CompletionReasonName(m_Score.GetCompletionReason())
		);
	}

	protected string CompletionReasonName(AL_EMatchCompletionReason reason)
	{
		if (reason == AL_EMatchCompletionReason.AL_MATCH_COMPLETION_TIMEOUT) return "timeout";
		return "objective";
	}
}
