// Native movement replication rounds a copy's height to 2 cm levels, so a slowly rising or
// sinking body draws as a pulse of 2 cm steps on clients. Each change of level marks the moment
// the server's height crossed a rounding boundary; the copy is drawn along the line fitted
// through the recent crossings, held near the received level. Only copies at the water's
// surface are drawn this way.
class NS_ProxyHeightTrack
{
	IEntity m_Entity;
	RplComponent m_Replication;
	// A vehicle passes to its driver's client.
	bool m_bOwnerChanges;
	bool m_bInWater;
	float m_fNextWaterCheck;
	float m_fSeenRaw;
	bool m_bVoted;
	bool m_bNative;
	float m_fHold;
	float m_fLastRaw;
	float m_fSlope;
	float m_fDrawn;
	bool m_bStarted;
	ref array<float> m_aCrossTimes = {};
	ref array<float> m_aCrossValues = {};
}

class NS_ProxyHeightSmoother
{
	// Height step of the native movement codec.
	protected static const float STEP = 0.02;
	protected static const float HALF = 0.01;
	protected static const float SAME_BOUNDARY = 0.001;
	protected static const float FIT_SECONDS = 1.5;
	protected static const float EASE_SECONDS = 0.1;
	protected static const float RECOVER_SPEED = 0.15;
	// A larger jump is a teleport or a change of water body.
	protected static const float RESET_DISTANCE = 0.5;
	protected static const float WATER_CHECK_SECONDS = 0.5;
	// A copy is drawn 0.15 s behind the waves it is compared with.
	protected static const float WATER_MARGIN = 0.5;
	// A drawn height this close to the received one is drawn as received, unwritten.
	protected static const float SETTLED_DISTANCE = 0.0005;
	// Held heights within this share of a level count as on it.
	protected static const float LEVEL_TOLERANCE = 0.005;
	protected static ref array<ref NS_ProxyHeightTrack> s_aTracks = {};

	static void Register(IEntity entity, bool ownerChanges = false)
	{
		foreach (NS_ProxyHeightTrack existing : s_aTracks)
		{
			if (existing.m_Entity == entity)
				return;
		}
		NS_ProxyHeightTrack track = new NS_ProxyHeightTrack();
		track.m_Entity = entity;
		track.m_bOwnerChanges = ownerChanges;
		s_aTracks.Insert(track);
	}

	// Runs after the native consumer has placed every copy for this frame.
	static void Apply(World world, float timeSlice)
	{
		if (s_aTracks.IsEmpty() || !world)
			return;
		float now = world.GetWorldTime() * 0.001;
		for (int index = s_aTracks.Count() - 1; index >= 0; index--)
		{
			NS_ProxyHeightTrack track = s_aTracks[index];
			IEntity entity = track.m_Entity;
			// A deleted entity's reference empties; one awaiting deletion goes at its next check.
			if (!entity)
			{
				s_aTracks.Remove(index);
				continue;
			}
			if (now >= track.m_fNextWaterCheck)
			{
				if (entity.IsDeleted())
				{
					s_aTracks.Remove(index);
					continue;
				}
				if (!track.m_Replication)
					track.m_Replication = RplComponent.Cast(entity.FindComponent(RplComponent));
				// Nothing places a body without replication from the network.
				if (!track.m_Replication)
				{
					s_aTracks.Remove(index);
					continue;
				}
				// Spread the checks of copies that arrived together over the interval.
				track.m_fNextWaterCheck = now + WATER_CHECK_SECONDS * (0.5 + Math.RandomFloat01());
				track.m_bInWater = track.m_Replication.IsProxy() && !track.m_Replication.IsOwnerProxy() && AtSurface(world, entity);
			}
			// The driver's client simulates its own vehicle from the frame it takes the wheel.
			if (!track.m_bInWater || (track.m_bOwnerChanges && track.m_Replication.IsOwnerProxy()))
			{
				track.m_bStarted = false;
				continue;
			}
			float raw = entity.GetOrigin()[1];
			// Native movement holds a copy still only on a level; a body another add-on draws
			// from exact poses holds still off them, and is left alone.
			if (raw != track.m_fSeenRaw)
			{
				track.m_bVoted = false;
			}
			else if (!track.m_bVoted)
			{
				track.m_bNative = OnLevel(raw);
				track.m_bVoted = true;
			}
			track.m_fSeenRaw = raw;
			if (!track.m_bNative)
			{
				track.m_bStarted = false;
				continue;
			}
			// A settled copy with no recent crossings stays where it is placed.
			if (track.m_bStarted && raw == track.m_fDrawn && raw == track.m_fLastRaw && track.m_aCrossTimes.IsEmpty())
				continue;
			float drawn = Step(track, raw, now, timeSlice);
			if (Math.AbsFloat(drawn - raw) < SETTLED_DISTANCE)
			{
				track.m_fDrawn = raw;
				continue;
			}
			vector transform[4];
			entity.GetWorldTransform(transform);
			vector origin = transform[3];
			origin[1] = drawn;
			transform[3] = origin;
			entity.SetWorldTransform(transform);
		}
	}

	// The water's surface lies within the body's bounds.
	protected static bool AtSurface(World world, IEntity entity)
	{
		vector origin = entity.GetOrigin();
		vector surface;
		EWaterSurfaceType surfaceType;
		if (!NS_CurrentComponent.QueryWaterSurface(world, origin, surface, surfaceType))
			return false;
		float height = surface[1];
		if (surfaceType == EWaterSurfaceType.WST_OCEAN)
			height = world.GetOceanHeight(origin[0], origin[2]);
		vector mins;
		vector maxs;
		entity.GetWorldBounds(mins, maxs);
		return height >= mins[1] - WATER_MARGIN && height <= maxs[1] + WATER_MARGIN;
	}

	protected static bool OnLevel(float height)
	{
		float levels = height / STEP;
		return Math.AbsFloat(levels - Math.Round(levels)) < LEVEL_TOLERANCE;
	}

	protected static float Step(NS_ProxyHeightTrack track, float raw, float now, float timeSlice)
	{
		if (!track.m_bStarted || Math.AbsFloat(raw - track.m_fDrawn) > RESET_DISTANCE)
		{
			track.m_bStarted = true;
			track.m_fHold = raw;
			track.m_fLastRaw = raw;
			track.m_fSlope = 0;
			track.m_fDrawn = raw;
			track.m_aCrossTimes.Clear();
			track.m_aCrossValues.Clear();
			return raw;
		}
		float offset = raw - track.m_fHold;
		// A held state sits exactly on its level.
		if (raw == track.m_fLastRaw)
		{
			track.m_fHold = raw;
		}
		else if (Math.AbsFloat(offset) >= HALF)
		{
			float levels = Math.Round(offset / STEP);
			if (levels == 0)
			{
				if (offset > 0)
					levels = 1;
				else
					levels = -1;
			}
			float next = track.m_fHold + levels * STEP;
			float boundary = (track.m_fHold + next) * 0.5;
			int count = track.m_aCrossValues.Count();
			// Bobbing across the boundary just crossed says nothing about the drift.
			if (count == 0 || Math.AbsFloat(boundary - track.m_aCrossValues[count - 1]) > SAME_BOUNDARY)
			{
				// A crossing against the fitted drift means the motion turned: start a new fit.
				if (count > 0 && (boundary - track.m_aCrossValues[count - 1]) * track.m_fSlope < 0)
				{
					track.m_aCrossTimes.Clear();
					track.m_aCrossValues.Clear();
				}
				track.m_aCrossTimes.Insert(now);
				track.m_aCrossValues.Insert(boundary);
			}
			track.m_fHold = next;
		}
		track.m_fLastRaw = raw;
		// Keep the crossings of the last FIT_SECONDS, and at least two.
		while (track.m_aCrossTimes.Count() > 2 && now - track.m_aCrossTimes[0] > FIT_SECONDS)
		{
			track.m_aCrossTimes.RemoveOrdered(0);
			track.m_aCrossValues.RemoveOrdered(0);
		}
		// No new crossing for a whole fit: the drift has stopped, so the received level is drawn.
		int kept = track.m_aCrossTimes.Count();
		if (kept > 0 && now - track.m_aCrossTimes[kept - 1] > FIT_SECONDS)
		{
			track.m_aCrossTimes.Clear();
			track.m_aCrossValues.Clear();
		}
		float target = Math.Clamp(Fit(track, now, raw), track.m_fHold - STEP, track.m_fHold + STEP);
		float share = Math.Clamp(timeSlice / EASE_SECONDS, 0, 1);
		track.m_fDrawn = track.m_fDrawn + (target - track.m_fDrawn) * share;
		// More than a level off the received height: return at a capped rate instead of snapping.
		float limited = Math.Clamp(track.m_fDrawn, track.m_fHold - STEP, track.m_fHold + STEP);
		float recover = RECOVER_SPEED * timeSlice;
		track.m_fDrawn = Math.Clamp(limited, track.m_fDrawn - recover, track.m_fDrawn + recover);
		return track.m_fDrawn;
	}

	// The least-squares line through the kept crossings, read at now.
	protected static float Fit(NS_ProxyHeightTrack track, float now, float raw)
	{
		int count = track.m_aCrossTimes.Count();
		track.m_fSlope = 0;
		if (count == 0)
			return raw;
		float meanTime = 0;
		float meanValue = 0;
		for (int index = 0; index < count; index++)
		{
			meanTime += track.m_aCrossTimes[index];
			meanValue += track.m_aCrossValues[index];
		}
		meanTime = meanTime / count;
		meanValue = meanValue / count;
		float spread = 0;
		float joint = 0;
		for (int point = 0; point < count; point++)
		{
			float span = track.m_aCrossTimes[point] - meanTime;
			spread += span * span;
			joint += span * (track.m_aCrossValues[point] - meanValue);
		}
		if (spread <= 0)
			return meanValue;
		track.m_fSlope = joint / spread;
		return meanValue + track.m_fSlope * (now - meanTime);
	}
}

// Entity events cannot follow the native consumer, which places copies at FrameStartBegin.
// MotorExhaustSystem is a script system in the base world config that runs on clients.
modded class MotorExhaustSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.FrameStart);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.FrameStart)
		{
			NS_ProxyHeightSmoother.Apply(GetWorld(), args.GetTimeSliceSeconds());
			NS_BeachBallComponent.DrawVehicleHits(args.GetTimeSliceSeconds());
			return;
		}
		super.OnUpdatePoint(args);
	}
}

// Client copies of every vehicle with scripted buoyancy, from any add-on, are smoothed.
modded class SCR_VehicleBuoyancyComponent
{
	void SCR_VehicleBuoyancyComponent(IEntityComponentSource src, IEntity ent, IEntity parent)
	{
		if (Replication.IsClient())
			NS_ProxyHeightSmoother.Register(ent, true);
	}
}
