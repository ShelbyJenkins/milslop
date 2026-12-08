// Opt-in RV-PERF-001 benchmark in MS_Everon, driven by
// tools/Invoke-MSEveronWallBenchmark.ps1; see RV_EVERON_BENCHMARK.md.
modded class RV_VeilMotionComponent
{
	protected bool m_bMS_BenchmarkReleased;
	protected int m_iMS_BenchmarkPublications;
	protected int m_iMS_BenchmarkSteps;
	protected int m_iMS_BenchmarkStepTotalMs;
	protected int m_iMS_BenchmarkStepMaxMs;
	protected float m_fMS_BenchmarkMaxStepMetres;

	override bool TriggerStraightWallMovement()
	{
		if (System.IsCLIParam("msWallBenchmark") && !m_bMS_BenchmarkReleased)
			return true;
		return super.TriggerStraightWallMovement();
	}
	bool MS_ReleaseBenchmarkMovement()
	{
		m_bMS_BenchmarkReleased = true;
		return TriggerStraightWallMovement();
	}

	// Times whole steps that published a wall position: the evaluation, the
	// provider commit and every subscriber it runs synchronously. The tick
	// count has 1 ms resolution, so a single step reads 0 or 1 ms, but the
	// mean over hundreds of steps is unbiased.
	override protected void Step()
	{
		int publications = m_iMS_BenchmarkPublications;
		float travelled = m_fTravelDistance;
		int started = System.GetTickCount();
		super.Step();
		if (m_iMS_BenchmarkPublications == publications)
			return;
		int elapsedMs = System.GetTickCount() - started;
		m_iMS_BenchmarkSteps++;
		m_iMS_BenchmarkStepTotalMs += elapsedMs;
		m_iMS_BenchmarkStepMaxMs = Math.Max(m_iMS_BenchmarkStepMaxMs, elapsedMs);
		m_fMS_BenchmarkMaxStepMetres = Math.Max(m_fMS_BenchmarkMaxStepMetres, m_fTravelDistance - travelled);
	}

	override protected bool Publish(float travelled)
	{
		m_iMS_BenchmarkPublications++;
		return super.Publish(travelled);
	}

	void MS_ResetBenchmarkSteps()
	{
		m_iMS_BenchmarkSteps = 0;
		m_iMS_BenchmarkStepTotalMs = 0;
		m_iMS_BenchmarkStepMaxMs = 0;
		m_fMS_BenchmarkMaxStepMetres = 0;
	}

	int MS_GetBenchmarkSteps() { return m_iMS_BenchmarkSteps; }
	int MS_GetBenchmarkMaxStepMs() { return m_iMS_BenchmarkStepMaxMs; }
	float MS_GetBenchmarkMaxStepMetres() { return m_fMS_BenchmarkMaxStepMetres; }

	float MS_GetBenchmarkMeanStepMs()
	{
		if (m_iMS_BenchmarkSteps == 0)
			return 0;
		float total = m_iMS_BenchmarkStepTotalMs;
		return total / m_iMS_BenchmarkSteps;
	}
}

// Read-only population counts for the benchmark's population gate. Living bots
// count only this match's records, the same census MS_SPAWN_BENCH prints.
modded class AL_BotPopulationComponent
{
	int MS_GetBenchmarkDesiredBotCount()
	{
		if (!m_SaltLine)
			return 0;
		int desired;
		foreach (int team, AL_BotTeamState state : m_aTeams)
			desired += GetDesiredBotCount(team);
		return desired;
	}

	int MS_GetBenchmarkLivingBotCount()
	{
		if (!m_TeamScore)
			return 0;
		int sequence = m_TeamScore.GetMatchSequence();
		int living;
		foreach (AL_BotRecord record : m_aBots)
		{
			if (record && record.m_iMatchSequence == sequence && IsRecordAlive(record))
				living++;
		}
		return living;
	}

	bool MS_IsBenchmarkBodyAlive(IEntity body)
	{
		if (!ChimeraCharacter.Cast(body) || body.IsDeleted())
			return false;
		return !IsEntityDead(body);
	}
}

modded class MS_ScenarioHostComponent
{
	protected ref MS_EveronWallBenchmark m_WallBenchmark;
	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (System.IsCLIParam("msWallBenchmark") && !m_bIsProxy)
		{
			m_WallBenchmark = new MS_EveronWallBenchmark(GetOwner());
			SetEventMask(GetOwner(), EntityEvent.FRAME);
			GetOwner().SetFlags(EntityFlags.ACTIVE);
		}
	}
	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);
		if (m_WallBenchmark && m_Coordinator)
			m_WallBenchmark.Tick(m_Coordinator.GetPhase(), timeSlice);
	}
}

enum MS_EWallBenchmarkStage
{
	WAITING_FOR_LIVE,
	WAITING_FOR_POPULATION,
	SETTLING,
	SAMPLING_FIRST,
	WAITING_FOR_MOVEMENT,
	SAMPLING_MOVING
}

// One benchmark scenario in one process. The scenario id comes from
// -msWallBenchmarkScenario and decides the samples: closed-stationary and
// straight-stationary record one stationary sample; straight-moving records a
// held sample with the trigger withheld, then a moving sample after release.
// Every result line carries scenario=<id>; the runner parses them.
class MS_EveronWallBenchmark
{
	protected static const int SETTLE_MS = 20000;
	protected static const int SAMPLE_MS = 30000;
	protected static const int POPULATION_TIMEOUT_MS = 120000;
	protected static const int MOVEMENT_START_TIMEOUT_MS = 120000;
	protected static const int EXPECTED_DESIRED_BOTS = 20;
	protected static const int MINIMUM_LIVING_BOTS = 17;
	protected static const int MINIMUM_MOVING_TRANSLATIONS = 100;
	protected static const float MOVING_SAMPLE_START_METRES = 1;
	protected static const float MINIMUM_MOVING_TRAVEL_METRES = 30;
	protected static const float STEP_LIMIT_TOLERANCE_METRES = 0.0001;

	protected IEntity m_Host;
	protected string m_sScenario;
	protected string m_sArena;
	protected bool m_bStraightWall;
	protected bool m_bMovingScenario;
	protected RV_PlayZoneComponent m_Provider;
	protected RV_VeilMotionComponent m_Motion;
	protected RV_BoundaryCurtainComponent m_Curtain;
	protected RV_CurtainSmokeComponent m_Smoke;
	protected AL_BotPopulationComponent m_Population;
	protected SCR_CameraBase m_Camera;
	protected MS_EWallBenchmarkStage m_eStage;
	protected int m_iStageStarted;
	protected bool m_bFinished;

	protected string m_sSample;
	protected ref array<float> m_aFrameMs = {};
	protected float m_fSimulationMs;
	protected float m_fRenderMs;
	protected int m_iEngineSamples;
	protected int m_iBuildsAtStart;
	protected int m_iSmokeBuildsAtStart;
	protected int m_iTranslationsAtStart;
	protected float m_fTravelAtStart;

	void MS_EveronWallBenchmark(IEntity host)
	{
		m_Host = host;
		string scenario, arena;
		System.GetCLIParam("msWallBenchmarkScenario", scenario);
		System.GetCLIParam("msWallBenchmarkArena", arena);
		m_sScenario = scenario;
		m_sArena = arena;
		m_bMovingScenario = m_sScenario == "straight-moving";
		m_bStraightWall = m_bMovingScenario || m_sScenario == "straight-stationary";
		if (!m_bStraightWall && m_sScenario != "closed-stationary")
		{
			Fail("unknown_scenario");
			return;
		}
		if (m_sArena.IsEmpty())
		{
			Fail("missing_arena");
			return;
		}
	}

	void Tick(MS_EHostPhase phase, float timeSlice)
	{
		if (m_bFinished)
			return;
		int now = System.GetTickCount();
		if (m_eStage == MS_EWallBenchmarkStage.WAITING_FOR_LIVE)
		{
			if (phase == MS_EHostPhase.LIVE)
				Begin(now);
			return;
		}
		if (!HoldsInvariants(phase))
			return;

		if (m_eStage == MS_EWallBenchmarkStage.WAITING_FOR_POPULATION)
		{
			if (!ArmaReforgerLoadingAnim.IsOpen() && IsPopulationReady())
			{
				m_eStage = MS_EWallBenchmarkStage.SETTLING;
				m_iStageStarted = now;
			}
			else if (now - m_iStageStarted > POPULATION_TIMEOUT_MS)
				Fail("population_gate", DescribePopulation());
			return;
		}
		if (m_eStage == MS_EWallBenchmarkStage.SETTLING)
		{
			if (now - m_iStageStarted < SETTLE_MS)
				return;
			if (IsPopulationReady())
			{
				string firstSample = "stationary";
				if (m_bMovingScenario)
					firstSample = "held";
				StartSample(firstSample, now);
				m_eStage = MS_EWallBenchmarkStage.SAMPLING_FIRST;
			}
			else if (now - m_iStageStarted > SETTLE_MS + POPULATION_TIMEOUT_MS)
				Fail("population_gate", DescribePopulation());
			return;
		}
		if (m_eStage == MS_EWallBenchmarkStage.WAITING_FOR_MOVEMENT)
		{
			if (m_Motion.GetStraightWallTravelDistance() > MOVING_SAMPLE_START_METRES)
			{
				StartSample("moving", now);
				m_eStage = MS_EWallBenchmarkStage.SAMPLING_MOVING;
			}
			else if (now - m_iStageStarted > MOVEMENT_START_TIMEOUT_MS)
				Fail("movement_start_timeout");
			return;
		}

		RecordFrame(timeSlice);
		if (now - m_iStageStarted < SAMPLE_MS)
			return;
		if (!FinishSample(now))
			return;
		if (m_eStage == MS_EWallBenchmarkStage.SAMPLING_FIRST && m_bMovingScenario)
		{
			m_eStage = MS_EWallBenchmarkStage.WAITING_FOR_MOVEMENT;
			m_iStageStarted = now;
			if (!m_Motion.MS_ReleaseBenchmarkMovement())
				Fail("movement_trigger");
			return;
		}
		m_bFinished = true;
		PrintFormat("MS_WALL_BENCH event=complete result=pass scenario=%1", m_sScenario);
	}

	protected void Begin(int now)
	{
		if (System.IsConsoleApp())
		{
			Fail("console_app");
			return;
		}
		m_Provider = RV_PlayZoneComponent.Cast(m_Host.FindComponent(RV_PlayZoneComponent));
		m_Motion = RV_VeilMotionComponent.Cast(m_Host.FindComponent(RV_VeilMotionComponent));
		m_Population = AL_BotPopulationComponent.Cast(m_Host.FindComponent(AL_BotPopulationComponent));
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(m_Host.FindComponent(RV_RuntimeComponent));
		IEntity host;
		if (runtime)
			host = runtime.GetRuntimeEntity();
		if (!host || !m_Provider || !m_Motion || !m_Population || !m_Provider.GetZoneShape())
		{
			Fail("missing_arena_runtime");
			return;
		}
		if (m_Provider.GetActiveZoneId() != m_sArena)
		{
			Fail("arena_mismatch", "activeZone=" + m_Provider.GetActiveZoneId());
			return;
		}
		m_Curtain = RV_BoundaryCurtainComponent.Cast(host.FindComponent(RV_BoundaryCurtainComponent));
		m_Smoke = RV_CurtainSmokeComponent.Cast(host.FindComponent(RV_CurtainSmokeComponent));
		if (!m_Curtain || !m_Smoke)
		{
			Fail("missing_presentation");
			return;
		}
		if (m_Provider.GetZoneShape().HasOpenBoundary() != m_bStraightWall)
		{
			Fail("scenario_shape_mismatch");
			return;
		}
		// straight-stationary runs on a world copy whose destination link is
		// disabled; straight-moving needs the authored destination.
		float speedMetresPerSecond, durationSeconds;
		string movementFailure;
		bool canMove = m_Motion.CheckStraightWallMovement(speedMetresPerSecond, durationSeconds, movementFailure);
		if (m_bStraightWall && canMove != m_bMovingScenario)
		{
			Fail("straight_wall_destination_mismatch", "canMove=" + canMove.ToString() + " failure=" + movementFailure);
			return;
		}

		// Fixed world-space view of the authored IslandedInAStreamOfStars wall and town.
		vector focus = "4450 25 10610";
		vector position = "4310 100 10720";
		EntitySpawnParams parameters = new EntitySpawnParams();
		parameters.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix((focus - position).VectorToAngles(), parameters.Transform);
		parameters.Transform[3] = position;
		if (!m_bStraightWall)
		{
			// Other targets use the Workbench preview's camera for the zone:
			// 100 m above its centre, facing north, 30 degrees down.
			position = m_Provider.GetZoneShape().GetCentre();
			position[1] = m_Host.GetWorld().GetSurfaceY(position[0], position[2]) + 100;
			Math3D.AnglesToMatrix(Vector(0, -30, 0), parameters.Transform);
			parameters.Transform[3] = position;
		}
		m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, m_Host.GetWorld(), parameters));
		if (!m_Camera || !GetGame().GetCameraManager().SetCamera(m_Camera))
		{
			Fail("camera");
			return;
		}
		m_Camera.SetFOVDegree(65);
		m_Camera.SetFarPlane(20000);
		PrintCamera();
		m_eStage = MS_EWallBenchmarkStage.WAITING_FOR_POPULATION;
		m_iStageStarted = now;
	}

	// Checked every frame from Begin to completion. Motion may only run once
	// straight-moving has released its trigger.
	protected bool HoldsInvariants(MS_EHostPhase phase)
	{
		if (phase != MS_EHostPhase.LIVE)
		{
			Fail("host_left_live");
			return false;
		}
		if (m_Provider.GetActiveZoneId() != m_sArena)
		{
			Fail("arena_changed", "activeZone=" + m_Provider.GetActiveZoneId());
			return false;
		}
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras.CurrentCamera() != m_Camera && !cameras.SetCamera(m_Camera))
		{
			Fail("camera_lost");
			return false;
		}
		bool released = m_eStage == MS_EWallBenchmarkStage.WAITING_FOR_MOVEMENT || m_eStage == MS_EWallBenchmarkStage.SAMPLING_MOVING;
		if (!released && (m_Motion.IsRunning() || m_Motion.GetStraightWallTravelDistance() > 0))
		{
			Fail("motion_started");
			return false;
		}
		return true;
	}

	protected bool IsPopulationReady()
	{
		int desired, living;
		bool playerAlive;
		ReadPopulation(desired, living, playerAlive);
		return desired == EXPECTED_DESIRED_BOTS && living >= MINIMUM_LIVING_BOTS && playerAlive;
	}

	protected void ReadPopulation(out int desired, out int living, out bool playerAlive)
	{
		desired = m_Population.MS_GetBenchmarkDesiredBotCount();
		living = m_Population.MS_GetBenchmarkLivingBotCount();
		playerAlive = false;
		PlayerController controller = GetGame().GetPlayerController();
		if (controller)
			playerAlive = m_Population.MS_IsBenchmarkBodyAlive(controller.GetControlledEntity());
	}

	protected string DescribePopulation()
	{
		int desired, living;
		bool playerAlive;
		ReadPopulation(desired, living, playerAlive);
		return string.Format("desiredBots=%1 livingBots=%2 playerAlive=%3", desired, living, playerAlive);
	}

	protected void StartSample(string sample, int now)
	{
		m_sSample = sample;
		m_aFrameMs.Clear();
		m_fSimulationMs = 0;
		m_fRenderMs = 0;
		m_iEngineSamples = 0;
		m_iStageStarted = now;
		m_iBuildsAtStart = m_Curtain.GetGenerationBuildCount();
		m_iSmokeBuildsAtStart = m_Smoke.GetBuildCount();
		m_iTranslationsAtStart = m_Curtain.GetTranslationUpdateCount();
		m_fTravelAtStart = m_Motion.GetStraightWallTravelDistance();
		m_Motion.MS_ResetBenchmarkSteps();
		RV_ZoneMembershipMetrics.Reset();
		PrintPopulation("start");
	}

	protected void RecordFrame(float timeSlice)
	{
		m_aFrameMs.Insert(timeSlice * 1000);
		ProfileData data = System.GetProfileData();
		if (!data)
			return;
		m_fSimulationMs += data.SimulationTimeMs;
		m_fRenderMs += data.RenderTimeMs;
		m_iEngineSamples++;
	}

	// Prints the sample's result lines, then applies its correctness gates.
	protected bool FinishSample(int now)
	{
		int wallBuilds = m_Curtain.GetGenerationBuildCount() - m_iBuildsAtStart;
		int smokeBuilds = m_Smoke.GetBuildCount() - m_iSmokeBuildsAtStart;
		int translations = m_Curtain.GetTranslationUpdateCount() - m_iTranslationsAtStart;
		float travelled = m_Motion.GetStraightWallTravelDistance() - m_fTravelAtStart;
		int steps = m_Motion.MS_GetBenchmarkSteps();
		float maxStepMetres = m_Motion.MS_GetBenchmarkMaxStepMetres();

		PrintPopulation("end");
		if (!PrintFrames(now))
			return false;
		PrintFormat("MS_WALL_BENCH event=engine scenario=%1 sample=%2 samples=%3 simMs=%4 renderMs=%5 physicsHz=%6 physicsSlice=%7",
			m_sScenario, m_sSample, m_iEngineSamples, m_fSimulationMs / Math.Max(1, m_iEngineSamples),
			m_fRenderMs / Math.Max(1, m_iEngineSamples), PhysicsWorld.GetUpdateRate(m_Host), PhysicsWorld.GetTimeSlice(m_Host));
		PrintFormat("MS_WALL_BENCH event=work scenario=%1 sample=%2 wallBuilds=%3 smokeBuilds=%4 translations=%5 travelM=%6 chunks=%7 particles=%8",
			m_sScenario, m_sSample, wallBuilds, smokeBuilds, translations, travelled,
			m_Curtain.GetActiveInnerMeshCount() + m_Curtain.GetActiveOuterMeshCount(), m_Smoke.GetActiveParticleChildCount());
		PrintFormat("MS_WALL_BENCH event=steps scenario=%1 sample=%2 steps=%3 meanStepMs=%4 maxStepMs=%5 maxStepM=%6",
			m_sScenario, m_sSample, steps, m_Motion.MS_GetBenchmarkMeanStepMs(), m_Motion.MS_GetBenchmarkMaxStepMs(), maxStepMetres);
		string membership = string.Format("MS_WALL_BENCH event=membership scenario=%1 sample=%2 boundaryQueries=%3 localResolutions=%4 playerEnumerations=%5",
			m_sScenario, m_sSample, RV_ZoneMembershipMetrics.GetBoundaryQueryAcquisitions(),
			RV_ZoneMembershipMetrics.GetLocalSubjectResolutions(), RV_ZoneMembershipMetrics.GetPlayerEnumerations());
		membership += string.Format(" playerSamples=%1 vehicleCensuses=%2 vehicleRoots=%3 callbacks=%4 nativeEffectWrites=%5",
			RV_ZoneMembershipMetrics.GetPlayerSamples(), RV_ZoneMembershipMetrics.GetVehicleWorldCensuses(),
			RV_ZoneMembershipMetrics.GetVehicleRootsDiscovered(), RV_ZoneMembershipMetrics.GetCallbacksDispatched(),
			RV_ZoneMembershipMetrics.GetNativeEffectWrites());
		PrintFormat("%1", membership);
		System.MakeScreenshot("$profile:MS_WallBench_" + m_sScenario + "_" + m_sSample);

		if (wallBuilds != 0 || smokeBuilds != 0)
		{
			Fail("unexpected_rebuild", string.Format("sample=%1 wallBuilds=%2 smokeBuilds=%3", m_sSample, wallBuilds, smokeBuilds));
			return false;
		}
		if (m_eStage != MS_EWallBenchmarkStage.SAMPLING_MOVING)
		{
			if (translations != 0)
			{
				Fail("unexpected_translation", string.Format("sample=%1 translations=%2", m_sSample, translations));
				return false;
			}
			return true;
		}
		if (translations < MINIMUM_MOVING_TRANSLATIONS)
		{
			Fail("wall_not_translated", string.Format("translations=%1", translations));
			return false;
		}
		if (travelled < MINIMUM_MOVING_TRAVEL_METRES)
		{
			Fail("insufficient_travel", string.Format("travelM=%1", travelled));
			return false;
		}
		if (steps == 0)
		{
			Fail("no_step_timing");
			return false;
		}
		if (maxStepMetres > RV_StraightWallPath.MAX_STEP_METRES + STEP_LIMIT_TOLERANCE_METRES)
		{
			Fail("step_too_long", string.Format("maxStepM=%1", maxStepMetres));
			return false;
		}
		return true;
	}

	protected bool PrintFrames(int now)
	{
		int count = m_aFrameMs.Count();
		if (count == 0)
		{
			Fail("no_frames");
			return false;
		}
		float total;
		int over16, over33, over50;
		foreach (float frameMs : m_aFrameMs)
		{
			total += frameMs;
			if (frameMs > 16.7)
				over16++;
			if (frameMs > 33.3)
				over33++;
			if (frameMs > 50)
				over50++;
		}
		m_aFrameMs.Sort();
		PrintFormat("MS_WALL_BENCH event=frames scenario=%1 sample=%2 frames=%3 durationMs=%4 meanMs=%5 p50Ms=%6 p95Ms=%7 p99Ms=%8 maxMs=%9",
			m_sScenario, m_sSample, count, now - m_iStageStarted, total / count,
			m_aFrameMs[NearestRankIndex(count, 0.50)], m_aFrameMs[NearestRankIndex(count, 0.95)],
			m_aFrameMs[NearestRankIndex(count, 0.99)], m_aFrameMs[count - 1]);
		PrintFormat("MS_WALL_BENCH event=frame_counts scenario=%1 sample=%2 over16_7=%3 over33_3=%4 over50=%5",
			m_sScenario, m_sSample, over16, over33, over50);
		return true;
	}

	protected static int NearestRankIndex(int count, float fraction)
	{
		int index = Math.Ceil(count * fraction) - 1;
		return Math.ClampInt(index, 0, count - 1);
	}

	protected void PrintPopulation(string point)
	{
		int desired, living;
		bool playerAlive;
		ReadPopulation(desired, living, playerAlive);
		PrintFormat("MS_WALL_BENCH event=population scenario=%1 sample=%2 point=%3 desiredBots=%4 livingBots=%5 playerAlive=%6",
			m_sScenario, m_sSample, point, desired, living, playerAlive);
	}

	// The runner keys baselines on this line, so it prints fixed precision.
	protected void PrintCamera()
	{
		vector transform[4];
		m_Camera.GetWorldTransform(transform);
		vector angles = Math3D.MatrixToAngles(transform);
		vector origin = transform[3];
		float x = origin[0];
		float y = origin[1];
		float z = origin[2];
		float yaw = angles[0];
		float pitch = angles[1];
		float roll = angles[2];
		PrintFormat("MS_WALL_BENCH event=camera scenario=%1 x=%2 y=%3 z=%4 yaw=%5 pitch=%6 roll=%7 fov=%8",
			m_sScenario, x.ToString(-1, 2), y.ToString(-1, 2), z.ToString(-1, 2),
			yaw.ToString(-1, 2), pitch.ToString(-1, 2), roll.ToString(-1, 2), 65);
	}

	protected void Fail(string reason, string detail = "")
	{
		m_bFinished = true;
		PrintFormat("MS_WALL_BENCH event=failed reason=%1 scenario=%2 stage=%3 %4", reason, m_sScenario,
			typename.EnumToString(MS_EWallBenchmarkStage, m_eStage), detail, level: LogLevel.ERROR);
	}
}
