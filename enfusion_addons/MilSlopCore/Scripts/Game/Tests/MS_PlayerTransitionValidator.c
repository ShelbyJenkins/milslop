// Attended join/leave validation aid, driven by -msValidatePlayerTransitions
// PHASE. It exists only while that CLI parameter is present: the host asks
// MS_PlayerTransitionValidator.CreateIfRequested() once, gets null in every
// ordinary process, and pays one null check per tick thereafter.
//
// LOBBY, SELECTING, STARTING, COMPLETE, and TEARDOWN normally last a single
// host tick, which is far too short for a human to connect or disconnect
// inside. Holding one of them is therefore the whole point of this aid, and it
// is why the hold is a pull-based gate the host consults before advancing the
// coordinator rather than an observer polling from the side: an observer would
// never see those phases at all.
//
// This is a validation aid, not host behaviour. It never runs on a client, it
// never mutates match state, and the phases it holds are held only once.

class MS_PlayerTransitionValidator
{
	protected static const int HOLD_MS = 60000;

	protected int m_iHoldPhase = -1;
	protected bool m_bHoldStarted;
	protected bool m_bHoldComplete;
	protected WorldTimestamp m_HoldUntil;

	// Returns null unless the CLI parameter names a phase, so the host's only
	// production cost is the null field.
	static MS_PlayerTransitionValidator CreateIfRequested()
	{
		string phaseName;
		if (!System.GetCLIParam("msValidatePlayerTransitions", phaseName))
			return null;

		int holdPhase = ParsePhase(phaseName);
		if (holdPhase < 0)
		{
			PrintFormat(
				"MS_PLAYER_TRANSITION_VALIDATION event=configuration_failed requestedPhase=%1 reason=unknown_phase",
				phaseName,
				level: LogLevel.ERROR
			);
			return null;
		}

		MS_PlayerTransitionValidator validator =
			new MS_PlayerTransitionValidator();
		validator.m_iHoldPhase = holdPhase;
		int holdMs = 0;
		if (validator.PhaseNeedsHold())
			holdMs = HOLD_MS;
		PrintFormat(
			"MS_PLAYER_TRANSITION_VALIDATION event=configured targetPhase=%1 holdMs=%2",
			typename.EnumToString(MS_EHostPhase, holdPhase),
			holdMs
		);
		return validator;
	}

	// True while the host must not advance the coordinator. Consulted before
	// the initial start and before every tick.
	bool ShouldHoldPhase(MS_HostCoordinator coordinator, WorldTimestamp now)
	{
		if (!PhaseNeedsHold()
			|| m_bHoldComplete
			|| !coordinator
			|| coordinator.GetPhase() != m_iHoldPhase)
		{
			return false;
		}

		if (!m_bHoldStarted)
		{
			m_bHoldStarted = true;
			m_HoldUntil = now.PlusMilliseconds(HOLD_MS);
			// The held phase keeps its own timeout running, so extend it by the
			// same interval or a held PREPARING/STARTING would time out.
			coordinator.ExtendCurrentPhaseDeadline(HOLD_MS);
			WorldTimestamp zero;
			PrintFormat(
				"MS_PLAYER_TRANSITION_VALIDATION event=phase_held phase=%1 holdUntilMs=%2",
				typename.EnumToString(MS_EHostPhase, m_iHoldPhase),
				m_HoldUntil.DiffMilliseconds(zero)
			);
		}

		if (now.Less(m_HoldUntil))
			return true;

		m_bHoldComplete = true;
		PrintFormat(
			"MS_PLAYER_TRANSITION_VALIDATION event=phase_released phase=%1",
			typename.EnumToString(MS_EHostPhase, m_iHoldPhase)
		);
		return false;
	}

	void LogConnectionEvent(
		string eventName,
		int playerId,
		int connectedPlayers,
		MS_HostCoordinator coordinator)
	{
		if (!coordinator)
			return;

		MS_HostSnapshot snapshot = coordinator.BuildSnapshot(false);
		// string.Format resolves only %1-%9; wider diagnostics concatenate.
		string checkpoint = string.Format(
			"MS_PLAYER_TRANSITION_VALIDATION event=%1 playerId=%2 phase=%3 sequence=%4 generation=%5 entry=%6 arena=%7 mode=%8 ruleset=%9",
			eventName,
			playerId,
			typename.EnumToString(MS_EHostPhase, snapshot.m_ePhase),
			snapshot.m_iMatchSequence,
			snapshot.m_iGeneration,
			snapshot.m_sPlaylistEntryId,
			snapshot.m_sArenaId,
			snapshot.m_sModeId,
			snapshot.m_sRulesetId
		);
		checkpoint += string.Format(
			" connectedPlayers=%1 targetPhase=%2 phaseHeld=%3",
			connectedPlayers,
			typename.EnumToString(MS_EHostPhase, m_iHoldPhase),
			m_bHoldStarted && !m_bHoldComplete
		);
		Print(checkpoint);
	}

	protected bool PhaseNeedsHold()
	{
		return m_iHoldPhase == MS_EHostPhase.LOBBY
			|| m_iHoldPhase == MS_EHostPhase.SELECTING
			|| m_iHoldPhase == MS_EHostPhase.STARTING
			|| m_iHoldPhase == MS_EHostPhase.COMPLETE
			|| m_iHoldPhase == MS_EHostPhase.TEARDOWN;
	}

	protected static int ParsePhase(string phaseName)
	{
		if (phaseName == "LOBBY")
			return MS_EHostPhase.LOBBY;
		if (phaseName == "SELECTING")
			return MS_EHostPhase.SELECTING;
		if (phaseName == "PREPARING")
			return MS_EHostPhase.PREPARING;
		if (phaseName == "STARTING")
			return MS_EHostPhase.STARTING;
		if (phaseName == "LIVE")
			return MS_EHostPhase.LIVE;
		if (phaseName == "COMPLETE")
			return MS_EHostPhase.COMPLETE;
		if (phaseName == "TEARDOWN")
			return MS_EHostPhase.TEARDOWN;
		return -1;
	}
}
