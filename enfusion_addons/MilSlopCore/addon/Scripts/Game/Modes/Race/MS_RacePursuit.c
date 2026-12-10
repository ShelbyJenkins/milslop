// Steers the pursuer's native AI by moving its group's waypoint.
class MS_RacePursuit : MS_BotActor
{
	protected static const float STUCK_MS = 10000;
	protected static const float STUCK_METRES = 2;
	// Standing this close to its destination is waiting there, such as at the shore, not being stuck.
	protected static const float ARRIVED_METRES = 5;
	protected float m_fNextUpdate;
	protected float m_fLookAhead;
	protected float m_fDirectChaseDistance;
	protected vector m_vStuckAnchor;
	protected float m_fStuckAt;

	void MS_RacePursuit(IEntity pursuer, float lookAhead, float directChaseDistance)
	{
		m_Actor = pursuer;
		m_fLookAhead = lookAhead;
		m_fDirectChaseDistance = directChaseDistance;
	}

	void Update(MS_MatchEntityRegistry entities, MS_RaceTrack track, array<ref MS_Racer> racers)
	{
		float now = GetGame().GetWorld().GetWorldTime();
		if (now < m_fNextUpdate || !MS_DisconnectStandIns.IsAlive(m_Actor)) return;
		m_fNextUpdate = now + 250;
		AIControlComponent control = AIControlComponent.Cast(m_Actor.FindComponent(AIControlComponent));
		AIAgent agent;
		if (control) agent = control.GetControlAIAgent();
		if (!agent || !agent.GetParentGroup()) return;
		if (!m_Group)
		{
			SCR_AIGroup group = SCR_AIGroup.Cast(agent.GetParentGroup());
			if (!group || !entities.Adopt(group, "survival_pursuer_group")) return;
			m_Group = group;
			RequestNavigation(m_Group, m_Actor.GetOrigin());
		}
		if (!m_Waypoint)
		{
			m_Waypoint = AIWaypoint.Cast(SpawnOwned(entities, Resource.Load(MOVE_WAYPOINT_PREFAB),
				m_Actor.GetOrigin(), vector.Zero, "survival_pursuer_waypoint"));
			if (!m_Waypoint) return;
			m_Waypoint.SetCompletionRadius(1);
			m_Group.AddWaypointToGroup(m_Waypoint);
		}
		if (agent.GetPermanentLOD() != 0) agent.SetPermanentLOD(0);
		MS_Racer selected;
		float nearest = float.MAX;
		foreach (MS_Racer racer : racers)
		{
			if (!racer.m_Participant || !MS_DisconnectStandIns.IsAlive(racer.m_Driver)) continue;
			float distance = vector.DistanceSqXZ(m_Actor.GetOrigin(), MP_VehicleCrew.GetCharacterPosition(racer.m_Driver));
			if (distance >= nearest || !CanChaseRacer(racer.m_Driver)) continue;
			nearest = distance;
			selected = racer;
		}
		vector destination = GetDestination(track, selected, nearest);
		m_Waypoint.SetOrigin(destination);
		// Completed native orders leave the group queue; reuse the same owned marker.
		if (m_Group.GetCurrentWaypoint() != m_Waypoint) m_Group.AddWaypointToGroup(m_Waypoint);
		Unstick(destination, now);
	}

	// A pursuer that makes no headway towards a distant destination is lifted a metre where it stands.
	protected void Unstick(vector destination, float now)
	{
		vector origin = m_Actor.GetOrigin();
		if (vector.DistanceSqXZ(origin, m_vStuckAnchor) > STUCK_METRES * STUCK_METRES
			|| vector.DistanceSqXZ(origin, destination) <= ARRIVED_METRES * ARRIVED_METRES)
		{
			m_vStuckAnchor = origin;
			m_fStuckAt = now + STUCK_MS;
			return;
		}
		if (now < m_fStuckAt) return;

		vector transform[4];
		m_Actor.GetWorldTransform(transform);
		transform[3] = origin + vector.Up;
		BaseGameEntity.Cast(m_Actor).Teleport(transform);
		m_fStuckAt = now + STUCK_MS;
		PrintFormat("MS_LAST_SURVIVOR event=pursuer_unstuck position=%1", origin);
	}

	protected bool CanChaseRacer(IEntity racer) { return true; }
	protected IEntity SelectTarget(IEntity racer) { return racer; }

	protected vector GetDestination(MS_RaceTrack track, MS_Racer selected, float nearest)
	{
		IEntity racer;
		if (selected) racer = selected.m_Driver;
		IEntity target = SelectTarget(racer);
		vector destination;
		if (target)
		{
			destination = MP_VehicleCrew.GetCharacterPosition(target);
			if (target != racer || nearest <= m_fDirectChaseDistance * m_fDirectChaseDistance) return destination;
			MP_VehicleSpawnAreaEntity grid = MP_VehicleSpawnAreaEntity.Cast(selected.m_SourcePad);
			if (grid && grid.OutlineContains(destination)) return destination;
		}
		float progress = track.Project(m_Actor.GetOrigin());
		float step = m_fLookAhead;
		if (target)
		{
			float gap = selected.m_fTrackDistance - progress;
			if (Math.AbsFloat(gap) <= m_fDirectChaseDistance) return destination;
			step = Math.Clamp(gap, -m_fLookAhead, m_fLookAhead);
		}
		vector forward;
		track.SampleCourse(progress + step, destination, forward);
		destination[1] = GetGame().GetWorld().GetSurfaceY(destination[0], destination[2]);
		return destination;
	}

	void Stop()
	{
		if (m_Group && m_Waypoint) m_Group.RemoveWaypoint(m_Waypoint);
	}
}
