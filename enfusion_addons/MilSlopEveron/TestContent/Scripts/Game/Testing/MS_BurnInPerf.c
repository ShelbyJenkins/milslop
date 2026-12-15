// The same counters describe a single completed frame and the sum of a reporting window.
class MS_BurnInFrame
{
	int WallMs, PhysicsMs, StepMs, Steps, DeckMs, ShipMs, ColliderMs, ColliderReads;
	int DeckRagdolls, DeckBones, HullTerrain, HullRagdoll, HullCharacter, HullVehicle, HullOther;
	float SimulationMs, RenderMs, GpuMs;
	int Profiles;
	// Time from each observed update point to the next, indexed by the earlier point.
	ref array<int> SpanMs = {};

	void MS_BurnInFrame()
	{
		SpanMs.Resize(WorldSystemPoint.AfterPostSimulation + 1);
	}

	void Clear()
	{
		WallMs = 0;
		PhysicsMs = 0;
		StepMs = 0;
		Steps = 0;
		DeckMs = 0;
		ShipMs = 0;
		ColliderMs = 0;
		ColliderReads = 0;
		DeckRagdolls = 0;
		DeckBones = 0;
		HullTerrain = 0;
		HullRagdoll = 0;
		HullCharacter = 0;
		HullVehicle = 0;
		HullOther = 0;
		SimulationMs = 0;
		RenderMs = 0;
		GpuMs = 0;
		Profiles = 0;
		foreach (int point, int ms : SpanMs) SpanMs[point] = 0;
	}

	void Add(MS_BurnInFrame frame)
	{
		WallMs += frame.WallMs;
		PhysicsMs += frame.PhysicsMs;
		StepMs += frame.StepMs;
		Steps += frame.Steps;
		DeckMs += frame.DeckMs;
		ShipMs += frame.ShipMs;
		ColliderMs += frame.ColliderMs;
		ColliderReads += frame.ColliderReads;
		DeckRagdolls += frame.DeckRagdolls;
		DeckBones += frame.DeckBones;
		HullTerrain += frame.HullTerrain;
		HullRagdoll += frame.HullRagdoll;
		HullCharacter += frame.HullCharacter;
		HullVehicle += frame.HullVehicle;
		HullOther += frame.HullOther;
		SimulationMs += frame.SimulationMs;
		RenderMs += frame.RenderMs;
		GpuMs += frame.GpuMs;
		Profiles += frame.Profiles;
		foreach (int point, int ms : frame.SpanMs) SpanMs[point] = SpanMs[point] + ms;
	}

	protected string EngineMs(float total)
	{
		if (!Profiles || total <= 0) return "na";
		return (total / Profiles).ToString(-1, 1);
	}

	// These scopes overlap. Prefer the directly timed operation when it accounts for half the frame.
	protected string Lead(int frames, bool window)
	{
		float half = WallMs * 0.5;
		if (DeckMs >= half) return "deck_ragdoll";
		if (ColliderMs >= half) return "ragdoll_collider_lookup";
		if (ShipMs >= half) return "ship_motion";
		if (StepMs >= half) return "physics_substep";
		if (PhysicsMs >= half) return "physics";
		int longest;
		foreach (int point, int ms : SpanMs)
		{
			if (ms > SpanMs[longest]) longest = point;
		}
		if (SpanMs[longest] >= half) return "after_" + typename.EnumToString(WorldSystemPoint, longest);
		// Render and GPU work is pipelined. Engine profiler readings can describe an earlier frame.
		if (window && WallMs >= 1000 && Profiles)
		{
			float engineHalf = half * Profiles / frames;
			if (GpuMs >= engineHalf && GpuMs >= RenderMs && GpuMs >= SimulationMs) return "gpu";
			if (RenderMs >= engineHalf && RenderMs >= SimulationMs) return "render";
			if (SimulationMs >= engineHalf) return "simulation";
		}
		return "unattributed";
	}

	string Describe(int frames, bool window)
	{
		float perFrame = 1.0 / frames;
		string perStep = "na";
		if (Steps > 0) perStep = (PhysicsMs / (float)Steps).ToString(-1, 2);
		string timing = string.Format("lead=%1 frame_ms=%2 physics_ms=%3 steps=%4 physics_ms_step=%5 sim_to_post_ms=%6 deck_ragdoll_ms=%7 ship_motion_ms=%8 collider_lookup_ms=%9",
			Lead(frames, window), (WallMs * perFrame).ToString(-1, 1), (PhysicsMs * perFrame).ToString(-1, 1), (Steps * perFrame).ToString(-1, 2), perStep,
			(StepMs * perFrame).ToString(-1, 2), (DeckMs * perFrame).ToString(-1, 2), (ShipMs * perFrame).ToString(-1, 2), (ColliderMs * perFrame).ToString(-1, 2));
		string counts = string.Format(" collider_reads=%1 deck_ragdolls=%2 deck_bones=%3 hull_terrain=%4 hull_ragdoll=%5 hull_character=%6 hull_vehicle=%7 hull_other=%8",
			ColliderReads, (DeckRagdolls * perFrame).ToString(-1, 1), (DeckBones * perFrame).ToString(-1, 1), HullTerrain, HullRagdoll, HullCharacter, HullVehicle, HullOther);
		string spans;
		foreach (int point, int ms : SpanMs)
		{
			if (ms > 0) spans += string.Format(" after_%1_ms=%2", typename.EnumToString(WorldSystemPoint, point), (ms * perFrame).ToString(-1, 2));
		}
		return timing + counts + string.Format(" sim_ms=%1 render_ms=%2 gpu_ms=%3", EngineMs(SimulationMs), EngineMs(RenderMs), EngineMs(GpuMs)) + spans;
	}
}

class MS_BurnInPerf
{
	static MS_BurnInPerf Active;
	ref MS_BurnInFrame Frame = new MS_BurnInFrame();
	protected ref MS_BurnInFrame m_Total = new MS_BurnInFrame();
	protected ref MS_BurnInFrame m_Peak = new MS_BurnInFrame();
	protected MS_DeploymentStateComponent m_State;
	protected IEntity m_Cessna;
	protected int m_iFlightStart;
	protected vector m_vLaunchDirection;
	protected float m_fLaunchHeight;
	protected int m_iFrameStart = -1;
	protected int m_iPhysicsStart = -1;
	int StepStart = -1;
	protected int m_iPeakAt, m_iFrames, m_iSequence, m_iPhase;
	int WindowId;
	protected int m_iMostContacts;
	protected IEntity m_BusiestHull;
	protected string m_sArena, m_sPair, m_sBusiestHull, m_sDeckHull;
	protected float m_fContactDistance;
	protected bool m_bTimingDeck;
	protected int m_iMarkAt = -1;
	protected WorldSystemPoint m_eMarkPoint;

	void Point(WorldSystemPoint point)
	{
		int now = System.GetTickCount();
		// The span ending at a frame's first point belongs to the frame being finished.
		Mark(point, now);
		switch (point)
		{
			case WorldSystemPoint.FrameStartBegin: NextFrame(now); break;
			case WorldSystemPoint.BeforePhysics: m_iPhysicsStart = now; break;
			case WorldSystemPoint.SimulatePhysics: Frame.Steps++; break;
			case WorldSystemPoint.PostSimulatePhysics:
				if (StepStart >= 0) Frame.StepMs += now - StepStart;
				StepStart = -1;
				break;
			case WorldSystemPoint.AfterPhysics:
				if (m_iPhysicsStart >= 0) Frame.PhysicsMs += now - m_iPhysicsStart;
				m_iPhysicsStart = -1;
				break;
		}
	}

	void Mark(WorldSystemPoint point, int now)
	{
		if (m_iMarkAt >= 0) Frame.SpanMs[m_eMarkPoint] = Frame.SpanMs[m_eMarkPoint] + now - m_iMarkAt;
		m_eMarkPoint = point;
		m_iMarkAt = now;
	}

	protected void NextFrame(int now)
	{
		if (m_iFrameStart >= 0)
		{
			Frame.WallMs = now - m_iFrameStart;
			ProfileData data = System.GetProfileData();
			if (data)
			{
				Frame.Profiles = 1;
				Frame.SimulationMs = data.SimulationTimeMs;
				Frame.RenderMs = data.RenderTimeMs;
				Frame.GpuMs = data.GPUTimeMs;
			}
			m_Total.Add(Frame);
			m_iFrames++;
			if (Frame.WallMs > m_Peak.WallMs)
			{
				ref MS_BurnInFrame spare = m_Peak;
				m_Peak = Frame;
				Frame = spare;
				m_iPeakAt = now;
			}
		}
		Frame.Clear();
		m_iFrameStart = now;
		if (!m_State) m_State = MS_DeploymentStateComponent.GetInstance();
		int sequence, phase;
		string arena;
		if (m_State)
		{
			sequence = m_State.GetMatchSequence();
			phase = m_State.GetMatchPhase();
			arena = m_State.GetMatchArenaId();
		}
		if (m_Total.WallMs >= 5000 || sequence != m_iSequence || phase != m_iPhase || arena != m_sArena)
			Flush(now);
		if (sequence != m_iSequence || phase != m_iPhase)
			m_iFlightStart = 0;
		m_iSequence = sequence;
		m_iPhase = phase;
		m_sArena = arena;
		if (arena == "favorite-movie" && phase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE && m_iFlightStart >= 0 && System.IsCLIParam("msCheckCessna"))
			CheckCessna(now);
	}

	protected void CheckCessna(int now)
	{
		ChimeraCharacter pilot = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		BaseCompartmentSlot seat;
		if (pilot && pilot.GetCompartmentAccessComponent())
			seat = pilot.GetCompartmentAccessComponent().GetCompartment();
		IEntity plane;
		RplComponent rpl;
		if (seat && seat.IsPiloting()) plane = seat.GetVehicle();
		if (plane) rpl = RplComponent.Cast(plane.FindComponent(RplComponent));
		if (!rpl || !rpl.IsOwner() || !plane.GetPhysics())
		{
			if (m_iFlightStart)
			{
				PrintFormat("MS_CESSNA_CHECK seq=%1 pass=0 reason=lost_pilot_control", m_iSequence);
				m_iFlightStart = -1;
			}
			return;
		}

		vector pose[4];
		plane.GetPhysics().GetWorldTransform(pose);
		vector velocity = plane.GetPhysics().GetVelocity();
		if (!m_iFlightStart)
		{
			if (!plane.GetPrefabData().GetPrefabName().EndsWith("/MS_Cessna172Armed.et")) return;
			if (vector.Dot(velocity, pose[2]) < 30) return;
			m_Cessna = plane;
			m_iFlightStart = now;
			m_vLaunchDirection = pose[2];
			m_fLaunchHeight = pose[3][1];
		}

		// A dive can restore speed without restoring forward flight.
		float forward = vector.Dot(velocity, m_vLaunchDirection);
		float climb = pose[3][1] - m_fLaunchHeight;
		bool flying = plane == m_Cessna && forward >= 30 && climb >= -10;
		if (flying && now - m_iFlightStart < 5000) return;
		PrintFormat("MS_CESSNA_CHECK seq=%1 pass=%2 elapsed_ms=%3 forward_mps=%4 climb_m=%5", m_iSequence, flying, now - m_iFlightStart, forward, climb);
		m_iFlightStart = -1;
	}

	void Flush(int now)
	{
		if (!m_iFrames || !m_Total.WallMs) return;
		string kind = "baseline";
		if (m_Total.WallMs >= 25 * m_iFrames) kind = "slow";
		else if (m_Peak.WallMs >= 100) kind = "hitch";
		float serverSeconds = -1;
		if (GetGame()) serverSeconds = MS_DeploymentStateComponent.GetSynchronizedTimeSeconds();
		string context = string.Format("MS_BURNIN_PERF event=%1 seq=%2 arena=%3 phase=%4 server_s=%5", kind, m_iSequence, m_sArena,
			typename.EnumToString(MS_EMatchPhase, m_iPhase), serverSeconds.ToString(-1, 2));
		string hulls = m_sPair;
		if (m_iMostContacts > 0) hulls += string.Format(" busiest_hull=%1 contacts_on_hull=%2", m_sBusiestHull, m_iMostContacts);
		if (m_sDeckHull != "") hulls += " sampled_ragdoll_hull=" + m_sDeckHull;
		PrintFormat("%1 sample=mean frames=%2 peak_ms=%3 %4%5", context, m_iFrames, m_Peak.WallMs, m_Total.Describe(m_iFrames, true), hulls);
		if (kind != "baseline") PrintFormat("%1 sample=peak ago_ms=%2 %3", context, now - m_iPeakAt, m_Peak.Describe(1, false));
		m_Total.Clear();
		m_Peak.Clear();
		m_iFrames = 0;
		WindowId++;
		m_iMostContacts = 0;
		m_BusiestHull = null;
		m_sDeckHull = "";
		m_sPair = "";
	}

	// DropEnded also runs inside the frame and step hooks. Time the outermost call once.
	static int BeginDeck(bool hasWork)
	{
		if (!Active || !hasWork || Active.m_bTimingDeck) return -1;
		Active.m_bTimingDeck = true;
		return System.GetTickCount();
	}

	static void EndDeck(int start)
	{
		if (start < 0) return;
		Active.Frame.DeckMs += System.GetTickCount(start);
		Active.m_bTimingDeck = false;
	}

	protected string EntityLabel(IEntity entity)
	{
		if (!entity) return "terrain";
		if (entity.GetName() != "") return entity.GetName();
		if (entity.GetVObject()) return entity.GetVObject().GetResourceName();
		EntityPrefabData prefab = entity.GetPrefabData();
		if (prefab) return prefab.GetPrefabName();
		return entity.Type().ToString();
	}

	void DeckLink(IEntity ship, int bones)
	{
		Frame.DeckRagdolls++;
		Frame.DeckBones += bones;
		if (m_sDeckHull == "") m_sDeckHull = EntityLabel(ship);
	}

	void HullContact(IEntity hull, IEntity other, Contact contact, inout int hits)
	{
		if (!contact || (other && other.GetRootParent() == hull)) return;
		Physics body = hull.GetPhysics();
		bool first = contact.Physics1 == body;
		if (!body || (!first && contact.Physics2 != body)) return;
		ChimeraCharacter character = ChimeraCharacter.Cast(other);
		if (!other || GenericTerrainEntity.Cast(other)) Frame.HullTerrain++;
		else if (character && character.GetAnimationComponent() && character.GetAnimationComponent().IsRagdollActive()) Frame.HullRagdoll++;
		else if (character) Frame.HullCharacter++;
		else if (Vehicle.Cast(other)) Frame.HullVehicle++;
		else Frame.HullOther++;
		hits++;
		if (hits > m_iMostContacts)
		{
			m_iMostContacts = hits;
			if (m_BusiestHull != hull) m_sBusiestHull = EntityLabel(hull);
			m_BusiestHull = hull;
		}
		if (m_sPair != "" && contact.Distance >= m_fContactDistance) return;
		m_fContactDistance = contact.Distance;
		int hullShape = contact.ShapeIndex1;
		int otherShape = contact.ShapeIndex2;
		if (!first)
		{
			hullShape = contact.ShapeIndex2;
			otherShape = contact.ShapeIndex1;
		}
		m_sPair = string.Format(" deepest_hull=%1 hull_shape=%2 other=%3 other_shape=%4 distance_m=%5",
			EntityLabel(hull), hullShape, EntityLabel(other), otherShape, contact.Distance.ToString(-1, 3));
	}
}

modded class FuelConsumptionSystem
{
	protected ref MS_BurnInPerf m_BurnInPerf;
	protected bool m_bBurnInChecked;

	// Fire damage observes FrameStart, BeforeFixedFrame and PostFrame, which Catalina adds there.
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		if (!System.IsCLIParam("msBurnInPerf")) return;
		outInfo.AddPoint(WorldSystemPoint.Frame);
		outInfo.AddPoint(WorldSystemPoint.AfterPostSimulation);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (!m_bBurnInChecked && args.GetPoint() == WorldSystemPoint.FrameStartBegin && GetGame() && GetWorld() == GetGame().GetWorld())
		{
			m_bBurnInChecked = true;
			if (System.IsCLIParam("msBurnInPerf"))
			{
				m_BurnInPerf = new MS_BurnInPerf();
				MS_BurnInPerf.Active = m_BurnInPerf;
			}
		}
		if (m_BurnInPerf) m_BurnInPerf.Point(args.GetPoint());
		// Vanilla would update fuel again at the points added above.
		if (args.GetPoint() == WorldSystemPoint.Frame || args.GetPoint() == WorldSystemPoint.AfterPostSimulation) return;
		super.OnUpdatePoint(args);
	}

	override protected void OnStopped()
	{
		if (m_BurnInPerf)
		{
			m_BurnInPerf.Flush(System.GetTickCount());
			m_BurnInPerf = null;
		}
		m_bBurnInChecked = false;
		super.OnStopped();
	}
}

// Catalina orders this callback after vehicle and ragdoll systems. The next post-simulate
// point brackets entity simulation callbacks and native physics integration together.
modded class FireDamageSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		WorldSystemPoint point = args.GetPoint();
		bool traced = MS_BurnInPerf.Active && GetWorld() == GetGame().GetWorld();
		if (traced && (point == WorldSystemPoint.FrameStart || point == WorldSystemPoint.BeforeFixedFrame || point == WorldSystemPoint.PostFrame))
			MS_BurnInPerf.Active.Mark(point, System.GetTickCount());
		super.OnUpdatePoint(args);
		if (traced && point == WorldSystemPoint.SimulatePhysics)
			MS_BurnInPerf.Active.StepStart = System.GetTickCount();
	}
}

modded class CBM_DeckRagdoll
{
	override static CBM_DeckRagdoll Link(CBM_DeckRagdoll current, notnull ChimeraCharacter character)
	{
		int start = MS_BurnInPerf.BeginDeck(true);
		CBM_DeckRagdoll link = super.Link(current, character);
		MS_BurnInPerf.EndDeck(start);
		return link;
	}

	override static void DropEnded()
	{
		int start = MS_BurnInPerf.BeginDeck(!s_aRagdolls.IsEmpty());
		super.DropEnded();
		MS_BurnInPerf.EndDeck(start);
	}

	override static void Frame(World world, float timeSlice)
	{
		int start = MS_BurnInPerf.BeginDeck(!s_aRagdolls.IsEmpty());
		super.Frame(world, timeSlice);
		MS_BurnInPerf.EndDeck(start);
		if (!MS_BurnInPerf.Active || world != GetGame().GetWorld()) return;
		foreach (CBM_DeckRagdoll link : s_aRagdolls)
		{
			IEntity ship = link.GetShip();
			if (link.m_bStarted && ship) MS_BurnInPerf.Active.DeckLink(ship, link.m_aBones.Count());
		}
	}

	override static void BeforeStep(World world)
	{
		int start = MS_BurnInPerf.BeginDeck(!s_aRagdolls.IsEmpty());
		super.BeforeStep(world);
		MS_BurnInPerf.EndDeck(start);
	}

	override static void AfterStep(World world)
	{
		int start = MS_BurnInPerf.BeginDeck(!s_aRagdolls.IsEmpty());
		super.AfterStep(world);
		MS_BurnInPerf.EndDeck(start);
	}

	override static void Felt(IEntity character, notnull Contact contact)
	{
		int start = MS_BurnInPerf.BeginDeck(!s_aRagdolls.IsEmpty());
		super.Felt(character, contact);
		MS_BurnInPerf.EndDeck(start);
	}
}

modded class CBM_ShipMotionComponent
{
	protected int m_iBurnInWindow = -1;
	protected int m_iBurnInHits;

	override static void StepAll(World world, int serial, float dt)
	{
		int start = -1;
		if (MS_BurnInPerf.Active && !s_Hulls.IsEmpty()) start = System.GetTickCount();
		super.StepAll(world, serial, dt);
		if (start >= 0) MS_BurnInPerf.Active.Frame.ShipMs += System.GetTickCount(start);
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		super.EOnContact(owner, other, contact);
		if (!MS_BurnInPerf.Active) return;
		if (m_iBurnInWindow != MS_BurnInPerf.Active.WindowId)
		{
			m_iBurnInWindow = MS_BurnInPerf.Active.WindowId;
			m_iBurnInHits = 0;
		}
		MS_BurnInPerf.Active.HullContact(owner, other, contact, m_iBurnInHits);
	}
}

modded class LLG_RagdollBones
{
	override protected static int CountBodies(ChimeraCharacter character)
	{
		int start = -1;
		if (MS_BurnInPerf.Active) start = System.GetTickCount();
		int bodies = super.CountBodies(character);
		if (start >= 0)
		{
			MS_BurnInPerf.Active.Frame.ColliderMs += System.GetTickCount(start);
			MS_BurnInPerf.Active.Frame.ColliderReads++;
		}
		return bodies;
	}
}
