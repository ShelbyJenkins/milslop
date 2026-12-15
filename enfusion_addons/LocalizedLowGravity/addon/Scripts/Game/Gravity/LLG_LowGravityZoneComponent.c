[ComponentEditorProps(insertable: false)]
class LLG_LowGravityZoneComponentClass : ScriptComponentClass {}

class LLG_LowGravityZoneBody
{
	bool IsVehicle;
	VehicleWheeledSimulation Wheels;
	bool Measured;
	bool Lifting;
	bool ReleasePending;
	float ContactBottom;
	float PreviousSupportY;
	int LastHoverFrame = -1;
	bool SampledRagdoll;
	vector ReleaseVelocity;
	ref array<ref RV_WallLiftPoint> LiftPoints;
}

class LLG_LowGravityZoneComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, category: "Low Gravity")]
	protected bool m_bEnabled;
	[Attribute("5", UIWidgets.EditBox, "Gravity transition width. Polygons blend outward from their liftoff outline; spheres blend inward from their radius.", "0 1000 0.1", category: "Low Gravity")]
	protected float m_fBlendDistance;
	[Attribute("0.01", UIWidgets.Slider, "Gravity at the liftoff surface as a fraction of normal gravity. Also scales gentle lift below hover height. Existing upward momentum can carry bodies above that height.", "0.001 1 0.001", category: "Low Gravity")]
	protected float m_fGravityScale;
	[Attribute("1.5", UIWidgets.EditBox, "Hover height of a body's lowest point above ground, water or static objects past the liftoff surface, for characters and buoyant bodies.", "0.1 10 0.1", category: "Low Gravity")]
	protected float m_fLiftHeight;
	[Attribute("2", UIWidgets.EditBox, "Hover height for vehicles.", "0.1 10 0.1", category: "Low Gravity")]
	protected float m_fVehicleLiftHeight;

	protected static const int DISCOVERY_MS = 250;
	// Share of its horizontal speed a ragdoll loses each second.
	protected static const float RAGDOLL_DRAG = 2;
	protected static ref array<LLG_LowGravityZoneComponent> s_aZones = {};
	protected ref map<IEntity, ref LLG_LowGravityZoneBody> m_mBodies = new map<IEntity, ref LLG_LowGravityZoneBody>();
	protected ref RV_EditableSubjectRoster m_Roster = new RV_EditableSubjectRoster();
	protected ref array<IEntity> m_aFound = {};
	protected LLG_LowGravityFlowComponent m_Flow;
	protected SimpleSoundComponent m_Sound;
	protected AudioHandle m_Hum = AudioHandle.Invalid;
	protected float m_fHumRetry;
	protected float m_fGravity;
	protected int m_iFixedFrame;
	protected int m_iCarStep;
	protected float m_fSampleInterval;
	protected bool m_bActive;

	// Signed distance inside the zone's edge; negative outside.
	float Depth(vector position) { return -1; }

	// World box enclosing the zone, for the buoyant-body query.
	protected void GetBounds(out vector minimum, out vector maximum, float padding = 0) {}

	// Empty when the zone's geometry is usable; otherwise why it is not.
	protected string BuildZone() { return string.Empty; }

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!m_bEnabled || SCR_Global.IsEditMode())
			return;
		string failure = BuildZone();
		if (!failure.IsEmpty())
		{
			PrintFormat("LLG_LOW_GRAVITY event=zone_rejected zone=%1 reason=%2", owner.GetName(), failure, level: LogLevel.ERROR);
			return;
		}
		m_fGravity = Math.Max(0, -PhysicsWorld.GetGravity(owner)[1]);
		m_Flow = LLG_LowGravityFlowComponent.Cast(owner.FindComponent(LLG_LowGravityFlowComponent));
		m_bActive = true;
		s_aZones.Insert(this);
		Discover();
		GetGame().GetCallqueue().CallLater(Discover, DISCOVERY_MS, true);
		SetEventMask(owner, EntityEvent.FIXEDFRAME);
		if (!System.IsConsoleApp())
		{
			m_Sound = SimpleSoundComponent.Cast(owner.FindComponent(SimpleSoundComponent));
			if (m_Sound && m_Sound.GetEventIndex("SOUND_LLG_HUM") >= 0)
				SetEventMask(owner, EntityEvent.FRAME);
			else
				m_Sound = null;
		}
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void OnDelete(IEntity owner)
	{
		StopHum();
		m_bActive = false;
		s_aZones.RemoveItem(this);
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Discover);
			GetGame().GetCallqueue().Remove(ReleaseCharacter);
		}
		m_Roster.Unbind();
		m_mBodies.Clear();
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		// One local loop covers all fields, including overlaps, at the listener.
		if (!m_Sound)
			return;
		foreach (LLG_LowGravityZoneComponent candidate : s_aZones)
		{
			if (!candidate.m_Sound)
				continue;
			if (candidate != this)
				return;
			break;
		}
		vector camera[4];
		owner.GetWorld().GetCurrentCamera(camera);
		float strength;
		foreach (LLG_LowGravityZoneComponent zone : s_aZones)
		{
			if (!zone.m_bEnabled || !zone.m_Sound)
				continue;
			float depth = zone.Depth(camera[3]);
			if (depth <= 0)
				continue;
			float blend = 1;
			if (zone.m_fBlendDistance > 0)
				blend = Math.Min(depth / zone.m_fBlendDistance, 1);
			strength = Math.Max(strength, blend);
		}
		if (strength <= 0)
		{
			StopHum();
			return;
		}
		m_Sound.SetTransformation(camera);
		m_Sound.SetSignalValueStr("FieldStrength", strength);
		m_fHumRetry -= timeSlice;
		if (!m_Sound.IsHandleValid(m_Hum) && m_fHumRetry <= 0)
		{
			m_Hum = m_Sound.PlayStr("SOUND_LLG_HUM");
			// Inaudible voices can be rejected; do not retry them every frame.
			m_fHumRetry = DISCOVERY_MS * 0.001;
		}
	}

	protected void StopHum()
	{
		m_fHumRetry = 0;
		if (m_Hum == AudioHandle.Invalid)
			return;
		AudioSystem.TerminateSound(m_Hum);
		m_Hum = AudioHandle.Invalid;
	}

	protected void Discover()
	{
		for (int index = m_mBodies.Count() - 1; index >= 0; index--)
		{
			if (!Holds(m_mBodies.GetKey(index)))
				m_mBodies.RemoveElement(index);
		}
		if (m_Roster.Bind())
		{
			foreach (IEntity subject, bool vehicle : m_Roster.GetSubjects())
				Admit(subject, vehicle);
		}
		// Buoyant bodies, and vehicles without editable metadata, are not in the
		// roster. Props keep the static entity flag even with a dynamic body.
		vector minimum, maximum;
		GetBounds(minimum, maximum);
		GetOwner().GetWorld().QueryEntitiesByAABB(minimum, maximum, CollectSubject, null,
			EQueryEntitiesFlags.STATIC | EQueryEntitiesFlags.DYNAMIC | EQueryEntitiesFlags.WITH_OBJECT | EQueryEntitiesFlags.NO_PROXIES);
		foreach (IEntity body : m_aFound)
			Admit(body, body.FindComponent(BaseVehicleControllerComponent) != null);
		m_aFound.Clear();
	}

	// A hit collider's body is its nearest dynamic ancestor with a buoyancy
	// component or a vehicle controller. Held and worn items move with their
	// character.
	protected bool CollectSubject(IEntity entity)
	{
		while (entity && !entity.IsDeleted())
		{
			if (ChimeraCharacter.Cast(entity))
				return true;
			Physics physics = entity.GetPhysics();
			if (physics && physics.IsDynamic()
				&& (entity.FindComponent(BuoyancyComponent) || entity.FindComponent(BaseVehicleControllerComponent)))
			{
				m_aFound.Insert(entity);
				return true;
			}
			entity = entity.GetParent();
		}
		return true;
	}

	protected void Admit(IEntity subject, bool vehicle)
	{
		if (m_mBodies.Contains(subject) || !Holds(subject))
			return;
		LLG_LowGravityZoneBody body = new LLG_LowGravityZoneBody();
		body.IsVehicle = vehicle;
		if (vehicle && Replication.IsRunning() && subject.FindComponent(NwkCarMovementComponent))
			body.Wheels = VehicleWheeledSimulation.Cast(subject.FindComponent(VehicleWheeledSimulation));
		m_mBodies.Set(subject, body);
	}

	// A body stays registered while any part of its bounds can reach the zone.
	protected bool Holds(IEntity subject)
	{
		if (!subject || subject.IsDeleted() || !subject.GetPhysics())
			return false;
		vector minimum, maximum;
		subject.GetWorldBounds(minimum, maximum);
		// Admit fast entrants before they can cross between discovery updates.
		float reach = vector.Distance(minimum, maximum) * 0.5
			+ subject.GetPhysics().GetVelocity().Length() * (DISCOVERY_MS * 0.001);
		vector centre = (minimum + maximum) * 0.5;
		vector zoneMinimum, zoneMaximum;
		GetBounds(zoneMinimum, zoneMaximum, reach);
		for (int axis = 0; axis < 3; axis++)
		{
			if (centre[axis] < zoneMinimum[axis] || centre[axis] > zoneMaximum[axis]) return false;
		}
		return Depth(centre) > -reach;
	}

	protected bool Simulates(IEntity subject)
	{
		// An ownership handoff can leave an active rigid body on both authority and owner.
		RplComponent replication = RplComponent.Cast(subject.FindComponent(RplComponent));
		if (replication && replication.IsRemoteProxy())
			return false;
		if (!replication && Replication.IsClient())
			return false;
		ChimeraCharacter character = ChimeraCharacter.Cast(subject);
		// A seated character moves with its vehicle, and a ragdoll by its bones.
		if (character)
			return (!replication || replication.IsOwner()) && !CompartmentAccessComponent.GetVehicleIn(character)
				&& !character.GetAnimationComponent().IsRagdollActive();
		Physics physics = subject.GetPhysics();
		return physics.IsDynamic() && !physics.IsKinematic() && physics.GetMass() > 0
			&& physics.GetSimulationState() == SimulationState.SIMULATION;
	}

	// Whether a lift zone acts on the subject at this centre of mass.
	static bool Lifts(IEntity subject, vector centre)
	{
		foreach (LLG_LowGravityZoneComponent zone : s_aZones)
		{
			if (zone.m_mBodies.Contains(subject) && zone.Depth(centre) > 0)
				return true;
		}
		return false;
	}

	// Overlapping zones would stack their corrections, so only the deepest
	// zone holding a body acts on it; the first placed wins a tie.
	protected bool Wins(IEntity subject, vector centre, float depth)
	{
		bool earlier = true;
		foreach (LLG_LowGravityZoneComponent zone : s_aZones)
		{
			if (zone == this)
			{
				earlier = false;
				continue;
			}
			if (!zone.m_mBodies.Contains(subject))
				continue;
			float other = zone.Depth(centre);
			if (other > depth || (earlier && other == depth))
				return false;
		}
		return true;
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		StepBodies(timeSlice, false);
	}

	// The two peers' fixed frames can land on opposite vehicle physics steps.
	static void StepCars(BaseWorld world, float dt)
	{
		foreach (LLG_LowGravityZoneComponent zone : s_aZones)
		{
			if (zone.GetOwner().GetWorld() == world)
				zone.StepBodies(dt, true);
		}
	}

	protected void StepBodies(float timeSlice, bool cars)
	{
		if (!m_bActive || timeSlice <= 0)
			return;
		if (cars)
			m_iCarStep++;
		else
			m_iFixedFrame++;
		m_fSampleInterval = timeSlice;
		float step = Math.Min(timeSlice, 0.1);
		for (int index = m_mBodies.Count() - 1; index >= 0; index--)
		{
			IEntity subject = m_mBodies.GetKey(index);
			LLG_LowGravityZoneBody body = m_mBodies.GetElement(index);
			if ((body.Wheels != null) != cars)
				continue;
			body.Lifting = false;
			// Discovery removes bodies that left; this only skips what it has not yet.
			if (!subject || subject.IsDeleted() || !subject.GetPhysics())
				continue;
			ChimeraCharacter character = ChimeraCharacter.Cast(subject);
			LLG_RagdollBones bones;
			if (character && LLG_RagdollBones.Find(character, bones))
			{
				if (bones)
					LiftRagdoll(character, body, bones, step);
				continue;
			}
			if (!Simulates(subject))
				continue;
			Physics physics = subject.GetPhysics();
			vector transform[4];
			physics.GetWorldTransform(transform);
			vector centre = physics.GetCenterOfMass().Multiply4(transform);
			float depth = Depth(centre);
			if (depth > 0 && Wins(subject, centre, depth))
				Apply(subject, body, physics, centre, depth, step);
		}
	}

	protected void Apply(IEntity subject, LLG_LowGravityZoneBody body, Physics physics, vector centre, float depth, float dt)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(subject);
		// Colliders that meet the ground set a prop's lowest point; visual
		// bounds can include parts that never touch it.
		if (!character && !body.Measured)
		{
			body.ContactBottom = RV_WallLift.ContactBottom(subject);
			// A body with a buoyancy box lifts at the box's six face points,
			// balanced around the centre of mass, which keeps it level.
			array<ref RV_WallLiftPoint> points = RV_WallLift.CreatePoints(subject, physics, null, body.ContactBottom);
			if (points.Count() > 1)
				body.LiftPoints = points;
			body.Measured = true;
		}
		if (body.Wheels && depth >= m_fBlendDistance && body.Wheels.IsValid() && !body.Wheels.HasAnyGroundContact())
		{
			Vehicle car = Vehicle.Cast(subject);
			if (car)
				car.LLG_TrackLift(body, physics, centre, m_iCarStep, dt);
		}
		float target = m_fLiftHeight;
		if (body.IsVehicle)
			target = m_fVehicleLiftHeight;
		vector velocity = physics.GetVelocity();
		vector change;
		if (m_Flow)
			change = m_Flow.VelocityChange(centre, velocity, Math.Clamp(depth / Math.Max(m_fBlendDistance, 0.001), 0, 1), dt);
		float interval = HoverSampleInterval(body, depth);
		physics.SetActive(ActiveState.ACTIVE);
		if (body.LiftPoints)
		{
			LiftAtPoints(subject, body, physics, depth, target, dt, interval);
			physics.ApplyImpulse(change * physics.GetMass());
			return;
		}
		vector bottom = RV_WallLift.Bottom(subject, body.ContactBottom);
		float net = NetAcceleration(subject, depth, bottom, velocity[1], target, dt, body.PreviousSupportY, interval, centre[1] - bottom[1]);
		change += vector.Up * ((m_fGravity + net) * dt);
		if (!character)
		{
			physics.ApplyImpulse(change * physics.GetMass());
			return;
		}
		physics.SetVelocity(velocity + change);
		if (body.ReleasePending)
			body.ReleaseVelocity += change;
		body.Lifting = net > 0;
		// Grounded movement discards velocity until the character falls.
		if (body.Lifting && !body.ReleasePending && !character.GetAnimationComponent().PhysicsIsFalling())
		{
			body.ReleasePending = true;
			body.ReleaseVelocity = physics.GetVelocity();
			GetGame().GetCallqueue().CallLater(ReleaseCharacter, 0, false, character, body);
		}
	}

	// Every machine simulates its own copy of a ragdoll, so each lifts the bones
	// of its own. The engine ends a ragdoll only once its bones are slow in the
	// world, and nothing slows a floating body: the zone brakes a ragdoll where
	// it would carry a standing character.
	protected void LiftRagdoll(ChimeraCharacter character, LLG_LowGravityZoneBody body, LLG_RagdollBones bones, float dt)
	{
		if (CompartmentAccessComponent.GetVehicleIn(character))
			return;
		vector velocity, bottom;
		vector centre = bones.Measure(velocity, bottom);
		float depth = Depth(centre);
		if (depth <= 0 || !Wins(character, centre, depth))
			return;
		vector change = velocity * (-Math.Min(RAGDOLL_DRAG * dt, 1));
		float interval = HoverSampleInterval(body, depth, true);
		float net = NetAcceleration(character, depth, bottom, velocity[1], m_fLiftHeight, dt, body.PreviousSupportY, interval, centre[1] - bottom[1]);
		change[1] = 0;
		bones.AddVelocity(change);
		bones.AddGravity(vector.Up * ((m_fGravity + net) * dt));
	}

	// Each point holds its own part of the body at the lift height.
	protected void LiftAtPoints(IEntity subject, LLG_LowGravityZoneBody body, Physics physics, float depth, float target, float dt, float interval)
	{
		vector transform[4];
		// The displayed entity pose can lag and make balanced lift act off-centre.
		physics.GetWorldTransform(transform);
		// Sample every point before any point's impulse changes the body.
		foreach (RV_WallLiftPoint point : body.LiftPoints)
		{
			vector bottom = point.LocalBottom.Multiply4(transform);
			point.Acceleration = NetAcceleration(subject, depth, bottom, physics.GetVelocityAt(bottom)[1], target, dt, point.PreviousSupportY, interval);
		}
		foreach (RV_WallLiftPoint forcePoint : body.LiftPoints)
		{
			float correction = (m_fGravity + forcePoint.Acceleration) * physics.GetMass() * forcePoint.Weight * dt;
			physics.ApplyImpulseAt(forcePoint.LocalPosition.Multiply4(transform), vector.Up * correction);
		}
	}

	// A skipped frame or a switch between stance and ragdoll breaks the pair of samples.
	protected float HoverSampleInterval(LLG_LowGravityZoneBody body, float depth, bool ragdoll = false)
	{
		if (depth < m_fBlendDistance)
			return 0;
		float interval;
		int frame = m_iFixedFrame;
		if (body.Wheels)
			frame = m_iCarStep;
		if (body.LastHoverFrame == frame - 1 && body.SampledRagdoll == ragdoll)
			interval = m_fSampleInterval;
		body.LastHoverFrame = frame;
		body.SampledRagdoll = ragdoll;
		return interval;
	}

	// Net vertical acceleration, positive up.
	protected float NetAcceleration(IEntity subject, float depth, vector bottom, float verticalSpeed,
		float target, float dt, inout float previousSupportY, float interval, float centreAboveBottom = 0)
	{
		float weak = m_fGravity * m_fGravityScale;
		if (depth < m_fBlendDistance)
			return -Math.Lerp(m_fGravity, weak, depth / m_fBlendDistance);
		float surfaceY = RV_WallLift.SurfaceHeight(subject, bottom);
		// Use live velocity for impacts. A centre-speed sample also follows changes in stance or hull tilt.
		float supportY = surfaceY + centreAboveBottom;
		float clearanceSpeed = verticalSpeed;
		if (interval > 0)
			clearanceSpeed -= (supportY - previousSupportY) / interval;
		previousSupportY = supportY;
		float offset = target - (bottom[1] - surfaceY);
		// Preserve jump momentum while the gap beneath the body opens.
		if (offset > 0 && clearanceSpeed >= 0)
			return Math.Min(m_fGravity, weak * offset / Math.Max(target, 0.1));
		// Falling bodies settle toward the lift height; downward pull stays weak.
		float speed = Math.Sqrt(2 * weak * Math.AbsFloat(offset));
		if (offset < 0)
			speed = -speed;
		return Math.Clamp((speed - clearanceSpeed) / dt, -weak, m_fGravity);
	}

	// Called by the call queue after physics releases its entity locks.
	protected void ReleaseCharacter(ChimeraCharacter character, LLG_LowGravityZoneBody body)
	{
		if (!body)
			return;
		body.ReleasePending = false;
		if (!m_bActive || !character || character.IsDeleted() || m_mBodies.Get(character) != body || !body.Lifting)
			return;
		// Ownership, a seat or a ragdoll can arrive between the step and this call.
		CharacterControllerComponent controller = character.GetCharacterController();
		if (!controller || controller.IsDead() || !Simulates(character))
			return;
		RV_WallLift.ReleaseCharacter(character, body.ReleaseVelocity);
	}

#ifdef WORKBENCH
	protected static const int START_COLOR = 0xFF50B4FF;
	protected static const int LIFTOFF_COLOR = 0xFFFFC350;
	protected static const int DISABLED_COLOR = 0xFF969696;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	// The selected zone shows its edge, where gravity starts weakening, and
	// its liftoff surface.
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		int start = START_COLOR;
		int liftoff = LIFTOFF_COLOR;
		if (!m_bEnabled)
		{
			start = DISABLED_COLOR;
			liftoff = DISABLED_COLOR;
		}
		DrawPreview(owner, start, liftoff);
	}

	protected void DrawPreview(IEntity owner, int startColor, int liftoffColor) {}
#endif
}
