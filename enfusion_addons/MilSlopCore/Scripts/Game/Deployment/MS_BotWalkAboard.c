// Shared objective for modes that use a Walk Aboard marker. Bots walk to the
// marker on their normal waypoint; this ends the approach once the vehicle gets
// under way. The vehicle keeps its own deck in the navmesh.
class MS_BotWalkAboard
{
	// Waypoints complete by horizontal distance, so a wider radius ends the walk on any deck beneath the marker.
	static const float COMPLETION_RADIUS = 1;
	protected MS_BotWalkAboardMarkerEntity m_Marker;
	protected IEntity m_Vehicle;
	protected bool m_bUnderway;

	bool Begin(MS_BotWalkAboardMarkerEntity marker, MS_MatchEntityRegistry registry, out string failureReason)
	{
		m_Marker = marker;
		if (!marker.Validate(failureReason)) return false;
		array<IEntity> entities = {};
		registry.GetEntities(entities);
		float nearest = -1;
		foreach (IEntity entity : entities)
		{
			if (!Vehicle.Cast(entity) || !InheritsPrefab(entity, marker.m_rVehiclePrefab)) continue;
			float distance = vector.Distance(entity.GetOrigin(), marker.GetOrigin());
			if (nearest >= 0 && distance >= nearest) continue;
			m_Vehicle = entity;
			nearest = distance;
		}
		if (!m_Vehicle)
		{
			failureReason = "bot_walk_aboard_target_missing:" + marker.GetName();
			return false;
		}
		return true;
	}

	void Update()
	{
		if (m_bUnderway || !Replication.IsServer() || !m_Vehicle || m_Vehicle.IsDeleted()) return;
		Physics physics = m_Vehicle.GetPhysics();
		if (!physics) return;
		vector velocity = physics.GetVelocity();
		velocity[1] = 0;
		if (velocity.Length() <= m_Marker.m_fMaximumSpeed) return;
		m_bUnderway = true;
	}

	// Under way, the deck has left its navmesh: bots stop walking toward the marker.
	void Tick(SCR_AIGroup group, AIWaypoint move)
	{
		if (!m_bUnderway || !group || !move) return;
		array<AIWaypoint> waypoints = {};
		group.GetWaypoints(waypoints);
		if (waypoints.Contains(move)) group.RemoveWaypoint(move);
	}

	protected static bool InheritsPrefab(IEntity entity, ResourceName prefab)
	{
		EntityPrefabData data = entity.GetPrefabData();
		Resource resource = Resource.Load(prefab);
		if (!data || !resource || !resource.IsValid()) return false;
		// Compare containers: a vehicle nested in another prefab, such as a ship's deck cargo, has no resource path.
		BaseContainer target = resource.GetResource().ToBaseContainer();
		BaseContainer source = data.GetPrefab();
		while (source)
		{
			if (source == target) return true;
			source = source.GetAncestor();
		}
		return false;
	}
}
