[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Measures current off/on frame times with 999 ocean floaters in three groups, with 333 streamed to the client")]
class NS_CurrentPerformanceComponentClass : ScriptComponentClass
{
}

class NS_CurrentPerformanceComponent : ScriptComponent
{
	protected static const int BODY_COUNT = 999;
	protected static const int DISCOVERY_PER_FRAME = 64;

	[RplProp()]
	protected int m_iNetworkPhase = -1;
	[RplProp(onRplName: "OnPhaseReplicated")]
	protected int m_iNetworkRevision;

	protected ref array<IEntity> m_aEntities = {};
	protected ref array<BuoyancyComponent> m_aBuoyancy = {};
	protected ref array<vector> m_aInitialTransforms = {};
	protected ref array<float> m_aFrameMs = {};
	protected ref array<float> m_aSimulationMs = {};
	protected ref array<float> m_aRenderMs = {};
	protected ref array<float> m_aGpuMs = {};
	protected ref array<float> m_aFrameSliceMs = {};
	protected NS_SeaStateComponent m_Sea;
	protected NS_CurrentComponent m_Current;
	protected bool m_bBodiesReady;
	protected bool m_bQuick;
	protected bool m_bTune;
	protected bool m_bServerOnly;
	protected bool m_bPilotEnabled;
	protected bool m_bPilotRequested;
	protected bool m_bDone;
	protected int m_iDiscoveryIndex;
	protected float m_fReadyAge;
	protected float m_fPlayerReadyAge = -1;
	protected float m_fSettleSeconds = 20;
	protected float m_fPhaseAge;
	protected int m_iPhase = -1;
	protected int m_iImpulsesAtStart;

	protected ref NS_TrialCamera m_Camera = new NS_TrialCamera();
	protected int m_iLocalPhase = -1;
	protected float m_fLocalPhaseAge;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || !NS_TestSettings.Get().IsPerformance())
			return;
		NS_TestSettings settings = NS_TestSettings.Get();
		m_bQuick = settings.m_bPerfQuick;
		m_bTune = settings.m_bPerfTune;
		m_bServerOnly = settings.m_bPerfServerOnly;
		m_bPilotEnabled = settings.m_bPerfPilot;
		m_fSettleSeconds = Math.Clamp(settings.m_fPerfSettleSeconds, 20, 180);
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
		Print(string.Format("NS_SCENE_PERF event=world_ready client=%1 quick=%2 tune=%3 server_only=%4 bodies=%5", Replication.IsClient(), m_bQuick, m_bTune, m_bServerOnly, BODY_COUNT), LogLevel.DEBUG);
		if (Replication.IsClient() && m_iNetworkRevision > 0)
			OnPhaseReplicated();
	}

	override void OnDelete(IEntity owner)
	{
		if (Replication.IsClient())
			SummarizeClientPhase();
		m_Camera.Release();
		super.OnDelete(owner);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (Replication.IsClient())
		{
			EnsureCamera(owner);
			ObserveClientFrame(timeSlice);
			return;
		}
		if (m_bDone)
			return;
		if (!m_bBodiesReady)
		{
			DiscoverBodies(owner);
			return;
		}
		if (m_iPhase < 0)
		{
			WaitForReady(owner, timeSlice);
			return;
		}
		m_fPhaseAge += timeSlice;
		if (m_fPhaseAge >= WarmupSeconds() && m_fPhaseAge < PhaseSeconds())
			CollectFrame(timeSlice);
		if (m_fPhaseAge < PhaseSeconds())
			return;
		SummarizeServerPhase();
		if (m_iPhase + 1 < PhaseCount())
		{
			BeginPhase(m_iPhase + 1);
			return;
		}
		m_bDone = true;
		m_iNetworkPhase = PhaseCount();
		m_iNetworkRevision++;
		Replication.BumpMe();
		Print("NS_SCENE_PERF event=complete", LogLevel.NORMAL);
	}

	protected void DiscoverBodies(IEntity owner)
	{
		NS_TestPopulationComponent population;
		if (owner.GetParent())
			population = NS_TestPopulationComponent.Cast(owner.GetParent().FindComponent(NS_TestPopulationComponent));
		if (!population)
		{
			Fail("population_missing");
			return;
		}
		// The population spawns its bodies on a later call-queue tick.
		if (!population.IsSpawned())
			return;
		if (!m_Sea)
		{
			m_Sea = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
			m_Current = NS_CurrentComponent.Cast(owner.FindComponent(NS_CurrentComponent));
			if (!m_Sea || !m_Current)
			{
				Fail("controller_component_missing");
				return;
			}
		}
		int end = Math.Min(m_iDiscoveryIndex + DISCOVERY_PER_FRAME, BODY_COUNT);
		for (int index = m_iDiscoveryIndex; index < end; index++)
		{
			IEntity entity = owner.GetWorld().FindEntityByName("NS_Perf_" + index);
			if (!entity)
			{
				Fail("floater_missing_" + index);
				return;
			}
			Physics body = entity.GetPhysics();
			BuoyancyComponent buoyancy = BuoyancyComponent.Cast(entity.FindComponent(BuoyancyComponent));
			RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
			NwkPhysicsMovementComponent movement = NwkPhysicsMovementComponent.Cast(entity.FindComponent(NwkPhysicsMovementComponent));
			if (!body || !body.IsDynamic() || !buoyancy || !rpl || !movement)
			{
				Print(string.Format("NS_SCENE_PERF event=floater_invalid index=%1 body=%2 dynamic=%3 buoyancy=%4 rpl=%5 movement=%6", index, body != null, body && body.IsDynamic(), buoyancy != null, rpl != null, movement != null), LogLevel.ERROR);
				Fail("floater_not_dynamic_buoyant_replicated_" + index);
				return;
			}
			vector transform[4];
			vector oldPosition = entity.GetOrigin();
			Math3D.MatrixIdentity4(transform);
			transform[3] = NS_PerformanceLayout.Position(m_aEntities.Count(), BODY_COUNT);
			entity.SetWorldTransform(transform);
			body.SetVelocity(vector.Zero);
			body.SetAngularVelocity(vector.Zero);
			rpl.ForceNodeMovement(oldPosition);
			NS_PerformanceFloaterComponent fixture = NS_PerformanceFloaterComponent.Cast(entity.FindComponent(NS_PerformanceFloaterComponent));
			fixture.SetFixtureIndex(m_aEntities.Count());
			float depth = owner.GetWorld().GetOceanBaseHeight() - owner.GetWorld().GetSurfaceY(transform[3][0], transform[3][2]);
			if (depth < 3 || body.GetNumGeoms() != 1)
			{
				Print(string.Format("NS_SCENE_PERF event=fixture_invalid index=%1 depth=%2 geoms=%3 position=%4", index, depth, body.GetNumGeoms(), transform[3]), LogLevel.ERROR);
				Fail("fixture_requires_deep_water_and_one_collider");
				return;
			}
			if (index == 0)
				AuditFloater(entity);
			for (int axis = 0; axis < 4; axis++)
				m_aInitialTransforms.Insert(transform[axis]);
			m_aEntities.Insert(entity);
			m_aBuoyancy.Insert(buoyancy);
		}
		m_iDiscoveryIndex = end;
		if (m_iDiscoveryIndex < BODY_COUNT)
			return;
		// An active pass rebuilds the production wet roster before measurement.
		if (!m_Sea.SetIndependentCurrent(0.8, 0))
		{
			Fail("seed_current_rejected");
			return;
		}
		// Players must spawn at the stand: bodies streamed in at the shared world's dock never stream out.
		IEntity spawn = owner.GetWorld().FindEntityByName("NS_SpawnPoint");
		if (!spawn)
		{
			Fail("spawn_point_missing");
			return;
		}
		SetupPlayerStand(owner);
		spawn.SetOrigin(NS_PerformanceLayout.ObserverCenter() + Vector(0, 32, 0));
		m_bBodiesReady = true;
		Print(string.Format("NS_SCENE_PERF event=bodies_ready bodies=%1 dynamic=%2", m_aEntities.Count(), PhysicsWorld.GetNumDynamicBodies(owner)), LogLevel.NORMAL);
	}

	protected void AuditFloater(IEntity entity)
	{
		if (!entity)
			return;
		Physics body = entity.GetPhysics();
		NwkPhysicsMovementComponent movement = NwkPhysicsMovementComponent.Cast(entity.FindComponent(NwkPhysicsMovementComponent));
		RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!body || !movement || !rpl)
			return;
		vector mins;
		vector maxs;
		entity.GetBounds(mins, maxs);
		vector geomMin;
		vector geomMax;
		body.GetGeomDirectBounds(0, geomMin, geomMax);
		Print(string.Format("NS_SCENE_PERF event=collider_audit client=%1 min=%2 max=%3 center_of_mass=%4", Replication.IsClient(), geomMin, geomMax, body.GetCenterOfMass()), LogLevel.DEBUG);
		Print(string.Format("NS_SCENE_PERF event=floater_audit client=%1 bounds_min=%2 bounds_max=%3 geoms=%4 dynamic=%5 owner=%6 simulation=%7 interpolation=%8", Replication.IsClient(), mins, maxs, body.GetNumGeoms(), body.IsDynamic(), rpl.IsOwner(), movement.IsSimulationEnabled(), movement.IsInterpolationEnabled()), LogLevel.DEBUG);
	}

	protected void WaitForReady(IEntity owner, float timeSlice)
	{
		m_fReadyAge += timeSlice;
		if (m_fReadyAge < 5)
			return;
		int wet = m_Current.GetWetBodyCount();
		if (wet != BODY_COUNT)
		{
			if (m_fReadyAge > 25)
			{
				Print(string.Format("NS_SCENE_PERF event=roster_mismatch wanted=%1 wet=%2 dynamic=%3 indexed=%4 censuses=%5", BODY_COUNT, wet, PhysicsWorld.GetNumDynamicBodies(owner), m_Current.GetIndexedCandidateCount(), m_Current.GetCompletedCensusCount()), LogLevel.ERROR);
				Fail("wet_roster_did_not_match_selected_population");
			}
			return;
		}
		if (!m_bServerOnly)
		{
			IEntity playerEntity = NS_TrialUtils.FirstPlayer();
			if (!playerEntity)
				return;
			if (m_fPlayerReadyAge < 0)
			{
				vector previousPosition = playerEntity.GetOrigin();
				SetupPlayerStand(owner);
				playerEntity.SetOrigin(NS_PerformanceLayout.ObserverCenter() + Vector(0, 32, 0));
				RplComponent playerRpl = RplComponent.Cast(playerEntity.FindComponent(RplComponent));
				if (playerRpl)
					playerRpl.ForceNodeMovement(previousPosition);
				m_fPlayerReadyAge = 0;
				Print("NS_SCENE_PERF event=player_ready", LogLevel.DEBUG);
				return;
			}
			m_fPlayerReadyAge += timeSlice;
			if (m_fPlayerReadyAge < m_fSettleSeconds)
				return;
		}
		BeginPhase(0);
	}

	protected void BeginPhase(int phase)
	{
		float speed;
		if (PhaseHasCurrent(phase))
			speed = 0.8;
		if (!m_Sea.SetIndependentCurrent(speed, 0))
		{
			Fail("current_rejected");
			return;
		}
		for (int index = 0; index < BODY_COUNT; index++)
		{
			vector transform[4];
			for (int axis = 0; axis < 4; axis++)
				transform[axis] = m_aInitialTransforms[index * 4 + axis];
			vector previousPosition = m_aEntities[index].GetOrigin();
			m_aEntities[index].SetWorldTransform(transform);
			RplComponent.Cast(m_aEntities[index].FindComponent(RplComponent)).ForceNodeMovement(previousPosition);
			Physics body = m_aEntities[index].GetPhysics();
			body.SetVelocity(vector.Zero);
			body.SetAngularVelocity(vector.Zero);
			body.SetActive(ActiveState.ACTIVE);
		}
		m_iPhase = phase;
		m_fPhaseAge = 0;
		m_iImpulsesAtStart = m_Current.GetAppliedImpulseCount();
		ClearSamples();
		m_iNetworkPhase = phase;
		m_iNetworkRevision++;
		Replication.BumpMe();
		Print(string.Format("NS_SCENE_PERF event=phase_start phase=%1 current=%2 bodies=%3 wet=%4 warmup_s=%5 sample_s=%6", phase, m_Sea.GetCurrentVelocity(), BODY_COUNT, m_Current.GetWetBodyCount(), WarmupSeconds(), SampleSeconds()), LogLevel.DEBUG);
	}

	protected void CollectFrame(float timeSlice)
	{
		ProfileData data = System.GetProfileData();
		if (data)
		{
			m_aFrameMs.Insert(data.FrameTimeMs);
			m_aSimulationMs.Insert(data.SimulationTimeMs);
			m_aRenderMs.Insert(data.RenderTimeMs);
			m_aGpuMs.Insert(data.GPUTimeMs);
		}
		m_aFrameSliceMs.Insert(timeSlice * 1000);
	}

	protected void SummarizeServerPhase()
	{
		int wet;
		for (int index = 0; index < BODY_COUNT; index++)
		{
			if (m_aBuoyancy[index].IsInWater())
				wet++;
		}
		SortSamples();
		Print(string.Format("NS_SCENE_PERF event=server_phase phase=%1 current=%2 wet=%3 roster=%4 impulses=%5 frames=%6 profile_frames=%7", m_iPhase, PhaseHasCurrent(m_iPhase), wet, m_Current.GetWetBodyCount(), m_Current.GetAppliedImpulseCount() - m_iImpulsesAtStart, m_aFrameSliceMs.Count(), m_aFrameMs.Count()), LogLevel.NORMAL);
		Print(string.Format("NS_SCENE_PERF event=server_timing phase=%1 frame_p50=%2 frame_p95=%3 frame_p99=%4 sim_p50=%5 sim_p95=%6 sim_p99=%7", m_iPhase, Percentile(m_aFrameMs, 0.5), Percentile(m_aFrameMs, 0.95), Percentile(m_aFrameMs, 0.99), Percentile(m_aSimulationMs, 0.5), Percentile(m_aSimulationMs, 0.95), Percentile(m_aSimulationMs, 0.99)), LogLevel.NORMAL);
		Print(string.Format("NS_SCENE_PERF event=server_slice phase=%1 slice_p50=%2 slice_p95=%3 slice_p99=%4", m_iPhase, Percentile(m_aFrameSliceMs, 0.5), Percentile(m_aFrameSliceMs, 0.95), Percentile(m_aFrameSliceMs, 0.99)), LogLevel.NORMAL);
	}

	protected void OnPhaseReplicated()
	{
		if (!Replication.IsClient() || !GetOwner())
			return;
		SummarizeClientPhase();
		if (m_iNetworkPhase >= PhaseCount())
		{
			m_iLocalPhase = -1;
			Print("NS_SCENE_PERF_CLIENT event=complete", LogLevel.NORMAL);
			return;
		}
		m_iLocalPhase = m_iNetworkPhase;
		m_fLocalPhaseAge = 0;
		if (m_bQuick)
			m_bPilotRequested = false;
		ClearSamples();
		Print(string.Format("NS_SCENE_PERF_CLIENT event=phase_start phase=%1 current=%2 revision=%3", m_iLocalPhase, PhaseHasCurrent(m_iLocalPhase), m_iNetworkRevision), LogLevel.DEBUG);
	}

	protected void EnsureCamera(IEntity owner)
	{
		if (m_Camera.Exists() || System.IsConsoleApp())
			return;
		ArmaReforgerScripted game = GetGame();
		if (!game || !game.GetPlayerManager() || !game.GetCameraManager())
			return;
		SCR_PlayerController player = SCR_PlayerController.Cast(game.GetPlayerController());
		if (!player || !ChimeraCharacter.Cast(player.GetControlledEntity()))
			return;
		SetupPlayerStand(owner);
		if (!m_Camera.Show(owner.GetWorld(), 1500))
			return;
		vector position = NS_PerformanceLayout.ObserverCenter() + Vector(0, 80, 0);
		vector aim = NS_PerformanceLayout.ObserverCenter() + Vector(0, 0, 400);
		m_Camera.Aim(position, aim, 50);
		int width;
		int height;
		System.GetRenderingResolution(width, height);
		Print(string.Format("NS_SCENE_PERF_CLIENT event=camera_ready resolution=%1x%2 position=%3 aim=%4", width, height, position, aim), LogLevel.DEBUG);
	}

	protected void ObserveClientFrame(float timeSlice)
	{
		if (m_iLocalPhase < 0)
			return;
		if (m_Camera.Exists() && !m_Camera.IsCurrent())
		{
			Fail("fixed_camera_was_replaced");
			return;
		}
		m_fLocalPhaseAge += timeSlice;
		// Quick captures inspect one actual proxy at water level. Measured
		// benchmarks keep the fixed overview camera and take no sample captures.
		if (m_bQuick && m_bPilotEnabled && m_Camera.Exists())
		{
			IEntity probe = NS_PerformanceFloaterComponent.FindFloater(NS_PerformanceLayout.ProbeIndex());
			if (probe)
			{
				vector inspectAim = probe.GetOrigin() + Vector(0, 0.1, 0);
				m_Camera.Aim(inspectAim + Vector(0, 0.65, -2), inspectAim, 50);
			}
		}
		if (m_bPilotEnabled && !m_bPilotRequested && (m_bQuick || m_iLocalPhase == 0) && m_fLocalPhaseAge >= 1)
		{
			m_bPilotRequested = true;
			FileIO.MakeDirectory("$profile:NobodysSea");
			FileIO.MakeDirectory("$profile:NobodysSea/CurrentPerformance");
			string pilotPath = "$profile:NobodysSea/CurrentPerformance/pilot";
			if (m_bQuick)
				pilotPath += "_phase_" + m_iLocalPhase;
			bool accepted = System.MakeScreenshot(pilotPath);
			Print(string.Format("NS_SCENE_PERF_CLIENT event=pilot_requested accepted=%1", accepted), LogLevel.DEBUG);
		}
		if (!m_Camera.Exists() || m_fLocalPhaseAge < WarmupSeconds() || m_fLocalPhaseAge >= PhaseSeconds())
			return;
		CollectFrame(timeSlice);
	}

	protected void SummarizeClientPhase()
	{
		if (m_iLocalPhase < 0)
			return;
		SortSamples();
		Print(string.Format("NS_SCENE_PERF_CLIENT event=client_phase phase=%1 current=%2 frames=%3 profile_frames=%4 camera=%5", m_iLocalPhase, PhaseHasCurrent(m_iLocalPhase), m_aFrameSliceMs.Count(), m_aFrameMs.Count(), m_Camera.Exists()), LogLevel.NORMAL);
		Print(string.Format("NS_SCENE_PERF_CLIENT event=client_timing phase=%1 frame_p50=%2 frame_p95=%3 frame_p99=%4 render_p50=%5 render_p95=%6 gpu_p50=%7 gpu_p95=%8", m_iLocalPhase, Percentile(m_aFrameMs, 0.5), Percentile(m_aFrameMs, 0.95), Percentile(m_aFrameMs, 0.99), Percentile(m_aRenderMs, 0.5), Percentile(m_aRenderMs, 0.95), Percentile(m_aGpuMs, 0.5), Percentile(m_aGpuMs, 0.95)), LogLevel.NORMAL);
		Print(string.Format("NS_SCENE_PERF_CLIENT event=client_sim phase=%1 sim_p50=%2 sim_p95=%3 sim_p99=%4", m_iLocalPhase, Percentile(m_aSimulationMs, 0.5), Percentile(m_aSimulationMs, 0.95), Percentile(m_aSimulationMs, 0.99)), LogLevel.NORMAL);
		Print(string.Format("NS_SCENE_PERF_CLIENT event=client_slice phase=%1 slice_p50=%2 slice_p95=%3 slice_p99=%4", m_iLocalPhase, Percentile(m_aFrameSliceMs, 0.5), Percentile(m_aFrameSliceMs, 0.95), Percentile(m_aFrameSliceMs, 0.99)), LogLevel.NORMAL);
		m_iLocalPhase = -1;
	}

	protected void SetupPlayerStand(IEntity owner)
	{
		IEntity stand = owner.GetWorld().FindEntityByName("NS_PlayerStand");
		if (!stand || !stand.GetPhysics())
		{
			Fail("player_stand_missing");
			return;
		}
		stand.SetOrigin(NS_PerformanceLayout.ObserverCenter() + Vector(0, 30, 0));
		stand.GetPhysics().SetInteractionLayer(EPhysicsLayerDefs.Static);
		stand.GetPhysics().SetGeomInteractionLayer(0, EPhysicsLayerDefs.Static);
	}

	protected void ClearSamples()
	{
		m_aFrameMs.Clear();
		m_aSimulationMs.Clear();
		m_aRenderMs.Clear();
		m_aGpuMs.Clear();
		m_aFrameSliceMs.Clear();
	}

	protected void SortSamples()
	{
		m_aFrameMs.Sort();
		m_aSimulationMs.Sort();
		m_aRenderMs.Sort();
		m_aGpuMs.Sort();
		m_aFrameSliceMs.Sort();
	}

	protected float Percentile(array<float> sorted, float fraction)
	{
		if (sorted.IsEmpty())
			return -1;
		int index = Math.Ceil(sorted.Count() * fraction) - 1;
		return sorted[Math.ClampInt(index, 0, sorted.Count() - 1)];
	}

	protected bool PhaseHasCurrent(int phase)
	{
		if (m_bTune)
			return phase == 1;
		return phase == 1 || phase == 2;
	}

	protected int PhaseCount()
	{
		if (m_bTune)
			return 2;
		return 4;
	}

	protected float WarmupSeconds()
	{
		if (m_bQuick)
			return 2;
		return 10;
	}

	protected float SampleSeconds()
	{
		if (m_bQuick)
			return 4;
		if (m_bTune)
			return 15;
		return 30;
	}

	protected float PhaseSeconds()
	{
		return WarmupSeconds() + SampleSeconds();
	}

	protected void Fail(string reason)
	{
		m_bDone = true;
		Print("NS_SCENE_PERF event=error reason=" + reason, LogLevel.ERROR);
	}
}
