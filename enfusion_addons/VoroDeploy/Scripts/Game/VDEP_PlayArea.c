// Bounded regions within which VoroDeploy is permitted to place a spawn.
//
// A play area supplies the coherent horizontal boundary used by the bounded
// service pipeline. Candidate generation is bounded by configuration and
// participant count rather than by the area's physical size.
//
// Subclasses must override every method. The base class returns degenerate
// values rather than asserting so a half-configured prefab fails visibly at
// query time instead of at load.

[BaseContainerProps(category: "VoroDeploy")]
class VDEP_PlayArea
{
	// Latches any live state this area derives from, for the duration of one
	// query.
	//
	// The solver reads the area many times per query: GetCentre, then boundary
	// samples, then Contains and DistanceToEdge once per candidate. If those
	// reads disagree because the area moved between them, the returned discs
	// satisfy no single consistent area and the geometric guarantee is void.
	//
	// Static areas ignore this. Areas that follow an entity or a clock must
	// snapshot into member fields here and answer from the snapshot until the
	// next call. Every query in VDEP_SpawnGeometryComponent begins with one.
	void BeginQuery()
	{
	}

	// Monotonic counter identifying the current snapshot.
	//
	// A caller that holds a position across frames compares this against the
	// value at the time of the query; a change means the position may no longer
	// be inside the area. Static areas never change it.
	int GetSnapshotSerial()
	{
		return 0;
	}

	// Serial for the state latched by the most recent BeginQuery call. Most
	// areas use the same value as GetSnapshotSerial. Provider-backed adapters
	// override this so an in-progress retained query never re-polls public state.
	int GetQuerySnapshotSerial()
	{
		return GetSnapshotSerial();
	}

	// True when the point lies inside the region, ignoring altitude.
	bool Contains(vector position)
	{
		return false;
	}

	// Shortest horizontal distance from the point to the boundary. Only defined
	// for points inside the region; callers must gate on Contains first.
	float DistanceToEdge(vector position)
	{
		return 0;
	}

	vector GetCentre()
	{
		return vector.Zero;
	}

	// Radius of a circle centred on GetCentre that fully encloses the region.
	// Used to size world queries for threat gathering.
	float GetBoundingRadius()
	{
		return 0;
	}

	// Optional oriented enclosing rectangle, read from the current snapshot.
	// This is a sampling hint, never a containment or capacity guarantee.
	// Custom/provider areas can keep the default and use ordinary sampling.
	bool GetSamplingBounds(out vector centre, out vector axisX, out vector halfExtents)
	{
		return false;
	}

	// Point for one sample pair in [0, 1). The default covers the enclosing
	// circle evenly and leaves rejection to Contains.
	vector GetSamplePoint(float u, float v)
	{
		vector centre = GetCentre();
		float radius = GetBoundingRadius() * Math.Sqrt(u);
		float angle = v * Math.PI * 2;
		return Vector(
			centre[0] + Math.Cos(angle) * radius,
			centre[1],
			centre[2] + Math.Sin(angle) * radius
		);
	}

	// Evenly spaced points along the boundary.
	//
	// The exact largest-empty-circle solution requires intersecting Voronoi
	// edges with the boundary, which is shape specific and fiddly. Sampling the
	// boundary instead is shape agnostic and costs one candidate per sample.
	// It is an approximation, and the only one in the solver.
	void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
	}

	// Guaranteed logical-region witnesses supplied to structured placement.
	// Composite areas override this so every disconnected child contributes.
	void GetInteriorSeeds(notnull array<vector> outSeeds)
	{
		vector seed;
		if (FindNearestInterior(GetCentre(), 0, seed))
			outSeeds.Insert(seed);
	}

	// Finds a point whose horizontal actor cylinder can remain at least
	// edgeClearance inside the area.  GetCentre is only an enclosing-bound centre
	// and is not assumed to be legal (notably for clipped/composite areas).
	bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		interior = vector.Zero;
		float clearance = Math.Max(edgeClearance, 0);
		if (Contains(position)
			&& DistanceToEdge(position) + 0.001 >= clearance)
		{
			interior = position;
			return true;
		}

		// Compatibility fallback for custom areas that predate this contract.
		// Every witness is checked through the area's own predicates, so a bounding
		// centre is never accepted merely because it was returned by GetCentre.
		vector centre = GetCentre();
		if (Contains(centre)
			&& DistanceToEdge(centre) + 0.001 >= clearance)
		{
			interior = centre;
			return true;
		}

		array<vector> boundary = {};
		GetBoundarySamples(24, boundary);
		foreach (vector sample : boundary)
		{
			for (int step = 1; step <= 8; step++)
			{
				float fraction = step / 8.0;
				vector candidate = sample + (centre - sample) * fraction;
				if (Contains(candidate)
					&& DistanceToEdge(candidate) + 0.001 >= clearance)
				{
					interior = candidate;
					return true;
				}
			}
		}

		return false;
	}

	bool IsValid()
	{
		return false;
	}

	// External providers may represent a scenario's authoritative overall area
	// and must not be reused as a team/no-spawn child. Composite areas propagate
	// this capability without depending on the provider's addon.
	bool IsOverallAreaProviderOnly()
	{
		return false;
	}

	// True only for areas whose authored descriptor can be valid before its
	// world-backed source entity has materialized. Callers may defer rather than
	// permanently reject that transient state.
	bool CanResolveAtRuntime()
	{
		return false;
	}

	// Short description for diagnostics.
	string GetDebugName()
	{
		return "VDEP_PlayArea(unconfigured)";
	}
}

// Query-local inset over an already authored overall play area. Authoring
// shapes may cross the overall-area border; this wrapper is the one place
// that turns the configured spawn-origin buffer into effective geometry. The
// ordinary actor-profile edge clearance is then applied to this inset area, so
// callers configure only the *additional* inset needed to reach the requested
// overall clearance.
class VDEP_PlayAreaInset : VDEP_PlayArea
{
	protected ref VDEP_PlayArea m_Source;
	protected float m_fInset;
	protected vector m_vQueryCentre;
	protected bool m_bQueryValid;
	// The source's enclosing circle, latched with its snapshot. BeginQuery may
	// move m_vQueryCentre to an interior point, and the source radius does not
	// enclose the area from there.
	protected vector m_vSourceCentre;
	protected float m_fSourceRadius;

	void Configure(VDEP_PlayArea source, float inset)
	{
		m_Source = source;
		m_fInset = Math.Max(inset, 0);
		m_vQueryCentre = vector.Zero;
		m_bQueryValid = false;
		m_vSourceCentre = vector.Zero;
		m_fSourceRadius = 0;
	}

	override void BeginQuery()
	{
		m_vQueryCentre = vector.Zero;
		m_bQueryValid = false;
		m_vSourceCentre = vector.Zero;
		m_fSourceRadius = 0;
		if (!m_Source)
			return;

		m_Source.BeginQuery();
		if (!m_Source.IsValid())
			return;

		m_vSourceCentre = m_Source.GetCentre();
		m_fSourceRadius = m_Source.GetBoundingRadius();
		m_vQueryCentre = m_vSourceCentre;
		if (m_Source.Contains(m_vQueryCentre)
			&& m_Source.DistanceToEdge(m_vQueryCentre) + 0.001 >= m_fInset)
		{
			m_bQueryValid = true;
			return;
		}

		vector interior;
		if (!m_Source.FindNearestInterior(
			m_vQueryCentre,
			m_fInset,
			interior))
		{
			return;
		}

		m_vQueryCentre = interior;
		m_bQueryValid = m_Source.Contains(interior)
			&& m_Source.DistanceToEdge(interior) + 0.001 >= m_fInset;
	}

	override int GetSnapshotSerial()
	{
		if (!m_Source)
			return 0;
		return m_Source.GetSnapshotSerial();
	}

	override int GetQuerySnapshotSerial()
	{
		if (!m_Source)
			return 0;
		return m_Source.GetQuerySnapshotSerial();
	}

	override bool Contains(vector position)
	{
		return m_Source
			&& m_Source.Contains(position)
			&& m_Source.DistanceToEdge(position) + 0.001 >= m_fInset;
	}

	override float DistanceToEdge(vector position)
	{
		if (!Contains(position))
			return 0;
		return Math.Max(m_Source.DistanceToEdge(position) - m_fInset, 0);
	}

	override vector GetCentre()
	{
		return m_vSourceCentre;
	}

	// Retain the source's conservative enclosing circle. Subtracting the inset
	// from an arbitrary polygon's radial bound is not generally conservative.
	override float GetBoundingRadius()
	{
		return m_fSourceRadius;
	}

	override bool GetSamplingBounds(out vector centre, out vector axisX, out vector halfExtents)
	{
		// Keep the conservative source bound; actual inset checks still apply.
		return m_Source && m_Source.GetSamplingBounds(centre, axisX, halfExtents);
	}

	override vector GetSamplePoint(float u, float v)
	{
		if (!m_Source)
			return super.GetSamplePoint(u, v);
		return m_Source.GetSamplePoint(u, v);
	}

	override void GetBoundarySamples(
		int count,
		notnull array<vector> outSamples)
	{
		if (!m_Source || count < 1)
			return;

		array<vector> sourceSamples = {};
		m_Source.GetBoundarySamples(count, sourceSamples);
		foreach (vector sourceSample : sourceSamples)
		{
			vector insetSample;
			if (m_Source.FindNearestInterior(
				sourceSample,
				m_fInset,
				insetSample))
			{
				outSamples.Insert(insetSample);
			}
		}
	}

	override void GetInteriorSeeds(notnull array<vector> outSeeds)
	{
		if (!m_Source)
			return;

		array<vector> sourceSeeds = {};
		m_Source.GetInteriorSeeds(sourceSeeds);
		foreach (vector sourceSeed : sourceSeeds)
		{
			vector insetSeed;
			if (m_Source.FindNearestInterior(
				sourceSeed,
				m_fInset,
				insetSeed))
			{
				outSeeds.Insert(insetSeed);
			}
		}
	}

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		return m_Source
			&& m_Source.FindNearestInterior(
				position,
				m_fInset + Math.Max(edgeClearance, 0),
				interior)
			&& Contains(interior)
			&& DistanceToEdge(interior) + 0.001 >= edgeClearance;
	}

	override bool IsValid()
	{
		return m_Source && m_Source.IsValid() && m_bQueryValid;
	}

	override bool IsOverallAreaProviderOnly()
	{
		return m_Source && m_Source.IsOverallAreaProviderOnly();
	}

	override bool CanResolveAtRuntime()
	{
		return m_Source && m_Source.CanResolveAtRuntime();
	}

	override string GetDebugName()
	{
		string sourceName = "null";
		if (m_Source)
			sourceName = m_Source.GetDebugName();
		return string.Format(
			"VDEP_PlayAreaInset(source=%1 inset=%2)",
			sourceName,
			m_fInset
		);
	}
}

// Circular play area. The natural choice for an arena built around a single
// landmark, and the cheapest to test against.
[BaseContainerProps(category: "VoroDeploy")]
class VDEP_PlayAreaCircle : VDEP_PlayArea
{
	[Attribute("0 0 0", UIWidgets.EditBox, "World-space centre of the play area. Only the X and Z components are used.", category: "VoroDeploy")]
	protected vector m_vCentre;

	[Attribute("200", UIWidgets.EditBox, "Play area radius in metres.", "1 100000 1", category: "VoroDeploy")]
	protected float m_fRadius;

	protected int m_iSnapshotSerial;

	// Drives a moving or closing zone. The consuming game mode owns the motion;
	// VoroDeploy only ever reads the current values, and only between queries.
	void SetCentre(vector centre)
	{
		if (centre == m_vCentre)
			return;

		m_vCentre = centre;
		m_iSnapshotSerial++;
	}

	void SetRadius(float radius)
	{
		if (radius == m_fRadius)
			return;

		m_fRadius = radius;
		m_iSnapshotSerial++;
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	override bool Contains(vector position)
	{
		return vector.DistanceSqXZ(position, m_vCentre) <= m_fRadius * m_fRadius;
	}

	override float DistanceToEdge(vector position)
	{
		float distance = Math.Sqrt(vector.DistanceSqXZ(position, m_vCentre));
		return m_fRadius - distance;
	}

	override vector GetCentre()
	{
		return m_vCentre;
	}

	override float GetBoundingRadius()
	{
		return m_fRadius;
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (count < 1)
			return;

		float step = (Math.PI * 2) / count;
		for (int i = 0; i < count; i++)
		{
			float angle = step * i;
			outSamples.Insert(Vector(
				m_vCentre[0] + Math.Cos(angle) * m_fRadius,
				m_vCentre[1],
				m_vCentre[2] + Math.Sin(angle) * m_fRadius
			));
		}
	}

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		interior = position;
		float usableRadius = m_fRadius - Math.Max(edgeClearance, 0);
		if (usableRadius < 0)
			return false;

		vector offset = position - m_vCentre;
		offset[1] = 0;
		float distance = offset.Length();
		if (distance <= usableRadius)
			return true;

		if (distance <= 0.0001)
		{
			interior = m_vCentre;
			return true;
		}

		interior = m_vCentre + (offset / distance) * usableRadius;
		interior[1] = position[1];
		return Contains(interior)
			&& DistanceToEdge(interior) + 0.001 >= edgeClearance;
	}

	override bool IsValid()
	{
		return m_fRadius > 0;
	}

	override string GetDebugName()
	{
		return string.Format("VDEP_PlayAreaCircle(centre=%1 radius=%2)", m_vCentre, m_fRadius);
	}
}

// Rectangular play area with optional yaw, for arenas that are not
// circle-shaped: a valley, a street grid, a stretch of coastline.
[BaseContainerProps(category: "VoroDeploy")]
class VDEP_PlayAreaRect : VDEP_PlayArea
{
	protected static const float DEG_TO_RAD = 0.01745329252;

	[Attribute("0 0 0", UIWidgets.EditBox, "World-space centre of the play area. Only the X and Z components are used.", category: "VoroDeploy")]
	protected vector m_vCentre;

	[Attribute("200", UIWidgets.EditBox, "Half extent along the rectangle's local X axis, in metres.", "1 100000 1", category: "VoroDeploy")]
	protected float m_fHalfExtentX;

	[Attribute("200", UIWidgets.EditBox, "Half extent along the rectangle's local Z axis, in metres.", "1 100000 1", category: "VoroDeploy")]
	protected float m_fHalfExtentZ;

	[Attribute("0", UIWidgets.EditBox, "Rotation of the rectangle about the vertical axis, in degrees.", "-360 360 1", category: "VoroDeploy")]
	protected float m_fYaw;

	protected int m_iSnapshotSerial;

	// Drives a moving, rotating, or closing rectangular zone. See the circle's
	// setters for the ownership rule.
	void SetCentre(vector centre)
	{
		if (centre == m_vCentre)
			return;

		m_vCentre = centre;
		m_iSnapshotSerial++;
	}

	void SetHalfExtents(float halfExtentX, float halfExtentZ)
	{
		if (halfExtentX == m_fHalfExtentX && halfExtentZ == m_fHalfExtentZ)
			return;

		m_fHalfExtentX = halfExtentX;
		m_fHalfExtentZ = halfExtentZ;
		m_iSnapshotSerial++;
	}

	void SetYaw(float yaw)
	{
		if (yaw == m_fYaw)
			return;

		m_fYaw = yaw;
		m_iSnapshotSerial++;
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	// Rotates a world offset into the rectangle's local frame so containment and
	// edge distance can be evaluated axis-aligned.
	protected void ToLocal(vector position, out float localX, out float localZ)
	{
		float dx = position[0] - m_vCentre[0];
		float dz = position[2] - m_vCentre[2];

		if (m_fYaw == 0)
		{
			localX = dx;
			localZ = dz;
			return;
		}

		float radians = m_fYaw * DEG_TO_RAD;
		float c = Math.Cos(radians);
		float s = Math.Sin(radians);

		// Inverse rotation, so the signs are transposed relative to ToWorld.
		localX = dx * c + dz * s;
		localZ = -dx * s + dz * c;
	}

	protected vector ToWorld(float localX, float localZ)
	{
		if (m_fYaw == 0)
			return Vector(m_vCentre[0] + localX, m_vCentre[1], m_vCentre[2] + localZ);

		float radians = m_fYaw * DEG_TO_RAD;
		float c = Math.Cos(radians);
		float s = Math.Sin(radians);

		return Vector(
			m_vCentre[0] + localX * c - localZ * s,
			m_vCentre[1],
			m_vCentre[2] + localX * s + localZ * c
		);
	}

	override bool Contains(vector position)
	{
		float localX, localZ;
		ToLocal(position, localX, localZ);
		return Math.AbsFloat(localX) <= m_fHalfExtentX && Math.AbsFloat(localZ) <= m_fHalfExtentZ;
	}

	override float DistanceToEdge(vector position)
	{
		float localX, localZ;
		ToLocal(position, localX, localZ);
		return Math.Min(
			m_fHalfExtentX - Math.AbsFloat(localX),
			m_fHalfExtentZ - Math.AbsFloat(localZ)
		);
	}

	override vector GetCentre()
	{
		return m_vCentre;
	}

	override float GetBoundingRadius()
	{
		return Math.Sqrt(m_fHalfExtentX * m_fHalfExtentX + m_fHalfExtentZ * m_fHalfExtentZ);
	}

	override bool GetSamplingBounds(out vector centre, out vector axisX, out vector halfExtents)
	{
		centre = m_vCentre;
		axisX = Vector(Math.Cos(m_fYaw * DEG_TO_RAD), 0, Math.Sin(m_fYaw * DEG_TO_RAD));
		halfExtents = Vector(m_fHalfExtentX, 0, m_fHalfExtentZ);
		return IsValid();
	}

	// Samples are distributed by perimeter share so a long thin rectangle does
	// not oversample its short edges.
	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (count < 4)
			count = 4;

		float perimeter = 4 * (m_fHalfExtentX + m_fHalfExtentZ);
		if (perimeter <= 0)
			return;

		float step = perimeter / count;
		float sideX = m_fHalfExtentX * 2;
		float sideZ = m_fHalfExtentZ * 2;

		for (int i = 0; i < count; i++)
		{
			float travelled = step * i;

			if (travelled < sideX)
			{
				outSamples.Insert(ToWorld(-m_fHalfExtentX + travelled, -m_fHalfExtentZ));
				continue;
			}
			travelled -= sideX;

			if (travelled < sideZ)
			{
				outSamples.Insert(ToWorld(m_fHalfExtentX, -m_fHalfExtentZ + travelled));
				continue;
			}
			travelled -= sideZ;

			if (travelled < sideX)
			{
				outSamples.Insert(ToWorld(m_fHalfExtentX - travelled, m_fHalfExtentZ));
				continue;
			}
			travelled -= sideX;

			outSamples.Insert(ToWorld(-m_fHalfExtentX, m_fHalfExtentZ - travelled));
		}
	}

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		interior = position;
		float clearance = Math.Max(edgeClearance, 0);
		float usableX = m_fHalfExtentX - clearance;
		float usableZ = m_fHalfExtentZ - clearance;
		if (usableX < 0 || usableZ < 0)
			return false;

		float localX, localZ;
		ToLocal(position, localX, localZ);
		localX = Math.Clamp(localX, -usableX, usableX);
		localZ = Math.Clamp(localZ, -usableZ, usableZ);
		interior = ToWorld(localX, localZ);
		interior[1] = position[1];
		return Contains(interior)
			&& DistanceToEdge(interior) + 0.001 >= clearance;
	}

	override bool IsValid()
	{
		return m_fHalfExtentX > 0 && m_fHalfExtentZ > 0;
	}

	override string GetDebugName()
	{
		return string.Format("VDEP_PlayAreaRect(centre=%1 halfX=%2 halfZ=%3 yaw=%4)",
			m_vCentre, m_fHalfExtentX, m_fHalfExtentZ, m_fYaw);
	}
}

// Circular play area that tracks a named world entity: a moving objective, a
// convoy, a rolling front line.
//
// This is the class that makes BeginQuery load-bearing. The tracked entity moves
// continuously, and the solver reads the area dozens of times per query, so the
// entity origin is latched once per query and every subsequent read answers from
// the latch. Without that, candidates generated early in a query would be scored
// against a different area than candidates generated late in it.
[BaseContainerProps(category: "VoroDeploy")]
class VDEP_PlayAreaFollowEntity : VDEP_PlayAreaCircle
{
	[Attribute("", UIWidgets.EditBox, "Name of the world entity the play area follows. Resolved lazily and re-resolved if the entity is deleted.", category: "VoroDeploy/Follow")]
	protected string m_sTargetEntityName;

	[Attribute("1", UIWidgets.CheckBox, "Keep the last known centre when the tracked entity cannot be resolved. When disabled the area reports invalid instead, and queries fail closed.", category: "VoroDeploy/Follow")]
	protected bool m_bHoldLastKnownCentre;

	protected IEntity m_TargetEntity;
	protected bool m_bLatchValid;
	protected bool m_bResolveFailureLogged;

	override void BeginQuery()
	{
		super.BeginQuery();

		IEntity target = ResolveTarget();
		if (!target)
		{
			// Latch validity is deliberately sticky: a mode that loses its tracked
			// entity for one frame should not have spawning collapse, but a mode
			// that never had one should not silently spawn at the world origin.
			m_bLatchValid = m_bHoldLastKnownCentre && m_bLatchValid;

			if (!m_bResolveFailureLogged)
			{
				m_bResolveFailureLogged = true;
				PrintFormat("VDEP_SPAWN event=follow_target_unresolved name=%1 holding=%2",
					m_sTargetEntityName, m_bHoldLastKnownCentre, level: LogLevel.WARNING);
			}
			return;
		}

		m_bResolveFailureLogged = false;
		m_bLatchValid = true;
		SetCentre(target.GetOrigin());
	}

	override bool IsValid()
	{
		return super.IsValid() && m_bLatchValid;
	}

	override string GetDebugName()
	{
		return string.Format("VDEP_PlayAreaFollowEntity(target=%1 latched=%2 centre=%3 radius=%4)",
			m_sTargetEntityName, m_bLatchValid, GetCentre(), GetBoundingRadius());
	}

	protected IEntity ResolveTarget()
	{
		if (m_TargetEntity && !m_TargetEntity.IsDeleted())
			return m_TargetEntity;

		if (m_sTargetEntityName.IsEmpty())
			return null;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return null;

		m_TargetEntity = world.FindEntityByName(m_sTargetEntityName);
		return m_TargetEntity;
	}
}

// Adapter over any named, closed PolylineShapeEntity in the current world.
// Scenarios can therefore retain ownership of an authored staging polygon while
// VoroDeploy owns placement admission, ground validation, and spacing. The
// polygon is latched into immutable VoroDeploy geometry at the
// start of each query; VoroDeploy never depends on the scenario's entity class.
[BaseContainerProps(category: "VoroDeploy")]
class VDEP_PlayAreaPolylineEntity : VDEP_PlayArea
{
	[Attribute("", UIWidgets.EditBox, "Runtime name of the closed PolylineShapeEntity that owns this spawn area.", category: "VoroDeploy/World Polygon")]
	protected string m_sTargetEntityName;

	protected PolylineShapeEntity m_TargetEntity;
	protected ref VDEP_PlayAreaPolygon m_LatchedPolygon;
	protected ref array<vector> m_aLastWorldPoints = {};
	protected int m_iSnapshotSerial;

	string GetTargetEntityName()
	{
		return m_sTargetEntityName;
	}

	PolylineShapeEntity GetConfiguredTargetEntity()
	{
		if (m_TargetEntity && m_TargetEntity.IsDeleted())
			m_TargetEntity = null;
		return m_TargetEntity;
	}

	void Configure(string targetEntityName)
	{
		m_sTargetEntityName = targetEntityName;
		m_TargetEntity = null;
		m_LatchedPolygon = null;
		m_aLastWorldPoints.Clear();
		m_iSnapshotSerial = 0;
	}

	void ConfigureForEntity(PolylineShapeEntity targetEntity)
	{
		m_TargetEntity = targetEntity;
		m_sTargetEntityName = "";
		m_LatchedPolygon = null;
		m_aLastWorldPoints.Clear();
		m_iSnapshotSerial = 0;
	}

	void ConfigureForTests(string targetEntityName)
	{
		Configure(targetEntityName);
	}

	override void BeginQuery()
	{
		PolylineShapeEntity target = ResolveTarget();
		array<vector> worldPoints;
		if (!target
			|| !VDEP_PolygonFootprint.GetWorldFootprint(target, worldPoints))
		{
			ObserveUnavailable();
			return;
		}

		bool changed = !m_LatchedPolygon
			|| worldPoints.Count() != m_aLastWorldPoints.Count();
		if (!changed)
		{
			foreach (int index, vector point : worldPoints)
			{
				if (point != m_aLastWorldPoints[index])
				{
					changed = true;
					break;
				}
			}
		}
		if (!changed)
			return;

		VDEP_PlayAreaPolygon polygon = new VDEP_PlayAreaPolygon();
		polygon.Configure(worldPoints);
		if (!polygon.IsValid())
		{
			ObserveUnavailable();
			return;
		}

		m_LatchedPolygon = polygon;
		m_aLastWorldPoints.Clear();
		foreach (vector worldPoint : worldPoints)
			m_aLastWorldPoints.Insert(worldPoint);
		AdvanceSnapshotSerial();
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	override bool Contains(vector position)
	{
		return m_LatchedPolygon && m_LatchedPolygon.Contains(position);
	}

	override float DistanceToEdge(vector position)
	{
		if (!m_LatchedPolygon)
			return 0;

		return m_LatchedPolygon.DistanceToEdge(position);
	}

	override vector GetCentre()
	{
		if (!m_LatchedPolygon)
			return vector.Zero;

		return m_LatchedPolygon.GetCentre();
	}

	override float GetBoundingRadius()
	{
		if (!m_LatchedPolygon)
			return 0;

		return m_LatchedPolygon.GetBoundingRadius();
	}

	override bool GetSamplingBounds(out vector centre, out vector axisX, out vector halfExtents)
	{
		return m_LatchedPolygon && m_LatchedPolygon.GetSamplingBounds(centre, axisX, halfExtents);
	}

	override vector GetSamplePoint(float u, float v)
	{
		if (!m_LatchedPolygon)
			return super.GetSamplePoint(u, v);
		return m_LatchedPolygon.GetSamplePoint(u, v);
	}

	override void GetBoundarySamples(
		int count,
		notnull array<vector> outSamples)
	{
		if (m_LatchedPolygon)
			m_LatchedPolygon.GetBoundarySamples(count, outSamples);
	}

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		return m_LatchedPolygon
			&& m_LatchedPolygon.FindNearestInterior(
				position,
				edgeClearance,
				interior
			)
			&& m_LatchedPolygon.Contains(interior)
			&& m_LatchedPolygon.DistanceToEdge(interior) + 0.001
				>= edgeClearance;
	}

	override bool IsValid()
	{
		return m_LatchedPolygon && m_LatchedPolygon.IsValid();
	}

	override bool CanResolveAtRuntime()
	{
		return (m_TargetEntity && !m_TargetEntity.IsDeleted())
			|| !m_sTargetEntityName.IsEmpty();
	}

	override string GetDebugName()
	{
		return string.Format(
			"VDEP_PlayAreaPolylineEntity(name=%1 entity=%2 snapshot=%3 valid=%4)",
			m_sTargetEntityName,
			m_TargetEntity,
			m_iSnapshotSerial,
			IsValid()
		);
	}

	protected PolylineShapeEntity ResolveTarget()
	{
		if (m_TargetEntity && !m_TargetEntity.IsDeleted())
			return m_TargetEntity;
		if (m_sTargetEntityName.IsEmpty() || !GetGame())
			return null;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return null;
		m_TargetEntity = PolylineShapeEntity.Cast(
			world.FindEntityByName(m_sTargetEntityName)
		);
		return m_TargetEntity;
	}

	protected void ObserveUnavailable()
	{
		if (!m_LatchedPolygon && m_aLastWorldPoints.IsEmpty())
			return;
		m_LatchedPolygon = null;
		m_aLastWorldPoints.Clear();
		AdvanceSnapshotSerial();
	}

	protected void AdvanceSnapshotSerial()
	{
		m_iSnapshotSerial++;
		if (m_iSnapshotSerial <= 0)
			m_iSnapshotSerial = 1;
	}
}

// Union of two or more VoroDeploy areas. This is the authoring surface for a
// logical team that may spawn in several disconnected regions while retaining
// one stable (arena, team) binding. Additional guaranteed islands should still
// have named interior seeds in the binding so map intent is explicit.
[BaseContainerProps(category: "VoroDeploy")]
class VDEP_PlayAreaUnion : VDEP_PlayArea
{
	[Attribute("", UIWidgets.Object, "VoroDeploy child regions belonging to this one logical team spawn area.", category: "VoroDeploy/Team Spawn Areas")]
	protected ref array<ref VDEP_PlayArea> m_aAreas;

	protected int m_iSnapshotSerial;
	protected ref array<int> m_aObservedSerials = {};

	void Configure(array<ref VDEP_PlayArea> areas)
	{
		if (!m_aAreas)
			m_aAreas = {};
		else
			m_aAreas.Clear();
		if (!areas)
			return;
		foreach (VDEP_PlayArea area : areas)
			m_aAreas.Insert(area);
	}

	void ConfigureForTests(array<ref VDEP_PlayArea> areas)
	{
		Configure(areas);
	}

	override void BeginQuery()
	{
		if (!m_aAreas)
			return;

		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (area)
				area.BeginQuery();
		}
		CaptureLatchedChildren();
	}

	// Runtime routers have already latched every child for this request.  Capture
	// those serials without beginning the same dynamic areas a second time.
	void CaptureLatchedChildren()
	{
		if (!m_aAreas)
			return;

		bool changed = m_aObservedSerials.Count() != m_aAreas.Count();
		if (changed)
		{
			m_aObservedSerials.Clear();
			foreach (VDEP_PlayArea child : m_aAreas)
			{
				int childSerial;
				if (child)
					childSerial = child.GetQuerySnapshotSerial();
				m_aObservedSerials.Insert(childSerial);
			}
		}
		else
		{
			foreach (int index, VDEP_PlayArea area : m_aAreas)
			{
				int serial;
				if (area)
					serial = area.GetQuerySnapshotSerial();
				if (m_aObservedSerials[index] == serial)
					continue;
				m_aObservedSerials[index] = serial;
				changed = true;
			}
		}
		if (changed)
		{
			m_iSnapshotSerial++;
			if (m_iSnapshotSerial <= 0)
				m_iSnapshotSerial = 1;
		}
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	override bool Contains(vector position)
	{
		if (!m_aAreas)
			return false;

		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (area && area.Contains(position))
				return true;
		}
		return false;
	}

	override float DistanceToEdge(vector position)
	{
		if (!m_aAreas)
			return 0;

		float best;
		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (!area || !area.Contains(position))
				continue;
			best = Math.Max(best, area.DistanceToEdge(position));
		}
		return best;
	}

	override vector GetCentre()
	{
		if (!m_aAreas)
			return vector.Zero;

		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (area)
				return area.GetCentre();
		}
		return vector.Zero;
	}

	override float GetBoundingRadius()
	{
		if (!m_aAreas)
			return 0;

		vector centre = GetCentre();
		float radius;
		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (!area)
				continue;
			radius = Math.Max(
				radius,
				vector.DistanceXZ(centre, area.GetCentre())
					+ area.GetBoundingRadius()
			);
		}
		return radius;
	}

	override void GetBoundarySamples(
		int count,
		notnull array<vector> outSamples)
	{
		if (!m_aAreas || m_aAreas.IsEmpty() || count < 1)
			return;

		int childCount = m_aAreas.Count();
		int samplesPerChild = Math.Max(count / childCount, 4);
		foreach (int childIndex, VDEP_PlayArea area : m_aAreas)
		{
			if (!area)
				continue;
			array<vector> samples = {};
			area.GetBoundarySamples(samplesPerChild, samples);
			foreach (vector sample : samples)
			{
				bool internalBoundary;
				foreach (int otherIndex, VDEP_PlayArea other : m_aAreas)
				{
					if (otherIndex != childIndex && other
						&& other.Contains(sample)
						&& other.DistanceToEdge(sample) > 0.01)
					{
						internalBoundary = true;
						break;
					}
				}
				if (!internalBoundary)
					outSamples.Insert(sample);
			}
		}
	}

	override void GetInteriorSeeds(notnull array<vector> outSeeds)
	{
		if (!m_aAreas)
			return;

		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (area)
				area.GetInteriorSeeds(outSeeds);
		}
	}

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		if (!m_aAreas)
			return false;

		bool found;
		float bestDistanceSq = float.MAX;
		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (!area)
				continue;
			vector candidate;
			if (!area.FindNearestInterior(position, edgeClearance, candidate)
				|| !Contains(candidate)
				|| DistanceToEdge(candidate) + 0.001 < edgeClearance)
			{
				continue;
			}
			float distanceSq = vector.DistanceSqXZ(position, candidate);
			if (!found || distanceSq < bestDistanceSq)
			{
				found = true;
				bestDistanceSq = distanceSq;
				interior = candidate;
			}
		}
		return found;
	}

	override bool IsValid()
	{
		if (!m_aAreas || m_aAreas.Count() < 2)
			return false;
		foreach (VDEP_PlayArea area : m_aAreas)
		{
			// Published team regions are kept VoroDeploy-owned by the router's
			// configuration validator.  A runtime union, however, is assembled
			// from overall-area intersections, which deliberately report their
			// external overall-area provider. Rejecting those derived children makes
			// every multi-region team query invalid.
			if (!area || !area.IsValid())
				return false;
		}
		return true;
	}

	override bool IsOverallAreaProviderOnly()
	{
		if (!m_aAreas)
			return false;

		foreach (VDEP_PlayArea area : m_aAreas)
		{
			if (area && area.IsOverallAreaProviderOnly())
				return true;
		}
		return false;
	}

	override string GetDebugName()
	{
		int areaCount;
		if (m_aAreas)
			areaCount = m_aAreas.Count();
		return string.Format(
			"VDEP_PlayAreaUnion(children=%1 snapshot=%2)",
			areaCount,
			m_iSnapshotSerial
		);
	}
}

// Logical intersection between VoroDeploy's single overall
// area and one optional VoroDeploy-owned team spawn area.  The wrapper owns no
// map state: Configure selects the children, and BeginQuery latches each child
// once for the duration of a structured attempt.
class VDEP_PlayAreaIntersection : VDEP_PlayArea
{
	protected ref VDEP_PlayArea m_OverallArea;
	protected ref VDEP_PlayArea m_TeamSpawnArea;
	protected int m_iBindingRevision;
	protected int m_iOverallSerial;
	protected int m_iTeamSpawnAreaSerial;
	protected int m_iObservedOverallSerial = -1;
	protected int m_iObservedTeamSerial = -1;
	protected int m_iObservedBindingRevision = -1;
	protected int m_iSnapshotSerial;

	void Configure(
		VDEP_PlayArea overallArea,
		VDEP_PlayArea teamSpawnArea,
		int bindingRevision)
	{
		m_OverallArea = overallArea;
		m_TeamSpawnArea = teamSpawnArea;
		m_iBindingRevision = bindingRevision;
	}

	override void BeginQuery()
	{
		if (m_OverallArea)
			m_OverallArea.BeginQuery();
		if (m_TeamSpawnArea)
			m_TeamSpawnArea.BeginQuery();
		CaptureLatchedChildren();
	}

	// Used by the team-area router after it has latched both children exactly
	// once for the current placement request.
	void CaptureLatchedChildren()
	{
		m_iOverallSerial = 0;
		if (m_OverallArea)
			m_iOverallSerial = m_OverallArea.GetQuerySnapshotSerial();

		m_iTeamSpawnAreaSerial = 0;
		if (m_TeamSpawnArea)
			m_iTeamSpawnAreaSerial = m_TeamSpawnArea.GetQuerySnapshotSerial();
		ObserveSnapshot();
	}

	override int GetSnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	// The tighter child is tested first. A team region is usually a few
	// vertices inside a several-hundred-vertex arena outline and rejects most
	// generated samples, so a miss should cost the cheap pass, not the
	// expensive one. Containment is symmetric, so the answer is unchanged.
	override bool Contains(vector position)
	{
		if (!m_OverallArea || !m_TeamSpawnArea)
			return false;
		if (m_TeamSpawnArea.GetBoundingRadius()
			<= m_OverallArea.GetBoundingRadius())
		{
			return m_TeamSpawnArea.Contains(position)
				&& m_OverallArea.Contains(position);
		}
		return m_OverallArea.Contains(position)
			&& m_TeamSpawnArea.Contains(position);
	}

	override float DistanceToEdge(vector position)
	{
		if (!Contains(position))
			return 0;

		return Math.Min(
			m_OverallArea.DistanceToEdge(position),
			m_TeamSpawnArea.DistanceToEdge(position)
		);
	}

	// Either child's enclosing circle encloses the intersection.  Prefer the
	// tighter one, but do not imply that its centre is itself contained.
	override vector GetCentre()
	{
		if (!m_OverallArea)
		{
			if (m_TeamSpawnArea)
				return m_TeamSpawnArea.GetCentre();

			return vector.Zero;
		}
		if (!m_TeamSpawnArea)
			return m_OverallArea.GetCentre();

		if (m_OverallArea.GetBoundingRadius()
			<= m_TeamSpawnArea.GetBoundingRadius())
		{
			return m_OverallArea.GetCentre();
		}

		return m_TeamSpawnArea.GetCentre();
	}

	override float GetBoundingRadius()
	{
		if (!m_OverallArea || !m_TeamSpawnArea)
			return 0;

		return Math.Min(
			m_OverallArea.GetBoundingRadius(),
			m_TeamSpawnArea.GetBoundingRadius()
		);
	}

	override bool GetSamplingBounds(out vector centre, out vector axisX, out vector halfExtents)
	{
		if (!m_OverallArea || !m_TeamSpawnArea)
			return false;
		// Either child encloses the intersection. Prefer the tighter source;
		// clipping remains the responsibility of the ordinary hard checks.
		if (m_OverallArea.GetBoundingRadius() < m_TeamSpawnArea.GetBoundingRadius())
			return m_OverallArea.GetSamplingBounds(centre, axisX, halfExtents);
		return m_TeamSpawnArea.GetSamplingBounds(centre, axisX, halfExtents);
	}

	// Sample the same tighter child; Contains still enforces the other.
	override vector GetSamplePoint(float u, float v)
	{
		if (!m_OverallArea || !m_TeamSpawnArea)
			return super.GetSamplePoint(u, v);
		if (m_OverallArea.GetBoundingRadius() < m_TeamSpawnArea.GetBoundingRadius())
			return m_OverallArea.GetSamplePoint(u, v);
		return m_TeamSpawnArea.GetSamplePoint(u, v);
	}

	override void GetBoundarySamples(
		int count,
		notnull array<vector> outSamples)
	{
		if (!m_OverallArea || !m_TeamSpawnArea || count < 1)
			return;

		array<vector> overallSamples = {};
		array<vector> teamSamples = {};
		m_OverallArea.GetBoundarySamples(count, overallSamples);
		m_TeamSpawnArea.GetBoundarySamples(count, teamSamples);
		foreach (vector overallSample : overallSamples)
		{
			if (m_TeamSpawnArea.Contains(overallSample))
				outSamples.Insert(overallSample);
		}
		foreach (vector teamSample : teamSamples)
		{
			if (m_OverallArea.Contains(teamSample))
				outSamples.Insert(teamSample);
		}
	}

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		interior = vector.Zero;
		if (!IsValid())
			return false;

		float clearance = Math.Max(edgeClearance, 0);
		array<vector> seeds = {};
		seeds.Insert(position);
		seeds.Insert(m_OverallArea.GetCentre());
		seeds.Insert(m_TeamSpawnArea.GetCentre());
		seeds.Insert(
			(m_OverallArea.GetCentre() + m_TeamSpawnArea.GetCentre()) * 0.5
		);

		array<vector> overallBoundary = {};
		array<vector> teamBoundary = {};
		m_OverallArea.GetBoundarySamples(16, overallBoundary);
		m_TeamSpawnArea.GetBoundarySamples(16, teamBoundary);
		foreach (vector sampleA : overallBoundary)
			seeds.Insert(sampleA);
		foreach (vector sampleB : teamBoundary)
			seeds.Insert(sampleB);

		foreach (vector seed : seeds)
		{
			if (TryAlternatingProjection(
				seed,
				clearance,
				m_OverallArea,
				m_TeamSpawnArea,
				interior))
			{
				return true;
			}
			if (TryAlternatingProjection(
				seed,
				clearance,
				m_TeamSpawnArea,
				m_OverallArea,
				interior))
			{
				return true;
			}
		}

		return false;
	}

	protected static const float TEAM_SPAWN_WITNESS_SPACING = 2.0;
	protected static const int TEAM_SPAWN_WITNESS_MAX_SAMPLES = 256;

	// Finds a point inside both children with edgeClearance to every edge.
	// Candidates are the team spawn child's interior seeds, its boundary
	// samples pulled inside by the clearance, and the overall child's point
	// nearest the region's centre, which catches an overall area left wholly
	// inside the region. A boundary sample outside the overall child is
	// skipped before any projection, so a covered region costs one overall
	// Contains per sample. Samples are 2 m apart up to 256 of them; a
	// remainder narrower than the spacing counts as covered.
	bool FindTeamSpawnWitness(float edgeClearance, out vector witness)
	{
		witness = vector.Zero;
		if (!IsValid())
			return false;

		float clearance = Math.Max(edgeClearance, 0);
		array<vector> seeds = {};
		m_TeamSpawnArea.GetInteriorSeeds(seeds);
		foreach (vector seed : seeds)
		{
			if (Contains(seed)
				&& DistanceToEdge(seed) + 0.001 >= clearance)
			{
				witness = seed;
				return true;
			}
		}

		int sampleCount = Math.Ceil(
			Math.PI2 * m_TeamSpawnArea.GetBoundingRadius()
				/ TEAM_SPAWN_WITNESS_SPACING
		);
		sampleCount = Math.Min(
			Math.Max(sampleCount, 16),
			TEAM_SPAWN_WITNESS_MAX_SAMPLES
		);
		array<vector> boundary = {};
		m_TeamSpawnArea.GetBoundarySamples(sampleCount, boundary);
		foreach (vector sample : boundary)
		{
			if (!m_OverallArea.Contains(sample))
				continue;
			vector inside;
			if (m_TeamSpawnArea.FindNearestInterior(sample, clearance, inside)
				&& Contains(inside)
				&& DistanceToEdge(inside) + 0.001 >= clearance)
			{
				witness = inside;
				return true;
			}
		}

		vector overallPoint;
		if (m_OverallArea.FindNearestInterior(
				m_TeamSpawnArea.GetCentre(),
				clearance,
				overallPoint)
			&& Contains(overallPoint)
			&& DistanceToEdge(overallPoint) + 0.001 >= clearance)
		{
			witness = overallPoint;
			return true;
		}
		return false;
	}

	override bool IsValid()
	{
		return m_OverallArea
			&& m_TeamSpawnArea
			&& m_OverallArea != m_TeamSpawnArea
			&& m_OverallArea.IsValid()
			&& m_TeamSpawnArea.IsValid();
	}

	override bool IsOverallAreaProviderOnly()
	{
		return (m_OverallArea && m_OverallArea.IsOverallAreaProviderOnly())
			|| (m_TeamSpawnArea
				&& m_TeamSpawnArea.IsOverallAreaProviderOnly());
	}

	override string GetDebugName()
	{
		string overallDebugName = "null";
		if (m_OverallArea)
			overallDebugName = m_OverallArea.GetDebugName();

		string teamSpawnDebugName = "null";
		if (m_TeamSpawnArea)
			teamSpawnDebugName = m_TeamSpawnArea.GetDebugName();

		return string.Format(
			"VDEP_PlayAreaIntersection(overall=%1 teamSpawn=%2 revision=%3)",
			overallDebugName,
			teamSpawnDebugName,
			m_iBindingRevision
		);
	}

	protected bool TryAlternatingProjection(
		vector seed,
		float clearance,
		VDEP_PlayArea first,
		VDEP_PlayArea second,
		out vector interior)
	{
		vector candidate = seed;
		for (int attempt = 0; attempt < 8; attempt++)
		{
			if (!first.FindNearestInterior(candidate, clearance, candidate))
				return false;
			if (!second.FindNearestInterior(candidate, clearance, candidate))
				return false;

			if (Contains(candidate)
				&& m_OverallArea.DistanceToEdge(candidate) + 0.001 >= clearance
				&& m_TeamSpawnArea.DistanceToEdge(candidate) + 0.001 >= clearance)
			{
				interior = candidate;
				return true;
			}
		}

		return false;
	}

	protected void ObserveSnapshot()
	{
		if (m_iObservedOverallSerial == m_iOverallSerial
			&& m_iObservedTeamSerial == m_iTeamSpawnAreaSerial
			&& m_iObservedBindingRevision == m_iBindingRevision)
		{
			return;
		}

		m_iObservedOverallSerial = m_iOverallSerial;
		m_iObservedTeamSerial = m_iTeamSpawnAreaSerial;
		m_iObservedBindingRevision = m_iBindingRevision;
		m_iSnapshotSerial++;
		if (m_iSnapshotSerial <= 0)
			m_iSnapshotSerial = 1;
	}
}
