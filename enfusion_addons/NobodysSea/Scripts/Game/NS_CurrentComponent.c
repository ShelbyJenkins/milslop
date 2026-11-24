class NS_CurrentWaterTarget
{
	IEntity Entity;
	EntityID Key;
	RplComponent Rpl;
	NS_CurrentComponent Source;
	int SourceRevision = -1;
	int ListIndex = -1;
	float NextWaterCheckSeconds;
	vector LastWaterCheckPosition;
	vector SampledFlowDirection;
	// Local speed as a multiple of the source's speed, sampled with the direction.
	float SampledSpeedScale = 1;
}

class NS_CurrentTarget : NS_CurrentWaterTarget
{
	BuoyancyComponent Buoyancy;
	bool IsVehicle;
	bool Wet;
	float LastVisitSeconds;
	bool DragKnown;
	bool DragIsotropic;
	vector DragScale;
	float DepthOffset;
	float DragExtent;
	float DampingRate;
	float WetSinceSeconds;
	bool CentreDepthKnown;
	// Squared native submersion the push gives back: a river body's running mean, an ocean body's latest.
	float SubmersionSq;
	// Velocity the last push left, for averaging the native drag over the interval.
	vector PushedVelocity;
	float PushedSeconds = -1e9;
	// Centre of mass height at the last push, for the body's mean vertical speed since.
	float PushedHeight;
}

class NS_CurrentSwimmerTarget : NS_CurrentWaterTarget
{
	SCR_CharacterBuoyancyComponent Buoyancy;
	CharacterControllerComponent Controller;
	int RetrySteps;
	int LastVisitStep = -1;
}

[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Ocean current source. All sources in a world share discovery: largest per-step budgets and shortest census interval apply.")]
class NS_CurrentComponentClass : ScriptComponentClass
{
}

class NS_CurrentComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Enable this physical current controller for dynamic buoyant bodies.", category: "Current")]
	bool m_bEnabled;

	[Attribute("4", UIWidgets.EditBox, "Fixed physics steps between pushes to one loose body while current flows (1-16). Vehicles receive current every physics step.", category: "Performance")]
	int m_iPushPeriod;

	[Attribute("0", UIWidgets.CheckBox, "Apply current to swimming players and AI. Enable after validating sustained movement in your scenario.", category: "Swimming characters")]
	bool m_bAffectSwimmingCharacters;

	[Attribute("4", UIWidgets.EditBox, "Maximum water-type queries for swimmers in one physics step.", category: "Swimming characters")]
	int m_iSwimmerWaterQueriesPerStep;

	[Attribute("8", UIWidgets.EditBox, "Maximum wet swimmers checked per physics step while current is calm.", category: "Swimming characters")]
	int m_iInactiveSwimmerChecksPerStep;

	[Attribute("32", UIWidgets.EditBox, "Maximum dynamic bodies inspected per physics step during a census.", category: "Discovery")]
	int m_iCensusBodiesPerStep;

	[Attribute("30", UIWidgets.EditBox, "Seconds between completed dynamic-body censuses while current is active.", category: "Discovery")]
	float m_fCensusIntervalSeconds;

	[Attribute("8", UIWidgets.EditBox, "Maximum dry buoyancy candidates tested for water entry per physics step.", category: "Discovery")]
	int m_iDryCandidatesPerStep;

	[Attribute("16", UIWidgets.EditBox, "Maximum wet bodies checked per physics step while current is calm.", category: "Discovery")]
	int m_iInactiveWetChecksPerStep;

	[Attribute("8", UIWidgets.EditBox, "Maximum water-type queries in one physics step.", category: "Discovery")]
	int m_iWaterQueriesPerStep;

	protected ref NS_CurrentWorld m_World;
	protected NS_SeaStateComponent m_SeaState;
	protected bool m_bSubscribed;
	protected bool m_bWasCurrentActive;
	protected int m_iAppliedImpulseCount;
	protected int m_iAppliedSwimmerUpdateCount;
	int m_iPeriod;

	int GetRegisteredBodyCount()
	{
		if (!m_World)
			return 0;
		return m_World.m_aWetTargets.Count() + m_World.m_aDryCandidates.Count();
	}

	int GetIndexedCandidateCount()
	{
		if (!m_World)
			return 0;
		return m_World.m_TargetByEntity.Count();
	}

	int GetWetBodyCount()
	{
		if (!m_World)
			return 0;
		return m_World.m_aWetTargets.Count();
	}

	int GetDryCandidateCount()
	{
		if (!m_World)
			return 0;
		return m_World.m_aDryCandidates.Count();
	}

	int GetCompletedCensusCount()
	{
		if (!m_World)
			return 0;
		return m_World.m_iCompletedCensusCount;
	}

	int GetAppliedImpulseCount() { return m_iAppliedImpulseCount; }
	int GetCurrentPeriod() { return m_iPeriod; }
	int GetAppliedSwimmerUpdateCount() { return m_iAppliedSwimmerUpdateCount; }

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || !ShouldInitialize())
			return;
		string invalid = InvalidAttributes();
		if (!invalid.IsEmpty())
		{
			Print(string.Format("NS_CURRENT invalid settings on '%1'; required: %2", owner.GetName(), invalid), LogLevel.FATAL);
			GetGame().RequestClose();
			return;
		}
		if (!InitializeCurrentSource(owner))
			return;
		RegisterController();
		if (m_bAffectSwimmingCharacters)
			SCR_CharacterBuoyancyComponent.NS_ReplayWetCurrent();
	}

	protected bool ShouldInitialize() { return m_bEnabled; }

	protected string InvalidAttributes()
	{
		string invalid = Require("", m_iPushPeriod >= 1 && m_iPushPeriod <= 16, "Push Period 1-16");
		invalid = Require(invalid, m_iSwimmerWaterQueriesPerStep >= 1 && m_iSwimmerWaterQueriesPerStep <= 32, "Swimmer Water Queries Per Step 1-32");
		invalid = Require(invalid, m_iInactiveSwimmerChecksPerStep >= 1 && m_iInactiveSwimmerChecksPerStep <= 64, "Inactive Swimmer Checks Per Step 1-64");
		invalid = Require(invalid, m_iCensusBodiesPerStep >= 1 && m_iCensusBodiesPerStep <= 128, "Census Bodies Per Step 1-128");
		invalid = Require(invalid, m_fCensusIntervalSeconds >= 1, "Census Interval Seconds >= 1");
		invalid = Require(invalid, m_iDryCandidatesPerStep >= 1 && m_iDryCandidatesPerStep <= 64, "Dry Candidates Per Step 1-64");
		invalid = Require(invalid, m_iInactiveWetChecksPerStep >= 1 && m_iInactiveWetChecksPerStep <= 64, "Inactive Wet Checks Per Step 1-64");
		return Require(invalid, m_iWaterQueriesPerStep >= 1 && m_iWaterQueriesPerStep <= 32, "Water Queries Per Step 1-32");
	}

	protected static string Require(string invalid, bool valid, string rule)
	{
		if (valid)
			return invalid;
		if (invalid.IsEmpty())
			return rule;
		return invalid + ", " + rule;
	}

	override void OnDelete(IEntity owner)
	{
		StopServing();
		UnregisterController();
		m_World = null;
		super.OnDelete(owner);
	}

	protected void RegisterController()
	{
		m_World = NS_CurrentWorld.Register(this);
	}

	protected void UnregisterController()
	{
		if (m_World)
			m_World.Unregister(this);
	}

	void StartServing()
	{
		if (m_bSubscribed)
			return;
		GetGame().OnWorldSimulatePhysicsInvoker().Insert(OnPhysicsStep);
		m_bSubscribed = true;
	}

	void StopServing()
	{
		if (m_bSubscribed)
			GetGame().OnWorldSimulatePhysicsInvoker().Remove(OnPhysicsStep);
		m_bSubscribed = false;
	}

	protected void OnPhysicsStep(float timeSlice)
	{
		m_World.OnPhysicsStep(this, timeSlice);
	}

	protected void PrepareCurrentSource() {}

	protected vector GetSchedulingCurrent()
	{
		if (!m_SeaState)
			return vector.Zero;
		return m_SeaState.GetCurrentVelocity();
	}

	bool UpdateSource(out bool resumed)
	{
		PrepareCurrentSource();
		vector current = GetSchedulingCurrent();
		bool active = current.Length() >= 0.001;
		resumed = active && !m_bWasCurrentActive;
		m_bWasCurrentActive = active;
		m_iPeriod = 0;
		if (!active)
			return false;
		m_iPeriod = m_iPushPeriod;
		return true;
	}

	float WaterCheckDistanceSq(bool swimmer)
	{
		if (swimmer)
			return 4;
		return 100;
	}

	float WaterCheckInterval(bool swimmer)
	{
		if (swimmer)
			return 2;
		return 5;
	}
	string GetSourceKey() { return ""; }
	// Ocean bodies refine their submersion from the ocean height between water checks.
	bool SamplesOceanDepth() { return true; }

	bool SampleDirection(vector surface, EWaterSurfaceType surfaceType, out vector direction, out float speedScale)
	{
		direction = vector.Zero;
		speedScale = 1;
		return surfaceType == EWaterSurfaceType.WST_OCEAN;
	}

	vector GetFlowVelocity(vector sampledDirection, float speedScale) { return GetSchedulingCurrent(); }

	void ApplyBodyCurrent(NS_CurrentTarget target, Physics body, float elapsed)
	{
		vector velocity = GetFlowVelocity(target.SampledFlowDirection, target.SampledSpeedScale);
		ServiceTarget(target, body, velocity.Normalized(), velocity.Length(), elapsed);
	}

	void ApplySwimmerCurrent(NS_CurrentSwimmerTarget target, Physics body)
	{
		vector current = GetFlowVelocity(target.SampledFlowDirection, target.SampledSpeedScale);
		float speed = current.Length();
		vector direction = current.Normalized();
		vector velocity = body.GetVelocity();
		float missingSpeed = speed - vector.Dot(velocity, direction);
		if (missingSpeed <= 0.005)
			return;
		body.SetVelocity(velocity + direction * missingSpeed);
		m_iAppliedSwimmerUpdateCount++;
	}

	static void NotifyVehicleWaterState(IEntity entity, bool inWater)
	{
		if (!entity || entity.IsDeleted())
			return;
		NS_CurrentWorld runtime = NS_CurrentWorld.Find(entity.GetWorld());
		if (!runtime)
			return;
		if (inWater)
			runtime.TrackEntity(entity, true);
		else
			runtime.MarkDry(entity);
	}

	static void NotifyCharacterWaterState(IEntity entity, bool inWater)
	{
		if (!entity)
			return;
		NS_CurrentWorld runtime = NS_CurrentWorld.Find(entity.GetWorld());
		if (!runtime || !runtime.AffectsSwimmers())
			return;
		if (!inWater)
			runtime.ForgetSwimmerEntity(entity);
		else if (!entity.IsDeleted())
			runtime.TrackSwimmer(entity);
	}

	static vector SampleWaterVelocity(vector position)
	{
		NS_CurrentWorld runtime = NS_CurrentWorld.Find(GetGame().GetWorld());
		vector direction;
		float speedScale;
		float surfaceY;
		if (!runtime)
			return vector.Zero;
		NS_CurrentComponent source = runtime.QuerySource(position, direction, speedScale, surfaceY);
		if (!source)
			return vector.Zero;
		return source.GetFlowVelocity(direction, speedScale);
	}

	protected bool InitializeCurrentSource(IEntity owner)
	{
		m_SeaState = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
		if (m_SeaState)
			return true;
		Print("NS_CURRENT requires NS_SeaStateComponent on the same controller", LogLevel.FATAL);
		GetGame().RequestClose();
		return false;
	}

	bool CanSimulate(NS_CurrentTarget target)
	{
		RplComponent replication = target.Rpl;
		if (!replication)
			return !Replication.IsClient();
		if (target.IsVehicle)
			return !replication.IsProxy() || replication.IsOwnerProxy();
		// Loose props use server physics and native movement replication.
		return !replication.IsProxy();
	}

	protected void ServiceTarget(NS_CurrentTarget target, Physics body, vector direction, float speed, float maximumElapsed)
	{
		float elapsed = Math.Min(m_World.m_fPhysicsSeconds - target.LastVisitSeconds, maximumElapsed);
		target.LastVisitSeconds = m_World.m_fPhysicsSeconds;
		if (elapsed <= 0 || !CanSimulate(target) || target.Source != this || !target.DragKnown || !target.CentreDepthKnown)
			return;
		float mass = body.GetMass();
		if (mass <= 0)
			return;

		// Native water drag acts on a body's velocity over the ground, as if the water stood
		// still. Give it back and apply the same law to the velocity through the moving water:
		// the current then reaches each body only through the drag its author gave it.
		vector centre = target.Entity.CoordToParent(body.GetCenterOfMass());
		bool pushedRecently = m_World.m_fPhysicsSeconds - target.PushedSeconds <= maximumElapsed * 1.5;
		vector velocity = body.GetVelocity();
		// Read during the step, a floating body's vertical velocity carries that step's lift but
		// not yet its weight. The native drag sees the body rise and fall at its mean speed.
		velocity[1] = 0;
		if (pushedRecently)
			velocity[1] = (centre[1] - target.PushedHeight) / (m_World.m_fPhysicsSeconds - target.PushedSeconds);
		if (SamplesOceanDepth())
			RefreshOceanSubmersion(target, centre);
		float submersion = Math.Sqrt(target.SubmersionSq);
		// The water moves in its own plane, so the push stays in it: heave keeps
		// the native's smooth per-step damping instead of a lumped give-back.
		vector giveBack = NativeDrag(target, velocity, submersion) * elapsed;
		giveBack[1] = 0;
		vector dropped = vector.Zero;
		// Between pushes a free body loses speed over the ground only to the native
		// drag, so what the last push left minus what is found now is that drag.
		// A contact or an engine moves the figure too, so it is kept between the
		// law's value at the end of the interval and at its faster start.
		if (pushedRecently)
		{
			vector startLaw = NativeDrag(target, target.PushedVelocity, submersion) * elapsed;
			startLaw[1] = 0;
			float high = startLaw.Length();
			if (high > 0)
			{
				vector axis = startLaw / high;
				vector lost = target.PushedVelocity - velocity;
				lost[1] = 0;
				float low = Math.Min(giveBack.Length(), high);
				float lostAlong = vector.Dot(lost, axis);
				giveBack = axis * Math.Clamp(lostAlong, low, high);
				dropped = axis * Math.Clamp(lostAlong, 0, giveBack.Length());
			}
		}
		// Between pushes the body slows from what a push leaves to what is found now, so
		// its mean speed lies halfway back up that drop: that speed meets the water. An
		// engine or a contact that holds the speed shows no drop.
		vector through = velocity + dropped * 0.5 - direction * speed;
		vector drag = NativeDrag(target, through, submersion) * elapsed;
		drag[1] = 0;
		through[1] = 0;
		// Limit both sides of the drag replacement together. Capping only the
		// subtraction leaves an unbounded give-back on fast entry or current restart.
		float slowed = vector.Dot(drag, through);
		float relative = through.LengthSq();
		vector change = giveBack - drag;
		if (slowed > relative)
			change = change * (relative / slowed);
		// Entry and collisions can invalidate the drag history. A current correction
		// is the difference between drag in two frames separated by the flow speed;
		// bound that difference so a small current cannot erase or create a large impact.
		float maximumChange = 2 * speed;
		float changeSize = change.Length();
		if (changeSize > maximumChange)
			change = change * (maximumChange / changeSize);
		body.ApplyImpulse(change * mass);
		target.PushedVelocity = velocity + change;
		target.PushedSeconds = m_World.m_fPhysicsSeconds;
		target.PushedHeight = centre[1];
		m_iAppliedImpulseCount++;
	}

	// The native drag reads the waves at the body's centre every step, so each push
	// reads them too: a mean over the swell, when wrong, leaves the give-back above
	// the native drag and pushes the body past the water.
	protected void RefreshOceanSubmersion(NS_CurrentTarget target, vector centre)
	{
		m_World.BlendSubmersion(target, m_World.m_World.GetOceanHeight(centre[0], centre[2]) - centre[1], 1);
	}

	protected vector NativeDrag(NS_CurrentTarget target, vector velocity, float submersion)
	{
		float quadratic = 0.5 * submersion * submersion * velocity.Length();
		if (target.DragIsotropic)
			return velocity * (target.DragScale[0] * quadratic + target.DampingRate);
		vector local = target.Entity.VectorToLocal(velocity);
		local[0] = local[0] * target.DragScale[0] * quadratic;
		local[1] = local[1] * target.DragScale[1] * quadratic;
		local[2] = local[2] * target.DragScale[2] * quadratic;
		return target.Entity.VectorToParent(local) + velocity * target.DampingRate;
	}

	void ReadNativeDrag(NS_CurrentTarget target, IEntity entity, BuoyancyComponent buoyancy)
	{
		BaseContainer source = buoyancy.GetComponentSource(entity);
		IEntitySource entitySource;
		if (source)
			entitySource = IEntitySource.Cast(source.GetParent());
		if (!entitySource && entity.GetPrefabData())
			entitySource = IEntitySource.Cast(entity.GetPrefabData().GetPrefab());
		IEntityComponentSource rigidBody = SCR_BaseContainerTools.FindComponentSource(entitySource, "RigidBody");
		vector scale;
		float depthOffset;
		float damping;
		if (!source || !rigidBody || !source.Get("HydrodynamicScaleLinear", scale) || !source.Get("BuoyancyDepthOffset", depthOffset) || !rigidBody.Get("LinearDamping", damping) || damping >= 1)
		{
			ReportOnce(m_World.m_aNativeDragUnread, entity, "cannot read native water drag; the current does not move it");
			return;
		}
		vector mins, maxs;
		entity.GetBounds(mins, maxs);
		target.DragScale = scale;
		target.DragIsotropic = scale[0] == scale[1] && scale[1] == scale[2];
		target.DepthOffset = depthOffset;
		target.DragExtent = Math.Clamp((maxs[0] - mins[0] + maxs[1] - mins[1] + maxs[2] - mins[2]) / 3, 0.1, 20);
		target.DampingRate = -Math.Log(1 - Math.Max(0, damping));
		target.DragKnown = true;
	}

	bool GetNativeDrag(IEntity entity, out vector scale, out float depthOffset, out float extent, out float dampingRate, out float submersion)
	{
		if (!m_World || !entity)
			return false;
		NS_CurrentTarget target = m_World.m_TargetByEntity.Get(entity.GetID());
		if (!target || target.Entity != entity || !target.DragKnown)
			return false;
		scale = target.DragScale;
		depthOffset = target.DepthOffset;
		extent = target.DragExtent;
		dampingRate = target.DampingRate;
		submersion = Math.Sqrt(target.SubmersionSq);
		return target.CentreDepthKnown;
	}

	protected static string BodyLabel(IEntity entity)
	{
		EntityPrefabData prefab = entity.GetPrefabData();
		if (prefab && !prefab.GetPrefabName().IsEmpty())
			return prefab.GetPrefabName();
		return entity.GetName();
	}

	protected void ReportOnce(set<string> reported, IEntity entity, string problem, LogLevel level = LogLevel.WARNING)
	{
		string label = BodyLabel(entity);
		if (!reported.Insert(label))
			return;
		Print(string.Format("NS_CURRENT %1: %2", label, problem), level);
	}

	static bool QueryWaterSurface(BaseWorld world, vector position, out vector surface, out EWaterSurfaceType surfaceType)
	{
		// Stay submerged even when the entity origin is above the waves, but
		// never query beneath the terrain: inland water has a finite depth,
		// and the global ocean under its bed would incorrectly pass this gate.
		float probeY = Math.Min(world.GetOceanBaseHeight(), position[1]) - 100;
		probeY = Math.Max(probeY, world.GetSurfaceY(position[0], position[2]) + 0.05);
		vector probe = Vector(position[0], probeY, position[2]);
		vector transformWS[4];
		vector extents;
		bool found = ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, transformWS, extents);
		// A raised river can overlap lower terrain water. Prefer the volume
		// around the body when the terrain query cannot reach that height.
		float nearBodyY = Math.Max(position[1] - 0.5, probeY);
		if (nearBodyY <= probeY || (found && nearBodyY <= surface[1]))
			return found;
		probe[1] = nearBodyY;
		vector nearbySurface;
		EWaterSurfaceType nearbyType;
		if (!ChimeraWorldUtils.TryGetWaterSurface(world, probe, nearbySurface, nearbyType, transformWS, extents))
			return found;
		surface = nearbySurface;
		surfaceType = nearbyType;
		return true;
	}
}
