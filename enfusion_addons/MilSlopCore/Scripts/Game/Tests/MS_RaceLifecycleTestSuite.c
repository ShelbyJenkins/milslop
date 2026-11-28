// Exercise the race's lifecycle decisions; replace only engine queries and AI work.
// Multiplayer ownership, seat replication and client preload still need a hosted run.
class MS_RaceLifecycleFixture : MS_RaceModeModule
{
	bool m_bAlive = true;
	bool m_bSeated;
	bool m_bPlayerCurrent = true;
	bool m_bOpen = true;
	int m_iSequence = 7;
	int m_iPhase = MS_EMatchPhase.MS_MATCH_PHASE_STARTING;
	float m_fNow = 10;
	int m_iAIClaims;
	int m_iVehicleResumes;
	int m_iRouteStarts;
	ref MS_Participant m_TestParticipant = new MS_Participant();

	void SetStarted(bool started) { m_bStarted = started; }
	void RegisterRacer(MS_Racer racer) { m_aRacers.Insert(racer); }
	void UnregisterRacer(MS_Racer racer) { m_aRacers.RemoveItem(racer); }
	bool ActivateStandIn(MS_Racer racer, out string reason) { return StartStandInDriver(racer, reason); }
	bool CanReclaim(MS_Racer racer) { return CanTakeDriver(racer); }
	void Disconnect(MS_Racer racer) { StandIn(racer, 10000); }
	void StopRace() { StopDrivers(); }
	void EndRequest(MS_Racer racer) { RejectPad(racer, "test request ended"); }

	override protected bool IsAlive(IEntity character) { return m_bAlive; }
	override protected bool IsSeated(MS_Racer racer) { return m_bSeated; }
	override protected bool IsPossessionPlayerCurrent(MS_RaceTakeover takeover) { return m_bPlayerCurrent; }
	override protected bool IsPossessionMatchCurrent(MS_RaceTakeover takeover)
	{
		return takeover.AcceptsMatch(m_iSequence, m_iPhase, m_bStarted, m_bOpen, m_fNow);
	}

	override protected bool TakeControlOfStandIn(MS_Racer racer, out string reason)
	{
		reason = "";
		m_iAIClaims++;
		return true;
	}

	override protected bool ResumeStandInVehicle(MS_Racer racer, out string reason)
	{
		reason = "";
		m_iVehicleResumes++;
		return true;
	}

	override protected void StartBot(MS_Racer racer, int firstWaypoint) { m_iRouteStarts++; }
}

class MS_RaceCancelledPossession : MS_RaceTakeover
{
	int m_iCancellations;
	bool m_bDetachedBeforeResponse;

	override void Cancel()
	{
		m_iCancellations++;
		m_bDetachedBeforeResponse = !m_Racer.m_Takeover;
		// Native cancellation sends a failure synchronously.
		Finish(false);
	}
}

class MS_RaceLifecycleTestSuite
{
	static void Run(MS_CoreTestState state)
	{
		TestFailedPad(state);
		TestMissingVehicle(state);
		TestUnseatedReclaim(state);
		TestPossessionLifetime(state);
		TestCancellation(state);
	}

	protected static void TestFailedPad(MS_CoreTestState state)
	{
		MS_RaceLifecycleFixture mode = new MS_RaceLifecycleFixture();
		MS_Racer racer = new MS_Racer();
		racer.m_sPadKey = "area:spawn:1";
		racer.m_iRequestedPad = 2;
		racer.m_bAreaRequest = true;
		racer.m_Participant = mode.m_TestParticipant;
		racer.m_iLinesCrossed = 1;
		racer.m_fTrackDistance = 29;
		mode.EndRequest(racer);
		state.Check(racer.m_sPadKey.IsEmpty() && !racer.m_bAreaRequest && !racer.m_bSpawnUnavailable
			&& racer.m_aFailedPads.Count() == 1 && racer.m_aFailedPads.Contains(2),
			"race: ended request releases its claim and permits another source");
		state.Check(racer.m_Participant == mode.m_TestParticipant && racer.m_iLinesCrossed == 1 && racer.m_fTrackDistance == 29,
			"race: ended request preserves competitor and earned progress");
	}

	protected static void TestMissingVehicle(MS_CoreTestState state)
	{
		MS_RaceLifecycleFixture mode = new MS_RaceLifecycleFixture();
		MS_Racer racer = new MS_Racer();
		racer.m_bStandIn = true;
		string reason;
		state.Check(mode.ActivateStandIn(racer, reason) && reason.IsEmpty(), "race: missing vehicle does not fail stand-in activation");
		state.Check(mode.m_iAIClaims == 1 && mode.m_iRouteStarts == 1 && racer.m_bStandInSpawned,
			"race: surviving driver stays under AI control after vehicle removal");
		state.Check(mode.m_iVehicleResumes == 0, "race: removed vehicle never reaches vehicle configuration or engine restart");
	}

	protected static void TestUnseatedReclaim(MS_CoreTestState state)
	{
		MS_RaceLifecycleFixture mode = new MS_RaceLifecycleFixture();
		MS_Racer racer = new MS_Racer();
		racer.m_bStandIn = true;
		state.Check(mode.CanReclaim(racer), "race: owner can reclaim living stand-in without a seat or vehicle");
		racer.m_bStandIn = false;
		state.Check(!mode.CanReclaim(racer), "race: a new arrival cannot take an unseated ordinary bot");
		mode.m_bSeated = true;
		state.Check(mode.CanReclaim(racer), "race: a new arrival can take a seated ordinary bot");
		racer.m_bStandIn = true;
		mode.m_bAlive = false;
		state.Check(!mode.CanReclaim(racer), "race: own stand-in must still be alive to reclaim");
	}

	protected static MS_RaceCancelledPossession CreatePossession(MS_RaceLifecycleFixture mode)
	{
		MS_Racer racer = new MS_Racer();
		racer.m_Participant = mode.m_TestParticipant;
		racer.m_Participant.m_sId = "test-racer";
		racer.m_iPlayerId = 1;
		MS_RaceCancelledPossession request = new MS_RaceCancelledPossession();
		request.m_Owner = mode;
		request.m_Racer = racer;
		request.m_bPadSpawn = true;
		request.m_iPlayerId = 1;
		request.m_iSequence = 7;
		request.m_fStartedAt = 10;
		racer.m_Takeover = request;
		mode.RegisterRacer(racer);
		return request;
	}

	protected static void TestPossessionLifetime(MS_CoreTestState state)
	{
		MS_RaceLifecycleFixture mode = new MS_RaceLifecycleFixture();
		MS_RaceCancelledPossession request = CreatePossession(mode);
		state.Check(request.IsValid(), "race: staged pad driver can finish possession before the race starts");
		request.m_bPadSpawn = false;
		state.Check(!request.IsValid(), "race: ordinary bot takeover cannot finish during staging");
		request.m_bPadSpawn = true;
		mode.m_iPhase = MS_EMatchPhase.MS_MATCH_PHASE_LIVE;
		mode.SetStarted(true);
		state.Check(request.IsValid(), "race: live pad respawn or checkpoint arrival can finish possession");
		request.m_bPadSpawn = false;
		state.Check(request.IsValid(), "race: live bot takeover uses the same finalization guard");
		request.m_bPadSpawn = true;

		mode.m_bAlive = false;
		state.Check(!request.IsValid(), "race: driver killed during pad preload cannot be possessed");
		mode.m_bAlive = true;
		mode.m_bPlayerCurrent = false;
		state.Check(!request.IsValid(), "race: disconnected or replaced controller cannot finish pad possession");
		mode.m_bPlayerCurrent = true;
		mode.m_iPhase = MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE;
		state.Check(!request.IsValid(), "race: completed race rejects pending pad possession");
		mode.m_iPhase = MS_EMatchPhase.MS_MATCH_PHASE_LIVE;
		mode.SetStarted(false);
		state.Check(!request.IsValid(), "race: stopped drivers reject possession before phase publication");
		mode.SetStarted(true);
		mode.m_iSequence++;
		state.Check(!request.IsValid(), "race: next match cannot accept the previous pad request");
		mode.m_iSequence--;
		mode.m_bOpen = false;
		state.Check(!request.IsValid(), "race: retired match registry rejects pending possession");
		mode.m_bOpen = true;
		mode.m_fNow = 69.9;
		state.Check(request.IsValid(), "race: valid possession remains eligible before preload timeout");
		mode.m_fNow = 70;
		state.Check(!request.IsValid(), "race: possession expires at sixty seconds");
		mode.m_fNow = 10;
		mode.UnregisterRacer(request.m_Racer);
		state.Check(!request.IsValid(), "race: removed racer rejects its pending possession");
		mode.RegisterRacer(request.m_Racer);
		request.m_Racer.m_Takeover = new MS_RaceTakeover();
		state.Check(!request.IsValid(), "race: replaced request cannot finalize against the same racer");
		request.m_Racer.m_Takeover = null;
	}

	protected static void TestCancellation(MS_CoreTestState state)
	{
		MS_RaceLifecycleFixture mode = new MS_RaceLifecycleFixture();
		MS_RaceCancelledPossession disconnected = CreatePossession(mode);
		// A stale failure must not clear a later admission's reservation.
		disconnected.m_Racer.m_iJoiningPlayerId = 2;
		mode.Disconnect(disconnected.m_Racer);
		state.Check(disconnected.m_iCancellations == 1 && disconnected.m_bDetachedBeforeResponse,
			"race: disconnect detaches pad possession before cancelling native preload");
		state.Check(disconnected.m_Racer.m_iJoiningPlayerId == 2 && disconnected.m_Racer.m_bStandIn
			&& disconnected.m_Racer.m_iPlayerId == 0 && !disconnected.IsValid(),
			"race: cancelled response cannot overwrite the disconnected racer's new state");

		MS_RaceCancelledPossession stopped = CreatePossession(mode);
		mode.m_iPhase = MS_EMatchPhase.MS_MATCH_PHASE_LIVE;
		mode.SetStarted(true);
		mode.StopRace();
		state.Check(stopped.m_iCancellations == 1 && stopped.m_bDetachedBeforeResponse && !stopped.IsValid(),
			"race: stopping the race cancels pending pad possession");
		mode.StopRace();
		state.Check(stopped.m_iCancellations == 1 && disconnected.m_iCancellations == 1,
			"race: teardown does not cancel an already detached request twice");
	}
}
