// Physical validation of a candidate spawn position.
//
// The solver guarantees a position is far from threats. It says nothing about
// whether a character can stand there, because that is a property of the world
// rather than of the threats. This is the other half.
//
// The checks run cheapest first so the expensive traces are only paid for
// candidates that survive the free tests. In rough order of cost:
//
//   1. terrain height        heightmap lookup, no geometry
//   2. water                 two tests; sea level and inland water differ
//   3. ground versus object  downward trace, rejects roofs and upper floors
//   4. settle altitude       resolve onto whichever surface is higher
//   5. slope                 terrain normal, rejects unstandable gradients
//   6. volume fit            cylinder, rejects walls, posts, and objects
//
// Step 3 is the one that matters most. Terrain height is a heightmap query and
// takes only X and Z, so it cannot distinguish a building's floor from the
// ground beneath its foundation. Comparing the first solid surface above the
// candidate against the terrain height is what separates "standing on the
// ground" from "standing on top of something".

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_GroundValidator
{
	[Attribute("0.5", UIWidgets.EditBox, "Radius of the cylinder used to test whether a standing character fits, in metres.", "0.1 2 0.05", category: "VoroDeploy/Geometry")]
	protected float m_fCylinderRadius;

	[Attribute("2", UIWidgets.EditBox, "Height of the cylinder used to test whether a standing character fits, in metres.", "1 3 0.1", category: "VoroDeploy/Geometry")]
	protected float m_fCylinderHeight;

	[Attribute("0.8", UIWidgets.EditBox, "Maximum permitted gap between the first solid surface above the candidate and the terrain height. Anything larger means the candidate rests on top of an object rather than on the ground. Exact ground pads measure from their own height when it is higher.", "0.1 5 0.1", category: "VoroDeploy/Geometry")]
	protected float m_fMaxSurfaceDelta;

	[Attribute("10", UIWidgets.EditBox, "Half-height of the vertical window traced when locating the ground surface, in metres.", "1 50 1", category: "VoroDeploy/Geometry")]
	protected float m_fTraceHalfHeight;

	[Attribute("0", UIWidgets.EditBox, "Ground height at or below which a candidate is treated as submerged.", "-100 100 0.5", category: "VoroDeploy/Water")]
	protected float m_fWaterLevelThreshold;

	[Attribute("1", UIWidgets.CheckBox, "Reject candidates standing in inland water. Sea level alone does not catch lakes and rivers.", category: "VoroDeploy/Water")]
	protected bool m_bRejectInlandWater;

	[Attribute("0.85", UIWidgets.EditBox, "Minimum vertical component of the terrain normal. 1 is flat; 0.85 is roughly a 32 degree limit. Set to 0 to disable the slope test.", "0 1 0.01", category: "VoroDeploy/Slope")]
	protected float m_fMinTerrainNormalY;

	[Attribute("0", UIWidgets.CheckBox, "Require the candidate to resolve onto terrain navmesh. Vehicle-deck placements cannot use this check; their navigation is supplied by the vehicle.", category: "VoroDeploy/Navmesh")]
	protected bool m_bRequireNavmesh;

	[Attribute("2", UIWidgets.EditBox, "Vertical half-extent of the navmesh search box, in metres.", "0.5 10 0.5", category: "VoroDeploy/Navmesh")]
	protected float m_fNavmeshSearchHeight;

	// Reused across calls; allocating a TraceParam per candidate would dominate
	// the cost of the trace itself.
	protected ref TraceParam m_TraceParam;
	protected ref TraceCylinder m_CylinderTrace;
	protected ref TraceBox m_SubjectExclusionTrace;
	protected IEntity m_PathfindingDonor;
	protected VDEP_SpawnSurface m_AvailabilitySurface;

	// Deterministic loaded-world test seam. While active, the first N unique
	// candidates are captured and rejected; later calls continue rejecting those
	// exact positions. A retry therefore succeeds only if it samples new XZs.
	protected bool m_bCapturedCandidateRejectionTestActive;
	protected int m_iCapturedCandidateRejectionTestLimit;
	protected ref array<vector> m_aCapturedCandidateRejectionTestPositions = {};

	// Only the WORLD trace is reusable. Entity and water checks stay live.
	protected static BaseWorld s_TerrainWorld;
	protected static int s_iTerrainFrame;
	protected static ref array<vector> s_aTerrainPositions = {};
	protected static ref array<vector> s_aTerrainNormals = {};

	// Read the contact from the ground check that just failed.
	bool IsFixedGroundFailure(VDEP_EGroundValidationFailure failure)
	{
		if (failure == VDEP_EGroundValidationFailure.WATER || failure == VDEP_EGroundValidationFailure.SLOPE)
			return true;
		IEntity hit;
		if (failure == VDEP_EGroundValidationFailure.SURFACE && m_TraceParam)
			hit = m_TraceParam.TraceEnt;
		if (failure == VDEP_EGroundValidationFailure.BODY_CLEARANCE && m_CylinderTrace && !m_bCapturedCandidateRejectionTestActive)
			hit = m_CylinderTrace.TraceEnt;
		if (!hit) return false;
		for (IEntity entity = hit; entity; entity = entity.GetParent())
		{
			if (ChimeraCharacter.Cast(entity) || Vehicle.Cast(entity)) return false;
			Physics body = entity.GetPhysics();
			if (body && body.IsDynamic()) return false;
		}
		return true;
	}

	static vector GetTerrainNormal(notnull BaseWorld world, vector position)
	{
		if (world.IsEditMode())
			return SCR_TerrainHelper.GetTerrainNormal(position, world);

		int frame = world.GetFrameNumber();
		bool sameFrame = world == s_TerrainWorld && frame == s_iTerrainFrame;
		position[1] = 0;
		if (sameFrame)
		{
			int index = s_aTerrainPositions.Find(position);
			if (index >= 0)
				return s_aTerrainNormals[index];
		}
		if (!sameFrame || s_aTerrainPositions.Count() >= 32)
		{
			s_aTerrainPositions.Clear();
			s_aTerrainNormals.Clear();
			s_TerrainWorld = world;
			s_iTerrainFrame = frame;
		}
		s_aTerrainPositions.Insert(position);
		vector normal = SCR_TerrainHelper.GetTerrainNormal(position, world);
		s_aTerrainNormals.Insert(normal);
		return normal;
	}

	// Profile-aware reporting path used by coordinated requests. If the native
	// cylinder reports an obstruction, a conservative enclosing box is retraced
	// with the relocation subject excluded. This accepts a self-overlap only when
	// no other entity occupies the actor volume; walls, vehicles, corpses, and
	// other bodies still fail BODY_CLEARANCE.
	bool ValidateForActor(
		notnull BaseWorld world,
		vector candidate,
		VDEP_SpawnActorProfile actorProfile,
		IEntity relocationSubject,
		out vector outPosition,
		out VDEP_EGroundValidationFailure outFailure,
		VDEP_SpawnSurface surface = null)
	{
		if (ShouldRejectCapturedCandidateForTests(candidate))
		{
			outPosition = candidate;
			outFailure = VDEP_EGroundValidationFailure.BODY_CLEARANCE;
			return false;
		}

		float radius = m_fCylinderRadius;
		float height = m_fCylinderHeight;
		bool requireNavmesh = m_bRequireNavmesh;
		if (surface)
			return ValidateSurface(world, candidate, actorProfile, relocationSubject,
				surface, outPosition, outFailure);
		if (actorProfile)
		{
			radius = actorProfile.m_fRadius;
			height = actorProfile.m_fHeight;
			if (actorProfile.m_bWaterborne)
			{
				outFailure = VDEP_EGroundValidationFailure.WATER;
				if (!TryGetWaterPosition(world, candidate, outPosition))
					return false;
				outFailure = VDEP_EGroundValidationFailure.BODY_CLEARANCE;
				if (!IsCylinderClear(world, outPosition + Vector(0, height * 0.5, 0), radius, height, TraceFlags.ENTS | TraceFlags.WORLD, 0xffffffff, true))
					return false;
				outFailure = VDEP_EGroundValidationFailure.NONE;
				return true;
			}
			if (actorProfile.m_bAirborne)
			{
				outPosition = candidate;
				outFailure = VDEP_EGroundValidationFailure.NONE;
				if (ChimeraWorldUtils.TryGetWaterSurfaceSimple(world, candidate))
				{
					outFailure = VDEP_EGroundValidationFailure.WATER;
					return false;
				}
				if (candidate[1] <= world.GetSurfaceY(candidate[0], candidate[2])
					|| !IsCylinderClear(world, candidate + Vector(0, height * 0.5, 0), radius, height, TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN))
				{
					outFailure = VDEP_EGroundValidationFailure.BODY_CLEARANCE;
					return false;
				}
				return true;
			}
			requireNavmesh = requireNavmesh
				|| actorProfile.m_bRequireNavmesh;
		}

		return ValidateInternal(
			world,
			candidate,
			radius,
			height,
			requireNavmesh,
			relocationSubject,
			outPosition,
			outFailure,
			actorProfile && actorProfile.m_bCovered
		);
	}

	// Objective checks keep the actual floor/slope/water/standing-volume rules,
	// without treating people and movable cargo as destroyed spawn geometry.
	bool ValidateSurfaceGeometry(BaseWorld world, vector candidate,
		VDEP_SpawnActorProfile profile, VDEP_SpawnSurface surface,
		out vector position, out VDEP_EGroundValidationFailure failure)
	{
		m_AvailabilitySurface = surface;
		bool valid = ValidateSurface(world, candidate, profile, null, surface, position, failure);
		m_AvailabilitySurface = null;
		return valid;
	}

	protected bool IncludeSurfaceGeometry(notnull IEntity entity, vector start = "0 0 0", vector direction = "0 0 0")
	{
		if (!m_AvailabilitySurface) return true;
		for (IEntity ancestor = entity; ancestor; ancestor = ancestor.GetParent())
		{
			if (ChimeraCharacter.Cast(ancestor)) return false;
			Vehicle vehicle = Vehicle.Cast(ancestor);
			if (vehicle) return vehicle == m_AvailabilitySurface.m_Vehicle;
		}
		Physics body = entity.GetPhysics();
		return !body || !body.IsDynamic();
	}

	protected bool ValidateSurface(BaseWorld world, vector candidate,
		VDEP_SpawnActorProfile profile, IEntity subject, VDEP_SpawnSurface surface,
		out vector position, out VDEP_EGroundValidationFailure failure)
	{
		position = candidate;
		failure = VDEP_EGroundValidationFailure.SURFACE;
		if (!surface.ProjectOntoPlane(candidate, position)
			|| (profile && (profile.m_bAirborne || profile.m_bWaterborne)))
			return false;
		// Terrain navmesh cannot establish walkability on a moving vehicle.
		if (m_bRequireNavmesh || (profile && profile.m_bRequireNavmesh))
		{
			failure = VDEP_EGroundValidationFailure.NAVMESH;
			return false;
		}
		float radius = m_fCylinderRadius;
		float height = m_fCylinderHeight;
		if (profile)
		{
			radius = profile.m_fRadius;
			height = profile.m_fHeight;
		}
		if (!m_TraceParam)
			m_TraceParam = new TraceParam();
		m_TraceParam.Flags = TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN;
		// Coarse hull colliders can cross the cabin; use the character's walkable geometry.
		m_TraceParam.LayerMask = EPhysicsLayerDefs.Character;
		m_TraceParam.Start = position + vector.Up * surface.m_fSearchHalfHeight;
		m_TraceParam.End = position - vector.Up * surface.m_fSearchHalfHeight;
		m_TraceParam.Exclude = subject;
		float hit;
		if (m_AvailabilitySurface) hit = world.TraceMove(m_TraceParam, IncludeSurfaceGeometry);
		else hit = world.TraceMove(m_TraceParam, null);
		m_TraceParam.Exclude = null;
		if (hit < 0 || hit >= 1
			|| (surface.m_Vehicle
				&& VDEP_SpawnSurface.FindParentVehicle(m_TraceParam.TraceEnt) != surface.m_Vehicle))
			return false;
		vector normal = m_TraceParam.TraceNorm;
		if (normal[1] < Math.Max(m_fMinTerrainNormalY, 0.01))
		{
			failure = VDEP_EGroundValidationFailure.SLOPE;
			return false;
		}
		position = vector.Lerp(m_TraceParam.Start, m_TraceParam.End, hit);
		if (ChimeraWorldUtils.TryGetWaterSurfaceSimple(world, position))
		{
			failure = VDEP_EGroundValidationFailure.WATER;
			return false;
		}
		// Lift the upright cylinder clear of a tilted deck, then let native
		// character contact settle it. Never exclude the supporting vehicle.
		position[1] = position[1] + 0.05
			+ radius * Math.Sqrt(Math.Max(0, 1 - normal[1] * normal[1])) / normal[1];
		if (!IsCylinderClear(world, position + vector.Up * height * 0.5,
			radius, height, TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN, EPhysicsLayerDefs.Character)
			&& !IsClearWhenExcludingSubject(world, position, radius, height, subject, EPhysicsLayerDefs.Character))
		{
			failure = VDEP_EGroundValidationFailure.BODY_CLEARANCE;
			return false;
		}
		failure = VDEP_EGroundValidationFailure.NONE;
		return true;
	}

	// Probe from the terrain so a pad above a wave still finds its water body.
	static bool TryGetWaterPosition(BaseWorld world, vector candidate, out vector position)
	{
		position = candidate;
		float terrainY = world.GetSurfaceY(candidate[0], candidate[2]);
		vector surface;
		EWaterSurfaceType waterType;
		vector waterTransform[4];
		vector waterExtents;
		if (!ChimeraWorldUtils.TryGetWaterSurface(world, Vector(candidate[0], terrainY, candidate[2]), surface, waterType, waterTransform, waterExtents))
			return false;
		if (waterType == EWaterSurfaceType.WST_OCEAN)
			surface[1] = world.GetOceanHeight(candidate[0], candidate[2]);
		if (surface[1] <= terrainY)
			return false;
		position[1] = surface[1];
		return true;
	}

	void BeginCapturedCandidateRejectionForTests(int captureLimit)
	{
		m_aCapturedCandidateRejectionTestPositions.Clear();
		m_iCapturedCandidateRejectionTestLimit = Math.Max(captureLimit, 0);
		m_bCapturedCandidateRejectionTestActive =
			m_iCapturedCandidateRejectionTestLimit > 0;
	}

	void EndCapturedCandidateRejectionForTests()
	{
		m_bCapturedCandidateRejectionTestActive = false;
		m_iCapturedCandidateRejectionTestLimit = 0;
		m_aCapturedCandidateRejectionTestPositions.Clear();
	}

	protected bool ShouldRejectCapturedCandidateForTests(vector candidate)
	{
		if (!m_bCapturedCandidateRejectionTestActive)
			return false;
		foreach (vector captured :
			m_aCapturedCandidateRejectionTestPositions)
		{
			if (vector.DistanceSqXZ(captured, candidate) <= 0.0001)
				return true;
		}
		if (m_aCapturedCandidateRejectionTestPositions.Count()
			>= m_iCapturedCandidateRejectionTestLimit)
		{
			return false;
		}
		m_aCapturedCandidateRejectionTestPositions.Insert(candidate);
		return true;
	}

	protected bool ValidateInternal(
		notnull BaseWorld world,
		vector candidate,
		float cylinderRadius,
		float cylinderHeight,
		bool requireNavmesh,
		IEntity relocationSubject,
		out vector outPosition,
		out VDEP_EGroundValidationFailure outFailure,
		bool covered = false)
	{
		outPosition = candidate;
		outFailure = VDEP_EGroundValidationFailure.NONE;

		float surfaceY = world.GetSurfaceY(candidate[0], candidate[2]);
		vector probe = Vector(candidate[0], surfaceY, candidate[2]);

		// A covered pad's water test waits for the surface it stands on.
		if (!covered && IsSubmerged(world, probe))
		{
			outFailure = VDEP_EGroundValidationFailure.WATER;
			return false;
		}

		if (!m_TraceParam)
			m_TraceParam = new TraceParam();

		// WORLD is included alongside ENTS so terrain and static geometry both
		// register; without it the trace can pass straight through a building.
		vector offset = vector.Up * m_fTraceHalfHeight;
		// Under cover the search starts at the authored height plus the actor's,
		// so a roof or net above the actor is not taken for what it stands on.
		float above = m_fTraceHalfHeight;
		if (covered)
			above = Math.Clamp(candidate[1] + cylinderHeight - surfaceY, 0.5, m_fTraceHalfHeight);
		float rayLength = above + m_fTraceHalfHeight;

		m_TraceParam.Flags = TraceFlags.ENTS | TraceFlags.OCEAN | TraceFlags.WORLD;
		m_TraceParam.LayerMask = 0xffffffff;
		m_TraceParam.Start = probe + vector.Up * above;
		m_TraceParam.End = probe - offset;

		float coefficient = world.TraceMove(m_TraceParam, null);
		float hitY = m_TraceParam.Start[1] - (coefficient * rayLength);

		if (covered && IsSubmerged(world, Vector(candidate[0], hitY - 0.01, candidate[2])))
		{
			outFailure = VDEP_EGroundValidationFailure.WATER;
			return false;
		}

		// The candidate is standing on top of something: a roof, an upper floor,
		// a bridge, a container, a vehicle. A covered pad may rest on an object
		// at its own height, which it keeps over a gap such as between a ramp's
		// tracks.
		float groundY = surfaceY;
		if (covered)
			groundY = Math.Max(candidate[1] + 0.01, surfaceY);
		if (hitY - groundY > m_fMaxSurfaceDelta)
		{
			outFailure = VDEP_EGroundValidationFailure.SURFACE;
			return false;
		}

		// Sit on whichever surface is higher, with an epsilon so the character
		// does not begin the frame intersecting it. Thin ground-level geometry
		// such as a road or a floor slab resolves through the hit height.
		probe[1] = Math.Max(hitY + 0.01, groundY);

		if (m_fMinTerrainNormalY > 0)
		{
			// A raised object the pad rests on sets the slope.
			vector normal = m_TraceParam.TraceNorm;
			if (hitY - surfaceY <= m_fMaxSurfaceDelta)
				normal = GetTerrainNormal(world, probe);
			if (normal[1] < m_fMinTerrainNormalY)
			{
				outFailure = VDEP_EGroundValidationFailure.SLOPE;
				return false;
			}
		}

		// Bumps up to 0.12 m under a covered pad, such as sandbags, do not block it.
		float lift = 0;
		if (covered)
			lift = 0.12;
		vector cylinderCentre = probe + Vector(0, (cylinderHeight + lift) * 0.5, 0);
		if (!IsCylinderClear(
				world,
				cylinderCentre,
				cylinderRadius,
				cylinderHeight - lift,
				TraceFlags.ENTS | TraceFlags.OCEAN)
			&& !IsClearWhenExcludingSubject(
				world,
				probe,
				cylinderRadius,
				cylinderHeight,
				relocationSubject))
		{
			outFailure = VDEP_EGroundValidationFailure.BODY_CLEARANCE;
			return false;
		}

		if (requireNavmesh
			&& !ResolveOnNavmesh(probe, cylinderRadius, probe))
		{
			outFailure = VDEP_EGroundValidationFailure.NAVMESH;
			return false;
		}

		outPosition = probe;
		return true;
	}

	protected bool IsSubmerged(BaseWorld world, vector point)
	{
		return point[1] <= m_fWaterLevelThreshold
			|| (m_bRejectInlandWater && ChimeraWorldUtils.TryGetWaterSurfaceSimple(world, point));
	}

	protected bool IsClearWhenExcludingSubject(
		notnull BaseWorld world,
		vector groundPosition,
		float radius,
		float height,
		IEntity relocationSubject,
		int layerMask = 0xffffffff)
	{
		if (!relocationSubject || relocationSubject.IsDeleted())
			return false;
		if (!m_SubjectExclusionTrace)
			m_SubjectExclusionTrace = new TraceBox();

		float safeRadius = Math.Max(radius, 0.01);
		float safeHeight = Math.Max(height, 0.01);
		m_SubjectExclusionTrace.Flags =
			TraceFlags.ENTS | TraceFlags.OCEAN;
		m_SubjectExclusionTrace.LayerMask = layerMask;
		m_SubjectExclusionTrace.Start = groundPosition;
		m_SubjectExclusionTrace.End = groundPosition;
		m_SubjectExclusionTrace.Mins = Vector(
			-safeRadius,
			0,
			-safeRadius
		);
		m_SubjectExclusionTrace.Maxs = Vector(
			safeRadius,
			safeHeight,
			safeRadius
		);
		m_SubjectExclusionTrace.Exclude = relocationSubject;
		float traceResult = world.TracePosition(
			m_SubjectExclusionTrace,
			null
		);
		m_SubjectExclusionTrace.Exclude = null;
		return traceResult >= 0;
	}

	// SCR_WorldTools.TraceCylinder was removed in Arma Reforger 1.8. Use the
	// engine's native cylinder trace shape directly while retaining the helper's
	// contract: true means the complete standing volume is unobstructed.
	protected bool IsCylinderClear(
		notnull BaseWorld world,
		vector centre,
		float radius,
		float height,
		TraceFlags flags,
		int layerMask = 0xffffffff,
		bool waterborne = false)
	{
		if (!m_CylinderTrace)
		{
			m_CylinderTrace = new TraceCylinder();
			Math3D.AnglesToMatrix(vector.Zero, m_CylinderTrace.Mat);
		}

		m_CylinderTrace.Flags = flags;
		m_CylinderTrace.LayerMask = layerMask;
		m_CylinderTrace.Start = centre;
		m_CylinderTrace.End = centre;
		m_CylinderTrace.Radius = Math.Max(radius, 0.01);
		m_CylinderTrace.Height = Math.Max(height, 0.01);
		if (m_AvailabilitySurface) return world.TracePosition(m_CylinderTrace, IncludeSurfaceGeometry) >= 0;
		if (waterborne)
			return world.TracePosition(m_CylinderTrace, WaterClearanceTraceCallback) >= 0;
		return world.TracePosition(m_CylinderTrace, null) >= 0;
	}

	// Native inland-water surfaces are traceable entities, unlike the ocean.
	static bool WaterClearanceTraceCallback(IEntity entity)
	{
		return !LakeGeneratorEntity.Cast(entity) && !RiverPartEntity.Cast(entity);
	}

	// Actor-aware occupancy check for a position deliberately held until a later
	// frame. Existing human subjects are excluded from their own relocation test.
	bool IsStillClearForActor(
		notnull BaseWorld world,
		vector position,
		VDEP_SpawnActorProfile actorProfile,
		IEntity relocationSubject)
	{
		float radius = m_fCylinderRadius;
		float height = m_fCylinderHeight;
		if (actorProfile)
		{
			radius = actorProfile.m_fRadius;
			height = actorProfile.m_fHeight;
		}

		vector cylinderCentre = position + Vector(0, height * 0.5, 0);
		return IsCylinderClear(
				world,
				cylinderCentre,
				radius,
				height,
				TraceFlags.ENTS | TraceFlags.OCEAN)
			|| IsClearWhenExcludingSubject(
				world,
				position,
				radius,
				height,
				relocationSubject
			);
	}

	// Snaps a position onto the navmesh.
	//
	// This catches the common enclosure case, a candidate that is geometrically
	// clear but not on walkable surface at all. It does not catch a position that
	// is on navmesh yet sealed off from the rest of the arena, such as the inside
	// of a walled garden; that needs connectivity analysis rather than a point
	// query. See the TODO in the module README.
	protected bool ResolveOnNavmesh(
		vector position,
		float cylinderRadius,
		out vector outPosition)
	{
		AIPathfindingComponent pathfinding = FindPathfindingComponent();
		if (!pathfinding)
		{
			// No agent to borrow a pathfinding component from. Treated as a pass
			// so a mode with no AI is not blocked outright by an unusable check.
			outPosition = position;
			return true;
		}

		vector extents = Vector(
			cylinderRadius * 2,
			m_fNavmeshSearchHeight,
			cylinderRadius * 2
		);
		vector corrected;
		if (!pathfinding.GetClosestPositionOnNavmesh(position, extents, corrected))
			return false;

		outPosition = corrected;
		return true;
	}

	// AIPathfindingComponent lives on AI agents, so the navmesh is only reachable
	// by borrowing the component from a live one. The donor entity is cached so
	// the full agent scan only reruns after that donor is deleted.
	protected AIPathfindingComponent FindPathfindingComponent()
	{
		if (m_PathfindingDonor && !m_PathfindingDonor.IsDeleted())
		{
			AIPathfindingComponent cached = AIPathfindingComponent.Cast(
				m_PathfindingDonor.FindComponent(AIPathfindingComponent)
			);
			if (cached)
				return cached;
		}
		m_PathfindingDonor = null;

		AIWorld aiWorld = GetGame().GetAIWorld();
		if (!aiWorld)
			return null;

		array<AIAgent> agents = {};
		aiWorld.GetAIAgents(agents);

		foreach (AIAgent agent : agents)
		{
			if (!agent)
				continue;

			IEntity controlled = agent.GetControlledEntity();
			if (!controlled)
				continue;

			AIPathfindingComponent pathfinding = AIPathfindingComponent.Cast(controlled.FindComponent(AIPathfindingComponent));
			if (pathfinding)
			{
				m_PathfindingDonor = controlled;
				return pathfinding;
			}
		}

		return null;
	}

}
