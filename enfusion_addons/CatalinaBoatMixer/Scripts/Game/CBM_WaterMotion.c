//! The native buoyancy's lift and drag measured against the moving water instead of the ground.
//! The native BuoyancyComponent damps a hull against the ground: its drag slows the hull's own
//! velocity over the ground, and its lift grows while the hull sinks and shrinks while it rises,
//! whatever the water does. In a wave the water under a hull rises and falls in place, so that
//! damping holds the hull back from it: water sinking faster than the damping lets the hull fall
//! leaves the hull in the air, and water rising faster than it lets the hull climb closes over
//! it. Each physics step the native component counts the hull in the water, this gives its
//! damping back and applies the same laws to the hull's velocity through the water, as Nobody's
//! Sea's current does for a body a current carries. The water's own rise is read at the native component's six lift points, where they
//! stood at the last reading, and averaged over the points in the water into one speed for the
//! whole hull, and both changes act at the centre of mass: the hull rises and falls with the sea
//! while its roll and pitch keep the native damping. Script has no getters for the native
//! component's settings, so they are read once from its source.
//!
//! The native component also reads the water at its six points alone: two of the four that carry
//! the hull's weight at the middle of the hull, one at each end. A real hull feels the water over
//! its whole waterplane, and waves much shorter than it cancel along it, so a long hull rides the
//! swell and not the chop. Over the plane, the water is read on a grid across the waterplane the
//! six points span, each column a third of a row on from the last so that no two readings share a
//! place along the hull, and a plane is fitted to it: its height under the centre of mass and its
//! slopes along and across the hull. Each step the native lift at each point is replayed on the
//! water the native component read there and on the plane's water there, and the difference is
//! given back where the native component applies that point's lift, so the hull's heave, pitch and
//! roll answer the plane. While the native component counts itself out of the water it applies
//! nothing, and the plane's lift and drag are applied whole. The drag's depth and the water's rise
//! come from the plane too, the rise as its mean over the grid. Chop shorter than the hull averages
//! out along it: a short boat still rides the waves longer than itself, and a ship two hundred
//! metres long no longer bounces on the chop. A patch of the engine's flat-patch fault under one
//! point or the whole hull no longer lifts or drops it: from the last fit without one the plane is
//! carried on, its slopes kept and its height as a wave at the mean frequency of the waves under
//! the hull, up to PLANE_HOLD_SECONDS, and each reading in the patch takes the carried plane's
//! water, so the readings outside it move the plane as much as they cover. The fault is the sea's
//! alone, so only a fit wholly over the sea is carried on: over a river the plane rises as the hull
//! climbs, and carried on it lifts the hull clear of the water, so inland a step whose readings
//! cannot be fitted leaves the native component alone.
class CBM_WaterMotion
{
	//! Fastest rise or fall of the sea at a fixed place, m/s. A faster change between two readings
	//! is a fault or a move, and the water's speed there stays unknown until the next reading.
	static const float WATER_SPEED_LIMIT = 10;
	//! Seconds without a change of the water at any lift point's place after which it is still.
	static const float STILL_SECONDS = 0.2;
	//! Water height of a point that has none read.
	static const float NO_WATER = -float.MAX;
	//! Water speed of a point that has none measured.
	static const float NO_SPEED = float.MAX;
	//! The native component lifts at six points, each with a sixth of its lift.
	static const int POINTS = 6;
	//! Columns of the plane's grid across the hull: its two sides and its centre line.
	static const int PLANE_ACROSS = 3;
	//! Most rows of the plane's grid along the hull. Rows stand half the beam apart up to this many.
	static const int PLANE_ALONG_MAX = 17;
	//! Seconds the plane carries on from its last fit without a flat-patch reading, longer than the
	//! engine's flat patches last in state 8: 2.9 s at most at a hull's centre, 3.9 s over part of
	//! the HMAS Adelaide's grid.
	static const float PLANE_HOLD_SECONDS = 4;
	//! Seconds between the fits that measure the plane's rise.
	static const float PLANE_RATE_SECONDS = 0.2;
	//! Seconds over which the plane's mean height and the spreads of its height and rise are
	//! averaged, which give the hold the waves' mean frequency under the hull.
	static const float PLANE_WAVE_SECONDS = 20;
	//! Spread of the plane's height, m2, under which the water is calm and the hold keeps its height.
	static const float PLANE_CALM_VARIANCE = 0.0001;
	//! Lowest wave frequency the hold assumes, rad/s.
	static const float PLANE_FREQUENCY_MIN = 0.05;
	//! Smallest share of the whole grid's spread, along and across, that the readings of a fit span.
	//! Fewer leave the slopes to the chop at one end of the hull.
	static const float PLANE_SPREAD_SHARE = 0.25;
	//! Metres under a grid point from which its water is read when the point stands above the water,
	//! as the query finds a surface only from under it.
	static const float PLANE_QUERY_DEPTH = 20;
	//! Seconds since something that has never happened. Intervals are summed from the physics steps:
	//! the world's time is a float of milliseconds, which after ten hours resolves only 4 ms.
	static const float NEVER = 1e9;

	protected BuoyancyComponent m_Native;
	protected float m_fBuoyancy;
	protected float m_fDepthOffset;
	//! The native component's lever scale: each point's lift acts at the centre of mass plus this
	//! times the point's offset from it.
	protected float m_fApplyScale;
	protected vector m_vDrag;
	protected vector m_vBoxScale;
	protected vector m_vBoxOffset;
	//! Whether the water is read over the waterplane rather than at the six points alone.
	protected bool m_bPlane;
	//! Mean extent of the visual bounds, clamped as the native component clamps it, m.
	protected float m_fExtent;
	//! Share of the native lift that grows linearly with depth: all of it on a small body, none on a large one.
	protected float m_fLinearShare;
	//! The six lift points in model space, built on the first step as the engine builds them once.
	protected ref array<vector> m_aPoints;
	//! Each lift point in the world this step, the water over it, and the water this step at the
	//! place it stood at the last reading.
	protected ref array<vector> m_aWorldPoints = {};
	protected ref array<float> m_aWater = {};
	protected ref array<float> m_aThere = {};
	//! Where each lift point stood at the last reading and the water there then; the seconds since the
	//! last reading, of the lift points or over the plane of the grid.
	protected ref array<vector> m_aPlaces = {};
	protected ref array<float> m_aPlaceWater = {};
	protected float m_fSinceRead = NEVER;
	//! The water's own rise at each lift point's place between the two last readings, m/s.
	protected ref array<float> m_aSpeeds = {};
	//! Leaves out the engine's flat-patch readings, which would read the sea dropping metres in a step.
	protected ref CBM_OceanReadingGuard m_Guard = new CBM_OceanReadingGuard();

	//! The plane's grid in model space, at the centre of mass's height, and its spread across and
	//! along: the mean square of the points' model x and z about their mean.
	protected ref array<vector> m_aSamples = {};
	protected float m_fGridSpreadX;
	protected float m_fGridSpreadZ;
	//! Each grid point's water this step, and the water this step at the place it stood at the last
	//! reading; where each stood then, the water there then, and its rise between the two readings.
	protected ref array<float> m_aSampleWater = {};
	protected ref array<float> m_aSampleThere = {};
	protected ref array<vector> m_aSamplePlaces = {};
	protected ref array<float> m_aSamplePlaceWater = {};
	protected ref array<float> m_aSampleSpeeds = {};
	//! Whether each grid point's reading this step is a flat-patch fault.
	protected ref array<bool> m_aSampleSuspect = {};
	//! The plane at its last fit: its height under the centre of mass and its slopes across and along
	//! the hull, per metre of model x and z; the seconds since it was fitted.
	protected vector m_vPlane;
	protected float m_fSincePlane = NEVER;
	//! The last fit with no flat-patch reading, which the plane carries on from through a patch,
	//! whether every reading in it was the sea's, the seconds since, and whether this step's fit was one.
	protected vector m_vReference;
	protected bool m_bReferenceAtSea;
	protected float m_fSinceReference = NEVER;
	protected bool m_bFresh;
	//! The height of the fit the rise is measured from, and the seconds since. Only fits of every grid
	//! point measure it, so the edge of a flat patch crossing the grid does not.
	protected float m_fRateHeight;
	protected float m_fSinceRate = NEVER;
	//! The height's rise between the last two such fits, m/s; its mean over PLANE_WAVE_SECONDS, the
	//! mean square of its departure from that mean, m2, and the mean square of its rise, m2/s2.
	protected float m_fPlaneRate;
	protected float m_fPlaneMean;
	protected float m_fPlaneVariance;
	protected float m_fRateVariance;
	protected int m_iRates;
	//! The grid readings the last step could fit, and how long the plane had been carried on from its
	//! last fit without a flat-patch reading at the last step, s: 0 on a step that fitted with none,
	//! -1 on one that had no plane.
	protected int m_iPlaneReadings;
	protected float m_fPlaneHeldSeconds = -1;
	//! The water's mean rise over the grid at its last reading, m/s, and the seconds since.
	protected float m_fPlaneSpeed;
	protected float m_fSinceSpeed = NEVER;

	//------------------------------------------------------------------------------------------------
	//! Reads the native buoyancy's settings from the entity's source, layer overrides included.
	//! \param plane whether the water is read over the waterplane rather than at the six points alone
	//! \return empty when read, otherwise what stops the native laws being followed
	string Read(IEntity owner, bool plane)
	{
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		if (!buoyancy)
			return "has no buoyancy component";

		m_Native = buoyancy;
		m_bPlane = plane;
		return ReadSettings(buoyancy.GetComponentSource(owner));
	}

	string ReadSettings(BaseContainer source)
	{
		bool boundingBox;
		if (!source || !source.Get("Buoyancy", m_fBuoyancy) || !source.Get("BuoyancyDepthOffset", m_fDepthOffset) || !source.Get("BuoyancyApplyDistanceScale", m_fApplyScale) || !source.Get("HydrodynamicScaleLinear", m_vDrag) || !source.Get("UseBoundingBox", boundingBox) || !source.Get("BoundingBoxScale", m_vBoxScale) || !source.Get("BoundingBoxOffset", m_vBoxOffset))
			return "cannot read its buoyancy component's settings";

		if (!boundingBox)
			return "has a buoyancy component that does not use its bounding box, so its lift points are not known";

		return string.Empty;
	}

	//------------------------------------------------------------------------------------------------
	//! \return whether the water is read over the waterplane rather than at the six points alone
	bool IsPlane()
	{
		return m_bPlane;
	}

	//------------------------------------------------------------------------------------------------
	//! \return the plane's grid points, none before the first step
	int GetPlaneSamples()
	{
		return m_aSamples.Count();
	}

	//------------------------------------------------------------------------------------------------
	//! \return the grid readings the last step could fit: neither flat-patch readings nor points with no water
	int GetPlaneReadings()
	{
		return m_iPlaneReadings;
	}

	//------------------------------------------------------------------------------------------------
	//! \return how long the plane had been carried on from its last fit without a flat-patch reading
	//! at the last step, s: 0 on a step that fitted with none, -1 on one that had no plane and left
	//! the native component alone
	float GetPlaneHeldSeconds()
	{
		return m_fPlaneHeldSeconds;
	}

	//------------------------------------------------------------------------------------------------
	//! Correct native lift and damping for the sampled water's motion and optional fitted plane.
	//! \param share how much of the water's rise and fall the damping follows: 1 all of it, 0 none
	void Apply(IEntity owner, CBM_VesselStep step, float share)
	{
		if (!m_aPoints)
			BuildPoints(owner, step.Center);

		float timeSlice = step.Seconds;
		m_fSinceRead += timeSlice;
		m_fSincePlane += timeSlice;
		m_fSinceReference += timeSlice;
		m_fSinceRate += timeSlice;
		m_fSinceSpeed += timeSlice;
		if (m_bPlane)
		{
			ApplyOverPlane(owner, step, share);
			return;
		}

		// The native component lifts and drags only while it counts itself in the water. Coming back
		// to the water it tests one point a step until one is wet, and has nothing to give back
		// until then. The readings go on while it is dry, so its first wet step has a water speed.
		BaseWorld world = owner.GetWorld();
		if (!ReadWater(world, step.Pose, step.Center) || share <= 0 || !m_Native.IsInWater())
			return;

		// One speed of the water for the whole hull: its mean over the lift points in the water.
		float waterSpeed;
		int measured;
		vector point;
		int index;
		for (index = 0; index < POINTS; index++)
		{
			point = m_aWorldPoints[index];
			if (m_aSpeeds[index] != NO_SPEED && m_aWater[index] > point[1])
			{
				waterSpeed += m_aSpeeds[index];
				measured++;
			}
		}

		float centreWater;
		if (measured == 0 || !WaterHeight(world, step.Pose[3], centreWater) || m_Guard.Suspect(world, centreWater))
			return;

		waterSpeed = share * waterSpeed / measured;
		// A centre of mass out of the water counts as at the surface, where the native query fails.
		float centreDepth = Math.Max(centreWater - step.Pose[3][1], 0) + m_fDepthOffset;
		vector velocity = step.Velocity;
		float mass = step.Mass;
		float gravity = -step.Gravity[1];
		// The lift's speed term, the hull's rise plus a step of the lift's own gravity: over the
		// ground as the native component takes it, and through the water.
		float overGround = velocity[1] + (1 + m_fBuoyancy) * gravity * timeSlice;
		float throughWater = overGround - waterSpeed;
		float wetDepth;
		float lift;
		for (index = 0; index < POINTS; index++)
		{
			point = m_aWorldPoints[index];
			if (m_aWater[index] <= point[1])
				continue;

			wetDepth = m_aWater[index] - point[1] + m_fDepthOffset;
			lift += Lift(wetDepth, centreDepth, throughWater) - Lift(wetDepth, centreDepth, overGround);
		}

		// Both changes act at the centre of mass. At the lift points, where some are wet or clamped
		// and some not, one water speed would roll and pitch the hull, which the sea's rise does not.
		float submersion = Math.Clamp(centreDepth / m_fExtent, 0, 1);
		vector water = Vector(0, waterSpeed, 0);
		vector drag = DragChange(velocity - water, step.Pose, submersion, timeSlice) - DragChange(velocity, step.Pose, submersion, timeSlice);
		drag += CapsizedDrag(step, centreWater);
		step.AddImpulse(Vector(0, lift * (1 + m_fBuoyancy) * gravity * timeSlice / POINTS, 0) * mass + drag * mass);
	}

	//------------------------------------------------------------------------------------------------
	//! Apply each lift correction at its lever, with damping relative to the plane's rise at COM.
	protected void ApplyOverPlane(IEntity owner, CBM_VesselStep step, float share)
	{
		// The grid is read while the hull is out of the water too, so its first wet step has a plane
		// and a water speed.
		BaseWorld world = owner.GetWorld();
		ReadPlane(world, step.Pose, step.Center);
		vector plane;
		m_fPlaneHeldSeconds = -1;
		if (!PlaneAt(plane))
			return;

		m_fPlaneHeldSeconds = 0;
		if (!m_bFresh)
			m_fPlaneHeldSeconds = m_fSinceReference;
		if (share <= 0)
			return;

		// The native component lifts and drags only while it counts itself in the water. Out of it,
		// it tests one point a step until one is wet and applies nothing, a flat patch under the
		// whole hull included, so there is nothing of it to give back and the plane acts whole.
		bool nativeInWater = m_Native.IsInWater();
		float waterSpeed;
		if (m_fSinceSpeed <= PLANE_HOLD_SECONDS)
			waterSpeed = share * m_fPlaneSpeed;

		vector centre = step.Pose[3];
		// The centre of mass's depth, as the native component reads it and on the plane. Out of the
		// water it counts as at the surface, where the native query fails.
		float water;
		float nativeCentreDepth = m_fDepthOffset;
		if (nativeInWater)
		{
			water = NativeWater(world, centre);
			if (water != NO_WATER)
				nativeCentreDepth += Math.Max(water - centre[1], 0);
		}
		float planeCentreDepth = Math.Max(plane[0] - centre[1], 0) + m_fDepthOffset;

		vector velocity = step.Velocity;
		float mass = step.Mass;
		float timeSlice = step.Seconds;
		float gravity = -step.Gravity[1];
		float sixth = (1 + m_fBuoyancy) * gravity * timeSlice * mass / POINTS;
		// The lift's speed term, the hull's rise plus a step of the lift's own gravity: over the
		// ground as the native component takes it, and through the water.
		float overGround = velocity[1] + (1 + m_fBuoyancy) * gravity * timeSlice;
		float throughWater = overGround - waterSpeed;
		bool planeWet;
		bool nativeWet;
		float rise;
		float lift;
		float depth;
		vector offset;
		vector point;
		for (int index = 0; index < POINTS; index++)
		{
			offset = m_aPoints[index] - step.Center;
			point = centre + step.Pose[0] * offset[0] + step.Pose[1] * offset[1] + step.Pose[2] * offset[2];
			lift = 0;
			water = plane[0] + plane[1] * offset[0] + plane[2] * offset[2];
			if (water > point[1])
			{
				planeWet = true;
				depth = water - point[1] + m_fDepthOffset;
				lift = Lift(depth, planeCentreDepth, overGround);
				rise += Lift(depth, planeCentreDepth, throughWater) - lift;
			}

			// The native component counts a point wet from any depth, before its depth offset.
			if (nativeInWater)
			{
				water = NativeWater(world, point);
				if (water != NO_WATER && water > point[1])
				{
					nativeWet = true;
					lift -= Lift(water - point[1] + m_fDepthOffset, nativeCentreDepth, overGround);
				}
			}

			if (lift != 0)
				step.AddImpulseAt(centre + (point - centre) * m_fApplyScale, Vector(0, lift * sixth, 0));
		}

		// The drag runs while any point is wet. Its change acts at the centre of mass, as at the points.
		vector drag;
		if (planeWet)
			drag = DragChange(velocity - Vector(0, waterSpeed, 0), step.Pose, Math.Clamp(planeCentreDepth / m_fExtent, 0, 1), timeSlice);
		if (nativeWet)
			drag = drag - DragChange(velocity, step.Pose, Math.Clamp(nativeCentreDepth / m_fExtent, 0, 1), timeSlice);
		if (planeWet)
			drag += CapsizedDrag(step, plane[0]);
		step.AddImpulse(Vector(0, rise * sixth, 0) + drag * mass);
	}

	//------------------------------------------------------------------------------------------------
	//! Reads the grid's water, its rise at the places the grid stood at the last reading once the
	//! sea has moved, as ReadWater does at the points, and fits the plane to the readings.
	protected void ReadPlane(BaseWorld world, vector transform[4], vector center)
	{
		bool overOcean;
		bool inland;
		bool ocean;
		float water;
		vector offset;
		vector place;
		int count = m_aSamples.Count();
		int index;
		for (index = 0; index < count; index++)
		{
			offset = m_aSamples[index] - center;
			place = transform[3] + transform[0] * offset[0] + transform[1] * offset[1] + transform[2] * offset[2];
			m_aSampleWater[index] = NO_WATER;
			if (SurfaceOver(world, place, water, ocean))
			{
				m_aSampleWater[index] = water;
				if (ocean)
					overOcean = true;
				else
					inland = true;
			}

			m_aSampleThere[index] = NO_WATER;
			if (m_aSamplePlaceWater[index] != NO_WATER && SurfaceOver(world, m_aSamplePlaces[index], water, ocean))
				m_aSampleThere[index] = water;
		}

		// A point the query misses even from under it reads the ocean's height while the hull is over
		// the sea, and has no water over a lake or a river, whose level the sea's height is not.
		bool moved;
		bool guarded = world.IsOcean();
		float base;
		float now;
		if (guarded)
		{
			base = world.GetOceanBaseHeight();
			now = world.GetWorldTime();
		}
		for (index = 0; index < count; index++)
		{
			if (overOcean && guarded)
			{
				if (m_aSampleWater[index] == NO_WATER)
				{
					offset = m_aSamples[index] - center;
					place = transform[3] + transform[0] * offset[0] + transform[1] * offset[1] + transform[2] * offset[2];
					m_aSampleWater[index] = world.GetOceanHeight(place[0], place[2]);
				}

				if (m_aSampleThere[index] == NO_WATER && m_aSamplePlaceWater[index] != NO_WATER)
				{
					place = m_aSamplePlaces[index];
					m_aSampleThere[index] = world.GetOceanHeight(place[0], place[2]);
				}
			}

			m_aSampleSuspect[index] = false;
			if (guarded)
			{
				if (m_aSampleWater[index] != NO_WATER && m_Guard.SuspectAt(m_aSampleWater[index], base, now))
				{
					m_aSampleWater[index] = NO_WATER;
					m_aSampleSuspect[index] = true;
				}

				if (m_aSampleThere[index] != NO_WATER && m_Guard.SuspectAt(m_aSampleThere[index], base, now))
					m_aSampleThere[index] = NO_WATER;
			}

			if (m_aSampleThere[index] != NO_WATER && m_aSampleThere[index] != m_aSamplePlaceWater[index])
				moved = true;
		}

		float elapsed = m_fSinceRead;
		if (elapsed > 0 && (moved || elapsed >= STILL_SECONDS))
		{
			float rise;
			float speed;
			int measured;
			for (index = 0; index < count; index++)
			{
				speed = NO_SPEED;
				if (m_aSampleThere[index] != NO_WATER)
				{
					speed = (m_aSampleThere[index] - m_aSamplePlaceWater[index]) / elapsed;
					if (Math.AbsFloat(speed) > WATER_SPEED_LIMIT)
						speed = NO_SPEED;
				}

				if (speed != NO_SPEED)
				{
					rise += speed;
					measured++;
				}

				m_aSampleSpeeds[index] = speed;
				offset = m_aSamples[index] - center;
				m_aSamplePlaces[index] = transform[3] + transform[0] * offset[0] + transform[1] * offset[1] + transform[2] * offset[2];
				m_aSamplePlaceWater[index] = m_aSampleWater[index];
			}

			m_fSinceRead = 0;
			if (measured > 0)
			{
				m_fPlaneSpeed = rise / measured;
				m_fSinceSpeed = 0;
			}
		}

		// A flat-patch reading under part of the hull takes the water the plane carried on from its
		// last fit without one would have there, so the readings outside the patch move the plane
		// as much as they cover, not the whole of it from one end of the hull.
		int fresh;
		int suspects;
		for (index = 0; index < count; index++)
		{
			if (m_aSampleSuspect[index])
				suspects++;
			else if (m_aSampleWater[index] != NO_WATER)
				fresh++;
		}

		m_iPlaneReadings = fresh;
		m_bFresh = false;
		vector carried;
		if (suspects > 0 && ReferenceAt(carried))
		{
			for (index = 0; index < count; index++)
			{
				if (!m_aSampleSuspect[index])
					continue;

				offset = m_aSamples[index] - center;
				m_aSampleWater[index] = carried[0] + carried[1] * offset[0] + carried[2] * offset[2];
			}
		}

		// Least squares about the readings' own mean place, then moved to the centre of mass.
		float n;
		float meanX;
		float meanZ;
		float meanWater;
		for (index = 0; index < count; index++)
		{
			if (m_aSampleWater[index] == NO_WATER)
				continue;

			offset = m_aSamples[index] - center;
			n++;
			meanX += offset[0];
			meanZ += offset[2];
			meanWater += m_aSampleWater[index];
		}

		if (n < 3)
			return;

		meanX /= n;
		meanZ /= n;
		meanWater /= n;
		float xx;
		float zz;
		float xz;
		float xw;
		float zw;
		float x;
		float z;
		for (index = 0; index < count; index++)
		{
			if (m_aSampleWater[index] == NO_WATER)
				continue;

			offset = m_aSamples[index] - center;
			x = offset[0] - meanX;
			z = offset[2] - meanZ;
			water = m_aSampleWater[index] - meanWater;
			xx += x * x;
			zz += z * z;
			xz += x * z;
			xw += x * water;
			zw += z * water;
		}

		// Both slopes need readings spread both ways, over much of the grid: a fit along a line leaves
		// the other slope unknown, and one over a single end of the hull leaves both to its chop.
		float determinant = xx * zz - xz * xz;
		if (xx <= 0 || zz <= 0 || xx < PLANE_SPREAD_SHARE * m_fGridSpreadX * n || zz < PLANE_SPREAD_SHARE * m_fGridSpreadZ * n || determinant <= 0.01 * xx * zz)
			return;

		float across = (xw * zz - zw * xz) / determinant;
		float along = (zw * xx - xw * xz) / determinant;
		vector plane = Vector(meanWater - across * meanX - along * meanZ, across, along);
		m_vPlane = plane;
		m_fSincePlane = 0;
		if (suspects > 0)
			return;

		m_bFresh = true;
		m_vReference = plane;
		m_bReferenceAtSea = !inland;
		m_fSinceReference = 0;
		if (fresh >= count && m_fSinceRate >= PLANE_RATE_SECONDS)
		{
			if (m_fSinceRate <= PLANE_HOLD_SECONDS)
			{
				// Averaged over every rise so far until there are PLANE_WAVE_SECONDS of them.
				float seconds = m_fSinceRate;
				m_fPlaneRate = Math.Clamp((plane[0] - m_fRateHeight) / seconds, -WATER_SPEED_LIMIT, WATER_SPEED_LIMIT);
				m_iRates++;
				float weight = Math.Min(Math.Max(seconds / PLANE_WAVE_SECONDS, 1.0 / m_iRates), 1);
				m_fPlaneMean += (plane[0] - m_fPlaneMean) * weight;
				m_fPlaneVariance += ((plane[0] - m_fPlaneMean) * (plane[0] - m_fPlaneMean) - m_fPlaneVariance) * weight;
				m_fRateVariance += (m_fPlaneRate * m_fPlaneRate - m_fRateVariance) * weight;
			}
			else
			{
				m_fPlaneRate = 0;
			}

			m_fRateHeight = plane[0];
			m_fSinceRate = 0;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The plane now: this step's fit, or while no reading can be fitted the one carried on from the
	//! last fit without a flat-patch reading.
	//! \return false when neither is there
	protected bool PlaneAt(out vector plane)
	{
		if (m_fSincePlane > 0)
			return ReferenceAt(plane);

		plane = m_vPlane;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The last fit without a flat-patch reading carried on to now: its height as a wave at the mean
	//! frequency of the waves under the hull, from its height and rise then about their mean. Its
	//! slopes are held: the chop that turns them is not foreseen.
	//! \return false once that fit is older than PLANE_HOLD_SECONDS, when it read any water but the
	//! sea, or before the first
	protected bool ReferenceAt(out vector plane)
	{
		float held = m_fSinceReference;
		if (held > PLANE_HOLD_SECONDS || !m_bReferenceAtSea)
			return false;

		plane = m_vReference;
		if (held > 0 && m_fPlaneVariance > PLANE_CALM_VARIANCE)
		{
			float frequency = Math.Max(Math.Sqrt(m_fRateVariance / m_fPlaneVariance), PLANE_FREQUENCY_MIN);
			plane[0] = m_fPlaneMean + (m_vReference[0] - m_fPlaneMean) * Math.Cos(frequency * held) + m_fPlaneRate / frequency * Math.Sin(frequency * held);
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The water over a grid point from the query the native component reads: from the point while it
	//! is under the water, otherwise from PLANE_QUERY_DEPTH under it, as the query finds a surface only
	//! from under it.
	//! \param ocean whether the surface found is the sea's
	//! \return false where neither finds a surface
	protected static bool SurfaceOver(BaseWorld world, vector place, out float height, out bool ocean)
	{
		vector surface;
		EWaterSurfaceType surfaceType;
		vector surfaceTransform[4];
		vector surfaceExtents;
		if (!ChimeraWorldUtils.TryGetWaterSurface(world, place, surface, surfaceType, surfaceTransform, surfaceExtents))
		{
			vector deep = Vector(place[0], place[1] - PLANE_QUERY_DEPTH, place[2]);
			if (!ChimeraWorldUtils.TryGetWaterSurface(world, deep, surface, surfaceType, surfaceTransform, surfaceExtents))
				return false;
		}

		height = surface[1];
		ocean = surfaceType == EWaterSurfaceType.WST_OCEAN;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The water the native component reads over a point: the surface the query finds over it, which
	//! it finds only from under the water; a point the query fails at is dry to it.
	//! \return NO_WATER where the query fails
	protected static float NativeWater(BaseWorld world, vector point)
	{
		vector surface;
		EWaterSurfaceType surfaceType;
		vector surfaceTransform[4];
		vector surfaceExtents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, point, surface, surfaceType, surfaceTransform, surfaceExtents))
			return surface[1];

		return NO_WATER;
	}

	//------------------------------------------------------------------------------------------------
	//! Reads the water over the six points and, once the sea has moved, the water's rise at the
	//! places they stood at the last reading: its own vertical speed where it stands, not its rise
	//! along the hull's path over a slope. The engine moves the sea once a frame, so a reading waits
	//! until the water at those places has changed, or long enough to call it still.
	//! \return whether any point is in the water, as the native component wets them
	protected bool ReadWater(BaseWorld world, vector transform[4], vector center)
	{
		bool wet;
		bool moved;
		vector offset;
		vector point;
		float water;
		int index;
		for (index = 0; index < POINTS; index++)
		{
			offset = m_aPoints[index] - center;
			point = transform[3] + transform[0] * offset[0] + transform[1] * offset[1] + transform[2] * offset[2];
			m_aWorldPoints[index] = point;
			if (!WaterHeight(world, point, water) || m_Guard.Suspect(world, water))
				water = NO_WATER;

			m_aWater[index] = water;
			if (water > point[1])
				wet = true;

			m_aThere[index] = NO_WATER;
			if (m_aPlaceWater[index] == NO_WATER || !WaterHeight(world, m_aPlaces[index], water) || m_Guard.Suspect(world, water))
				continue;

			m_aThere[index] = water;
			if (water != m_aPlaceWater[index])
				moved = true;
		}

		float elapsed = m_fSinceRead;
		if (elapsed <= 0 || (!moved && elapsed < STILL_SECONDS))
			return wet;

		float speed;
		for (index = 0; index < POINTS; index++)
		{
			speed = NO_SPEED;
			if (m_aThere[index] != NO_WATER)
			{
				speed = (m_aThere[index] - m_aPlaceWater[index]) / elapsed;
				if (Math.AbsFloat(speed) > WATER_SPEED_LIMIT)
					speed = NO_SPEED;
			}

			m_aSpeeds[index] = speed;
			m_aPlaces[index] = m_aWorldPoints[index];
			m_aPlaceWater[index] = m_aWater[index];
		}

		m_fSinceRead = 0;
		return wet;
	}

	//------------------------------------------------------------------------------------------------
	//! The six points the native buoyancy lifts at, as the engine builds them: the visual bounds
	//! scaled about the model origin and moved by the box offset, one point on each face's normal
	//! through the centre of mass. The size constants of its lift and drag come from the bounds
	//! unscaled. The plane's grid spans the same box at the centre of mass's height: three columns
	//! across, and rows along half the box's width apart, PLANE_ALONG_MAX at most.
	protected void BuildPoints(IEntity owner, vector center)
	{
		vector mins;
		vector maxs;
		owner.GetBounds(mins, maxs);
		vector size = maxs - mins;
		m_fExtent = Math.Clamp((size[0] + size[1] + size[2]) / 3, 0.1, 20);
		m_fLinearShare = 1 - Math.Clamp((0.5 * size.Length() - 1) / 5, 0, 1);
		vector low = Vector(mins[0] * m_vBoxScale[0] + m_vBoxOffset[0], mins[1] * m_vBoxScale[1] + m_vBoxOffset[1], mins[2] * m_vBoxScale[2] + m_vBoxOffset[2]);
		vector high = Vector(maxs[0] * m_vBoxScale[0] + m_vBoxOffset[0], maxs[1] * m_vBoxScale[1] + m_vBoxOffset[1], maxs[2] * m_vBoxScale[2] + m_vBoxOffset[2]);
		m_aPoints = {};
		m_aPoints.Insert(Vector(low[0], center[1], center[2]));
		m_aPoints.Insert(Vector(high[0], center[1], center[2]));
		m_aPoints.Insert(Vector(center[0], low[1], center[2]));
		m_aPoints.Insert(Vector(center[0], high[1], center[2]));
		m_aPoints.Insert(Vector(center[0], center[1], low[2]));
		m_aPoints.Insert(Vector(center[0], center[1], high[2]));
		foreach (vector point : m_aPoints)
		{
			m_aWorldPoints.Insert(point);
			m_aWater.Insert(NO_WATER);
			m_aThere.Insert(NO_WATER);
			m_aPlaces.Insert(point);
			m_aPlaceWater.Insert(NO_WATER);
			m_aSpeeds.Insert(NO_SPEED);
		}

		if (!m_bPlane)
			return;

		float width = high[0] - low[0];
		float length = high[2] - low[2];
		int along = PLANE_ALONG_MAX;
		if (width > 0)
			along = Math.ClampInt(Math.Round(length / (0.5 * width)) + 1, 3, PLANE_ALONG_MAX);

		// Each column stands a third of a row on from the last, so every reading has its own place
		// along the hull and a wave a whole number of rows long does not read alike at every row.
		float step = length / (along * PLANE_ACROSS - 1);
		int position;
		float x;
		float z;
		for (int row = 0; row < along; row++)
		{
			for (int column = 0; column < PLANE_ACROSS; column++)
			{
				position = row * PLANE_ACROSS + column;
				x = low[0] + width * column / (PLANE_ACROSS - 1);
				z = low[2] + step * position;
				m_aSamples.Insert(Vector(x, center[1], z));
				m_aSampleSuspect.Insert(false);
				m_aSampleWater.Insert(NO_WATER);
				m_aSampleThere.Insert(NO_WATER);
				m_aSamplePlaces.Insert(vector.Zero);
				m_aSamplePlaceWater.Insert(NO_WATER);
				m_aSampleSpeeds.Insert(NO_SPEED);
			}
		}

		float meanX;
		float meanZ;
		foreach (vector sample : m_aSamples)
		{
			meanX += sample[0];
			meanZ += sample[2];
		}

		int count = m_aSamples.Count();
		meanX /= count;
		meanZ /= count;
		foreach (vector gridPoint : m_aSamples)
		{
			m_fGridSpreadX += (gridPoint[0] - meanX) * (gridPoint[0] - meanX) / count;
			m_fGridSpreadZ += (gridPoint[2] - meanZ) * (gridPoint[2] - meanZ) / count;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! One point's native lift as a share of its sixth: a quadratic and a linear law in depth, each
	//! clamped, both falling as the hull rises.
	//! \param wetDepth the point's depth plus the depth offset, m
	//! \param centreDepth the centre of mass's depth plus the depth offset, m
	//! \param rise the hull's vertical speed plus the step's gravity term, m/s
	protected float Lift(float wetDepth, float centreDepth, float rise)
	{
		float quadratic = Math.Clamp((wetDepth * wetDepth - rise) / (0.5 * m_fExtent), 0, 1);
		float linear = Math.Clamp((wetDepth + centreDepth - 0.1 * rise) / m_fExtent, 0, 1);
		return (1 - m_fLinearShare) * quadratic + m_fLinearShare * linear;
	}

	//------------------------------------------------------------------------------------------------
	// Inverting a low centre of mass must not reduce horizontal drag just by lifting it out of water.
	protected vector CapsizedDrag(CBM_VesselStep step, float water)
	{
		float inverted = Math.Max(-step.Pose[1][1], 0);
		if (inverted <= 0) return vector.Zero;
		float depth = Math.Max(water - step.Pose[3][1], 0) + m_fDepthOffset;
		float uprightCentreY = step.ModelPose[3][1] + step.Center[1] * step.ModelPose[1].Length();
		float uprightDepth = Math.Max(water - uprightCentreY, 0) + m_fDepthOffset;
		float addedDepth = Math.Max(uprightDepth - depth, 0) * inverted;
		if (addedDepth <= 0) return vector.Zero;
		vector velocity = step.Velocity;
		velocity[1] = 0;
		vector drag = DragChange(velocity, step.Pose, Math.Clamp((depth + addedDepth) / m_fExtent, 0, 1), step.Seconds)
			- DragChange(velocity, step.Pose, Math.Clamp(depth / m_fExtent, 0, 1), step.Seconds);
		drag[1] = 0;
		return drag;
	}

	//------------------------------------------------------------------------------------------------
	//! The native drag's change to a velocity over one step: on each body axis, half its linear
	//! hydrodynamic scale times the submersion squared times the speed times the velocity along
	//! that axis, never more than stops it.
	protected vector DragChange(vector velocity, vector transform[4], float submersion, float timeSlice)
	{
		float rate = 0.5 * submersion * submersion * velocity.Length() * timeSlice;
		vector change;
		vector axis;
		for (int index = 0; index < 3; index++)
		{
			axis = transform[index];
			change = change - axis * (vector.Dot(velocity, axis) * Math.Min(m_vDrag[index] * rate, 1));
		}

		return change;
	}

	//------------------------------------------------------------------------------------------------
	//! Height of the water over a world point: the water surface there, lake, river or sea, or the
	//! ocean's height where no surface is found.
	//! \return false where the world has no water there
	protected static bool WaterHeight(BaseWorld world, vector point, out float height)
	{
		vector surface;
		EWaterSurfaceType surfaceType;
		vector surfaceTransform[4];
		vector surfaceExtents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, point, surface, surfaceType, surfaceTransform, surfaceExtents))
		{
			height = surface[1];
			return true;
		}

		if (world.IsOcean())
		{
			height = world.GetOceanHeight(point[0], point[2]);
			return true;
		}

		return false;
	}
}
