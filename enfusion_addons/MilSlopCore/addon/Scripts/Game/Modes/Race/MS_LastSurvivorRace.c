[EntityEditorProps(category: "GameScripted/Mil Slop/Race", description: "Vehicle survival. Configure Time Limit Seconds, Start Countdown Seconds and Last Contenders. Place MS_RacePursuer.et beneath it for a pursuer. No checkpoints, finish requirement or respawns. The arena owns its walls; their authored motion starts when the grid is released.")]
class MS_LastSurvivorRaceMatchupEntityClass : MS_RaceCourseMatchupEntityClass {}

class MS_LastSurvivorRaceMatchupEntity : MS_RaceCourseMatchupEntity
{
	[Attribute("0", UIWidgets.EditBox, "Zero waits for the timer and awards every survivor. A positive count ends early when that many living racers remain, as in Survivor. Use 1 for last person standing. Zero living racers always ends without a winner.", "0 128 1", category: "Last Survivor/Rules")]
	int m_iLastContenders;

	override string GetRulesetId() { return "last-survivor"; }
	override string GetModeDisplayName(int teamCount) { return "Last Survivor Race"; }
	override bool IsLastSurvivor() { return true; }
	override int GetStandardTimeLimitSeconds() { return 300; }
	override MS_ModeModule CreateRaceModule() { return new MS_LastSurvivorRaceModeModule(); }

	override bool ValidateModeAuthoring(out string failureReason)
	{
		failureReason = "";
		if (m_iLastContenders < 0 || m_iLastContenders > 128)
			failureReason = "Last Survivor / Rules: Last Contenders must be 0 to 128";
		return failureReason.IsEmpty();
	}
}

// A modifier of a race.
class MS_RaceModifierComponentClass : MS_MatchModifierComponentClass {}

class MS_RaceModifierComponent : MS_MatchModifierComponent
{
	bool Validate(MS_RaceCourseMatchupEntity race, out string failureReason)
	{
		failureReason = "";
		return true;
	}

	// The enabled modifier of the given type beneath the race.
	static MS_RaceModifierComponent Find(MS_RaceCourseMatchupEntity race, typename type)
	{
		array<MS_MatchModifierComponent> modifiers = {};
		Collect(race, modifiers);
		foreach (MS_MatchModifierComponent modifier : modifiers)
		{
			if (modifier.IsInherited(type)) return MS_RaceModifierComponent.Cast(modifier);
		}
		return null;
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Race", description: "Place this marker behind the starting grid inside the arena. The pursuer spawns here, facing the marker's direction, when the countdown ends, and again after each death once its spot is clear and ahead of the moving wall. The marker may be before the start of the course.")]
class MS_RacePursuerModifierComponentClass : MS_RaceModifierComponentClass {}

class MS_RacePursuerModifierComponent : MS_RaceModifierComponent
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Character with self-starting AI and a native group. Place the marker where the character should spawn. Its prefab controls speed, perception and attacks.", "et class=ChimeraCharacter", category: "Pursuer")]
	ResourceName m_rPrefab;
	[Attribute("100", UIWidgets.EditBox, "Maximum course distance in metres to the pursuer's next move destination. Smaller values follow bends more closely; larger values let native navigation take longer shortcuts. This is not an aggro range.", "1 inf 1", category: "Pursuer")]
	float m_fLookAhead;
	[Attribute("20", UIWidgets.EditBox, "Chase the racer directly within this many metres along the course. Before reaching the course, the pursuer can chase racers anywhere on their starting grid.", "0 inf 1", category: "Pursuer")]
	float m_fDirectChaseDistance;
	[Attribute("0", UIWidgets.EditBox, "One pursuer spawns for every started group of this many players racing at grid release, side by side across the marker. Zero spawns one pursuer.", "0 inf 1", category: "Pursuer")]
	int m_iPlayersPerPursuer;

	static MS_RacePursuerModifierComponent Of(MS_RaceCourseMatchupEntity race) { return MS_RacePursuerModifierComponent.Cast(Find(race, MS_RacePursuerModifierComponent)); }

	override bool Validate(MS_RaceCourseMatchupEntity race, out string failureReason)
	{
		failureReason = "";
		if (Of(race) != this)
			failureReason = "Pursuer: enable only one spawn marker per matchup";
		else if (m_fLookAhead <= 0 || m_fDirectChaseDistance < 0)
			failureReason = "Pursuer: Look Ahead must be positive and Direct Chase Distance cannot be negative";
		return failureReason.IsEmpty();
	}
}

class MS_LastSurvivorRaceModeModule : MS_RaceModeModule
{
	protected static const float PURSUER_SPACING = 6;
	protected ref array<ref MS_RacePursuit> m_aPursuits = {};
	protected ref array<vector> m_aPursuerSpawns = {};
	protected MS_SurvivalPresentationComponent m_Presentation;
	// The first pursuer's model box.
	protected vector m_vPursuerMins;
	protected vector m_vPursuerMaxs;

	override MS_EOperationStatus PollStart(out string failureReason)
	{
		MS_EOperationStatus status = super.PollStart(failureReason);
		if (status != MS_EOperationStatus.SUCCEEDED) return status;
		// Survival closes admission when the grid releases; queued starts cannot add lives.
		for (int index = m_aRacers.Count() - 1; index >= 0; index--)
		{
			MS_Racer waiting = m_aRacers[index];
			if (waiting.m_bHandedOver && waiting.m_Participant && IsAlive(waiting.m_Driver)
				&& (waiting.m_iPlayerId <= 0 || GetGame().GetPlayerManager().GetPlayerControlledEntity(waiting.m_iPlayerId) == waiting.m_Driver)) continue;
			CancelDriverPossession(waiting);
			if (!waiting.m_sPadKey.IsEmpty() && (!waiting.m_bHandedOver || m_Pads.GetPadVehicle(waiting.m_sPadKey) == waiting.m_Vehicle))
				m_Pads.ReleasePadSet(waiting.m_sPadKey);
			m_aRacers.Remove(index);
			if (waiting.m_iPlayerId > 0) JoinAtPads(waiting.m_iPlayerId, waiting.m_Participant);
		}
		return status;
	}

	override protected bool PrepareGridRelease(out string failureReason)
	{
		failureReason = "";
		MS_RacePursuerModifierComponent chaser = MS_RacePursuerModifierComponent.Of(m_Race);
		if (!chaser) return true;
		int count = 1;
		if (chaser.m_iPlayersPerPursuer > 0)
		{
			int players;
			foreach (MS_Racer racer : m_aRacers)
			{
				if (racer.m_iPlayerId > 0 && racer.m_bHandedOver) players++;
			}
			count = Math.Max(1, (players + chaser.m_iPlayersPerPursuer - 1) / chaser.m_iPlayersPerPursuer);
		}
		IEntity marker = chaser.GetOwner();
		vector origin = marker.GetOrigin();
		vector transform[4];
		marker.GetWorldTransform(transform);
		BaseWorld world = GetGame().GetWorld();
		float markerGround = world.GetSurfaceY(origin[0], origin[2]);
		for (int index = 0; index < count; index++)
		{
			float offset = PURSUER_SPACING * index - PURSUER_SPACING * 0.5 * (count - 1);
			vector position = origin + transform[0] * offset;
			position[1] = origin[1] + world.GetSurfaceY(position[0], position[2]) - markerGround;
			MS_RacePursuit pursuit = SpawnPursuer(chaser, position, failureReason);
			if (!pursuit) return false;
			m_aPursuits.Insert(pursuit);
			m_aPursuerSpawns.Insert(position);
		}
		m_aPursuits[0].m_Actor.GetBounds(m_vPursuerMins, m_vPursuerMaxs);
		return true;
	}

	protected MS_RacePursuit SpawnPursuer(MS_RacePursuerModifierComponent chaser, vector position, out string failureReason)
	{
		failureReason = "";
		IEntity marker = chaser.GetOwner();
		IEntity pursuer = SpawnOwned(chaser.m_rPrefab, position, marker.GetYawPitchRoll(), "survival_pursuer");
		if (pursuer) return new MS_RacePursuit(pursuer, chaser.m_fLookAhead, chaser.m_fDirectChaseDistance);
		failureReason = string.Format("Pursuer: could not spawn %1 at %2 (%3)", chaser.m_rPrefab, marker.GetName(), position);
		return null;
	}

	// A dead pursuer returns at its spawn point once its model's box there holds no vehicle or living character.
	// It stays dead once the moving wall, which only advances, reaches that box.
	protected void RespawnPursuer(int index, float now)
	{
		MS_RacePursuerModifierComponent chaser = MS_RacePursuerModifierComponent.Of(m_Race);
		vector transform[4];
		chaser.GetOwner().GetWorldTransform(transform);
		transform[3] = m_aPursuerSpawns[index];
		// The moving wall runs as its own zone; its outer wall is the one that kills.
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Find();
		RV_PlayZoneComponent wallZone;
		if (runtime) wallZone = runtime.GetLinkedWallPlayZone();
		RV_BoundaryQuery wall;
		if (wallZone) RV_BoundaryRuntime.AcquireBoundaryQueryForProvider(null, wallZone, wall);
		RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
		for (int corner = 0; wall && corner < 4; corner++)
		{
			vector local = m_vPursuerMins;
			if (corner & 1) local[0] = m_vPursuerMaxs[0];
			if (corner & 2) local[2] = m_vPursuerMaxs[2];
			if (wall.SamplePositionInto(local.Multiply4(transform), sample)
				&& sample.GetOutsideDistance() >= wall.GetOuterBounds())
			{
				m_aPursuits.Remove(index);
				m_aPursuerSpawns.Remove(index);
				return;
			}
		}
		if (!GetGame().GetWorld().QueryEntitiesByOBB(m_vPursuerMins, m_vPursuerMaxs, transform, AllowsPursuerSpawn, null, EQueryEntitiesFlags.DYNAMIC))
			return;
		string failureReason;
		MS_RacePursuit pursuit = SpawnPursuer(chaser, transform[3], failureReason);
		if (pursuit)
		{
			m_aPursuits[index] = pursuit;
			PrintFormat("MS_LAST_SURVIVOR event=pursuer_respawned elapsedSeconds=%1", (now - m_fStartedAt) / 1000);
			return;
		}
		m_aPursuits.Remove(index);
		m_aPursuerSpawns.Remove(index);
		Print("MS_LAST_SURVIVOR event=pursuer_respawn_failed reason=" + failureReason, LogLevel.ERROR);
	}

	protected bool AllowsPursuerSpawn(IEntity entity)
	{
		return !Vehicle.Cast(entity) && !MS_DisconnectStandIns.IsAlive(entity);
	}

	override MS_EOperationStatus PollMatch(out MS_MatchResult result, out string failureReason)
	{
		result = null;
		failureReason = "";
		float now = GetGame().GetWorld().GetWorldTime();
		foreach (MS_Racer racer : m_aRacers)
		{
			if (!racer.m_Participant || !IsAlive(racer.m_Driver)) continue;
			vector position = racer.m_Driver.GetOrigin();
			vector previous = racer.m_PreviousPosition;
			float moved = vector.DistanceXZ(position, previous);
			racer.m_fTrackDistance = m_Track.ProjectNear(position, racer.m_fTrackDistance, moved + 10);
			racer.UpdateNativeRetries();
			racer.m_PreviousPosition = position;
			UpdateBotCombat(racer);
			if (racer.m_bRoutePending && IsSeated(racer)) StartBot(racer, 0);
			UpdateBotSequence(racer, now);
			if (racer.m_SpawnConnector && MS_RaceSpawnConnectorEntity.Reached(racer.m_vConnectionPoint, previous, position))
			{
				racer.m_SpawnConnector = null;
				if (racer.m_Group) AdvanceNavigation(racer, racer.m_fTrackDistance);
			}
			if ((racer.m_iNavigationOrder >= 0 || !racer.m_FootWaypoints.IsEmpty()) && !racer.m_bRoutePending)
				AdvanceNavigation(racer, racer.m_fTrackDistance);
		}
		RespawnRacers();
		m_fPreviousPoll = now;
		MS_SurvivalOutcome outcome = CollectSurvivors();
		MS_LastSurvivorRaceMatchupEntity survival = MS_LastSurvivorRaceMatchupEntity.Cast(m_Race);
		if (!outcome.ShouldFinish(now >= m_fDeadline, survival.m_iLastContenders))
		{
			for (int index = m_aPursuits.Count() - 1; index >= 0; index--)
			{
				if (!MS_DisconnectStandIns.IsAlive(m_aPursuits[index].m_Actor)) RespawnPursuer(index, now);
			}
			UpdatePursuits();
			TakeOverBots();
			PublishSurvivors(outcome);
			return MS_EOperationStatus.PENDING;
		}
		result = outcome.CreateResult(m_Context, now >= m_fDeadline);
		m_sResultDetail = FormatRaceTime((Math.Min(now, m_fDeadline) - m_fStartedAt) / 1000.0);
		m_State.Publish(m_Context.m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE,
			m_State.GetSynchronizedTimeSeconds() + m_Context.m_iCompleteDurationMs / 1000.0, m_Context.m_sArenaId, "");
		PublishSurvivors(outcome, true);
		PrintFormat("MS_LAST_SURVIVOR event=completed winners=%1 living=%2 elapsedSeconds=%3", result.m_aWinnerIds.Count(), outcome.GetLivingCount(), (now - m_fStartedAt) / 1000);
		return MS_EOperationStatus.SUCCEEDED;
	}

	override void PollResults()
	{
		super.PollResults();
		UpdatePursuits();
	}

	protected void UpdatePursuits()
	{
		foreach (MS_RacePursuit pursuit : m_aPursuits)
			pursuit.Update(m_Context.m_Entities, m_Track, m_aRacers);
	}

	protected MS_SurvivalOutcome CollectSurvivors()
	{
		MS_SurvivalOutcome outcome = new MS_SurvivalOutcome(true);
		foreach (MS_Racer racer : m_aRacers)
		{
			if (racer.m_Participant && IsAlive(racer.m_Driver)) outcome.AddLiving(racer.m_Participant, "");
		}
		return outcome;
	}

	override protected void PublishProgress(bool results = false)
	{
		PublishSurvivors(CollectSurvivors(), results);
	}

	protected void PublishSurvivors(MS_SurvivalOutcome outcome, bool results = false)
	{
		if (!m_Presentation) m_Presentation = MS_SurvivalPresentationComponent.Cast(GetGame().GetGameMode().FindComponent(MS_SurvivalPresentationComponent));
		if (!m_Presentation) return;
		int total;
		foreach (MS_Racer racer : m_aRacers) { if (racer.m_Participant) total++; }
		string caption;
		array<int> survivingPlayers;
		if (results)
		{
			survivingPlayers = outcome.GetSurvivingPlayers();
			caption = "No survivors";
			if (outcome.GetLivingCount() > 0) caption = string.Format("%1/%2 survived", outcome.GetLivingCount(), total);
		}
		string resultDetail;
		if (results) resultDetail = m_sResultDetail;
		m_Presentation.Publish(m_Context.m_iMatchSequence, outcome.GetLivingCount(), total, caption, survivingPlayers, resultDetail);
	}

	override protected void JoinAtPads(int playerId, MS_Participant participant)
	{
		m_State.SetWaitingForNextMatch(playerId, true);
		m_Spectator.BeginCameraSpectating(playerId, MS_RaceFinishCamera.CAMERA_NAME);
	}

	override protected bool PrepareTakeoverDriver(int playerId, MS_Racer racer, out string reason)
	{
		reason = "";
		return true;
	}

	override void ForceTeardown()
	{
		foreach (MS_RacePursuit pursuit : m_aPursuits) pursuit.Stop();
		if (m_Presentation) m_Presentation.Clear();
		super.ForceTeardown();
	}
}
