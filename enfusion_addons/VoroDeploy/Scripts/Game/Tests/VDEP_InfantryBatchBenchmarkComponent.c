// A repeatable loaded-world workload. No manual worker ticks, forced queue
// deadlines, fake bodies, or changes to the solver's random generator.
[EntityEditorProps(category: "GameScripted/VoroDeploy/Benchmark", description: "Spawn zone whose batch settings may be swept by the benchmark during play.")]
class VDEP_InfantryBatchBenchmarkZoneClass : VDEP_TeamSpawnRegionEntityClass
{
}

class VDEP_InfantryBatchBenchmarkZone : VDEP_TeamSpawnRegionEntity
{
	protected bool m_bSavedSettings;
	protected int m_iSavedSize;
	protected float m_fSavedSpacing;

	void ApplyBenchmarkSettings(int size, float spacing)
	{
		if (!m_bSavedSettings)
		{
			m_iSavedSize = m_iMaximumBatchSize;
			m_fSavedSpacing = m_fBatchNeighborDistance;
			m_bSavedSettings = true;
		}
		m_iMaximumBatchSize = size;
		m_fBatchNeighborDistance = spacing;
	}

	void RestoreBenchmarkSettings()
	{
		if (!m_bSavedSettings)
			return;
		m_iMaximumBatchSize = m_iSavedSize;
		m_fBatchNeighborDistance = m_fSavedSpacing;
		m_bSavedSettings = false;
	}
}

class VDEP_InfantryBatchBenchmarkCondition
{
	VDEP_InfantryBatchBenchmarkZone m_Zone;
	string m_sTeam;
	int m_iSize;
	float m_fSpacing;
	string m_sRotationStrategy;
}

class VDEP_InfantryBatchBenchmarkMember
{
	int m_iHandle;
	int m_iCreatedFrame;
	int m_iCreationSequence;
	int m_iPublicationSequence;
	int m_iCommitSequence;
	bool m_bTerminal;
	IEntity m_Body;
	ref VDEP_SpawnResult m_Result;
}

class VDEP_InfantryBatchBenchmarkTrial
{
	ref VDEP_InfantryBatchBenchmarkCondition m_Condition;
	ref VDEP_InfantryBatchBenchmarkMetrics m_Metrics = new VDEP_InfantryBatchBenchmarkMetrics();
	ref array<ref VDEP_InfantryBatchBenchmarkMember> m_aMembers = {};
	int m_iStartedTick;
	int m_iStartedFrame;
	int m_iLastTerminalTick;
	int m_iLastTerminalFrame;
	int m_iTerminal;
	int m_iCommitted;
	int m_iFullSizeMembers;
	int m_iBatches;
	int m_iLargestBatch;
	int m_iDeferred;
	int m_iBudgetDeferred;
	int m_iContractFailures;
	int m_iCreationSequence;
	bool m_bClosed;

	void Observe(VDEP_InfantryBatchBenchmarkMember member, int handle,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		if (m_bClosed || state == VDEP_ESpawnRequestState.QUEUED)
			return;
		if (state == VDEP_ESpawnRequestState.DEFERRED)
		{
			m_iDeferred++;
			if (result && result.m_sDetail == "batch_planning_budget_exhausted")
				m_iBudgetDeferred++;
			return;
		}
		if (member.m_bTerminal || handle != member.m_iHandle)
		{
			m_iContractFailures++;
			return;
		}
		member.m_bTerminal = true;
		m_iTerminal++;
		m_iLastTerminalTick = System.GetTickCount();
		m_iLastTerminalFrame = GetGame().GetWorld().GetFrameNumber();
		if (state != VDEP_ESpawnRequestState.COMMITTED)
			return;
		m_iCommitted++;
		member.m_iCommitSequence = m_iCommitted;
		member.m_iPublicationSequence = m_iCreationSequence;
		if (!result || result != member.m_Result || !member.m_Body || member.m_Body.IsDeleted()
			|| !result.m_bTeamSpawnAreaApplied || result.m_bOverallCapacityFallbackApplied
			|| result.m_sTeamKey != m_Condition.m_sTeam || result.m_sTeamSpawnRegionKey != "region_1"
			|| result.m_ePositionSource != VDEP_ESpawnPositionSource.GENERATED
			|| result.m_iBatchSize < 1 || result.m_iBatchSize > m_Condition.m_iSize)
		{
			m_iContractFailures++;
			return;
		}
		if (result.m_iBatchSize == m_Condition.m_iSize)
			m_iFullSizeMembers++;
		m_iLargestBatch = Math.Max(m_iLargestBatch, result.m_iBatchSize);
		if (result.m_iBatchSize == 1 || result.m_iBatchIndex == 0)
			m_iBatches++;
	}
}

class VDEP_InfantryBatchBenchmarkContext : VDEP_SpawnScenarioContext
{
	ref VDEP_InfantryBatchBenchmarkTrial m_Trial;
	ref VDEP_InfantryBatchBenchmarkMember m_Member;
}

class VDEP_InfantryBatchBenchmarkMaterializer : VDEP_SpawnMaterializer
{
	ref Resource m_Resource;

	override bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		return true;
	}

	override VDEP_ESpawnMaterializeOutcome Materialize(VDEP_SpawnRequest request,
		VDEP_SpawnResult result, out IEntity committedEntity)
	{
		committedEntity = null;
		VDEP_InfantryBatchBenchmarkContext context = VDEP_InfantryBatchBenchmarkContext.Cast(request.m_Context);
		if (!context || context.m_Trial.m_bClosed || !m_Resource)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		if (context.m_Member.m_Body && !context.m_Member.m_Body.IsDeleted())
		{
			context.m_Trial.m_iContractFailures++;
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(result.GetFacingYawPitchRoll(), params.Transform);
		params.Transform[3] = result.m_vPosition;
		int started = System.GetTickCount();
		IEntity body = GetGame().SpawnEntityPrefab(m_Resource, GetGame().GetWorld(), params);
		context.m_Trial.m_Metrics.m_iCreationMs += System.GetTickCount() - started;
		context.m_Trial.m_Metrics.m_iCreationCalls++;
		if (!body)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		if (!ChimeraCharacter.Cast(body))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(body);
			context.m_Trial.m_iContractFailures++;
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}
		AIControlComponent ai = AIControlComponent.Cast(body.FindComponent(AIControlComponent));
		if (ai)
			ai.DeactivateAI();
		context.m_Member.m_Body = body;
		context.m_Member.m_Result = result;
		context.m_Member.m_iCreatedFrame = GetGame().GetWorld().GetFrameNumber();
		context.m_Trial.m_iCreationSequence++;
		context.m_Member.m_iCreationSequence = context.m_Trial.m_iCreationSequence;
		committedEntity = body;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	override bool Rollback(VDEP_SpawnRequest request, VDEP_SpawnResult result, IEntity committedEntity)
	{
		VDEP_InfantryBatchBenchmarkContext context = VDEP_InfantryBatchBenchmarkContext.Cast(request.m_Context);
		if (!context || context.m_Member.m_Body != committedEntity)
			return false;
		context.m_Trial.m_Metrics.m_iRollbacks++;
		if (committedEntity && !committedEntity.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(committedEntity);
		context.m_Member.m_Body = null;
		context.m_Member.m_Result = null;
		return !committedEntity || committedEntity.IsDeleted();
	}
}

class VDEP_InfantryBatchBenchmarkObserver : VDEP_SpawnRequestObserver
{
	override void OnSpawnRequestStateChanged(int requestHandle, VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		VDEP_InfantryBatchBenchmarkContext context = VDEP_InfantryBatchBenchmarkContext.Cast(request.m_Context);
		if (context)
			context.m_Trial.Observe(context.m_Member, requestHandle, state, result);
	}
}

class VDEP_InfantryBatchBenchmarkParticipants : VDEP_SpawnParticipantProvider
{
	ref VDEP_InfantryBatchBenchmarkTrial m_Trial;

	override VDEP_ESpawnParticipantOutcome Collect(VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea, out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = new VDEP_SpawnParticipantSnapshot();
		if (!m_Trial || m_Trial.m_bClosed)
			return VDEP_ESpawnParticipantOutcome.FATAL;
		foreach (VDEP_InfantryBatchBenchmarkMember member : m_Trial.m_aMembers)
		{
			if (member.m_Body && !member.m_Body.IsDeleted())
				snapshot.m_aFriendlies.Insert(new VDEP_SpawnParticipant(member.m_Body,
					member.m_Body.GetOrigin(), 0.5, 0.25, request.m_sTeamKey));
		}
		PlayerController observer = GetGame().GetPlayerController();
		if (observer && observer.GetControlledEntity())
		{
			IEntity body = observer.GetControlledEntity();
			snapshot.m_aOccupants.Insert(new VDEP_SpawnParticipant(body, body.GetOrigin()));
		}
		return VDEP_ESpawnParticipantOutcome.READY;
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy/Benchmark", description: "Repeated real infantry waves; sweeps size and spacing, measures work and reports incomplete formations separately.")]
class VDEP_InfantryBatchBenchmarkComponentClass : SCR_BaseGameModeComponentClass
{
}

class VDEP_InfantryBatchBenchmarkComponent : SCR_BaseGameModeComponent
{
	[Attribute("VDEP_InfantryBenchmarkArena", UIWidgets.EditBox, "Arena with one benchmark zone per named-team group.", category: "VoroDeploy/Benchmark")]
	protected string m_sArenaEntityName;
	[Attribute("1 2 4 8 16 32", UIWidgets.EditBox, "Space-separated batch caps. Each must divide Wave Size exactly.", category: "VoroDeploy/Benchmark")]
	protected string m_sBatchSizes;
	[Attribute("1.5", UIWidgets.EditBox, "Space-separated neighbor distances, 0.5-3 metres. For a wider sweep use 0.5 1.5 3. Solo is measured once using the first distance.", category: "VoroDeploy/Benchmark")]
	protected string m_sNeighborDistances;
	[Attribute("", UIWidgets.EditBox, "Optional space-separated logical team keys to measure. Empty selects every benchmark zone.", category: "VoroDeploy/Benchmark")]
	protected string m_sScenarios;
	[Attribute("legacy", UIWidgets.EditBox, "Space-separated experimental strategies: legacy, deduplicated, distinct. Applies only in this benchmark.", category: "VoroDeploy/Benchmark")]
	protected string m_sRotationStrategies;
	[Attribute("32", UIWidgets.EditBox, "Same total infantry workload for every condition.", "1 128 1", category: "VoroDeploy/Benchmark")]
	protected int m_iWaveSize;
	// Command-line workload selection; no additional authoring controls.
	protected string m_sPacing = "frame";
	protected string m_sPlacement = "generated";
	protected bool m_bLogPositions;
	[Attribute("2", UIWidgets.EditBox, "Warm-up waves per condition, reported but excluded from summaries.", "1 20 1", category: "VoroDeploy/Benchmark")]
	protected int m_iWarmupWaves;
	[Attribute("20", UIWidgets.EditBox, "Measured waves per condition.", "1 200 1", category: "VoroDeploy/Benchmark")]
	protected int m_iMeasuredWaves;
	[Attribute("20", UIWidgets.EditBox, "Deadline per wave. Unfinished waves are recorded as timeouts, never discarded.", "5 120 1", category: "VoroDeploy/Benchmark")]
	protected int m_iTrialTimeoutSeconds;
	[Attribute("1000", UIWidgets.EditBox, "Quiet time after deleting a wave, excluded from measurements.", "500 10000 100", category: "VoroDeploy/Benchmark")]
	protected int m_iSettleMs;
	[Attribute("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", UIWidgets.ResourceNamePicker, "Real infantry used in every wave.", "et", category: "VoroDeploy/Benchmark")]
	protected ResourceName m_rCharacterPrefab;

	protected VDEP_InfantryBatchBenchmarkService m_Service;
	protected VDEP_InfantryBatchBenchmarkGeometry m_Geometry;
	protected ref VDEP_InfantryBatchBenchmarkMaterializer m_Materializer;
	protected ref VDEP_InfantryBatchBenchmarkObserver m_Observer;
	protected ref VDEP_InfantryBatchBenchmarkParticipants m_Participants;
	protected ref array<ref VDEP_InfantryBatchBenchmarkCondition> m_aConditions = {};
	protected ref array<IEntity> m_aRetiredBodies = {};
	protected ref VDEP_InfantryBatchBenchmarkTrial m_Trial;
	protected string m_sArenaKey;
	protected int m_iStartedTick;
	protected int m_iSequence;
	protected int m_iSessionId;
	protected int m_iInvalidTrials;
	protected int m_iPreviousFrameTick;
	protected bool m_bRunning;
	protected bool m_bSessionOpen;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!GetGame().InPlayMode() || !Replication.IsServer() || m_bRunning)
			return;
		m_bRunning = true;
		m_iStartedTick = System.GetTickCount();
		m_Service = VDEP_InfantryBatchBenchmarkService.Cast(GetOwner().FindComponent(VDEP_InfantryBatchBenchmarkService));
		m_Geometry = VDEP_InfantryBatchBenchmarkGeometry.Cast(GetOwner().FindComponent(VDEP_InfantryBatchBenchmarkGeometry));
		GetGame().GetCallqueue().CallLater(WaitForReady, 500, false);
	}

	protected void WaitForReady()
	{
		if (!m_bRunning)
			return;
		PlayerController observer = GetGame().GetPlayerController();
		bool observerReady = System.IsConsoleApp() || (observer && observer.GetControlledEntity());
		if (!m_Service || !m_Geometry || !m_Service.IsReady() || !observerReady)
		{
			if (System.GetTickCount() - m_iStartedTick >= 60000)
				Complete("readiness_timeout");
			else
				GetGame().GetCallqueue().CallLater(WaitForReady, 250, false);
			return;
		}
		IEntity arena = GetGame().GetWorld().FindEntityByName(m_sArenaEntityName);
		VDEP_SpawnArenaConfigurationComponent configuration;
		if (arena)
			configuration = VDEP_SpawnArenaConfigurationComponent.Cast(arena.FindComponent(VDEP_SpawnArenaConfigurationComponent));
		if (!configuration || !ApplyCommandLineSettings() || !BuildConditions(arena))
		{
			Complete("invalid_configuration");
			return;
		}
		m_sArenaKey = configuration.GetArenaKey();
		m_Materializer = new VDEP_InfantryBatchBenchmarkMaterializer();
		m_Materializer.m_Resource = Resource.Load(m_rCharacterPrefab);
		if (!m_Materializer.m_Resource || !m_Materializer.m_Resource.IsValid())
		{
			Complete("character_resource_missing");
			return;
		}
		m_Observer = new VDEP_InfantryBatchBenchmarkObserver();
		m_Participants = new VDEP_InfantryBatchBenchmarkParticipants();
		m_iPreviousFrameTick = System.GetTickCount();
		SetEventMask(GetOwner(), EntityEvent.FRAME);
		string started = string.Format("VDEP_BATCH_BENCH event=started schema=1 conditions=%1 waveSize=%2 warmups=%3 repetitions=%4 budget=%5 timeoutSeconds=%6 settleMs=%7 console=%8 timerResolutionMs=1 pacing=%9 serviceTimingVersion=2",
			m_aConditions.Count(), m_iWaveSize, m_iWarmupWaves, m_iMeasuredWaves,
			m_Service.GetPlanningResolutionBudget(), m_iTrialTimeoutSeconds, m_iSettleMs, System.IsConsoleApp(), m_sPacing);
		Print(started + " frameBatchLimit=" + m_Service.GetFramePacedBatchLimit() + " placement=" + m_sPlacement);
		GetGame().GetCallqueue().CallLater(StartNextTrial, m_iSettleMs, false);
	}

	protected bool ApplyCommandLineSettings()
	{
		string value;
		if (System.GetCLIParam("vdepBatchBenchPlacement", value))
			m_sPlacement = value;
		m_Geometry.m_bNarrowReference = m_sPlacement == "reference";
		m_Geometry.m_bLegacyDisc = m_sPlacement == "disc";
		m_bLogPositions = System.IsCLIParam("vdepBatchBenchPositions");
		if (System.GetCLIParam("vdepBatchBenchSizes", value))
			m_sBatchSizes = value;
		if (System.GetCLIParam("vdepBatchBenchSpacing", value))
			m_sNeighborDistances = value;
		if (System.GetCLIParam("vdepBatchBenchScenarios", value))
			m_sScenarios = value;
		if (System.GetCLIParam("vdepBatchBenchRotations", value))
			m_sRotationStrategies = value;
		if (System.GetCLIParam("vdepBatchBenchWaveSize", value))
			m_iWaveSize = value.ToInt();
		if (System.GetCLIParam("vdepBatchBenchPacing", value))
			m_sPacing = value;
		if (System.GetCLIParam("vdepBatchBenchWarmups", value))
			m_iWarmupWaves = value.ToInt();
		if (System.GetCLIParam("vdepBatchBenchSamples", value))
			m_iMeasuredWaves = value.ToInt();
		if (System.GetCLIParam("vdepBatchBenchTimeout", value))
			m_iTrialTimeoutSeconds = value.ToInt();
		if (System.GetCLIParam("vdepBatchBenchBudget", value))
		{
			if (!m_Service.ConfigureBenchmarkBudget(value.ToInt()))
				return false;
		}
		if (System.GetCLIParam("vdepBatchBenchFrameLimit", value))
			return m_Service.ConfigureFramePacedBatchLimit(value.ToInt());
		return true;
	}

	protected bool BuildConditions(IEntity arena)
	{
		if (m_sPlacement != "generated" && m_sPlacement != "reference" && m_sPlacement != "disc")
			return false;
		if (m_sPlacement == "reference" && (m_sScenarios != "narrow"
			|| m_sBatchSizes != "1" || m_sNeighborDistances != "1.5" || m_iWaveSize != 128))
			return false;
		if (m_sPacing != "frame" && m_sPacing != "ordinary")
			return false;
		if (m_iWaveSize < 1 || m_iWaveSize > 128 || m_iWarmupWaves < 1
			|| m_iWarmupWaves > 20 || m_iMeasuredWaves < 1 || m_iMeasuredWaves > 200
			|| m_iTrialTimeoutSeconds < 5 || m_iTrialTimeoutSeconds > 120
			|| m_iSettleMs < 500 || m_iSettleMs > 10000)
			return false;
		array<string> sizes = {};
		array<string> spacings = {};
		m_sBatchSizes.Split(" ", sizes, true);
		m_sNeighborDistances.Split(" ", spacings, true);
		array<int> counts = {};
		array<float> distances = {};
		array<string> scenarios = {};
		m_sScenarios.Split(" ", scenarios, true);
		array<string> strategies = {};
		m_sRotationStrategies.Split(" ", strategies, true);
		array<string> validatedStrategies = {};
		foreach (string strategy : strategies)
		{
			if ((strategy != "legacy" && strategy != "deduplicated" && strategy != "distinct")
				|| validatedStrategies.Find(strategy) >= 0)
				return false;
			validatedStrategies.Insert(strategy);
		}
		if (strategies.IsEmpty())
			return false;
		foreach (string sizeText : sizes)
		{
			int size = sizeText.ToInt();
			if (size < 1 || size > 32 || m_iWaveSize % size != 0 || counts.Find(size) >= 0)
				return false;
			counts.Insert(size);
		}
		foreach (string spacingText : spacings)
		{
			float spacing = spacingText.ToFloat();
			if (!VDEP_SpawnBatchMath.AreZoneSettingsValid(1, spacing) || distances.Find(spacing) >= 0)
				return false;
			distances.Insert(spacing);
		}
		if (counts.IsEmpty() || distances.IsEmpty())
			return false;
		IEntity child = arena.GetChildren();
		array<string> teams = {};
		while (child)
		{
			VDEP_TeamSpawnGroupEntity group = VDEP_TeamSpawnGroupEntity.Cast(child);
			if (group && group.IsEnabled() && (scenarios.IsEmpty() || scenarios.Find(group.GetTeamKey()) >= 0))
			{
				string reason;
				if (group.GetAffiliation() != VDEP_ESpawnAffiliation.NAMED_TEAM || !group.ValidateAuthoring(reason)
					|| teams.Find(group.GetTeamKey()) >= 0)
					return false;
				teams.Insert(group.GetTeamKey());
				VDEP_InfantryBatchBenchmarkZone zone = VDEP_InfantryBatchBenchmarkZone.Cast(group.GetChildren());
				if (!zone || zone.GetSibling())
					return false;
				foreach (int count : counts)
				{
					foreach (int spacingIndex, float distance : distances)
					{
						if (count == 1 && spacingIndex > 0)
							continue;
						foreach (string rotationStrategy : strategies)
						{
							VDEP_InfantryBatchBenchmarkCondition condition = new VDEP_InfantryBatchBenchmarkCondition();
							condition.m_Zone = zone;
							condition.m_sTeam = group.GetTeamKey();
							condition.m_iSize = count;
							condition.m_fSpacing = distance;
							condition.m_sRotationStrategy = rotationStrategy;
							m_aConditions.Insert(condition);
						}
					}
				}
			}
			child = child.GetSibling();
		}
		return !m_aConditions.IsEmpty() && (scenarios.IsEmpty() || scenarios.Count() == teams.Count());
	}

	protected void StartNextTrial()
	{
		if (!m_bRunning)
			return;
		foreach (IEntity retired : m_aRetiredBodies)
		{
			if (retired && !retired.IsDeleted())
			{
				Complete("cleanup_failed");
				return;
			}
		}
		m_aRetiredBodies.Clear();
		if (m_iSequence >= m_aConditions.Count() * (m_iWarmupWaves + m_iMeasuredWaves))
		{
			Complete("");
			return;
		}
		// Sweep every condition once per round, rotating the starting condition
		// each round to reduce fixed-order bias without reseeding game randomness.
		int round = m_iSequence / m_aConditions.Count();
		int index = (m_iSequence % m_aConditions.Count() + round) % m_aConditions.Count();
		m_Trial = new VDEP_InfantryBatchBenchmarkTrial();
		m_Trial.m_Condition = m_aConditions[index];
		m_Service.m_sRotationStrategy = m_Trial.m_Condition.m_sRotationStrategy;
		m_Trial.m_Condition.m_Zone.ApplyBenchmarkSettings(m_Trial.m_Condition.m_iSize, m_Trial.m_Condition.m_fSpacing);
		m_iSessionId++;
		VDEP_ESpawnFailure failure;
		if (!m_Service.OpenSession(m_sArenaKey, m_iSessionId, failure))
		{
			Complete("session_open_failed");
			return;
		}
		m_bSessionOpen = true;
		m_Service.m_Metrics = m_Trial.m_Metrics;
		m_Geometry.m_Metrics = m_Trial.m_Metrics;
		m_Participants.m_Trial = m_Trial;
		m_Trial.m_iStartedTick = System.GetTickCount();
		m_Trial.m_iStartedFrame = GetGame().GetWorld().GetFrameNumber();
		for (int ordinal = 0; ordinal < m_iWaveSize; ordinal++)
		{
			VDEP_InfantryBatchBenchmarkMember member = new VDEP_InfantryBatchBenchmarkMember();
			m_Trial.m_aMembers.Insert(member);
			VDEP_InfantryBatchBenchmarkContext context = new VDEP_InfantryBatchBenchmarkContext();
			context.m_Trial = m_Trial;
			context.m_Member = member;
			VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(string.Format("benchmark:%1", ordinal),
				m_sArenaKey, m_iSessionId, m_Trial.m_Condition.m_sTeam,
				VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
				m_Participants, m_Materializer, m_Observer);
			request.m_bPlayerSpawnRequest = true;
			if (m_sPacing == "frame")
				request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
			else
				request.m_ePacing = VDEP_ESpawnPacing.STANDARD;
			request.m_eTiming = VDEP_ESpawnTiming.STANDARD;
			request.m_sPhaseLabel = "infantry-benchmark";
			request.m_Context = context;
			int handle;
			if (!m_Service.Enqueue(request, handle, failure))
			{
				Complete("enqueue_failed");
				return;
			}
			member.m_iHandle = handle;
		}
		GetGame().GetCallqueue().CallLater(PollTrial, 50, false);
	}

	protected void PollTrial()
	{
		if (!m_bRunning || !m_Trial)
			return;
		bool finished = m_Trial.m_iTerminal == m_iWaveSize;
		bool timedOut = System.GetTickCount() - m_Trial.m_iStartedTick >= m_iTrialTimeoutSeconds * 1000;
		bool settling = m_bLogPositions && finished
			&& System.GetTickCount() - m_Trial.m_iLastTerminalTick < 1000;
		// Let the last creation frame finish so its full host frame is observed.
		if ((!finished || settling || GetGame().GetWorld().GetFrameNumber() <= m_Trial.m_iLastTerminalFrame + 1) && !timedOut)
		{
			GetGame().GetCallqueue().CallLater(PollTrial, 50, false);
			return;
		}
		string outcome = "full";
		if (!finished)
			outcome = "timeout";
		else if (m_Trial.m_iCommitted != m_iWaveSize)
			outcome = "failed";
		else if (m_Trial.m_iFullSizeMembers != m_iWaveSize)
			outcome = "fallback";
		if (m_Trial.m_Metrics.m_iServiceJobs == 0 || m_Trial.m_Metrics.m_iCentreSearches == 0
			|| m_Trial.m_Metrics.m_iCreationCalls < m_Trial.m_iCommitted)
			m_Trial.m_iContractFailures++;
		// Validate the instrumentation and group publication outside the timed
		// service jobs. Scanning peers inside callbacks would bias larger batches.
		int previousCommit = 0;
		foreach (VDEP_InfantryBatchBenchmarkMember member : m_Trial.m_aMembers)
		{
			if (!member.m_Result)
				continue;
			if (member.m_iCommitSequence <= previousCommit)
				m_Trial.m_iContractFailures++;
			previousCommit = member.m_iCommitSequence;
			SCR_CharacterControllerComponent controller;
			if (member.m_Body && !member.m_Body.IsDeleted())
				controller = SCR_CharacterControllerComponent.Cast(member.m_Body.FindComponent(SCR_CharacterControllerComponent));
			if (!controller || controller.GetLifeState() == ECharacterLifeState.DEAD)
				m_Trial.m_iContractFailures++;
			if (member.m_Result.m_iBatchSize <= 1)
				continue;
			int peers = 0;
			foreach (VDEP_InfantryBatchBenchmarkMember other : m_Trial.m_aMembers)
			{
				if (other.m_Result && other.m_Result.m_iBatchId == member.m_Result.m_iBatchId
					&& other.m_Body && !other.m_Body.IsDeleted()
					&& other.m_iCreatedFrame == member.m_iCreatedFrame
					&& other.m_iCreationSequence <= member.m_iPublicationSequence)
					peers++;
			}
			if (member.m_Result.m_iBatchId <= 0 || peers != member.m_Result.m_iBatchSize)
				m_Trial.m_iContractFailures++;
		}
		if (m_Trial.m_iContractFailures > 0)
		{
			outcome = "invalid";
			m_iInvalidTrials++;
		}
		LogTrial(outcome, finished);
		// Capture settled bodies outside measured service work. These witnesses
		// distinguish unsearched gaps from space fragmented by earlier spawns.
		if (m_bLogPositions)
		{
			foreach (VDEP_InfantryBatchBenchmarkMember placed : m_Trial.m_aMembers)
			{
				if (placed.m_Body && !placed.m_Body.IsDeleted() && placed.m_Result)
					PrintFormat("VDEP_BATCH_POSITION trial=%1 ordinal=%2 selected=%3 settled=%4",
						m_iSequence + 1, placed.m_iCommitSequence, placed.m_Result.m_vPosition, placed.m_Body.GetOrigin());
			}
			m_Geometry.ProbeNarrowGaps(m_iSequence + 1);
		}
		ReleaseTrial();
		m_iSequence++;
		GetGame().GetCallqueue().CallLater(StartNextTrial, m_iSettleMs, false);
	}

	protected void LogTrial(string outcome, bool finished)
	{
		VDEP_InfantryBatchBenchmarkMetrics m = m_Trial.m_Metrics;
		VDEP_InfantryBatchBenchmarkCondition c = m_Trial.m_Condition;
		int round = m_iSequence / m_aConditions.Count();
		int elapsed = System.GetTickCount() - m_Trial.m_iStartedTick;
		if (finished)
			elapsed = m_Trial.m_iLastTerminalTick - m_Trial.m_iStartedTick;
		string line = string.Format("VDEP_BATCH_BENCH event=trial schema=1 trial=%1 condition=%2 round=%3 warmup=%4 scenario=%5 size=%6 spacing=%7 waveSize=%8 outcome=%9",
			m_iSequence + 1, m_aConditions.Find(c), round + 1, round < m_iWarmupWaves,
			c.m_sTeam, c.m_iSize, c.m_fSpacing, m_iWaveSize, outcome);
		line += " placement=" + m_sPlacement;
		line += string.Format(" rotation=%1 geometricPhases=%2 seatPermutations=%3",
			c.m_sRotationStrategy, m.m_iGeometricPhases, m.m_iSeatPermutations);
		line += string.Format(" pacing=%1 admissionMs=%2 queueScanCalls=%3 queueScanRecords=%4",
			m_sPacing, m.m_iAdmissionMs, m.m_iQueueScanCalls, m.m_iQueueScanRecords);
		line += string.Format(" committed=%1 fullSizeMembers=%2 batches=%3 largestBatch=%4 deferred=%5 budgetDeferred=%6 latencyMs=%7 contractFailures=%8 budget=%9",
			m_Trial.m_iCommitted, m_Trial.m_iFullSizeMembers, m_Trial.m_iBatches, m_Trial.m_iLargestBatch,
			m_Trial.m_iDeferred, m_Trial.m_iBudgetDeferred, elapsed, m_Trial.m_iContractFailures,
			m_Service.GetPlanningResolutionBudget());
		line += string.Format(" serviceMs=%1 jobs=%2 maxJobMs=%3 maxFrameServiceMs=%4 planningMs=%5 finalValidationMs=%6 commitMs=%7 creationMs=%8 creationCalls=%9",
			m.m_iServiceMs, m.m_iServiceJobs, m.m_iMaximumJobMs, m.m_iMaximumFrameServiceMs,
			m.m_iPlanningMs, m.m_iFinalValidationMs, m.m_iCommitMs, m.m_iCreationMs, m.m_iCreationCalls);
		line += string.Format(" batchPasses=%1 prefixes=%2 formations=%3 rotationRetries=%4 centreSearches=%5 centreMs=%6 exactChecks=%7 exactMs=%8 rollbacks=%9",
			m.m_iBatchPasses, m.m_iPrefixAttempts, m.m_iFormationAttempts, m.m_iRotationRetries,
			m.m_iCentreSearches, m.m_iCentreMs, m.m_iExactChecks, m.m_iExactMs, m.m_iRollbacks);
		line += string.Format(" solverPhysicalChecks=%1 groundRejected=%2 containmentRejected=%3 occupancyRejected=%4 frames=%5 maxHostFrameMs=%6",
			m.m_iPhysicalChecks, m.m_iGroundRejected, m.m_iContainmentRejected, m.m_iOccupancyRejected,
			m.m_iFrames, m.m_fMaximumFrameMs);
		PrintFormat("%1", line);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		int now = System.GetTickCount();
		int frameMs = now - m_iPreviousFrameTick;
		m_iPreviousFrameTick = now;
		if (!m_Trial || m_Trial.m_bClosed || GetGame().GetWorld().GetFrameNumber() <= m_Trial.m_iStartedFrame)
			return;
		m_Trial.m_Metrics.m_iFrames++;
		m_Trial.m_Metrics.m_fMaximumFrameMs = Math.Max(m_Trial.m_Metrics.m_fMaximumFrameMs, frameMs);
	}

	protected void ReleaseTrial()
	{
		if (m_Trial)
			m_Trial.m_bClosed = true;
		if (m_Service)
			m_Service.m_Metrics = null;
		if (m_Geometry)
		{
			m_Geometry.m_Metrics = null;
			m_Geometry.ClearProbe();
		}
		if (m_bSessionOpen && m_Service)
			m_Service.CloseSession(m_sArenaKey, m_iSessionId);
		m_bSessionOpen = false;
		if (m_Trial)
		{
			foreach (VDEP_InfantryBatchBenchmarkMember member : m_Trial.m_aMembers)
			{
				if (member.m_Body && !member.m_Body.IsDeleted())
				{
					m_aRetiredBodies.Insert(member.m_Body);
					SCR_EntityHelper.DeleteEntityAndChildren(member.m_Body);
				}
			}
		}
		if (m_Participants)
			m_Participants.m_Trial = null;
		m_Trial = null;
	}

	protected void Complete(string reason)
	{
		string result = "complete";
		if (!reason.IsEmpty() || m_iInvalidTrials > 0)
			result = "invalid";
		PrintFormat("VDEP_BATCH_BENCH event=complete schema=1 result=%1 trials=%2 invalidTrials=%3 reason=%4",
			result, m_iSequence, m_iInvalidTrials, reason);
		Cleanup();
	}

	protected void Cleanup()
	{
		m_bRunning = false;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(WaitForReady);
			GetGame().GetCallqueue().Remove(StartNextTrial);
			GetGame().GetCallqueue().Remove(PollTrial);
		}
		ReleaseTrial();
		foreach (VDEP_InfantryBatchBenchmarkCondition condition : m_aConditions)
		{
			if (condition.m_Zone && !condition.m_Zone.IsDeleted())
				condition.m_Zone.RestoreBenchmarkSettings();
		}
		m_aConditions.Clear();
		m_iSequence = 0;
		m_iInvalidTrials = 0;
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void OnGameEnd()
	{
		Cleanup();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		Cleanup();
		super.OnDelete(owner);
	}
}
