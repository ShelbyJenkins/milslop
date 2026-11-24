// Fixture-only client-current experiment. Native streaming and physics stay enabled.
class NS_PerformanceLayout
{
	static const int GROUP_COUNT = 3;
	static const int GROUP_BODIES = 333;
	static const int CLIENT_CURRENT_BODIES = 111;
	static const float OUTER_RADIUS = 600;
	static const float TRANSITION_MARGIN = 35;

	protected static int s_iRadius = 200;
	protected static int s_iObservedGroup = 1;
	protected static vector s_vObserverCenter = "2700 0 10300";

	static void Configure()
	{
		NS_PerformanceNativeProxy.Configure();
		NS_PerformancePopulation.Configure();
		s_iRadius = NS_TestSettings.Get().m_iPerfLayoutRadius;
		s_iObservedGroup = 1;
		if (s_iRadius == 100)
			s_iObservedGroup = 0;
		else if (s_iRadius == 500)
			s_iObservedGroup = 2;
		s_vObserverCenter = Center(s_iObservedGroup);
	}

	static int Radius() { return s_iRadius; }
	static int ObservedGroup() { return s_iObservedGroup; }

	static int GroupRadius(int group)
	{
		if (group == 0)
			return 100;
		if (group == 2)
			return 500;
		return 200;
	}

	// Equilateral triangle: every pair of centres is 2,000 m apart.
	// Placement is rejected at startup if any body has less than 3 m water.
	static vector Center(int group)
	{
		if (group == 0)
			return "700 0 10300";
		if (group == 2)
			return "1700 0 8567.9492";
		return "2700 0 10300";
	}

	static vector ObserverCenter()
	{
		if (NS_PerformancePopulation.Enabled())
			return NS_PerformancePopulation.ObserverCenter();
		return s_vObserverCenter;
	}
	static int Group(int index) { return index / GROUP_BODIES; }
	static float Tilt(IEntity entity) { return Math.Acos(Math.Clamp(entity.GetWorldTransformAxis(1)[1], -1, 1)) * Math.RAD2DEG; }
	static bool IsInner(int index) { return index % GROUP_BODIES < CLIENT_CURRENT_BODIES; }
	static int ProbeIndex() { return ObservedGroup() * GROUP_BODIES; }

	static vector Position(int index, int count)
	{
		if (NS_PerformancePopulation.Enabled())
			return NS_PerformancePopulation.Position(index);
		int group = Group(index);
		int ordinal = index % GROUP_BODIES;
		int radiusLimit = GroupRadius(group);
		float radius;
		float angle;
		if (ordinal < CLIENT_CURRENT_BODIES)
		{
			float innerFraction = (ordinal + 0.5) / CLIENT_CURRENT_BODIES;
			radius = (radiusLimit - TRANSITION_MARGIN) * Math.Sqrt(innerFraction);
			angle = ordinal * 2.399963229728653;
		}
		else
		{
			ordinal -= CLIENT_CURRENT_BODIES;
			float outerFraction = (ordinal + 0.5) / (GROUP_BODIES - CLIENT_CURRENT_BODIES);
			float innerRadius = radiusLimit + TRANSITION_MARGIN;
			radius = Math.Sqrt(innerRadius * innerRadius + outerFraction * (OUTER_RADIUS * OUTER_RADIUS - innerRadius * innerRadius));
			angle = ordinal * 2.399963229728653 + 0.71;
		}
		return Center(group) + Vector(radius * Math.Cos(angle), 0, radius * Math.Sin(angle));
	}

	static float DistanceSq(vector position)
	{
		vector delta = position - ObserverCenter();
		return delta[0] * delta[0] + delta[2] * delta[2];
	}
}

[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Registers benchmark bodies, contacts, and actual current impulse recipients")]
class NS_PerformanceFloaterComponentClass : ScriptComponentClass {}

class NS_PerformanceFloaterComponent : ScriptComponent
{
	static ref array<NS_PerformanceFloaterComponent> s_Floaters = {};
	static int s_BuoyContacts;
	static int s_ClientCurrentRadius;
	[RplProp()]
	protected int m_iFixtureIndex = -1;
	int m_iMeasuredPushes;
	bool m_bMeasuredImpulseResponse;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		s_Floaters.Insert(this);
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.CONTACT);
	}

	override void EOnInit(IEntity owner)
	{
		Physics body = owner.GetPhysics();
		if (body)
		{
			body.SetInteractionLayer(10535680);
			body.SetGeomInteractionLayer(0, 10535680);
		}
	}

	override void OnDelete(IEntity owner)
	{
		s_Floaters.RemoveItem(this);
		super.OnDelete(owner);
	}

	void SetFixtureIndex(int index)
	{
		m_iFixtureIndex = index;
		Replication.BumpMe();
	}

	int GetFixtureIndex() { return m_iFixtureIndex; }

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (other && other.FindComponent(NS_PerformanceFloaterComponent))
			s_BuoyContacts++;
	}

	static IEntity FindFloater(int index)
	{
		foreach (NS_PerformanceFloaterComponent floater : s_Floaters)
		{
			if (floater && floater.GetFixtureIndex() == index)
				return floater.GetOwner();
		}
		return null;
	}
}

// Only this fixture permits current impulses on non-owning buoy proxies.
// Server authority, native physics, and network interpolation are unchanged.
modded class NS_PerformanceCurrentComponent
{
	override bool CanSimulate(NS_CurrentTarget target)
	{
		if (super.CanSimulate(target))
			return true;
		int radius = NS_PerformanceFloaterComponent.s_ClientCurrentRadius;
		if (!Replication.IsClient() || radius <= 0 || !target.Rpl || !target.Rpl.IsProxy())
			return false;
		NS_PerformanceFloaterComponent floater = NS_PerformanceFloaterComponent.Cast(target.Entity.FindComponent(NS_PerformanceFloaterComponent));
		if (!floater || floater.GetFixtureIndex() < 0 || NS_PerformanceLayout.Group(floater.GetFixtureIndex()) != NS_PerformanceLayout.ObservedGroup())
			return false;
		return NS_PerformanceLayout.DistanceSq(target.Entity.GetOrigin()) <= radius * radius;
	}

	override protected void ServiceTarget(NS_CurrentTarget target, Physics body, vector direction, float speed, float maximumElapsed)
	{
		NS_PerformanceFloaterComponent floater;
		bool checkResponse;
		float velocityBefore;
		if (Replication.IsClient() && NS_PerformanceFloaterComponent.s_ClientCurrentRadius > 0)
		{
			floater = NS_PerformanceFloaterComponent.Cast(target.Entity.FindComponent(NS_PerformanceFloaterComponent));
			if (floater && floater.m_iMeasuredPushes == 0 && floater.GetFixtureIndex() >= 0
				&& NS_PerformanceLayout.IsInner(floater.GetFixtureIndex())
				&& NS_PerformanceLayout.Group(floater.GetFixtureIndex()) == NS_PerformanceLayout.ObservedGroup())
			{
				checkResponse = true;
				velocityBefore = vector.Dot(body.GetVelocity(), direction);
			}
		}
		int before = m_iAppliedImpulseCount;
		super.ServiceTarget(target, body, direction, speed, maximumElapsed);
		if (m_iAppliedImpulseCount == before)
			return;
		if (!floater)
			floater = NS_PerformanceFloaterComponent.Cast(target.Entity.FindComponent(NS_PerformanceFloaterComponent));
		if (floater)
		{
			floater.m_iMeasuredPushes += m_iAppliedImpulseCount - before;
			// Verify the first measured push changes velocity on each client
			// proxy. An API-call counter alone does not prove local response.
			if (checkResponse && vector.Dot(body.GetVelocity(), direction) - velocityBefore > 0.000001)
				floater.m_bMeasuredImpulseResponse = true;
		}
	}
}

modded class NS_CurrentPerformanceComponent
{
	protected bool m_bRangeSweep;
	protected int m_iClientCurrentRadius;
	protected float m_fRangeAuditAge;
	protected bool m_bRangeStartCaptured;
	protected bool m_bClientFloaterAudited;
	protected float m_fRangeMaxTilt;
	protected float m_fRangeMaxAngular;
	protected ref array<vector> m_aRangeStartPosition = {};
	protected ref array<bool> m_aRangeStartValid = {};

	override void OnPostInit(IEntity owner)
	{
		NS_PerformanceLayout.Configure();
		NS_TestSettings settings = NS_TestSettings.Get();
		m_bRangeSweep = settings.IsPerformance() && settings.m_bPerfRange;
		if (settings.IsPerformance())
			m_iClientCurrentRadius = Math.Max(0, settings.m_iPerfClientCurrentRadius);
		m_aRangeStartPosition.Resize(BODY_COUNT);
		m_aRangeStartValid.Resize(BODY_COUNT);
		NS_PerformanceFloaterComponent.s_ClientCurrentRadius = 0;
		super.OnPostInit(owner);
	}

	override void OnDelete(IEntity owner)
	{
		NS_PerformanceFloaterComponent.s_ClientCurrentRadius = 0;
		super.OnDelete(owner);
	}

	override protected int PhaseCount()
	{
		if (m_bRangeSweep)
			return 6;
		return super.PhaseCount();
	}

	override protected bool PhaseHasCurrent(int phase)
	{
		if (m_bRangeSweep)
			return phase > 0 && phase < 5;
		return super.PhaseHasCurrent(phase);
	}

	override protected void OnPhaseReplicated()
	{
		super.OnPhaseReplicated();
		if (m_iLocalPhase < 0)
			NS_PerformanceFloaterComponent.s_ClientCurrentRadius = 0;
	}

	override protected void Fail(string reason)
	{
		NS_PerformanceFloaterComponent.s_ClientCurrentRadius = 0;
		super.Fail(reason);
	}

	protected int ClientCurrentRadiusForPhase(int phase)
	{
		if (!PhaseHasCurrent(phase))
			return 0;
		if (m_bRangeSweep)
		{
			if (phase == 2 || phase == 3)
				return NS_PerformanceLayout.Radius();
			return 0;
		}
		return m_iClientCurrentRadius;
	}

	override protected void ClearSamples()
	{
		super.ClearSamples();
		m_bRangeStartCaptured = false;
		m_fRangeAuditAge = 0;
		m_fRangeMaxTilt = 0;
		m_fRangeMaxAngular = 0;
		for (int index = 0; index < BODY_COUNT; index++)
			m_aRangeStartValid[index] = false;
		NS_PerformanceFloaterComponent.s_BuoyContacts = 0;
		if (Replication.IsClient() && !m_bDone)
			NS_PerformanceFloaterComponent.s_ClientCurrentRadius = ClientCurrentRadiusForPhase(m_iLocalPhase);
	}

	// Check throughout the sample. Remote groups must actually stream out;
	// the explicit native-proxy experiment also verifies its selected body mode.
	protected void AuditRangePopulation()
	{
		int counts[3];
		int near;
		int far;
		bool client = Replication.IsClient();
		int phase = m_iPhase;
		if (client)
			phase = m_iLocalPhase;
		int expectedState = NS_PerformanceNativeProxy.ExpectedState(client, phase);
		foreach (NS_PerformanceFloaterComponent floater : NS_PerformanceFloaterComponent.s_Floaters)
		{
			IEntity entity = floater.GetOwner();
			int index = floater.GetFixtureIndex();
			if (!entity || index < 0 || index >= BODY_COUNT)
			{
				Fail("unindexed_streamed_buoy");
				return;
			}
			int group = NS_PerformanceLayout.Group(index);
			counts[group] = counts[group] + 1;
			Physics body = entity.GetPhysics();
			RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
			if (!body || body.GetSimulationState() != expectedState || !rpl || rpl.IsOwner() == client)
			{
				Fail("unexpected_physics_state_or_authority");
				return;
			}
			if (NS_PerformanceNativeProxy.Enabled())
			{
				NwkPhysicsMovementComponent movement = NwkPhysicsMovementComponent.Cast(entity.FindComponent(NwkPhysicsMovementComponent));
				float height = entity.GetOrigin()[1] - entity.GetWorld().GetOceanBaseHeight();
				if (!movement || (client && !movement.IsInterpolationEnabled()) || body.GetNumGeoms() != 1 || Math.AbsFloat(body.GetMass() - 80) > 0.01 || Math.AbsFloat(height) > 0.55)
				{
					Print(string.Format("NS_SCENE_PERF event=sphere_invalid client=%1 phase=%2 index=%3 height=%4 mass=%5 geoms=%6", client, phase, index, height, body.GetMass(), body.GetNumGeoms()), LogLevel.ERROR);
					Fail("sphere_height_mass_collision_or_interpolation_invalid");
					return;
				}
			}
			if (group == NS_PerformanceLayout.ObservedGroup())
			{
				bool within = NS_PerformanceLayout.DistanceSq(entity.GetOrigin()) <= NS_PerformanceLayout.Radius() * NS_PerformanceLayout.Radius();
				if (within != NS_PerformanceLayout.IsInner(index))
				{
					Fail("buoy_crossed_current_boundary");
					return;
				}
				if (within)
					near++;
				else
					far++;
			}
			float tilt = NS_PerformanceLayout.Tilt(entity);
			if (body.GetAngularVelocity().Length() > 1)
				Print(string.Format("NS_SCENE_PERF event=rotation_invalid client=%1 phase=%2 age=%3 index=%4 tilt=%5 angular=%6 position=%7", client, m_iLocalPhase, m_fLocalPhaseAge, index, tilt, body.GetAngularVelocity(), entity.GetOrigin()), LogLevel.ERROR);
			m_fRangeMaxTilt = Math.Max(m_fRangeMaxTilt, tilt);
			m_fRangeMaxAngular = Math.Max(m_fRangeMaxAngular, body.GetAngularVelocity().Length());
		}
		for (int groupIndex = 0; groupIndex < 3; groupIndex++)
		{
			int expected = 333;
			if (client && groupIndex != NS_PerformanceLayout.ObservedGroup())
				expected = 0;
			if (counts[groupIndex] != expected)
			{
				Print(string.Format("NS_SCENE_PERF event=streaming_mismatch client=%1 group=%2 wanted=%3 actual=%4", client, groupIndex, expected, counts[groupIndex]), LogLevel.ERROR);
				Fail("native_streaming_population_mismatch");
				return;
			}
		}
		if (near != 111 || far != 222)
			Fail("local_current_cohort_mismatch");
		if (client && !m_bClientFloaterAudited)
		{
			AuditFloater(NS_PerformanceFloaterComponent.FindFloater(NS_PerformanceLayout.ProbeIndex()));
			m_bClientFloaterAudited = true;
		}
		// Spin gate only: under current the ballasted sphere leans up to about 27 degrees.
		if (m_fRangeMaxAngular > 1)
			Fail("floater_rotation_unstable");
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		int phase = m_iPhase;
		float age = m_fPhaseAge;
		if (Replication.IsClient())
		{
			phase = m_iLocalPhase;
			age = m_fLocalPhaseAge;
		}
		if (!m_bDone && phase >= 0 && phase < PhaseCount() && age >= WarmupSeconds() && age < PhaseSeconds())
		{
			if (!m_bRangeStartCaptured)
			{
				foreach (NS_PerformanceFloaterComponent floater : NS_PerformanceFloaterComponent.s_Floaters)
				{
					int index = floater.GetFixtureIndex();
					if (index < 0 || index >= BODY_COUNT || !floater.GetOwner())
						continue;
					m_aRangeStartPosition[index] = floater.GetOwner().GetOrigin();
					m_aRangeStartValid[index] = true;
					floater.m_iMeasuredPushes = 0;
					floater.m_bMeasuredImpulseResponse = false;
				}
				NS_PerformanceFloaterComponent.s_BuoyContacts = 0;
				m_bRangeStartCaptured = true;
				AuditRangePopulation();
			}
			m_fRangeAuditAge += timeSlice;
			if (m_fRangeAuditAge >= 0.5)
			{
				m_fRangeAuditAge = 0;
				AuditRangePopulation();
			}
		}
		super.EOnFrame(owner, timeSlice);
	}

	protected void WriteRangeSnapshot(int phase)
	{
		FileIO.MakeDirectory("$profile:NobodysSea");
		FileIO.MakeDirectory("$profile:NobodysSea/CurrentRange");
		FileHandle csv = FileIO.OpenFile(string.Format("$profile:NobodysSea/CurrentRange/phase_%1.csv", phase), FileMode.WRITE);
		if (!csv)
		{
			Fail("range_snapshot_unavailable");
			return;
		}
		csv.WriteLine("index,group,x,y,z,start_x,start_y,start_z,within,simulation,active,interpolation,geoms,current_pushes,tilt_deg,angular_rps,impulse_response");
		int present;
		int near;
		int far;
		int remote;
		int simulated;
		int collisionOnly;
		int badGeometry;
		int unexpectedState;
		int untracked;
		int impulses;
		int nearTouched;
		int farTouched;
		int remoteTouched;
		int responsive;
		float nearDX;
		float farDX;
		float remoteDX;
		bool client = Replication.IsClient();
		foreach (NS_PerformanceFloaterComponent floater : NS_PerformanceFloaterComponent.s_Floaters)
		{
			IEntity entity = floater.GetOwner();
			int index = floater.GetFixtureIndex();
			if (!entity || index < 0 || index >= BODY_COUNT)
				continue;
			Physics body = entity.GetPhysics();
			NwkPhysicsMovementComponent movement = NwkPhysicsMovementComponent.Cast(entity.FindComponent(NwkPhysicsMovementComponent));
			if (!body || !movement)
				continue;
			present++;
			int group = NS_PerformanceLayout.Group(index);
			vector position = entity.GetOrigin();
			vector start = m_aRangeStartPosition[index];
			bool within = NS_PerformanceLayout.DistanceSq(position) <= NS_PerformanceLayout.Radius() * NS_PerformanceLayout.Radius();
			if (!m_aRangeStartValid[index])
				untracked++;
			int pushes = floater.m_iMeasuredPushes;
			impulses += pushes;
			if (floater.m_bMeasuredImpulseResponse)
				responsive++;
			if (group != NS_PerformanceLayout.ObservedGroup())
			{
				remote++;
				remoteDX += position[0] - start[0];
				if (pushes > 0)
					remoteTouched++;
			}
			else if (within)
			{
				near++;
				nearDX += position[0] - start[0];
				if (pushes > 0)
					nearTouched++;
			}
			else
			{
				far++;
				farDX += position[0] - start[0];
				if (pushes > 0)
					farTouched++;
			}
			int state = body.GetSimulationState();
			if (state == SimulationState.SIMULATION)
				simulated++;
			if (state == SimulationState.COLLISION)
				collisionOnly++;
			if (state != NS_PerformanceNativeProxy.ExpectedState(client, phase))
				unexpectedState++;
			if (body.GetNumGeoms() != 1)
				badGeometry++;
			float tilt = NS_PerformanceLayout.Tilt(entity);
			csv.WriteLine(string.Format("%1,%2,%3,%4,%5,%6,%7,%8", index, group, position[0], position[1], position[2], start[0], start[1], start[2]) + string.Format(",%1,%2,%3,%4,%5,%6,%7,%8", within, state, body.IsActive(), movement.IsInterpolationEnabled(), body.GetNumGeoms(), pushes, tilt, body.GetAngularVelocity().Length()) + string.Format(",%1", floater.m_bMeasuredImpulseResponse));
		}
		csv.Close();
		if (near > 0)
			nearDX /= near;
		if (far > 0)
			farDX /= far;
		if (remote > 0)
			remoteDX /= remote;
		int clientImpulses;
		int clientNearTouched;
		int clientFarTouched;
		if (client)
		{
			clientImpulses = impulses;
			clientNearTouched = nearTouched;
			clientFarTouched = farTouched;
		}
		Print(string.Format("NS_SCENE_PERF event=range_state phase=%1 client=%2 radius=%3 present=%4 near=%5 far=%6 remote=%7 simulated=%8", phase, client, ClientCurrentRadiusForPhase(phase), present, near, far, remote, simulated) + string.Format(" client_impulses=%1 client_near_touched=%2 client_far_touched=%3 client_responsive=%4 collision_only=%5", clientImpulses, clientNearTouched, clientFarTouched, responsive, collisionOnly), LogLevel.NORMAL);
		Print(string.Format("NS_SCENE_PERF event=range_motion phase=%1 client=%2 near_dx=%3 far_dx=%4 remote_dx=%5 contacts=%6 bad_geometry=%7 unexpected_state=%8", phase, client, nearDX, farDX, remoteDX, NS_PerformanceFloaterComponent.s_BuoyContacts, badGeometry, unexpectedState) + string.Format(" untracked=%1 max_tilt_deg=%2 max_angular_rps=%3", untracked, m_fRangeMaxTilt, m_fRangeMaxAngular), LogLevel.NORMAL);
		int expectedPresent = 999;
		int expectedRemote = 666;
		if (client)
		{
			expectedPresent = 333;
			expectedRemote = 0;
		}
		if (present != expectedPresent || near != 111 || far != 222 || remote != expectedRemote || badGeometry || unexpectedState || untracked || NS_PerformanceFloaterComponent.s_BuoyContacts)
			Fail("range_fixture_or_streaming_mismatch");
		if (client)
		{
			bool localCurrent = ClientCurrentRadiusForPhase(phase) > 0;
			if ((localCurrent && (nearTouched != 111 || impulses <= 0 || responsive != 111)) || (!localCurrent && (impulses != 0 || responsive != 0)) || farTouched || remoteTouched)
				Fail("client_current_recipient_mismatch");
		}
		else if (PhaseHasCurrent(phase) && (nearTouched != 111 || farTouched != 222 || remoteTouched != 666))
			Fail("server_current_did_not_reach_all_groups");
		if (!m_bQuick && PhaseHasCurrent(phase) && (nearDX < 1 || farDX < 1 || (!client && remoteDX < 1)))
			Fail("server_or_replicated_movement_did_not_continue");
	}

	override protected void SummarizeServerPhase()
	{
		WriteRangeSnapshot(m_iPhase);
		super.SummarizeServerPhase();
	}

	override protected void SummarizeClientPhase()
	{
		if (m_iLocalPhase >= 0)
			WriteRangeSnapshot(m_iLocalPhase);
		super.SummarizeClientPhase();
	}
}
