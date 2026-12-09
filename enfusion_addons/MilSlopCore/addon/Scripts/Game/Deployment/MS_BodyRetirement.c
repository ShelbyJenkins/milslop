// Owns transition retirement barriers and tracked warm-up body cleanup.
class MS_BodyRetirement
{
	static const int MS_TRANSITION_RETIRE_BARRIER_TIMEOUT_MS = 5000;
	protected ref map<int, IEntity> m_mTransitionRetireEntities = new map<int, IEntity>();
	protected ref array<IEntity> m_aWarmupBodiesForCleanup = {};
	protected ref MS_TransitionRetireBarrier m_TransitionRetireBarrier =
		new MS_TransitionRetireBarrier();
	protected int m_iWarmupBodyCleanupSequence = -1;
	protected bool m_bTransitionRetireBarrierLogged;
	protected WorldTimestamp m_RetirementStartedAt;
	protected MS_SpawnLogic m_SpawnLogic;

	void MS_BodyRetirement(MS_SpawnLogic spawnLogic)
	{
		m_SpawnLogic = spawnLogic;
	}

	void EnterBodylessTransition(string reason)
	{
		if (m_TransitionRetireBarrier.GetStatus()
			== MS_ETransitionRetireBarrierStatus.PENDING)
		{
			ForceTransitionRetireBarrier(reason);
		}
		m_SpawnLogic.HoldTransitionSpawns();
		if (!GetGame())
			return;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;
		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			if (playerId <= 0)
				continue;
			IEntity controlledEntity =
				playerManager.GetPlayerControlledEntity(playerId);
			RetirePlayerBody(
				playerId,
				controlledEntity
			);
		}
	}

	MS_EOperationStatus PollWarmupBodyCleanupBeforeCombat(int matchSequence, out string failureReason)
	{
		failureReason = "";
		if (matchSequence != m_iWarmupBodyCleanupSequence && !m_aWarmupBodiesForCleanup.IsEmpty())
		{
			failureReason = "warmup body cleanup contains a different match sequence";
			return MS_EOperationStatus.FAILED;
		}
		m_iWarmupBodyCleanupSequence = matchSequence;
		ref array<IEntity> retained = {};
		foreach (IEntity body : m_aWarmupBodiesForCleanup)
		{
			if (!body || body.IsDeleted())
				continue;
			if (!IsPlayerControlledEntity(body))
				RplComponent.DeleteRplEntity(body, false);
			if (body && !body.IsDeleted())
				retained.Insert(body);
		}
		m_aWarmupBodiesForCleanup = retained;
		if (!retained.IsEmpty())
			return MS_EOperationStatus.PENDING;
		m_SpawnLogic.OnWarmupBodiesCleaned();
		return MS_EOperationStatus.SUCCEEDED;
	}

	protected bool IsPlayerControlledEntity(IEntity candidate)
	{
		if (!candidate || !GetGame() || !GetGame().GetPlayerManager())
			return false;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			if (playerManager.GetPlayerControlledEntity(playerId) == candidate)
				return true;
		}
		return false;
	}

	bool RetireAllPlayersForRoundStart(int matchSequence)
	{
		return BeginOrPollTransitionRetireBarrier(
			matchSequence,
			"round_start_warmup_retire",
			"warmup_retire_barrier"
		) == MS_ETransitionRetireBarrierStatus.SUCCEEDED;
	}

	MS_ETransitionRetireBarrierStatus BeginMatchRetirementBarrier(
		int matchSequence)
	{
		return BeginOrPollTransitionRetireBarrier(
			matchSequence,
			"match_retire",
			"match_retire_barrier"
		);
	}

	MS_ETransitionRetireBarrierStatus PollTransitionRetireBarrier()
	{
		if (m_TransitionRetireBarrier.GetStatus()
			!= MS_ETransitionRetireBarrierStatus.PENDING)
		{
			return m_TransitionRetireBarrier.GetStatus();
		}
		if (!GetGame())
		{
			m_TransitionRetireBarrier.FailInfrastructure("game_unavailable");
			return EvaluateTransitionRetireBarrier();
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
		{
			m_TransitionRetireBarrier.FailInfrastructure(
				"player_manager_unavailable"
			);
			return EvaluateTransitionRetireBarrier();
		}

		array<int> pendingPlayerIds = {};
		m_TransitionRetireBarrier.GetPendingPlayerIds(pendingPlayerIds);
		foreach (int playerId : pendingPlayerIds)
		{
			if (!playerManager.GetPlayerController(playerId))
			{
				m_TransitionRetireBarrier.ConfirmDisconnected(playerId);
				m_mTransitionRetireEntities.Remove(playerId);
				continue;
			}

			IEntity controlledEntity = playerManager.GetPlayerControlledEntity(playerId);
			if (!controlledEntity || controlledEntity.IsDeleted())
			{
				m_TransitionRetireBarrier.ConfirmBodyless(playerId);
				m_mTransitionRetireEntities.Remove(playerId);
				continue;
			}
			IEntity expectedEntity;
			m_mTransitionRetireEntities.Find(playerId, expectedEntity);
			if (controlledEntity != expectedEntity)
			{
				m_TransitionRetireBarrier.MarkUnexpectedReplacement(playerId);
				m_mTransitionRetireEntities.Set(playerId, controlledEntity);
				PrintFormat(
					"MS_MATCH event=transition_kill_confirmation sequence=%1 playerId=%2 result=failed reason=unexpected_replacement expected=%3 actual=%4",
					m_TransitionRetireBarrier.GetMatchSequence(),
					playerId,
					expectedEntity,
					controlledEntity,
					level: LogLevel.ERROR
				);
				continue;
			}

			SCR_CharacterControllerComponent characterController =
				SCR_CharacterControllerComponent.Cast(
					expectedEntity.FindComponent(
						SCR_CharacterControllerComponent
					)
				);
			if (characterController && characterController.GetLifeState()
				== ECharacterLifeState.DEAD)
			{
				ConfirmTransitionPlayerKilled(
					playerId,
					expectedEntity
				);
			}
		}

		return EvaluateTransitionRetireBarrier();
	}

	MS_ETransitionRetireBarrierStatus GetTransitionRetireBarrierStatus()
	{
		return m_TransitionRetireBarrier.GetStatus();
	}

	bool IsTransitionRetireBarrierFor(int matchSequence, string context)
	{
		return m_TransitionRetireBarrier.Matches(matchSequence, context);
	}

	string GetTransitionRetireBarrierFailureReason()
	{
		return m_TransitionRetireBarrier.GetFailureReason();
	}

	string GetTransitionRetireBarrierDetails()
	{
		return m_TransitionRetireBarrier.BuildDetails();
	}

	void ForceTransitionRetireBarrier(string reason)
	{
		if (m_TransitionRetireBarrier.GetStatus()
			== MS_ETransitionRetireBarrierStatus.INACTIVE)
		{
			return;
		}

		m_TransitionRetireBarrier.ForceFail(reason);
		foreach (int playerId, IEntity entity : m_mTransitionRetireEntities)
			RetirePlayerBody(playerId, entity);
		EmitTransitionRetireBarrierIfTerminal();
		m_mTransitionRetireEntities.Clear();
	}

	protected MS_ETransitionRetireBarrierStatus BeginOrPollTransitionRetireBarrier(
		int matchSequence,
		string context,
		string barrierEvent)
	{
		if (m_TransitionRetireBarrier.Matches(matchSequence, context))
			return PollTransitionRetireBarrier();
		if (m_TransitionRetireBarrier.GetStatus()
			== MS_ETransitionRetireBarrierStatus.PENDING)
		{
			m_TransitionRetireBarrier.FailInfrastructure(
				"overlapping_transition_retire_barrier"
			);
			return EvaluateTransitionRetireBarrier();
		}

		m_SpawnLogic.HoldTransitionSpawns();
		m_bTransitionRetireBarrierLogged = false;
		m_mTransitionRetireEntities.Clear();
		if (!GetGame() || !GetGame().GetWorld())
		{
			m_TransitionRetireBarrier.Begin(
				matchSequence,
				0,
				MS_TRANSITION_RETIRE_BARRIER_TIMEOUT_MS,
				0,
				context,
				barrierEvent
			);
			m_TransitionRetireBarrier.FailInfrastructure("game_unavailable");
			m_TransitionRetireBarrier.SealIssuance();
			return EvaluateTransitionRetireBarrier();
		}

		m_RetirementStartedAt = GetGame().GetWorld().GetTimestamp();
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
		{
			m_TransitionRetireBarrier.Begin(
				matchSequence,
				0,
				MS_TRANSITION_RETIRE_BARRIER_TIMEOUT_MS,
				0,
				context,
				barrierEvent
			);
			m_TransitionRetireBarrier.FailInfrastructure(
				"player_manager_unavailable"
			);
			m_TransitionRetireBarrier.SealIssuance();
			return EvaluateTransitionRetireBarrier();
		}

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		m_TransitionRetireBarrier.Begin(
			matchSequence,
			0,
			MS_TRANSITION_RETIRE_BARRIER_TIMEOUT_MS,
			playerIds.Count(),
			context,
			barrierEvent
		);
		MS_VoroSpawnAdapterComponent adapter;
		if (GetGame().GetGameMode())
		{
			adapter = MS_VoroSpawnAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_VoroSpawnAdapterComponent
				)
			);
		}
		foreach (int playerId : playerIds)
		{
			if (playerId <= 0)
				continue;
			if (!playerManager.GetPlayerController(playerId))
			{
				m_TransitionRetireBarrier.MarkInitiallyDisconnected();
				continue;
			}

			if (adapter)
				adapter.CancelHuman(playerId);
			m_SpawnLogic.CancelRespawnForRetirement(playerId, context);

			IEntity entity = playerManager.GetPlayerControlledEntity(playerId);
			if (!entity || entity.IsDeleted())
			{
				m_TransitionRetireBarrier.MarkInitiallyBodyless();
				continue;
			}

			// A transition is not a death: retiring the body detaches the
			// player and deletes the entity without a damage event, so no
			// kill feed entry and no death screen. The barrier confirms these
			// players through its bodyless branch instead of kill
			// confirmation.
			m_mTransitionRetireEntities.Set(playerId, entity);
			m_TransitionRetireBarrier.AddPending(playerId);
			RetirePlayerBody(playerId, entity);
		}

		m_TransitionRetireBarrier.SealIssuance();
		return PollTransitionRetireBarrier();
	}

	protected MS_ETransitionRetireBarrierStatus EvaluateTransitionRetireBarrier()
	{
		MS_ETransitionRetireBarrierStatus status =
			m_TransitionRetireBarrier.Evaluate(GetRetirementElapsedMs());
		EmitTransitionRetireBarrierIfTerminal();
		return status;
	}

	protected void EmitTransitionRetireBarrierIfTerminal()
	{
		MS_ETransitionRetireBarrierStatus status =
			m_TransitionRetireBarrier.GetStatus();
		if (m_bTransitionRetireBarrierLogged
			|| status == MS_ETransitionRetireBarrierStatus.INACTIVE
			|| status == MS_ETransitionRetireBarrierStatus.PENDING)
		{
			return;
		}

		m_bTransitionRetireBarrierLogged = true;
		bool complete = status == MS_ETransitionRetireBarrierStatus.SUCCEEDED;
		LogLevel level = LogLevel.DEBUG;
		if (!complete)
			level = LogLevel.ERROR;
		// string.Format resolves only %1-%9; wider diagnostics concatenate.
		string checkpoint = string.Format(
			"MS_MATCH event=%1 sequence=%2 result=%3 connected=%4 killedNow=%5 alreadyDead=%6 bodyless=%7 disconnected=%8 pending=%9",
			m_TransitionRetireBarrier.GetBarrierEvent(),
			m_TransitionRetireBarrier.GetMatchSequence(),
			complete,
			m_TransitionRetireBarrier.GetConnectedCount(),
			m_TransitionRetireBarrier.GetKilledCount(),
			m_TransitionRetireBarrier.GetAlreadyDeadCount(),
			m_TransitionRetireBarrier.GetBodylessCount(),
			m_TransitionRetireBarrier.GetDisconnectedCount(),
			m_TransitionRetireBarrier.GetPendingCount()
		);
		checkpoint += string.Format(
			" failed=%1 reason=%2 spawnHold=1",
			m_TransitionRetireBarrier.GetFailedCount(),
			m_TransitionRetireBarrier.GetFailureReason()
		);
		Print(checkpoint, level);
	}

	bool ConfirmTransitionPlayerKilled(
		int playerId,
		IEntity playerEntity)
	{
		IEntity expectedEntity;
		if (!m_TransitionRetireBarrier.IsPending(playerId)
			|| !m_mTransitionRetireEntities.Find(playerId, expectedEntity)
			|| expectedEntity != playerEntity
			|| !m_TransitionRetireBarrier.ConfirmKilled(playerId))
		{
			return false;
		}

		m_mTransitionRetireEntities.Remove(playerId);
		m_SpawnLogic.ForgetOrdinaryDeath(playerId);
		EvaluateTransitionRetireBarrier();
		return true;
	}

	void RetirePlayerBody(
		int playerId,
		IEntity entity)
	{
		if (!entity || entity.IsDeleted())
			return;
		MS_VoroSpawnAdapterComponent adapter =
			MS_VoroSpawnAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_VoroSpawnAdapterComponent
				)
			);
		if (adapter)
			adapter.CancelHuman(playerId);
		RplComponent.DeleteRplEntity(entity, false);
	}

	void TrackWarmupBodyForCleanup(
		int matchSequence,
		IEntity warmupBody)
	{
		if (matchSequence <= 0 || !warmupBody || warmupBody.IsDeleted())
			return;

		if (m_iWarmupBodyCleanupSequence != matchSequence)
		{
			m_iWarmupBodyCleanupSequence = matchSequence;
			m_aWarmupBodiesForCleanup.Clear();
		}
		if (!m_aWarmupBodiesForCleanup.Contains(warmupBody))
			m_aWarmupBodiesForCleanup.Insert(warmupBody);
	}

	protected int GetRetirementElapsedMs()
	{
		if (!GetGame())
			return 0;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return 0;

		float elapsedMs = world.GetTimestamp().DiffMilliseconds(m_RetirementStartedAt);
		return Math.Floor(Math.Min(elapsedMs, MS_TRANSITION_RETIRE_BARRIER_TIMEOUT_MS));
	}

	void ClearWarmupBodies()
	{
		m_aWarmupBodiesForCleanup.Clear();
		m_iWarmupBodyCleanupSequence = -1;
	}

	void OnPlayerEntityLost(int playerId)
	{
		if (m_TransitionRetireBarrier.IsPending(playerId) && GetGame())
		{
			PlayerManager playerManager = GetGame().GetPlayerManager();
			IEntity expectedEntity;
			IEntity controlledEntity;
			if (playerManager)
				controlledEntity = playerManager.GetPlayerControlledEntity(playerId);
			if (m_mTransitionRetireEntities.Find(playerId, expectedEntity))
			{
				if (!controlledEntity || controlledEntity.IsDeleted())
				{
					m_TransitionRetireBarrier.ConfirmBodyless(playerId);
					m_mTransitionRetireEntities.Remove(playerId);
				}
				else if (controlledEntity != expectedEntity)
				{
					m_TransitionRetireBarrier.MarkUnexpectedReplacement(playerId);
					m_mTransitionRetireEntities.Set(
						playerId,
						controlledEntity
					);
				}
				EvaluateTransitionRetireBarrier();
			}
		}
	}

	void OnPlayerDisconnected(int playerId)
	{
		if (m_TransitionRetireBarrier.ConfirmDisconnected(playerId))
		{
			m_mTransitionRetireEntities.Remove(playerId);
			EvaluateTransitionRetireBarrier();
		}
	}
}
