// MotorPool owns flight and route progression; Mil Slop owns race credit and recovery.
class MS_CessnaRacePilot
{
	IEntity m_Plane;
	IEntity m_Driver;
	SCR_AIGroup m_Group;
	MP_VehiclePadEntity m_From;
	string m_sSpawnPad;
	int m_iNextCheckpoint;
	// Route progress at which the next gate is cleared.
	float m_fNextGateProgress;
	bool m_bPending;
	bool m_bReleased;
	float m_fRetryAt;
	float m_fLandingStartedAt;
	float m_fRaceStartedAt;
	float m_fFinishedAt = -1;
	ref MP_AircraftRoute m_Route;
	ref MP_AircraftPilot m_Flight;
	MP_VehiclePilotComponent m_Lifecycle;
	ref MS_CessnaDeckLandingPilot m_Landing;
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Cessna flight experiment. The course line runs from each start pad through ordered MotorPool air-pad gates, which also set speed, throttle and altitude policy. Bots respawn at their latest cleared gate.")]
class MS_CessnaRaceTestComponentClass : ScriptComponentClass {}

class MS_CessnaRaceTestComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "One MotorPool air-pad key per bot, in grid order.", category: "Cessna Race/Course")]
	protected ref array<string> m_aStartPads;
	[Attribute("", UIWidgets.EditBox, "MotorPool air-pad keys of the gates, in flight order. The course line joins their positions and heights.", category: "Cessna Race/Course")]
	protected ref array<string> m_aGatePads;
	[Attribute("3", UIWidgets.EditBox, "Seconds before a dead or stuck bot starts again.", "0 30 0.5", category: "Cessna Race/Respawn")]
	protected float m_fRespawnSeconds;
	[Attribute("1", UIWidgets.CheckBox, "Follow the first bot in local Workbench Play. Disable to use the normal player/debug camera.", category: "Cessna Race/Preview")]
	protected bool m_bChaseCamera;
	[Attribute("", UIWidgets.EditBox, "MS_RaceDeckFinish entity. After the last air gate, attempt a landing on this moving deck and get out to finish.", category: "Cessna Race/Landing")]
	protected string m_sDeckFinish;
	[Attribute("0 0.3 -60", UIWidgets.Coords, "Touchdown point relative to the deck finish marker, including the plane origin's height above its wheels.", category: "Cessna Race/Landing")]
	protected vector m_vTouchdownOffset;
	[Attribute("45", UIWidgets.EditBox, "Landing approach airspeed in metres per second.", "25 55 1", category: "Cessna Race/Landing")]
	protected float m_fLandingSpeed;
	[Attribute("3.5", UIWidgets.EditBox, "Approach descent angle in degrees.", "1 6 0.1", category: "Cessna Race/Landing")]
	protected float m_fGlideSlope;
	[Attribute("180", UIWidgets.EditBox, "Restart from the final air pad if landing and exit have not finished in this many seconds.", "10 180 1", category: "Cessna Race/Landing")]
	protected float m_fLandingTimeout;
	[Attribute("900", UIWidgets.EditBox, "Preview race clock in seconds, including time for checkpoint and landing retries.", "60 3600 30", category: "Cessna Race/Preview")]
	protected float m_fTimeLimit;

	protected MP_PadVehicleSpawnComponent m_Spawner;
	protected MP_AircraftRouteComponent m_Routes;
	protected MS_RaceDeckFinishEntity m_DeckFinish;
	protected ref array<MP_VehiclePadEntity> m_aCheckpoints = {};
	protected ref array<string> m_aCheckpointPads = {};
	protected ref array<ref MS_CessnaRacePilot> m_aPilots = {};
	protected ref array<ref Shape> m_aCourseLines = {};
	protected ref array<float> m_aCheckpointDistances = {};
	protected SCR_CameraBase m_Camera;
	protected CameraBase m_PreviousCamera;
	protected bool m_bReady;
	protected float m_fElapsed;
	protected MS_StandingsLineComponent m_Standings;
	protected MS_DeploymentStateComponent m_State;
	protected ref array<ref MS_Participant> m_aCompetitors = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.POSTFRAME);
	}

	override void EOnInit(IEntity owner)
	{
		if (Replication.IsClient())
			return;
		GetGame().GetCallqueue().CallLater(UpdateRace, 250, true);
	}

	protected MP_VehiclePadEntity AirPad(string key)
	{
		MP_AirborneAirplanePadEntity pad = MP_AirborneAirplanePadEntity.Cast(m_Spawner.GetPadEntity(key));
		if (!pad || pad.GetAirSpeed() < 25)
		{
			PrintFormat("MS_CESSNA_RACE event=invalid_pad key=%1 reason=requires_air_pad_and_flying_speed", key, level: LogLevel.ERROR);
			return null;
		}
		return pad;
	}

	protected bool InitializeCourse()
	{
		m_Spawner = MP_PadVehicleSpawnComponent.GetInstance();
		if (!m_Spawner || m_Spawner.GetPadCount() == 0)
			return false;
		m_Routes = MP_AircraftRouteComponent.Cast(GetOwner().FindComponent(MP_AircraftRouteComponent));
		string reason;
		if (!m_aStartPads || m_aStartPads.IsEmpty() || !m_aGatePads || m_aGatePads.IsEmpty() || !m_Routes || !m_Routes.Validate(reason))
			return InvalidCourse();
		m_DeckFinish = MS_RaceDeckFinishEntity.Cast(GetOwner().GetWorld().FindEntityByName(m_sDeckFinish));
		if (!m_DeckFinish)
			return InvalidCourse();
		foreach (string gate : m_aGatePads)
		{
			MP_VehiclePadEntity pad = AirPad(gate);
			if (!pad)
				return InvalidCourse();
			m_aCheckpoints.Insert(pad);
			m_aCheckpointPads.Insert(gate);
		}
		foreach (int index, string start : m_aStartPads)
		{
			MP_VehiclePadEntity pad = AirPad(start);
			if (!pad)
				return InvalidCourse();
			MS_CessnaRacePilot pilot = new MS_CessnaRacePilot();
			pilot.m_sSpawnPad = start;
			pilot.m_From = pad;
			pilot.m_fRetryAt = m_fElapsed + index * 2;
			m_aPilots.Insert(pilot);
		}
		vector previous = m_aPilots[0].m_From.GetOrigin();
		float distance;
		foreach (MP_VehiclePadEntity checkpointPad : m_aCheckpoints)
		{
			distance += vector.DistanceXZ(previous, checkpointPad.GetOrigin());
			m_aCheckpointDistances.Insert(distance);
			previous = checkpointPad.GetOrigin();
		}
		m_State = MS_DeploymentStateComponent.GetInstance();
		m_Standings = MS_StandingsLineComponent.Cast(GetGame().GetGameMode().FindComponent(MS_StandingsLineComponent));
		if (!m_State || !m_Standings)
			return InvalidCourse();
		for (int index = 0; index < m_aPilots.Count(); index++)
		{
			MS_Participant competitor = new MS_Participant();
			competitor.m_sId = "cessna-race-preview-" + index;
			competitor.m_sBotKey = index.ToString();
			if (index == 0 && GetGame().GetPlayerController())
				competitor.m_iPlayerId = GetGame().GetPlayerController().GetPlayerId();
			m_aCompetitors.Insert(competitor);
		}
		m_State.Publish(1, MS_EMatchPhase.MS_MATCH_PHASE_LIVE, m_State.GetSynchronizedTimeSeconds() + m_fTimeLimit, "Cessna race", "");
		m_Spawner.GetOnPadVehicleSpawned().Insert(OnPlaneSpawned);
		m_Routes.GetOnCompleted().Insert(OnRouteCompleted);
		m_Routes.GetOnFailed().Insert(OnRouteFailed);
		DrawCourse();
		m_bReady = true;
		PrintFormat("MS_CESSNA_RACE event=course_ready bots=%1 gates=%2 bank_limit=%3", m_aPilots.Count(), m_aCheckpoints.Count(), m_Routes.GetMaximumBank());
		return true;
	}

	protected bool InvalidCourse()
	{
		Print("MS_CESSNA_RACE event=disabled reason=invalid_course", LogLevel.ERROR);
		GetGame().GetCallqueue().Remove(UpdateRace);
		return false;
	}

	protected void UpdateRace()
	{
		m_fElapsed = GetOwner().GetWorld().GetWorldTime() / 1000.0;
		if (!m_bReady && !InitializeCourse())
			return;
		foreach (int index, MS_CessnaRacePilot pilot : m_aPilots)
		{
			if (pilot.m_fFinishedAt >= 0 || pilot.m_bReleased)
				continue;
			if (!pilot.m_Plane)
			{
				if (pilot.m_Driver || pilot.m_Group)
				{
					Restart(pilot, index, "plane_deleted");
					continue;
				}
				// A deferred request remains MotorPool's until it completes or fails.
				int color = MS_CessnaRaceStandingsComponent.BotColor(index.ToString());
				if (m_fElapsed >= pilot.m_fRetryAt && m_Spawner.TryRequestPadVehicle(pilot.m_sSpawnPad, packedColor: color, startEngine: true) == MP_EPadRequestStatus.ACCEPTED)
				{
					pilot.m_bPending = true;
					pilot.m_fRetryAt = m_fElapsed;
				}
				continue;
			}
			string failure = FlightFailure(pilot);
			if (!failure.IsEmpty())
			{
				Restart(pilot, index, failure);
				continue;
			}
			// Spawn notification precedes native pilot-seat initialization.
			if (!pilot.m_Lifecycle.GetDriver())
			{
				if (!MP_VehicleCrew.IsPilotSeated(pilot.m_Plane, pilot.m_Driver)) continue;
				if (!pilot.m_Lifecycle.Start(pilot.m_Driver, pilot.m_Group))
				{
					Restart(pilot, index, "pilot_lifecycle");
					continue;
				}
			}
			if (!pilot.m_Lifecycle.IsReady()) continue;
			if (!pilot.m_Flight)
			{
				StartFlight(pilot, index);
				continue;
			}
			CreditPassedGates(pilot);
			if (pilot.m_Landing)
			{
				if (pilot.m_Landing.Update(pilot, m_fElapsed))
				{
					pilot.m_fFinishedAt = m_fElapsed;
					pilot.m_Lifecycle.Stop("completed");
					PrintFormat("MS_CESSNA_RACE event=finish bot=%1 seconds=%2 reason=stopped_and_on_foot_on_deck", index, m_fElapsed - pilot.m_fRaceStartedAt);
				}
			}
			if (pilot.m_Plane)
				pilot.m_Lifecycle.ReportProgress(GetProgress(pilot));
		}
		PublishProgress();
	}

	protected void OnPlaneSpawned(string padKey, IEntity plane)
	{
		foreach (int index, MS_CessnaRacePilot pilot : m_aPilots)
		{
			if (!pilot.m_bPending || pilot.m_sSpawnPad != padKey)
				continue;
			pilot.m_bPending = false;
			pilot.m_Plane = plane;
			pilot.m_Group = m_Spawner.GetPadGroup(padKey);
			array<IEntity> crew = {};
			m_Spawner.GetPadCrew(padKey, crew);
			if (!crew.IsEmpty())
				pilot.m_Driver = crew[0];
			pilot.m_Lifecycle = MP_VehiclePilotComponent.Cast(plane.FindComponent(MP_VehiclePilotComponent));
			if (!pilot.m_Driver || !pilot.m_Lifecycle)
			{
				Restart(pilot, index, "pilot_lifecycle");
				return;
			}
			return;
		}
	}

	protected void StartFlight(MS_CessnaRacePilot pilot, int index)
	{
		if (pilot.m_iNextCheckpoint < m_aCheckpoints.Count())
		{
			array<vector> line = {pilot.m_From.GetOrigin()};
			for (int gate = pilot.m_iNextCheckpoint; gate < m_aCheckpoints.Count(); gate++)
				line.Insert(m_aCheckpoints[gate].GetOrigin());
			pilot.m_fNextGateProgress = vector.DistanceXZ(line[0], line[1]);
			MP_AircraftLine flightLine = new MP_AircraftLine();
			flightLine.Build(line);
			pilot.m_Route = m_Routes.Start(pilot.m_Plane, pilot.m_From, flightLine, 0, pilot.m_Driver, pilot.m_Group);
			if (pilot.m_Route) pilot.m_Flight = pilot.m_Route.m_Flight;
		}
		else
		{
			// A landing retry has already earned every route checkpoint.
			pilot.m_Flight = new MP_AircraftPilot();
			if (!pilot.m_Flight.Start(pilot.m_Plane, pilot.m_Driver, pilot.m_Group)) pilot.m_Flight = null;
			else pilot.m_Flight.SetMaximumHeightAboveTerrain(m_Routes.GetMaximumHeightAboveTerrain());
		}
		if (!pilot.m_Flight)
		{
			Restart(pilot, index, "flight_route_start");
			return;
		}
		MP_VehicleGunfireComponent guns = MP_VehicleGunfireComponent.Cast(pilot.m_Plane.FindComponent(MP_VehicleGunfireComponent));
		if (guns) guns.SetBotPilot(pilot.m_Driver);
		if (pilot.m_fRaceStartedAt <= 0) pilot.m_fRaceStartedAt = m_fElapsed;
		pilot.m_Lifecycle.ResetProgress(GetProgress(pilot));
		if (pilot.m_iNextCheckpoint == m_aCheckpoints.Count()) BeginLanding(pilot);
	}

	protected string FlightFailure(MS_CessnaRacePilot pilot)
	{
		if (pilot.m_Plane.IsDeleted() || !pilot.m_Plane.GetPhysics() || !pilot.m_Lifecycle)
			return "missing_actor";
		if (pilot.m_Lifecycle.IsStopped()) return pilot.m_Lifecycle.GetStopReason();
		if (!pilot.m_Flight) return string.Empty;
		if ((!pilot.m_Landing && pilot.m_Plane.GetOrigin()[1] < 20) || pilot.m_Plane.GetOrigin()[1] < 0)
			return "below_course";
		if (pilot.m_Landing && m_fElapsed - pilot.m_fLandingStartedAt > m_fLandingTimeout)
			return "landing_timeout";
		return string.Empty;
	}

	protected MS_CessnaRacePilot FindRoutePilot(MP_AircraftRoute route)
	{
		foreach (MS_CessnaRacePilot pilot : m_aPilots)
			if (pilot.m_Route == route) return pilot;
		return null;
	}

	// A gate is cleared when route progress passes its point on the line.
	protected void CreditPassedGates(MS_CessnaRacePilot pilot)
	{
		while (pilot.m_Route && pilot.m_Flight && pilot.m_iNextCheckpoint < m_aCheckpoints.Count() && pilot.m_Route.GetProgress() >= pilot.m_fNextGateProgress - 1)
			CreditGate(pilot);
	}

	protected void CreditGate(MS_CessnaRacePilot pilot)
	{
		int gate = pilot.m_iNextCheckpoint;
		pilot.m_From = m_aCheckpoints[gate];
		pilot.m_sSpawnPad = m_aCheckpointPads[gate];
		pilot.m_iNextCheckpoint = gate + 1;
		if (pilot.m_iNextCheckpoint < m_aCheckpoints.Count())
			pilot.m_fNextGateProgress += vector.DistanceXZ(m_aCheckpoints[gate].GetOrigin(), m_aCheckpoints[gate + 1].GetOrigin());
	}

	protected void OnRouteCompleted(MP_AircraftRoute route)
	{
		MS_CessnaRacePilot pilot = FindRoutePilot(route);
		if (!pilot) return;
		while (pilot.m_iNextCheckpoint < m_aCheckpoints.Count())
			CreditGate(pilot);
		pilot.m_Flight = route.TakeFlight();
		BeginLanding(pilot);
	}

	protected void OnRouteFailed(MP_AircraftRoute route, string reason)
	{
		MS_CessnaRacePilot pilot = FindRoutePilot(route);
		if (pilot) Restart(pilot, m_aPilots.Find(pilot), reason);
	}

	protected void BeginLanding(MS_CessnaRacePilot pilot)
	{
		pilot.m_fLandingStartedAt = GetOwner().GetWorld().GetWorldTime() / 1000.0;
		pilot.m_Landing = new MS_CessnaDeckLandingPilot();
		pilot.m_Landing.Begin(pilot, m_DeckFinish, m_vTouchdownOffset, m_fLandingSpeed, m_fGlideSlope);
	}

	protected void Restart(MS_CessnaRacePilot pilot, int index, string reason)
	{
		// A failure can arrive in the same update as a gate pass.
		CreditPassedGates(pilot);
		if (reason == "human_takeover" || MP_VehicleCrew.IsPlayer(pilot.m_Driver) || MP_VehicleCrew.HasPlayerAboard(pilot.m_Plane))
		{
			pilot.m_bReleased = true;
			StopAutomation(pilot);
			return;
		}
		PrintFormat("MS_CESSNA_RACE event=restart bot=%1 reason=%2 pad=%3", index, reason, pilot.m_sSpawnPad);
		DeleteActors(pilot);
		pilot.m_bPending = false;
		pilot.m_fRetryAt = m_fElapsed + m_fRespawnSeconds;
	}

	protected void StopAutomation(MS_CessnaRacePilot pilot)
	{
		if (pilot.m_Lifecycle) pilot.m_Lifecycle.Stop();
		if (pilot.m_Route) pilot.m_Route.Stop();
		if (pilot.m_Flight) pilot.m_Flight.Stop();
		pilot.m_Route = null;
		pilot.m_Flight = null;
		pilot.m_Landing = null;
		if (pilot.m_Plane)
		{
			MP_VehicleGunfireComponent guns = MP_VehicleGunfireComponent.Cast(pilot.m_Plane.FindComponent(MP_VehicleGunfireComponent));
			if (guns)
				guns.SetBotPilot(null);
		}
	}

	protected void DeleteActors(MS_CessnaRacePilot pilot)
	{
		StopAutomation(pilot);
		MP_VehicleCrew.DeleteOwnedCrew(pilot.m_Driver, pilot.m_Group);
		if (pilot.m_Plane && !MP_VehicleCrew.HasPlayerAboard(pilot.m_Plane))
			SCR_EntityHelper.DeleteEntityAndChildren(pilot.m_Plane);
		pilot.m_Lifecycle = null;
		pilot.m_Driver = null;
		pilot.m_Plane = null;
		pilot.m_Group = null;
	}

	protected void DrawCourse()
	{
		vector previous = m_aPilots[0].m_From.GetOrigin();
		foreach (MP_VehiclePadEntity pad : m_aCheckpoints)
		{
			m_aCourseLines.Insert(Shape.Create(ShapeType.LINE, ARGB(255, 255, 180, 20), ShapeFlags.VISIBLE, previous, pad.GetOrigin()));
			previous = pad.GetOrigin();
		}
	}

	override void EOnPostFrame(IEntity owner, float timeSlice)
	{
		if (!m_bChaseCamera || !m_bReady || m_aPilots.IsEmpty() || !m_aPilots[0].m_Plane)
			return;
		CameraManager cameras = GetGame().GetCameraManager();
		if (!cameras)
			return;
		if (!m_Camera)
		{
			m_PreviousCamera = cameras.CurrentCamera();
			m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, owner.GetWorld()));
			if (!m_Camera)
				return;
			m_Camera.SetFOVDegree(70);
			m_Camera.SetFarPlane(6000);
		}
		IEntity plane = m_aPilots[0].m_Plane;
		vector forward = plane.VectorToParent(vector.Forward);
		forward[1] = 0;
		forward.Normalize();
		vector right = Vector(forward[2], 0, -forward[0]);
		vector target = plane.GetOrigin() + forward * 25;
		vector position = plane.GetOrigin() - forward * 45 + right * 18 + vector.Up * 12;
		vector pose[4];
		Math3D.DirectionAndUpMatrix((target - position).Normalized(), vector.Up, pose);
		pose[3] = position;
		m_Camera.SetWorldTransform(pose);
		m_Camera.Update();
		cameras.SetCamera(m_Camera);
		m_Camera.ApplyTransform(timeSlice);
	}

	protected float GetCourseLength()
	{
		float distance = m_aCheckpointDistances[m_aCheckpointDistances.Count() - 1];
		distance += vector.DistanceXZ(m_aCheckpoints[m_aCheckpoints.Count() - 1].GetOrigin(), m_DeckFinish.GetOrigin());
		return distance;
	}

	protected float GetProgress(MS_CessnaRacePilot pilot)
	{
		float length = GetCourseLength();
		if (pilot.m_fFinishedAt >= 0)
			return length;
		float completed;
		if (pilot.m_iNextCheckpoint > 0)
			completed = m_aCheckpointDistances[pilot.m_iNextCheckpoint - 1];
		if (!pilot.m_Plane)
			return completed;
		if (pilot.m_Landing)
			return Math.Clamp(length - vector.DistanceXZ(pilot.m_Plane.GetOrigin(), m_DeckFinish.GetOrigin()), completed, length);
		if (pilot.m_iNextCheckpoint == m_aCheckpoints.Count()) return completed;
		vector leg = m_aCheckpoints[pilot.m_iNextCheckpoint].GetOrigin() - pilot.m_From.GetOrigin();
		leg[1] = 0;
		float legLength = leg.Length();
		leg.Normalize();
		float fraction = Math.Clamp(vector.Dot(pilot.m_Plane.GetOrigin() - pilot.m_From.GetOrigin(), leg) / Math.Max(legLength, 1), 0, 1);
		return Math.Lerp(completed, m_aCheckpointDistances[pilot.m_iNextCheckpoint], fraction);
	}

	protected void PublishProgress()
	{
		int winner = -1;
		float length = GetCourseLength();
		array<float> distances = {};
		array<int> positions = {};
		array<int> crossed = {};
		array<MS_Participant> competitors = {};
		for (int index = 0; index < m_aPilots.Count(); index++)
		{
			MS_CessnaRacePilot pilot = m_aPilots[index];
			distances.Insert(GetProgress(pilot));
			positions.Insert(Math.Clamp(Math.Round(distances[index] / length * MS_StandingsLineComponent.POSITION_SCALE), 0, MS_StandingsLineComponent.POSITION_SCALE - 1));
			crossed.Insert(pilot.m_iNextCheckpoint);
			competitors.Insert(m_aCompetitors[index]);
			if (pilot.m_fFinishedAt >= 0 && (winner < 0 || pilot.m_fFinishedAt < m_aPilots[winner].m_fFinishedAt))
				winner = index;
		}
		array<int> places = {};
		for (int index = 0; index < m_aPilots.Count(); index++)
		{
			MS_CessnaRacePilot pilot = m_aPilots[index];
			int place = 1;
			for (int rival = 0; rival < m_aPilots.Count(); rival++)
			{
				MS_CessnaRacePilot other = m_aPilots[rival];
				if (rival == index)
					continue;
				if ((other.m_fFinishedAt >= 0 && (pilot.m_fFinishedAt < 0 || other.m_fFinishedAt < pilot.m_fFinishedAt
						|| (other.m_fFinishedAt == pilot.m_fFinishedAt && rival < index)))
					|| (other.m_fFinishedAt < 0 && pilot.m_fFinishedAt < 0 && (distances[rival] > distances[index]
						|| (distances[rival] == distances[index] && rival < index))))
					place++;
			}
			places.Insert(place);
		}
		array<int> marks = {};
		for (int checkpoint = 0; checkpoint < m_aCheckpoints.Count(); checkpoint++)
			marks.Insert(Math.Round(m_aCheckpointDistances[checkpoint] / length * MS_StandingsLineComponent.POSITION_SCALE));
		if (winner >= 0)
		{
			positions[winner] = MS_StandingsLineComponent.POSITION_SCALE;
			if (m_State.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
				m_State.Publish(1, MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE, m_State.GetSynchronizedTimeSeconds() + 30, "Cessna race", "");
		}
		m_Standings.Publish(competitors, positions, places, crossed, marks);
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(UpdateRace);
		if (m_Standings)
			m_Standings.Clear();
		if (m_Spawner)
			m_Spawner.GetOnPadVehicleSpawned().Remove(OnPlaneSpawned);
		if (m_Routes)
		{
			m_Routes.GetOnCompleted().Remove(OnRouteCompleted);
			m_Routes.GetOnFailed().Remove(OnRouteFailed);
		}
		foreach (MS_CessnaRacePilot pilot : m_aPilots)
			DeleteActors(pilot);
		if (m_Camera)
		{
			CameraManager cameras = GetGame().GetCameraManager();
			if (cameras && cameras.CurrentCamera() == m_Camera)
				cameras.SetCamera(m_PreviousCamera);
			SCR_EntityHelper.DeleteEntityAndChildren(m_Camera);
		}
		super.OnDelete(owner);
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Preview standings colors and a local spectator view of the first Cessna.")]
class MS_CessnaRaceStandingsComponentClass : MS_StandingsLineComponentClass {}

class MS_CessnaRaceStandingsComponent : MS_StandingsLineComponent
{
	override int FindCompetitor(int playerId)
	{
		if (playerId == 0 && !m_aPlayerIds.IsEmpty() && m_aPlayerIds[0] == 0)
			return 0;
		return super.FindCompetitor(playerId);
	}

	// Shared by the standings line and each bot's plane.
	static int BotColor(string botKey)
	{
		if (botKey == "0") return Color.BLUE;
		if (botKey == "1") return Color.ORANGE;
		return Color.GREEN;
	}

	protected override int ResolveColor(MS_Participant competitor)
	{
		return BotColor(competitor.m_sBotKey);
	}
}
