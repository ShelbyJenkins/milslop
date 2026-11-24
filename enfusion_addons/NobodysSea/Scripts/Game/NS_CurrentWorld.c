// One runtime per world owns discovery, water caches and physics scheduling.
class NS_CurrentWorld
{
	protected static ref array<ref NS_CurrentWorld> s_Worlds = {};
	protected static const float DEPTH_SETTLE_SECONDS = 2;
	protected static const int SWIMMER_RETRY_STEPS = 8;
	BaseWorld m_World;
	NS_CurrentComponent Owner;
	ref array<NS_CurrentComponent> Sources = {};
	ref array<ref NS_CurrentTarget> m_aWetTargets = {};
	protected ref array<ref NS_CurrentTarget> m_aWetVehicles = {};
	ref array<ref NS_CurrentTarget> m_aDryCandidates = {};
	ref map<EntityID, ref NS_CurrentTarget> m_TargetByEntity = new map<EntityID, ref NS_CurrentTarget>();
	ref array<ref NS_CurrentSwimmerTarget> m_aWetSwimmers = {};
	ref map<EntityID, ref NS_CurrentSwimmerTarget> m_SwimmerByEntity = new map<EntityID, ref NS_CurrentSwimmerTarget>();
	ref set<string> m_aNativeDragUnread = new set<string>();
	float m_fPhysicsSeconds;
	float m_fLastPhysicsStep;
	float m_fSinceCensus;
	int m_iCensusIndex;
	int m_iCompletedCensusCount;
	int m_iStep;
	protected int m_iRevision;
	protected int m_iPeriod;
	int m_iDryCursor;
	int m_iInactiveWetCursor;
	int m_iInactiveSwimmerCursor;
	protected int m_iWaterQueriesLeft;
	protected int m_iSwimmerWaterQueriesLeft;
	protected int m_iCensusBodiesPerStep;
	protected int m_iDryCandidatesPerStep;
	protected int m_iInactiveWetChecksPerStep;
	protected int m_iInactiveSwimmerChecksPerStep;
	protected int m_iWaterQueriesPerStep;
	protected int m_iSwimmerWaterQueriesPerStep;
	protected float m_fCensusIntervalSeconds;
	protected float m_fBodyWaterInterval;
	protected float m_fSwimmerWaterInterval;
	protected float m_fBodyWaterDistanceSq;
	protected float m_fSwimmerWaterDistanceSq;

	static NS_CurrentWorld Find(BaseWorld world)
	{
		foreach (NS_CurrentWorld runtime : s_Worlds)
		{
			if (runtime.m_World == world)
				return runtime;
		}
		return null;
	}

	static NS_CurrentWorld Register(NS_CurrentComponent source)
	{
		BaseWorld world = source.GetOwner().GetWorld();
		NS_CurrentWorld runtime = Find(world);
		if (!runtime)
		{
			runtime = new NS_CurrentWorld();
			runtime.m_World = world;
			s_Worlds.Insert(runtime);
		}
		runtime.Sources.Insert(source);
		runtime.m_iRevision++;
		runtime.RebuildSettings();
		if (!runtime.Owner)
		{
			runtime.Owner = source;
			source.StartServing();
		}
		return runtime;
	}

	void Unregister(NS_CurrentComponent source)
	{
		Sources.RemoveItem(source);
		m_iRevision++;
		foreach (EntityID key, NS_CurrentTarget target : m_TargetByEntity)
		{
			if (target.Source == source)
				target.Source = null;
		}
		foreach (EntityID swimmerKey, NS_CurrentSwimmerTarget swimmer : m_SwimmerByEntity)
		{
			if (swimmer.Source == source)
				swimmer.Source = null;
		}
		RebuildSettings();
		if (Owner == source)
		{
			Owner = null;
			if (!Sources.IsEmpty())
			{
				Owner = Sources[0];
				Owner.StartServing();
			}
		}
		if (Sources.IsEmpty())
			s_Worlds.RemoveItem(this);
	}

	bool AffectsSwimmers()
	{
		foreach (NS_CurrentComponent source : Sources)
		{
			if (source.m_bAffectSwimmingCharacters)
				return true;
		}
		return false;
	}

	protected static int CommonPeriod(int a, int b)
	{
		while (b > 0)
		{
			int remainder = a % b;
			a = b;
			b = remainder;
		}
		return a;
	}

	protected void RebuildSettings()
	{
		m_iCensusBodiesPerStep = 0;
		m_iDryCandidatesPerStep = 0;
		m_iInactiveWetChecksPerStep = 0;
		m_iInactiveSwimmerChecksPerStep = 0;
		m_iWaterQueriesPerStep = 0;
		m_iSwimmerWaterQueriesPerStep = 0;
		m_fCensusIntervalSeconds = 1e30;
		m_fBodyWaterInterval = 1e30;
		m_fSwimmerWaterInterval = 1e30;
		m_fBodyWaterDistanceSq = 1e30;
		m_fSwimmerWaterDistanceSq = 1e30;
		foreach (NS_CurrentComponent source : Sources)
		{
			m_iCensusBodiesPerStep = Math.Max(m_iCensusBodiesPerStep, source.m_iCensusBodiesPerStep);
			m_iDryCandidatesPerStep = Math.Max(m_iDryCandidatesPerStep, source.m_iDryCandidatesPerStep);
			m_iInactiveWetChecksPerStep = Math.Max(m_iInactiveWetChecksPerStep, source.m_iInactiveWetChecksPerStep);
			m_iInactiveSwimmerChecksPerStep = Math.Max(m_iInactiveSwimmerChecksPerStep, source.m_iInactiveSwimmerChecksPerStep);
			m_iWaterQueriesPerStep = Math.Max(m_iWaterQueriesPerStep, source.m_iWaterQueriesPerStep);
			m_iSwimmerWaterQueriesPerStep = Math.Max(m_iSwimmerWaterQueriesPerStep, source.m_iSwimmerWaterQueriesPerStep);
			m_fCensusIntervalSeconds = Math.Min(m_fCensusIntervalSeconds, source.m_fCensusIntervalSeconds);
			m_fBodyWaterInterval = Math.Min(m_fBodyWaterInterval, source.WaterCheckInterval(false));
			m_fSwimmerWaterInterval = Math.Min(m_fSwimmerWaterInterval, source.WaterCheckInterval(true));
			m_fBodyWaterDistanceSq = Math.Min(m_fBodyWaterDistanceSq, source.WaterCheckDistanceSq(false));
			m_fSwimmerWaterDistanceSq = Math.Min(m_fSwimmerWaterDistanceSq, source.WaterCheckDistanceSq(true));
		}
		if (!AffectsSwimmers())
		{
			m_aWetSwimmers.Clear();
			m_SwimmerByEntity.Clear();
		}
	}

	void OnPhysicsStep(NS_CurrentComponent owner, float timeSlice)
	{
		if (timeSlice <= 0 || owner != Owner)
			return;
		m_fPhysicsSeconds += timeSlice;
		if (m_fPhysicsSeconds >= 600)
		{
			float origin = m_fPhysicsSeconds;
			foreach (NS_CurrentTarget target : m_aWetTargets)
			{
				target.LastVisitSeconds -= origin;
				target.NextWaterCheckSeconds -= origin;
				target.WetSinceSeconds -= origin;
				target.PushedSeconds -= origin;
			}
			foreach (NS_CurrentTarget dryTarget : m_aDryCandidates)
			{
				dryTarget.NextWaterCheckSeconds -= origin;
				dryTarget.PushedSeconds -= origin;
			}
			foreach (NS_CurrentSwimmerTarget swimmer : m_aWetSwimmers)
				swimmer.NextWaterCheckSeconds -= origin;
			m_fPhysicsSeconds = 0;
		}
		m_fLastPhysicsStep = timeSlice;
		m_iStep++;
		if (m_iStep >= 720720)
			m_iStep = 0;

		m_iPeriod = 0;
		bool resumed;
		bool anyResumed;
		foreach (NS_CurrentComponent source : Sources)
		{
			if (source.UpdateSource(resumed))
				m_iPeriod = CommonPeriod(m_iPeriod, source.m_iPeriod);
			if (resumed)
				anyResumed = true;
		}
		bool active = m_iPeriod > 0;
		if (anyResumed && m_iCensusIndex < 0)
			m_fSinceCensus = m_fCensusIntervalSeconds;
		if (!active && m_iCompletedCensusCount > 0 && m_iCensusIndex >= 0)
		{
			m_iCensusIndex = -1;
			m_fSinceCensus = 0;
		}
		if (m_iCensusIndex >= 0 || active)
			Census(Owner.GetOwner(), timeSlice);
		ProbeDryCandidates();
		if (!active)
		{
			MaintainWetWhileCalm();
			if (AffectsSwimmers())
				MaintainSwimmersWhileCalm();
			return;
		}

		m_iWaterQueriesLeft = m_iWaterQueriesPerStep;
		m_iSwimmerWaterQueriesLeft = m_iSwimmerWaterQueriesPerStep;
		int bucket = m_iStep % m_iPeriod;
		int slots = (m_aWetTargets.Count() - bucket + m_iPeriod - 1) / m_iPeriod;
		int index = bucket;
		if (slots > 0)
		{
			int cycle = m_iStep / m_iPeriod;
			index += m_iPeriod * ((cycle * m_iWaterQueriesPerStep) % slots);
		}
		for (int visited = 0; visited < slots && bucket < m_aWetTargets.Count();)
		{
			if (index >= m_aWetTargets.Count())
				index = bucket;
			NS_CurrentTarget target = m_aWetTargets[index];
			Physics body = WetBody(target);
			if (!body)
				continue;
			NS_CurrentComponent authority = target.Source;
			if (!authority)
				authority = Owner;
			// Selection shares one fair query rotation; source cadence gates only force.
			if (authority.CanSimulate(target) && EnsureWaterCache(target, false))
			{
				NS_CurrentComponent selected = target.Source;
				if (!target.IsVehicle && selected.m_iPeriod > 0 && m_iStep % selected.m_iPeriod == index % selected.m_iPeriod)
					selected.ApplyBodyCurrent(target, body, selected.m_iPeriod * timeSlice);
			}
			if (target.Wet && target.ListIndex == index)
			{
				index += m_iPeriod;
				visited++;
			}
		}
		ServiceVehicles(timeSlice);
		if (AffectsSwimmers())
			ServiceSwimmers();
	}

	protected void ServiceVehicles(float timeSlice)
	{
		// A driven hull changes heading between batched pushes. Match native drag's
		// physics cadence so those corrections do not arrive as repeated sideways kicks.
		for (int index = m_aWetVehicles.Count() - 1; index >= 0; index--)
		{
			NS_CurrentTarget target = m_aWetVehicles[index];
			Physics body = WetBody(target);
			if (!body)
				continue;
			NS_CurrentComponent authority = target.Source;
			if (!authority)
				authority = Owner;
			// Reuse the bounded water-query budget and cached source selection.
			if (authority.CanSimulate(target) && EnsureWaterCache(target, false))
			{
				NS_CurrentComponent selected = target.Source;
				if (selected.m_iPeriod > 0)
					selected.ApplyBodyCurrent(target, body, timeSlice);
			}
		}
	}

	NS_CurrentComponent QuerySource(vector position, out vector direction, out float speedScale, out float surfaceY)
	{
		speedScale = 1;
		vector surface;
		EWaterSurfaceType surfaceType;
		if (!NS_CurrentComponent.QueryWaterSurface(m_World, position, surface, surfaceType))
			return null;
		NS_CurrentComponent selected;
		string key;
		foreach (NS_CurrentComponent source : Sources)
		{
			vector candidateDirection;
			float candidateScale;
			if (!source.SampleDirection(surface, surfaceType, candidateDirection, candidateScale))
				continue;
			string candidateKey = source.GetSourceKey();
			if (selected && candidateKey.Compare(key) >= 0)
				continue;
			selected = source;
			key = candidateKey;
			direction = candidateDirection;
			speedScale = candidateScale;
		}
		surfaceY = surface[1];
		return selected;
	}

	protected bool EnsureWaterCache(NS_CurrentWaterTarget target, bool swimmer)
	{
		vector position = target.Entity.GetOrigin();
		float distanceSq = m_fBodyWaterDistanceSq;
		int budget = m_iWaterQueriesLeft;
		int count = m_aWetTargets.Count();
		int quota = m_iWaterQueriesPerStep;
		float interval = m_fBodyWaterInterval;
		if (swimmer)
		{
			distanceSq = m_fSwimmerWaterDistanceSq;
			budget = m_iSwimmerWaterQueriesLeft;
			count = m_aWetSwimmers.Count();
			quota = m_iSwimmerWaterQueriesPerStep;
			interval = m_fSwimmerWaterInterval;
		}
		bool moved = vector.DistanceSq(position, target.LastWaterCheckPosition) >= distanceSq;
		bool known = target.SourceRevision == m_iRevision;
		if (known && m_fPhysicsSeconds < target.NextWaterCheckSeconds && !moved)
			return target.Source != null;
		if (budget <= 0)
			return !moved && known && target.Source;
		if (swimmer)
			m_iSwimmerWaterQueriesLeft--;
		else
			m_iWaterQueriesLeft--;
		float surfaceY;
		NS_CurrentComponent selected = QuerySource(position, target.SampledFlowDirection, target.SampledSpeedScale, surfaceY);
		NS_CurrentTarget bodyTarget = NS_CurrentTarget.Cast(target);
		if (bodyTarget && selected != target.Source)
		{
			bodyTarget.CentreDepthKnown = false;
			bodyTarget.WetSinceSeconds = m_fPhysicsSeconds;
		}
		target.Source = selected;
		target.SourceRevision = m_iRevision;
		target.LastWaterCheckPosition = position;
		target.NextWaterCheckSeconds = m_fPhysicsSeconds + Math.Max(interval, 2 * count * m_fLastPhysicsStep / quota);
		if (bodyTarget && selected)
			SampleCentreDepth(bodyTarget);
		return selected != null;
	}

	protected Physics GetOwnedSwimmerBody(NS_CurrentSwimmerTarget target)
	{
		if (target.Rpl)
		{
			if (!target.Rpl.IsOwner())
				return null;
		}
		else if (Replication.IsClient())
			return null;
		ChimeraCharacter character = ChimeraCharacter.Cast(target.Entity);
		if (!target.Controller)
			target.Controller = character.GetCharacterController();
		if (!target.Controller || !target.Controller.IsSwimming() || target.Controller.IsDead() || character.IsInVehicle())
			return null;
		Physics body = target.Entity.GetPhysics();
		if (!body || !body.IsKinematic())
			return null;
		return body;
	}

	protected void ServiceSwimmers()
	{
		int count = m_aWetSwimmers.Count();
		if (count == 0)
			return;
		int cycle = m_iStep / SWIMMER_RETRY_STEPS;
		int index = (cycle * m_iSwimmerWaterQueriesPerStep) % count;
		for (int visited = 0; visited < count && !m_aWetSwimmers.IsEmpty();)
		{
			if (index >= m_aWetSwimmers.Count())
				index = 0;
			NS_CurrentSwimmerTarget target = m_aWetSwimmers[index];
			bool alreadyVisited = target.LastVisitStep == m_iStep;
			target.LastVisitStep = m_iStep;
			if (alreadyVisited || target.RetrySteps > 0)
			{
				if (!alreadyVisited)
					target.RetrySteps--;
				index++;
				visited++;
				continue;
			}
			if (!target.Entity || target.Entity.IsDeleted() || !target.Buoyancy || !target.Buoyancy.IsInWater())
			{
				ForgetSwimmer(target);
				continue;
			}
			Physics body = GetOwnedSwimmerBody(target);
			if (body && EnsureWaterCache(target, true) && target.Source.m_iPeriod > 0 && target.Source.m_bAffectSwimmingCharacters)
				target.Source.ApplySwimmerCurrent(target, body);
			else
				target.RetrySteps = SWIMMER_RETRY_STEPS - 1;
			index++;
			visited++;
		}
	}
	protected void Census(IEntity owner, float timeSlice)
	{
		if (m_iCensusIndex < 0)
		{
			m_fSinceCensus += timeSlice;
			if (m_fSinceCensus < m_fCensusIntervalSeconds)
				return;
			m_iCensusIndex = 0;
		}

		int count = PhysicsWorld.GetNumDynamicBodies(owner);
		int end = Math.Min(count, m_iCensusIndex + m_iCensusBodiesPerStep);
		for (int index = m_iCensusIndex; index < end; index++)
		{
			IEntity entity = PhysicsWorld.GetDynamicBody(owner, index);
			if (!entity || entity.IsDeleted() || ChimeraCharacter.Cast(entity))
				continue;
			NS_CurrentTarget indexed = m_TargetByEntity.Get(entity.GetID());
			if (indexed && indexed.Entity == entity)
				continue;
			TrackEntity(entity, false);
		}
		m_iCensusIndex = end;
		if (end >= count)
		{
			m_iCensusIndex = -1;
			m_fSinceCensus = 0;
			m_iCompletedCensusCount++;
		}
	}

	void TrackEntity(IEntity entity, bool eventSaysWet)
	{
		if (!entity || entity.IsDeleted() || ChimeraCharacter.Cast(entity))
			return;
		EntityID key = entity.GetID();
		if (key == EntityID.INVALID)
			return;
		NS_CurrentTarget existing = m_TargetByEntity.Get(key);
		if (existing)
		{
			// An ID may be reused after deletion but before the stale roster
			// entry receives its next bounded cleanup visit.
			if (existing.Entity != entity)
				ForgetTarget(existing);
			else
			{
				if (eventSaysWet)
				{
					Physics existingBody = entity.GetPhysics();
					if (existingBody && existingBody.IsDynamic())
						MoveToWet(existing);
				}
				return;
			}
		}
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(entity.FindComponent(BuoyancyComponent));
		if (!buoyancy)
			return;
		Physics body = entity.GetPhysics();
		// Vehicle water callbacks can arrive just before dynamic physics is
		// ready. Keep that buoyancy as a dry candidate until it becomes ready.
		if ((!body || !body.IsDynamic()) && !eventSaysWet)
			return;
		NS_CurrentTarget target = new NS_CurrentTarget();
		target.Entity = entity;
		target.Key = key;
		target.Buoyancy = buoyancy;
		target.Rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		target.IsVehicle = entity.FindComponent(VehicleBaseSimulation) != null;
		Owner.ReadNativeDrag(target, entity, buoyancy);
		if (!m_TargetByEntity.Insert(key, target))
			return;
		if (body && body.IsDynamic() && (eventSaysWet || buoyancy.IsInWater()))
			MoveToWet(target);
		else
			MoveToDry(target);
	}

	void MarkDry(IEntity entity)
	{
		NS_CurrentTarget target = m_TargetByEntity.Get(entity.GetID());
		if (target && target.Entity == entity)
			MoveToDry(target);
	}

	protected void MoveToWet(NS_CurrentTarget target)
	{
		if (target.Wet && target.ListIndex >= 0)
			return;
		Unlist(target);
		target.SourceRevision = -1;
		// A body that dips out and back keeps its waterline estimate.
		target.WetSinceSeconds = m_fPhysicsSeconds;
		target.LastVisitSeconds = m_fPhysicsSeconds;
		target.Wet = true;
		target.ListIndex = m_aWetTargets.Count();
		m_aWetTargets.Insert(target);
		if (target.IsVehicle)
			m_aWetVehicles.Insert(target);
	}

	protected void MoveToDry(NS_CurrentTarget target)
	{
		if (!target.Wet && target.ListIndex >= 0)
			return;
		Unlist(target);
		target.SourceRevision = -1;
		target.Wet = false;
		target.ListIndex = m_aDryCandidates.Count();
		m_aDryCandidates.Insert(target);
	}

	protected void Unlist(NS_CurrentTarget target)
	{
		int index = target.ListIndex;
		if (index < 0)
			return;
		array<ref NS_CurrentTarget> list = m_aDryCandidates;
		if (target.Wet)
		{
			list = m_aWetTargets;
			if (target.IsVehicle)
				m_aWetVehicles.RemoveItem(target);
		}
		int last = list.Count() - 1;
		if (index != last)
		{
			NS_CurrentTarget swapped = list[last];
			list[index] = swapped;
			swapped.ListIndex = index;
		}
		list.Remove(last);
		target.ListIndex = -1;
		if (target.Wet && m_iInactiveWetCursor >= list.Count())
			m_iInactiveWetCursor = 0;
		if (!target.Wet && m_iDryCursor >= list.Count())
			m_iDryCursor = 0;
	}

	protected void ForgetTarget(NS_CurrentTarget target)
	{
		Unlist(target);
		if (m_TargetByEntity.Get(target.Key) == target)
			m_TargetByEntity.Remove(target.Key);
	}

	protected Physics WetBody(NS_CurrentTarget target)
	{
		Physics body;
		if (target.Entity && !target.Entity.IsDeleted() && target.Buoyancy)
			body = target.Entity.GetPhysics();
		if (!body || !body.IsDynamic())
		{
			ForgetTarget(target);
			return null;
		}
		if (target.Buoyancy.IsInWater())
			return body;
		MoveToDry(target);
		return null;
	}

	protected void ProbeDryCandidates()
	{
		int quota = Math.Min(m_iDryCandidatesPerStep, m_aDryCandidates.Count());
		for (int check = 0; check < quota && !m_aDryCandidates.IsEmpty(); check++)
		{
			if (m_iDryCursor >= m_aDryCandidates.Count())
				m_iDryCursor = 0;
			NS_CurrentTarget target = m_aDryCandidates[m_iDryCursor];
			if (!target.Entity || target.Entity.IsDeleted() || !target.Buoyancy)
			{
				ForgetTarget(target);
				continue;
			}
			Physics body = target.Entity.GetPhysics();
			if (body && body.IsDynamic() && target.Buoyancy.IsInWater())
			{
				MoveToWet(target);
				continue;
			}
			m_iDryCursor++;
		}
	}

	protected void MaintainWetWhileCalm()
	{
		int quota = Math.Min(m_iInactiveWetChecksPerStep, m_aWetTargets.Count());
		for (int check = 0; check < quota && !m_aWetTargets.IsEmpty(); check++)
		{
			if (m_iInactiveWetCursor >= m_aWetTargets.Count())
				m_iInactiveWetCursor = 0;
			if (WetBody(m_aWetTargets[m_iInactiveWetCursor]))
				m_iInactiveWetCursor++;
		}
	}

	protected void SampleCentreDepth(NS_CurrentTarget target)
	{
		Physics body = target.Entity.GetPhysics();
		if (!body)
			return;
		vector centre = target.Entity.CoordToParent(body.GetCenterOfMass());
		// The native drag reads the sea at the waves' height, which the ocean height gives.
		// Other water it reads from the centre itself: from deeper down a sloping river's surface
		// reads up to 2 cm lower, and from above the surface the query finds none.
		float depth;
		if (target.Source.SamplesOceanDepth())
			depth = m_World.GetOceanHeight(centre[0], centre[2]) - centre[1];
		else
			depth = CentreWaterDepth(centre);
		// The first sample serves at once, since the push needs it; a known
		// depth is refined only once the body has settled after wetting.
		if (!target.CentreDepthKnown)
		{
			target.CentreDepthKnown = true;
			BlendSubmersion(target, depth, 1);
			return;
		}
		if (m_fPhysicsSeconds - target.WetSinceSeconds < DEPTH_SETTLE_SECONDS)
			return;
		// An ocean body reads its submersion at each push instead.
		if (!target.Source.SamplesOceanDepth())
			BlendSubmersion(target, depth, 0.25);
	}

	protected float CentreWaterDepth(vector centre)
	{
		vector surface;
		EWaterSurfaceType surfaceType;
		vector transform[4];
		vector extents;
		if (!ChimeraWorldUtils.TryGetWaterSurface(m_World, centre, surface, surfaceType, transform, extents))
			return 0;
		return surface[1] - centre[1];
	}

	void BlendSubmersion(NS_CurrentTarget target, float depth, float weight)
	{
		if (!target.DragKnown)
			return;
		float submersion = Math.Clamp((Math.Max(depth, 0) + target.DepthOffset) / target.DragExtent, 0, 1);
		target.SubmersionSq += (submersion * submersion - target.SubmersionSq) * weight;
	}

	void TrackSwimmer(IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (!character)
			return;
		EntityID key = entity.GetID();
		if (key == EntityID.INVALID)
			return;
		NS_CurrentSwimmerTarget existing = m_SwimmerByEntity.Get(key);
		if (existing)
		{
			if (existing.Entity == entity)
				return;
			// An entity ID may be recycled before its old roster entry is visited.
			ForgetSwimmer(existing);
		}
		SCR_CharacterBuoyancyComponent buoyancy = SCR_CharacterBuoyancyComponent.Cast(entity.FindComponent(SCR_CharacterBuoyancyComponent));
		if (!buoyancy)
			return;
		NS_CurrentSwimmerTarget target = new NS_CurrentSwimmerTarget();
		target.Entity = character;
		target.Key = key;
		target.Buoyancy = buoyancy;
		target.Controller = character.GetCharacterController();
		target.Rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		target.ListIndex = m_aWetSwimmers.Count();
		if (!m_SwimmerByEntity.Insert(key, target))
			return;
		m_aWetSwimmers.Insert(target);
	}

	void ForgetSwimmerEntity(IEntity entity)
	{
		NS_CurrentSwimmerTarget target = m_SwimmerByEntity.Get(entity.GetID());
		if (target && target.Entity == entity)
			ForgetSwimmer(target);
	}

	protected void ForgetSwimmer(NS_CurrentSwimmerTarget target)
	{
		int index = target.ListIndex;
		if (index >= 0)
		{
			int last = m_aWetSwimmers.Count() - 1;
			if (index != last)
			{
				NS_CurrentSwimmerTarget swapped = m_aWetSwimmers[last];
				m_aWetSwimmers[index] = swapped;
				swapped.ListIndex = index;
			}
			m_aWetSwimmers.Remove(last);
			target.ListIndex = -1;
			if (m_iInactiveSwimmerCursor >= m_aWetSwimmers.Count())
				m_iInactiveSwimmerCursor = 0;
		}
		if (m_SwimmerByEntity.Get(target.Key) == target)
			m_SwimmerByEntity.Remove(target.Key);
	}

	protected void MaintainSwimmersWhileCalm()
	{
		int quota = Math.Min(m_iInactiveSwimmerChecksPerStep, m_aWetSwimmers.Count());
		for (int check = 0; check < quota && !m_aWetSwimmers.IsEmpty(); check++)
		{
			if (m_iInactiveSwimmerCursor >= m_aWetSwimmers.Count())
				m_iInactiveSwimmerCursor = 0;
			NS_CurrentSwimmerTarget target = m_aWetSwimmers[m_iInactiveSwimmerCursor];
			if (!target.Entity || target.Entity.IsDeleted() || !target.Buoyancy || !target.Buoyancy.IsInWater())
			{
				ForgetSwimmer(target);
				continue;
			}
			m_iInactiveSwimmerCursor++;
		}
	}
}
