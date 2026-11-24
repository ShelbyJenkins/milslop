// Test-only population and streaming probes. All 999 authorities keep running.
class NS_PerformancePopulation
{
	protected static bool s_bEnabled;
	protected static bool s_bSweep;
	protected static bool s_bStreaming;
	protected static int s_iPopulation = 333;
	protected static int s_iPhase = -1;
	protected static int s_iStep = 100;
	protected static int s_iStart = 2200;

	static void Configure()
	{
		NS_TestSettings settings = NS_TestSettings.Get();
		s_bSweep = settings.IsPerformance() && settings.m_bPerfPopulation;
		s_bStreaming = settings.IsPerformance() && settings.m_bPerfStreaming;
		s_iPopulation = Math.ClampInt(settings.m_iPerfClientPopulation, 0, 999);
		s_bEnabled = settings.IsPerformance() && (s_bSweep || s_bStreaming || settings.m_iPerfClientPopulation >= 0);
		s_iStep = Math.Max(1, settings.m_iPerfStreamingStep);
		s_iStart = Math.Max(s_iStep, settings.m_iPerfStreamingStart);
		s_iPhase = -1;
	}
	static bool Enabled() { return s_bEnabled; }
	static bool Sweep() { return s_bSweep; }
	static bool Streaming() { return s_bStreaming; }
	static void SetPhase(int phase) { s_iPhase = phase; }
	static int HalfSteps() { return s_iStart / s_iStep; }
	static int StreamingPhaseCount() { return 2 * HalfSteps() + 1; }
	static int Population(int phase)
	{
		if (s_bStreaming)
			return 333;
		if (!s_bSweep)
			return s_iPopulation;
		if (phase < 2 || phase >= 10)
			return 0;
		if (phase < 4 || phase >= 8)
			return 111;
		return 333;
	}
	static bool SweepCurrent(int phase)
	{
		return phase == 1 || phase == 3 || phase == 5 || phase == 6 || phase == 8 || phase == 10;
	}
	static float Offset(int phase)
	{
		if (!s_bStreaming)
			return 0;
		if (phase < 0)
			return s_iStart;
		return Math.AbsInt(HalfSteps() - phase) * s_iStep;
	}
	static vector ObserverCenter()
	{
		return NS_PerformanceLayout.Center(2) + Vector(0, 0, -Offset(s_iPhase));
	}
	static vector Position(int index)
	{
		int count = Population(s_iPhase);
		int group = 2;
		int ordinal = index;
		int denominator = 333;
		if (index < count)
		{
			// The 111 bodies occupy every third point of the same 333-point disk.
			if (count == 111)
				ordinal = index * 3 + 1;
		}
		else
		{
			int remote = index - count;
			group = remote % 2;
			ordinal = remote / 2;
			denominator = (999 - count + 1 - group) / 2;
		}
		float radius = 600 * Math.Sqrt((ordinal + 0.5) / denominator);
		float angle = ordinal * 2.399963229728653;
		return NS_PerformanceLayout.Center(group) + Vector(radius * Math.Cos(angle), 0, radius * Math.Sin(angle));
	}
}

[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Measures streamed populations and native distance boundaries with 999 authoritative spheres")]
class NS_CurrentPopulationPerformanceComponentClass : NS_CurrentPerformanceComponentClass {}

class NS_CurrentPopulationPerformanceComponent : NS_CurrentPerformanceComponent
{
	protected bool m_bMoveObserver;
	protected int m_iMinimumPresent = 999;
	protected int m_iMaximumPresent;

	override protected int PhaseCount()
	{
		if (NS_PerformancePopulation.Streaming())
			return NS_PerformancePopulation.StreamingPhaseCount();
		if (NS_PerformancePopulation.Sweep())
			return 12;
		return super.PhaseCount();
	}
	override protected bool PhaseHasCurrent(int phase)
	{
		if (NS_PerformancePopulation.Streaming())
			return true;
		if (NS_PerformancePopulation.Sweep())
			return NS_PerformancePopulation.SweepCurrent(phase);
		return super.PhaseHasCurrent(phase);
	}
	override protected float WarmupSeconds()
	{
		if (NS_PerformancePopulation.Streaming())
			return 3;
		return super.WarmupSeconds();
	}
	override protected float SampleSeconds()
	{
		if (NS_PerformancePopulation.Streaming())
			return 2;
		if (m_bQuick)
			return 4;
		return 15;
	}
	override protected void BeginPhase(int phase)
	{
		NS_PerformancePopulation.SetPhase(phase);
		if (!NS_PerformancePopulation.Streaming())
		{
			for (int index = 0; index < BODY_COUNT; index++)
				m_aInitialTransforms[index * 4 + 3] = NS_PerformancePopulation.Position(index);
			super.BeginPhase(phase);
			return;
		}
		// Move only the observer. The server bodies continue their native motion.
		if (!m_Sea.SetIndependentCurrent(0.8, 0))
		{
			Fail("streaming_current_rejected");
			return;
		}
		m_iPhase = phase;
		m_fPhaseAge = 0;
		m_iImpulsesAtStart = m_Current.GetAppliedImpulseCount();
		ClearSamples();
		MoveObserver();
		m_iNetworkPhase = phase;
		m_iNetworkRevision++;
		Replication.BumpMe();
		Print(string.Format("NS_SCENE_PERF event=phase_start phase=%1 offset_m=%2 warmup_s=%3 sample_s=%4", phase, NS_PerformancePopulation.Offset(phase), WarmupSeconds(), SampleSeconds()), LogLevel.DEBUG);
	}
	override protected void OnPhaseReplicated()
	{
		super.OnPhaseReplicated();
		NS_PerformancePopulation.SetPhase(m_iLocalPhase);
		if (NS_PerformancePopulation.Streaming() && m_iLocalPhase >= 0)
			m_bMoveObserver = true;
	}
	protected void MoveObserver()
	{
		SetupPlayerStand(GetOwner());
		PlayerManager manager = GetGame().GetPlayerManager();
		if (!manager)
			return;
		array<int> players = {};
		manager.GetPlayers(players);
		foreach (int playerID : players)
		{
			IEntity player = manager.GetPlayerControlledEntity(playerID);
			if (!player)
				continue;
			vector previous = player.GetOrigin();
			player.SetOrigin(NS_PerformancePopulation.ObserverCenter() + Vector(0, 32, 0));
			if (player.GetPhysics())
				player.GetPhysics().SetVelocity(vector.Zero);
			RplComponent rpl = RplComponent.Cast(player.FindComponent(RplComponent));
			if (rpl)
				rpl.ForceNodeMovement(previous);
		}
		if (m_Camera.Exists())
			m_Camera.Aim(NS_PerformancePopulation.ObserverCenter() + Vector(0, 80, 0), NS_PerformancePopulation.ObserverCenter() + Vector(0, 0, 400), 50);
	}
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bMoveObserver && m_Camera.Exists())
		{
			MoveObserver();
			m_bMoveObserver = false;
		}
		super.EOnFrame(owner, timeSlice);
	}
	override protected void ClearSamples()
	{
		super.ClearSamples();
		m_iMinimumPresent = 999;
		m_iMaximumPresent = 0;
	}
	override protected void AuditRangePopulation()
	{
		bool client = Replication.IsClient();
		int phase = m_iPhase;
		if (client)
			phase = m_iLocalPhase;
		int expected = BODY_COUNT;
		if (client)
			expected = NS_PerformancePopulation.Population(phase);
		int present;
		foreach (NS_PerformanceFloaterComponent floater : NS_PerformanceFloaterComponent.s_Floaters)
		{
			IEntity entity = floater.GetOwner();
			int index = floater.GetFixtureIndex();
			if (!entity || index < 0 || index >= BODY_COUNT)
			{
				Fail("population_unindexed_body");
				return;
			}
			present++;
			Physics body = entity.GetPhysics();
			RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
			NwkPhysicsMovementComponent movement = NwkPhysicsMovementComponent.Cast(entity.FindComponent(NwkPhysicsMovementComponent));
			if (!body || !rpl || rpl.IsOwner() == client || body.GetSimulationState() != NS_PerformanceNativeProxy.ExpectedState(client, phase)
				|| !movement || (client && !movement.IsInterpolationEnabled()) || body.GetNumGeoms() != 1 || Math.AbsFloat(body.GetMass() - 80) > 0.01)
			{
				Fail("population_physics_geometry_authority_invalid");
				return;
			}
			if (client && index >= expected)
			{
				Fail("population_remote_body_streamed");
				return;
			}
			float tilt = NS_PerformanceLayout.Tilt(entity);
			m_fRangeMaxTilt = Math.Max(m_fRangeMaxTilt, tilt);
			m_fRangeMaxAngular = Math.Max(m_fRangeMaxAngular, body.GetAngularVelocity().Length());
			float height = entity.GetOrigin()[1] - entity.GetWorld().GetOceanBaseHeight();
			if (Math.AbsFloat(height) > 0.55 || tilt > 20 || body.GetAngularVelocity().Length() > 1)
			{
				Print(string.Format("NS_SCENE_PERF event=sphere_unstable client=%1 phase=%2 index=%3 height=%4 tilt=%5 angular=%6", client, phase, index, height, tilt, body.GetAngularVelocity()), LogLevel.ERROR);
				Fail("population_sphere_unstable");
				return;
			}
		}
		m_iMinimumPresent = Math.Min(m_iMinimumPresent, present);
		m_iMaximumPresent = Math.Max(m_iMaximumPresent, present);
		if ((!NS_PerformancePopulation.Streaming() || !client) && present != expected)
		{
			Print(string.Format("NS_SCENE_PERF event=population_mismatch phase=%1 client=%2 expected=%3 actual=%4", phase, client, expected, present), LogLevel.ERROR);
			Fail("population_streaming_count_invalid");
		}
		if (NS_PerformancePopulation.Streaming())
		{
			array<int> players = {};
			GetGame().GetPlayerManager().GetPlayers(players);
			foreach (int playerID : players)
			{
				IEntity player = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerID);
				if (!player)
					continue;
				vector delta = player.GetOrigin() - NS_PerformancePopulation.ObserverCenter();
				if (delta[0] * delta[0] + delta[2] * delta[2] > 9)
					Fail("streaming_observer_did_not_move");
			}
		}
	}
	override protected void WriteRangeSnapshot(int phase)
	{
		FileIO.MakeDirectory("$profile:NobodysSea");
		FileIO.MakeDirectory("$profile:NobodysSea/CurrentPopulation");
		FileHandle csv = FileIO.OpenFile(string.Format("$profile:NobodysSea/CurrentPopulation/phase_%1.csv", phase), FileMode.WRITE);
		if (!csv)
		{
			Fail("population_snapshot_unavailable");
			return;
		}
		csv.WriteLine("index,x,y,z,start_x,start_y,start_z,distance,simulation,interpolation,current_pushes");
		bool client = Replication.IsClient();
		int present;
		int touched;
		int impulses;
		int untracked;
		float minTravel = 999999;
		float meanTravel;
		float nearest = 999999;
		float furthest;
		vector observer = NS_PerformancePopulation.ObserverCenter();
		foreach (NS_PerformanceFloaterComponent floater : NS_PerformanceFloaterComponent.s_Floaters)
		{
			IEntity entity = floater.GetOwner();
			int index = floater.GetFixtureIndex();
			if (!entity || index < 0 || index >= BODY_COUNT || !entity.GetPhysics())
				continue;
			present++;
			vector position = entity.GetOrigin();
			vector start = m_aRangeStartPosition[index];
			if (!m_aRangeStartValid[index])
				untracked++;
			float travel = position[0] - start[0];
			meanTravel += travel;
			minTravel = Math.Min(minTravel, travel);
			vector delta = position - observer;
			float distance = Math.Sqrt(delta[0] * delta[0] + delta[2] * delta[2]);
			nearest = Math.Min(nearest, distance);
			furthest = Math.Max(furthest, distance);
			impulses += floater.m_iMeasuredPushes;
			if (floater.m_iMeasuredPushes > 0)
				touched++;
			NwkPhysicsMovementComponent movement = NwkPhysicsMovementComponent.Cast(entity.FindComponent(NwkPhysicsMovementComponent));
			csv.WriteLine(string.Format("%1,%2,%3,%4,%5,%6,%7,%8", index, position[0], position[1], position[2], start[0], start[1], start[2], distance)
				+ string.Format(",%1,%2,%3", entity.GetPhysics().GetSimulationState(), movement.IsInterpolationEnabled(), floater.m_iMeasuredPushes));
		}
		csv.Close();
		if (present > 0)
			meanTravel /= present;
		else
		{
			minTravel = 0;
			nearest = 0;
		}
		Print(string.Format("NS_SCENE_PERF event=population_state phase=%1 client=%2 expected=%3 present=%4 min_present=%5 max_present=%6 offset_m=%7", phase, client, NS_PerformancePopulation.Population(phase), present, m_iMinimumPresent, m_iMaximumPresent, NS_PerformancePopulation.Offset(phase))
			+ string.Format(" touched=%1 impulses=%2 untracked=%3 contacts=%4", touched, impulses, untracked, NS_PerformanceFloaterComponent.s_BuoyContacts), LogLevel.NORMAL);
		Print(string.Format("NS_SCENE_PERF event=population_motion phase=%1 client=%2 min_dx=%3 mean_dx=%4 nearest_m=%5 furthest_m=%6 observer_x=%7 observer_z=%8", phase, client, minTravel, meanTravel, nearest, furthest, observer[0], observer[2])
			+ string.Format(" max_tilt_deg=%1 max_angular_rps=%2", m_fRangeMaxTilt, m_fRangeMaxAngular), LogLevel.NORMAL);
		if ((untracked && !NS_PerformancePopulation.Streaming()) || NS_PerformanceFloaterComponent.s_BuoyContacts || (client && impulses))
			Fail("population_motion_or_impulse_invalid");
		if (!client && PhaseHasCurrent(phase) && touched != BODY_COUNT)
			Fail("population_server_current_missed_bodies");
		if (!m_bQuick && PhaseHasCurrent(phase) && present > 0 && !untracked && minTravel < 0.1)
			Fail("population_replicated_motion_stopped");
	}
}
