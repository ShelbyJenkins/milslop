// Opt-in attended lifecycle checks and damage probes. The AL match controller
// owns this object only for -alValidateMatchLifecycle. It reads current match
// state through the public API and owns its own probe callback and counters.
[BaseContainerProps(configRoot: true)]
class AL_MatchLifecycleConfig
{
	static const string SCHEMA_VERSION = "2";

	[Attribute("", UIWidgets.EditBox, "Lifecycle configuration schema version.")]
	string m_sSchemaVersion;

	[Attribute("", UIWidgets.EditBox, "Stable diagnostic identifier for this lifecycle preset.")]
	string m_sConfigId;

	[Attribute("3", UIWidgets.EditBox, "Damage-enabled, non-scoring STARTING duration in seconds.", "0 60 1")]
	int m_iStartDelaySeconds;

	[Attribute("60", UIWidgets.EditBox, "LIVE duration in seconds.", "1 7200 1")]
	int m_iTimeLimitSeconds;

}

class AL_MatchLifecycleDiagnostics
{
	protected static const int AL_LIFECYCLE_VALIDATION_PROBE_RETRY_MS = 100;
	protected static const int AL_LIFECYCLE_VALIDATION_SETUP_POLL_MS = 250;
	protected static const int AL_LIFECYCLE_VALIDATION_SETUP_TIMEOUT_MS = 180000;
	// Consecutive complete heats after client readiness. Full playlist coverage
	// is checked separately by the Everon runtime validator.
	protected static const int AL_LIFECYCLE_VALIDATION_REQUIRED_CYCLES = 3;
	protected static const float AL_LIFECYCLE_VALIDATION_TIME_EPSILON = 0.01;
	protected static const float AL_LIFECYCLE_VALIDATION_PROBE_DAMAGE = 1.0;

	// Weak references: the match controller owns this helper.
	protected AL_TeamScoreComponent m_Score;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected MS_SpawnLogic m_SpawnLogic;
	protected AL_BotPopulationComponent m_BotPopulation;
	protected RV_PlayZoneComponent m_PlayZone;
	protected MS_VoroSpawnAdapterComponent m_SpawnAdapter;
	protected bool m_bTestLifecycleConfigApplied;
	protected int m_iStartDelaySeconds;
	protected int m_iTimeLimitSeconds;
	protected float m_fHostCompleteSeconds;
	protected bool m_bLifecycleValidationActive;
	protected bool m_bLifecycleValidationSetupPending;
	protected float m_fLifecycleValidationSetupDeadlineMs;
	protected int m_iLifecycleValidationReadySequence;
	protected int m_iLifecycleValidationReadyPlayerId;
	protected PlayerController m_LifecycleValidationReadyController;
	protected bool m_bLifecycleValidationSummaryEmitted;
	protected bool m_bLifecycleValidationDamageProbeInProgress;
	protected bool m_bLifecycleValidationStartingProbeAttempted;
	protected bool m_bLifecycleValidationStartingProbePassed;
	protected int m_iLifecycleValidationFailureCount;
	protected int m_iLifecycleValidationFirstSequence;
	protected int m_iLifecycleValidationLastSequence;
	protected int m_iLifecycleValidationCompletedCycles;
	protected ref map<string, int> m_mStartingScores = new map<string, int>();
	protected ref map<string, int> m_mCompleteScores = new map<string, int>();
	protected string m_sLifecycleValidationCompleteWinningTeam;
	protected bool m_bLifecycleValidationCompleteDraw;
	protected int m_iLifecycleValidationCompleteReason;
	protected float m_fLifecycleValidationStartingClockSeconds;

	void AL_MatchLifecycleDiagnostics(
		AL_TeamScoreComponent score,
		SL_TeamSelectionComponent saltLine,
		MS_SpawnLogic spawnLogic,
		AL_BotPopulationComponent botPopulation,
		RV_PlayZoneComponent playZone,
		MS_VoroSpawnAdapterComponent spawnAdapter)
	{
		m_Score = score;
		m_SaltLine = saltLine;
		m_SpawnLogic = spawnLogic;
		m_BotPopulation = botPopulation;
		m_PlayZone = playZone;
		m_SpawnAdapter = spawnAdapter;
	}

	protected void CaptureScores(notnull map<string, int> scores)
	{
		scores.Clear();
		array<string> keys = {};
		m_Score.CollectScoredTeamKeys(keys);
		foreach (string key : keys)
			scores.Set(key, m_Score.GetTeamScore(key));
	}

	protected bool ScoresMatch(notnull map<string, int> scores)
	{
		array<string> keys = {};
		m_Score.CollectScoredTeamKeys(keys);
		if (keys.Count() != scores.Count())
			return false;
		foreach (string key : keys)
		{
			if (!scores.Contains(key) || scores.Get(key) != m_Score.GetTeamScore(key))
				return false;
		}
		return true;
	}

	bool IsDamageProbeInProgress()
	{
		return m_bLifecycleValidationDamageProbeInProgress;
	}

	// Host teardown cancels the current probe but preserves multi-heat results.
	void CancelPendingProbes()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RunStartingDamageProbe);
	}

	void Stop()
	{
		CancelPendingProbes();
		if (GetGame())
			GetGame().GetCallqueue().Remove(PollLifecycleValidationReadiness);
		m_bLifecycleValidationSetupPending = false;
		m_LifecycleValidationReadyController = null;
		m_bLifecycleValidationActive = false;
	}

	bool Arm(
		bool testConfigApplied,
		int startDelaySeconds,
		int timeLimitSeconds,
		float hostCompleteSeconds)
	{
		m_bTestLifecycleConfigApplied = testConfigApplied;
		m_iStartDelaySeconds = startDelaySeconds;
		m_iTimeLimitSeconds = timeLimitSeconds;
		m_fHostCompleteSeconds = hostCompleteSeconds;
		if (m_bLifecycleValidationSetupPending
			|| m_bLifecycleValidationActive || m_bLifecycleValidationSummaryEmitted)
			return true;

		if (!System.IsCLIParam("alValidateMatchLifecycle"))
			return true;

		bool canonical = m_bTestLifecycleConfigApplied
			&& m_iStartDelaySeconds == 3
			&& m_iTimeLimitSeconds == 60
			&& m_fHostCompleteSeconds == 10;
		if (!canonical)
		{
			PrintFormat(
				"AL_LIFECYCLE_VALIDATION event=armed result=FAIL reason=canonical_test_config_required testConfigApplied=%1 startDelaySeconds=%2 timeLimitSeconds=%3 hostCompleteSeconds=%4",
				m_bTestLifecycleConfigApplied,
				m_iStartDelaySeconds,
				m_iTimeLimitSeconds,
				m_fHostCompleteSeconds,
				level: LogLevel.ERROR
			);
			return false;
		}

		// Initialization and the setup heat run normally. A lobby hold prevents
		// the very services and possession that this readiness check needs.
		m_bLifecycleValidationSetupPending = true;
		m_fLifecycleValidationSetupDeadlineMs = GetGame().GetWorld().GetWorldTime()
			+ AL_LIFECYCLE_VALIDATION_SETUP_TIMEOUT_MS;
		GetGame().GetCallqueue().CallLater(
			PollLifecycleValidationReadiness, AL_LIFECYCLE_VALIDATION_SETUP_POLL_MS, true);
		PrintFormat("AL_LIFECYCLE_VALIDATION event=armed result=PASS cycles=%1 measurement=pending",
			AL_LIFECYCLE_VALIDATION_REQUIRED_CYCLES);
		return true;
	}

	protected void PollLifecycleValidationReadiness()
	{
		if (!m_bLifecycleValidationSetupPending || !GetGame())
			return;

		if (GetGame().GetWorld().GetWorldTime() >= m_fLifecycleValidationSetupDeadlineMs)
		{
			string reason = "client_readiness_timeout";
			if (m_iLifecycleValidationReadySequence > 0)
				reason = "next_preparing_timeout";
			Stop();
			m_bLifecycleValidationSummaryEmitted = true;
			PrintFormat(
				"AL_LIFECYCLE_VALIDATION event=summary result=FAIL status=incomplete reason=%1 cycles=0 firstSequence=0 finalSequence=%2 failures=1",
				reason, m_Score.GetMatchSequence(), level: LogLevel.ERROR);
			return;
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;
		if (m_iLifecycleValidationReadySequence > 0)
		{
			if (m_LifecycleValidationReadyController
				&& playerManager.GetPlayerController(m_iLifecycleValidationReadyPlayerId)
					== m_LifecycleValidationReadyController)
			{
				return;
			}
			PrintFormat(
				"AL_LIFECYCLE_VALIDATION event=setup_ready_lost playerId=%1 sequence=%2 reason=connection_changed",
				m_iLifecycleValidationReadyPlayerId, m_Score.GetMatchSequence());
			m_iLifecycleValidationReadySequence = 0;
			m_LifecycleValidationReadyController = null;
		}

		int playerId;
		SCR_DamageManagerComponent damageManager;
		if (!FindLifecycleValidationPlayerHitZone(playerId, damageManager, true))
			return;
		m_iLifecycleValidationReadyPlayerId = playerId;
		m_LifecycleValidationReadyController = playerManager.GetPlayerController(playerId);
		m_iLifecycleValidationReadySequence = m_Score.GetMatchSequence();
		PrintFormat(
			"AL_LIFECYCLE_VALIDATION event=setup_ready playerId=%1 sequence=%2 metadataReady=1 authoritativePossession=1 measurement=next_al_gameplay",
			playerId, m_iLifecycleValidationReadySequence);
	}

	protected void BeginLifecycleValidationIfReady()
	{
		if (!m_bLifecycleValidationSetupPending)
			return;
		PollLifecycleValidationReadiness();
		if (!m_bLifecycleValidationSetupPending
			|| m_iLifecycleValidationReadySequence <= 0
			|| m_Score.GetMatchSequence() <= m_iLifecycleValidationReadySequence)
		{
			return;
		}

		// The same connection proved metadata delivery and possession in setup.
		// Measure the next AL gameplay generation after the setup heat.
		m_bLifecycleValidationSetupPending = false;
		m_bLifecycleValidationActive = true;
		m_LifecycleValidationReadyController = null;
		GetGame().GetCallqueue().Remove(PollLifecycleValidationReadiness);
		PrintFormat(
			"AL_LIFECYCLE_VALIDATION event=measurement_started sequence=%1 setupReadySequence=%2 playerId=%3 setupExcluded=1",
			m_Score.GetMatchSequence(), m_iLifecycleValidationReadySequence,
			m_iLifecycleValidationReadyPlayerId);
	}

	void RecordLifecycleValidation(
		string checkpoint,
		bool passed,
		string details)
	{
		if (!m_bLifecycleValidationActive)
			return;

		string result = "PASS";
		LogLevel resultLevel = LogLevel.NORMAL;
		if (!passed)
		{
			result = "FAIL";
			resultLevel = LogLevel.ERROR;
			m_iLifecycleValidationFailureCount++;
		}

		PrintFormat(
			"AL_LIFECYCLE_VALIDATION checkpoint=%1 result=%2 sequence=%3 phase=%4 details=%5",
			checkpoint,
			result,
			m_Score.GetMatchSequence(),
			m_Score.GetMatchPhaseName(m_Score.GetMatchPhase()),
			details,
			level: resultLevel
		);
	}

	protected bool IsLifecycleValidationTimeEqual(float first, float second)
	{
		return Math.AbsFloat(first - second)
			<= AL_LIFECYCLE_VALIDATION_TIME_EPSILON;
	}

	protected bool AreLifecycleBotsAbsent()
	{
		return !m_BotPopulation
			|| (!m_BotPopulation.IsLivePopulationEnabled()
				&& m_BotPopulation.GetManagedLivingBotCount() == 0);
	}

	protected bool IsLifecycleBotPopulationLive()
	{
		return m_BotPopulation && m_BotPopulation.IsLivePopulationEnabled();
	}

	protected int GetLifecycleLivingBotCount()
	{
		if (!m_BotPopulation)
			return 0;
		return m_BotPopulation.GetManagedLivingBotCount();
	}

	protected bool IsLifecycleBotLiveStateSatisfied()
	{
		if (!m_BotPopulation
			|| !m_BotPopulation.IsActiveForGeneration(m_Score.GetMatchSequence()))
		{
			return true;
		}
		return m_BotPopulation.IsLivePopulationEnabled();
	}

	protected string GetLifecycleBotAvailability()
	{
		if (!m_BotPopulation)
			return "component_absent";
		return m_BotPopulation.GetAvailabilityStateName();
	}

	protected bool InspectConnectedPlayerDamageHandling(
		bool expectedEnabled,
		out int controlledPlayers,
		out int checkedPlayers,
		out int mismatches)
	{
		controlledPlayers = 0;
		checkedPlayers = 0;
		mismatches = 0;
		if (!GetGame())
			return false;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			IEntity playerEntity = playerManager.GetPlayerControlledEntity(playerId);
			if (!playerEntity)
				continue;

			controlledPlayers++;
			SCR_DamageManagerComponent damageManager =
				SCR_DamageManagerComponent.GetDamageManager(playerEntity);
			if (!damageManager)
			{
				mismatches++;
				continue;
			}

			checkedPlayers++;
			if (damageManager.IsDamageHandlingEnabled() != expectedEnabled)
				mismatches++;
		}

		return controlledPlayers > 0
			&& checkedPlayers == controlledPlayers
			&& mismatches == 0;
	}

	protected HitZone FindLifecycleValidationPlayerHitZone(
		out int playerId,
		out SCR_DamageManagerComponent damageManager,
		bool requireReadyMetadata = false)
	{
		playerId = -1;
		damageManager = null;
		if (!GetGame())
			return null;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return null;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		foreach (int candidateId : playerIds)
		{
			if (requireReadyMetadata && (!playerManager.GetPlayerController(candidateId)
				|| !m_SaltLine || !m_SaltLine.IsPlayerTeamDisplayMetadataReady(candidateId)))
			{
				continue;
			}
			IEntity playerEntity = playerManager.GetPlayerControlledEntity(candidateId);
			if (!playerEntity)
				continue;

			SCR_DamageManagerComponent candidateManager =
				SCR_DamageManagerComponent.GetDamageManager(playerEntity);
			if (!candidateManager)
				continue;

			HitZone healthHitZone = candidateManager.GetDefaultHitZone();
			if (!healthHitZone
				|| healthHitZone.IsProxy()
				|| healthHitZone.GetHealth() <= AL_TeamScorePolicy.HEALTH_EPSILON)
			{
				continue;
			}

			playerId = candidateId;
			damageManager = candidateManager;
			return healthHitZone;
		}

		return null;
	}

	void ValidateStartingEntry(
		int roundStartRespawns,
		int roundTimeLimitSeconds)
	{
		BeginLifecycleValidationIfReady();
		if (m_bLifecycleValidationActive)
		{
			bool sequenceValid = m_iLifecycleValidationLastSequence <= 0 || m_Score.GetMatchSequence() > m_iLifecycleValidationLastSequence;
			if (m_iLifecycleValidationFirstSequence <= 0) m_iLifecycleValidationFirstSequence = m_Score.GetMatchSequence();
			m_iLifecycleValidationLastSequence = m_Score.GetMatchSequence();
			RecordLifecycleValidation("gameplay_entry", sequenceValid && m_Score.AreTeamScoresZero(), "new AL generation with reset scores");
		}
		if (!m_bLifecycleValidationActive)
			return;

		m_bLifecycleValidationStartingProbeAttempted = false;
		m_bLifecycleValidationStartingProbePassed = false;
		CaptureScores(m_mStartingScores);
		bool negative;
		m_fLifecycleValidationStartingClockSeconds =
			m_Score.GetDisplayedMatchSeconds(m_Score.GetPhaseStartedAtSeconds(), negative);
		int issued = m_SpawnLogic.GetRoundStartIssuedCount(m_Score.GetMatchSequence());
		bool playZoneAvailable = m_PlayZone
			&& m_PlayZone.IsRuntimeAvailable()
			&& m_PlayZone.IsReady();
		bool humansPossessed = m_SpawnAdapter
			&& m_SpawnAdapter.AreCurrentHumansCommitted(m_Score.GetMatchSequence());
		bool passed = m_Score.GetMatchPhase()
				== MS_EMatchPhase.MS_MATCH_PHASE_STARTING
			&& IsLifecycleValidationTimeEqual(
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				m_iStartDelaySeconds
			)
			&& issued > 0
			&& issued == roundStartRespawns
			&& !negative
			&& IsLifecycleValidationTimeEqual(
				m_fLifecycleValidationStartingClockSeconds,
				roundTimeLimitSeconds
			)
			&& !m_Score.IsMatchLive()
			&& !IsLifecycleBotPopulationLive()
			&& humansPossessed
			&& playZoneAvailable;
		RecordLifecycleValidation(
			"starting_entry",
			passed,
			string.Format(
				"duration=%1 respawnsIssued=%2 clockSeconds=%3 scoringOpen=%4 livePopulation=%5 livingBots=%6 playZoneAvailable=%7 humansPossessed=%8",
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				issued,
				m_fLifecycleValidationStartingClockSeconds,
				m_Score.IsMatchLive(),
				IsLifecycleBotPopulationLive(),
				GetLifecycleLivingBotCount(),
				playZoneAvailable,
				humansPossessed
			)
		);

		GetGame().GetCallqueue().Remove(RunStartingDamageProbe);
		GetGame().GetCallqueue().CallLater(
			RunStartingDamageProbe,
			AL_LIFECYCLE_VALIDATION_PROBE_RETRY_MS,
			false
		);
	}

	protected void RunStartingDamageProbe()
	{
		if (!m_bLifecycleValidationActive
			|| m_bLifecycleValidationStartingProbeAttempted
			|| m_Score.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_STARTING)
		{
			return;
		}

		int playerId;
		SCR_DamageManagerComponent damageManager;
		HitZone healthHitZone = FindLifecycleValidationPlayerHitZone(
			playerId,
			damageManager
		);
		if (!healthHitZone || !damageManager)
		{
			float now = m_Score.GetSynchronizedTimeSeconds();
			if (now >= 0 && now < m_Score.GetPhaseEndsAtSeconds() - 0.25)
			{
				GetGame().GetCallqueue().CallLater(
					RunStartingDamageProbe,
					AL_LIFECYCLE_VALIDATION_PROBE_RETRY_MS,
					false
				);
				return;
			}

			m_bLifecycleValidationStartingProbeAttempted = true;
			RecordLifecycleValidation(
				"starting_damage_probe",
				false,
				"reason=no_authoritative_controlled_player_after_respawn"
			);
			return;
		}

		// STARTING cannot begin until every current player has possessed the body
		// created at VoroDeploy's final transform. Keep the guard as a regression
		// check for late joins or an unexpected post-boundary request.
		if ((m_SpawnLogic && m_SpawnLogic.IsRoundStartRespawnPending(playerId))
			|| (m_SpawnAdapter
				&& m_SpawnAdapter.IsHumanPlacementPending(playerId)))
		{
			GetGame().GetCallqueue().CallLater(
				RunStartingDamageProbe,
				AL_LIFECYCLE_VALIDATION_PROBE_RETRY_MS,
				false
			);
			return;
		}

		m_bLifecycleValidationStartingProbeAttempted = true;
		float healthBefore = healthHitZone.GetHealth();
		float probeDamage = Math.Min(
			AL_LIFECYCLE_VALIDATION_PROBE_DAMAGE,
			Math.Max(healthBefore * 0.01, 0.01)
		);
		map<string, int> scoresBefore = new map<string, int>();
		CaptureScores(scoresBefore);
		m_bLifecycleValidationDamageProbeInProgress = true;
		healthHitZone.HandleDamage(probeDamage, EDamageType.TRUE, null);
		m_bLifecycleValidationDamageProbeInProgress = false;
		float healthAfter = healthHitZone.GetHealth();
		bool negative;
		float displayedClock = m_Score.GetDisplayedMatchSeconds(
			m_Score.GetSynchronizedTimeSeconds(),
			negative
		);
		bool passed = damageManager.IsDamageHandlingEnabled()
			&& healthAfter < healthBefore - AL_TeamScorePolicy.HEALTH_EPSILON
			&& ScoresMatch(scoresBefore)
			&& !m_Score.IsMatchLive()
			&& !negative
			&& IsLifecycleValidationTimeEqual(
				displayedClock,
				m_fLifecycleValidationStartingClockSeconds
			);
		m_bLifecycleValidationStartingProbePassed = passed;
		healthHitZone.SetHealth(healthBefore);
		RecordLifecycleValidation(
			"starting_damage_probe",
			passed,
			string.Format(
				"playerId=%1 damageHandling=%2 damage=%3 healthBefore=%4 healthAfter=%5 clockSeconds=%6 scores=%7",
				playerId,
				damageManager.IsDamageHandlingEnabled(),
				probeDamage,
				healthBefore,
				healthAfter,
				displayedClock,
				m_Score.DescribeTeamScores()
			)
		);
	}

	void ValidateStartingExit(float exactStart)
	{
		if (!m_bLifecycleValidationActive)
			return;

		GetGame().GetCallqueue().Remove(RunStartingDamageProbe);
		// A dedicated client can finish destination preload in the final frame of
		// STARTING, after the last queued retry but before this boundary check.
		if (!m_bLifecycleValidationStartingProbeAttempted)
			RunStartingDamageProbe();
		if (!m_bLifecycleValidationStartingProbeAttempted)
		{
			m_bLifecycleValidationStartingProbeAttempted = true;
			RecordLifecycleValidation(
				"starting_damage_probe",
				false,
				"reason=probe_not_completed_before_starting_deadline"
			);
		}

		int controlledPlayers;
		int checkedPlayers;
		int damageMismatches;
		bool damageEnabled = InspectConnectedPlayerDamageHandling(
			true,
			controlledPlayers,
			checkedPlayers,
			damageMismatches
		);
		bool rosterCharactersApplied =
			m_SpawnLogic.DoesRoundRosterMatchControlledEntities(m_Score.GetMatchSequence());
		int issued = m_SpawnLogic.GetRoundStartIssuedCount(m_Score.GetMatchSequence());
		int completed = m_SpawnLogic.GetRoundStartCompletedCount(m_Score.GetMatchSequence());
		int failed = m_SpawnLogic.GetRoundStartFailedCount(m_Score.GetMatchSequence());
		bool negative;
		float displayedClock = m_Score.GetDisplayedMatchSeconds(exactStart, negative);
		bool timingStateValid = m_Score.GetMatchPhase()
				== MS_EMatchPhase.MS_MATCH_PHASE_STARTING
			&& exactStart + AL_LIFECYCLE_VALIDATION_TIME_EPSILON
				>= m_Score.GetPhaseEndsAtSeconds()
			&& !negative
			&& IsLifecycleValidationTimeEqual(
				displayedClock,
				m_fLifecycleValidationStartingClockSeconds
			);
		bool replacementStateValid = issued > 0
			&& completed == issued
			&& failed == 0
			&& rosterCharactersApplied;
		bool scoreStateValid = ScoresMatch(m_mStartingScores)
			&& !m_Score.IsMatchLive();
		bool populationStateValid = !IsLifecycleBotPopulationLive();
		bool passed = timingStateValid
			&& replacementStateValid
			&& scoreStateValid
			&& populationStateValid
			&& damageEnabled
			&& m_bLifecycleValidationStartingProbePassed;
		string details = string.Format(
			"respawns=%1/%2 failed=%3 controlledPlayers=%4 checkedPlayers=%5 damageMismatches=%6 scoreStable=%7 clockSeconds=%8",
			completed,
			issued,
			failed,
			controlledPlayers,
			checkedPlayers,
			damageMismatches,
			ScoresMatch(m_mStartingScores),
			displayedClock
		);
		details += string.Format(
			" livePopulation=%1 livingBots=%2 probePassed=%3 botAvailability=%4 rosterCharactersApplied=%5",
			IsLifecycleBotPopulationLive(),
			GetLifecycleLivingBotCount(),
			m_bLifecycleValidationStartingProbePassed,
			GetLifecycleBotAvailability(),
			rosterCharactersApplied
		);
		RecordLifecycleValidation("starting_exit_rules", passed, details);
	}

	void ValidateLiveEntry(int roundTimeLimitSeconds)
	{
		if (!m_bLifecycleValidationActive)
			return;

		int controlledPlayers;
		int checkedPlayers;
		int damageMismatches;
		bool damageEnabled = InspectConnectedPlayerDamageHandling(
			true,
			controlledPlayers,
			checkedPlayers,
			damageMismatches
		);
		bool rosterCharactersApplied =
			m_SpawnLogic.DoesRoundRosterMatchControlledEntities(m_Score.GetMatchSequence());
		bool passed = m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_LIVE
			&& IsLifecycleValidationTimeEqual(
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				roundTimeLimitSeconds
			)
			&& m_Score.IsMatchLive()
			&& IsLifecycleBotLiveStateSatisfied()
			&& rosterCharactersApplied
			&& damageEnabled;
		RecordLifecycleValidation(
			"live_entry",
			passed,
			string.Format(
				"duration=%1 scoringOpen=%2 livePopulation=%3 controlledPlayers=%4 checkedPlayers=%5 damageMismatches=%6 botAvailability=%7 rosterCharactersApplied=%8",
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				m_Score.IsMatchLive(),
				IsLifecycleBotPopulationLive(),
				controlledPlayers,
				checkedPlayers,
				damageMismatches,
				GetLifecycleBotAvailability(),
				rosterCharactersApplied
			)
		);
	}

	void ValidateLiveExit(AL_RuleCompletion completion, int roundTimeLimitSeconds)
	{
		if (!m_bLifecycleValidationActive)
			return;

		float startedAt = m_Score.GetPhaseStartedAtSeconds();
		float deadline = m_Score.GetPhaseEndsAtSeconds();
		bool validCompletion;
		if (completion.m_eReason == AL_EMatchCompletionReason.AL_MATCH_COMPLETION_TIMEOUT)
			validCompletion = IsLifecycleValidationTimeEqual(completion.m_fCompletedAt, deadline);
		else if (completion.m_eReason == AL_EMatchCompletionReason.AL_MATCH_COMPLETION_OBJECTIVE)
			validCompletion = completion.m_fCompletedAt >= startedAt
				&& completion.m_fCompletedAt <= deadline;
		bool passed = m_Score.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_LIVE
			&& validCompletion
			&& IsLifecycleValidationTimeEqual(
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				roundTimeLimitSeconds
			)
			&& m_Score.IsMatchLive()
			&& IsLifecycleBotLiveStateSatisfied();
		RecordLifecycleValidation(
			"live_exit",
			passed,
			string.Format(
				"duration=%1 scoringOpen=%2 livePopulation=%3 scores=%4 botAvailability=%5 reason=%6",
				completion.m_fCompletedAt - startedAt,
				m_Score.IsMatchLive(),
				IsLifecycleBotPopulationLive(),
				m_Score.DescribeTeamScores(),
				GetLifecycleBotAvailability(),
				completion.m_eReason
			)
		);
	}

	void ValidateCompleteEntry(AL_RuleCompletion completion)
	{
		if (!m_bLifecycleValidationActive)
			return;

		CaptureScores(m_mCompleteScores);
		m_sLifecycleValidationCompleteWinningTeam = m_Score.GetWinningTeam();
		m_bLifecycleValidationCompleteDraw = m_Score.IsMatchDraw();
		m_iLifecycleValidationCompleteReason = m_Score.GetCompletionReason();
		bool passed = m_Score.GetMatchPhase()
				== MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE
			&& IsLifecycleValidationTimeEqual(
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				m_fHostCompleteSeconds
			)
			&& !m_Score.IsMatchLive()
			&& m_Score.GetCompletionReason() == completion.m_eReason
			&& IsLifecycleValidationTimeEqual(m_Score.GetPhaseStartedAtSeconds(), completion.m_fCompletedAt)
			&& m_Score.GetWinningTeam() == completion.m_sWinner
			&& m_Score.IsMatchDraw() == completion.m_sWinner.IsEmpty();
		RecordLifecycleValidation(
			"complete_entry",
			passed,
			string.Format(
				"duration=%1 scoringOpen=%2 reason=%3 winner=%4 draw=%5 scores=%6",
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				m_Score.IsMatchLive(),
				m_Score.GetCompletionReason(),
				m_Score.GetWinningTeam(),
				m_Score.IsMatchDraw(),
				m_Score.DescribeTeamScores()
			)
		);
	}

	void ValidateCompleteExit(float now)
	{
		if (!m_bLifecycleValidationActive)
			return;

		bool stateFrozen = ScoresMatch(m_mCompleteScores)
			&& m_Score.GetWinningTeam() == m_sLifecycleValidationCompleteWinningTeam
			&& m_Score.IsMatchDraw() == m_bLifecycleValidationCompleteDraw
			&& m_Score.GetCompletionReason() == m_iLifecycleValidationCompleteReason;
		bool passed = m_Score.GetMatchPhase()
				== MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE
			&& now >= m_Score.GetPhaseEndsAtSeconds()
			&& IsLifecycleValidationTimeEqual(
				m_Score.GetPhaseEndsAtSeconds() - m_Score.GetPhaseStartedAtSeconds(),
				m_fHostCompleteSeconds
			)
			&& !m_Score.IsMatchLive()
			&& stateFrozen;
		RecordLifecycleValidation(
			"complete_exit_rules",
			passed,
			string.Format(
				"observedAt=%1 deadline=%2 stateFrozen=%3 scoringOpen=%4 scores=%5",
				now,
				m_Score.GetPhaseEndsAtSeconds(),
				stateFrozen,
				m_Score.IsMatchLive(),
				m_Score.DescribeTeamScores()
			)
		);
		m_iLifecycleValidationCompletedCycles++;
	}

	void FinishLifecycleValidationIfReady()
	{
		if (!m_bLifecycleValidationActive
			|| m_bLifecycleValidationSummaryEmitted
			|| m_iLifecycleValidationCompletedCycles
				< AL_LIFECYCLE_VALIDATION_REQUIRED_CYCLES)
		{
			return;
		}

		m_bLifecycleValidationSummaryEmitted = true;
		string result = "PASS";
		LogLevel resultLevel = LogLevel.NORMAL;
		if (m_iLifecycleValidationFailureCount > 0)
		{
			result = "FAIL";
			resultLevel = LogLevel.ERROR;
		}
		PrintFormat(
			"AL_LIFECYCLE_VALIDATION event=summary result=%1 cycles=%2 firstSequence=%3 finalSequence=%4 failures=%5",
			result,
			m_iLifecycleValidationCompletedCycles,
			m_iLifecycleValidationFirstSequence,
			m_Score.GetMatchSequence(),
			m_iLifecycleValidationFailureCount,
			level: resultLevel
		);
		m_bLifecycleValidationActive = false;
		GetGame().GetCallqueue().Remove(RunStartingDamageProbe);
	}

}
