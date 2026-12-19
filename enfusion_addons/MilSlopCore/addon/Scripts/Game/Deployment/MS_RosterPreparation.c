// Owns SaltLine preparation, sampling, locking, and native faction application.
class MS_RosterPreparation
{
	protected static const int MS_WARMUP_PLAYER_UPDATE_INTERVAL_MS = 250;
	protected ref map<int, FactionKey> m_mAssignedFactions = new map<int, FactionKey>();
	protected int m_iRoundRosterStatsSequence = -1;
	protected int m_iRoundRosterPreparedSequence = -1;
	protected int m_iRoundRosterResetCount;
	protected int m_iRoundRosterBatchLockCount;
	protected int m_iRoundRosterApplyAttemptCount;
	protected int m_iRoundRosterEligibleCount;
	protected int m_iRoundRosterAppliedCount;
	protected int m_iRoundRosterSaltLineSequence;
	protected float m_fLastWarmupPlayerUpdateAtMs = -1;
	protected SL_SelectionMode m_eWarmupSelectionMode = SL_SelectionMode.SL_MODE_AUTO_ASSIGN;
	protected ref SL_TeamRoster m_RoundRosterDiagnostics;
	protected MS_GeoDeploymentComponent m_GeoDeployment;
	protected MS_SpawnLogic m_SpawnLogic;

	void MS_RosterPreparation(MS_SpawnLogic spawnLogic)
	{
		m_SpawnLogic = spawnLogic;
	}

	bool IsWarmupDeploymentReady()
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		MS_GeoDeploymentComponent deployment = ResolveGeoDeployment();
		if (!saltLine || !saltLine.IsServerAuthoritative() || !deployment)
			return false;
		// Readiness inspects the host-selected configuration; it never
		// chooses an area or changes the participating roster.
		return deployment.IsReadyForSaltLine(saltLine);
	}

	string GetWarmupDeploymentValidationReason()
	{
		MS_GeoDeploymentComponent deployment = ResolveGeoDeployment();
		if (!deployment)
			return "geo-deployment component is unavailable";

		return deployment.GetLastValidationReason();
	}

	bool SelectWarmupArea(
		int warmupAreaId,
		notnull map<string, int> teamGeoAssignments,
		out string failureReason)
	{
		failureReason = "";
		MS_GeoDeploymentComponent deployment = ResolveGeoDeployment();
		if (!deployment)
		{
			failureReason = "geo-deployment component is unavailable";
			return false;
		}

		deployment.SetActiveWarmupArea(warmupAreaId, teamGeoAssignments);
		return true;
	}

	MS_EOperationStatus PrepareWarmupDeployment(
		int matchSequence, out string failureReason)
	{
		failureReason = "";
		if (matchSequence <= 0)
		{
			failureReason = "Shared warm-up preparation has an invalid match sequence";
			return MS_EOperationStatus.FAILED;
		}
		if (!GetGame())
		{
			failureReason = "Shared warm-up preparation is waiting for the game";
			return MS_EOperationStatus.PENDING;
		}

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		MS_GeoDeploymentComponent deployment = ResolveGeoDeployment();
		if (!saltLine || !saltLine.IsServerAuthoritative() || !deployment)
		{
			failureReason = "Shared warm-up preparation is waiting for deployment services";
			return MS_EOperationStatus.PENDING;
		}

		array<int> connectedPlayerIds = {};
		if (!RegisterConnectedSaltLinePlayers(saltLine, connectedPlayerIds))
		{
			failureReason = "Shared warm-up preparation is waiting for player connectors";
			return MS_EOperationStatus.PENDING;
		}

		if (m_iRoundRosterStatsSequence > matchSequence)
		{
			failureReason = "Shared warm-up preparation has a stale match sequence";
			return MS_EOperationStatus.FAILED;
		}
		if (m_iRoundRosterStatsSequence == matchSequence)
		{
			if (m_iRoundRosterResetCount != 1 || saltLine.IsRosterLocked())
			{
				failureReason = "Shared warm-up roster was reset twice or already locked";
				return MS_EOperationStatus.FAILED;
			}
			if (!deployment.IsReadyForSaltLine(saltLine))
			{
				failureReason = "Selected warm-up deployment is invalid: "
					+ deployment.GetLastValidationReason();
				return MS_EOperationStatus.FAILED;
			}
			return MS_EOperationStatus.SUCCEEDED;
		}

		m_iRoundRosterStatsSequence = matchSequence;
		m_iRoundRosterPreparedSequence = -1;
		m_iRoundRosterResetCount = 0;
		m_iRoundRosterBatchLockCount = 0;
		m_iRoundRosterApplyAttemptCount = 0;
		m_iRoundRosterEligibleCount = 0;
		m_iRoundRosterAppliedCount = 0;
		m_iRoundRosterSaltLineSequence = 0;
		m_fLastWarmupPlayerUpdateAtMs = -1;
		m_RoundRosterDiagnostics = null;
		m_SpawnLogic.ResetWarmupPlacementReceipts();

		saltLine.ResetForWarmup();
		m_iRoundRosterResetCount++;
		array<ref SL_TeamPoint> geographicSignals;
		if (saltLine.IsRosterLocked()
			|| !deployment.IsReadyForSaltLine(saltLine)
			|| !deployment.TryBuildGeographicSignals(geographicSignals)
			|| (!geographicSignals.IsEmpty() && !saltLine.ConfigureGeographicSignals(geographicSignals)))
		{
			failureReason = string.Format(
				"Shared warm-up configuration failed: %1 SaltLine: %2",
				deployment.GetLastValidationReason(),
				saltLine.GetLastGeographicValidationReason());
			PrintFormat(
				"MS_GEO_DEPLOYMENT event=warmup_prepare_failed sequence=%1 resetCount=%2 rosterLocked=%3 reason=%4 saltLineReason=%5",
				matchSequence,
				m_iRoundRosterResetCount,
				saltLine.IsRosterLocked(),
				deployment.GetLastValidationReason(),
				saltLine.GetLastGeographicValidationReason(),
				level: LogLevel.ERROR
			);
			return MS_EOperationStatus.FAILED;
		}

		m_eWarmupSelectionMode = SL_SelectionMode.SL_MODE_AUTO_ASSIGN;
		if (!geographicSignals.IsEmpty())
			m_eWarmupSelectionMode = SL_SelectionMode.SL_MODE_GEOGRAPHIC;
		PrintFormat(
			"MS_WARMUP event=prepared sequence=%1 resetCount=%2 connected=%3 signals=%4 warmupArea=%5 selectionMode=%6",
			matchSequence,
			m_iRoundRosterResetCount,
			connectedPlayerIds.Count(),
			geographicSignals.Count(),
			deployment.GetWarmupAreaLabel(),
			m_eWarmupSelectionMode,
			level: LogLevel.DEBUG
		);
		return MS_EOperationStatus.SUCCEEDED;
	}

	bool UpdateWarmupPlayers(
		int matchSequence,
		bool force = false)
	{
		if (matchSequence != m_iRoundRosterStatsSequence || !GetGame())
			return false;

		float nowMs = GetOperationTimestampMs();
		if (!force && m_fLastWarmupPlayerUpdateAtMs >= 0
			&& nowMs - m_fLastWarmupPlayerUpdateAtMs
				< MS_WARMUP_PLAYER_UPDATE_INTERVAL_MS)
		{
			return true;
		}

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine || !saltLine.IsServerAuthoritative())
			return false;

		array<int> connectedPlayerIds = {};
		if (!RegisterConnectedSaltLinePlayers(saltLine, connectedPlayerIds))
			return false;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;

		bool allPlayersReady = true;
		foreach (int playerId : connectedPlayerIds)
		{
			IEntity playerEntity = playerManager.GetPlayerControlledEntity(playerId);
			if (m_SpawnLogic.IsWarmupRespawnPending(playerId))
			{
				allPlayersReady = false;
				continue;
			}
			if (!playerEntity)
			{
				allPlayersReady = false;
				continue;
			}

			if (!m_SpawnLogic.HasWarmupPlacement(playerId, matchSequence, playerEntity))
			{
				m_SpawnLogic.EnsureFreshWarmupBody(playerId, playerEntity, matchSequence);
				allPlayersReady = false;
				continue;
			}

			if (m_eWarmupSelectionMode == SL_SelectionMode.SL_MODE_GEOGRAPHIC)
				saltLine.SampleConnectorPosition(playerId, playerEntity.GetOrigin(), nowMs);
		}

		m_fLastWarmupPlayerUpdateAtMs = nowMs;
		return allPlayersReady;
	}

	MS_GeoDeploymentComponent ResolveGeoDeployment()
	{
		if (!m_GeoDeployment && GetGame() && GetGame().GetGameMode())
		{
			m_GeoDeployment = MS_GeoDeploymentComponent.Cast(
				GetGame().GetGameMode().FindComponent(MS_GeoDeploymentComponent)
			);
		}

		return m_GeoDeployment;
	}

	bool PrepareRoundRoster(int matchSequence, bool bodylessTransitionHold)
	{
		if (matchSequence <= 0 || !GetGame())
			return false;

		// A later call can follow an unavailable respawn service. Re-open only the
		// consumer-side transaction so a player who connected in the meantime is
		// appended to SaltLine's existing lock before STARTING is attempted again.
		if (m_iRoundRosterPreparedSequence == matchSequence)
			m_iRoundRosterPreparedSequence = -1;
		if (m_iRoundRosterStatsSequence > matchSequence)
			return false;

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		SL_FactionIntegrationComponent factionIntegration =
			SL_FactionIntegrationComponent.GetInstance();
		if (!saltLine
			|| !saltLine.IsServerAuthoritative()
			|| !factionIntegration
			|| !factionIntegration.IsConfigurationReady())
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=integration_services_not_ready",
				matchSequence,
				level: LogLevel.ERROR
			);
			return false;
		}

		array<int> connectedPlayerIds = {};
		if (!RegisterConnectedSaltLinePlayers(saltLine, connectedPlayerIds))
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=connector_registration",
				matchSequence,
				level: LogLevel.ERROR
			);
			return false;
		}

		if (m_iRoundRosterStatsSequence != matchSequence
			|| m_iRoundRosterResetCount != 1)
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=warmup_transaction_not_ready statsSequence=%2 resetCount=%3 rosterLocked=%4",
				matchSequence,
				m_iRoundRosterStatsSequence,
				m_iRoundRosterResetCount,
				saltLine.IsRosterLocked(),
				level: LogLevel.ERROR
			);
			return false;
		}

		// Deadline retirement already captured the final positions. Do not
		// require another sample from characters that are now unpossessed.
		if (!bodylessTransitionHold && !UpdateWarmupPlayers(matchSequence, true))
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=warmup_players_not_ready connected=%2",
				matchSequence,
				connectedPlayerIds.Count(),
				level: LogLevel.ERROR
			);
			return false;
		}

		if (bodylessTransitionHold && m_eWarmupSelectionMode == SL_SelectionMode.SL_MODE_GEOGRAPHIC)
		{
			// Connectors arriving during retirement have no staging body. Keep
			// everyone else's final samples and supply only missing positions
			// before SaltLine locks the geographic roster.
			foreach (int retiringPlayerId : connectedPlayerIds)
			{
				if (saltLine.HasConnectorPositionSample(retiringPlayerId))
					continue;
				MS_GeoDeploymentComponent deployment = ResolveGeoDeployment();
				vector fallbackPosition;
				if (!deployment || !deployment.GetFallbackSamplePosition(fallbackPosition))
					return false;
				saltLine.SampleConnectorPosition(retiringPlayerId, fallbackPosition, GetOperationTimestampMs());
				PrintFormat("MS_GEO_DEPLOYMENT event=retirement_fallback sequence=%1 playerId=%2", matchSequence, retiringPlayerId, level: LogLevel.DEBUG);
			}
		}

		m_iRoundRosterApplyAttemptCount++;
		bool rosterWasLocked = saltLine.IsRosterLocked();
		SL_TeamRoster roster = saltLine.RequestRoster(
			m_eWarmupSelectionMode,
			{}
		);
		if (!rosterWasLocked && saltLine.IsRosterLocked())
			m_iRoundRosterBatchLockCount++;
		if (!roster || !saltLine.IsRosterLocked())
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=batch_lock attempt=%2 resetCount=%3",
				matchSequence,
				m_iRoundRosterApplyAttemptCount,
				m_iRoundRosterResetCount,
				level: LogLevel.ERROR
			);
			return false;
		}
		if (m_iRoundRosterBatchLockCount != 1)
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=batch_lock_count count=%2 attempt=%3",
				matchSequence,
				m_iRoundRosterBatchLockCount,
				m_iRoundRosterApplyAttemptCount,
				level: LogLevel.ERROR
			);
			return false;
		}

		// A connection that arrived after a prior failed application joins the
		// already-locked roster incrementally; existing batch entries never move.
		foreach (int connectedPlayerId : connectedPlayerIds)
		{
			if (!saltLine.GetAssignedTeam(connectedPlayerId).IsEmpty())
			{
				continue;
			}

			SL_RosterEntry lateEntry = saltLine.AssignSingle(connectedPlayerId);
			if (!lateEntry
				|| lateEntry.teamKey.IsEmpty())
			{
				PrintFormat(
					"MS_ROUND_ROSTER event=prepare_failed sequence=%1 playerId=%2 reason=late_join_assignment attempt=%3",
					matchSequence,
					connectedPlayerId,
					m_iRoundRosterApplyAttemptCount,
					level: LogLevel.ERROR
				);
				return false;
			}
		}

		// RequestRoster is idempotent while locked and now includes any incremental
		// entry appended above.
		roster = saltLine.RequestRoster(
			m_eWarmupSelectionMode,
			{}
		);
		string rejectionReason;
		if (!ValidateRoundRoster(
			roster,
			connectedPlayerIds,
			rejectionReason
		))
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=invalid_roster detail=%2 attempt=%3 resetCount=%4",
				matchSequence,
				rejectionReason,
				m_iRoundRosterApplyAttemptCount,
				m_iRoundRosterResetCount,
				level: LogLevel.ERROR
			);
			return false;
		}

		m_iRoundRosterEligibleCount = roster.eligibleCount;
		m_iRoundRosterSaltLineSequence = roster.matchSequence;
		m_iRoundRosterAppliedCount = 0;
		m_RoundRosterDiagnostics = roster.CreateRuntimeCopy();
		foreach (SL_RosterEntry entry : roster.entries)
		{
			if (!ApplySaltLineAssignment(
				entry,
				"mil-slop-round-roster",
				false
			))
			{
				PrintFormat(
					"MS_ROUND_ROSTER event=prepare_failed sequence=%1 playerId=%2 teamKey=%3 reason=assignment_application attempt=%4 applied=%5/%6",
					matchSequence,
					entry.playerId,
					entry.teamKey,
					m_iRoundRosterApplyAttemptCount,
					m_iRoundRosterAppliedCount,
					m_iRoundRosterEligibleCount,
					level: LogLevel.ERROR
				);
				return false;
			}

			m_iRoundRosterAppliedCount++;
		}

		if (!DoesRoundRosterMatchAppliedState(matchSequence)
			|| !DoesRoundRosterMatchTargets(matchSequence))
		{
			PrintFormat(
				"MS_ROUND_ROSTER event=prepare_failed sequence=%1 reason=postcondition attempt=%2 applied=%3/%4 targetsMatched=%5",
				matchSequence,
				m_iRoundRosterApplyAttemptCount,
				m_iRoundRosterAppliedCount,
				m_iRoundRosterEligibleCount,
				DoesRoundRosterMatchTargets(matchSequence),
				level: LogLevel.ERROR
			);
			return false;
		}

		MS_DeploymentStateComponent providerState = MS_DeploymentStateComponent.GetInstance();
		MS_BotSpawnProviderComponent population;
		if (providerState) population = providerState.GetBotProvider();
		if (population)
			population.OnSaltLineRosterChanged();

		m_iRoundRosterPreparedSequence = matchSequence;
		return true;
	}

	bool IsRoundRosterPrepared(int matchSequence)
	{
		return matchSequence > 0
			&& m_iRoundRosterPreparedSequence == matchSequence;
	}

	int GetRoundRosterResetCount(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence)
			return -1;

		return m_iRoundRosterResetCount;
	}

	int GetRoundRosterApplyAttemptCount(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence)
			return -1;

		return m_iRoundRosterApplyAttemptCount;
	}

	int GetRoundRosterBatchLockCount(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence)
			return -1;

		return m_iRoundRosterBatchLockCount;
	}

	int GetRoundRosterEligibleCount(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence)
			return -1;

		return m_iRoundRosterEligibleCount;
	}

	int GetRoundRosterAppliedCount(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence)
			return -1;

		return m_iRoundRosterAppliedCount;
	}

	int GetRoundRosterSaltLineSequence(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence)
			return -1;

		return m_iRoundRosterSaltLineSequence;
	}

	bool WasRoundRosterGeographic(int matchSequence)
	{
		return matchSequence == m_iRoundRosterStatsSequence
			&& m_RoundRosterDiagnostics
			&& m_RoundRosterDiagnostics.mode
				== SL_SelectionMode.SL_MODE_GEOGRAPHIC
			&& !m_RoundRosterDiagnostics.geographicPoints.IsEmpty();
	}

	bool DoesRoundRosterMatchAppliedState(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence
			|| !m_RoundRosterDiagnostics
			|| m_RoundRosterDiagnostics.entries.Count()
				!= m_iRoundRosterEligibleCount)
		{
			return false;
		}

		foreach (SL_RosterEntry entry : m_RoundRosterDiagnostics.entries)
		{
			if (!IsSaltLineAssignmentApplied(entry, false))
				return false;
		}

		return true;
	}

	bool DoesRoundRosterMatchControlledEntities(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence
			|| !m_RoundRosterDiagnostics
			|| m_RoundRosterDiagnostics.entries.Count()
				!= m_iRoundRosterEligibleCount)
		{
			return false;
		}

		foreach (SL_RosterEntry entry : m_RoundRosterDiagnostics.entries)
		{
			if (!IsSaltLineAssignmentApplied(entry, true))
				return false;
		}

		return true;
	}

	bool DoesRoundRosterMatchTargets(int matchSequence)
	{
		if (matchSequence != m_iRoundRosterStatsSequence
			|| !m_RoundRosterDiagnostics)
		{
			return false;
		}

		map<string, int> actualCounts = new map<string, int>();
		foreach (string teamKey, int target : m_RoundRosterDiagnostics.resolvedTargets)
			actualCounts.Set(teamKey, 0);

		foreach (SL_RosterEntry entry : m_RoundRosterDiagnostics.entries)
		{
			if (!entry || !actualCounts.Contains(entry.teamKey))
				return false;
			actualCounts.Set(
				entry.teamKey,
				actualCounts.Get(entry.teamKey) + 1
			);
		}

		map<string, int> seatLimits = GetRoundSeatLimits(m_RoundRosterDiagnostics);
		int resolvedSeatCount;
		foreach (string teamKey, int target : m_RoundRosterDiagnostics.resolvedTargets)
		{
			if (actualCounts.Get(teamKey) > seatLimits.Get(teamKey))
				return false;
			resolvedSeatCount += target;
		}

		return resolvedSeatCount == m_RoundRosterDiagnostics.eligibleCount
			&& m_RoundRosterDiagnostics.entries.Count() == resolvedSeatCount;
	}

	// With every player seated, no team above its limit puts an auto-assign
	// roster exactly on target.
	protected map<string, int> GetRoundSeatLimits(SL_TeamRoster roster)
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (roster.mode != SL_SelectionMode.SL_MODE_GEOGRAPHIC || !saltLine)
			return roster.resolvedTargets;
		return SL_TeamMath.BuildGeographicSeatLimits(saltLine.GetActiveTeamConfig(), roster.resolvedTargets);
	}

	protected bool RegisterConnectedSaltLinePlayers(
		SL_TeamSelectionComponent saltLine,
		array<int> connectedPlayerIds)
	{
		if (!saltLine || !GetGame())
			return false;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;
		array<int> observedPlayerIds = {};
		playerManager.GetPlayers(observedPlayerIds);
		SL_TeamMath.SortPlayerIds(observedPlayerIds);
		foreach (int playerId : observedPlayerIds)
		{
			if (playerId <= 0)
				continue;

			if (!saltLine.RegisterConnector(playerId))
			{
				return false;
			}

			bool displayMetadataReady =
				saltLine.IsPlayerTeamDisplayMetadataReady(playerId);
			saltLine.SetConnectorEligible(playerId, displayMetadataReady);
			if (displayMetadataReady)
				connectedPlayerIds.Insert(playerId);
		}

		return true;
	}

	protected bool ValidateRoundRoster(
		SL_TeamRoster roster,
		array<int> connectedPlayerIds,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!roster)
		{
			rejectionReason = "roster is missing";
			return false;
		}
		if (roster.mode != m_eWarmupSelectionMode)
		{
			rejectionReason = "roster mode does not match the selected warm-up area";
			return false;
		}
		if (roster.mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC && roster.geographicPoints.IsEmpty())
		{
			rejectionReason = "geographic roster has no point-signal diagnostics";
			return false;
		}
		if (!connectedPlayerIds
			|| roster.eligibleCount != connectedPlayerIds.Count()
			|| roster.entries.Count() != roster.eligibleCount
			|| roster.assignmentOrder.Count() != roster.eligibleCount)
		{
			rejectionReason = string.Format(
				"cardinality connected=%1 eligible=%2 entries=%3 order=%4",
				connectedPlayerIds.Count(),
				roster.eligibleCount,
				roster.entries.Count(),
				roster.assignmentOrder.Count()
			);
			return false;
		}

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		array<int> seenPlayerIds = {};
		map<string, int> actualCounts = new map<string, int>();
		int resolvedSeatCount;
		foreach (string teamKey, int target : roster.resolvedTargets)
		{
			actualCounts.Set(teamKey, 0);
			resolvedSeatCount += target;
		}
		if (resolvedSeatCount != roster.eligibleCount)
		{
			rejectionReason = string.Format(
				"target seats=%1 eligible=%2",
				resolvedSeatCount,
				roster.eligibleCount
			);
			return false;
		}

		for (int entryIndex = 0; entryIndex < roster.entries.Count(); entryIndex++)
		{
			SL_RosterEntry entry = roster.entries[entryIndex];
			int loggedPlayerId = -1;
			string loggedTeamKey = SL_TeamKey.UNASSIGNED;
			bool hasValidGeographicResolution = false;
			bool hasValidLockedRejoinResolution = false;
			if (entry)
			{
				loggedPlayerId = entry.playerId;
				loggedTeamKey = entry.teamKey;
				hasValidGeographicResolution = entry.hasGeographicPosition
					&& entry.geographicChoiceRank >= 0
					&& (entry.resolutionStep == "geographic-nearest"
						|| entry.resolutionStep
							== "geographic-target-fallthrough");
				// SaltLine resolves a trusted identity reservation before ordinary
				// geographic late-join affinity. This is still part of the locked
				// geographic roster and must not strand a retrying transition.
				hasValidLockedRejoinResolution =
					entry.resolutionStep == "active-rejoin-history";
			}
			if (!entry
				|| entry.playerId <= 0
				|| entry.teamKey.IsEmpty()
				|| (roster.mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC && !hasValidGeographicResolution
					&& !hasValidLockedRejoinResolution)
				|| roster.assignmentOrder[entryIndex] != entry.playerId
				|| !connectedPlayerIds.Contains(entry.playerId)
				|| seenPlayerIds.Contains(entry.playerId)
				|| !actualCounts.Contains(entry.teamKey)
				|| GetFactionKeyForSaltLineTeam(entry.teamKey).IsEmpty()
				|| !saltLine
				|| saltLine.GetAssignedTeam(entry.playerId) != entry.teamKey)
			{
				rejectionReason = string.Format(
					"invalid entry index=%1 playerId=%2 teamKey=%3",
					entryIndex,
					loggedPlayerId,
					loggedTeamKey
				);
				return false;
			}

			seenPlayerIds.Insert(entry.playerId);
			actualCounts.Set(
				entry.teamKey,
				actualCounts.Get(entry.teamKey) + 1
			);
		}

		foreach (int connectedPlayerId : connectedPlayerIds)
		{
			if (!seenPlayerIds.Contains(connectedPlayerId))
			{
				rejectionReason = string.Format(
					"connected player %1 is absent from roster",
					connectedPlayerId
				);
				return false;
			}
		}

		foreach (string teamKey, int seatLimit : GetRoundSeatLimits(roster))
		{
			if (actualCounts.Get(teamKey) > seatLimit)
			{
				rejectionReason = string.Format(
					"team %1 count=%2 limit=%3",
					teamKey,
					actualCounts.Get(teamKey),
					seatLimit
				);
				return false;
			}
		}

		return true;
	}

	protected bool ApplySaltLineAssignment(
		SL_RosterEntry assignment,
		string trigger,
		bool applyControlledCharacter = true)
	{
		if (!assignment
			|| assignment.playerId <= 0
			|| assignment.teamKey.IsEmpty())
		{
			return false;
		}

		int playerId = assignment.playerId;
		FactionKey factionKey = GetFactionKeyForSaltLineTeam(assignment.teamKey);
		if (factionKey.IsEmpty())
		{
			PrintFormat(
				"MS_ASSIGNMENT event=rejected playerId=%1 saltLineTeamKey=%2 reason=unmapped_team",
				playerId,
				assignment.teamKey,
				level: LogLevel.ERROR
			);
			return false;
		}

		FactionKey previousFactionKey;
		bool hadPreviousFaction = m_mAssignedFactions.Find(
			playerId,
			previousFactionKey
		);
		m_mAssignedFactions.Set(playerId, factionKey);
		SL_FactionIntegrationComponent factionIntegration =
			SL_FactionIntegrationComponent.GetInstance();
		if (!factionIntegration
			|| !factionIntegration.ApplyCommittedAssignment(
				playerId,
				trigger,
				applyControlledCharacter
			))
		{
			if (hadPreviousFaction)
				m_mAssignedFactions.Set(playerId, previousFactionKey);
			else
				m_mAssignedFactions.Remove(playerId);
			PrintFormat(
				"MS_ASSIGNMENT event=rejected playerId=%1 saltLineTeamKey=%2 faction=%3 reason=faction_integration",
				playerId,
				assignment.teamKey,
				factionKey,
				level: LogLevel.ERROR
			);
			return false;
		}

		return true;
	}

	protected bool IsSaltLineAssignmentApplied(
		SL_RosterEntry assignment,
		bool requireControlledCharacter)
	{
		if (!assignment)
			return false;

		FactionKey expectedFactionKey = GetFactionKeyForSaltLineTeam(
			assignment.teamKey
		);
		FactionKey cachedFactionKey;
		if (expectedFactionKey.IsEmpty()
			|| !m_mAssignedFactions.Find(
				assignment.playerId,
				cachedFactionKey
			)
			|| cachedFactionKey != expectedFactionKey)
		{
			return false;
		}

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine
			|| saltLine.GetAssignedTeam(assignment.playerId) != assignment.teamKey)
		{
			return false;
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return false;
		PlayerController controller;
		controller = playerManager.GetPlayerController(assignment.playerId);
		SCR_PlayerFactionAffiliationComponent controllerAffiliation;
		if (controller)
		{
			controllerAffiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				controller.FindComponent(SCR_PlayerFactionAffiliationComponent)
			);
		}
		if (!controllerAffiliation
			|| controllerAffiliation.GetAffiliatedFactionKey()
				!= expectedFactionKey)
		{
			return false;
		}
		if (!requireControlledCharacter)
			return true;

		IEntity character = playerManager.GetPlayerControlledEntity(
			assignment.playerId
		);
		if (!character || character.IsDeleted())
			return true;

		FactionAffiliationComponent characterAffiliation =
			FactionAffiliationComponent.Cast(
				character.FindComponent(FactionAffiliationComponent)
			);
		Faction characterFaction;
		if (characterAffiliation)
			characterFaction = characterAffiliation.GetAffiliatedFaction();
		return characterFaction
			&& characterFaction.GetFactionKey() == expectedFactionKey;
	}

	bool AssignPlayerWithSaltLine(int playerId)
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine || !saltLine.IsServerAuthoritative())
			return false;

		if (!saltLine.RegisterConnector(playerId))
			return false;

		SL_TeamRoster lockedRoster = saltLine.GetLastRosterDiagnostics();
		if (saltLine.IsRosterLocked()
			&& lockedRoster
			&& lockedRoster.mode == SL_SelectionMode.SL_MODE_GEOGRAPHIC)
		{
			MS_GeoDeploymentComponent deployment = ResolveGeoDeployment();
			vector fallbackSamplePosition;
			if (!deployment
				|| !deployment.GetFallbackSamplePosition(fallbackSamplePosition))
			{
				PrintFormat(
					"MS_ASSIGNMENT event=rejected playerId=%1 reason=late_geo_sample_unavailable",
					playerId,
					level: LogLevel.ERROR
				);
				return false;
			}

			// A late connector has no staged body to sample. Feed the fallback
			// geographic sample so SaltLine can apply its capacity
			// fallthrough without moving any already-locked assignment.
			saltLine.SampleConnectorPosition(
				playerId,
				fallbackSamplePosition,
				GetOperationTimestampMs()
			);
		}

		SL_RosterEntry assignment = saltLine.AssignSingle(playerId);
		if (!assignment || assignment.teamKey.IsEmpty())
			return false;

		FactionKey factionKey = GetFactionKeyForSaltLineTeam(assignment.teamKey);
		if (!ApplySaltLineAssignment(
			assignment,
			"mil-slop-assignment-commit"
		))
			return false;

		m_SpawnLogic.ScheduleFactionIntegrationValidation(playerId, factionKey);

		MS_DeploymentStateComponent providerState = MS_DeploymentStateComponent.GetInstance();
		MS_BotSpawnProviderComponent population;
		if (providerState) population = providerState.GetBotProvider();
		if (population)
			population.OnSaltLineRosterChanged();

		return true;
	}

	FactionKey GetFactionKeyForSaltLineTeam(string teamKey)
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (teamKey.IsEmpty() || !saltLine || !GetGame()
			|| !GetGame().GetFactionManager())
			return "";
		foreach (SL_TeamDefinition team : saltLine.GetActiveTeamConfig())
		{
			if (team && team.enabled && team.teamKey == teamKey
				&& GetGame().GetFactionManager().GetFactionByKey(teamKey))
				return teamKey;
		}
		return "";
	}

	protected float GetOperationTimestampMs()
	{
		if (!GetGame())
			return 0;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return 0;

		return world.GetWorldTime();
	}

	int GetMatchSequence()
	{
		return m_iRoundRosterStatsSequence;
	}

	bool FindAssignedFaction(int playerId, out FactionKey factionKey)
	{
		return m_mAssignedFactions.Find(playerId, factionKey);
	}

	void OnPlayerDisconnected(int playerId)
	{
		m_mAssignedFactions.Remove(playerId);
	}
}
