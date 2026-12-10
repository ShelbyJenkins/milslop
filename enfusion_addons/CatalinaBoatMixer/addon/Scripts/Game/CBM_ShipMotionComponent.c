// One pre-physics snapshot and impulse buffer; Pose is COM-centred, ModelPose includes model scale.
class CBM_VesselStep
{
	vector Pose[4], ModelPose[4];
	vector Center, Velocity, Angular, Gravity;
	float Mass, Seconds;
	vector Impulse, AngularDelta;
	protected ref array<vector> m_Points = {};
	protected ref array<vector> m_Impulses = {};

	void Capture(IEntity owner, Physics body, float dt)
	{
		body.GetDirectWorldTransform(Pose);
		owner.GetWorldTransform(ModelPose);
		Center = body.GetCenterOfMass();
		for (int axis = 0; axis < 3; axis++) ModelPose[axis] = Pose[axis] * ModelPose[axis].Length();
		ModelPose[3] = Pose[3] - Center.Multiply3(ModelPose);
		Velocity = body.GetVelocity();
		Angular = body.GetAngularVelocity();
		Gravity = PhysicsWorld.GetGravity(owner);
		Mass = body.GetMass();
		Seconds = dt;
		Impulse = vector.Zero;
		AngularDelta = vector.Zero;
		m_Points.Clear();
		m_Impulses.Clear();
	}

	vector VelocityAt(vector point)
	{
		return Velocity + Angular * (point - Pose[3]);
	}
	void AddImpulse(vector impulse) { Impulse += impulse; }
	void AddImpulseAt(vector point, vector impulse)
	{
		m_Points.Insert(point);
		m_Impulses.Insert(impulse);
	}

	void Apply(Physics body)
	{
		if (AngularDelta != vector.Zero) body.SetAngularVelocity(Angular + AngularDelta);
		if (Impulse != vector.Zero) body.ApplyImpulse(Impulse);
		foreach (int index, vector point : m_Points) body.ApplyImpulseAt(point, m_Impulses[index]);
	}
}

[BaseContainerProps()]
class CBM_ShipMotionSettings
{
	[Attribute("0", UIWidgets.CheckBox, "A large boat. Its hull counts as Huge momentum at any speed, takes the damping below, and sleeps while it lies still on the ground. The game picks the momentum class from mass times speed on a scale set for cars, so a ship changes class at a crawl; a breakable prop it lies in then turns solid and throws it out.")]
	bool m_bEnabled;
	[Attribute("0", UIWidgets.EditBox, "Native linear damping coefficient. Replaces the RigidBody value on enrolled hulls.", params: "0 1")]
	float m_fLinearDamping;
	[Attribute("0.01", UIWidgets.EditBox, "Native angular damping coefficient. Replaces the RigidBody value on enrolled hulls.", params: "0 1")]
	float m_fAngularDamping;
	[Attribute("5", UIWidgets.EditBox, "Seconds a hull must lie still on solid ground, its propeller giving no push, before it sleeps: it keeps its collision and stops simulating until its propeller pushes or a blow can move it. A flooding boat sleeps once it is a wreck; a large boat also sleeps alive, on the terrain or on something solid lying on it.", params: "0.1 inf")]
	float m_fSleepSeconds;
	[Attribute("0.5", UIWidgets.EditBox, "Travel of the centre of mass within Sleep Seconds that still counts as lying still, as a percentage of waterline length. Rotation does not count. A blow wakes the hull if it can move it faster than this.", params: "0.01 10")]
	float m_fSleepMovementPercent;
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Coordinates hull forces, damping and sleep once per physics step, and holds what a large boat needs. Deck carrying remains separate.")]
class CBM_ShipMotionComponentClass : ScriptComponentClass {}

class CBM_ShipMotionComponent : ScriptComponent
{
	[Attribute("", UIWidgets.Object, "Author the damping baseline and sleep here.")]
	protected ref CBM_ShipMotionSettings m_Settings;
	// World-instance settings must also reach proxies created from the prefab.
	[RplProp()]
	protected bool m_bEnabled;
	[RplProp()]
	protected vector m_vBaseline;
	[RplProp(onRplName: "TickResponseClass")]
	protected bool m_bAsleep;
	protected bool m_bApplied;
	protected vector m_vApplied;
	protected CBM_HelmComponent m_Helm;
	protected CBM_ReserveBuoyancyComponent m_Reserve;
	protected CBM_FloodingComponent m_Flood;
	protected CBM_HullWaterEffectsComponent m_Effects;
	protected ref CBM_VesselStep m_Step = new CBM_VesselStep();
	protected bool m_bSleepApplied, m_bWakeRequested, m_bBlowQueued;
	protected vector m_vWakeImpulse, m_vWakePoint;
	// The engine reports ground up to a collider's radius or more away. A hull at rest keeps the contacts that carry it within 2 cm.
	protected static const float TOUCH = 0.05;
	// World time in ms of the last contact from below or above with the terrain in the engine's reach, and of the last
	// with ground that touched the hull and can carry it.
	protected float m_fTerrainTime = -1, m_fTouchTime = -1;
	protected float m_fTravelSinceGround = float.MAX;
	protected float m_fStillSeconds;
	protected vector m_vStillCentre;
	protected bool m_bStillCentreKnown;
	protected string m_sBody;
	protected int m_iLastStep = -1;
	protected static ref array<CBM_ShipMotionComponent> s_Hulls = {};

	bool IsEnabled() { return m_bEnabled; }
	bool IsAsleep() { return m_bAsleep; }
	vector GetAppliedDamping() { return m_vApplied; }

	static bool IsSimulated(Physics body)
	{
		return body && body.IsDynamic() && !body.IsKinematic() && body.GetSimulationState() == SimulationState.SIMULATION;
	}

	//! Whether ground that can carry the hull touched it within the stated milliseconds. A body the engine has stilled
	//! reports no contacts and keeps its last.
	bool IsOnGround(int within = 250)
	{
		return m_fTouchTime >= 0 && (!GetOwner().GetPhysics().IsActive() || GetOwner().GetWorld().GetWorldTime() - m_fTouchTime < within);
	}

	void Wake() { m_bWakeRequested = true; }

	//! On the server, water filling or draining a live hull ends its sleep, so the hull lists and settles as it happens.
	void WakeForFlooding()
	{
		if (m_bAsleep && !(m_Flood && m_Flood.IsWrecked())) SetAsleep(false);
		Wake();
	}

	//! Whether breakable props must find the hull solid: while it sleeps, and from then on once its wreck has settled,
	//! through a blow's wake too. Awake, a large boat breaks through them.
	bool SupportsProps(Physics body)
	{
		return (m_bAsleep && !IsSimulated(body)) || (m_Flood && m_Flood.IsWreckSettled());
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode()) return;
		m_Helm = CBM_HelmComponent.Cast(owner.FindComponent(CBM_HelmComponent));
		m_Reserve = CBM_ReserveBuoyancyComponent.Cast(owner.FindComponent(CBM_ReserveBuoyancyComponent));
		m_Flood = CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
		m_Effects = CBM_HullWaterEffectsComponent.Cast(owner.FindComponent(CBM_HullWaterEffectsComponent));
		if (!Replication.IsClient() && m_Settings)
		{
			m_bEnabled = m_Settings.m_bEnabled;
			m_vBaseline = Vector(Math.Clamp(m_Settings.m_fLinearDamping, 0, 1), Math.Clamp(m_Settings.m_fAngularDamping, 0, 1), 0);
			Replication.BumpMe();
		}
		s_Hulls.Insert(this);
		SetEventMask(owner, EntityEvent.SIMULATE | EntityEvent.CONTACT);
	}

	static void StepAll(World world, int serial, float dt)
	{
		foreach (CBM_ShipMotionComponent hull : s_Hulls)
			if (hull.GetOwner().GetWorld() == world) hull.Step(serial, dt);
	}

	//! Native buoyancy keeps pushing a sleeping hull that still floats. The push moves
	//! nothing, but every reader of the hull's velocity would take it for motion.
	static void ClearRestVelocity(World world)
	{
		foreach (CBM_ShipMotionComponent hull : s_Hulls)
		{
			Physics body = hull.GetOwner().GetPhysics();
			// A copy this machine no longer simulates takes its velocity from the one that does.
			if (!body || !hull.m_bAsleep || !body.IsDynamic() || body.IsKinematic() || hull.GetOwner().GetWorld() != world) continue;
			body.SetVelocity(vector.Zero);
			body.SetAngularVelocity(vector.Zero);
		}
	}

	protected void Step(int serial, float dt)
	{
		if (m_iLastStep == serial || dt <= 0) return;
		m_iLastStep = serial;
		Physics body = GetOwner().GetPhysics();
		if (!body) return;
		// Feed navigation orders before native vehicle systems consume the seated pilot's input.
		if (m_Helm && m_Helm.IsActive()) m_Helm.PrepareNavigation(dt);
		// Physics pointers cannot be retained as script members; a replaced body starts without our damping or sleep.
		string identity = body.ToString();
		if (m_sBody != identity)
		{
			m_sBody = identity;
			m_bApplied = false;
			m_bSleepApplied = false;
		}
		if (!body.IsDynamic() || body.IsKinematic()) return;
		if (!Replication.IsClient()) UpdateSleep(GetOwner(), body, dt);
		// The body's own state decides: a client's copy stops and starts simulating as its captain leaves and returns,
		// and one that something else keeps collision-only stays so.
		bool collisionOnly = body.GetSimulationState() == SimulationState.COLLISION;
		if (m_bAsleep && !collisionOnly)
		{
			body.ChangeSimulationState(SimulationState.COLLISION);
			body.ClearForces();
			body.SetVelocity(vector.Zero);
			body.SetAngularVelocity(vector.Zero);
			body.SetActive(ActiveState.INACTIVE);
			m_bSleepApplied = true;
			TickResponseClass();
		}
		else if (!m_bAsleep && m_bSleepApplied)
		{
			m_bSleepApplied = false;
			if (collisionOnly)
			{
				// The class turns before the body does: a live hull must not meet a breakable prop it lies in simulating
				// and solid. A settled wreck stays solid, for the cargo its deck let go.
				TickResponseClass();
				body.ChangeSimulationState(SimulationState.SIMULATION);
				body.SetVelocity(vector.Zero);
				body.SetAngularVelocity(vector.Zero);
				body.SetActive(ActiveState.ACTIVE);
			}
		}
		if (m_bWakeRequested && !m_bAsleep) body.SetActive(ActiveState.ACTIVE);
		m_bWakeRequested = false;
	}

	//! One rule puts a hull to sleep: it lies on the ground, its centre of mass has kept within the allowance for
	//! Sleep Seconds, and its propeller gives no push. A flooding boat sleeps so once it is a wreck; a large boat
	//! also sleeps alive. Its propeller's push wakes it, and so does being moved; a blow wakes it from EOnContact,
	//! and flooding a live hull from WakeForFlooding.
	protected void UpdateSleep(IEntity owner, Physics body, float dt)
	{
		bool wreck = m_Flood && m_Flood.IsReady() && m_Flood.IsWrecked();
		bool sleeper = wreck || m_bEnabled;
		if (!sleeper && !m_bAsleep) return;
		if (!m_Settings || !m_Effects || m_Effects.GetWaterlineLength() <= 0) return;
		// The helm works out the propeller's push only while the hull simulates, so this reads its engine and throttle.
		bool pushing = !wreck && m_Helm && m_Helm.IsUnderPower();
		float allowance = m_Effects.GetWaterlineLength() * Math.Max(0.01, m_Settings.m_fSleepMovementPercent) * 0.01;
		float seconds = Math.Max(0.1, m_Settings.m_fSleepSeconds);
		vector pose[4];
		body.GetDirectWorldTransform(pose);
		if (m_bAsleep)
		{
			if (pushing || !sleeper) SetAsleep(false);
			else if (vector.Distance(pose[3], m_vStillCentre) > allowance) SetAsleep(false);
			return;
		}
		// The engine reports ground metres below a hull, and a hull afloat can keep as still as one aground: ground must
		// touch it. Alive, the terrain must also be in the engine's reach, which alone cannot be taken from under a sleeper.
		float ground = m_fTouchTime;
		if (!wreck) ground = Math.Min(ground, m_fTerrainTime);
		// A hull lying still reports its contacts in bursts, so a report holds for as far as the allowance's speed travels in a quarter second.
		if (ground >= 0 && (!body.IsActive() || owner.GetWorld().GetWorldTime() - ground < 250)) m_fTravelSinceGround = 0;
		else m_fTravelSinceGround += body.GetVelocity().Length() * dt;
		bool lying = !pushing && ground >= 0 && m_fTravelSinceGround < allowance / seconds * 0.25;
		// Rotation does not count: a fraction of a degree moves a long hull's ends further than the allowance.
		if (!lying || !m_bStillCentreKnown || vector.Distance(pose[3], m_vStillCentre) > allowance)
		{
			m_vStillCentre = pose[3];
			m_bStillCentreKnown = lying;
			m_fStillSeconds = 0;
			return;
		}
		m_fStillSeconds += dt;
		if (m_fStillSeconds >= seconds) SetAsleep(true);
	}

	protected void SetAsleep(bool asleep)
	{
		m_bAsleep = asleep;
		m_bStillCentreKnown = asleep;
		m_fStillSeconds = 0;
		// The ground has to report again before a woken hull may sleep.
		if (!asleep)
		{
			m_fTerrainTime = -1;
			m_fTouchTime = -1;
			m_fTravelSinceGround = float.MAX;
		}
		Replication.BumpMe();
	}

	protected void TickResponseClass()
	{
		SCR_VehicleDamageManagerComponent damage = SCR_VehicleDamageManagerComponent.Cast(GetOwner().FindComponent(SCR_VehicleDamageManagerComponent));
		if (damage) damage.TickResponseIndexCheck();
	}

	//! Notes where the ground touches the hull, and wakes a sleeping hull that a moving body hits hard enough.
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (Replication.IsClient() || !contact || (other && other.GetRootParent() == owner)) return;
		Physics hull = owner.GetPhysics();
		Physics hitter;
		vector incoming;
		if (contact.Physics1 == hull)
		{
			hitter = contact.Physics2;
			incoming = contact.VelocityBefore2 - contact.VelocityBefore1;
		}
		else if (contact.Physics2 == hull)
		{
			hitter = contact.Physics1;
			incoming = contact.VelocityBefore1 - contact.VelocityBefore2;
		}
		else return;
		if (!hitter || !hitter.IsDynamic())
		{
			// People standing on the deck are not ground.
			if (Math.AbsFloat(contact.Normal[1]) <= 0.5 || ChimeraCharacter.Cast(other)) return;
			float now = owner.GetWorld().GetWorldTime();
			bool terrain = !other || GenericTerrainEntity.Cast(other);
			if (terrain) m_fTerrainTime = now;
			// A breakable prop carries only a hull that does not break through it: the game lets a momentum class
			// through props of its own size or smaller.
			bool carries = terrain;
			if (hitter && !terrain)
			{
				int theirs = hitter.GetResponseIndex();
				carries = theirs < SCR_EPhysicsResponseIndex.TINY_DESTRUCTIBLE || (theirs <= SCR_EPhysicsResponseIndex.HUGE_DESTRUCTIBLE && theirs - SCR_EPhysicsResponseIndex.TINY_DESTRUCTIBLE > hull.GetResponseIndex() - SCR_EPhysicsResponseIndex.TINY_MOMENTUM);
			}
			if (carries && contact.Distance <= TOUCH) m_fTouchTime = now;
			return;
		}
		if (!m_bAsleep || m_bBlowQueued || hitter.GetMass() <= 0 || !m_Settings || !m_Effects) return;
		float wakeSpeed = m_Effects.GetWaterlineLength() * Math.Max(0.01, m_Settings.m_fSleepMovementPercent) * 0.01 / Math.Max(0.1, m_Settings.m_fSleepSeconds);
		vector directed = contact.Normal * vector.Dot(incoming, contact.Normal);
		float reducedMass = hull.GetMass() * hitter.GetMass() / (hull.GetMass() + hitter.GetMass());
		// Bound penetration-correction impulses by the incoming body's actual momentum.
		float impulse = Math.Min(contact.Impulse, directed.Length() * reducedMass);
		if (impulse / hull.GetMass() < wakeSpeed) return;
		m_vWakeImpulse = directed.Normalized() * impulse;
		m_vWakePoint = contact.Position;
		m_bBlowQueued = true;
		GetGame().GetCallqueue().CallLater(WakeFromBlow, 0, false);
	}

	protected void WakeFromBlow()
	{
		m_bBlowQueued = false;
		if (!m_bAsleep)
		{
			m_vWakeImpulse = vector.Zero;
			return;
		}
		// EOnSimulate gives the body the blow its collider took.
		SetAsleep(false);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		Physics body = owner.GetPhysics();
		if (timeSlice <= 0 || !IsSimulated(body) || !body.IsActive() || body.GetMass() <= 0) return;
		// Native vehicle forces precede SIMULATE; collect scripts here before integration.
		m_Step.Capture(owner, body, timeSlice);
		if (m_Helm && m_Helm.IsActive()) m_Helm.ContributeMotion(m_Step);
		if (m_Reserve && m_Reserve.IsActive()) m_Reserve.ContributeMotion(m_Step);
		if (m_Flood && m_Flood.IsActive()) m_Flood.ContributeMotion(m_Step);
		if (m_bEnabled && (!m_bApplied || m_vApplied != m_vBaseline))
		{
			body.SetDamping(m_vBaseline[0], m_vBaseline[1]);
			m_vApplied = m_vBaseline;
			m_bApplied = true;
		}
		if (m_vWakeImpulse != vector.Zero && !m_bBlowQueued)
		{
			m_Step.AddImpulseAt(m_vWakePoint, m_vWakeImpulse);
			m_vWakeImpulse = vector.Zero;
		}
		m_Step.Apply(body);
	}

	override void OnDelete(IEntity owner)
	{
		s_Hulls.RemoveItem(this);
		if (GetGame()) GetGame().GetCallqueue().Remove(WakeFromBlow);
		super.OnDelete(owner);
	}
}

modded class SCR_VehicleDamageManagerComponent
{
	override void TickResponseIndexCheck()
	{
		Physics body = GetOwner().GetPhysics();
		CBM_ShipMotionComponent motion = CBM_ShipMotionComponent.Cast(GetOwner().FindComponent(CBM_ShipMotionComponent));
		if (!motion || !body)
		{
			super.TickResponseIndexCheck();
			return;
		}
		if (motion.SupportsProps(body)) body.SetResponseIndex(SCR_EPhysicsResponseIndex.NORMAL);
		// The native class follows mass times speed on a scale set for cars: a ship would change class at a
		// crawl, and a breakable prop it lies in would turn solid and throw it out.
		else if (motion.IsEnabled()) body.SetResponseIndex(SCR_EPhysicsResponseIndex.HUGE_MOMENTUM);
		else super.TickResponseIndexCheck();
	}

	//! A static or kinematic part (door, rocket pod, turret) is infinitely heavy, so a ship stopped dead on a small
	//! boat's door. A ship's huge momentum passes through huge destructibles. Seated characters are children, not parts.
	override void EOnPhysicsActive(IEntity owner, bool activeState)
	{
		super.EOnPhysicsActive(owner, activeState);
		if (activeState) LetShipsThroughParts(owner);
	}

	protected void LetShipsThroughParts(IEntity parent)
	{
		for (IEntity part = parent.GetChildren(); part; part = part.GetSibling())
		{
			if (ChimeraCharacter.Cast(part)) continue;
			Physics body = part.GetPhysics();
			if (body && (!body.IsDynamic() || body.IsKinematic()) && body.GetResponseIndex() == SCR_EPhysicsResponseIndex.NORMAL)
				body.SetResponseIndex(SCR_EPhysicsResponseIndex.HUGE_DESTRUCTIBLE);
			LetShipsThroughParts(part);
		}
	}
}
