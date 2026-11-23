// Attended, loaded-world validation: the real queue and ground queries create
// real infantry. No forced worker ticks, precomputed placements, or stand-ins.
class VDEP_InfantryBatchValidationMember
{
	int m_iOrdinal;
	int m_iHandle;
	int m_iCreatedFrame = -1;
	bool m_bTerminal;
	bool m_bCommitted;
	IEntity m_Body;
	vector m_vCreatedPosition;
	vector m_vCreatedForward;
	ref VDEP_SpawnResult m_Result;
}

class VDEP_InfantryBatchValidationCase
{
	string m_sTeamKey;
	ref VDEP_PlayAreaPolylineEntity m_Area;
	ref array<ref VDEP_InfantryBatchValidationMember> m_aMembers = {};
	VDEP_ESpawnTiming m_eTiming;
	int m_iBatchSize;
	float m_fRequestedSpacing;
	float m_fEffectiveSpacing;
	float m_fRadius;
	vector m_vSoloFacing;
	vector m_vCentre;
	int m_iCommittedCount;
	int m_iTerminalCount;
	int m_iLastCommitTick;
	int m_iFailures;
	bool m_bVerified;
	bool m_bStopped;

	void Check(bool condition, string checkName, int member = -1)
	{
		if (condition)
			return;
		m_iFailures++;
		PrintFormat("VDEP_INFANTRY_BATCH_TEST event=check result=fail team=%1 check=%2 member=%3",
			m_sTeamKey, checkName, member, level: LogLevel.ERROR);
	}

	void Observe(VDEP_InfantryBatchValidationMember member, int handle,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		if (m_bStopped || state == VDEP_ESpawnRequestState.QUEUED
			|| state == VDEP_ESpawnRequestState.DEFERRED)
			return;
		Check(!member.m_bTerminal, "one_terminal_callback", member.m_iOrdinal);
		if (member.m_bTerminal)
			return;
		member.m_bTerminal = true;
		m_iTerminalCount++;
		Check(handle == member.m_iHandle, "request_identity", member.m_iOrdinal);
		Check(state == VDEP_ESpawnRequestState.COMMITTED, "request_committed", member.m_iOrdinal);
		if (state != VDEP_ESpawnRequestState.COMMITTED)
		{
			if (result)
				PrintFormat("VDEP_INFANTRY_BATCH_TEST event=terminal_failure team=%1 failure=%2 detail=%3",
					m_sTeamKey, result.m_eFailure, result.m_sDetail, level: LogLevel.ERROR);
			return;
		}
		member.m_bCommitted = true;
		Check(member.m_iOrdinal == m_iCommittedCount, "fifo_commit_order", member.m_iOrdinal);
		m_iCommittedCount++;
		m_iLastCommitTick = System.GetTickCount();
		Check(result && result == member.m_Result, "materialized_result_published", member.m_iOrdinal);
		if (!result)
			return;
		int expectedSize = 1;
		if (member.m_iOrdinal < m_iBatchSize)
			expectedSize = m_iBatchSize;
		Check(result.m_iBatchSize == expectedSize, "zone_batch_cap_and_full_prefix", member.m_iOrdinal);
		Check(result.m_bTeamSpawnAreaApplied && !result.m_bOverallCapacityFallbackApplied
			&& result.m_sTeamSpawnRegionKey == "region_1"
			&& result.m_sTeamKey == m_sTeamKey && result.m_eTiming == m_eTiming
			&& result.m_ePositionSource == VDEP_ESpawnPositionSource.GENERATED,
			"authored_zone_route", member.m_iOrdinal);
		if (expectedSize > 1)
		{
			Check(result.m_iBatchId > 0 && result.m_iBatchIndex == member.m_iOrdinal,
				"batch_identity_and_index", member.m_iOrdinal);
			// At the first public commit the whole prefix must already exist.
			// Merely receiving N successful solo callbacks cannot satisfy this.
			for (int i = 0; i < m_iBatchSize; i++)
			{
				VDEP_InfantryBatchValidationMember peer = m_aMembers[i];
				Check(peer.m_Body && !peer.m_Body.IsDeleted() && peer.m_Result
					&& peer.m_Result.m_iBatchId == result.m_iBatchId
					&& peer.m_iCreatedFrame == member.m_iCreatedFrame,
					"whole_batch_exists_in_one_frame_before_publication", i);
			}
		}
	}

	void Verify()
	{
		m_bVerified = true;
		Check(m_iCommittedCount == m_aMembers.Count(), "all_requests_committed");
		m_Area.BeginQuery();
		m_vCentre = vector.Zero;
		for (int i = 0; i < m_iBatchSize; i++)
			m_vCentre += m_aMembers[i].m_vCreatedPosition;
		m_vCentre = m_vCentre / m_iBatchSize;
		foreach (VDEP_InfantryBatchValidationMember member : m_aMembers)
		{
			int ordinal = member.m_iOrdinal;
			bool exists = member.m_bCommitted && member.m_Result
				&& ChimeraCharacter.Cast(member.m_Body) && !member.m_Body.IsDeleted();
			Check(exists, "live_infantry_body", ordinal);
			if (!exists)
				continue;
			SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(
				member.m_Body.FindComponent(SCR_CharacterControllerComponent));
			Check(controller && controller.GetLifeState() != ECharacterLifeState.DEAD,
				"survives_creation", ordinal);
			vector position = member.m_Body.GetOrigin();
			Check(vector.DistanceXZ(member.m_vCreatedPosition, member.m_Result.m_vPosition) <= 0.05,
				"created_at_service_position", ordinal);
			Check(vector.DistanceXZ(position, member.m_vCreatedPosition) <= 0.1,
				"position_retained_after_one_second", ordinal);
			Check(m_Area.Contains(position) && m_Area.DistanceToEdge(position) >= 0.70,
				"body_clearance_inside_zone", ordinal);
			vector facing = m_vSoloFacing;
			if (ordinal < m_iBatchSize && m_iBatchSize > 1)
			{
				facing = m_vCentre - member.m_vCreatedPosition;
				Check(Math.AbsFloat(vector.DistanceXZ(member.m_vCreatedPosition, m_vCentre) - m_fRadius) <= 0.05,
					"regular_ring_radius", ordinal);
				VDEP_InfantryBatchValidationMember next = m_aMembers[(ordinal + 1) % m_iBatchSize];
				Check(Math.AbsFloat(vector.DistanceXZ(member.m_vCreatedPosition, next.m_vCreatedPosition)
					- m_fEffectiveSpacing) <= 0.05, "neighbor_spacing", ordinal);
			}
			vector transform[4];
			member.m_Body.GetTransform(transform);
			Check(FacingMatches(member.m_Result.m_vFacingDirection, facing), "service_facing", ordinal);
			Check(FacingMatches(member.m_vCreatedForward, facing), "body_facing_at_creation", ordinal);
			Check(FacingMatches(transform[2], facing), "body_facing_after_one_second", ordinal);
			for (int other = ordinal + 1; other < m_aMembers.Count(); other++)
			{
				IEntity otherBody = m_aMembers[other].m_Body;
				if (otherBody && !otherBody.IsDeleted())
					Check(vector.DistanceXZ(position, otherBody.GetOrigin()) >= 1.20, "no_body_overlap", ordinal);
			}
		}
		if (m_iBatchSize > 1)
			Check(m_Area.Contains(m_vCentre) && m_Area.DistanceToEdge(m_vCentre) + 0.05 >= m_fRadius + 0.75,
				"whole_ring_clearance_inside_zone");
		string verdict = "pass";
		if (m_iFailures > 0)
			verdict = "fail";
		PrintFormat("VDEP_INFANTRY_BATCH_TEST event=case_complete result=%1 team=%2 batchSize=%3 committed=%4 requestedSpacing=%5 effectiveSpacing=%6 ringDiameter=%7 failures=%8",
			verdict, m_sTeamKey, m_iBatchSize, m_iCommittedCount, m_fRequestedSpacing,
			m_fEffectiveSpacing, m_fRadius * 2, m_iFailures);
	}

	protected bool FacingMatches(vector actual, vector expected)
	{
		actual[1] = 0;
		expected[1] = 0;
		if (actual.Length() < 0.001 || expected.Length() < 0.001)
			return false;
		actual.Normalize();
		expected.Normalize();
		return vector.Dot(actual, expected) >= 0.9961947; // Five degrees.
	}
}

class VDEP_InfantryBatchValidationContext : VDEP_SpawnScenarioContext
{
	ref VDEP_InfantryBatchValidationCase m_Case;
	ref VDEP_InfantryBatchValidationMember m_Member;
}

class VDEP_InfantryBatchValidationMaterializer : VDEP_SpawnMaterializer
{
	ref Resource m_CharacterResource;

	override bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		return true;
	}

	override VDEP_ESpawnMaterializeOutcome Materialize(VDEP_SpawnRequest request,
		VDEP_SpawnResult result, out IEntity committedEntity)
	{
		committedEntity = null;
		VDEP_InfantryBatchValidationContext context = VDEP_InfantryBatchValidationContext.Cast(request.m_Context);
		if (!context || context.m_Case.m_bStopped || !m_CharacterResource)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		if (context.m_Member.m_Body && !context.m_Member.m_Body.IsDeleted())
		{
			context.m_Case.Check(false, "one_body_per_request", context.m_Member.m_iOrdinal);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(result.GetFacingYawPitchRoll(), params.Transform);
		params.Transform[3] = result.m_vPosition;
		IEntity body = GetGame().SpawnEntityPrefab(m_CharacterResource, GetGame().GetWorld(), params);
		if (!body)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		if (!ChimeraCharacter.Cast(body))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(body);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}
		// These are unpossessed infantry for inspection, without AI movement.
		// Never parent, teleport, or rotate them after their initial creation.
		AIControlComponent ai = AIControlComponent.Cast(body.FindComponent(AIControlComponent));
		if (ai)
			ai.DeactivateAI();
		VDEP_InfantryBatchValidationMember member = context.m_Member;
		member.m_Body = body;
		member.m_Result = result;
		member.m_vCreatedPosition = body.GetOrigin();
		vector transform[4];
		body.GetTransform(transform);
		member.m_vCreatedForward = transform[2];
		member.m_iCreatedFrame = GetGame().GetWorld().GetFrameNumber();
		committedEntity = body;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	override bool Rollback(VDEP_SpawnRequest request, VDEP_SpawnResult result, IEntity committedEntity)
	{
		VDEP_InfantryBatchValidationContext context = VDEP_InfantryBatchValidationContext.Cast(request.m_Context);
		if (!context || context.m_Member.m_Body != committedEntity)
			return false;
		if (committedEntity && !committedEntity.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(committedEntity);
		context.m_Member.m_Body = null;
		context.m_Member.m_Result = null;
		context.m_Member.m_iCreatedFrame = -1;
		return !committedEntity || committedEntity.IsDeleted();
	}
}

class VDEP_InfantryBatchValidationObserver : VDEP_SpawnRequestObserver
{
	override void OnSpawnRequestStateChanged(int requestHandle, VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state, VDEP_SpawnResult result)
	{
		VDEP_InfantryBatchValidationContext context = VDEP_InfantryBatchValidationContext.Cast(request.m_Context);
		if (context)
			context.m_Case.Observe(context.m_Member, requestHandle, state, result);
	}
}

class VDEP_InfantryBatchValidationParticipants : VDEP_SpawnParticipantProvider
{
	VDEP_InfantryBatchValidationComponent m_Runner;

	override VDEP_ESpawnParticipantOutcome Collect(VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea, out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = new VDEP_SpawnParticipantSnapshot();
		if (!m_Runner)
			return VDEP_ESpawnParticipantOutcome.FATAL;
		m_Runner.CollectBodies(request, snapshot);
		return VDEP_ESpawnParticipantOutcome.READY;
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy/Validation", description: "Spawns and measures real infantry batches in an isolated test arena, retaining the bodies for inspection.")]
class VDEP_InfantryBatchValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class VDEP_InfantryBatchValidationComponent : SCR_BaseGameModeComponent
{
	[Attribute("VDEP_InfantryBatchArena", UIWidgets.EditBox, "Arena entity. Each named-team child must contain exactly one zone.", category: "VoroDeploy/Validation")]
	protected string m_sArenaEntityName;

	[Attribute("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", UIWidgets.ResourceNamePicker, "Real infantry prefab used for all test subjects.", "et", category: "VoroDeploy/Validation")]
	protected ResourceName m_rCharacterPrefab;

	[Attribute("60", UIWidgets.EditBox, "Bounded wait for readiness, then for all spawn requests, in seconds.", "10 180 1", category: "VoroDeploy/Validation")]
	protected int m_iTimeoutSeconds;

	protected VDEP_SpawnServiceComponent m_Service;
	protected string m_sArenaKey;
	protected ref array<ref VDEP_InfantryBatchValidationCase> m_aCases = {};
	protected ref VDEP_InfantryBatchValidationMaterializer m_Materializer;
	protected ref VDEP_InfantryBatchValidationParticipants m_Participants;
	protected ref VDEP_InfantryBatchValidationObserver m_Observer;
	protected int m_iStartedAtTick;
	protected bool m_bRunning;
	protected bool m_bSessionOpen;
	protected bool m_bCompleted;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!GetGame().InPlayMode() || !Replication.IsServer() || m_bRunning)
			return;
		m_bRunning = true;
		m_iStartedAtTick = System.GetTickCount();
		m_Service = VDEP_SpawnServiceComponent.Cast(GetOwner().FindComponent(VDEP_SpawnServiceComponent));
		GetGame().GetCallqueue().CallLater(WaitForReady, 500, false);
	}

	protected void WaitForReady()
	{
		if (!m_bRunning)
			return;
		PlayerController observer = GetGame().GetPlayerController();
		bool observerReady = System.IsConsoleApp() || (observer && observer.GetControlledEntity());
		if (!m_Service || !m_Service.IsReady() || !observerReady)
		{
			if (System.GetTickCount() - m_iStartedAtTick >= m_iTimeoutSeconds * 1000)
				Complete("service_or_observer_readiness_timeout");
			else
				GetGame().GetCallqueue().CallLater(WaitForReady, 250, false);
			return;
		}
		IEntity arena = GetGame().GetWorld().FindEntityByName(m_sArenaEntityName);
		VDEP_SpawnArenaConfigurationComponent configuration;
		if (arena)
			configuration = VDEP_SpawnArenaConfigurationComponent.Cast(arena.FindComponent(VDEP_SpawnArenaConfigurationComponent));
		if (!configuration || !BuildCases(arena))
		{
			Complete("invalid_test_arena");
			return;
		}
		m_sArenaKey = configuration.GetArenaKey();
		m_Materializer = new VDEP_InfantryBatchValidationMaterializer();
		m_Materializer.m_CharacterResource = Resource.Load(m_rCharacterPrefab);
		if (!m_Materializer.m_CharacterResource || !m_Materializer.m_CharacterResource.IsValid())
		{
			Complete("character_resource_missing");
			return;
		}
		VDEP_ESpawnFailure failure;
		if (!m_Service.OpenSession(m_sArenaKey, 1, failure))
		{
			Complete("session_open_failed");
			return;
		}
		m_bSessionOpen = true;
		m_Participants = new VDEP_InfantryBatchValidationParticipants();
		m_Participants.m_Runner = this;
		m_Observer = new VDEP_InfantryBatchValidationObserver();
		if (!System.IsConsoleApp())
			SetEventMask(GetOwner(), EntityEvent.FRAME);
		PrintFormat("VDEP_INFANTRY_BATCH_TEST event=started cases=%1", m_aCases.Count());
		// Leave the observer time to see the empty areas before the live queue runs.
		GetGame().GetCallqueue().CallLater(SubmitRequests, 2000, false);
	}

	protected bool BuildCases(IEntity arena)
	{
		IEntity child = arena.GetChildren();
		while (child)
		{
			VDEP_TeamSpawnGroupEntity group = VDEP_TeamSpawnGroupEntity.Cast(child);
			if (group && group.IsEnabled())
			{
				string reason;
				if (group.GetAffiliation() != VDEP_ESpawnAffiliation.NAMED_TEAM || !group.ValidateAuthoring(reason))
					return false;
				VDEP_TeamSpawnRegionEntity zone = VDEP_TeamSpawnRegionEntity.Cast(group.GetChildren());
				if (!zone || zone.GetSibling())
					return false;
				VDEP_InfantryBatchValidationCase testCase = new VDEP_InfantryBatchValidationCase();
				testCase.m_sTeamKey = group.GetTeamKey();
				testCase.m_iBatchSize = zone.GetMaximumBatchSize();
				testCase.m_fRequestedSpacing = zone.GetBatchNeighborDistance();
				// Independent measurement expectations, not the formation helper.
				testCase.m_fEffectiveSpacing = Math.Max(testCase.m_fRequestedSpacing, 1.25);
				if (testCase.m_iBatchSize > 1)
					testCase.m_fRadius = testCase.m_fEffectiveSpacing / (2 * Math.Sin(Math.PI / testCase.m_iBatchSize));
				testCase.m_vSoloFacing = zone.GetSpawnFacingDirection();
				testCase.m_Area = new VDEP_PlayAreaPolylineEntity();
				testCase.m_Area.ConfigureForEntity(zone);
				testCase.m_Area.BeginQuery();
				testCase.m_vCentre = testCase.m_Area.GetCentre();
				// Exercise standard and round-start requests in the same run.
				if (m_aCases.Count() % 2 == 1)
					testCase.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
				m_aCases.Insert(testCase);
			}
			child = child.GetSibling();
		}
		return !m_aCases.IsEmpty();
	}

	protected void SubmitRequests()
	{
		if (!m_bRunning)
			return;
		m_iStartedAtTick = System.GetTickCount();
		foreach (VDEP_InfantryBatchValidationCase testCase : m_aCases)
		{
			// The extra request must drain as a solo after the full FIFO prefix.
			for (int ordinal = 0; ordinal <= testCase.m_iBatchSize; ordinal++)
			{
				VDEP_InfantryBatchValidationMember member = new VDEP_InfantryBatchValidationMember();
				member.m_iOrdinal = ordinal;
				testCase.m_aMembers.Insert(member);
				VDEP_InfantryBatchValidationContext context = new VDEP_InfantryBatchValidationContext();
				context.m_Case = testCase;
				context.m_Member = member;
				VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
					string.Format("infantry:%1:%2", testCase.m_sTeamKey, ordinal), m_sArenaKey, 1,
					testCase.m_sTeamKey, VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
					m_Participants, m_Materializer, m_Observer);
				request.m_bPlayerSpawnRequest = true;
				request.m_eTiming = testCase.m_eTiming;
				request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
				request.m_Context = context;
				int handle;
				VDEP_ESpawnFailure failure;
				if (!m_Service.Enqueue(request, handle, failure))
				{
					testCase.Check(false, "enqueue", ordinal);
					Complete("enqueue_failed");
					return;
				}
				member.m_iHandle = handle;
			}
		}
		GetGame().GetCallqueue().CallLater(PollResults, 100, false);
	}

	void CollectBodies(VDEP_SpawnRequest request, VDEP_SpawnParticipantSnapshot snapshot)
	{
		foreach (VDEP_InfantryBatchValidationCase testCase : m_aCases)
		{
			foreach (VDEP_InfantryBatchValidationMember member : testCase.m_aMembers)
			{
				if (!member.m_Body || member.m_Body.IsDeleted())
					continue;
				VDEP_SpawnParticipant participant = new VDEP_SpawnParticipant(
					member.m_Body, member.m_Body.GetOrigin(), 0.5, 0.25, testCase.m_sTeamKey);
				if (testCase.m_sTeamKey == request.m_sTeamKey)
					snapshot.m_aFriendlies.Insert(participant);
				else
					snapshot.m_aOccupants.Insert(participant);
			}
		}
		PlayerController observer = GetGame().GetPlayerController();
		if (observer && observer.GetControlledEntity())
		{
			IEntity body = observer.GetControlledEntity();
			snapshot.m_aOccupants.Insert(new VDEP_SpawnParticipant(body, body.GetOrigin()));
		}
	}

	protected void PollResults()
	{
		if (!m_bRunning)
			return;
		bool finished = true;
		int now = System.GetTickCount();
		foreach (VDEP_InfantryBatchValidationCase testCase : m_aCases)
		{
			if (!testCase.m_bVerified && testCase.m_iTerminalCount == testCase.m_aMembers.Count()
				&& now - testCase.m_iLastCommitTick >= 1000)
				testCase.Verify();
			if (!testCase.m_bVerified)
				finished = false;
		}
		if (finished)
			Complete("");
		else if (now - m_iStartedAtTick >= m_iTimeoutSeconds * 1000)
			Complete("spawn_timeout");
		else
			GetGame().GetCallqueue().CallLater(PollResults, 100, false);
	}

	protected void Complete(string failureReason)
	{
		if (m_bCompleted)
			return;
		m_bCompleted = true;
		m_bRunning = false;
		int failures;
		int bodies;
		foreach (VDEP_InfantryBatchValidationCase testCase : m_aCases)
		{
			if (!testCase.m_bVerified)
				testCase.Check(false, "case_incomplete");
			testCase.m_bStopped = true;
			failures += testCase.m_iFailures;
			bodies += testCase.m_iCommittedCount;
		}
		if (!failureReason.IsEmpty())
			failures++;
		string verdict = "pass";
		LogLevel level = LogLevel.NORMAL;
		if (failures > 0 || m_aCases.IsEmpty())
		{
			verdict = "fail";
			level = LogLevel.ERROR;
		}
		CloseSession();
		PrintFormat("VDEP_INFANTRY_BATCH_TEST event=complete result=%1 cases=%2 bodies=%3 failures=%4 reason=%5",
			verdict, m_aCases.Count(), bodies, failures, failureReason, level: level);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		foreach (VDEP_InfantryBatchValidationCase testCase : m_aCases)
		{
			int color = ARGB(255, 255, 210, 70);
			string verdict = "WAITING";
			if (testCase.m_iFailures > 0)
			{
				color = ARGB(255, 255, 80, 80);
				verdict = "FAIL";
			}
			else if (testCase.m_bVerified)
			{
				color = ARGB(255, 80, 230, 110);
				verdict = "PASS";
			}
			float diameter = testCase.m_fRadius * 2;
			string label = string.Format("%1: %2\nBatch %3 + one solo | Neighbors %4 m (effective %5 m)\nRing diameter %6 m | Committed %7/%8",
				testCase.m_sTeamKey, verdict, testCase.m_iBatchSize, testCase.m_fRequestedSpacing.ToString(-1, 2),
				testCase.m_fEffectiveSpacing.ToString(-1, 2), diameter.ToString(-1, 2),
				testCase.m_iCommittedCount, testCase.m_iBatchSize + 1);
			DebugTextWorldSpace.Create(GetGame().GetWorld(), label,
				DebugTextFlags.ONCE | DebugTextFlags.CENTER, testCase.m_vCentre[0],
				testCase.m_vCentre[1] + 2.5, testCase.m_vCentre[2], 14, color, 0xB0000000);
			if (testCase.m_bVerified && testCase.m_iBatchSize > 1)
				Shape.CreateCircle(color, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER,
					testCase.m_vCentre + Vector(0, 0.1, 0), testCase.m_fRadius, 64);
			foreach (VDEP_InfantryBatchValidationMember member : testCase.m_aMembers)
			{
				if (!member.m_Body || member.m_Body.IsDeleted())
					continue;
				vector transform[4];
				member.m_Body.GetTransform(transform);
				vector start = transform[3] + Vector(0, 0.15, 0);
				Shape.CreateArrow(start, start + transform[2], 0.15, color, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER);
			}
		}
	}

	protected void CloseSession()
	{
		if (m_bSessionOpen && m_Service)
			m_Service.CloseSession(m_sArenaKey, 1);
		m_bSessionOpen = false;
	}

	protected void Cleanup()
	{
		m_bRunning = false;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(WaitForReady);
			GetGame().GetCallqueue().Remove(SubmitRequests);
			GetGame().GetCallqueue().Remove(PollResults);
		}
		foreach (VDEP_InfantryBatchValidationCase testCase : m_aCases)
			testCase.m_bStopped = true;
		CloseSession();
		foreach (VDEP_InfantryBatchValidationCase testCase : m_aCases)
		{
			foreach (VDEP_InfantryBatchValidationMember member : testCase.m_aMembers)
			{
				if (member.m_Body && !member.m_Body.IsDeleted())
					SCR_EntityHelper.DeleteEntityAndChildren(member.m_Body);
			}
		}
		m_aCases.Clear();
		if (m_Participants)
			m_Participants.m_Runner = null;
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
