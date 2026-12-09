// Query nearby bodies for native collision and soft contact. The native path
// only wakes them; it supplies no force, damage or velocity change.
class RV_WallWake
{
	protected static const float CONTACT_MARGIN = 1;
	protected static const float QUERY_SECTION_LENGTH = 128;
	protected ref map<IEntity, bool> m_Subjects = new map<IEntity, bool>();

	void BeforeMove(BaseWorld world, array<vector> nextOuterLine, float bottomY,
		float topY, float thickness, vector delta, RV_BoundaryCurtainComponent curtain)
	{
		QuerySubjects(world, nextOuterLine, bottomY, topY, thickness, delta);
		// Finish the spatial traversal before changing any physics activation.
		foreach (IEntity subject, bool vehicle : m_Subjects)
		{
			if (!subject || subject.IsDeleted()) continue;
			if (vehicle && curtain && curtain.ExcludeStraightWallWreck(subject)) continue;
			Physics physics = subject.GetPhysics();
			if (!physics || (!physics.IsDynamic() && !physics.IsKinematic())
				|| physics.GetSimulationState() != SimulationState.SIMULATION) continue;
			RplComponent replication = RplComponent.Cast(subject.FindComponent(RplComponent));
			if (replication && replication.IsProxy() && !replication.IsOwnerProxy()) continue;
			if (!replication && Replication.IsClient()) continue;
			physics.SetActive(ActiveState.ACTIVE);
		}
		m_Subjects.Clear();
	}

	protected void QuerySubjects(BaseWorld world, array<vector> nextOuterLine, float bottomY,
		float topY, float thickness, vector delta)
	{
		m_Subjects.Clear();
		if (!world || !nextOuterLine || nextOuterLine.Count() != 2)
			return;
		vector tangent = nextOuterLine[1] - nextOuterLine[0];
		tangent[1] = 0;
		float length = tangent.Length();
		tangent.Normalize();
		vector normal = Vector(-tangent[2], 0, tangent[0]);
		vector matrix[4];
		matrix[0] = tangent;
		matrix[1] = vector.Up;
		matrix[2] = normal;
		vector centre = (nextOuterLine[0] + nextOuterLine[1] - delta) * 0.5;
		centre[1] = (bottomY + topY) * 0.5;
		matrix[3] = centre;
		// Enclose the old and new finite wall, including motion along its length
		// and reverse travel. Use bounds intersection, not entity-origin tests.
		// One map-spanning diagonal query is expensive even as an OBB. Short
		// queries cover the same swept slab with local bounds. Deduplicate
		// across sections before waking any body.
		int sections = Math.Max(1, Math.Ceil(length / QUERY_SECTION_LENGTH));
		float sectionLength = length / sections;
		vector halfSize = Vector(
			(sectionLength + Math.AbsFloat(vector.Dot(delta, tangent))) * 0.5 + CONTACT_MARGIN,
			(topY - bottomY) * 0.5 + CONTACT_MARGIN,
			(thickness + Math.AbsFloat(vector.Dot(delta, normal))) * 0.5 + CONTACT_MARGIN);
		for (int section = 0; section < sections; section++)
		{
			matrix[3] = centre + tangent * ((section + 0.5) * sectionLength - length * 0.5);
			world.QueryEntitiesByOBB(-halfSize, halfSize, matrix, CollectSubject, null,
				EQueryEntitiesFlags.DYNAMIC | EQueryEntitiesFlags.WITH_OBJECT | EQueryEntitiesFlags.NO_PROXIES);
		}
	}

	protected bool CollectSubject(IEntity entity)
	{
		// WITH_OBJECT includes particles and render-only hosts. Reject those
		// before traversing parents or looking up gameplay components. The
		// native NO_PROXIES flag excludes child render proxies, not Rpl proxies;
		// the character/vehicle physics root still participates in the query.
		if (!entity || !entity.GetPhysics())
			return true;
		IEntity subject = entity;
		while (subject && !subject.IsDeleted())
		{
			ChimeraCharacter character = ChimeraCharacter.Cast(subject);
			if (character)
			{
				// A seated character's inactive body is deliberate. Wake its
				// vehicle instead, independent of seat or player occupancy.
				IEntity vehicle = CompartmentAccessComponent.GetVehicleIn(character);
				if (vehicle)
					m_Subjects.Set(vehicle, true);
				else
					m_Subjects.Set(character, false);
				return true;
			}
			if (subject.FindComponent(BaseVehicleControllerComponent))
			{
				m_Subjects.Set(subject, true);
				return true;
			}
			subject = subject.GetParent();
		}
		return true;
	}
}

// Native pair exclusions belong to the collision generation, not to vehicle
// discovery. They leave the wreck's terrain and other world contacts intact.
class RV_StraightWallWreckCollisionResources
{
	ref array<PhysicsBlock> Blocks = {};

	void Release(IEntity worldEntity)
	{
		foreach (PhysicsBlock block : Blocks)
			block.Remove(worldEntity);
		Blocks.Clear();
	}
}

// Keeps destroyed vehicles out of a straight wall's outer collision.
class RV_StraightWallWrecks
{
	static bool Exclude(notnull RV_BoundaryCurtainGeneration generation, IEntity vehicle, IEntity worldEntity)
	{
		Prune(generation, worldEntity);
		if (!IsWreck(vehicle) || !vehicle.GetPhysics())
			return false;
		if (generation.WreckCollisions.Contains(vehicle))
			return true;
		return AddExclusions(generation, vehicle, worldEntity);
	}

	protected static bool IsWreck(IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted() || !vehicle.FindComponent(BaseVehicleControllerComponent))
			return false;
		DamageManagerComponent damage = DamageManagerComponent.Cast(vehicle.FindComponent(DamageManagerComponent));
		return damage && damage.IsDestroyed();
	}

	protected static bool AddExclusions(notnull RV_BoundaryCurtainGeneration generation, IEntity vehicle,
		IEntity worldEntity)
	{
		RV_StraightWallWreckCollisionResources resources = new RV_StraightWallWreckCollisionResources();
		foreach (RV_BoundaryWallChunkResources chunk : generation.WallChunks)
		{
			if (!chunk || !chunk.OuterCollision || !chunk.Surface || chunk.Surface.IsDeleted())
				continue;
			PhysicsBlock block = PhysicsBlock.Create(vehicle, chunk.Surface);
			if (!block)
			{
				resources.Release(worldEntity);
				Print("RV_CURTAIN event=wreck_collision_exclusion_failed", LogLevel.ERROR);
				return false;
			}
			resources.Blocks.Insert(block);
		}
		generation.WreckCollisions.Set(vehicle, resources);
		// Removing a contact can remove the wreck's support. Wake its native
		// simulation once so gravity can settle it against the remaining world.
		Physics physics = vehicle.GetPhysics();
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		bool canSimulate = Replication.IsServer();
		if (replication)
			canSimulate = !replication.IsProxy() || replication.IsOwnerProxy();
		if (canSimulate && physics && physics.IsDynamic() && physics.GetSimulationState() == SimulationState.SIMULATION)
			physics.SetActive(ActiveState.ACTIVE);
		return true;
	}

	protected static void Prune(notnull RV_BoundaryCurtainGeneration generation, IEntity worldEntity)
	{
		array<IEntity> stale = {};
		foreach (IEntity vehicle, RV_StraightWallWreckCollisionResources resources : generation.WreckCollisions)
		{
			if (IsWreck(vehicle))
				continue;
			resources.Release(worldEntity);
			stale.Insert(vehicle);
		}
		foreach (IEntity removed : stale)
			generation.WreckCollisions.Remove(removed);
	}
}
