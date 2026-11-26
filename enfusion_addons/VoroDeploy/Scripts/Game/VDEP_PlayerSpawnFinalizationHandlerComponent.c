class VDEP_PlayerSpawnMaterializer : VDEP_SpawnMaterializer
{
	protected ref VDEP_PlayerSpawnDeploymentRecord m_Record;

	void VDEP_PlayerSpawnMaterializer(
		VDEP_PlayerSpawnDeploymentRecord record)
	{
		m_Record = record;
	}

	override VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!m_Record || m_Record.IsTerminal()
			|| !request || request.m_SubjectEntity != m_Record.m_Entity
			|| !m_Record.m_Entity || m_Record.m_Entity.IsDeleted()
			|| !m_Record.m_OriginalMaterializer)
		{
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		IEntity consumerEntity;
		VDEP_ESpawnMaterializeOutcome outcome =
			m_Record.m_OriginalMaterializer.Materialize(
				request,
				result,
				consumerEntity
			);
		if (outcome != VDEP_ESpawnMaterializeOutcome.COMMITTED)
		{
			committedEntity = consumerEntity;
			return outcome;
		}

		if (!consumerEntity || consumerEntity.IsDeleted()
			|| consumerEntity != m_Record.m_Entity)
		{
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		committedEntity = consumerEntity;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	override bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		return m_Record && m_Record.m_OriginalMaterializer
			&& m_Record.m_OriginalMaterializer.SupportsBatchRollback(request);
	}

	override bool Rollback(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		IEntity committedEntity)
	{
		if (!m_Record || !m_Record.m_OriginalMaterializer)
			return false;
		return m_Record.m_OriginalMaterializer.Rollback(
			request,
			result,
			committedEntity
		);
	}
}

class VDEP_PlayerSpawnObserver : VDEP_SpawnRequestObserver
{
	protected VDEP_PlayerSpawnFinalizationHandlerComponent m_Owner;
	protected ref VDEP_PlayerSpawnDeploymentRecord m_Record;

	void VDEP_PlayerSpawnObserver(
		VDEP_PlayerSpawnFinalizationHandlerComponent owner,
		VDEP_PlayerSpawnDeploymentRecord record)
	{
		m_Owner = owner;
		m_Record = record;
	}

	override void OnSpawnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (m_Owner && m_Record)
		{
			m_Owner.OnDeploymentRequestStateChanged(
				m_Record,
				requestHandle,
				request,
				state,
				result
			);
		}
		if (m_Record && m_Record.m_OriginalObserver)
		{
			m_Record.m_OriginalObserver.OnSpawnRequestStateChanged(
				requestHandle,
				request,
				state,
				result
			);
		}
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy", description: "Opt-in spawn-point handler that places an engine-created player through VoroDeploy before possession.")]
class VDEP_PlayerSpawnFinalizationHandlerComponentClass :
	SCR_SpawnPointSpawnHandlerComponentClass
{
}

class VDEP_PlayerSpawnFinalizationHandlerComponent :
	SCR_SpawnPointSpawnHandlerComponent
{
	[Attribute("60000", UIWidgets.EditBox, "Maximum time from engine entity creation to safe finalization, in milliseconds.", "5000 120000 1000", category: "VoroDeploy/Player Spawn")]
	protected int m_iFinalizationTimeoutMs;

	[Attribute("100", UIWidgets.EditBox, "Retry interval while the consumer cannot yet build placement policy, in milliseconds.", "50 5000 50", category: "VoroDeploy/Player Spawn")]
	protected int m_iProviderRetryIntervalMs;

	[Attribute("1", UIWidgets.EditBox, "Authority frames required after VoroDeploy commit before destination preload.", "1 10 1", category: "VoroDeploy/Player Spawn")]
	protected int m_iSettleFrames;

	[Attribute("0.25", UIWidgets.EditBox, "Maximum horizontal transform error at finalization, in metres.", "0.01 5 0.01", category: "VoroDeploy/Player Spawn")]
	protected float m_fHorizontalTolerance;

	[Attribute("0.5", UIWidgets.EditBox, "Maximum vertical transform error at finalization, in metres.", "0.01 5 0.01", category: "VoroDeploy/Player Spawn")]
	protected float m_fVerticalTolerance;

	protected IEntity m_Owner;
	protected bool m_bAuthority;
	protected bool m_bDiagnostics;
	protected bool m_bWatchdogScheduled;
	protected int m_iNextGeneration;
	protected VDEP_SpawnServiceComponent m_SpawnService;
	protected ref VDEP_PlayerSpawnRequestProvider m_RequestProvider;
	protected ref map<int, ref VDEP_PlayerSpawnDeploymentRecord> m_mRecords =
		new map<int, ref VDEP_PlayerSpawnDeploymentRecord>();

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		RplComponent replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_bAuthority = !replication || !replication.IsProxy();
		m_bDiagnostics = m_bAuthority
			&& System.IsCLIParam("vdepPlayerSpawn");
		m_SpawnService = VDEP_SpawnServiceComponent.Cast(
			owner.FindComponent(VDEP_SpawnServiceComponent)
		);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Watchdog);
		CancelAll("handler_deleted", true);
		super.OnDelete(owner);
	}

	bool ConfigureRequestProvider(
		VDEP_PlayerSpawnRequestProvider requestProvider)
	{
		if (!m_bAuthority || !requestProvider || m_RequestProvider
			|| !m_mRecords.IsEmpty())
		{
			Print(
				"VDEP_PLAYER_SPAWN event=provider_configuration_rejected",
				LogLevel.ERROR
			);
			return false;
		}
		m_RequestProvider = requestProvider;
		LogSimple("provider_configured", null, "ready");
		return true;
	}

	bool IsPlayerSpawnPending(int playerId, IEntity entity)
	{
		// A terminal record can never finalize: its provider already received
		// OnPlayerSpawnFailed and only janitorial cleanup remains. Reporting it
		// as pending would make consumers wait for a finalization callback that
		// cannot arrive.
		VDEP_PlayerSpawnDeploymentRecord record;
		return m_mRecords.Find(playerId, record)
			&& record && record.Matches(playerId, entity)
			&& !record.IsTerminal()
			&& record.m_eState
				!= VDEP_EPlayerSpawnDeploymentState.FINALIZED;
	}

	bool IsPlayerSpawnPending(int playerId)
	{
		VDEP_PlayerSpawnDeploymentRecord record;
		return m_mRecords.Find(playerId, record)
			&& record && !record.IsTerminal()
			&& record.m_eState
				!= VDEP_EPlayerSpawnDeploymentState.FINALIZED;
	}

	bool CancelPlayerSpawn(int playerId, string reason)
	{
		VDEP_PlayerSpawnDeploymentRecord record;
		if (!m_mRecords.Find(playerId, record) || !record)
			return false;
		MarkTerminal(record, null, reason);
		return true;
	}

	override void OnFinalizeBegin_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		// The inherited handler immediately preloads the authored spawn point.
		// VoroDeploy does not know the real destination until placement commits,
		// and starting another preload on the same request leaves it permanently
		// preloading. Advance() starts the one required preload at that destination.
		if (!m_bAuthority || !requestComponent)
			return;

		int playerId = requestComponent.GetPlayerId();
		VDEP_PlayerSpawnDeploymentRecord previous;
		if (m_mRecords.Find(playerId, previous) && previous)
		{
			MarkTerminal(previous, null, "superseded_generation");
			CleanupRecord(previous, true);
		}

		m_iNextGeneration++;
		if (m_iNextGeneration <= 0)
			m_iNextGeneration = 1;
		VDEP_PlayerSpawnDeploymentRecord record =
			new VDEP_PlayerSpawnDeploymentRecord();
		record.m_iGeneration = m_iNextGeneration;
		record.m_iPlayerId = playerId;
		record.m_Entity = entity;
		record.m_RequestComponent = requestComponent;
		record.m_SpawnData = data;
		record.m_iCreatedAtMs = GetTimeMs();
		record.m_vInitialOrigin = vector.Zero;
		if (entity)
			record.m_vInitialOrigin = entity.GetOrigin();
		m_mRecords.Set(playerId, record);
		LogSimple("finalization_begin", record, "created");
		TryBuildAndEnqueue(record);
		ScheduleWatchdog();
	}

	override bool CanFinalize_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		if (!requestComponent)
			return false;
		VDEP_PlayerSpawnDeploymentRecord record = FindRecord(
			requestComponent.GetPlayerId(),
			entity
		);
		if (!record)
			return false;
		if (record.IsTerminal())
			return true;

		Advance(record);
		if (record.IsTerminal())
			return true;
		if (record.m_eState != VDEP_EPlayerSpawnDeploymentState.READY)
			return false;

		bool inheritedReady = super.CanFinalize_S(
			requestComponent,
			data,
			entity
		);
		if (inheritedReady)
			LogSimple("finalization_allowed", record, "all_barriers_passed");
		return inheritedReady;
	}

	override SCR_ESpawnResult FinalizeRequest_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		VDEP_PlayerSpawnDeploymentRecord record;
		if (requestComponent)
		{
			record = FindRecord(requestComponent.GetPlayerId(), entity);
		}
		if (!record || record.IsTerminal())
		{
			if (record)
			{
				HandleTerminalEntityFailure(record);
				CleanupRecord(record, false);
			}
			return SCR_ESpawnResult.SPAWN_NOT_ALLOWED;
		}
		if (record.m_eState != VDEP_EPlayerSpawnDeploymentState.READY)
		{
			MarkTerminal(record, null, "finalize_before_ready");
			HandleTerminalEntityFailure(record);
			CleanupRecord(record, false);
			return SCR_ESpawnResult.SPAWN_NOT_ALLOWED;
		}

		SCR_ESpawnResult result = super.FinalizeRequest_S(
			requestComponent,
			data,
			entity
		);
		if (result != SCR_ESpawnResult.OK)
		{
			MarkTerminal(record, null, "inherited_finalize_failed");
			CleanupRecord(record, false);
		}
		return result;
	}

	override void OnFinalizeDone_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		super.OnFinalizeDone_S(requestComponent, data, entity);
		if (!requestComponent)
			return;
		VDEP_PlayerSpawnDeploymentRecord record = FindRecord(
			requestComponent.GetPlayerId(),
			entity
		);
		if (!record || record.IsTerminal())
			return;

		record.m_eState = VDEP_EPlayerSpawnDeploymentState.FINALIZED;
		LogSimple("finalization_done", record, "possessed");
		if (m_RequestProvider)
		{
			m_RequestProvider.OnPlayerSpawnFinalized(
				record.m_iPlayerId,
				record.m_Entity,
				record.m_iGeneration,
				record.m_Request,
				record.m_Result
			);
		}
		m_mRecords.Remove(record.m_iPlayerId);
	}

	void OnDeploymentRequestStateChanged(
		VDEP_PlayerSpawnDeploymentRecord record,
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (!IsCurrentRecord(record) || record.IsTerminal()
			|| !request || request.m_SubjectEntity != record.m_Entity)
		{
			return;
		}
		record.m_iRequestHandle = requestHandle;
		if (state == VDEP_ESpawnRequestState.QUEUED
			|| state == VDEP_ESpawnRequestState.DEFERRED)
		{
			record.m_eState = VDEP_EPlayerSpawnDeploymentState.QUEUED;
			return;
		}
		if (state == VDEP_ESpawnRequestState.COMMITTED)
		{
			if (!result)
			{
				MarkTerminal(record, null, "commit_missing_result");
				return;
			}
			record.m_Result = result;
			record.m_vCommittedOrigin = result.m_vPosition;
			record.m_iCommittedFrame = GetFrameNumber();
			record.m_eState =
				VDEP_EPlayerSpawnDeploymentState.COMMITTED_SETTLING;
			LogSimple("placement_committed", record, "exact_entity");
			return;
		}

		string reason = "request_cancelled";
		if (state == VDEP_ESpawnRequestState.FAILED)
			reason = "request_failed";
		MarkTerminal(record, result, reason);
	}

	protected void TryBuildAndEnqueue(
		VDEP_PlayerSpawnDeploymentRecord record)
	{
		if (!IsCurrentRecord(record) || record.IsTerminal())
			return;
		if (!m_RequestProvider || !m_SpawnService)
		{
			MarkTerminal(record, null, "provider_or_service_missing");
			return;
		}

		VDEP_SpawnRequest request;
		VDEP_EPlayerSpawnBuildOutcome outcome =
			m_RequestProvider.BuildRequest(
				record.m_RequestComponent,
				record.m_SpawnData,
				record.m_Entity,
				record.m_iGeneration,
				request
			);
		if (outcome == VDEP_EPlayerSpawnBuildOutcome.RETRY)
		{
			record.m_eState =
				VDEP_EPlayerSpawnDeploymentState.WAITING_PROVIDER;
			record.m_iNextProviderAttemptAtMs = GetTimeMs()
				+ Math.Max(m_iProviderRetryIntervalMs, 50);
			return;
		}
		if (outcome == VDEP_EPlayerSpawnBuildOutcome.CANCELLED)
		{
			MarkTerminal(record, null, "provider_cancelled");
			return;
		}
		if (outcome != VDEP_EPlayerSpawnBuildOutcome.READY
			|| !request || !request.IsValid())
		{
			MarkTerminal(record, null, "provider_invalid_request");
			return;
		}
		request.m_bPlayerSpawnRequest = true;

		record.m_Request = request;
		record.m_OriginalMaterializer = request.m_Materializer;
		record.m_OriginalObserver = request.m_Observer;
		record.m_MaterializerDecorator =
			new VDEP_PlayerSpawnMaterializer(record);
		record.m_ObserverDecorator =
			new VDEP_PlayerSpawnObserver(this, record);
		request.m_SubjectEntity = record.m_Entity;
		request.m_Materializer = record.m_MaterializerDecorator;
		request.m_Observer = record.m_ObserverDecorator;

		int requestHandle;
		VDEP_ESpawnFailure failure;
		if (!m_SpawnService.Enqueue(request, requestHandle, failure))
		{
			VDEP_SpawnResult failureResult = VDEP_SpawnResult.CreateFailure(
				request,
				failure,
				"player_spawn_enqueue"
			);
			if (failureResult.GetFailureDisposition()
				== VDEP_ESpawnFailureDisposition.RETRYABLE)
			{
				record.m_eState =
					VDEP_EPlayerSpawnDeploymentState.WAITING_PROVIDER;
				record.m_iNextProviderAttemptAtMs = GetTimeMs()
					+ Math.Max(m_iProviderRetryIntervalMs, 50);
				return;
			}
			MarkTerminal(record, failureResult, "enqueue_failed");
			return;
		}

		record.m_iRequestHandle = requestHandle;
		record.m_eState = VDEP_EPlayerSpawnDeploymentState.QUEUED;
		LogSimple("request_queued", record, "submitted");
	}

	protected void Advance(VDEP_PlayerSpawnDeploymentRecord record)
	{
		if (!IsCurrentRecord(record) || record.IsTerminal())
			return;
		if (!record.m_Entity || record.m_Entity.IsDeleted())
		{
			MarkTerminal(record, null, "subject_deleted");
			return;
		}
		if (!record.m_RequestComponent)
		{
			MarkTerminal(record, null, "request_component_deleted");
			return;
		}
		if (GetTimeMs() - record.m_iCreatedAtMs
			>= Math.Max(m_iFinalizationTimeoutMs, 5000))
		{
			MarkTerminal(record, null, "finalization_timeout");
			return;
		}
		if (record.m_eState
			== VDEP_EPlayerSpawnDeploymentState.WAITING_PROVIDER)
		{
			if (GetTimeMs() >= record.m_iNextProviderAttemptAtMs)
				TryBuildAndEnqueue(record);
			return;
		}
		if (record.m_eState
			== VDEP_EPlayerSpawnDeploymentState.COMMITTED_SETTLING)
		{
			if (GetFrameNumber() < record.m_iCommittedFrame
					+ Math.Max(m_iSettleFrames, 1))
			{
				return;
			}
			if (!IsTransformSettled(record))
				return;
			if (!record.m_bTransformSettledLogged)
			{
				record.m_bTransformSettledLogged = true;
				LogSimple("transform_settled", record, "committed_origin");
			}
			if (record.m_RequestComponent.IsPreloading())
				return;
			if (record.m_SpawnData && record.m_SpawnData.GetSkipPreload())
			{
				record.m_eState = VDEP_EPlayerSpawnDeploymentState.READY;
				LogSimple("destination_preload_skipped", record, "spawn_data_skip_preload");
				return;
			}

			SCR_BaseGameMode gameMode = SCR_BaseGameMode.Cast(
				GetGame().GetGameMode()
			);
			if (!gameMode)
			{
				MarkTerminal(record, null, "game_mode_missing");
				return;
			}
			if (!gameMode.CanStartSpawnPreload())
			{
				// Match the stock spawn handler: hosted sessions can be paused
				// until their local player is possessed, so a preload started
				// here would never receive game-mode frame updates.
				record.m_eState = VDEP_EPlayerSpawnDeploymentState.READY;
				LogSimple("destination_preload_skipped", record, "game_mode_unavailable");
				return;
			}

			record.m_RequestComponent.StartSpawnPreload(
				record.m_vCommittedOrigin
			);
			record.m_bDestinationPreloadStarted = true;
			record.m_eState =
				VDEP_EPlayerSpawnDeploymentState.PRELOADING_DESTINATION;
			LogSimple("destination_preload_started", record, "committed_origin");
			return;
		}
		if (record.m_eState
			== VDEP_EPlayerSpawnDeploymentState.PRELOADING_DESTINATION
			&& record.m_bDestinationPreloadStarted
			&& !record.m_RequestComponent.IsPreloading())
		{
			record.m_eState = VDEP_EPlayerSpawnDeploymentState.READY;
			LogSimple("destination_preload_complete", record, "ready");
		}
	}

	protected bool IsTransformSettled(
		VDEP_PlayerSpawnDeploymentRecord record)
	{
		vector origin = record.m_Entity.GetOrigin();
		float horizontalErrorSq = vector.DistanceSqXZ(
			origin,
			record.m_vCommittedOrigin
		);
		float horizontalTolerance = Math.Max(m_fHorizontalTolerance, 0.01);
		return horizontalErrorSq
			<= horizontalTolerance * horizontalTolerance
			&& Math.AbsFloat(origin[1] - record.m_vCommittedOrigin[1])
				<= Math.Max(m_fVerticalTolerance, 0.01);
	}

	protected void MarkTerminal(
		VDEP_PlayerSpawnDeploymentRecord record,
		VDEP_SpawnResult result,
		string reason)
	{
		// FINALIZED is also final: the provider was already told the spawn
		// succeeded, so a late cancellation must not retroactively convert it
		// into an OnPlayerSpawnFailed notification.
		if (!record || record.IsTerminal()
			|| record.m_eState == VDEP_EPlayerSpawnDeploymentState.FINALIZED)
		{
			return;
		}
		record.m_eState = VDEP_EPlayerSpawnDeploymentState.TERMINAL;
		record.m_sTerminalReason = reason;
		if (result)
			record.m_Result = result;
		if (record.m_iRequestHandle > 0 && m_SpawnService
			&& m_SpawnService.IsRequestPending(record.m_iRequestHandle))
		{
			m_SpawnService.CancelRequest(record.m_iRequestHandle);
		}
		if (record.m_Result && record.m_iRequestHandle > 0 && m_SpawnService)
		{
			m_SpawnService.ReleaseCommittedAnchor(
				record.m_iRequestHandle,
				record.m_Entity
			);
		}
		LogSimple("terminal", record, reason);
		NotifyProviderFailed(record);
	}

	protected void NotifyProviderFailed(
		VDEP_PlayerSpawnDeploymentRecord record)
	{
		if (!record || record.m_bProviderNotified || !m_RequestProvider)
			return;
		record.m_bProviderNotified = true;
		m_RequestProvider.OnPlayerSpawnFailed(
			record.m_iPlayerId,
			record.m_Entity,
			record.m_iGeneration,
			record.m_Request,
			record.m_Result,
			record.m_sTerminalReason
		);
	}

	protected void HandleTerminalEntityFailure(
		VDEP_PlayerSpawnDeploymentRecord record)
	{
		if (!record || record.m_bFailureHandled)
			return;
		record.m_bFailureHandled = true;
		if (record.m_RequestComponent)
		{
			HandleSpawnEntityFailure_S(
				record.m_RequestComponent,
				record.m_Entity,
				record.m_SpawnData,
				SCR_ESpawnResult.SPAWN_NOT_ALLOWED
			);
		}
		else if (record.m_Entity && !record.m_Entity.IsDeleted())
		{
			SCR_EntityHelper.DeleteEntityAndChildren(record.m_Entity);
		}
	}

	protected void CleanupRecord(
		VDEP_PlayerSpawnDeploymentRecord record,
		bool handleEntityFailure)
	{
		if (!record)
			return;
		if (handleEntityFailure)
			HandleTerminalEntityFailure(record);
		if (record.m_iRequestHandle > 0 && m_SpawnService)
		{
			if (m_SpawnService.IsRequestPending(record.m_iRequestHandle))
				m_SpawnService.CancelRequest(record.m_iRequestHandle);
			m_SpawnService.ReleaseCommittedAnchor(
				record.m_iRequestHandle,
				record.m_Entity
			);
		}
		VDEP_PlayerSpawnDeploymentRecord current;
		if (m_mRecords.Find(record.m_iPlayerId, current)
			&& current == record)
		{
			m_mRecords.Remove(record.m_iPlayerId);
		}
	}

	protected VDEP_PlayerSpawnDeploymentRecord FindRecord(
		int playerId,
		IEntity entity)
	{
		VDEP_PlayerSpawnDeploymentRecord record;
		if (!m_mRecords.Find(playerId, record) || !record
			|| !record.Matches(playerId, entity))
		{
			return null;
		}
		return record;
	}

	protected bool IsCurrentRecord(
		VDEP_PlayerSpawnDeploymentRecord record)
	{
		if (!record)
			return false;
		VDEP_PlayerSpawnDeploymentRecord current;
		return m_mRecords.Find(record.m_iPlayerId, current)
			&& current == record;
	}

	protected void ScheduleWatchdog()
	{
		if (m_bWatchdogScheduled || !GetGame() || m_mRecords.IsEmpty())
			return;
		m_bWatchdogScheduled = true;
		GetGame().GetCallqueue().CallLater(Watchdog, 100, false);
	}

	protected void Watchdog()
	{
		m_bWatchdogScheduled = false;
		array<ref VDEP_PlayerSpawnDeploymentRecord> records = {};
		foreach (int playerId, VDEP_PlayerSpawnDeploymentRecord record : m_mRecords)
			records.Insert(record);
		foreach (VDEP_PlayerSpawnDeploymentRecord pending : records)
		{
			if (!IsCurrentRecord(pending))
				continue;
			if (!pending.IsTerminal())
				Advance(pending);
			if (!pending.IsTerminal() || pending.m_bFailureHandled)
				continue;

			PlayerManager playerManager = null;
			if (GetGame())
				playerManager = GetGame().GetPlayerManager();
			if (!pending.m_RequestComponent || !playerManager
				|| !playerManager.GetPlayerController(pending.m_iPlayerId))
			{
				HandleTerminalEntityFailure(pending);
				CleanupRecord(pending, false);
			}
		}
		ScheduleWatchdog();
	}

	protected void CancelAll(string reason, bool handleEntityFailure)
	{
		array<ref VDEP_PlayerSpawnDeploymentRecord> records = {};
		foreach (int playerId, VDEP_PlayerSpawnDeploymentRecord record : m_mRecords)
			records.Insert(record);
		foreach (VDEP_PlayerSpawnDeploymentRecord pending : records)
		{
			MarkTerminal(pending, null, reason);
			CleanupRecord(pending, handleEntityFailure);
		}
	}

	protected int GetFrameNumber()
	{
		if (GetGame() && GetGame().GetWorld())
			return GetGame().GetWorld().GetFrameNumber();
		return -1;
	}

	protected int GetTimeMs()
	{
		if (GetGame() && GetGame().GetWorld())
			return GetGame().GetWorld().GetWorldTime();
		return System.GetTickCount();
	}

	protected void LogSimple(
		string eventName,
		VDEP_PlayerSpawnDeploymentRecord record,
		string reason)
	{
		if (!m_bDiagnostics)
			return;
		if (!record)
		{
			PrintFormat(
				"VDEP_PLAYER_SPAWN event=%1 reason=%2",
				eventName,
				reason,
				level: LogLevel.DEBUG
			);
			return;
		}
		string checkpoint = string.Format(
			"VDEP_PLAYER_SPAWN event=%1 playerId=%2 generation=%3 entity=%4 requestId=%5 state=%6",
			eventName,
			record.m_iPlayerId,
			record.m_iGeneration,
			record.m_Entity,
			record.m_iRequestHandle,
			typename.EnumToString(
				VDEP_EPlayerSpawnDeploymentState,
				record.m_eState
			)
		);
		checkpoint += string.Format(
			" frame=%1 initial=%2 committed=%3 preload=%4 elapsedMs=%5 reason=%6",
			GetFrameNumber(),
			record.m_vInitialOrigin,
			record.m_vCommittedOrigin,
			record.m_RequestComponent
				&& record.m_RequestComponent.IsPreloading(),
			GetTimeMs() - record.m_iCreatedAtMs,
			reason
		);
		if (record.m_Request)
		{
			checkpoint += string.Format(
				" arena=%1 session=%2",
				record.m_Request.m_sArenaKey,
				record.m_Request.m_iSessionId
			);
		}
		Print(checkpoint, LogLevel.DEBUG);
	}
}
