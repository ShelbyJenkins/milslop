// Spawn placement and roaming permission are separate contracts. Every funnel
// starts at one fixed distance outside the inner wall. A roaming toggle may
// allow it into the play area later; it never changes spawn placement. No
// funnel roams past the outer wall at Outer Bounds in either mode.
class RV_TornadoContainment
{
	protected static const int RV_PROJECTION_ITERATIONS = 12;
	protected static const float RV_PROJECTION_EPSILON = 0.05;
	protected static const int RV_SEGMENT_SAMPLES = 8;
	protected static const int RV_CANDIDATE_ATTEMPTS = 24;
	protected static const int RV_FORWARD_BIASED_ATTEMPTS = 16;
	protected static const float RV_FORWARD_BIAS_RADIANS = 1.3;
	protected static const float RV_OCEAN_CLEARANCE = 0.5;

	protected ref RV_ZoneShape m_Shape;
	protected bool m_bAllowIntoPlayArea;
	protected float m_fMinimumSignedDistance;
	protected float m_fMaximumSignedDistance;
	// An open boundary's single straight edge, which bounds spawn placement.
	protected vector m_vOpenEdgeStart;
	protected vector m_vOpenEdgeTangent;
	protected float m_fOpenEdgeLength;

	static RV_TornadoContainment Create(RV_ZoneShape shape, bool allowIntoPlayArea, float innerWallSignedDistance,
		float outerWallSignedDistance, float wallClearance)
	{
		if (!shape || !shape.IsValid())
			return null;
		RV_TornadoContainment result = new RV_TornadoContainment();
		result.m_Shape = shape;
		result.m_bAllowIntoPlayArea = allowIntoPlayArea;
		// Never spawn inside the logical play area, even when the inner
		// presentation wall is offset into it.
		result.m_fMinimumSignedDistance = Math.Max(0, innerWallSignedDistance) + Math.Max(0, wallClearance);
		// A spawn line on or past the outer wall leaves nowhere to spawn.
		result.m_fMaximumSignedDistance = outerWallSignedDistance;
		if (result.m_fMinimumSignedDistance >= result.m_fMaximumSignedDistance)
			return null;
		if (shape.HasOpenBoundary())
		{
			array<vector> edges = {};
			shape.GetStraightBoundarySegments(edges);
			vector tangent = edges[1] - edges[0];
			result.m_vOpenEdgeStart = edges[0];
			result.m_fOpenEdgeLength = tangent.Length();
			tangent.Normalize();
			result.m_vOpenEdgeTangent = tangent;
		}
		return result;
	}

	bool IsValid() { return m_Shape && m_Shape.IsValid(); }
	RV_ZoneShape GetShape() { return m_Shape; }
	bool HasMinimum() { return !m_bAllowIntoPlayArea; }
	float GetMinimumSignedDistance() { return m_fMinimumSignedDistance; }
	float GetMaximumSignedDistance() { return m_fMaximumSignedDistance; }

	bool Contains(vector position)
	{
		float signedDistance;
		if (!TrySignedDistance(position, signedDistance))
			return false;

		return IsSignedDistanceInside(signedDistance);
	}

	bool IsSignedDistanceInside(float signedDistance)
	{
		if (signedDistance > m_fMaximumSignedDistance + RV_PROJECTION_EPSILON)
			return false;
		return m_bAllowIntoPlayArea || signedDistance >= m_fMinimumSignedDistance - RV_PROJECTION_EPSILON;
	}

	float MeasureExcess(vector position)
	{
		float distance;
		if (!TrySignedDistance(position, distance))
			return 0;
		if (distance > m_fMaximumSignedDistance)
			return distance - m_fMaximumSignedDistance;
		if (m_bAllowIntoPlayArea)
			return 0;
		return Math.Max(m_fMinimumSignedDistance - distance, 0);
	}

	bool TrySignedDistance(vector position, out float signedDistance)
	{
		signedDistance = float.MAX;
		if (!IsValid())
			return false;

		signedDistance = m_Shape.SignedDistance(position);
		return signedDistance != float.MAX;
	}

	// On a closed arena, two exterior points can form a chord through the
	// play area. Check the leg as well as its destination.
	bool ContainsSegment(World world, vector from, vector to, float groundOffset)
	{
		if (!IsValid())
			return false;

		for (int index = 1; index < RV_SEGMENT_SAMPLES; index++)
		{
			float fraction = index / (RV_SEGMENT_SAMPLES * 1.0);
			vector sample = vector.Lerp(from, to, fraction);
			if (world)
				sample[1] = world.GetSurfaceY(sample[0], sample[2]) + groundOffset;

			if (!Contains(sample))
				return false;
		}

		return true;
	}

	// Recovers to the outer wall, or to the inner limit when entry is disabled.
	bool TryProjectInside(vector position, out vector projected)
	{
		projected = position;
		float distance;
		if (!TrySignedDistance(position, distance))
			return false;
		if (IsSignedDistanceInside(distance))
			return true;
		float target = m_fMinimumSignedDistance;
		if (distance > m_fMaximumSignedDistance)
			target = m_fMaximumSignedDistance;
		return ProjectToDistance(position, target, projected);
	}

	protected bool ProjectToDistance(vector position, float target, out vector projected)
	{
		projected = position;
		for (int iteration = 0; iteration < RV_PROJECTION_ITERATIONS; iteration++)
		{
			float distance = m_Shape.SignedDistance(projected);
			if (distance == float.MAX)
				return false;
			if (Math.AbsFloat(distance - target) <= RV_PROJECTION_EPSILON)
				return distance >= 0;
			vector inward;
			if (!m_Shape.GetBoundaryInwardNormal(projected, inward))
				return false;
			projected += inward * (distance - target);
		}
		return false;
	}

	// This is used only for initial placement, regardless of the roam toggle.
	protected bool TryPlaceAtWall(World world, float groundOffset, vector candidate, out vector placed)
	{
		if (!ProjectToDistance(candidate, m_fMinimumSignedDistance, placed))
			return false;
		if (m_Shape.HasOpenBoundary())
		{
			float along = vector.Dot(placed - m_vOpenEdgeStart, m_vOpenEdgeTangent);
			placed += m_vOpenEdgeTangent * (Math.Clamp(along, 0, m_fOpenEdgeLength) - along);
		}
		if (world)
			placed[1] = world.GetSurfaceY(placed[0], placed[2]) + groundOffset;
		float finalDistance = m_Shape.SignedDistance(placed);
		return finalDistance >= 0
			&& Math.AbsFloat(finalDistance - m_fMinimumSignedDistance) <= RV_PROJECTION_EPSILON;
	}

	// Initial placement always projects to the unsafe side of the wall. A
	// positive witness radius requires a nearby live player; zero allows
	// any point along the wall. Roaming permission never changes this.
	bool TryFindPosition(World world, float groundOffset, float minimumSeparation, array<vector> occupied,
		array<vector> witnesses, float witnessRadius, out vector position)
	{
		position = vector.Zero;
		if (!IsValid())
			return false;

		int witnessCount;
		if (witnesses)
			witnessCount = witnesses.Count();

		bool requireWitness = witnessRadius > 0;
		if (requireWitness && witnessCount == 0)
			return false;

		vector centre = m_Shape.GetCentre();
		float radius = Math.Max(m_Shape.GetBoundingRadius() + m_fMinimumSignedDistance, 1);
		bool hasOceanFallback;
		vector oceanFallback;
		for (int attempt = 0; attempt < RV_CANDIDATE_ATTEMPTS; attempt++)
		{
			// Drawing from the whole arena and then discarding everything far
			// from a player wastes the sweep: in a 2 km veil holding one player
			// a 500 m disc is a few percent of the area, so most of the budget
			// would go on candidates that cannot be accepted. Drawing around a
			// player instead keeps the hit rate the same whatever the arena
			// measures. The range check below still decides: projecting a
			// candidate onto the wall can push it back out of range.
			vector origin = centre;
			float reach = radius;
			if (requireWitness)
			{
				origin = witnesses[Math.RandomInt(0, witnessCount)];
				reach = witnessRadius;
			}

			float angle = Math.RandomFloat(0, Math.PI2);
			float distance = Math.Sqrt(Math.RandomFloat(0, 1)) * reach;
			vector candidate = origin;
			candidate[0] = origin[0] + Math.Cos(angle) * distance;
			candidate[2] = origin[2] + Math.Sin(angle) * distance;
			vector placed;
			if (!TryPlaceAtWall(world, groundOffset, candidate, placed))
				continue;

			candidate = placed;
			if (!IsSeparated(candidate, minimumSeparation, occupied))
				continue;

			if (!IsWitnessed(candidate, witnessRadius, witnesses))
				continue;

			if (IsSubmerged(world, candidate))
			{
				if (!hasOceanFallback)
				{
					hasOceanFallback = true;
					oceanFallback = candidate;
				}
				continue;
			}

			position = candidate;
			return true;
		}

		if (!hasOceanFallback)
			return false;

		// A wall entirely over water may still spawn tornadoes.
		position = oceanFallback;
		return true;
	}

	// The next roam waypoint: a short leg from the current position whose whole
	// straight path stays outside the play area, preferring to continue the current
	// heading so a tornado tracks around the veil instead of oscillating.
	bool TryFindRoamDestination(World world, vector from, vector travelDirection, float roamStep, float groundOffset,
		out vector destination)
	{
		destination = from;
		if (!IsValid())
			return false;

		float step = Math.Max(roamStep, 1);
		float minimumStep = step * 0.35;
		bool hasHeading = travelDirection.LengthSq() > 0.0001;
		float heading;
		if (hasHeading)
			heading = Math.Atan2(travelDirection[2], travelDirection[0]);

		bool hasOceanFallback;
		vector oceanFallback;
		for (int attempt = 0; attempt < RV_CANDIDATE_ATTEMPTS; attempt++)
		{
			float angle;
			if (hasHeading && attempt < RV_FORWARD_BIASED_ATTEMPTS)
				angle = heading + Math.RandomFloat(-RV_FORWARD_BIAS_RADIANS, RV_FORWARD_BIAS_RADIANS);
			else
				angle = Math.RandomFloat(0, Math.PI2);

			float distance = Math.RandomFloat(minimumStep, step);
			vector candidate = from;
			candidate[0] = from[0] + Math.Cos(angle) * distance;
			candidate[2] = from[2] + Math.Sin(angle) * distance;
			vector placed;
			if (!TryPlaceForRoam(world, groundOffset, candidate, placed))
				continue;

			candidate = placed;
			if (!ContainsSegment(world, from, candidate, groundOffset))
				continue;

			if (IsSubmerged(world, candidate))
			{
				if (!hasOceanFallback)
				{
					hasOceanFallback = true;
					oceanFallback = candidate;
				}
				continue;
			}

			destination = candidate;
			return true;
		}

		if (!hasOceanFallback)
			return false;

		destination = oceanFallback;
		return true;
	}

	// Snaps a horizontal candidate to the terrain and onto the wall. The
	// terrain read comes first because a terrain-relative shape answers a
	// different vertical question at an arbitrary height.
	protected bool TryPlaceForRoam(World world, float groundOffset, vector candidate, out vector placed)
	{
		placed = candidate;
		if (world)
			placed[1] = world.GetSurfaceY(placed[0], placed[2]) + groundOffset;

		vector projected;
		if (!TryProjectInside(placed, projected))
			return false;

		placed = projected;
		if (world)
			placed[1] = world.GetSurfaceY(placed[0], placed[2]) + groundOffset;

		// The terrain re-read can move the sample out of a vertical band, so
		// the final position is confirmed rather than assumed.
		return Contains(placed);
	}

	protected bool IsSeparated(vector candidate, float minimumSeparation, array<vector> occupied)
	{
		if (minimumSeparation <= 0 || !occupied)
			return true;

		foreach (vector other : occupied)
		{
			if (vector.DistanceXZ(other, candidate) < minimumSeparation)
				return false;
		}

		return true;
	}

	// Horizontal distance only. A tornado that spawns on a ridge above a
	// player is as visible as one on the same contour, and height difference
	// inside a veil is small next to the radius this gates on.
	protected bool IsWitnessed(vector candidate, float witnessRadius, array<vector> witnesses)
	{
		if (witnessRadius <= 0)
			return true;
		if (!witnesses)
			return false;

		foreach (vector witness : witnesses)
		{
			if (vector.DistanceXZ(witness, candidate) <= witnessRadius)
				return true;
		}

		return false;
	}

	protected bool IsSubmerged(World world, vector position)
	{
		if (!world || !world.IsOcean())
			return false;

		float terrainY = world.GetSurfaceY(position[0], position[2]);
		return terrainY <= world.GetOceanHeight(position[0], position[2]) + RV_OCEAN_CLEARANCE;
	}
}
