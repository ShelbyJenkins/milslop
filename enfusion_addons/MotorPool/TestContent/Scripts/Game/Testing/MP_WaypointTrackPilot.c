[ComponentEditorProps(category: "GameScripted/MotorPool/Testing", description: "Measures AI driver speed when the next destination on the test track is issued.")]
class MP_WaypointTrackPilotClass : MP_VehiclePilotComponentClass {}

class MP_WaypointTrackPilot : MP_VehiclePilotComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Run the comparison with a fresh Move order at each handoff. With this off, move the active waypoint.")]
	protected bool m_bReplaceWaypoint;

	protected ref MP_VehiclePath m_Track = new MP_VehiclePath();
	protected VehicleWheeledSimulation m_Wheels;
	protected AIWaypoint m_Waypoint;
	protected int m_iDestination;
	protected float m_fSampleStarted = -1;
	protected float m_fEntryKmh;
	protected float m_fMinimumKmh;
	protected float m_fPeakBrake;

	protected override void OnPilotReady()
	{
		m_Wheels = VehicleWheeledSimulation.Cast(GetOwner().FindComponent(VehicleWheeledSimulation));
		if (!m_Wheels || !GetOwner().GetPhysics()) { Stop("expected a wheeled vehicle"); return; }
		m_Track.m_sPath = "MP_WaypointTrack";
		string reason = m_Track.ReadPath(GetOwner().GetWorld());
		if (!reason.IsEmpty()) { Stop(reason); return; }
		if (m_Track.m_bClosed || m_Track.m_aPoints.Count() < 3) { Stop("expected an open track with a handoff"); return; }
		if (!MP_VehicleAI.PrepareDriver(GetOwner(), GetDriver(), GetGroup(), reason, retryFailedMoves: false)) { Stop(reason); return; }
		MP_VehicleAI.ResumeVehicle(GetOwner());
		m_Track.Join(GetOwner().GetOrigin());
		m_iDestination = 1;
		m_fSampleStarted = -1;
		SendDestination();
	}

	protected void SendDestination()
	{
		BaseWorld world = GetOwner().GetWorld();
		vector target = m_Track.m_aPoints[m_iDestination];
		target[1] = world.GetSurfaceY(target[0], target[2]);
		if (m_iDestination > 1 && !m_bReplaceWaypoint)
		{
			if (!MP_VehicleAI.RetargetWaypoint(GetGroup(), m_Waypoint, target)) Stop("lost active waypoint");
			return;
		}
		if (m_iDestination > 1 && (!m_Waypoint || GetGroup().GetCurrentWaypoint() != m_Waypoint))
		{
			Stop("lost active waypoint");
			return;
		}
		SCR_AIWaypoint next = MP_VehicleAI.CreateWaypoint(world, target, 1);
		if (!next) { Stop("could not create waypoint"); return; }
		if (m_Waypoint)
		{
			GetGroup().AddWaypointToGroup(next);
			MP_VehicleAI.DeleteWaypoint(GetGroup(), m_Waypoint);
		}
		else MP_VehicleAI.FollowWaypoints(GetDriver(), GetGroup(), {next});
		m_Waypoint = next;
	}

	protected override void UpdateAutomation()
	{
		vector position = GetOwner().GetOrigin();
		m_Track.Advance(position, 60);
		ReportProgress(m_Track.m_fProgress);
		float speedKmh = GetOwner().GetPhysics().GetVelocity().Length() * 3.6;
		bool atGate = m_Track.m_fProgress >= m_Track.m_aDistances[m_iDestination] - 40;
		if (m_fSampleStarted >= 0)
		{
			m_fMinimumKmh = Math.Min(m_fMinimumKmh, speedKmh);
			m_fPeakBrake = Math.Max(m_fPeakBrake, m_Wheels.GetBrake());
			if (atGate) ReportHandoff();
		}
		if (m_iDestination == m_Track.m_aPoints.Count() - 1)
		{
			if (!GetGroup().GetCurrentWaypoint() && speedKmh < 1 && vector.DistanceXZ(position, m_Track.m_aPoints[m_iDestination]) < 5)
				Stop("finished");
			return;
		}
		if (!atGate) return;
		m_fEntryKmh = speedKmh;
		m_fMinimumKmh = speedKmh;
		m_fPeakBrake = 0;
		m_iDestination++;
		SendDestination();
		if (IsReady()) m_fSampleStarted = Now();
	}

	protected void ReportHandoff()
	{
		if (m_fSampleStarted < 0) return;
		LogLevel level = LogLevel.NORMAL;
		if (!m_bReplaceWaypoint && m_fEntryKmh >= 1 && m_fMinimumKmh < 1) level = LogLevel.WARNING;
		PrintFormat("MP_WAYPOINT_TRACK event=handoff destination=%1 replace=%2 entryKmh=%3 minimumKmh=%4 peakBrake=%5 seconds=%6",
			m_iDestination, m_bReplaceWaypoint, m_fEntryKmh, m_fMinimumKmh, m_fPeakBrake, Now() - m_fSampleStarted, level: level);
		m_fSampleStarted = -1;
	}

	protected override void OnPilotStopped(string reason)
	{
		if (reason != "deleted")
		{
			ReportHandoff();
			PrintFormat("MP_WAYPOINT_TRACK event=stop reason=%1 destination=%2", reason, m_iDestination);
		}
		MP_VehicleAI.DeleteWaypoint(GetGroup(), m_Waypoint);
	}
}
