// World-free authoritative host coordinator. A game-mode component can drive
// Tick from server time and replicate BuildSnapshot without changing these
// deterministic lifecycle rules.

enum MS_EStartStep
{
	RETIRING_WARMUP_PLAYERS,
	DISPOSING_WARMUP,
	PREPARING_MODE,
	BUILDING_COMBAT,
	STARTING_MODE
}

class MS_HostCoordinator
{
	protected static const int FAILED_MATCH_DELAY_MS = 1000;
	protected static const int FAILED_MATCH_DELAY_MAX_MS = 30000;

	protected bool m_bConfigured;
	protected bool m_bStopRequested;
	protected string m_sQueuedEntry;
	protected bool m_bAdminPick;
	protected ref MS_MatchVotes m_Votes = new MS_MatchVotes();
	protected bool m_bAdminEnded;
	protected bool m_bSingleMatch;
	protected bool m_bSingleMatchFinished;
	void SetSingleMatch() { m_bSingleMatch = true; }
	bool IsSingleMatchFinished() { return m_bSingleMatchFinished; }
	protected bool m_bTeardownBlocked;
	protected bool m_bPlayersRetired;
	protected bool m_bMatchDisposed;
	protected string m_sWorldId;
	protected int m_iMatchSequence;
	protected int m_iGeneration;
	protected int m_iPlayerCount;
	protected int m_iConsecutiveFailedMatches;
	protected WorldTimestamp m_NextSelectionAt;
	protected int m_iCompletedMatches;
	protected int m_iCompletedSinceReload;
	protected MS_EOperationStatus m_eOperationStatus;
	protected MS_EHostFailure m_eLastFailure;
	protected string m_sLastFailureReason;

	protected ref MS_HostPolicy m_Policy;
	protected ref MS_Playlist m_Playlist;
	protected ref MS_ArenaCatalog m_Arenas;
	protected ref MS_SelectionHistory m_History;
	protected ref MS_HostStateMachine m_State = new MS_HostStateMachine();
	protected ref MS_SelectionDecision m_CurrentSelection;
	protected ref MS_MatchContext m_CurrentContext;
	protected MS_ArenaBinding m_CurrentArenaBinding;
	protected ref MS_ModeModule m_CurrentMode;
	protected ref MS_MatchResult m_CurrentResult;
	protected bool m_bArenaActive;
	protected bool m_bModePrepareBegun;
	protected bool m_bWarmupBegun;
	protected ref MS_WarmupLifecycle m_Warmup = new MS_WarmupLifecycle();
	void SetWarmupLifecycle(MS_WarmupLifecycle warmup) { m_Warmup = warmup; }
	protected MS_EStartStep m_eStartStep;
	protected ref MS_MatchEnvironmentRandomSource m_EnvironmentRandom =
		new MS_MatchEnvironmentRandomSource();
	// Engine-free no-op by default so world-free fixtures stay deterministic.
	// The concrete host injects the match ownership service.
	protected ref MS_MatchLifecycleService m_MatchLifecycle =
		new MS_MatchLifecycleService();

	// Fixtures replace environment draws in the lifecycle so a
	// random time window or weather set resolves to a known value.
	void SetEnvironmentRandomSource(
		MS_MatchEnvironmentRandomSource randomSource)
	{
		if (randomSource)
			m_EnvironmentRandom = randomSource;
	}

	void SetMatchLifecycleService(MS_MatchLifecycleService service)
	{
		if (service)
			m_MatchLifecycle = service;
	}

	bool Configure(
		string worldId,
		MS_HostPolicy policy,
		MS_Playlist playlist,
		MS_ArenaCatalog arenas,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (worldId.IsEmpty())
		{
			rejectionReason = "host world id is empty";
			return false;
		}

		if (!policy || !policy.IsValid(rejectionReason))
			return false;

		if (!playlist || !playlist.IsValid(rejectionReason))
		{
			return false;
		}

		if (!arenas || arenas.Count() == 0)
		{
			rejectionReason = "host arena catalog is empty";
			return false;
		}

		if (m_State.GetPhase() != MS_EHostPhase.LOBBY)
		{
			rejectionReason = "host can only be configured in lobby";
			return false;
		}

		m_sWorldId = worldId;
		m_Policy = policy;
		m_Playlist = playlist;
		m_Arenas = arenas;
		m_History = new MS_SelectionHistory();
		m_bConfigured = true;
		return true;
	}

	bool Start(WorldTimestamp now, int playerCount, out string rejectionReason)
	{
		rejectionReason = "";
		if (!m_bConfigured)
		{
			rejectionReason = "host is not configured";
			return false;
		}

		if (m_State.GetPhase() != MS_EHostPhase.LOBBY)
		{
			rejectionReason = "host is not in lobby";
			return false;
		}

		m_iPlayerCount = Math.Max(playerCount, 0);
		m_bStopRequested = false;
		ClearFailure();
		return m_State.TryTransition(
			MS_EHostPhase.SELECTING,
			now,
			0,
			rejectionReason
		);
	}

	void Tick(WorldTimestamp now, int playerCount)
	{
		m_iPlayerCount = Math.Max(playerCount, 0);
		switch (m_State.GetPhase())
		{
			case MS_EHostPhase.LOBBY:
				return;

			case MS_EHostPhase.SELECTING:
				TickSelecting(now);
				return;

			case MS_EHostPhase.PREPARING:
				TickPreparing(now);
				return;

			case MS_EHostPhase.STARTING:
				TickStarting(now);
				return;

			case MS_EHostPhase.LIVE:
				TickLive(now);
				if (GetPhase() != MS_EHostPhase.LIVE)
				{
					m_bAdminPick = !m_sQueuedEntry.IsEmpty();
					m_sQueuedEntry = m_Votes.Resolve(m_iPlayerCount, m_sQueuedEntry);
				}
				return;

			case MS_EHostPhase.COMPLETE:
				TickComplete(now);
				return;

			case MS_EHostPhase.TEARDOWN:
				TickTeardown(now);
				return;
		}
	}

	void RequestStop(WorldTimestamp now)
	{
		m_bStopRequested = true;
		m_sQueuedEntry = "";
		m_bAdminPick = false;
		m_Votes = new MS_MatchVotes();
		CancelReload();
		if (m_State.GetPhase() == MS_EHostPhase.LOBBY)
			return;

		if (m_State.GetPhase() == MS_EHostPhase.SELECTING && !m_CurrentContext)
		{
			string transitionFailure;
			m_State.TryTransition(
				MS_EHostPhase.LOBBY,
				now,
				0,
				transitionFailure
			);
			return;
		}

		EnterTeardown(now);
	}

	MS_EHostPhase GetPhase()
	{
		return m_State.GetPhase();
	}

	void Shutdown()
	{
		ForceTeardown();
		m_CurrentMode = null;
		m_CurrentArenaBinding = null;
		m_CurrentContext = null;
	}

	int GetGeneration()
	{
		return m_iGeneration;
	}

	void ExtendCurrentPhaseDeadline(int extensionMs)
	{
		m_State.ExtendDeadline(extensionMs);
	}

	// Lets a mode drop a late asynchronous callback that belongs to a match the
	// host has already moved past. Deliberately false outside the three active
	// phases: during COMPLETE and TEARDOWN the match is being wound down, so
	// nothing new should attach to it.
	bool AcceptsGeneration(int generation)
	{
		MS_EHostPhase phase = m_State.GetPhase();
		if (phase != MS_EHostPhase.PREPARING
			&& phase != MS_EHostPhase.STARTING
			&& phase != MS_EHostPhase.LIVE)
		{
			return false;
		}

		return m_CurrentContext && generation == m_iGeneration;
	}

	ResourceName GetCurrentStartMessageLayout()
	{
		if (!m_CurrentSelection || !m_CurrentSelection.m_Entry) return "";
		return m_CurrentSelection.m_Entry.m_rStartMessageLayout;
	}

	bool GetCurrentLoadingScreenLocation(out string name, out vector centre)
	{
		if (!m_CurrentSelection || !m_CurrentSelection.m_Entry || !m_CurrentContext || !m_CurrentContext.m_ArenaLayer)
			return false;
		name = m_CurrentSelection.m_Entry.m_sLoadingScreenLocation;
		centre = m_CurrentContext.m_ArenaLayer.GetOrigin();
		return true;
	}

	string GetCurrentEntryId()
	{
		if (!m_CurrentSelection || !m_CurrentSelection.m_Entry)
			return "";
		return m_CurrentSelection.m_Entry.m_sEntryId;
	}

	MS_ResolvedMatchEnvironment GetCurrentEnvironment()
	{
		if (!m_CurrentContext)
			return null;
		return m_CurrentContext.m_Environment;
	}

	bool IsTeardownBlocked() { return m_bTeardownBlocked; }

	int GetOwnedEntityCount()
	{
		if (!m_CurrentContext) return 0;
		int count;
		if (m_CurrentContext.m_Entities) count += m_CurrentContext.m_Entities.CountRemaining();
		if (m_CurrentContext.m_WarmupEntities) count += m_CurrentContext.m_WarmupEntities.CountRemaining();
		return count;
	}

	bool IsReloadDue()
	{
		return m_Policy && m_iCompletedSinceReload >= m_Policy.m_iMatchesBetweenReloads;
	}

	MS_RotationState SaveRotation()
	{
		if (m_State.GetPhase() != MS_EHostPhase.SELECTING || m_CurrentContext || !IsReloadDue())
			return null;
		MS_RotationState state = new MS_RotationState();
		state.m_sWorldId = m_sWorldId;
		state.m_iMatchSequence = m_iMatchSequence;
		state.m_iGeneration = m_iGeneration;
		state.m_iCompletedMatches = m_iCompletedMatches;
		state.m_sQueuedEntry = m_sQueuedEntry;
		state.m_bAdminPick = m_bAdminPick;
		m_History.SaveRotation(state);
		return state;
	}

	void RestoreRotation(MS_RotationState state)
	{
		m_iMatchSequence = state.m_iMatchSequence;
		m_iGeneration = state.m_iGeneration;
		m_iCompletedMatches = state.m_iCompletedMatches;
		m_sQueuedEntry = state.m_sQueuedEntry;
		m_bAdminPick = state.m_bAdminPick;
		m_History.RestoreRotation(state);
	}

	void CancelReload()
	{
		m_iCompletedSinceReload = 0;
	}

	// includeMatchDetail deep-copies the current result and rebuilds the mode's
	// join-in-progress payload. Callers that only read the header fields pass
	// false; those two allocations are the expensive part and the header path
	// runs on every host tick.
	MS_HostSnapshot BuildSnapshot(bool includeMatchDetail = true)
	{
		MS_HostSnapshot snapshot = new MS_HostSnapshot();
		snapshot.m_ePhase = m_State.GetPhase();
		snapshot.m_iMatchSequence = m_iMatchSequence;
		snapshot.m_iGeneration = m_iGeneration;
		WorldTimestamp zero;
		snapshot.m_iPhaseEnteredAtMs = m_State.GetPhaseEnteredAt().DiffMilliseconds(zero);
		snapshot.m_iPhaseDeadlineAtMs = m_State.GetPhaseDeadline().DiffMilliseconds(zero);
		snapshot.m_sWorldId = m_sWorldId;
		snapshot.m_eLastFailure = m_eLastFailure;
		snapshot.m_sLastFailureReason = m_sLastFailureReason;

		if (m_CurrentContext)
		{
			snapshot.m_sPlaylistEntryId = m_CurrentContext.m_sPlaylistEntryId;
			snapshot.m_sArenaId = m_CurrentContext.m_sArenaId;
			snapshot.m_sModeId = m_CurrentContext.m_sModeId;
			snapshot.m_sRulesetId = m_CurrentContext.m_sRulesetId;
		}

		if (!includeMatchDetail)
			return snapshot;

		if (m_CurrentResult)
			snapshot.m_Result = m_CurrentResult.CreateRuntimeCopy();

		if (m_CurrentMode && m_bModePrepareBegun)
			snapshot.m_ModeState = m_CurrentMode.BuildJoinInProgressState();
		if (!snapshot.m_ModeState)
			snapshot.m_ModeState = new MS_ModeJoinInProgressState();
		return snapshot;
	}

	protected void TickSelecting(WorldTimestamp now)
	{
		if (IsReloadDue())
			return;
		if (now.Less(m_NextSelectionAt))
			return;
		MS_SelectionDecision decision;
		string failureReason;
		if (!MS_PlaylistSelector.TrySelect(
			m_sWorldId,
			m_iPlayerCount,
			m_Playlist,
			m_Arenas,
			m_History,
			decision,
			failureReason,
			m_sQueuedEntry,
			m_bAdminPick))
		{
			SetFailure(MS_EHostFailure.NO_COMPATIBLE_ENTRY, failureReason);
			if (m_bSingleMatch && m_iPlayerCount > 0) m_bSingleMatchFinished = true;
			string transitionFailure;
			m_State.TryTransition(
				MS_EHostPhase.LOBBY,
				now,
				0,
				transitionFailure
			);
			return;
		}

		m_sQueuedEntry = "";
		m_bAdminPick = false;
		m_CurrentSelection = decision;
		m_iMatchSequence++;
		m_iGeneration++;
		m_CurrentResult = null;
		m_bModePrepareBegun = false;
		m_bWarmupBegun = false;
		ClearFailure();
		// The context carries the resolved match environment, so it must exist
		// before the arena binding activates the world for this match.
		m_CurrentContext = CreateContext(decision, now, failureReason);
		if (!m_CurrentContext)
		{
			SetFailure(MS_EHostFailure.INVALID_CONFIGURATION, failureReason);
			EnterTeardown(now);
			return;
		}

		// Arena builders need ownership before they can create any content.
		string lifecycleFailure;
		if (!m_MatchLifecycle.OnMatchCreated(m_CurrentContext, lifecycleFailure))
		{
			SetFailure(MS_EHostFailure.MATCH_ROOT_FAILED, lifecycleFailure);
			EnterTeardown(now);
			return;
		}

		m_CurrentArenaBinding = m_Arenas.FindBinding(
			decision.m_Entry.m_sArenaId
		);
		if (!m_CurrentArenaBinding)
		{
			failureReason = "selected arena has no runtime binding";
			SetFailure(MS_EHostFailure.ARENA_ACTIVATION_FAILED, failureReason);
			EnterTeardown(now);
			return;
		}
		if (!m_CurrentArenaBinding.Activate(m_CurrentContext, failureReason))
		{
			m_CurrentArenaBinding.ForceDeactivate();
			if (failureReason.IsEmpty())
				failureReason = "selected arena binding rejected activation";
			SetFailure(MS_EHostFailure.ARENA_ACTIVATION_FAILED, failureReason);
			EnterTeardown(now);
			return;
		}
		m_bArenaActive = true;

		m_CurrentMode = decision.m_Entry.m_Mode.CreateMode(m_CurrentContext);
		if (!m_CurrentMode)
		{
			SetFailure(
				MS_EHostFailure.MODE_CREATION_FAILED,
				"selected mode factory returned null"
			);
			EnterTeardown(now);
			return;
		}

		string transitionFailure;
		if (!m_State.TryTransition(
			MS_EHostPhase.PREPARING,
			now,
			m_Policy.m_iPrepareTimeoutMs,
			transitionFailure))
		{
			SetFailure(MS_EHostFailure.INVALID_CONFIGURATION, transitionFailure);
			EnterTeardown(now);
			return;
		}

		PollArenaPreparation(now);
	}

	protected void PollArenaPreparation(WorldTimestamp now)
	{
		string failureReason;
		m_eOperationStatus = m_CurrentArenaBinding.PollActivation(failureReason);
		if (m_eOperationStatus == MS_EOperationStatus.PENDING)
			return;
		if (m_eOperationStatus == MS_EOperationStatus.FAILED)
		{
			SetFailure(MS_EHostFailure.ARENA_ACTIVATION_FAILED, failureReason);
			EnterTeardown(now);
			return;
		}
		m_bWarmupBegun = true;
		m_eOperationStatus = m_Warmup.Begin(m_CurrentContext, failureReason);
		if (m_eOperationStatus == MS_EOperationStatus.FAILED)
		{
			SetFailure(MS_EHostFailure.MODE_PREPARE_FAILED, failureReason);
			EnterTeardown(now);
		}
	}

	protected void TickPreparing(WorldTimestamp now)
	{
		if (m_State.IsTimedOut(now))
		{
			SetFailure(MS_EHostFailure.PREPARE_TIMEOUT, "arena or mode preparation timed out");
			EnterTeardown(now);
			return;
		}

		if (!m_bWarmupBegun)
		{
			PollArenaPreparation(now);
			return;
		}

		string failureReason;
		if (m_eOperationStatus == MS_EOperationStatus.PENDING)
			m_eOperationStatus = m_Warmup.Poll(failureReason);

		if (m_eOperationStatus == MS_EOperationStatus.FAILED)
		{
			SetFailure(MS_EHostFailure.MODE_PREPARE_FAILED, failureReason);
			EnterTeardown(now);
			return;
		}

		if (m_eOperationStatus != MS_EOperationStatus.SUCCEEDED)
			return;

		string transitionFailure;
		if (!m_State.TryTransition(
			MS_EHostPhase.STARTING,
			now,
			m_Policy.m_iStartTimeoutMs,
			transitionFailure))
		{
			SetFailure(MS_EHostFailure.INVALID_CONFIGURATION, transitionFailure);
			EnterTeardown(now);
			return;
		}

		m_eStartStep = MS_EStartStep.RETIRING_WARMUP_PLAYERS;
		m_MatchLifecycle.CloseWarmup();
		m_eOperationStatus = m_Warmup.BeginRetirement(failureReason);
		if (m_eOperationStatus == MS_EOperationStatus.FAILED)
		{
			SetFailure(MS_EHostFailure.MODE_START_FAILED, failureReason);
			EnterTeardown(now);
		}
	}

	protected void TickStarting(WorldTimestamp now)
	{
		if (m_State.IsTimedOut(now))
		{
			SetFailure(MS_EHostFailure.START_TIMEOUT, "match start timed out during " + typename.EnumToString(MS_EStartStep, m_eStartStep));
			EnterTeardown(now);
			return;
		}

		string failureReason;
		if (m_eOperationStatus == MS_EOperationStatus.PENDING)
		{
			switch (m_eStartStep)
			{
				case MS_EStartStep.RETIRING_WARMUP_PLAYERS:
					m_eOperationStatus = m_Warmup.PollRetirement(failureReason);
					break;
				case MS_EStartStep.DISPOSING_WARMUP:
					m_eOperationStatus = m_MatchLifecycle.PollWarmupDisposal(failureReason);
					break;
				case MS_EStartStep.PREPARING_MODE:
					m_eOperationStatus = m_CurrentMode.PollPrepare(failureReason);
					break;
				case MS_EStartStep.BUILDING_COMBAT:
					m_eOperationStatus = m_CurrentArenaBinding.PollCombatConstruction(failureReason);
					break;
				case MS_EStartStep.STARTING_MODE:
					m_eOperationStatus = m_CurrentMode.PollStart(failureReason);
					break;
			}
		}

		if (m_eOperationStatus == MS_EOperationStatus.FAILED)
		{
			FailStartStep(now, failureReason);
			return;
		}

		if (m_eOperationStatus != MS_EOperationStatus.SUCCEEDED)
			return;

		// Advance at most one step per tick. A verified disposal is a hard
		// boundary before construction, and construction precedes all placement.
		if (m_eStartStep != MS_EStartStep.STARTING_MODE)
		{
			switch (m_eStartStep)
			{
				case MS_EStartStep.RETIRING_WARMUP_PLAYERS:
					m_eStartStep = MS_EStartStep.DISPOSING_WARMUP;
					m_eOperationStatus = m_MatchLifecycle.PollWarmupDisposal(failureReason);
					break;
				case MS_EStartStep.DISPOSING_WARMUP:
					m_Warmup.Stop();
					m_eStartStep = MS_EStartStep.PREPARING_MODE;
					m_bModePrepareBegun = true;
					m_eOperationStatus = m_CurrentMode.BeginPrepare(m_CurrentContext, failureReason);
					break;
				case MS_EStartStep.PREPARING_MODE:
					m_eStartStep = MS_EStartStep.BUILDING_COMBAT;
					m_eOperationStatus = m_CurrentArenaBinding.BeginCombatConstruction(failureReason);
					break;
				case MS_EStartStep.BUILDING_COMBAT:
					m_eStartStep = MS_EStartStep.STARTING_MODE;
					m_eOperationStatus = m_CurrentMode.BeginStart(failureReason);
					break;
			}
			if (m_eOperationStatus == MS_EOperationStatus.FAILED)
			{
				FailStartStep(now, failureReason);
			}
			return;
		}

		if (!m_CurrentMode.GoLive(failureReason))
		{
			FailStartStep(now, failureReason);
			return;
		}

		string transitionFailure;
		if (!m_State.TryTransition(
			MS_EHostPhase.LIVE,
			now,
			0,
			transitionFailure
		))
		{
			SetFailure(MS_EHostFailure.INVALID_CONFIGURATION, transitionFailure);
			EnterTeardown(now);
		}
	}

	protected void FailStartStep(WorldTimestamp now, string failureReason)
	{
		MS_EHostFailure failure = MS_EHostFailure.MODE_START_FAILED;
		if (m_eStartStep == MS_EStartStep.PREPARING_MODE)
			failure = MS_EHostFailure.MODE_PREPARE_FAILED;
		if (m_eStartStep == MS_EStartStep.BUILDING_COMBAT)
			failure = MS_EHostFailure.ARENA_ACTIVATION_FAILED;
		SetFailure(failure, failureReason);
		EnterTeardown(now);
	}

	bool CanChooseNextMatch()
	{
		return !m_bSingleMatch && !m_bStopRequested && GetPhase() == MS_EHostPhase.LIVE && !m_bAdminEnded;
	}

	// Keep below-minimum matchups after the voting rows for admin selection.
	int GetMatchChoices(notnull array<string> choices, notnull array<string> labels)
	{
		int votingChoices = choices.Count();
		foreach (MS_PlaylistEntry entry : m_Playlist.GetEntries())
		{
			MS_ArenaDefinition arena;
			string reason;
			if (!MS_PlaylistSelector.TryResolveCompatibility(m_sWorldId, m_iPlayerCount, entry, m_Arenas, arena, reason, true))
				continue;
			int index = choices.Count();
			if (entry.SupportsPlayerCount(m_iPlayerCount)) index = votingChoices++;
			choices.InsertAt(entry.m_sEntryId, index);
			labels.InsertAt(entry.m_sMenuLabel, index);
		}
		return votingChoices;
	}

	MS_MatchVotes GetVotes() { return m_Votes; }
	string GetQueuedEntry() { return m_sQueuedEntry; }
	int GetPlayerCount() { return m_iPlayerCount; }

	void RequestNextMatch(string entryId, bool endNow)
	{
		m_sQueuedEntry = entryId;
		m_bAdminEnded = endNow;
	}

	protected void TickLive(WorldTimestamp now)
	{
		if (m_bAdminEnded)
		{
			m_CurrentMode.EndLive();
			EnterTeardown(now);
			return;
		}

		MS_MatchResult result;
		string failureReason;
		MS_EOperationStatus matchStatus = MS_EOperationStatus.FAILED;
		if (m_CurrentMode.CheckLive(failureReason))
			matchStatus = m_CurrentMode.PollMatch(result, failureReason);
		if (matchStatus == MS_EOperationStatus.PENDING)
			return;

		if (matchStatus == MS_EOperationStatus.FAILED)
		{
			SetFailure(MS_EHostFailure.MODE_RUNTIME_FAILED, failureReason);
			EnterTeardown(now);
			return;
		}

		m_CurrentMode.EndLive();
		if (!result || !result.IsFor(m_CurrentContext, failureReason))
		{
			SetFailure(MS_EHostFailure.INVALID_MATCH_RESULT, failureReason);
			EnterTeardown(now);
			return;
		}

		m_CurrentResult = result.CreateRuntimeCopy();
		string transitionFailure;
		if (!m_State.TryTransition(
			MS_EHostPhase.COMPLETE,
			now,
			m_Policy.m_iCompleteDurationMs,
			transitionFailure
		))
		{
			SetFailure(MS_EHostFailure.INVALID_CONFIGURATION, transitionFailure);
			EnterTeardown(now);
		}
	}

	protected void TickComplete(WorldTimestamp now)
	{
		if (m_Policy.m_iCompleteDurationMs > 0 && !m_State.IsTimedOut(now))
		{
			m_CurrentMode.PollResults();
			return;
		}

		EnterTeardown(now);
	}

	protected void EnterTeardown(WorldTimestamp now)
	{
		if (m_State.GetPhase() == MS_EHostPhase.TEARDOWN)
			return;

		string transitionFailure;
		if (!m_State.TryTransition(
			MS_EHostPhase.TEARDOWN,
			now,
			m_Policy.m_iTeardownTimeoutMs,
			transitionFailure))
		{
			SetFailure(MS_EHostFailure.INVALID_CONFIGURATION, transitionFailure);
			return;
		}

		m_Warmup.Stop();
		m_MatchLifecycle.CloseMatch();
		m_bPlayersRetired = false;
		m_bMatchDisposed = false;
		if (!m_CurrentMode || !m_bModePrepareBegun)
		{
			m_eOperationStatus = MS_EOperationStatus.SUCCEEDED;
			return;
		}

		string failureReason;
		m_eOperationStatus = m_CurrentMode.BeginTeardown(failureReason);
		if (m_eOperationStatus == MS_EOperationStatus.FAILED)
			SetFailure(MS_EHostFailure.MODE_TEARDOWN_FAILED, failureReason);
	}

	protected void TickTeardown(WorldTimestamp now)
	{
		if (m_bTeardownBlocked) return;
		if (m_bMatchDisposed)
		{
			FinishWhenPeersRetired(now);
			return;
		}
		if (m_State.IsTimedOut(now))
		{
			BlockTeardown(MS_EHostFailure.TEARDOWN_TIMEOUT, "teardown did not finish; rotation stopped with ownership retained");
			return;
		}

		string failureReason;
		if (!m_bPlayersRetired)
		{
			MS_EOperationStatus retirement = m_MatchLifecycle.PollPlayerRetirement(failureReason);
			if (retirement == MS_EOperationStatus.PENDING) return;
			if (retirement == MS_EOperationStatus.FAILED)
			{
				BlockTeardown(MS_EHostFailure.PLAYER_RETIREMENT_FAILED, failureReason);
				return;
			}
			m_bPlayersRetired = true;
		}

		if (m_eOperationStatus == MS_EOperationStatus.PENDING && m_CurrentMode)
			m_eOperationStatus = m_CurrentMode.PollTeardown(failureReason);
		if (m_eOperationStatus == MS_EOperationStatus.FAILED)
		{
			if (!failureReason.IsEmpty()) SetFailure(MS_EHostFailure.MODE_TEARDOWN_FAILED, failureReason);
			if (m_CurrentMode && m_bModePrepareBegun) m_CurrentMode.ForceTeardown();
			m_eOperationStatus = MS_EOperationStatus.SUCCEEDED;
		}
		if (m_eOperationStatus != MS_EOperationStatus.SUCCEEDED) return;

		if (m_bArenaActive && m_CurrentArenaBinding)
		{
			if (!m_CurrentArenaBinding.Deactivate(failureReason))
			{
				if (failureReason.IsEmpty())
					failureReason = "selected arena binding rejected deactivation";
				SetFailure(
					MS_EHostFailure.ARENA_TEARDOWN_FAILED,
					failureReason
				);
				m_CurrentArenaBinding.ForceDeactivate();
			}
			m_bArenaActive = false;
		}

		// Mode producers have stopped. Dispose only this match's ownership;
		// native world garbage remains on its ordinary policy.
		string disposalFailure;
		MS_EOperationStatus disposalStatus =
			m_MatchLifecycle.PollMatchDisposal(disposalFailure);
		if (disposalStatus == MS_EOperationStatus.PENDING)
			return;
		if (disposalStatus == MS_EOperationStatus.FAILED)
		{
			BlockTeardown(MS_EHostFailure.MATCH_DISPOSAL_FAILED, disposalFailure);
			return;
		}

		m_bMatchDisposed = true;
		FinishWhenPeersRetired(now);
	}

	protected void FinishWhenPeersRetired(WorldTimestamp now)
	{
		if (m_MatchLifecycle.PollMatchPeerRetirement(m_iGeneration, m_State.IsTimedOut(now)))
			FinishTeardown(now);
	}

	protected void BlockTeardown(MS_EHostFailure failure, string reason)
	{
		m_bTeardownBlocked = true;
		if (m_bSingleMatch) m_bSingleMatchFinished = true;
		SetFailure(failure, reason);
		PrintFormat("MS_HOST event=teardown_blocked generation=%1 failure=%2 reason=%3",
			m_iGeneration, typename.EnumToString(MS_EHostFailure, failure), reason, level: LogLevel.ERROR);
		m_MatchLifecycle.ReportDisposalFailure();
	}

	// Only world shutdown can bypass the retirement barrier. A failed live
	// teardown keeps its context and ownership instead of selecting again.
	protected void ForceTeardown()
	{
		m_Warmup.Stop();
		m_MatchLifecycle.CloseMatch();
		if (m_CurrentMode && m_bModePrepareBegun)
			m_CurrentMode.ForceTeardown();
		if (m_bArenaActive && m_CurrentArenaBinding)
		{
			m_CurrentArenaBinding.ForceDeactivate();
			m_bArenaActive = false;
		}
		m_MatchLifecycle.DisposeMatch();
	}

	protected void FinishTeardown(WorldTimestamp now)
	{
		if (m_bSingleMatch)
		{
			m_bStopRequested = true;
			m_bSingleMatchFinished = true;
		}
		if (m_CurrentSelection && m_CurrentSelection.m_Entry)
			m_History.Record(m_CurrentSelection.m_Entry.m_sEntryId);

		// A match without a result failed. Each further failure in a row doubles
		// the pause before the next selection, so a failure that repeats cannot
		// rerun selection and teardown every few ticks.
		int delayMs;
		if (m_bAdminEnded)
		{
			m_bAdminEnded = false;
			m_iConsecutiveFailedMatches = 0;
			m_iCompletedSinceReload++;
		}
		else if (m_CurrentResult)
		{
			m_iConsecutiveFailedMatches = 0;
			m_iCompletedMatches++;
			if (!m_bStopRequested) m_iCompletedSinceReload++;
		}
		else if (!m_bStopRequested)
		{
			m_iConsecutiveFailedMatches++;
			delayMs = FAILED_MATCH_DELAY_MS;
			for (int failure = 1; failure < m_iConsecutiveFailedMatches && delayMs < FAILED_MATCH_DELAY_MAX_MS; failure++)
				delayMs *= 2;
			delayMs = Math.Min(delayMs, FAILED_MATCH_DELAY_MAX_MS);
			PrintFormat("MS_HOST event=selection_delayed failedMatches=%1 delayMs=%2",
				m_iConsecutiveFailedMatches, delayMs, level: LogLevel.WARNING);
		}
		m_NextSelectionAt = now.PlusMilliseconds(delayMs);

		m_CurrentMode = null;
		m_CurrentArenaBinding = null;
		m_CurrentContext = null;
		m_CurrentSelection = null;
		m_CurrentResult = null;
		m_eOperationStatus = MS_EOperationStatus.PENDING;

		string transitionFailure;
		if (m_bStopRequested)
		{
			m_State.TryTransition(
				MS_EHostPhase.LOBBY,
				now,
				0,
				transitionFailure
			);
			return;
		}

		m_State.TryTransition(
			MS_EHostPhase.SELECTING,
			now,
			0,
			transitionFailure
		);
	}

	protected MS_MatchContext CreateContext(
		MS_SelectionDecision decision,
		WorldTimestamp now,
		out string rejectionReason)
	{
		rejectionReason = "";
		MS_ResolvedMatchEnvironment environment;
		if (!MS_MatchEnvironmentResolver.Resolve(
			decision.m_Entry.m_Environment,
			m_Policy.m_DefaultEnvironment,
			m_EnvironmentRandom,
			environment,
			rejectionReason))
		{
			return null;
		}

		MS_MatchContext context = new MS_MatchContext();
		context.m_iMatchSequence = m_iMatchSequence;
		context.m_iGeneration = m_iGeneration;
		context.m_iSelectedPlayerCount = m_iPlayerCount;
		context.m_iMaximumPlayers = decision.m_Entry.m_iMaximumPlayers;
		context.m_CreatedAt = now;
		context.m_iCompleteDurationMs = m_Policy.m_iCompleteDurationMs;
		context.m_sPlaylistEntryId = decision.m_Entry.m_sEntryId;
		context.m_sWorldId = decision.m_Entry.m_sWorldId;
		context.m_sArenaId = decision.m_Entry.m_sArenaId;
		context.m_sModeId = decision.m_Entry.m_sModeId;
		context.m_sRulesetId = decision.m_Entry.m_sRulesetId;
		context.m_Environment = environment;
		return context;
	}

	protected void SetFailure(MS_EHostFailure failure, string failureReason)
	{
		m_eLastFailure = failure;
		m_sLastFailureReason = failureReason;
	}

	protected void ClearFailure()
	{
		m_eLastFailure = MS_EHostFailure.NONE;
		m_sLastFailureReason = "";
	}
}
