class RV_WallContactState
{
	bool IsVehicle;
	bool IsBuoyant;
	bool WasWithin;
	bool ImpactApplied;
	bool Rebounding;
	bool StillClosing;
	float NextDamageTime;
	float ContactBottom;
	bool Lifting;
	bool ReleasePending;
	vector ReleaseVelocity;
	vector LiftDirection;
	ref array<ref RV_WallLiftPoint> LiftPoints;
}

// One body's standing against the wall for the current step. Reused rather
// than allocated per body per physics update.
class RV_WallSample
{
	vector Origin;
	vector Inward;
	// Signed distance inward from the outer centreline, positive inside.
	float OriginDistance;
	float CentreDistance;
	// Half the body's oriented bounds along Inward.
	float Extent;
}

// Launch characters and rebound vehicles without a map-wide physics body.
// Soft contact has no outer physics wall. Rebound precedes the visible face;
// the authored outer reference plane remains the lethal boundary.
class RV_WallContact : RV_WallWake
{
	protected static const int ROSTER_REFRESH_MS = 1000;
	// Share of its speed against the wall a carried ragdoll loses each second.
	protected static const float RAGDOLL_DRAG = 2;
	// How long the server keeps holding a car's corrections after it leaves the field.
	protected static const float FIELD_FOLLOW_MS = 100;
	protected RV_BoundaryCurtainGeneration m_Generation;
	protected IEntity m_Owner;
	protected ref RV_OuterCurtainSettings m_Settings;
	protected ref RV_WallGravity m_Field;
	protected ref map<IEntity, ref RV_WallContactState> m_Contacts = new map<IEntity, ref RV_WallContactState>();
	protected ref RV_EditableSubjectRoster m_Roster = new RV_EditableSubjectRoster();
	protected ref map<IEntity, bool> m_Nearby = new map<IEntity, bool>();
	protected float m_RosterWallSpeed;
	protected RV_RuleOuterWallDeathComponent m_DeathRule;
	protected RV_VeilMotionComponent m_Motion;
	protected string m_sZoneId;
	protected ref RandomGenerator m_Random = new RandomGenerator();
	protected ref RV_WallSample m_Sample = new RV_WallSample();
	// A closed zone's built outer loop. Null for an open wall, which is one
	// plane and keeps the live line translation maintains.
	protected ref RV_LoopSegmentIndex m_OuterLoop;
	protected vector m_BoundsCentre;
	protected float m_BoundsRadius;
	protected vector m_Inward;
	protected vector m_Line;
	protected bool m_bEnabled;

	void Bind(RV_BoundaryCurtainGeneration generation, IEntity owner, RV_OuterCurtainSettings settings, bool enabled)
	{
		Release();
		m_Owner = owner;
		m_Generation = generation;
		m_Settings = settings;
		m_bEnabled = enabled;
		if (!Enabled()) return;
		if (!BindGeometry(generation))
		{
			Print("RV_CURTAIN event=soft_contact_geometry_unavailable", LogLevel.ERROR);
			m_bEnabled = false;
			return;
		}
		m_DeathRule = RV_RuleOuterWallDeathComponent.Cast(owner.FindComponent(RV_RuleOuterWallDeathComponent));
		// Only an open wall moves. A closed zone's walls stand still while a wall crosses the zone.
		RV_PlayZoneComponent provider = RV_BoundaryRuntime.ResolvePlayZone(owner);
		if (provider) m_sZoneId = provider.GetActiveZoneId();
		if (!m_OuterLoop) m_Motion = RV_VeilMotionComponent.ForProvider(provider);
		if (m_Motion)
		{
			float duration;
			string failure;
			m_Motion.CheckStraightWallMovement(m_RosterWallSpeed, duration, failure);
		}
		float gravity = Math.Max(0, -PhysicsWorld.GetGravity(owner)[1]);
		m_Field = new RV_WallGravity();
		m_Field.StartDistance = settings.m_fGravityStartDistance;
		m_Field.LiftoffDistance = settings.m_fLiftoffDistance;
		m_Field.ContactDistance = settings.GetContactDistance(generation.SourceShape);
		m_Field.TargetClearance = settings.m_fLiftHeight;
		m_Field.Gravity = gravity;
		m_Field.MaxDriftAcceleration = settings.m_fDriftAcceleration;
		m_Roster.GetOnChanged().Insert(OnRosterChanged);
		RefreshRoster();
		GetGame().GetCallqueue().CallLater(RefreshRoster, ROSTER_REFRESH_MS, true);
		GetGame().OnWorldSimulatePhysicsInvoker().Insert(StepRigidBodies);
	}

	// An open wall is one world-spanning plane, kept current by translation.
	// A closed wall samples the mitred outer loop the curtain actually built,
	// which near a convex corner stands beyond Outer Bounds; that built face
	// is the one a body meets, and the death rule tests the same loop.
	protected bool BindGeometry(notnull RV_BoundaryCurtainGeneration generation)
	{
		m_OuterLoop = null;
		if (generation.SourceShape.HasOpenBoundary())
		{
			m_Line = generation.StraightOuterStart;
			return generation.SourceShape.GetBoundaryInwardNormal(generation.SourceShape.GetCentre(), m_Inward);
		}

		m_OuterLoop = RV_LoopSegmentIndex.FromLoop(generation.Layout.OuterLoop);
		m_BoundsCentre = generation.SourceShape.GetCentre();
		m_BoundsCentre[1] = (generation.Layout.BottomY + generation.Layout.WallTopY) * 0.5;
		float radiusSq;
		foreach (vector point : generation.Layout.OuterLoop)
			radiusSq = Math.Max(radiusSq, vector.DistanceSqXZ(point, m_BoundsCentre));
		float halfHeight = (generation.Layout.WallTopY - generation.Layout.BottomY) * 0.5;
		m_BoundsRadius = Math.Sqrt(radiusSq + halfHeight * halfHeight);
		return m_OuterLoop != null;
	}

	protected bool WithinReach(vector minimum, vector maximum, float reach)
	{
		vector centre = (minimum + maximum) * 0.5;
		reach += vector.Distance(minimum, maximum) * 0.5;
		// Open walls retain their infinite-plane contact semantics as they move.
		if (!m_OuterLoop)
			return Math.AbsFloat(vector.Dot(centre - m_Line, m_Inward)) <= reach;
		reach += m_BoundsRadius;
		return vector.DistanceSq(centre, m_BoundsCentre) <= reach * reach;
	}

	protected bool IsCandidate(IEntity subject)
	{
		if (!Enabled() || !subject || subject.IsDeleted()) return false;
		vector minimum, maximum;
		subject.GetWorldBounds(minimum, maximum);
		float speed = m_RosterWallSpeed;
		Physics physics = subject.GetPhysics();
		if (physics) speed += physics.GetVelocity().Length();
		// Registration events do not report movement. Retain bodies that can
		// reach the wall before the next roster/contact refresh. Use the wall's
		// peak speed even while it waits to start or accelerates.
		return WithinReach(minimum, maximum,
			m_Settings.m_fGravityStartDistance + 4 + speed * ((ROSTER_REFRESH_MS + RV_WallCollisionActivity.REFRESH_MS) * 0.001));
	}

	bool Enabled()
	{
		return m_bEnabled && m_Generation && m_Generation.Layout && m_Settings;
	}

	bool CanConfirmShove(IEntity subject, WorldTimestamp at, float age)
	{
		vector travel;
		if (!Enabled() || !m_Motion || !subject.GetPhysics() || !m_Motion.GetTravelSinceShove(at, travel)) return false;
		vector centre;
		float extent = RV_WallLift.Extent(subject, m_Inward, centre);
		float distance = vector.Dot(centre - (m_Line - travel), m_Inward);
		// Replication can show either the approach or flight pose when the report arrives.
		vector displacement = subject.GetPhysics().GetVelocity() * (Math.Max(0, age) + 0.25);
		float projected = vector.Dot(displacement, m_Inward);
		float margin = m_RosterWallSpeed * 0.05;
		vector minimum, maximum;
		subject.GetWorldBounds(minimum, maximum);
		return Math.Min(distance, distance - projected) <= m_Field.ContactDistance + extent + margin
			&& Math.Max(distance, distance - projected) >= -extent - margin
			&& minimum[1] - Math.Max(0, displacement[1]) <= m_Generation.Layout.WallTopY
			&& maximum[1] - Math.Min(0, displacement[1]) >= m_Generation.Layout.BottomY;
	}

	// Signed distance inward from the outer centreline, positive inside, with
	// the inward normal there. The search radius bounds the closed-loop lookup
	// to the field; a body beyond it has no contact to evaluate.
	protected bool SampleWall(vector position, float searchRadius, out vector inward, out float distance)
	{
		if (!m_OuterLoop)
		{
			inward = m_Inward;
			distance = vector.Dot(position - m_Line, m_Inward);
			return true;
		}

		return m_OuterLoop.NearestInward(position, searchRadius, inward, distance);
	}

	// One wall sample per body per step. Bounds centre and extent are taken
	// along the sampled normal, so the straight path is unchanged arithmetic.
	protected bool SampleSubject(IEntity subject, float reach)
	{
		vector minimum, maximum;
		subject.GetWorldBounds(minimum, maximum);
		if (m_OuterLoop && !WithinReach(minimum, maximum, reach + 2))
			return false;
		m_Sample.Origin = subject.GetOrigin();
		if (!ChimeraCharacter.Cast(subject) && subject.GetPhysics())
		{
			vector pose[4];
			subject.GetPhysics().GetWorldTransform(pose);
			m_Sample.Origin = pose[3];
		}
		// The lookup starts at the entity pivot, which can be offset from its bounds.
		float searchRadius = reach
			+ (vector.DistanceXZ(minimum, maximum) * 0.5)
			+ vector.DistanceXZ(m_Sample.Origin, (minimum + maximum) * 0.5) + 2;
		if (!SampleWall(m_Sample.Origin, searchRadius, m_Sample.Inward, m_Sample.OriginDistance))
			return false;

		vector centre;
		m_Sample.Extent = RV_WallLift.Extent(subject, m_Sample.Inward, centre);
		m_Sample.CentreDistance = PointDistance(centre);
		return true;
	}

	// Distance inward from the outer centreline at a point on the sampled
	// body, linearized from its normal. Exact against a plane; a closed loop's
	// curvature only separates the two within a metre or so of a corner.
	protected float PointDistance(vector position)
	{
		return m_Sample.OriginDistance + vector.Dot(position - m_Sample.Origin, m_Sample.Inward);
	}

	override void BeforeMove(BaseWorld world, array<vector> nextOuterLine, float bottomY,
		float topY, float thickness, vector delta, RV_BoundaryCurtainComponent curtain)
	{
		if (Enabled())
		{
			m_Line = nextOuterLine[0];
			CollectContacts();
			return;
		}
		super.BeforeMove(world, nextOuterLine, bottomY, topY, thickness, delta, curtain);
	}

	// Also discover bodies walking into a wall while it is waiting or finished,
	// including buoyant props and vehicle prefabs without editable metadata.
	// A straight wall spans the map and a closed loop can have hundreds of
	// edges, so query around each registered body near the wall rather than
	// along it. The cost follows the bodies at the wall; a loose body with
	// none of them nearby goes undiscovered.
	void Refresh()
	{
		if (!Enabled()) return;
		CollectContacts();
		float reach = m_Settings.m_fGravityStartDistance + 4;
		array<vector> around = {vector.Zero, vector.Zero};
		vector inward;
		float distance;
		foreach (IEntity subject, bool vehicle : m_Nearby)
		{
			if (!subject || subject.IsDeleted()) continue;
			vector minimum, maximum;
			subject.GetWorldBounds(minimum, maximum);
			if (!WithinReach(minimum, maximum, reach)) continue;
			vector origin = subject.GetOrigin();
			if (!SampleWall(origin, reach, inward, distance)) continue;
			around[0] = origin - Vector(reach, 0, 0);
			around[1] = origin + Vector(reach, 0, 0);
			QuerySegment(around, reach * 2);
		}
	}

	protected void QuerySegment(notnull array<vector> line, float thickness)
	{
		QuerySubjects(m_Owner.GetWorld(), line, m_Generation.Layout.BottomY,
			m_Generation.Layout.WallTopY, thickness, vector.Zero);
		foreach (IEntity subject, bool vehicle : m_Subjects)
			PrepareContact(subject, vehicle);
		m_Subjects.Clear();
	}

	override protected bool CollectSubject(IEntity entity)
	{
		IEntity subject = entity;
		while (subject && !subject.IsDeleted())
		{
			if (subject.GetPhysics() && subject.FindComponent(BuoyancyComponent))
			{
				m_Subjects.Set(subject, subject.FindComponent(BaseVehicleControllerComponent) != null);
				return true;
			}
			subject = subject.GetParent();
		}
		return super.CollectSubject(entity);
	}

	protected void RefreshRoster()
	{
		if (!m_Roster.Bind()) return;
		m_Nearby.Clear();
		foreach (IEntity subject, bool vehicle : m_Roster.GetSubjects())
		{
			if (IsCandidate(subject)) m_Nearby.Set(subject, vehicle);
		}
	}

	protected void OnRosterChanged(IEntity subject, bool vehicle, bool registered)
	{
		if (!registered) m_Nearby.Remove(subject);
		else if (m_Roster.IsBound() && IsCandidate(subject)) m_Nearby.Set(subject, vehicle);
	}

	protected void CollectContacts()
	{
		// Kinematic player capsules are absent from the dynamic-body query.
		// The same native editable roster used by the death rule covers them.
		foreach (IEntity subject, bool vehicle : m_Nearby)
		{
			PrepareContact(subject, vehicle);
		}
	}

	// Admit approaching bodies before they can cross the field edge between refreshes.
	protected float ContactReach(IEntity subject)
	{
		float reach = m_Settings.m_fGravityStartDistance + 2;
		Physics physics = subject.GetPhysics();
		if (!physics || ChimeraCharacter.Cast(subject)) return reach;
		return reach + (physics.GetVelocity().Length() + m_RosterWallSpeed) * (RV_WallCollisionActivity.REFRESH_MS * 0.001);
	}

	protected void PrepareContact(IEntity subject, bool vehicle)
	{
		if (!subject || subject.IsDeleted() || !subject.GetPhysics() || m_Contacts.Contains(subject)) return;
		if (ChimeraCharacter.Cast(subject) && CompartmentAccessComponent.GetVehicleIn(subject)) return;
		DamageManagerComponent damage = DamageManagerComponent.Cast(subject.FindComponent(DamageManagerComponent));
		ChimeraCharacter character = ChimeraCharacter.Cast(subject);
		// The dead stay only while they float or are still a ragdoll.
		if (damage && damage.IsDestroyed() && (!character || !character.GetAnimationComponent().IsRagdollActive())
			&& (character || !subject.FindComponent(BuoyancyComponent))) return;
		float reach = ContactReach(subject);
		if (!SampleSubject(subject, reach)) return;
		float extent = m_Sample.Extent;
		float distance = m_Sample.CentreDistance;
		if (distance - extent > reach || distance + extent < -2) return;
		vector minimum, maximum;
		subject.GetWorldBounds(minimum, maximum);
		if (minimum[1] > m_Generation.Layout.WallTopY || maximum[1] < m_Generation.Layout.BottomY) return;
		RV_WallContactState state = new RV_WallContactState();
		state.IsVehicle = vehicle;
		state.IsBuoyant = subject.FindComponent(BuoyancyComponent) != null;
		m_Contacts.Set(subject, state);
	}

	void Step(float timeSlice)
	{
		StepBodies(timeSlice, true);
	}

	protected void StepRigidBodies(float timeSlice)
	{
		StepBodies(timeSlice, false);
	}

	protected void StepBodies(float timeSlice, bool characters)
	{
		if (!Enabled() || timeSlice <= 0) return;
		RV_BoundaryCurtainGeneration generation = m_Generation;
		float step = Math.Min(timeSlice, 0.1);
		float now = m_Owner.GetWorld().GetWorldTime();
		float speed;
		if (m_Motion) speed = m_Motion.GetStraightWallSpeed();
		for (int index = m_Contacts.Count() - 1; index >= 0; index--)
		{
			IEntity subject = m_Contacts.GetKey(index);
			RV_WallContactState state = m_Contacts.GetElement(index);
			ChimeraCharacter character = ChimeraCharacter.Cast(subject);
			if ((character != null) != characters) continue;
			state.Lifting = false;
			if (!subject || subject.IsDeleted() || (character && CompartmentAccessComponent.GetVehicleIn(subject)))
			{
				m_Contacts.RemoveElement(index);
				continue;
			}
			RplComponent replication = RplComponent.Cast(subject.FindComponent(RplComponent));
			LLG_RagdollBones bones;
			bool ragdollActive = character && LLG_RagdollBones.Find(character, bones);
			float reach = ContactReach(subject);
			if (!SampleSubject(subject, reach))
			{
				m_Contacts.Remove(subject);
				continue;
			}
			float extent = m_Sample.Extent;
			float distance = m_Sample.CentreDistance;
			float gap = distance - extent;
			float beyondWall = -m_Sample.OriginDistance;
			DamageManagerComponent damage = DamageManagerComponent.Cast(subject.FindComponent(DamageManagerComponent));
			if (damage && damage.IsDestroyed() && !ragdollActive && (!state.IsBuoyant || character))
			{
				m_Contacts.Remove(subject);
				continue;
			}
			if (beyondWall <= 0 && damage && !damage.IsDestroyed() && damage.IsDamageHandlingEnabled())
				state.WasWithin = true;
			vector minimum, maximum;
			subject.GetWorldBounds(minimum, maximum);
			Physics physics = subject.GetPhysics();
			if (!physics) continue;
			float contactDistance = m_Field.ContactDistance;
			bool touching = gap <= contactDistance && minimum[1] <= m_Generation.Layout.WallTopY
				&& maximum[1] >= m_Generation.Layout.BottomY;
			// Rearm only after separation, rather than treating resting contact
			// or velocity maintenance as another crash or character launch.
			if (gap > contactDistance + 0.2) state.ImpactApplied = false;
			// Nothing can shove a ragdoll before its bones are found, so its touch waits for them.
			bool impact = touching && !state.ImpactApplied && (bones || !ragdollActive);
			if (impact) state.ImpactApplied = true;
			// A new owner can take over after the shove has rearmed but before field exit.
			if (impact) state.Rebounding = true;
			if (gap > m_Field.StartDistance) state.Rebounding = false;
			if (m_DeathRule && state.WasWithin)
			{
				// Repeat at the wall's 50 ms target cadence, even on fast clients.
				// A new touch hits immediately; remaining trapped keeps hitting.
				bool atFace = touching && gap <= contactDistance - m_Settings.m_fContactLeadDistance;
				if (beyondWall > 0 || impact || (atFace && now >= state.NextDamageTime))
				{
					state.NextDamageTime = now + 50;
					m_DeathRule.OnWallContact(subject, state.IsVehicle, m_Settings.m_fContactDamageFraction, beyondWall);
					// A lethal hit can end the match and replace or remove its wall.
					if (!Enabled() || m_Generation != generation) return;
					if (!subject || subject.IsDeleted())
					{
						m_Contacts.RemoveElement(index);
						continue;
					}
				}
			}
			if (gap > reach || distance + extent < -2
				|| minimum[1] > m_Generation.Layout.WallTopY || maximum[1] < m_Generation.Layout.BottomY)
			{
				m_Contacts.Remove(subject);
				continue;
			}
			if (damage && damage.IsDestroyed() && !ragdollActive && (!state.IsBuoyant || character)) continue;
			if (impact && state.IsVehicle && beyondWall <= 0)
			{
				ApplyVehicleImpact(subject, physics);
				if (!Enabled() || m_Generation != generation) return;
				if (!subject || subject.IsDeleted()) continue;
				physics = subject.GetPhysics();
				if (!physics) continue;
			}
			// Every machine simulates its own copy of a ragdoll, so each moves the bones
			// of its own, without the chance in the shove and the lift: it would part
			// the copies.
			if (!bones)
			{
				if (ragdollActive) continue;
				if (replication && replication.IsRemoteProxy())
				{
					state.LiftPoints = null;
					state.StillClosing = false;
					continue;
				}
				if (!replication && Replication.IsClient()) continue;
				if (character && replication && !replication.IsOwner()) continue;
				if (!character && (!physics.IsDynamic() || physics.IsKinematic() || physics.GetMass() <= 0
					|| physics.GetSimulationState() != SimulationState.SIMULATION)) continue;
			}
			// A rigid body can be moving into the face again without having
			// separated. Only crash damage waits for another contact event.
			bool shove = impact;
			if (!character)
				shove = touching && !state.StillClosing && vector.Dot(physics.GetVelocity(), m_Sample.Inward) < speed;
			// Outside the field the server keeps its native corrections, so cars there
			// still hit each other on the server.
			Vehicle vehicle = Vehicle.Cast(subject);
			if (vehicle && gap <= m_Settings.m_fGravityStartDistance)
				vehicle.LLG_FieldNear(FIELD_FOLLOW_MS);
			ApplyLift(subject, character, physics, gap, speed, step, shove, bones);
			// At wide authored angles the shove itself can point back into the wall.
			if (!character)
				state.StillClosing = touching && vector.Dot(physics.GetVelocity(), m_Sample.Inward) < speed;
		}
	}

	protected void ApplyLift(IEntity subject, ChimeraCharacter character, Physics physics,
		float gap, float speed, float dt, bool shove, LLG_RagdollBones bones)
	{
		RV_WallContactState state = m_Contacts.Get(subject);
		if (gap > m_Settings.m_fGravityStartDistance)
		{
			state.LiftPoints = null;
			return;
		}
		if (m_Sample.OriginDistance < 0) return;
		RandomGenerator random;
		if (!state.LiftPoints || shove)
		{
			// Entry and impact must survive a handoff without sharing an event counter.
			if (!character)
			{
				RplComponent replication = RplComponent.Cast(subject.FindComponent(RplComponent));
				if (replication && replication.Id().IsValid())
				{
					random = m_Random;
					random.SetSeed(string.Format("%1/%2/%3", m_sZoneId, replication.Id().AsString(), state.Rebounding).Hash());
				}
			}
			state.LiftDirection = RV_WallLift.RandomizeDirection(vector.Up, random);
		}
		if (!state.LiftPoints)
		{
			if (!character) state.ContactBottom = RV_WallLift.ContactBottom(subject);
			state.LiftPoints = RV_WallLift.CreatePoints(subject, physics, character, state.ContactBottom);
		}
		m_Field.TargetClearance = m_Settings.m_fLiftHeight;
		if (state.IsVehicle) m_Field.TargetClearance = m_Settings.m_fVehicleLiftHeight;
		// Apply contact velocity before gravity so the field samples that velocity
		// and its counterforce remains available for this native physics step.
		if (shove) ApplyShove(subject, character, physics, gap, speed, state.ContactBottom, bones, random);
		vector velocity = physics.GetVelocity();
		vector ragdollBottom;
		if (bones) bones.Measure(velocity, ragdollBottom);
		// Nothing slows a floating body, and the engine ends a ragdoll only once its
		// bones are slow. Inside liftoff a moving wall slows the living against itself
		// in place of the drift, and their bones are judged against it.
		vector carrier = m_Sample.Inward * speed;
		bool carried = bones && speed > 0 && gap < m_Field.LiftoffDistance
			&& character.GetCharacterController().GetLifeState() == ECharacterLifeState.ALIVE;
		if (carried) bones.Carry(carrier);
		vector transform[4];
		// The displayed entity pose can lag and make balanced lift act off-centre.
		physics.GetWorldTransform(transform);
		physics.SetActive(ActiveState.ACTIVE);
		bool multiplePoints = state.LiftPoints.Count() > 1;
		// Sample all point velocities before any point's impulse changes the body.
		foreach (RV_WallLiftPoint point : state.LiftPoints)
		{
			vector position = point.LocalPosition.Multiply4(transform);
			float pointGap = gap;
			if (multiplePoints) pointGap = PointDistance(position);
			vector bottom = point.LocalBottom.Multiply4(transform);
			if (bones) bottom = ragdollBottom;
			else if (!multiplePoints) bottom = RV_WallLift.Bottom(subject, state.ContactBottom);
			vector pointVelocity = velocity;
			if (!character) pointVelocity = physics.GetVelocityAt(bottom);
			float clearance = bottom[1] - RV_WallLift.SurfaceHeight(subject, bottom);
			float pointClosingSpeed = speed - vector.Dot(pointVelocity, m_Sample.Inward);
			point.Acceleration = m_Field.Acceleration(pointGap, clearance, pointVelocity[1], pointClosingSpeed, dt);
		}
		foreach (RV_WallLiftPoint forcePoint : state.LiftPoints)
		{
			float correction = m_Field.Gravity + forcePoint.Acceleration;
			vector forcePosition = forcePoint.LocalPosition.Multiply4(transform);
			float forceGap = gap;
			if (multiplePoints) forceGap = PointDistance(forcePosition);
			vector acceleration = vector.Up * correction;
			if (carried) acceleration += (carrier - velocity) * Math.Min(RAGDOLL_DRAG, 1 / dt);
			else acceleration += m_Sample.Inward * m_Field.DriftAcceleration(forceGap);
			// Vary net upward lift, keeping native-gravity cancellation vertical.
			if (forcePoint.Acceleration > 0 && !bones)
				acceleration += (state.LiftDirection - vector.Up) * forcePoint.Acceleration;
			if (character)
			{
				state.Lifting = correction > m_Field.Gravity;
				// The ground supports a grounded character's weight, so only net lift
				// builds toward its release.
				bool grounded = !bones && !character.GetAnimationComponent().PhysicsIsFalling()
					&& !character.GetCharacterController().IsSwimming();
				if (grounded && state.Lifting) acceleration[1] = acceleration[1] - m_Field.Gravity;
				if (bones)
				{
					bones.AddVelocity(vector.Up * (correction * dt));
					acceleration[1] = acceleration[1] - correction;
				}
				ApplyVelocityDelta(physics, character, acceleration * dt, bones);
				if (state.Lifting && !bones) QueueCharacterRelease(character, state, grounded, dt);
			}
			else physics.ApplyImpulseAt(forcePosition, acceleration * (physics.GetMass() * forcePoint.Weight * dt));
		}
	}

	protected void QueueCharacterRelease(ChimeraCharacter character, RV_WallContactState state, bool grounded, float dt)
	{
		if (state.ReleasePending || character.GetAnimationComponent().PhysicsIsFalling()) return;
		state.ReleasePending = true;
		state.ReleaseVelocity = character.GetPhysics().GetVelocity();
		// Native gravity acts on the first airborne step before the field sees the character falling.
		if (grounded) state.ReleaseVelocity += vector.Up * (m_Field.Gravity * dt);
		GetGame().GetCallqueue().CallLater(ReleaseCharacter, 0, false, character, state);
	}

	protected void ReleaseCharacter(ChimeraCharacter character, RV_WallContactState state)
	{
		if (!state) return;
		state.ReleasePending = false;
		if (!Enabled() || !character || character.IsDeleted() || m_Contacts.Get(character) != state || !state.Lifting) return;
		CharacterControllerComponent controller = character.GetCharacterController();
		CharacterAnimationComponent animation = character.GetAnimationComponent();
		if (!controller || !animation || !character.GetPhysics() || controller.IsDead()
			|| CompartmentAccessComponent.GetVehicleIn(character) || animation.IsRagdollActive()) return;
		RplComponent replication = RplComponent.Cast(character.FindComponent(RplComponent));
		if ((replication && !replication.IsOwner()) || (!replication && Replication.IsClient())) return;
		RV_WallLift.ReleaseCharacter(character, state.ReleaseVelocity);
	}

	protected void ApplyShove(IEntity subject, ChimeraCharacter character, Physics physics, float gap, float speed,
		float contactBottom, LLG_RagdollBones bones, RandomGenerator random)
	{
		vector bottom = RV_WallLift.Bottom(subject, contactBottom);
		vector velocity = physics.GetVelocity();
		if (bones) bones.Measure(velocity, bottom);
		float clearance = bottom[1] - RV_WallLift.SurfaceHeight(subject, bottom);
		float forward, vertical;
		if (!RV_WallShove.Calculate(m_Field, gap, clearance, speed, m_Settings.m_fLiftHeight,
			m_Settings.m_fShoveGroundSeconds, forward, vertical)) return;
		vector delta = m_Sample.Inward * (forward - vector.Dot(velocity, m_Sample.Inward)) + vector.Up * (vertical - velocity[1]);
		if (!bones) delta = RV_WallShove.RandomizeDirection(delta,
			m_Settings.m_fShoveHorizontalRandomness, m_Settings.m_fShoveVerticalRandomness, random);
		if (character && speed > 0)
		{
			SCR_CharacterDamageManagerComponent injuries = SCR_CharacterDamageManagerComponent.Cast(character.FindComponent(SCR_CharacterDamageManagerComponent));
			if (injuries && !injuries.IsDestroyed()) injuries.RV_OnWallShove();
		}
		ApplyVelocityDelta(physics, character, delta, bones);
	}

	protected void ApplyVelocityDelta(Physics physics, ChimeraCharacter character, vector delta, LLG_RagdollBones bones)
	{
		physics.SetActive(ActiveState.ACTIVE);
		if (bones) bones.AddVelocity(delta);
		else if (character)
		{
			physics.SetVelocity(physics.GetVelocity() + delta);
			RV_WallContactState state = m_Contacts.Get(character);
			if (state.ReleasePending) state.ReleaseVelocity += delta;
		}
		else physics.ApplyImpulse(delta * physics.GetMass());
	}

	protected void ApplyVehicleImpact(IEntity subject, Physics physics)
	{
		if (!Replication.IsServer()) return;
		SCR_VehicleDamageManagerComponent damage = SCR_VehicleDamageManagerComponent.Cast(subject.FindComponent(SCR_VehicleDamageManagerComponent));
		if (!damage || damage.IsDestroyed() || !damage.IsDamageHandlingEnabled()) return;
		// The soft face carries the vehicle with it. Only the vehicle's own
		// speed into the face counts as speed lost in a crash.
		vector before = physics.GetVelocity();
		float approachSpeed = -vector.Dot(before, m_Sample.Inward);
		if (approachSpeed <= 0) return;
		vector minimum, maximum, transform[4];
		subject.GetBounds(minimum, maximum);
		physics.GetWorldTransform(transform);
		vector normal = m_Sample.Inward.InvMultiply3(transform);
		vector point = (minimum + maximum) * 0.5;
		for (int axis = 0; axis < 3; axis++)
		{
			if (normal[axis] > 0.001) point[axis] = minimum[axis];
			else if (normal[axis] < -0.001) point[axis] = maximum[axis];
		}
		float momentum = physics.GetMass() * approachSpeed;
		SCR_CollisionDamageContainer collision = new SCR_CollisionDamageContainer(subject, m_Owner,
			momentum, before, before + m_Sample.Inward * approachSpeed, vector.Zero, vector.Zero, point, m_Sample.Inward);
		collision.m_fTotalMomentumOwner = momentum;
		collision.m_fTotalMomentumOther = 0;
		collision.m_fDamageShare = 1;
		damage.ProcessCollision(collision);
	}

	void Release()
	{
		if (GetGame())
		{
			GetGame().OnWorldSimulatePhysicsInvoker().Remove(StepRigidBodies);
			GetGame().GetCallqueue().Remove(ReleaseCharacter);
			GetGame().GetCallqueue().Remove(RefreshRoster);
		}
		m_Roster.GetOnChanged().Remove(OnRosterChanged);
		m_Roster.Unbind();
		m_Nearby.Clear();
		m_RosterWallSpeed = 0;
		m_Contacts.Clear();
		m_Subjects.Clear();
		m_Generation = null;
		m_Field = null;
		m_OuterLoop = null;
		m_DeathRule = null;
		m_Motion = null;
		m_sZoneId = "";
		m_Settings = null;
		m_Owner = null;
		m_bEnabled = false;
	}
}
