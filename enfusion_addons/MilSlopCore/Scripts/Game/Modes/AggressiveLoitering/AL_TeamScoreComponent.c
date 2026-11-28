// Replicates AL's match snapshot and owns damage/modifier score transactions.
// AL_MatchController drives lifecycle transitions; clients render this snapshot.

enum AL_EMatchCompletionReason
{
	AL_MATCH_COMPLETION_NONE = 0,
	// Value 1 was the removed score-target reason. Keep the replicated timeout
	// value stable for clients and diagnostics that consume this snapshot.
	AL_MATCH_COMPLETION_TIMEOUT = 2,
	AL_MATCH_COMPLETION_OBJECTIVE = 3
}

[ComponentEditorProps(category: "GameScripted/AggressiveLoitering", description: "Replicates the AL match snapshot, scores damage and modifiers, and presents the existing match HUD.")]
class AL_TeamScoreComponentClass : SCR_BaseGameModeComponentClass
{
}

class AL_TeamScoreComponent : SCR_BaseGameModeComponent
{
	protected static const int AL_SCORE_HEALTH_AUDIT_MS = 100;

	[Attribute("{A17C9F0B2D4E6F81}UI/layouts/MS_MatchHUD.layout", UIWidgets.ResourceNamePicker, "Client-side layout for the replicated match clock and team damage totals.", "layout", category: "Aggressive Loitering UI")]
	protected ResourceName m_rScoreHUDLayout;

	// Resolved by runtime configuration before the first match.
	protected int m_iEliminationBonus = 25;

	[Attribute("{E0EA337878DE4972}Configs/Testing/AL_MatchLifecycleTest.conf", UIWidgets.ResourceNamePicker, "Lifecycle preset loaded by -alUseTestLifecycleConfig or the self-validating -alValidateMatchLifecycle run.", "conf class=AL_MatchLifecycleConfig", category: "Aggressive Loitering Testing")]
	protected ResourceName m_rTestLifecycleConfig;

	// Fixed transport capacity, but no slot is bound to a faction. The final
	// revision property publishes keys, scores, phase, and result together.
	[RplProp()]
	protected int m_iRoundTeamCount;

	[RplProp()]
	protected string m_sScoreTeamKey0;
	[RplProp()]
	protected int m_iTeamScore0;
	[RplProp()]
	protected int m_iTeamAttainment0;

	[RplProp()]
	protected string m_sScoreTeamKey1;
	[RplProp()]
	protected int m_iTeamScore1;
	[RplProp()]
	protected int m_iTeamAttainment1;

	[RplProp()]
	protected string m_sScoreTeamKey2;
	[RplProp()]
	protected int m_iTeamScore2;
	[RplProp()]
	protected int m_iTeamAttainment2;

	[RplProp()]
	protected string m_sScoreTeamKey3;
	[RplProp()]
	protected int m_iTeamScore3;
	[RplProp()]
	protected int m_iTeamAttainment3;

	[RplProp()]
	protected string m_sScoreTeamKey4;
	[RplProp()]
	protected int m_iTeamScore4;
	[RplProp()]
	protected int m_iTeamAttainment4;

	[RplProp()]
	protected string m_sScoreTeamKey5;
	[RplProp()]
	protected int m_iTeamScore5;
	[RplProp()]
	protected int m_iTeamAttainment5;

	[RplProp()]
	protected bool m_bMatchStateInitialized;

	[RplProp()]
	protected int m_iMatchPhase;

	[RplProp()]
	protected float m_fPhaseStartedAtSeconds;

	[RplProp()]
	protected float m_fPhaseEndsAtSeconds;

	[RplProp()]
	protected string m_sWinningTeam;

	[RplProp()]
	protected bool m_bMatchDraw;

	[RplProp()]
	protected int m_iCompletionReason;

	[RplProp()]
	protected int m_iMatchSequence;

	// Frozen for the whole heat and replicated so STARTING can display the exact
	// upcoming LIVE duration even when authority selected the test preset.
	[RplProp()]
	protected int m_iRoundTimeLimitSeconds;
	[RplProp()]
	protected string m_sMatchArenaId;
	[RplProp()]
	protected string m_sMatchupId;
	[RplProp()]
	protected string m_sMatchOverrideKey;
	[RplProp()]
	protected bool m_bStandingsLine;
	[RplProp()]
	protected string m_sResultDetail;
	// Keep the callback on the final property so every client consumes the
	// complete phase/clock/score/result transaction in one refresh.
	[RplProp(onRplName: "OnMatchStateReplicated")]
	protected int m_iStateRevision;

	protected ref AL_MatchController m_MatchController;
	AL_MatchController GetMatchController() { return m_MatchController; }

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	protected bool m_bRunning;
	protected bool m_bHealthAuditScheduled;
	protected int m_iScoreAttainmentSequence;
	protected ref array<ref AL_TeamScoreRecord> m_aTeamScores = {};
	protected bool m_bFractionalInputValidationRan;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected AL_BotPopulationComponent m_BotPopulation;
	protected ref AL_Ruleset m_Rules;
	protected ref array<ref AL_MatchModifier> m_Modifiers = {};
	AL_Ruleset GetRules() { return m_Rules; }
	protected ref array<ref AL_DamageScoreSubject> m_aDamageSubjects = {};
	protected ref MS_MatchHUD m_MatchHUD;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		m_Owner = owner;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
		if (!m_bIsProxy)
			m_MatchController = new AL_MatchController(this, owner, m_rTestLifecycleConfig);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();

		m_bRunning = true;
		m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		m_BotPopulation = AL_BotPopulationComponent.Cast(
			m_Owner.FindComponent(AL_BotPopulationComponent)
		);
		if (m_MatchController) m_MatchController.Start();

		// Rebuild from an already-loaded JIP snapshot even if its replication
		// callback ran before proxy initialization or before the HUD existed.
		if (m_bIsProxy)
			ReadScoreSnapshot();
		OnMatchStateReplicated();

	}

	override void OnGameEnd()
	{
		if (m_MatchController) m_MatchController.Stop();
		m_bRunning = false;
		AL_ScoreZoneSmokeComponent.UpdateAll(this);
		StopScoring();
		if (m_MatchHUD)
			m_MatchHUD.Stop();
		m_MatchHUD = null;
		m_Modifiers.Clear();
		m_Rules = null;
		super.OnGameEnd();
	}

	override void OnControllableSpawned(IEntity entity)
	{
		RegisterControllableForScoring(entity);
	}

	// Managed population actors are created directly rather than through the
	// respawn system, so their game-mode spawn callback can arrive before the
	// character damage manager is ready.  The population service calls this
	// again after it has committed the physical actor to its logical bot slot.
	void RegisterControllableForScoring(IEntity entity)
	{
		if (!m_bIsProxy && m_bMatchStateInitialized)
			RegisterDamageSubject(entity);
	}

	// Final-hit scoring is committed by the applied damage callback. The death
	// event intentionally has no independent score path.
	override void OnControllableDestroyed(
		notnull SCR_InstigatorContextData instigatorContextData)
	{
	}

	override void OnControllableDeleted(IEntity entity)
	{
		UnregisterDamageSubject(entity);
	}

	bool IsInitialized()
	{
		return m_bMatchStateInitialized;
	}

	bool IsMatchLive()
	{
		return m_bMatchStateInitialized
			&& m_iMatchPhase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE;
	}

	string GetLiveMatchupId()
	{
		if (m_bRunning && IsMatchLive())
			return m_sMatchupId;
		return "";
	}

	int GetMatchSequence()
	{
		return m_iMatchSequence;
	}

	string GetMatchArenaId()
	{
		return m_sMatchArenaId;
	}

	string GetMatchOverrideKey()
	{
		return m_sMatchOverrideKey;
	}

	int GetMatchPhase()
	{
		return m_iMatchPhase;
	}

	float GetPhaseStartedAtSeconds()
	{
		return m_fPhaseStartedAtSeconds;
	}

	float GetPhaseEndsAtSeconds()
	{
		return m_fPhaseEndsAtSeconds;
	}

	string GetWinningTeam()
	{
		return m_sWinningTeam;
	}

	string GetResultDetail() { return m_sResultDetail; }

	bool IsMatchDraw()
	{
		return m_bMatchDraw;
	}

	int GetCompletionReason()
	{
		return m_iCompletionReason;
	}

	int GetTeamScore(string teamKey)
	{
		AL_TeamScoreRecord team = FindScoredTeam(teamKey);
		if (team)
			return team.m_iScore;
		return 0;
	}

	protected AL_TeamScoreRecord FindScoredTeam(string teamKey)
	{
		if (teamKey.IsEmpty())
			return null;
		foreach (AL_TeamScoreRecord team : m_aTeamScores)
		{
			if (team.m_sTeamKey == teamKey)
				return team;
		}
		return null;
	}

	string DescribeTeamScores()
	{
		string summary;
		foreach (AL_TeamScoreRecord team : m_aTeamScores)
		{
			if (!summary.IsEmpty())
				summary += ",";
			summary += string.Format("%1:%2", team.m_sTeamKey, team.m_iScore);
		}
		return summary;
	}

	bool AreTeamScoresZero()
	{
		foreach (AL_TeamScoreRecord team : m_aTeamScores)
		{
			if (team.m_iScore != 0)
				return false;
		}
		return !m_aTeamScores.IsEmpty();
	}

	bool ApplyServerConfiguration(AL_MatchServerConfig config)
	{
		if (m_bIsProxy || !config)
			return false;

		m_MatchController.ApplyServerConfiguration(config);
		m_iEliminationBonus = config.eliminationBonus;
		return true;
	}

	bool InitializeRound(int sequence, string arenaId, string matchupId, string overrideKey, int timeLimit, float now)
	{
		if (!ConfigureRoundScores()) return false;
		m_iScoreAttainmentSequence = 0;
		m_sWinningTeam = "";
		m_sResultDetail = "";
		m_bMatchDraw = false;
		m_iCompletionReason = AL_EMatchCompletionReason.AL_MATCH_COMPLETION_NONE;
		m_iMatchSequence = sequence;
		m_sMatchArenaId = arenaId;
		m_sMatchupId = matchupId;
		m_sMatchOverrideKey = overrideKey;
		m_iRoundTimeLimitSeconds = timeLimit;
		m_bStandingsLine = m_Rules.DrawsStandingsLine();
		SetPhase(MS_EMatchPhase.MS_MATCH_PHASE_STARTING, now, now);
		m_bMatchStateInitialized = true;
		return true;
	}

	void SetScoringServices(SL_TeamSelectionComponent teams, AL_BotPopulationComponent bots)
	{
		m_SaltLine = teams;
		m_BotPopulation = bots;
	}

	// Stage the controller's transition in the existing snapshot. PublishState
	// commits phase, clock, scores and result together after transition work.
	void SetPhase(MS_EMatchPhase phase, float startedAt, float endsAt)
	{
		m_iMatchPhase = phase;
		m_fPhaseStartedAtSeconds = startedAt;
		m_fPhaseEndsAtSeconds = endsAt;
	}

	void SetResult(AL_RuleCompletion completion)
	{
		m_iCompletionReason = completion.m_eReason;
		m_bMatchDraw = completion.m_sWinner.IsEmpty();
		m_sWinningTeam = completion.m_sWinner;
		m_sResultDetail = completion.m_sResultDetail;
	}

	void ResetRound()
	{
		m_bMatchStateInitialized = false;
		m_aTeamScores.Clear();
		m_sWinningTeam = "";
		m_sResultDetail = "";
		m_bMatchDraw = false;
		m_iCompletionReason = AL_EMatchCompletionReason.AL_MATCH_COMPLETION_NONE;
		SetPhase(MS_EMatchPhase.MS_MATCH_PHASE_INVALID, 0, 0);
		m_Modifiers.Clear();
		m_Rules = null;
		// The round's standings line goes with its card.
		if (m_bStandingsLine) MS_StandingsLineComponent.Cast(m_Owner.FindComponent(MS_StandingsLineComponent)).Clear();
	}

	int GetRoundTimeLimitSeconds() { return m_iRoundTimeLimitSeconds; }
	int GetEliminationBonus() { return m_iEliminationBonus; }

	// A mode that hosts its teams here supplies its own rules in place of timed team deathmatch.
	void SelectRules(AL_Ruleset hosted)
	{
		m_Rules = hosted;
		if (!m_Rules) m_Rules = new AL_TimedTeamDeathmatchRules();
	}

	bool SelectModifiers(MS_MatchupEntity matchup, out string failureReason)
	{
		m_Modifiers.Clear();
		return AL_MatchModifierComponent.BuildChildren(matchup, m_Modifiers, failureReason);
	}

	void StartScoring()
	{
		RegisterExistingDamageSubjects();
		ScheduleHealthAudit();
		RebaselineAllDamageSubjects(true);
	}

	void StopScoring()
	{
		StopAllDamageSubjects();
		if (GetGame()) GetGame().GetCallqueue().Remove(AuditTrackedHealth);
		m_bHealthAuditScheduled = false;
	}

	void BeginLiveModifiers(float exactStart)
	{
		foreach (AL_MatchModifier modifier : m_Modifiers) modifier.BeginLive(exactStart);
	}

	AL_RuleCompletion PollScoring(float now)
	{
		PollModifiers(now);
		if (now < m_fPhaseEndsAtSeconds)
		{
			foreach (AL_MatchModifier modifier : m_Modifiers)
			{
				AL_RuleCompletion completion = modifier.EvaluateCompletion(this, now);
				if (completion) return completion;
			}
		}
		return m_Rules.EvaluateCompletion(now, m_fPhaseEndsAtSeconds, m_aTeamScores);
	}

	// The match snapshot owns membership and order on both authority and clients.
	void CollectScoredTeamKeys(notnull array<string> outTeamKeys)
	{
		outTeamKeys.Clear();
		foreach (AL_TeamScoreRecord team : m_aTeamScores)
			outTeamKeys.Insert(team.m_sTeamKey);
	}

	// Membership is frozen for this match, including when the playlist changes.
	protected bool IsTeamInRound(string teamKey)
	{
		return FindScoredTeam(teamKey) != null;
	}

	// Packed ARGB for a team, from Salt Line's replicated display model so the
	// value follows authored team data instead of a constant in this file.
	protected int GetTeamPackedColor(string teamKey)
	{
		int packedColor;
		if (m_SaltLine && m_SaltLine.TryGetTeamDisplayColor(teamKey, packedColor))
			return packedColor;

		return Color.FromRGBA(255, 255, 255, 255).PackToInt();
	}

	// Ordered rows for the teams this round is scoring. The HUD renders exactly
	// what this returns, so a two-team or four-team ruleset needs no change here
	// and a teamless one simply produces no rows.
	void BuildScoreboardRows(notnull array<ref MS_ScoreboardRow> outRows)
	{
		outRows.Clear();
		if (!HasRequiredTeamDisplayMetadata())
			return;
		array<string> teamKeys = {};
		CollectScoredTeamKeys(teamKeys);
		foreach (string teamKey : teamKeys)
		{
			if (!IsTeamInRound(teamKey))
				continue;

			MS_ScoreboardRow row = new MS_ScoreboardRow();
			row.m_sTeamKey = teamKey;
			row.m_sDisplayName = GetTeamDisplayName(teamKey);
			// Display metadata can lag the round; keep the row's label usable
			// for diagnostics rather than empty.
			if (row.m_sDisplayName.IsEmpty())
				row.m_sDisplayName = string.Format("team %1", teamKey);
			row.m_iScore = GetTeamScore(teamKey);
			row.m_iPackedColor = GetTeamPackedColor(teamKey);
			outRows.Insert(row);
		}
	}

	MS_ModeJoinInProgressState BuildHostJoinInProgressState()
	{
		MS_ModeJoinInProgressState state = new MS_ModeJoinInProgressState();
		state.Set("phase", GetMatchPhaseName(m_iMatchPhase));
		state.Set("sequence", m_iMatchSequence.ToString());
		state.Set("winner", m_sWinningTeam);
		string draw = "0";
		if (m_bMatchDraw) draw = "1";
		state.Set("draw", draw);
		array<string> teamKeys = {};
		CollectScoredTeamKeys(teamKeys);
		foreach (string teamKey : teamKeys)
			state.Set("score:" + teamKey, GetTeamScore(teamKey).ToString());
		return state;
	}

	float GetSynchronizedTimeSeconds()
	{
		if (!GetGame() || !GetGame().GetWorld())
			return -1;

		ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
		if (!world)
			return -1;

		WorldTimestamp now = world.GetServerTimestamp();
		WorldTimestamp zero;
		return now.DiffSeconds(zero);
	}

	// Called by an AL_DamageScoreSubject after the engine has applied an ordinary
	// direct damage event and propagated it to the default health hit zone.
	void OnTrackedDamage(
		AL_DamageScoreSubject subject,
		notnull BaseDamageContext damageContext)
	{
		if (m_bIsProxy || !subject)
			return;

		float healthAfter = subject.ReadHealth();
		float maximumHealthAfter = subject.ReadMaxHealth();
		float healthBefore = subject.ConsumeDamageHealthBefore(healthAfter);
		float maximumHealthBefore = subject.GetObservedMaxHealth();
		bool finalHit = healthAfter <= AL_TeamScorePolicy.HEALTH_EPSILON
			&& !subject.IsFinalHitResolved();

		// Baseline every event before eligibility checks. Rejected warm-up,
		// friendly, self, healing, or environmental changes can never leak into a
		// later valid enemy hit.
		subject.CommitObservedHealth(healthAfter, maximumHealthAfter);
		if (m_MatchController && m_MatchController.IsDamageProbeInProgress())
			return;

		if (!m_bMatchStateInitialized)
			return;

		float now = GetSynchronizedTimeSeconds();
		if (now < 0)
			return;

		if (!IsMatchLive())
			return;

		// Core owns lifecycle advancement. A callback at or after the deadline is
		// simply closed; the next host poll constructs the timeout result.
		if (now >= m_fPhaseEndsAtSeconds)
			return;

		if (damageContext.damageValue <= 0
			|| damageContext.damageType == EDamageType.HEALING
			|| damageContext.damageType == EDamageType.REGENERATION)
		{
			return;
		}

		int damagePoints = m_Rules.ScoreDamage(
			healthBefore, healthAfter, maximumHealthBefore, maximumHealthAfter
		);
		if (damagePoints <= 0)
			return;

		IEntity victim = subject.GetActor();
		if (!victim || !damageContext.instigator)
			return;

		IEntity attacker = damageContext.instigator.GetInstigatorEntity();
		int attackerPlayerId = damageContext.instigator.GetInstigatorPlayerID();
		if (attacker == victim)
			return;

		string victimTeam;
		if (!TryResolveSaltLineTeam(victim, 0, victimTeam))
		{
			PrintFormat("AL_SCORE_REJECT reason=missing_victim_team victim=%1", victim, level: LogLevel.DEBUG);
			return;
		}

		string attackerTeam;
		if (!TryResolveSaltLineTeam(attacker, attackerPlayerId, attackerTeam))
		{
			PrintFormat(
				"AL_SCORE_REJECT reason=missing_attacker_team attacker=%1 victim=%2 victimTeam=%3",
				attacker,
				victim,
				victimTeam,
				level: LogLevel.DEBUG
			);
			return;
		}

		if (attackerTeam == victimTeam)
			return;

		int eliminationPoints;
		if (finalHit)
			eliminationPoints = m_Rules.ScoreElimination(m_iEliminationBonus);

		// Damage and final-hit credit are one score transaction. Scores continue
		// accumulating for the entire live phase regardless of any team's total.
		int award = damagePoints + eliminationPoints;
		int newScore = AddTeamScore(attackerTeam, award);
		if (newScore < 0)
			return;

		PublishState();
	}

	// Deferred health changes include DOT and direct SetHealth calls, neither of
	// which has a directly attributable manager OnDamage event.
	void OnTrackedHealthChanged(AL_DamageScoreSubject subject)
	{
		if (!m_bIsProxy && subject)
			subject.Rebaseline();
	}

	// Read-only presentation readiness also resolves a late SaltLine singleton.
	bool HasRequiredTeamDisplayMetadata()
	{
		if (!m_SaltLine)
			m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		if (!m_SaltLine || !m_SaltLine.IsTeamDisplayStateReady()
			|| m_aTeamScores.Count() < AL_TeamScorePolicy.MIN_TEAMS)
			return false;

		array<ref SL_TeamDisplayInfo> displayTeams = m_SaltLine.GetTeamDisplayInfo();
		// SaltLine also presents configured, currently disabled definitions.
		// Require metadata for the snapshot's keys, not equal catalog sizes.
		foreach (AL_TeamScoreRecord team : m_aTeamScores)
		{
			if (!HasTeamDisplayMetadata(team.m_sTeamKey, displayTeams))
				return false;
		}
		return true;
	}

	// Pre-prepare readiness cannot inspect the previous match's score snapshot.
	bool HasConfiguredTeamDisplayMetadata()
	{
		if (!m_SaltLine || !m_SaltLine.IsTeamDisplayStateReady())
			return false;
		array<ref SL_TeamDisplayInfo> displayTeams = m_SaltLine.GetTeamDisplayInfo();
		foreach (SL_TeamDefinition team : m_SaltLine.GetActiveTeamConfig())
		{
			if (team && team.enabled
				&& !HasTeamDisplayMetadata(team.teamKey, displayTeams))
				return false;
		}
		return true;
	}

	protected bool HasTeamDisplayMetadata(
		string teamKey, notnull array<ref SL_TeamDisplayInfo> displayTeams)
	{
		foreach (SL_TeamDisplayInfo displayInfo : displayTeams)
		{
			if (displayInfo && displayInfo.teamKey == teamKey
				&& !displayInfo.displayName.IsEmpty())
				return true;
		}
		return false;
	}

	protected void PollModifiers(float now)
	{
		if (m_Modifiers.IsEmpty()) return;
		map<string, int> awards = new map<string, int>();
		foreach (AL_MatchModifier modifier : m_Modifiers)
			modifier.AccumulateScores(this, now, m_fPhaseEndsAtSeconds, awards);
		if (awards.IsEmpty()) return;
		// One observation is one attainment event for every team. Iteration order
		// must not decide the winner when two teams earn equal zone points.
		m_iScoreAttainmentSequence++;
		foreach (string team, int award : awards)
			AddTeamScore(team, award, m_iScoreAttainmentSequence);
		PublishState();
	}

	void CollectLiveParticipants(array<ref AL_MatchParticipant> participants)
	{
		participants.Clear();
		if (!IsMatchLive() || m_bIsProxy) return;
		PlayerManager players = GetGame().GetPlayerManager();
		if (!players) return;
		array<int> playerIds = {};
		players.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
			AppendLiveParticipant(players.GetPlayerControlledEntity(playerId), playerId, participants);
		if (!m_BotPopulation) return;
		foreach (MS_BotActorBinding binding : m_BotPopulation.GetManagedBotActorBindings())
		{
			if (!binding || !binding.m_Actor || binding.m_Actor.IsDeleted()) continue;
			// A possessed bot is already represented by its controlling player.
			if (players.GetPlayerIdFromControlledEntity(binding.m_Actor) > 0) continue;
			AppendLiveParticipant(binding.m_Actor, 0, participants);
		}
	}

	protected void AppendLiveParticipant(IEntity actor, int playerId, array<ref AL_MatchParticipant> participants)
	{
		if (!actor || actor.IsDeleted()) return;
		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(actor.FindComponent(SCR_CharacterControllerComponent));
		if (!controller || controller.GetLifeState() == ECharacterLifeState.DEAD) return;
		string team;
		if (!TryResolveSaltLineTeam(actor, playerId, team)) return;
		AL_MatchParticipant participant = new AL_MatchParticipant();
		participant.m_vPosition = actor.GetOrigin();
		participant.m_sTeam = team;
		participant.m_bHuman = playerId > 0;
		participants.Insert(participant);
	}

	// Keep this mutation boundary float-typed deliberately: any future caller
	// that tries to bypass integer scoring is rejected and leaves every score,
	// attainment marker, revision, and result untouched.
	protected int AddTeamScore(string teamKey, float award, int attainmentOrder = 0)
	{
		int wholeAward = Math.Round(award);
		if (Math.AbsFloat(award - wholeAward) > AL_TeamScorePolicy.HEALTH_EPSILON)
		{
			PrintFormat(
				"AL_SCORE event=input_rejected reason=fractional_score_input team=%1 award=%2 revision=%3",
				GetTeamDisplayName(teamKey),
				award,
				m_iStateRevision,
				level: LogLevel.ERROR
			);
			return -1;
		}

		if (wholeAward <= 0)
			return -1;
		AL_TeamScoreRecord team = FindScoredTeam(teamKey);
		if (!team)
		{
			PrintFormat(
				"AL_SCORE event=input_rejected reason=unsupported_team teamKey=%1 award=%2",
				teamKey,
				wholeAward,
				level: LogLevel.ERROR
			);
			return -1;
		}

		if (attainmentOrder <= 0)
		{
			m_iScoreAttainmentSequence++;
			attainmentOrder = m_iScoreAttainmentSequence;
		}
		team.m_iScore += wholeAward;
		team.m_iAttainmentOrder = attainmentOrder;
		return team.m_iScore;
	}

	protected bool ConfigureRoundScores()
	{
		if (!m_SaltLine || !m_SaltLine.IsServerAuthoritative())
			return false;
		array<ref SL_TeamDefinition> activeTeams = {};
		foreach (SL_TeamDefinition team : m_SaltLine.GetActiveTeamConfig())
		{
			if (team && team.enabled)
				activeTeams.Insert(team);
		}
		string failureReason;
		if (!AL_TeamScorePolicy.ValidateSupportedRoster(activeTeams, failureReason))
		{
			Print("AL_MATCH event=score_roster_rejected reason=" + failureReason, LogLevel.ERROR);
			return false;
		}
		m_aTeamScores.Clear();
		foreach (SL_TeamDefinition selected : activeTeams)
			m_aTeamScores.Insert(new AL_TeamScoreRecord(selected.teamKey));
		return true;
	}

	int GetRoundTeamCount()
	{
		return m_aTeamScores.Count();
	}

	// Explicit CLI-only guard validation. Production sessions never inject this
	// invalid value; test sessions prove both mutation and presentation reject it.
	void RunFractionalInputValidation()
	{
		if (m_bFractionalInputValidationRan
			|| !System.IsCLIParam("alValidateFractionalScoreInput"))
		{
			return;
		}

		m_bFractionalInputValidationRan = true;
		string teamKey = m_aTeamScores[0].m_sTeamKey;
		int scoreBefore = GetTeamScore(teamKey);
		int attainmentBefore = m_iScoreAttainmentSequence;
		int revisionBefore = m_iStateRevision;
		int rejectedResult = AddTeamScore(teamKey, 24.5);
		string safeDisplay = FormatDisplayScore(24.5, "VALIDATION");
		bool passed = rejectedResult < 0
			&& GetTeamScore(teamKey) == scoreBefore
			&& m_iScoreAttainmentSequence == attainmentBefore
			&& m_iStateRevision == revisionBefore
			&& safeDisplay == "25";
		LogLevel resultLevel = LogLevel.NORMAL;
		if (!passed)
			resultLevel = LogLevel.ERROR;
		PrintFormat(
			"AL_SCORE_VALIDATION checkpoint=fractional_input_rejected result=%1 mutationResult=%2 displayText=%3 score=%4 attainment=%5 revision=%6",
			passed,
			rejectedResult,
			safeDisplay,
			GetTeamScore(teamKey),
			m_iScoreAttainmentSequence,
			m_iStateRevision,
			level: resultLevel
		);
	}

	protected bool TryResolveSaltLineTeam(
		IEntity actor,
		int contextPlayerId,
		out string teamKey)
	{
		teamKey = SL_TeamKey.UNASSIGNED;
		if (!m_SaltLine)
			return false;

		int playerId = contextPlayerId;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (playerId <= 0 && actor && playerManager)
			playerId = playerManager.GetPlayerIdFromControlledEntity(actor);

		if (playerId > 0)
		{
			teamKey = m_SaltLine.GetAssignedTeam(playerId);
			return IsScoringTeam(teamKey);
		}

		return actor
			&& m_BotPopulation
			&& m_BotPopulation.TryResolveSaltLineTeamForActor(actor, teamKey)
			&& IsScoringTeam(teamKey);
	}

	protected bool IsScoringTeam(string teamKey)
	{
		return IsTeamInRound(teamKey);
	}

	protected void RegisterExistingDamageSubjects()
	{
		if (!GetGame() || !GetGame().GetWorld())
			return;

		array<IEntity> activeEntities = {};
		GetGame().GetWorld().GetActiveEntities(activeEntities);
		foreach (IEntity entity : activeEntities)
			RegisterDamageSubject(entity);
	}

	protected void RegisterDamageSubject(IEntity actor)
	{
		if (!actor || FindDamageSubject(actor))
			return;

		SCR_CharacterDamageManagerComponent damageManager =
			SCR_CharacterDamageManagerComponent.Cast(
				SCR_DamageManagerComponent.GetDamageManager(actor)
			);
		if (!damageManager)
			return;

		HitZone healthHitZone = damageManager.GetDefaultHitZone();
		if (!healthHitZone || healthHitZone.IsProxy())
			return;

		AL_DamageScoreSubject subject = new AL_DamageScoreSubject(
			this,
			actor,
			damageManager,
			healthHitZone
		);
		m_aDamageSubjects.Insert(subject);
	}

	protected AL_DamageScoreSubject FindDamageSubject(IEntity actor)
	{
		if (!actor)
			return null;

		foreach (AL_DamageScoreSubject subject : m_aDamageSubjects)
		{
			if (subject && subject.GetActor() == actor)
				return subject;
		}

		return null;
	}

	protected void UnregisterDamageSubject(IEntity actor)
	{
		for (int index = m_aDamageSubjects.Count() - 1; index >= 0; index--)
		{
			AL_DamageScoreSubject subject = m_aDamageSubjects[index];
			if (!subject || subject.GetActor() != actor)
				continue;

			subject.Stop();
			m_aDamageSubjects.Remove(index);
		}
	}

	protected void StopAllDamageSubjects()
	{
		foreach (AL_DamageScoreSubject subject : m_aDamageSubjects)
		{
			if (subject)
				subject.Stop();
		}
		m_aDamageSubjects.Clear();
	}

	void RebaselineAllDamageSubjects(bool resetLifeState = false)
	{
		foreach (AL_DamageScoreSubject subject : m_aDamageSubjects)
		{
			if (subject)
				subject.Rebaseline(resetLifeState);
		}
	}

	protected void ScheduleHealthAudit()
	{
		if (m_bHealthAuditScheduled || !GetGame())
			return;

		m_bHealthAuditScheduled = true;
		GetGame().GetCallqueue().CallLater(
			AuditTrackedHealth,
			AL_SCORE_HEALTH_AUDIT_MS,
			true
		);
	}

	protected void AuditTrackedHealth()
	{
		if (!m_bRunning
			|| m_bIsProxy
			|| m_iMatchPhase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
		{
			return;
		}

		// This closes attribution gaps for native DOT and direct health mutations.
		// Ordinary damage callbacks run synchronously before this callqueue audit.
		RebaselineAllDamageSubjects();
	}

	protected void WriteScoreSnapshot()
	{
		m_iRoundTeamCount = m_aTeamScores.Count();
		for (int index = 0; index < AL_TeamScorePolicy.MAX_TEAMS; index++)
		{
			string key = "";
			int score = 0;
			int attainment = 0;
			if (index < m_aTeamScores.Count())
			{
				AL_TeamScoreRecord team = m_aTeamScores[index];
				key = team.m_sTeamKey;
				score = team.m_iScore;
				attainment = team.m_iAttainmentOrder;
			}
			switch (index)
			{
				case 0:
					m_sScoreTeamKey0 = key;
					m_iTeamScore0 = score;
					m_iTeamAttainment0 = attainment;
					break;
				case 1:
					m_sScoreTeamKey1 = key;
					m_iTeamScore1 = score;
					m_iTeamAttainment1 = attainment;
					break;
				case 2:
					m_sScoreTeamKey2 = key;
					m_iTeamScore2 = score;
					m_iTeamAttainment2 = attainment;
					break;
				case 3:
					m_sScoreTeamKey3 = key;
					m_iTeamScore3 = score;
					m_iTeamAttainment3 = attainment;
					break;
				case 4:
					m_sScoreTeamKey4 = key;
					m_iTeamScore4 = score;
					m_iTeamAttainment4 = attainment;
					break;
				case 5:
					m_sScoreTeamKey5 = key;
					m_iTeamScore5 = score;
					m_iTeamAttainment5 = attainment;
					break;
			}
		}
	}

	protected AL_TeamScoreRecord ReadScoreSlot(int index)
	{
		switch (index)
		{
			case 0: return new AL_TeamScoreRecord(m_sScoreTeamKey0, m_iTeamScore0, m_iTeamAttainment0);
			case 1: return new AL_TeamScoreRecord(m_sScoreTeamKey1, m_iTeamScore1, m_iTeamAttainment1);
			case 2: return new AL_TeamScoreRecord(m_sScoreTeamKey2, m_iTeamScore2, m_iTeamAttainment2);
			case 3: return new AL_TeamScoreRecord(m_sScoreTeamKey3, m_iTeamScore3, m_iTeamAttainment3);
			case 4: return new AL_TeamScoreRecord(m_sScoreTeamKey4, m_iTeamScore4, m_iTeamAttainment4);
			case 5: return new AL_TeamScoreRecord(m_sScoreTeamKey5, m_iTeamScore5, m_iTeamAttainment5);
		}
		return null;
	}

	protected void ReadScoreSnapshot()
	{
		m_aTeamScores.Clear();
		if (m_iRoundTeamCount < AL_TeamScorePolicy.MIN_TEAMS
			|| m_iRoundTeamCount > AL_TeamScorePolicy.MAX_TEAMS)
			return;
		for (int index = 0; index < m_iRoundTeamCount; index++)
		{
			AL_TeamScoreRecord team = ReadScoreSlot(index);
			if (!team || team.m_sTeamKey.IsEmpty()
				|| FindScoredTeam(team.m_sTeamKey) || team.m_iScore < 0)
			{
				m_aTeamScores.Clear();
				return;
			}
			m_aTeamScores.Insert(team);
		}
	}

	void PublishState()
	{
		MS_DeploymentStateComponent deployment = MS_DeploymentStateComponent.GetInstance();
		if (deployment)
			deployment.Publish(m_iMatchSequence, m_iMatchPhase, m_fPhaseEndsAtSeconds, m_sMatchArenaId, m_sMatchOverrideKey);
		WriteScoreSnapshot();
		m_iStateRevision++;
		Replication.BumpMe();
		OnMatchStateReplicated();
	}

	protected void OnMatchStateReplicated()
	{
		if (m_bIsProxy)
			ReadScoreSnapshot();
		AL_ScoreZoneSmokeComponent.UpdateAll(this);
		string targetPhase;
		if (m_bIsProxy
			&& System.GetCLIParam(
				"msValidatePlayerTransitions",
				targetPhase
			))
		{
			// string.Format resolves only %1-%9; wider diagnostics concatenate.
			string checkpoint = string.Format(
				"MS_PLAYER_TRANSITION_VALIDATION event=client_mode_snapshot targetPhase=%1 alPhase=%2 sequence=%3 phaseStarted=%4 phaseEnds=%5 scores=%6 winner=%7",
				targetPhase,
				GetMatchPhaseName(m_iMatchPhase),
				m_iMatchSequence,
				m_fPhaseStartedAtSeconds,
				m_fPhaseEndsAtSeconds,
				DescribeTeamScores(),
				m_sWinningTeam
			);
			checkpoint += string.Format(
				" draw=%1 completionReason=%2 revision=%3",
				m_bMatchDraw,
				m_iCompletionReason,
				m_iStateRevision
			);
			Print(checkpoint);
		}
		if (!m_bMatchStateInitialized)
		{
			if (m_MatchHUD) m_MatchHUD.Stop(true);
			m_MatchHUD = null;
		}
		else if (!System.IsConsoleApp())
		{
			if (!m_MatchHUD)
			{
				MS_MatchHUDContent content;
				if (m_bStandingsLine) content = new MS_StandingsLineHUD(MS_StandingsLineComponent.Cast(m_Owner.FindComponent(MS_StandingsLineComponent)));
				else content = new MS_TeamScoreHUD(new AL_TeamScoreHUDSource(this));
				m_MatchHUD = new MS_MatchHUD(new AL_MatchHUDSource(this), m_rScoreHUDLayout, content);
				m_MatchHUD.Start();
			}
			m_MatchHUD.OnSnapshotChanged();
		}
	}

	SizeLayoutWidget GetMatchCard()
	{
		if (!m_MatchHUD) return null;
		return m_MatchHUD.GetCard();
	}

	float GetDisplayedMatchSeconds(float now, out bool negative)
	{
		negative = false;
		if (m_iMatchPhase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
		{
			negative = true;
			return Math.Max(now - m_fPhaseStartedAtSeconds, 0);
		}
		if (m_iMatchPhase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING)
		{
			// STARTING deliberately shows the full upcoming match duration without
			// moving. Its own three-second deadline remains authoritative but hidden.
			return Math.Max(m_iRoundTimeLimitSeconds, 1);
		}

		return Math.Max(m_fPhaseEndsAtSeconds - now, 0);
	}

	string FormatDisplayScore(float score, string teamName)
	{
		int wholeScore = Math.Round(score);
		if (Math.AbsFloat(score - wholeScore) > AL_TeamScorePolicy.HEALTH_EPSILON)
		{
			PrintFormat(
				"AL_UI event=score_display_input_rejected reason=fractional_input team=%1 score=%2 revision=%3 safeText=%4",
				teamName,
				score,
				m_iStateRevision,
				wholeScore,
				level: LogLevel.ERROR
			);
		}
		return wholeScore.ToString();
	}

	// The HUD can detect presentation changes without allocating a display
	// snapshot on every animation tick. A late singleton is resolved as it is
	// for the initial presentation-readiness check.
	int GetTeamDisplayMetadataRevision()
	{
		if (!m_SaltLine)
			m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		if (!m_SaltLine)
			return -1;
		return m_SaltLine.GetTeamDisplayMetadataRevision();
	}

	string GetTeamDisplayName(string teamKey)
	{
		if (!m_SaltLine || !m_SaltLine.IsTeamDisplayStateReady())
			return "";

		foreach (SL_TeamDisplayInfo team : m_SaltLine.GetTeamDisplayInfo())
		{
			if (team && team.teamKey == teamKey)
				return team.displayName;
		}

		return "";
	}

	string GetMatchPhaseName(int phase)
	{
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING)
			return "PREPARING";
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING)
			return "STARTING";
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
			return "LIVE";
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
			return "COMPLETE";

		return "INVALID";
	}

}
