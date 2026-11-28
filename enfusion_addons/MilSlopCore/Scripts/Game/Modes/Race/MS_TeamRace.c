// A team's racer: the vehicle its spawn zones are on.
class MS_TeamRacer
{
	string m_sTeam;
	ref array<MS_TeamSpawnZoneEntity> m_aZones = {};
	// The bow at the last poll.
	vector m_vBow;
	bool m_bPolled;
	bool m_bFinished;
	bool m_bOut;
	float m_fUnusableSince = -1;
	float m_fTrackDistance;
	ref MS_RaceVehicleAmmo m_Ammo;
	int m_iRearmLine;

	Vehicle GetVehicle()
	{
		foreach (MS_TeamSpawnZoneEntity zone : m_aZones)
		{
			Vehicle vehicle = zone.GetSpawnVehicle();
			if (vehicle && !vehicle.IsDeleted()) return vehicle;
		}
		return null;
	}
}

// Race rules for a matchup with two or more teams. Each team crews the vehicle it
// spawns on, and the team match controller hosts the teams. The first bow across the
// finish wins, a team that cannot spawn on its vehicle for 30 s is out, and the last
// team racing wins. The clock then counts down the matchup's Finish Wait Seconds.
class MS_TeamRaceRules : AL_Ruleset
{

	ref array<ref MS_TeamRacer> m_aRacers = {};
	protected ref MS_RaceTrack m_Track;
	protected AL_TeamScoreComponent m_Score;
	protected float m_fWaitSeconds;
	protected bool m_bRearmAtCheckpoints;
	protected int m_iRespawnSeconds;
	protected float m_fPolledAt;
	protected float m_fNextLossCheck;
	protected float m_fNextStandings;
	protected bool m_bDecided;
	protected string m_sWinner;
	protected string m_sResultDetail;

	// False with the reason when teams cannot race the entry. Startup checks pass no score component.
	bool Build(MS_CompiledMatchupAuthoring entry, AL_TeamScoreComponent score, out string failureReason)
	{
		if (!entry) return false;
		MS_RaceCourseMatchupEntity race = MS_RaceCourseMatchupEntity.Cast(entry.m_Matchup);
		m_Track = race.GetTrack();
		if (!m_Track)
		{
			failureReason = "race track is unavailable";
			return false;
		}
		if (m_Track.GetFinishPoint())
		{
			failureReason = "a team race finishes at a finish checkpoint, not a finish point";
			return false;
		}
		m_Score = score;
		m_bRearmAtCheckpoints = race.RearmsAtCheckpoints();
		m_fWaitSeconds = race.GetFinishWaitSeconds();
		m_iRespawnSeconds = race.GetRespawnSeconds();
		foreach (MS_CompiledMatchupTeamAuthoring team : entry.m_aTeams)
		{
			MS_TeamRacer racer = new MS_TeamRacer();
			racer.m_sTeam = team.m_sTeamKey;
			racer.m_iRearmLine = race.GetStartCheckpoint();
			bool aboard = !team.m_bRandomSpawnInArena && !team.m_aSpawnZones.IsEmpty()
				&& team.m_eSpawnCapacityBehavior == VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY;
			foreach (MS_TeamSpawnZoneEntity zone : team.m_aSpawnZones)
			{
				if (!zone.UsesVehicleSurface()) aboard = false;
				racer.m_aZones.Insert(zone);
			}
			if (!aboard)
			{
				failureReason = "a team race needs each team to spawn only on its vehicle's zones and wait for capacity: " + team.m_sTeamKey;
				return false;
			}
			m_aRacers.Insert(racer);
		}
		return true;
	}

	MS_RaceTrack GetTrack() { return m_Track; }

	void CaptureTeamLoadouts()
	{
		if (!m_bRearmAtCheckpoints) return;
		foreach (MS_TeamRacer racer : m_aRacers)
		{
			Vehicle vehicle = racer.GetVehicle();
			if (vehicle) racer.m_Ammo = new MS_RaceVehicleAmmo(vehicle);
		}
	}

	override MS_EPlayerAdmission GetPlayerAdmission(int playerId, MS_EPlayerEntry entry)
	{
		if (entry == MS_EPlayerEntry.RESPAWN) return MS_EPlayerAdmission.RESPAWN;
		return MS_EPlayerAdmission.ENTER;
	}
	override void ApplyRules(AL_ServerConfig config) { config.match.respawnDelaySeconds = m_iRespawnSeconds; }
	override bool AllowsBots() { return true; }
	override bool CanSpawnBot(string botKey, bool initialPlacement) { return true; }
	override bool DrawsStandingsLine() { return true; }

	override AL_RuleCompletion EvaluateCompletion(float now, float deadline, array<ref AL_TeamScoreRecord> teams)
	{
		if (now < deadline)
		{
			Poll(now, deadline);
			return null;
		}
		if (!m_bDecided)
		{
			Poll(now, deadline);
			if (m_bDecided)
			{
				deadline = m_Score.GetPhaseEndsAtSeconds();
				if (now < deadline) return null;
			}
		}
		AL_RuleCompletion result = new AL_RuleCompletion();
		result.m_fCompletedAt = deadline;
		result.m_eReason = AL_EMatchCompletionReason.AL_MATCH_COMPLETION_OBJECTIVE;
		result.m_sWinner = m_sWinner;
		result.m_sResultDetail = m_sResultDetail;
		if (result.m_sResultDetail.IsEmpty())
			result.m_sResultDetail = MS_RaceModeModule.FormatRaceTime(deadline - m_Score.GetPhaseStartedAtSeconds());
		if (m_bDecided) return result;
		// Out of time: the team furthest along wins.
		result.m_eReason = AL_EMatchCompletionReason.AL_MATCH_COMPLETION_TIMEOUT;
		MS_TeamRacer leader;
		foreach (MS_TeamRacer racer : m_aRacers)
		{
			if (!racer.m_bOut && (!leader || racer.m_fTrackDistance > leader.m_fTrackDistance)) leader = racer;
		}
		if (leader) result.m_sWinner = leader.m_sTeam;
		return result;
	}

	protected void Poll(float now, float deadline)
	{
		float firstAt = -1;
		string first;
		foreach (MS_TeamRacer racer : m_aRacers)
		{
			Vehicle vehicle = racer.GetVehicle();
			if (racer.m_bOut || !vehicle) continue;
			if (m_bRearmAtCheckpoints && (!racer.m_Ammo || racer.m_Ammo.GetVehicle() != vehicle))
			{
				racer.m_Ammo = new MS_RaceVehicleAmmo(vehicle);
				racer.m_bPolled = false;
			}
			vector mins, maxs;
			vehicle.GetBounds(mins, maxs);
			vector bow = vehicle.CoordToParent(Vector(0, 0, maxs[2]));
			float fraction;
			bool wasFinished = racer.m_bFinished;
			// Time each crossing within the poll so the earlier bow wins a shared poll.
			if (racer.m_bPolled && !racer.m_bFinished && m_Track.Crosses(m_Track.GetLineCount() - 1, racer.m_vBow, bow, fraction))
			{
				float at = m_fPolledAt + fraction * (now - m_fPolledAt);
				if (at <= deadline)
				{
					racer.m_bFinished = true;
					if (firstAt < 0 || at < firstAt)
					{
						firstAt = at;
						first = racer.m_sTeam;
					}
				}
			}
			vector progressBow = bow;
			if (racer.m_bPolled && now > deadline && now > m_fPolledAt)
				progressBow = racer.m_vBow + (bow - racer.m_vBow) * Math.Clamp((deadline - m_fPolledAt) / (now - m_fPolledAt), 0, 1);
			if (racer.m_Ammo && racer.m_bPolled && !wasFinished)
			{
				int nextLine = m_Track.AdvanceProgress(racer.m_iRearmLine, m_Track.GetLineCount() - 1, racer.m_vBow, progressBow);
				if (nextLine > racer.m_iRearmLine || racer.m_bFinished) racer.m_Ammo.Rearm();
				racer.m_iRearmLine = nextLine;
			}
			if (now <= deadline || racer.m_bPolled)
				racer.m_fTrackDistance = Math.Clamp(m_Track.Project(progressBow), 0, m_Track.GetLength());
			racer.m_vBow = bow;
			racer.m_bPolled = true;
		}
		m_fPolledAt = now;
		bool wasDecided = m_bDecided;
		if (!m_bDecided && firstAt >= 0) Decide(first, firstAt, "finish");
		if (!m_bDecided && now < deadline && now >= m_fNextLossCheck)
		{
			m_fNextLossCheck = now + 0.5;
			DropLostTeams(now);
		}
		if (m_bDecided != wasDecided || now >= m_fNextStandings)
		{
			m_fNextStandings = now + 1;
			PublishStandings();
		}
	}

	protected void DropLostTeams(float now)
	{
		MS_VoroSpawnAdapterComponent placement = MS_VoroSpawnAdapterComponent.Cast(m_Score.GetOwner().FindComponent(MS_VoroSpawnAdapterComponent));
		int racing;
		string last;
		foreach (MS_TeamRacer racer : m_aRacers)
		{
			if (racer.m_bOut) continue;
			if (!placement || placement.GetTeamSurfaceAvailability(racer.m_sTeam) != VDEP_ESpawnAreaAvailability.UNUSABLE)
				racer.m_fUnusableSince = -1;
			else if (racer.m_fUnusableSince < 0)
				racer.m_fUnusableSince = now;
			else if (now - racer.m_fUnusableSince >= AL_ShipSpawnLossModifier.LOSS_SECONDS)
			{
				racer.m_bOut = true;
				PrintFormat("MS_RACE event=team_out team=%1", racer.m_sTeam);
				continue;
			}
			racing++;
			last = racer.m_sTeam;
		}
		if (racing < 2) Decide(last, now, "last_team");
	}

	protected void Decide(string winner, float at, string reason)
	{
		m_bDecided = true;
		m_sWinner = winner;
		if (reason == "finish")
			m_sResultDetail = MS_RaceModeModule.FormatRaceTime(at - m_Score.GetPhaseStartedAtSeconds());
		// The clock counts down the wait; EvaluateCompletion closes the round at its end.
		m_Score.SetPhase(MS_EMatchPhase.MS_MATCH_PHASE_LIVE, m_Score.GetPhaseStartedAtSeconds(), at + m_fWaitSeconds);
		m_Score.PublishState();
		PrintFormat("MS_RACE event=team_race_decided reason=%1 winner=%2 at=%3 endsAt=%4", reason, winner, at, at + m_fWaitSeconds);
	}

	// Each team's share of the track and its place.
	protected void PublishStandings()
	{
		array<string> teams = {};
		array<int> positions = {};
		array<int> places = {};
		foreach (int index, MS_TeamRacer racer : m_aRacers)
		{
			teams.Insert(racer.m_sTeam);
			int position = Math.Round(racer.m_fTrackDistance / m_Track.GetLength() * MS_StandingsLineComponent.POSITION_SCALE);
			// Only a finished racer covers the finish's final pixel column.
			position = Math.Min(position, MS_StandingsLineComponent.POSITION_SCALE - 1);
			if (racer.m_bFinished) position = MS_StandingsLineComponent.POSITION_SCALE;
			positions.Insert(position);
			int place = 1;
			foreach (int other, MS_TeamRacer rival : m_aRacers)
			{
				if (rival != racer && IsAhead(rival, other, racer, index)) place++;
			}
			places.Insert(place);
		}
		MS_StandingsLineComponent.Cast(m_Score.GetOwner().FindComponent(MS_StandingsLineComponent)).PublishTeams(teams, positions, places);
	}

	protected bool IsAhead(MS_TeamRacer racer, int index, MS_TeamRacer rival, int other)
	{
		if (m_bDecided && (racer.m_sTeam == m_sWinner || rival.m_sTeam == m_sWinner)) return racer.m_sTeam == m_sWinner;
		if (racer.m_bOut != rival.m_bOut) return rival.m_bOut;
		if (racer.m_fTrackDistance != rival.m_fTrackDistance) return racer.m_fTrackDistance > rival.m_fTrackDistance;
		return index < other;
	}
}

// Hosts a team race: the team match controller runs the teams under the race's rules.
class MS_TeamRaceModeModule : MS_AggressiveLoiteringModeModule
{
	protected ref MS_CompiledMatchupAuthoring m_Entry;
	protected ref MS_RaceFinishSmoke m_FinishSmoke = new MS_RaceFinishSmoke();

	void MS_TeamRaceModeModule(MS_CompiledMatchupAuthoring entry) { m_Entry = entry; }

	override MS_EOperationStatus BeginPrepare(MS_MatchContext context, out string failureReason)
	{
		MS_TeamRaceRules rules = new MS_TeamRaceRules();
		if (!rules.Build(m_Entry, AL_TeamScoreComponent.Cast(GetGame().GetGameMode().FindComponent(AL_TeamScoreComponent)), failureReason))
			return MS_EOperationStatus.FAILED;
		m_Rules = rules;
		return super.BeginPrepare(context, failureReason);
	}

	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		MS_RaceCourseMatchupEntity race = MS_RaceCourseMatchupEntity.Cast(m_Entry.m_Matchup);
		MS_TeamRaceRules rules = MS_TeamRaceRules.Cast(m_Rules);
		rules.CaptureTeamLoadouts();
		if (!m_FinishSmoke.Start(race, rules.GetTrack(), m_Context.m_Entities, failureReason))
			return MS_EOperationStatus.FAILED;
		return super.BeginStart(failureReason);
	}

	override MS_EOperationStatus BeginTeardown(out string failureReason)
	{
		m_FinishSmoke.Clear();
		return super.BeginTeardown(failureReason);
	}

	override void ForceTeardown()
	{
		m_FinishSmoke.Clear();
		super.ForceTeardown();
	}
}
