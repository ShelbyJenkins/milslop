class MS_ServerHealthLogger
{
	protected static MS_ServerHealthLogger s_Current;
	protected static const int FRAME_OVERFLOW_MS = 1000;
	protected MS_HostComponent m_Host;
	protected BaseWorld m_World;
	protected int m_iIntervalMs;
	protected int m_iWindowStarted;
	protected int m_iPreviousFrame;
	protected bool m_bHasFrame;
	protected int m_iFrames;
	protected int m_iFrameTotalMs;
	protected int m_iFrameMaxMs;
	// One-millisecond buckets keep memory fixed even with a long log interval.
	protected ref array<int> m_aFrameHistogram = {};
	protected int m_iPhysicsStarted = -1;
	protected int m_iPhysicsSamples;
	protected int m_iPhysicsTotalMs;
	protected int m_iPhysicsMaxMs;

	void MS_ServerHealthLogger(MS_HostComponent host, int intervalSeconds)
	{
		m_Host = host;
		m_World = host.GetOwner().GetWorld();
		m_iIntervalMs = intervalSeconds * 1000;
		m_aFrameHistogram.Resize(FRAME_OVERFLOW_MS + 1);
		s_Current = this;
	}

	void Stop()
	{
		if (s_Current == this) s_Current = null;
		m_Host = null;
		m_World = null;
	}

	static void Sample(BaseWorld world, WorldSystemPoint point)
	{
		if (!s_Current || s_Current.m_World != world) return;
		int now = System.GetTickCount();
		if (point == WorldSystemPoint.FrameStartBegin)
			s_Current.RecordFrame(now);
		else if (!s_Current.m_bHasFrame)
			return;
		else if (point == WorldSystemPoint.BeforePhysics)
			s_Current.m_iPhysicsStarted = now;
		else if (point == WorldSystemPoint.AfterPhysics && s_Current.m_iPhysicsStarted != -1)
		{
			int elapsed = now - s_Current.m_iPhysicsStarted;
			s_Current.m_iPhysicsTotalMs += elapsed;
			s_Current.m_iPhysicsMaxMs = Math.Max(s_Current.m_iPhysicsMaxMs, elapsed);
			s_Current.m_iPhysicsSamples++;
			s_Current.m_iPhysicsStarted = -1;
		}
	}

	protected void RecordFrame(int now)
	{
		// Host startup can happen mid-frame; sample only complete frame intervals.
		if (!m_bHasFrame)
		{
			m_bHasFrame = true;
			ResetWindow(now);
			return;
		}
		int elapsed = now - m_iPreviousFrame;
		m_iPreviousFrame = now;
		if (elapsed < 0) return;
		m_iFrames++;
		m_iFrameTotalMs += elapsed;
		m_iFrameMaxMs = Math.Max(m_iFrameMaxMs, elapsed);
		int bucket = Math.Min(elapsed, FRAME_OVERFLOW_MS);
		m_aFrameHistogram[bucket] = m_aFrameHistogram[bucket] + 1;
		if (now - m_iWindowStarted < m_iIntervalMs) return;
		WriteLine(now);
		ResetWindow(now);
	}

	protected string FrameP95()
	{
		int target = Math.Ceil(m_iFrames * 0.95);
		int cumulative;
		for (int ms = 0; ms <= FRAME_OVERFLOW_MS; ms++)
		{
			cumulative += m_aFrameHistogram[ms];
			if (cumulative < target) continue;
			if (ms == FRAME_OVERFLOW_MS) return "1000+";
			return ms.ToString();
		}
		return "na";
	}

	protected void WriteLine(int now)
	{
		if (!m_Host || !m_World) return;
		float fps = 1000.0 * m_iFrames / Math.Max(1, m_iFrameTotalMs);
		string physics = "na";
		if (m_iPhysicsSamples > 0)
		{
			float mean = m_iPhysicsTotalMs / (float)m_iPhysicsSamples;
			physics = mean.ToString(-1, 1) + "/" + m_iPhysicsMaxMs.ToString();
		}
		array<IEntity> activeEntities = {};
		m_World.GetActiveEntities(activeEntities);
		int activeAI;
		AIWorld ai = GetGame().GetAIWorld();
		if (ai) activeAI = ai.GetCurrentNumOfActiveAIs();
		float seconds = (now - m_iWindowStarted) * 0.001;
		string timing = string.Format("MS_HEALTH fps=%1 frame_ms=%2/%3 phys_ms=%4 sample_s=%5",
			fps.ToString(-1, 1), FrameP95(), m_iFrameMaxMs, physics, seconds.ToString(-1, 1));
		string counts = string.Format(" mem_mb=%1 active_ent=%2 dyn_bodies=%3 ai_active=%4",
			System.MemoryAllocationKB() / 1024, activeEntities.Count(), PhysicsWorld.GetNumDynamicBodies(m_Host.GetOwner()), activeAI);
		m_Host.WriteHealthLine(timing + counts);
	}

	protected void ResetWindow(int now)
	{
		m_iWindowStarted = now;
		m_iPreviousFrame = now;
		m_iFrames = 0;
		m_iFrameTotalMs = 0;
		m_iFrameMaxMs = 0;
		for (int index = 0; index < m_aFrameHistogram.Count(); index++)
			m_aFrameHistogram[index] = 0;
		m_iPhysicsSamples = 0;
		m_iPhysicsTotalMs = 0;
		m_iPhysicsMaxMs = 0;
	}
}

// This system is present in the standard game world. Do not forward the added
// observation points: vanilla updates fuel unconditionally on every call.
modded class FuelConsumptionSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.FrameStartBegin);
		outInfo.AddPoint(WorldSystemPoint.BeforePhysics);
		outInfo.AddPoint(WorldSystemPoint.AfterPhysics);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		WorldSystemPoint point = args.GetPoint();
		if (point == WorldSystemPoint.FrameStartBegin || point == WorldSystemPoint.BeforePhysics || point == WorldSystemPoint.AfterPhysics)
		{
			MS_ServerHealthLogger.Sample(GetWorld(), point);
			return;
		}
		super.OnUpdatePoint(args);
	}
}
