// One query's authored floor or vehicle-relative deck frame.
class VDEP_SpawnSurface
{
	VDEP_TeamSpawnRegionEntity m_FrameEntity;
	Vehicle m_Vehicle;
	vector m_Transform[4];
	vector m_vPlaneOrigin;
	float m_fSearchHalfHeight;

	static Vehicle FindParentVehicle(IEntity entity)
	{
		while (entity)
		{
			Vehicle vehicle = Vehicle.Cast(entity);
			if (vehicle)
				return vehicle;
			entity = entity.GetParent();
		}
		return null;
	}

	static VDEP_SpawnSurface Capture(VDEP_TeamSpawnRegionEntity zone, Vehicle vehicle, float searchHalfHeight)
	{
		VDEP_SpawnSurface surface = new VDEP_SpawnSurface();
		surface.m_FrameEntity = zone;
		surface.m_fSearchHalfHeight = searchHalfHeight;
		if (!zone || zone.IsDeleted())
			return surface;
		surface.m_Vehicle = vehicle;
		zone.GetSpawnTransform(surface.m_Transform);
		array<vector> points = {};
		zone.GetPointsPositions(points);
		if (!points.IsEmpty())
			surface.m_vPlaneOrigin = points[0].Multiply4(surface.m_Transform);
		return surface;
	}

	bool IsAvailable()
	{
		if (!m_FrameEntity || m_FrameEntity.IsDeleted())
			return false;
		if (!m_FrameEntity.UsesVehicleSurface())
			return true;
		if (!m_Vehicle || m_Vehicle.IsDeleted()
			|| m_FrameEntity.GetSpawnVehicle() != m_Vehicle)
			return false;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(
			m_Vehicle.FindComponent(SCR_DamageManagerComponent));
		return !damage || !damage.IsDestroyed();
	}

	bool IsSameSurface(VDEP_SpawnSurface other)
	{
		return other && IsAvailable() && other.IsAvailable()
			&& m_FrameEntity == other.m_FrameEntity && m_Vehicle == other.m_Vehicle;
	}

	bool ProjectOntoPlane(vector position, out vector projected)
	{
		projected = position;
		vector normal = m_Transform[1].Normalized();
		if (!IsAvailable() || normal[1] <= 0.01)
			return false;
		projected[1] = m_vPlaneOrigin[1]
			- (normal[0] * (position[0] - m_vPlaneOrigin[0])
			+ normal[2] * (position[2] - m_vPlaneOrigin[2])) / normal[1];
		return true;
	}

	vector ToLocal(vector position)
	{
		return position.InvMultiply4(m_Transform);
	}

	vector ToWorld(vector position)
	{
		return position.Multiply4(m_Transform);
	}

	bool TryGetCurrentPosition(vector localPosition, out vector position)
	{
		if (!IsAvailable())
			return false;
		vector transform[4];
		m_FrameEntity.GetSpawnTransform(transform);
		position = localPosition.Multiply4(transform);
		return true;
	}

	//! TryGetCurrentPosition plus GetLinkLag: localPosition as the deck link holding body sees it.
	bool TryGetBodyPosition(IEntity body, vector localPosition, out vector position)
	{
		if (!TryGetCurrentPosition(localPosition, position))
			return false;
		position += GetLinkLag(body, m_Vehicle);
		return true;
	}

	//! Offset of the deck link's trailing copy of vehicle, which carries body until a player takes it over.
	static vector GetLinkLag(IEntity body, IEntity vehicle)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(body);
		if (!character || !vehicle)
			return vector.Zero;
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (!animation || !animation.PhysicsIsLinked())
			return vector.Zero;
		IEntity linked = animation.GetLinkedEntity();
		if (!linked || FindParentVehicle(linked) != vehicle)
			return vector.Zero;
		vector parent[4];
		animation.PhysicsGetParentTransform(parent);
		return parent[3] - linked.GetOrigin();
	}

	void InheritVelocity(IEntity body)
	{
		if (!IsAvailable() || !body || !body.GetPhysics() || !m_Vehicle || !m_Vehicle.GetPhysics())
			return;
		body.GetPhysics().SetVelocity(m_Vehicle.GetPhysics().GetVelocityAt(body.GetOrigin()));
	}

	// Vehicle integrations may hold possession until their deck link settles.
	bool IsReadyForPossession(IEntity body)
	{
		return IsAvailable();
	}

	void OnPossessed(IEntity body)
	{
	}
}
