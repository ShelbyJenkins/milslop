// One synchronous query context per curtain layout. Every straight edge is
// read from the heightmap at each grid-line and diagonal crossing, which is
// where a triangulated heightfield peaks along a straight line, so the maximum
// is exact without subdividing edges into fixed-distance samples and without
// collision traces, which depend on terrain collision being loaded along a
// loop that can run kilometres from any player.
class RV_CurtainSurfaceHeightResolver
{
	protected static const float RV_BOUNDARY_INSET = 0.01;
	// A crossing family whose start and end values coincide has no lines to
	// cross; this guards the division, not sampling density.
	protected static const float RV_CROSSING_EPSILON = 0.000001;
	// Bound startup work for a route sweeping most of a large map. Its terrain
	// bounds are a conservative fallback for both the top and buried floor.
	protected static const int RV_MAX_TRAVEL_SAMPLES = 8000000;
	protected BaseWorld m_World;
	protected GenericTerrainEntity m_Terrain;
	protected vector m_TerrainMinimum;
	protected vector m_TerrainMaximum;
	protected float m_fCellSizeX;
	protected float m_fCellSizeZ;
	protected int m_iEdgeSampleCount;
	protected float m_WaterQueryCenterY;
	protected float m_WaterQueryHalfHeight;
	protected ref array<float> m_CrossingParameters = {};
	protected ref array<IEntity> m_WaterCandidates = {};

	void RV_CurtainSurfaceHeightResolver(BaseWorld world, vector position)
	{
		m_World = world;
		if (!world)
			return;

		m_Terrain = FindTerrain(world, position);
		if (m_Terrain)
		{
			m_Terrain.GetTerrainBoundBox(m_TerrainMinimum, m_TerrainMaximum);
			// Terrain coordinates are heightmap vertex units with components
			// 0/1 for grid X/Z (Everon: 2 m cells). One vertex step back in
			// world space is the cell size; it is reported, never assumed.
			vector originTC = m_Terrain.WorldToTerrCoord(m_TerrainMinimum);
			vector origin = m_Terrain.TerrToWorldCoord(originTC);
			vector stepX = m_Terrain.TerrToWorldCoord(originTC + Vector(1, 0, 0));
			vector stepZ = m_Terrain.TerrToWorldCoord(originTC + Vector(0, 1, 0));
			m_fCellSizeX = vector.DistanceXZ(origin, stepX);
			m_fCellSizeZ = vector.DistanceXZ(origin, stepZ);
		}

		// Aggregate world bounds cover water entities vertically. They are not
		// the terrain bounds used to clip the terrain query's horizontal span.
		vector worldMinimum, worldMaximum;
		world.GetBoundBox(worldMinimum, worldMaximum);
		m_WaterQueryCenterY = (worldMinimum[1] + worldMaximum[1]) * 0.5;
		m_WaterQueryHalfHeight = (worldMaximum[1] - worldMinimum[1]) * 0.5 + 1;
	}

	static GenericTerrainEntity FindTerrain(BaseWorld world, vector position)
	{
		if (!world || !GetGame())
			return null;
		GenericWorldEntity worldEntity = GetGame().GetWorldEntity();
		if (!worldEntity || worldEntity.GetWorld() != world)
			return null;
		GenericTerrainEntity terrain = worldEntity.GetTerrain(position[0], position[2]);
		if (!terrain)
			terrain = worldEntity.GetTerrain(0, 0);
		return terrain;
	}

	float ResolveMapBottomY()
	{
		if (!m_Terrain)
			return RV_CurtainLayoutResolver.RV_TERRAINLESS_BOTTOM_Y;
		return m_TerrainMinimum[1] - RV_CurtainLayoutResolver.RV_BELOW_MAP_DEPTH;
	}

	float ResolveTravelBottomY(float terrainMinimumY)
	{
		if (!m_Terrain)
			return ResolveMapBottomY();
		return terrainMinimumY - RV_CurtainLayoutResolver.RV_BELOW_ROUTE_TERRAIN_DEPTH;
	}

	// Heightmap reads taken between corners by the most recent ResolveLoop or ResolveTravelStrip.
	int GetEdgeSampleCount()
	{
		return m_iEdgeSampleCount;
	}

	float GetCellSizeX()
	{
		return m_fCellSizeX;
	}

	float GetCellSizeZ()
	{
		return m_fCellSizeZ;
	}

	// A fixed-heading, world-spanning wall sweeps a strip. Every terrain
	// triangle is bounded by its vertices, so inspect the vertices of every
	// cell touched by that strip. This includes peaks and seabed depressions
	// between endpoints and movement updates without simulating the movement.
	// Water covers lakes and rivers; the caller adds the ocean datum.
	bool ResolveTravelStrip(RV_StraightWallTravel travel, float minimumOffset, float maximumOffset,
		out float terrainMinimumY, out float terrainMaximumY, out bool hasWaterSurface, out float waterMaximumY,
		out bool usedTerrainBounds)
	{
		terrainMinimumY = 0;
		terrainMaximumY = 0;
		hasWaterSurface = false;
		waterMaximumY = 0;
		usedTerrainBounds = false;
		m_iEdgeSampleCount = 0;
		if (!m_World || !travel)
			return false;
		vector normal = travel.GetInward();
		float startProjection = vector.Dot(travel.GetStart(), normal);
		float endProjection = vector.Dot(travel.GetDestination(), normal);
		// Signed curtain offsets point opposite the inward normal. Pad world
		// float roundoff in the expanded endpoints of kilometre-long walls.
		float minimum = Math.Min(startProjection, endProjection) - maximumOffset - 0.05;
		float maximum = Math.Max(startProjection, endProjection) - minimumOffset + 0.05;
		float sampleMinimumY, sampleMaximumY;
		ResolveEndpointBounds(travel.GetStart(), terrainMinimumY, terrainMaximumY);
		if (m_Terrain)
		{
			float padding = Math.AbsFloat(normal[0]) * m_fCellSizeX + Math.AbsFloat(normal[2]) * m_fCellSizeZ;
			int lastColumn = Math.Ceil((m_TerrainMaximum[0] - m_TerrainMinimum[0]) / m_fCellSizeX);
			int lastRow = Math.Ceil((m_TerrainMaximum[2] - m_TerrainMinimum[2]) / m_fCellSizeZ);
			int sampleCount;
			int first, last;
			// Count before reading heights, so very broad sweeps don't perform
			// millions of needless reads before choosing the bounded fallback.
			for (int row = 0; row <= lastRow; row++)
			{
				float z = Math.Min(m_TerrainMaximum[2], m_TerrainMinimum[2] + row * m_fCellSizeZ);
				if (ResolveStripRowRange(normal, minimum - padding, maximum + padding,
					z, m_TerrainMinimum[0], m_fCellSizeX, lastColumn, first, last))
					sampleCount += last - first + 1;
				if (sampleCount > RV_MAX_TRAVEL_SAMPLES)
				{
					usedTerrainBounds = true;
					break;
				}
			}
			if (!usedTerrainBounds)
			{
				float minimumX = m_TerrainMinimum[0];
				float maximumX = m_TerrainMaximum[0];
				for (int sampleRow = 0; sampleRow <= lastRow; sampleRow++)
				{
					float sampleZ = Math.Min(m_TerrainMaximum[2], m_TerrainMinimum[2] + sampleRow * m_fCellSizeZ);
					if (!ResolveStripRowRange(normal, minimum - padding, maximum + padding,
						sampleZ, minimumX, m_fCellSizeX, lastColumn, first, last))
						continue;
					m_iEdgeSampleCount += last - first + 1;
					// Millions of vertices: read those strictly inside the terrain
					// directly, as ResolveEndpointBounds would, and leave it the edges.
					bool rowInside = sampleZ > m_TerrainMinimum[2] && sampleZ < m_TerrainMaximum[2];
					for (int column = first; column <= last; column++)
					{
						float x = minimumX + column * m_fCellSizeX;
						if (x > maximumX)
							x = maximumX;
						if (rowInside && x > minimumX && x < maximumX)
						{
							float y = m_World.GetSurfaceY(x, sampleZ);
							if (y < terrainMinimumY)
								terrainMinimumY = y;
							if (y > terrainMaximumY)
								terrainMaximumY = y;
							continue;
						}
						ResolveEndpointBounds(Vector(x, 0, sampleZ), sampleMinimumY, sampleMaximumY);
						terrainMinimumY = Math.Min(terrainMinimumY, sampleMinimumY);
						terrainMaximumY = Math.Max(terrainMaximumY, sampleMaximumY);
					}
				}
			}
			if (usedTerrainBounds)
			{
				terrainMinimumY = Math.Min(terrainMinimumY, m_TerrainMinimum[1]);
				terrainMaximumY = Math.Max(terrainMaximumY, m_TerrainMaximum[1]);
			}
		}
		IncludeStripWater(normal, minimum, maximum, hasWaterSurface, waterMaximumY);
		return true;
	}

	// Inclusive heightmap columns in a strip at one Z row. The caller expands
	// the strip by a whole cell's projected width to include triangle vertices.
	static bool ResolveStripRowRange(vector normal, float minimum, float maximum,
		float z, float originX, float cellSizeX, int lastColumn, out int first, out int last)
	{
		first = 0;
		last = lastColumn;
		float originProjection = normal[0] * originX + normal[2] * z;
		float step = normal[0] * cellSizeX;
		if (Math.AbsFloat(step) < RV_CROSSING_EPSILON)
			return originProjection >= minimum && originProjection <= maximum;
		float a = (minimum - originProjection) / step;
		float b = (maximum - originProjection) / step;
		first = Math.Max(0, Math.Ceil(Math.Min(a, b)));
		last = Math.Min(lastColumn, Math.Floor(Math.Max(a, b)));
		return first <= last;
	}

	protected void IncludeStripWater(vector normal, float minimum, float maximum,
		inout bool found, inout float maximumY)
	{
		vector worldMinimum, worldMaximum;
		m_World.GetBoundBox(worldMinimum, worldMaximum);
		vector tangent = Vector(normal[2], 0, -normal[0]);
		vector centre = (worldMinimum + worldMaximum) * 0.5;
		vector halfSize = (worldMaximum - worldMinimum) * 0.5;
		float tangentCentre = vector.Dot(centre, tangent);
		float tangentRadius = Math.AbsFloat(tangent[0]) * halfSize[0] + Math.AbsFloat(tangent[2]) * halfSize[2] + 1;
		vector transform[4];
		transform[0] = tangent;
		transform[1] = vector.Up;
		transform[2] = normal;
		transform[3] = tangent * tangentCentre + normal * ((minimum + maximum) * 0.5);
		transform[3][1] = m_WaterQueryCenterY;
		float normalRadius = (maximum - minimum) * 0.5;
		m_WaterCandidates.Clear();
		m_World.QueryEntitiesByOBB(Vector(-tangentRadius, -m_WaterQueryHalfHeight, -normalRadius),
			Vector(tangentRadius, m_WaterQueryHalfHeight, normalRadius), transform, AddWater, FilterWater);
		foreach (IEntity candidate : m_WaterCandidates)
		{
			Physics physics = candidate.GetPhysics();
			for (int geometryIndex = 0; geometryIndex < physics.GetNumGeoms(); geometryIndex++)
			{
				if ((physics.GetGeomInteractionLayer(geometryIndex) & EPhysicsLayerDefs.Water) == 0)
					continue;
				vector geomMinimum, geomMaximum;
				physics.GetGeomWorldBounds(geometryIndex, geomMinimum, geomMaximum);
				vector geomCentre = (geomMinimum + geomMaximum) * 0.5;
				vector geomHalfSize = (geomMaximum - geomMinimum) * 0.5;
				float projection = vector.Dot(geomCentre, normal);
				float radius = Math.AbsFloat(normal[0]) * geomHalfSize[0] + Math.AbsFloat(normal[2]) * geomHalfSize[2];
				if (projection + radius < minimum || projection - radius > maximum)
					continue;
				RaiseWaterMaximum(geomMaximum[1], found, maximumY);
			}
		}
	}

	// cornerMaximumY is the corner-only maximum; terrainMaximumY also covers
	// every grid crossing between corners. Their difference is how much terrain
	// between two corners raised the top.
	bool ResolveLoop(notnull array<vector> loop, out float terrainMaximumY, out float cornerMaximumY,
		out bool hasWaterSurface, out float waterMaximumY)
	{
		terrainMaximumY = 0;
		cornerMaximumY = 0;
		hasWaterSurface = false;
		waterMaximumY = 0;
		m_iEdgeSampleCount = 0;
		if (!m_World || loop.Count() < 2)
			return false;

		// One height per corner, reused by both adjacent edges. Only edges that
		// cross the map boundary need extra reads at their clipped endpoints.
		array<float> cornerHeights = {};
		foreach (vector corner : loop)
			cornerHeights.Insert(ResolveEndpointY(corner));
		cornerMaximumY = cornerHeights[0];
		foreach (float cornerHeight : cornerHeights)
			cornerMaximumY = Math.Max(cornerMaximumY, cornerHeight);
		terrainMaximumY = cornerMaximumY;

		// Nominal ocean level is an intentional world-wide clearance floor;
		// this flag means a water datum exists, not that the path is submerged.
		if (m_World.IsOcean())
			RaiseWaterMaximum(m_World.GetOceanBaseHeight(), hasWaterSurface, waterMaximumY);

		int edgeCount = RV_BoundaryCurtainGeometry.CountSpans(loop);
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
		{
			int nextIndex = (edgeIndex + 1) % loop.Count();
			terrainMaximumY = Math.Max(terrainMaximumY, ResolveEdgeTerrainY(loop[edgeIndex], loop[nextIndex],
				cornerHeights[edgeIndex], cornerHeights[nextIndex]));
			IncludeEdgeWater(loop[edgeIndex], loop[nextIndex], hasWaterSurface, waterMaximumY);
		}
		return true;
	}

	// Slab clipping also filters individual water geometries within entities.
	static bool ClipAxis(float start, float delta, float minimum, float maximum,
		inout float entry, inout float leave)
	{
		if (Math.AbsFloat(delta) < 0.000001)
			return start >= minimum && start <= maximum;
		float first = (minimum - start) / delta;
		float second = (maximum - start) / delta;
		entry = Math.Max(entry, Math.Min(first, second));
		leave = Math.Min(leave, Math.Max(first, second));
		return entry <= leave;
	}

	protected float ResolveEndpointY(vector point)
	{
		float minimumY, maximumY;
		ResolveEndpointBounds(point, minimumY, maximumY);
		return maximumY;
	}

	// GetSurfaceY reads terrain, including the ocean floor. Water surfaces only
	// raise the separate top datum; they must never raise the terrain minimum.
	protected void ResolveEndpointBounds(vector point, out float minimumY, out float maximumY)
	{
		bool outsideClosedBounds = point[0] < m_TerrainMinimum[0] || point[0] > m_TerrainMaximum[0]
			|| point[2] < m_TerrainMinimum[2] || point[2] > m_TerrainMaximum[2];
		bool strictlyInside = point[0] > m_TerrainMinimum[0] && point[0] < m_TerrainMaximum[0]
			&& point[2] > m_TerrainMinimum[2] && point[2] < m_TerrainMaximum[2];
		if (!m_Terrain || outsideClosedBounds || strictlyInside)
		{
			minimumY = m_World.GetSurfaceY(point[0], point[2]);
			maximumY = minimumY;
			return;
		}

		// Upper terrain bounds are exclusive for native height reads. Read just
		// inside and conservatively bound the omitted strip's height change by
		// the full terrain height range per grid cell. Never use TryGetHeightTC
		// at that boundary: the native API can crash there.
		vector inside = point;
		inside[0] = Math.Clamp(inside[0], m_TerrainMinimum[0] + RV_BOUNDARY_INSET,
			m_TerrainMaximum[0] - RV_BOUNDARY_INSET);
		inside[2] = Math.Clamp(inside[2], m_TerrainMinimum[2] + RV_BOUNDARY_INSET,
			m_TerrainMaximum[2] - RV_BOUNDARY_INSET);
		vector originalTC = m_Terrain.WorldToTerrCoord(point);
		vector insideTC = m_Terrain.WorldToTerrCoord(inside);
		// Terrain coordinates use components 0/1 for grid X/Z, not world 0/2.
		float cellDistance = Math.AbsFloat(originalTC[0] - insideTC[0])
			+ Math.AbsFloat(originalTC[1] - insideTC[1]);
		float allowance = (m_TerrainMaximum[1] - m_TerrainMinimum[1]) * cellDistance + 0.001;
		float height = m_World.GetSurfaceY(inside[0], inside[2]);
		minimumY = Math.Max(m_TerrainMinimum[1], height - allowance);
		maximumY = Math.Min(m_TerrainMaximum[1], height + allowance);
	}

	protected float ResolveEdgeTerrainY(vector a, vector b, float heightA, float heightB)
	{
		if (!m_Terrain)
			return Math.Max(heightA, heightB);

		float entry = 0;
		float leave = 1;
		vector delta = b - a;
		if (!ClipAxis(a[0], delta[0], m_TerrainMinimum[0], m_TerrainMaximum[0], entry, leave)
			|| !ClipAxis(a[2], delta[2], m_TerrainMinimum[2], m_TerrainMaximum[2], entry, leave))
		{
			return Math.Max(heightA, heightB);
		}

		// Clip only the query, never the wall. Clamp interpolation roundoff at
		// map boundaries before choosing an endpoint height.
		vector start = a + delta * entry;
		vector end = a + delta * leave;
		start[0] = Math.Clamp(start[0], m_TerrainMinimum[0], m_TerrainMaximum[0]);
		start[2] = Math.Clamp(start[2], m_TerrainMinimum[2], m_TerrainMaximum[2]);
		end[0] = Math.Clamp(end[0], m_TerrainMinimum[0], m_TerrainMaximum[0]);
		end[2] = Math.Clamp(end[2], m_TerrainMinimum[2], m_TerrainMaximum[2]);
		if (entry > 0)
			heightA = ResolveEndpointY(start);
		if (leave < 1)
			heightB = ResolveEndpointY(end);
		float maximumY = Math.Max(heightA, heightB);
		if (vector.DistanceXZ(start, end) <= 0.001)
			return maximumY;

		// Terrain coordinates are affine in world XZ, so a grid line is crossed
		// where its coordinate interpolates to an integer along the edge.
		vector startTC = m_Terrain.WorldToTerrCoord(start);
		vector endTC = m_Terrain.WorldToTerrCoord(end);
		CollectGridCrossings(startTC[0], startTC[1], endTC[0], endTC[1], m_CrossingParameters);
		vector span = end - start;
		foreach (float parameter : m_CrossingParameters)
		{
			vector sample = start + span * parameter;
			maximumY = Math.Max(maximumY, ResolveEndpointY(sample));
		}
		m_iEdgeSampleCount += m_CrossingParameters.Count();
		return maximumY;
	}

	// Parameters strictly inside (0, 1) at which a segment given in heightmap
	// vertex units crosses a grid line of either axis or a cell diagonal of
	// either orientation. Both diagonal families are included because the
	// engine's triangulation direction is not exposed; the extra family only
	// adds reads that sit inside a triangle.
	static void CollectGridCrossings(
		float startX, float startZ, float endX, float endZ,
		notnull array<float> outParameters)
	{
		outParameters.Clear();
		CollectFamilyCrossings(startX, endX, outParameters);
		CollectFamilyCrossings(startZ, endZ, outParameters);
		CollectFamilyCrossings(startX + startZ, endX + endZ, outParameters);
		CollectFamilyCrossings(startX - startZ, endX - endZ, outParameters);
	}

	protected static void CollectFamilyCrossings(
		float startValue, float endValue, notnull array<float> outParameters)
	{
		float span = endValue - startValue;
		if (Math.AbsFloat(span) < RV_CROSSING_EPSILON)
			return;
		int firstLine = Math.Ceil(Math.Min(startValue, endValue));
		int lastLine = Math.Floor(Math.Max(startValue, endValue));
		for (int line = firstLine; line <= lastLine; line++)
		{
			float parameter = (line - startValue) / span;
			if (parameter <= 0 || parameter >= 1)
				continue;
			outParameters.Insert(parameter);
		}
	}

	protected bool FilterWater(IEntity entity)
	{
		// A Water bit alone is not water identity: ordinary scripted blockers
		// can belong to every layer, including our previous outer-wall body.
		// Use the native lake/river owners before inspecting their water geoms.
		if (!LakeGeneratorEntity.Cast(entity) && !RiverPartEntity.Cast(entity))
			return false;
		Physics physics = entity.GetPhysics();
		return physics && (physics.GetInteractionLayer() & EPhysicsLayerDefs.Water) != 0;
	}

	protected bool AddWater(IEntity entity)
	{
		m_WaterCandidates.Insert(entity);
		return true;
	}

	protected void IncludeEdgeWater(vector a, vector b, inout bool found, inout float maximumY)
	{
		m_WaterCandidates.Clear();
		a[1] = m_WaterQueryCenterY;
		b[1] = m_WaterQueryCenterY;
		m_World.QueryEntitiesByBeveledLine(a, b,
			Vector(-0.001, -m_WaterQueryHalfHeight, -0.001),
			Vector(0.001, m_WaterQueryHalfHeight, 0.001), AddWater, FilterWater);
		foreach (IEntity candidate : m_WaterCandidates)
		{
			Physics physics = candidate.GetPhysics();
			for (int geometryIndex = 0; geometryIndex < physics.GetNumGeoms(); geometryIndex++)
			{
				if ((physics.GetGeomInteractionLayer(geometryIndex) & EPhysicsLayerDefs.Water) == 0)
					continue;
				vector minimum, maximum;
				physics.GetGeomWorldBounds(geometryIndex, minimum, maximum);
				float entry = 0;
				float leave = 1;
				vector delta = b - a;
				if (!ClipAxis(a[0], delta[0], minimum[0], maximum[0], entry, leave)
					|| !ClipAxis(a[2], delta[2], minimum[2], maximum[2], entry, leave))
				{
					continue;
				}
				// Bounds can overestimate an irregular lake or sloping river's
				// local surface. Extra clearance satisfies the minimum-height rule.
				RaiseWaterMaximum(maximum[1], found, maximumY);
			}
		}
	}

	static void RaiseWaterMaximum(float y, inout bool found, inout float maximumY)
	{
		if (found)
			maximumY = Math.Max(maximumY, y);
		else
			maximumY = y;
		found = true;
	}

	// The highest terrain, or nominal ocean surface where the terrain lies
	// beneath it, under a loop: read at every corner and at most every step
	// metres along each edge. An independent cross-check of the layout's
	// grid-crossing search, not its replacement.
	static float MeasureHighestSurfaceAlongLoop(BaseWorld world, notnull array<vector> loop, float step, out int reads)
	{
		reads = 0;
		if (!world || loop.IsEmpty())
			return 0;

		bool hasOcean = world.IsOcean();
		float oceanY = 0;
		if (hasOcean)
			oceanY = world.GetOceanBaseHeight();
		float highest = 0;
		int count = loop.Count();
		for (int edge = 0; edge < count; edge++)
		{
			vector start = loop[edge];
			vector span = loop[(edge + 1) % count] - start;
			int steps = 1;
			if (step > 0)
				steps = Math.Max(1, Math.Ceil(vector.DistanceXZ(vector.Zero, span) / step));
			for (int sample = 0; sample < steps; sample++)
			{
				vector point = start + span * (sample / (steps * 1.0));
				float surfaceY = world.GetSurfaceY(point[0], point[2]);
				if (hasOcean)
					surfaceY = Math.Max(surfaceY, oceanY);
				if (reads == 0 || surfaceY > highest)
					highest = surfaceY;
				reads++;
			}
		}
		return highest;
	}
}
