// Bot population is optional match capacity.  These pure lifecycle types keep
// its availability separate from the human match and spawn-routing gates.

enum AL_EBotAvailabilityState
{
	AL_BOT_AVAILABILITY_UNINITIALIZED = 0,
	AL_BOT_AVAILABILITY_DORMANT,
	AL_BOT_AVAILABILITY_ACTIVE,
	AL_BOT_AVAILABILITY_DISABLED_BY_POLICY,
	AL_BOT_AVAILABILITY_FAILED_SERVER,
	AL_BOT_AVAILABILITY_FAILED_MODE,
	AL_BOT_AVAILABILITY_FAILED_GENERATION
}

enum AL_EBotFailureScope
{
	AL_BOT_FAILURE_SCOPE_NONE = 0,
	AL_BOT_FAILURE_SCOPE_POLICY,
	AL_BOT_FAILURE_SCOPE_SERVER,
	AL_BOT_FAILURE_SCOPE_MODE,
	AL_BOT_FAILURE_SCOPE_GENERATION
}

class AL_BotGenerationContext
{
	string m_sArenaId;
	int m_iGeneration;
	int m_iMatchSequence;
	string m_sModeId;
	string m_sRulesetId;
	string m_sConfigRevision;

	static AL_BotGenerationContext Create(
		string arenaId,
		int generation,
		int matchSequence,
		string modeId,
		string rulesetId,
		string configRevision)
	{
		AL_BotGenerationContext context = new AL_BotGenerationContext();
		context.m_sArenaId = arenaId;
		context.m_iGeneration = generation;
		context.m_iMatchSequence = matchSequence;
		context.m_sModeId = modeId;
		context.m_sRulesetId = rulesetId;
		context.m_sConfigRevision = configRevision;
		return context;
	}

	bool IsValid()
	{
		return !m_sArenaId.IsEmpty()
			&& m_iGeneration > 0
			&& m_iMatchSequence > 0
			&& !m_sModeId.IsEmpty()
			&& !m_sRulesetId.IsEmpty();
	}
}

// One tracker is owned by one authoritative bot-population component.  It
// records attempts by host generation, so callers may safely repeat lifecycle
// messages without causing another activation attempt in the same match.
class AL_BotAvailabilityTracker
{
	protected AL_EBotAvailabilityState m_eState =
		AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_UNINITIALIZED;
	protected AL_EBotFailureScope m_eFailureScope =
		AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE;
	protected string m_sReason = "not_initialized";
	protected string m_sArenaId;
	protected int m_iGeneration;
	protected int m_iMatchSequence;
	protected string m_sModeId;
	protected string m_sRulesetId;
	protected string m_sConfigRevision;
	protected string m_sFailureConfigRevision;
	protected bool m_bGenerationAttempted;
	protected int m_iActivationAttempts;

	AL_EBotAvailabilityState GetState()
	{
		return m_eState;
	}

	AL_EBotFailureScope GetFailureScope()
	{
		return m_eFailureScope;
	}

	string GetReason()
	{
		return m_sReason;
	}

	string GetArenaId()
	{
		return m_sArenaId;
	}

	int GetGeneration()
	{
		return m_iGeneration;
	}

	int GetMatchSequence()
	{
		return m_iMatchSequence;
	}

	string GetModeId()
	{
		return m_sModeId;
	}

	string GetRulesetId()
	{
		return m_sRulesetId;
	}

	string GetConfigRevision()
	{
		return m_sConfigRevision;
	}

	int GetActivationAttempts()
	{
		return m_iActivationAttempts;
	}

	bool IsDormant()
	{
		return m_eState
			== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DORMANT;
	}

	bool IsActiveForSequence(int matchSequence)
	{
		return m_eState
			== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE
			&& matchSequence > 0
			&& m_iMatchSequence == matchSequence;
	}

	bool IsDegradedForSequence(int matchSequence)
	{
		if (IsActiveForSequence(matchSequence))
			return false;

		return m_eState
			!= AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_UNINITIALIZED;
	}

	bool MarkStaticState(
		AL_EBotAvailabilityState state,
		AL_EBotFailureScope failureScope,
		string reason,
		string configRevision)
	{
		m_bGenerationAttempted = false;
		m_sArenaId = "";
		m_iGeneration = 0;
		m_iMatchSequence = 0;
		m_sModeId = "";
		m_sRulesetId = "";
		m_sConfigRevision = configRevision;
		if (state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_SERVER
			|| state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE)
		{
			m_sFailureConfigRevision = configRevision;
		}
		else
		{
			m_sFailureConfigRevision = "";
		}
		return ApplyTransition(state, failureScope, reason);
	}

	bool ResetToDormant(string reason, string configRevision)
	{
		if ((m_eState
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_SERVER
			|| m_eState
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE)
			&& m_sFailureConfigRevision == configRevision)
		{
			return false;
		}

		return MarkStaticState(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DORMANT,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			reason,
			configRevision
		);
	}

	bool CanAttemptGeneration(AL_BotGenerationContext context)
	{
		if (!context || !context.IsValid())
			return false;

		if ((m_eState
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_SERVER
			|| m_eState
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE)
			&& m_sFailureConfigRevision == context.m_sConfigRevision)
		{
			return false;
		}

		return !m_bGenerationAttempted
			|| m_iGeneration != context.m_iGeneration
			|| m_iMatchSequence != context.m_iMatchSequence;
	}

	bool BeginGenerationAttempt(AL_BotGenerationContext context)
	{
		if (!CanAttemptGeneration(context))
			return false;

		m_bGenerationAttempted = true;
		m_iActivationAttempts++;
		m_sArenaId = context.m_sArenaId;
		m_iGeneration = context.m_iGeneration;
		m_iMatchSequence = context.m_iMatchSequence;
		m_sModeId = context.m_sModeId;
		m_sRulesetId = context.m_sRulesetId;
		m_sConfigRevision = context.m_sConfigRevision;
		return true;
	}

	bool CompleteGenerationAttempt(
		AL_EBotAvailabilityState state,
		AL_EBotFailureScope failureScope,
		string reason)
	{
		if (!m_bGenerationAttempted)
			return false;

		if (state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_SERVER
			|| state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE)
		{
			m_sFailureConfigRevision = m_sConfigRevision;
		}
		else
		{
			m_sFailureConfigRevision = "";
		}
		return ApplyTransition(state, failureScope, reason);
	}

	protected bool ApplyTransition(
		AL_EBotAvailabilityState state,
		AL_EBotFailureScope failureScope,
		string reason)
	{
		bool changed = m_eState != state
			|| m_eFailureScope != failureScope;
		m_eState = state;
		m_eFailureScope = failureScope;
		m_sReason = reason;
		return changed;
	}
}

// Pure dependency policy shared by runtime code and world-free regression
// tests.  Bot state is intentionally absent from both core readiness methods.
class AL_MatchDependencyPolicy
{
	static bool AreCoreMatchServicesReady(
		bool saltLineReady,
		bool spawnLogicReady,
		bool warmupDeploymentReady,
		bool playZoneReady,
		bool humanVoroReady)
	{
		return saltLineReady
			&& spawnLogicReady
			&& warmupDeploymentReady
			&& playZoneReady
			&& humanVoroReady;
	}

	static bool IsHumanVoroReady(
		bool componentRunning,
		bool runtimeConfigReady,
		bool spawnServiceReady,
		bool teamScorePresent,
		bool spawnLogicPresent,
		bool geoDeploymentPresent,
		bool saltLineAuthoritative,
		bool playZoneReady)
	{
		return componentRunning
			&& runtimeConfigReady
			&& spawnServiceReady
			&& teamScorePresent
			&& spawnLogicPresent
			&& geoDeploymentPresent
			&& saltLineAuthoritative
			&& playZoneReady;
	}

	static bool DidInitialBotsActuallySpawn(
		bool botsActiveForSequence,
		bool initialPopulationActuallyReady)
	{
		return botsActiveForSequence && initialPopulationActuallyReady;
	}
}
