// Steers the pursuer's native AI by moving its group's waypoint.
class MS_RacePursuit : MS_BotActor
{
	protected float m_fNextUpdate;
	protected float m_fLookAhead;
	protected float m_fDirectChaseDistance;

	void MS_RacePursuit(float lookAhead, float directChaseDistance)
	{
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
			if (distance >= nearest) continue;
			nearest = distance;
			selected = racer;
		}
		if (!selected) { Stop(); return; }
		IEntity target = SelectTarget(selected.m_Driver);
		vector destination = MP_VehicleCrew.GetCharacterPosition(target);
		float progress = track.Project(m_Actor.GetOrigin());
		float gap = selected.m_fTrackDistance - progress;
		MP_VehicleSpawnAreaEntity grid = MP_VehicleSpawnAreaEntity.Cast(selected.m_SourcePad);
		if (target == selected.m_Driver && !(grid && grid.OutlineContains(destination))
			&& nearest > m_fDirectChaseDistance * m_fDirectChaseDistance && Math.AbsFloat(gap) > m_fDirectChaseDistance)
		{
			vector forward;
			track.SampleCourse(progress + Math.Clamp(gap, -m_fLookAhead, m_fLookAhead), destination, forward);
			destination[1] = GetGame().GetWorld().GetSurfaceY(destination[0], destination[2]);
		}
		m_Waypoint.SetOrigin(destination);
		// Completed native orders leave the group queue; reuse the same owned marker.
		if (m_Group.GetCurrentWaypoint() != m_Waypoint) m_Group.AddWaypointToGroup(m_Waypoint);
	}

	protected IEntity SelectTarget(IEntity racer) { return racer; }

	void Stop()
	{
		SelectTarget(null);
		if (m_Group && m_Waypoint) m_Group.RemoveWaypoint(m_Waypoint);
	}
}
