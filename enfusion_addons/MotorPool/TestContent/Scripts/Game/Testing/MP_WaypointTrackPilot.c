enum MP_EWaypointTrackRun
{
	DIRECT_TO_NATIVE,
	DIRECT_ONLY,
	NATIVE_ONLY
}

[ComponentEditorProps(category: "GameScripted/MotorPool/Testing", description: "Compares driver requests and wheel braking at the same gate with or without a change of driver.")]
class MP_WaypointTrackPilotClass : MP_VehiclePilotComponentClass {}

class MP_WaypointTrackPilot : MP_VehiclePilotComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Switch at the first gate or keep the same driver throughout. Set the approach speed on Navigation > Path > Speed.", "", ParamEnumArray.FromEnum(MP_EWaypointTrackRun))]
	protected MP_EWaypointTrackRun m_eRun;
	[Attribute("0", UIWidgets.CheckBox, "Use a fresh Move instead of retargeting between native destinations.")]
	protected bool m_bReplaceWaypoint;

	protected ref MP_VehiclePath m_Track = new MP_VehiclePath();
	protected MP_VehicleNavigationComponent m_Navigation;
	protected AICarMovementComponent m_Movement;
	protected CharacterInputContext m_Input;
	protected VehicleWheeledSimulation m_Wheels;
	protected AIWaypoint m_Waypoint;
	protected int m_iDestination;
	protected float m_fSampleStarted = -1;
	protected float m_fEntryKmh;
	protected float m_fMinimumKmh;
	protected float m_fPeakBrake;
	protected float m_fPeakRequest;
	protected float m_fFullRequestSeconds;

	protected override void OnPilotReady()
	{
		m_Wheels = VehicleWheeledSimulation.Cast(GetOwner().FindComponent(VehicleWheeledSimulation));
		m_Navigation = MP_VehicleNavigationComponent.FindNavigation(GetOwner());
		m_Movement = AICarMovementComponent.Cast(GetOwner().FindComponent(AICarMovementComponent));
		CharacterControllerComponent controller = CharacterControllerComponent.Cast(GetDriver().FindComponent(CharacterControllerComponent));
		if (controller) m_Input = controller.GetInputContext();
		if (!m_Wheels || !GetOwner().GetPhysics() || !m_Movement || !m_Input || !m_Navigation || !m_Navigation.GetPath())
		{
			Stop("expected a wheeled vehicle with navigation and a seated driver");
			return;
		}
		m_Track.m_sPath = "MP_WaypointTrack";
		string reason = m_Track.ReadPath(GetOwner().GetWorld());
		if (!reason.IsEmpty()) { Stop(reason); return; }
		if (m_Track.m_bClosed || m_Track.m_aPoints.Count() < 3) { Stop("expected an open track with a handoff"); return; }
		if (!MP_VehicleAI.PrepareDriver(GetOwner(), GetDriver(), GetGroup(), reason, retryFailedMoves: false)) { Stop(reason); return; }
		MP_VehicleAI.ResumeVehicle(GetOwner());
		m_Track.Join(GetOwner().GetOrigin());
		m_iDestination = 1;
		m_fSampleStarted = -1;
		float speed = m_Navigation.GetPath().m_fSpeed;
		if (m_eRun == MP_EWaypointTrackRun.NATIVE_ONLY)
		{
			m_Movement.SetCruiseSpeed(speed);
			SendDestination(1);
		}
		else if (!m_Navigation.StartDirectCourse(GetDriver(), GetGroup(), m_Track.m_aPoints, m_eRun == MP_EWaypointTrackRun.DIRECT_ONLY, speed, -1))
		{
			Stop("could not start Direct");
			return;
		}
		if (IsReady()) SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	protected void SendDestination(int destination)
	{
		BaseWorld world = GetOwner().GetWorld();
		vector target = m_Track.m_aPoints[destination];
		target[1] = world.GetSurfaceY(target[0], target[2]);
		if (m_Waypoint && !m_bReplaceWaypoint)
		{
			if (!MP_VehicleAI.RetargetWaypoint(GetGroup(), m_Waypoint, target)) { Stop("lost active waypoint"); return; }
			SCR_AIWaypoint.Cast(m_Waypoint).MP_UpdateSeatedRetries(m_Track.m_fProgress, true);
			return;
		}
		if (m_Waypoint && GetGroup().GetCurrentWaypoint() != m_Waypoint) { Stop("lost active waypoint"); return; }
		SCR_AIWaypoint next = MP_VehicleAI.CreateWaypoint(world, target, 1);
		if (!next) { Stop("could not create waypoint"); return; }
		next.m_MPSeatedVehicle = GetOwner();
		next.MP_UpdateSeatedRetries(m_Track.m_fProgress, true);
		if (m_Waypoint)
		{
			GetGroup().AddWaypointToGroup(next);
			MP_VehicleAI.DeleteWaypoint(GetGroup(), m_Waypoint);
		}
		else MP_VehicleAI.FollowWaypoints(GetDriver(), GetGroup(), {next});
		m_Waypoint = next;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!IsReady() || !GetGroup() || !m_Input) return;
		vector position = owner.GetOrigin();
		m_Track.Advance(position, 60);
		ReportProgress(m_Track.m_fProgress);
		float speed = owner.GetPhysics().GetVelocity().Length();
		float speedKmh = speed * 3.6;
		float request = m_Input.GetVehicleBrake();
		float remaining = m_Track.m_aDistances[m_iDestination] - 40 - m_Track.m_fProgress;
		bool handoff = m_iDestination == 1 && m_eRun == MP_EWaypointTrackRun.DIRECT_TO_NATIVE;
		if (handoff && !m_Waypoint && remaining <= speed * MP_VehicleAI.NATIVE_PATH_LEAD_SECONDS)
		{
			SendDestination(2);
			if (!IsReady()) return;
		}
		if (m_fSampleStarted >= 0)
		{
			m_fMinimumKmh = Math.Min(m_fMinimumKmh, speedKmh);
			m_fPeakBrake = Math.Max(m_fPeakBrake, m_Wheels.GetBrake());
			m_fPeakRequest = Math.Max(m_fPeakRequest, request);
			if (request >= 0.99) m_fFullRequestSeconds += timeSlice;
			if (remaining <= 0) ReportHandoff();
		}
		if (m_iDestination == m_Track.m_aPoints.Count() - 1)
		{
			if (m_Navigation.HasArrived() || (!GetGroup().GetCurrentWaypoint() && speedKmh < 1 && vector.DistanceXZ(position, m_Track.m_aPoints[m_iDestination]) < 5))
				Stop("finished");
			return;
		}
		if (remaining > 0) return;
		array<vector> path = {};
		m_Movement.GetCurrentPath(path);
		PrintFormat("MP_WAYPOINT_TRACK event=gate run=%1 gate=%2 kmh=%3 requested=%4 applied=%5 nodes=%6 position=%7 yaw=%8",
			m_eRun, m_iDestination, speedKmh, request, m_Wheels.GetBrake(), path.Count(), position, owner.GetYawPitchRoll()[0]);
		m_fEntryKmh = speedKmh;
		m_fMinimumKmh = speedKmh;
		m_fPeakBrake = 0;
		m_fPeakRequest = 0;
		m_fFullRequestSeconds = 0;
		m_iDestination++;
		if (handoff)
		{
			if (!m_Waypoint || GetGroup().GetCurrentWaypoint() != m_Waypoint) { Stop("lost prepared waypoint"); return; }
			m_Navigation.Stop(pauseDriver: false);
		}
		else if (m_eRun != MP_EWaypointTrackRun.DIRECT_ONLY)
		{
			if (m_iDestination == 2) m_Movement.SetCruiseSpeed(MP_VehicleAI.DEFAULT_CRUISE_SPEED_KMH);
			SendDestination(m_iDestination);
		}
		if (IsReady()) m_fSampleStarted = Now();
	}

	protected void ReportHandoff()
	{
		if (m_fSampleStarted < 0) return;
		LogLevel level = LogLevel.NORMAL;
		if (m_fEntryKmh >= 1 && m_fMinimumKmh < 1) level = LogLevel.WARNING;
		PrintFormat("MP_WAYPOINT_TRACK event=handoff run=%1 destination=%2 replace=%3 entryKmh=%4 minimumKmh=%5 peakBrake=%6 peakRequest=%7 fullRequestSeconds=%8 seconds=%9",
			m_eRun, m_iDestination, m_bReplaceWaypoint, m_fEntryKmh, m_fMinimumKmh, m_fPeakBrake, m_fPeakRequest, m_fFullRequestSeconds, Now() - m_fSampleStarted, level: level);
		m_fSampleStarted = -1;
	}

	protected override void OnPilotStopped(string reason)
	{
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		if (m_Navigation) m_Navigation.Stop();
		if (reason != "deleted")
		{
			ReportHandoff();
			PrintFormat("MP_WAYPOINT_TRACK event=stop reason=%1 destination=%2", reason, m_iDestination);
		}
		MP_VehicleAI.DeleteWaypoint(GetGroup(), m_Waypoint);
	}
}
