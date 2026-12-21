// Engine respawn bridge. Roster preparation and body retirement have separate owners;
// VoroDeploy retains the existing materialization and possession transaction.

class MS_RespawnDelayListener : VDEP_PlayerRespawnDelayListener
{
	MS_SpawnLogic m_Owner;

	void MS_RespawnDelayListener(MS_SpawnLogic owner)
	{
		m_Owner = owner;
	}

	override void OnRespawnDelayElapsed(int playerId, int generation)
	{
		if (m_Owner)
			m_Owner.OnRespawnDelayElapsed(playerId, generation);
	}
}

// Admission retries belong to one connected controller. Each queued callback
// also carries a ticket so an older callback cannot consume a newer schedule.
class MS_PlayerSpawnRetry
{
	int m_iPlayerId;
	PlayerController m_Controller;
	int m_iSpawnAttempts;
	int m_iMetadataAttempts;
	int m_iSpawnTicket;
	int m_iMetadataTicket;
	bool m_bSpawnScheduled;
	bool m_bMetadataScheduled;
	bool m_bHostFailureReported;

	void MS_PlayerSpawnRetry(int playerId, PlayerController controller)
	{
		m_iPlayerId = playerId;
		m_Controller = controller;
	}
}

[BaseContainerProps(category: "Respawn")]
class MS_SpawnLogic : SCR_AutoSpawnLogic
{
	protected MS_DeploymentValidationComponent m_Validation;
	protected ref MS_RosterPreparation m_RosterPreparation;
	protected ref MS_BodyRetirement m_BodyRetirement;
	protected ref MS_MatchEntityRegistry m_MatchEntities;
	protected ref MS_MatchEntityRegistry m_WarmupEntities;

	void SetMatchOwnership(MS_MatchEntityRegistry entities, MS_MatchEntityRegistry warmupEntities = null)
	{
		m_MatchEntities = entities;
		m_WarmupEntities = warmupEntities;
	}

	protected static const int MS_SPAWN_RETRY_MS = 100;
	protected static const int MS_SPAWN_SLOW_RETRY_MS = 1000;
	protected static const int MS_SPAWN_SLOW_RETRY_ATTEMPTS = 100;
	protected static const int MS_DISPLAY_METADATA_RETRY_MS = 250;
	protected static const int MS_DISPLAY_METADATA_SLOW_RETRY_MS = 1000;
	protected static const int MS_DISPLAY_METADATA_SLOW_RETRY_ATTEMPTS = 80;

	protected ref map<int, ref MS_PlayerSpawnRetry> m_mAdmissionRetries =
		new map<int, ref MS_PlayerSpawnRetry>();
	protected ref map<int, int> m_mGameplayAdmissionSequences = new map<int, int>();
	protected ref map<int, int> m_mSpawnCounts = new map<int, int>();
	protected ref map<int, int> m_mRoundStartRespawnSequences = new map<int, int>();
	protected ref map<int, int> m_mRoundStartDeploymentSequences = new map<int, int>();
	protected ref map<int, IEntity> m_mRoundStartDeploymentEntities = new map<int, IEntity>();
	protected ref map<int, int> m_mWarmupRespawnSequences = new map<int, int>();
	protected ref map<int, int> m_mWarmupRespawnCompletedSequences =
		new map<int, int>();
	protected ref map<int, int> m_mWarmupPlacementSequences = new map<int, int>();
	protected ref map<int, IEntity> m_mWarmupPlacedEntities = new map<int, IEntity>();
	protected ref set<int> m_sOrdinaryDeathCandidates = new set<int>();
	protected int m_iRoundStartStatsSequence;
	protected int m_iRoundStartIssuedCount;
	protected int m_iRoundStartCompletedCount;
	protected int m_iRoundStartFailedCount;
	protected int m_iWarmupRespawnStatsSequence;
	protected int m_iWarmupRespawnIssuedCount;
	protected int m_iWarmupRespawnCompletedCount;
	protected int m_iWarmupRespawnFailedCount;
	protected bool m_bBodylessTransitionHold = true;
	protected ref VDEP_PlayerRespawnDelayController m_RespawnDelayController;
	protected ref MS_RespawnDelayListener m_RespawnDelayListener;

	override void OnInit(SCR_RespawnSystemComponent owner)
	{
		m_RosterPreparation = new MS_RosterPreparation(this);
		m_BodyRetirement = new MS_BodyRetirement(this);
		m_Validation = MS_DeploymentValidationComponent.Cast(GetGame().GetGameMode().FindComponent(MS_DeploymentValidationComponent));
		if (m_Validation) m_Validation.Initialize(m_RosterPreparation);
		super.OnInit(owner);
		m_RespawnDelayController = new VDEP_PlayerRespawnDelayController();
		m_RespawnDelayListener = new MS_RespawnDelayListener(this);
	}

	bool ResolveVoroPlayerLoadout(
		int playerId,
		out SCR_BasePlayerLoadout playerLoadout)
	{
		playerLoadout = null;
		if (playerId <= 0 || !GetGame())
			return false;

		SCR_PlayerLoadoutComponent loadoutComponent =
			GetPlayerLoadoutComponent_S(playerId);
		SCR_LoadoutManager loadoutManager = GetGame().GetLoadoutManager();
		FactionKey factionKey;
		if (!loadoutComponent || !loadoutManager
			|| !m_RosterPreparation.FindAssignedFaction(playerId, factionKey))
		{
			return false;
		}

		playerLoadout = loadoutComponent.GetAssignedLoadout();
		SCR_FactionPlayerLoadout factionLoadout =
			SCR_FactionPlayerLoadout.Cast(playerLoadout);
		if (factionLoadout
			&& factionLoadout.GetFactionKey() != factionKey)
		{
			playerLoadout = null;
		}
		if (HasLoadoutResource(playerLoadout))
			return true;

		Faction faction = GetGame().GetFactionManager().GetFactionByKey(
			factionKey
		);
		SCR_BasePlayerLoadout requestedLoadout;
		if (faction)
			requestedLoadout = loadoutManager.GetRandomFactionLoadout(faction);
		if (!HasLoadoutResource(requestedLoadout)
			|| !loadoutComponent.RequestLoadout(requestedLoadout))
		{
			return false;
		}

		// Loadout assignment goes through the normal replicated controller
		// request. Submit the VoroDeploy request only after the authority reports
		// that exact loadout as assigned on a subsequent attempt.
		return false;
	}

	protected bool HasLoadoutResource(SCR_BasePlayerLoadout loadout)
	{
		if (!loadout) return false;
		if (loadout.Type() == SCR_FactionPlayerLoadout)
			return !SCR_FactionPlayerLoadout.Cast(loadout).GetDefaultLoadoutResource().IsEmpty();
		return !loadout.GetLoadoutResource().IsEmpty();
	}

	void EnterBodylessTransition(string reason)
	{
		m_BodyRetirement.EnterBodylessTransition(reason);
	}

	void ReleaseTransitionSpawnHold()
	{
		if (!m_bBodylessTransitionHold)
			return;

		m_bBodylessTransitionHold = false;
	}

	void HoldForRetirement()
	{
		m_bBodylessTransitionHold = true;
		if (m_RespawnDelayController)
			m_RespawnDelayController.CancelAll("match_retirement");
		m_mAdmissionRetries.Clear();
		m_sOrdinaryDeathCandidates.Clear();
	}

	// The host polls this before disposing warmup props and constructing the
	// combat arena. Its start deadline bounds any possession that will not end.
	MS_EOperationStatus PollWarmupBodyCleanupBeforeCombat(int matchSequence, out string failureReason)
	{
		return m_BodyRetirement.PollWarmupBodyCleanupBeforeCombat(matchSequence, failureReason);
	}

	bool RetireAllPlayersForRoundStart(int matchSequence)
	{
		return m_BodyRetirement.RetireAllPlayersForRoundStart(matchSequence);
	}

	MS_ETransitionRetireBarrierStatus BeginMatchRetirementBarrier(
		int matchSequence)
	{
		return m_BodyRetirement.BeginMatchRetirementBarrier(matchSequence);
	}

	MS_ETransitionRetireBarrierStatus PollTransitionRetireBarrier()
	{
		return m_BodyRetirement.PollTransitionRetireBarrier();
	}

	MS_ETransitionRetireBarrierStatus GetTransitionRetireBarrierStatus()
	{
		return m_BodyRetirement.GetTransitionRetireBarrierStatus();
	}

	bool IsTransitionRetireBarrierFor(int matchSequence, string context)
	{
		return m_BodyRetirement.IsTransitionRetireBarrierFor(matchSequence, context);
	}

	string GetTransitionRetireBarrierFailureReason()
	{
		return m_BodyRetirement.GetTransitionRetireBarrierFailureReason();
	}

	string GetTransitionRetireBarrierDetails()
	{
		return m_BodyRetirement.GetTransitionRetireBarrierDetails();
	}

	void ForceTransitionRetireBarrier(string reason)
	{
		m_BodyRetirement.ForceTransitionRetireBarrier(reason);
	}

	void CancelMatchGenerationCallbacks(string reason)
	{
		if (m_RespawnDelayController)
			m_RespawnDelayController.CancelAll(reason);
		m_sOrdinaryDeathCandidates.Clear();
		m_mAdmissionRetries.Clear();
		m_mGameplayAdmissionSequences.Clear();
		m_mRoundStartRespawnSequences.Clear();
		m_mRoundStartDeploymentSequences.Clear();
		m_mRoundStartDeploymentEntities.Clear();
		m_mWarmupRespawnSequences.Clear();
		m_mWarmupRespawnCompletedSequences.Clear();
		m_mWarmupPlacementSequences.Clear();
		m_mWarmupPlacedEntities.Clear();

		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(RetrySpawn);
			GetGame().GetCallqueue().Remove(RetrySpawnAfterDisplayMetadata);
			GetGame().GetCallqueue().Remove(VerifyWarmupSpawnPlacement);
			GetGame().GetCallqueue().Remove(VerifyHumanSpawnPlacement);
		}
		if (m_Validation) m_Validation.CancelAll();
		m_BodyRetirement.ClearWarmupBodies();
	}

	bool IsWarmupDeploymentReady()
	{
		return m_RosterPreparation.IsWarmupDeploymentReady();
	}

	string GetWarmupDeploymentValidationReason()
	{
		return m_RosterPreparation.GetWarmupDeploymentValidationReason();
	}

	// Authority names the warm-up area the coming match stages in and how the
	// entry's teams map onto its geo markers. Selection must land before any
	// warm-up deployment work runs, or the previous entry's area leaks into
	// this match.
	bool SelectWarmupArea(
		int warmupAreaId,
		notnull map<string, int> teamGeoAssignments,
		out string failureReason)
	{
		return m_RosterPreparation.SelectWarmupArea(warmupAreaId, teamGeoAssignments, failureReason);
	}

	// PREPARING owns SaltLine's reset now that connector positions are the round
	// assignment input. Resetting at the end of warm-up would erase those samples.
	MS_EOperationStatus PrepareWarmupDeployment(
		int matchSequence, out string failureReason)
	{
		return m_RosterPreparation.PrepareWarmupDeployment(matchSequence, failureReason);
	}

	void EnterWarmupDeployment(int matchSequence)
	{
		if (matchSequence != m_RosterPreparation.GetMatchSequence() || !GetGame())
			return;

		ReleaseTransitionSpawnHold();
		RespawnAllPlayersForWarmup(matchSequence);
		UpdateWarmupPlayers(matchSequence, true);
	}

	// PREPARING retires any previous body first. VoroDeploy resolves a final
	// transform while the player is bodyless, creates a new character there, and
	// only then asks the respawn system to hand control to it.
	protected int RespawnAllPlayersForWarmup(int matchSequence)
	{
		if (!GetGame())
			return -1;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return -1;

		if (m_iWarmupRespawnStatsSequence == matchSequence)
			return m_iWarmupRespawnIssuedCount;

		m_iWarmupRespawnStatsSequence = matchSequence;
		m_iWarmupRespawnIssuedCount = 0;
		m_iWarmupRespawnCompletedCount = 0;
		m_iWarmupRespawnFailedCount = 0;
		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		SL_TeamSelectionComponent saltLine =
			SL_TeamSelectionComponent.GetInstance();
		foreach (int playerId : playerIds)
		{
			if (playerId <= 0 || !playerManager.GetPlayerController(playerId))
				continue;
			if (!saltLine
				|| !saltLine.IsPlayerTeamDisplayMetadataReady(playerId))
			{
				QueueDisplayMetadataSpawnRetry(playerId);
				continue;
			}

			RequestFreshWarmupBody(
				playerId,
				playerManager.GetPlayerControlledEntity(playerId),
				matchSequence
			);
		}

		return m_iWarmupRespawnIssuedCount;
	}

	protected bool RequestFreshWarmupBody(
		int playerId,
		IEntity previousEntity,
		int matchSequence)
	{
		if (playerId <= 0 || matchSequence != m_RosterPreparation.GetMatchSequence())
			return false;
		if (m_mWarmupRespawnCompletedSequences.Contains(playerId)
			&& m_mWarmupRespawnCompletedSequences.Get(playerId) == matchSequence)
		{
			return true;
		}
		if (m_mWarmupRespawnSequences.Contains(playerId))
		{
			if (m_mWarmupRespawnSequences.Get(playerId) != matchSequence)
				return false;
			// The intent can precede metadata/loadout readiness. Resume its
			// submission without retiring or counting the same player again.
			DoSpawn_S(playerId);
			return true;
		}

		if (m_RespawnDelayController)
			m_RespawnDelayController.Cancel(playerId, "warmup_replacement");
		m_sOrdinaryDeathCandidates.RemoveItem(playerId);
		m_mWarmupRespawnSequences.Set(playerId, matchSequence);
		if (matchSequence == m_iWarmupRespawnStatsSequence)
			m_iWarmupRespawnIssuedCount++;

		MS_VoroSpawnAdapterComponent adapter =
			MS_VoroSpawnAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_VoroSpawnAdapterComponent
				)
			);
		bool adoptPendingSpawn = adapter
			&& adapter.IsHumanPlacementPending(playerId);
		if (!adoptPendingSpawn)
		{
			m_BodyRetirement.RetirePlayerBody(playerId, previousEntity);
			DoSpawn_S(playerId);
		}
		return true;
	}

	int GetWarmupRespawnIssuedCount(int matchSequence)
	{
		if (matchSequence != m_iWarmupRespawnStatsSequence)
			return -1;
		return m_iWarmupRespawnIssuedCount;
	}

	int GetWarmupRespawnCompletedCount(int matchSequence)
	{
		if (matchSequence != m_iWarmupRespawnStatsSequence)
			return -1;
		return m_iWarmupRespawnCompletedCount;
	}

	int GetWarmupRespawnFailedCount(int matchSequence)
	{
		if (matchSequence != m_iWarmupRespawnStatsSequence)
			return -1;
		return m_iWarmupRespawnFailedCount;
	}

	bool UpdateWarmupPlayers(
		int matchSequence,
		bool force = false)
	{
		return m_RosterPreparation.UpdateWarmupPlayers(matchSequence, force);
	}

	bool EnsureFreshWarmupBody(
		int playerId,
		IEntity playerEntity,
		int matchSequence)
	{
		if (playerId <= 0 || !playerEntity || playerEntity.IsDeleted()
			|| matchSequence != m_RosterPreparation.GetMatchSequence())
		{
			return false;
		}
		if (HasWarmupPlacement(playerId, matchSequence, playerEntity))
			return true;

		if (!GetGame() || !GetGame().GetGameMode())
			return false;
		MS_VoroSpawnAdapterComponent adapter =
			MS_VoroSpawnAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_VoroSpawnAdapterComponent
				)
			);
		// A final-position replacement is already being created. Never translate
		// the supplied character or create a second replacement.
		if (adapter && adapter.IsHumanPlacementPending(playerId))
			return true;
		// A body at an unresolved location is never relocated. Retire it and
		// submit an entityless placement request so the replacement can be
		// created at VoroDeploy's final transform.
		return RequestFreshWarmupBody(
			playerId,
			playerEntity,
			matchSequence
		);
	}

	VDEP_ESpawnMaterializeOutcome MaterializeVoroWarmupPlacement(
		int playerId,
		int matchSequence,
		SCR_BasePlayerLoadout playerLoadout,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!result || !playerLoadout || !GetGame())
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		MS_GeoDeploymentComponent deployment = m_RosterPreparation.ResolveGeoDeployment();
		if (!playerManager || !deploymentState || !deployment
			|| !playerManager.GetPlayerController(playerId)
			|| deploymentState.GetMatchSequence() != matchSequence
			|| !deploymentState.ShouldUseWarmupDeployment())
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}
		IEntity controlledEntity =
			playerManager.GetPlayerControlledEntity(playerId);
		if (controlledEntity && !controlledEntity.IsDeleted())
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		if (!deployment.IsInsideWarmupArea(result.m_vPosition))
		{
			PrintFormat(
				"MS_GEO_DEPLOYMENT event=placement_failed sequence=%1 playerId=%2 reason=resolved_outside_warmup position=%3",
				matchSequence,
				playerId,
				result.m_vPosition,
				level: LogLevel.ERROR
			);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		// Staged bodies are the neutral Mil Slop character, spawned fully
		// dressed from prefab data so no faction loadout is ever rendered in
		// the staging area. The faction loadout path remains for a world that
		// leaves neutral staging off.
		MS_WarmupLoadoutComponent warmupLoadout =
			MS_WarmupLoadoutComponent.GetInstance();
		bool stageMilSlopBody = warmupLoadout && warmupLoadout.IsEnabled();
		if (stageMilSlopBody
			&& warmupLoadout.GetWarmupCharacterPrefab(playerId).IsEmpty())
		{
			// SubmitWarmupSpawn refuses to enqueue until a required host choice
			// exists. Reaching materialization without one means that request is
			// stale; cancel it instead of creating a fallback or replacement body.
			PrintFormat(
				"MS_GEO_DEPLOYMENT event=materialization_cancelled sequence=%1 playerId=%2 reason=warmup_character_selection_missing",
				matchSequence,
				playerId,
				level: LogLevel.WARNING
			);
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}
		IEntity character;
		if (stageMilSlopBody)
		{
			character = SpawnWarmupStagingCharacter(
				playerId,
				warmupLoadout,
				result
			);
		}
		else
			character = SpawnVoroPlayerCharacter(playerId, playerLoadout, result);
		if (!character)
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		SCR_ChimeraCharacter chimeraCharacter =
			SCR_ChimeraCharacter.Cast(character);
		FactionKey expectedFactionKey;
		if (stageMilSlopBody)
			expectedFactionKey = MS_FactionConfiguratorEntity.MILSLOP_FACTION_KEY;
		else
			m_RosterPreparation.FindAssignedFaction(playerId, expectedFactionKey);
		if (expectedFactionKey.IsEmpty()
			|| !chimeraCharacter
			|| chimeraCharacter.GetFactionKey() != expectedFactionKey)
		{
			RplComponent.DeleteRplEntity(character, false);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		// The body waits here unpossessed until the whole cohort's placements
		// resolve. Announce it now so per-player garment presentation is in
		// place while other staged players can see it.
		PrestageWarmupLoadout(playerId, character);

		PrintFormat(
			"MS_GEO_DEPLOYMENT event=materialized sequence=%1 playerId=%2 position=%3 warmupArea=%4 enemySafety=%5 allySeparation=%6 positionSource=%7 snapshot=%8 possession=pending",
			matchSequence,
			playerId,
			result.m_vPosition,
			deployment.GetWarmupAreaLabel(),
			typename.EnumToString(
				VDEP_EEnemySafetyTier,
				result.m_eEnemySafety
			),
			typename.EnumToString(
				VDEP_EAllySeparationTier,
				result.m_eAllySeparation
			),
			typename.EnumToString(
				VDEP_ESpawnPositionSource,
				result.m_ePositionSource
			),
			result.m_iOverallAreaSerial,
			level: LogLevel.DEBUG
		);
		committedEntity = character;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

		void OnVoroPlayerMaterializationRolledBack(
		int playerId,
		VDEP_SpawnResult result,
		bool countedSpawn)
	{
		if (countedSpawn && m_mSpawnCounts.Contains(playerId))
		{
			int spawnCount = m_mSpawnCounts.Get(playerId) - 1;
			if (spawnCount <= 0)
				m_mSpawnCounts.Remove(playerId);
			else
				m_mSpawnCounts.Set(playerId, spawnCount);
		}
		int batchId;
		if (result)
			batchId = result.m_iBatchId;
		PrintFormat("MS_RESPAWN event=materialization_rolled_back playerId=%1 batchId=%2", playerId, batchId, level: LogLevel.DEBUG);
	}

	//! Creates a character at a position and X/Y/Z axis rotation, the angle order
	//! of IEntity.GetAngles.
	static GenericEntity SpawnCharacter(ResourceName prefab, vector position, vector angles, int outfitPlayerId = 0)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return null;
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.AnglesToMatrix(Vector(angles[1], angles[0], angles[2]), params.Transform);
		params.Transform[3] = position;
		GenericEntity character = GenericEntity.Cast(GetGame().SpawnEntityPrefab(resource, null, params));
		OPZO_BodyIdentityComponent profiles = OPZO_BodyIdentityComponent.GetInstance();
		if (character && outfitPlayerId > 0 && profiles && !profiles.ApplySpawnOutfit(outfitPlayerId, character))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(character);
			return null;
		}
		return character;
	}

	protected IEntity SpawnVoroPlayerCharacter(
		int playerId,
		SCR_BasePlayerLoadout playerLoadout,
		VDEP_SpawnResult result)
	{
		if (!m_RespawnSystem || !playerLoadout || !result)
			return null;
		MS_MatchEntityRegistry entities = m_MatchEntities;
		if (entities && !entities.IsOpen())
			return null;
		// The team's authored loadout replaces its faction kit; the loadout
		// hook below still puts the body in the team's faction. Until OPZO
		// has given the player a profile there is no telling which, so wait.
		FactionKey factionKey;
		ResourceName teamCharacter;
		MS_OPZOIdentityAdapterComponent identity = MS_OPZOIdentityAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
		if (identity && m_RosterPreparation.FindAssignedFaction(playerId, factionKey)
			&& !identity.ResolveCharacter(playerId, "", factionKey, teamCharacter))
		{
			return null;
		}
		int outfitPlayerId;
		ResourceName characterPrefab = teamCharacter;
		if (teamCharacter.IsEmpty())
		{
			characterPrefab = MS_FFARiflemanKits.PlayerCharacter(playerId, playerLoadout);
			if (characterPrefab.IsEmpty()) return null;
		}
		else
			outfitPlayerId = playerId;

		int benchmarkTick;
		int benchmarkAllocations;
		MS_SpawnBenchmark.StartPhase(benchmarkTick, benchmarkAllocations);
		GenericEntity character = SpawnCharacter(
			characterPrefab,
			result.m_vPosition,
			result.GetFacingRotationXYZ(),
			outfitPlayerId
		);
		MS_SpawnBenchmark.EndPhase("create", playerId, character, benchmarkTick, benchmarkAllocations);
		if (!character)
			return null;
		if (entities && !entities.Adopt(character, "player"))
			return null;
		MS_SpawnBenchmark.StartPhase(benchmarkTick, benchmarkAllocations);
		playerLoadout.OnLoadoutSpawned(character, playerId);
		MS_SpawnBenchmark.EndPhase("loadout", playerId, character, benchmarkTick, benchmarkAllocations);
		return character;
	}

	// Warm-up staging bodies come from the fully authored neutral character
	// prefab, not from any player loadout, so no loadout hook runs for them.
	protected IEntity SpawnWarmupStagingCharacter(
		int playerId,
		notnull MS_WarmupLoadoutComponent warmupLoadout,
		VDEP_SpawnResult result)
	{
		if (!m_RespawnSystem || !result)
			return null;
		MS_MatchEntityRegistry entities = m_WarmupEntities;
		if (entities && !entities.IsOpen())
			return null;
		MS_OPZOIdentityAdapterComponent identity = MS_OPZOIdentityAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
		if (identity && !identity.PrepareWarmupCharacterForSpawn(playerId))
			return null;
		ResourceName characterPrefab =
			warmupLoadout.GetWarmupCharacterPrefab(playerId);
		if (characterPrefab.IsEmpty())
			return null;

		int benchmarkTick;
		int benchmarkAllocations;
		MS_SpawnBenchmark.StartPhase(benchmarkTick, benchmarkAllocations);
		IEntity character = SpawnCharacter(
			characterPrefab,
			result.m_vPosition,
			result.GetFacingRotationXYZ(),
			outfitPlayerId: playerId
		);
		MS_SpawnBenchmark.EndPhase("create_warmup", playerId, character, benchmarkTick, benchmarkAllocations);
		if (entities && !entities.Adopt(character, "warmup_player"))
			return null;
		return character;
	}

	bool RequestVoroPlayerPossession(MS_HumanSpawnTransaction spawn)
	{
		if (spawn.m_Context.m_bWarmup && m_WarmupEntities && !m_WarmupEntities.IsOpen())
			return false;
		SCR_PossessSpawnData data = SCR_PossessSpawnData.FromEntity(spawn.m_Entity);
		data.m_MSPlacement = spawn;
		return spawn.m_PossessRequest.RequestRespawn(data);
	}

	override void OnPlayerSpawnResponse_S(SCR_SpawnRequestComponent requestComponent, SCR_ESpawnResult response)
	{
		SCR_PossessSpawnRequestComponent possession = SCR_PossessSpawnRequestComponent.Cast(requestComponent);
		if (response == SCR_ESpawnResult.OK || !possession || !possession.m_MSResponsePlacement)
		{
			super.OnPlayerSpawnResponse_S(requestComponent, response);
			return;
		}
		MS_HumanSpawnTransaction spawn = possession.m_MSResponsePlacement;
		if (spawn.m_Placement)
			GetGame().GetCallqueue().CallLater(spawn.m_Placement.RejectPendingHumanPossession,
				0, false, spawn, typename.EnumToString(SCR_ESpawnResult, response));
	}

	protected void VerifyWarmupSpawnPlacement(
		int playerId,
		IEntity entity,
		int matchSequence,
		vector expectedPosition)
	{
		if (!entity || entity.IsDeleted()
			|| !HasWarmupPlacement(playerId, matchSequence, entity))
		{
			return;
		}

		MS_GeoDeploymentComponent deployment = m_RosterPreparation.ResolveGeoDeployment();
		vector actualPosition = entity.GetOrigin();
		float horizontalError = vector.DistanceXZ(
			actualPosition,
			expectedPosition
		);
		bool inside = deployment
			&& deployment.IsInsideWarmupArea(actualPosition);
		bool placed = horizontalError <= 0.25 && inside;
		if (!placed)
		{
			PrintFormat(
				"MS_GEO_DEPLOYMENT checkpoint=placement result=%1 sequence=%2 playerId=%3 expected=%4 actual=%5 horizontalError=%6 warmupAreaInside=%7",
				placed,
				matchSequence,
				playerId,
				expectedPosition,
				actualPosition,
				horizontalError,
				inside,
				level: LogLevel.ERROR
			);
		}
	}

	bool HasWarmupPlacement(
		int playerId,
		int matchSequence,
		IEntity playerEntity)
	{
		return m_mWarmupPlacementSequences.Contains(playerId)
			&& m_mWarmupPlacementSequences.Get(playerId) == matchSequence
			&& m_mWarmupPlacedEntities.Contains(playerId)
			&& m_mWarmupPlacedEntities.Get(playerId) == playerEntity;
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

	// PREPARING owns this retryable transaction. Warm-up entry already reset
	// SaltLine, installed the shared geographic signals, and started sampling
	// staged player positions. Warm-up exit locks those samples exactly once;
	// later attempts reuse the same roster and repeat only consumer application.
	bool PrepareRoundRoster(int matchSequence)
	{
		return m_RosterPreparation.PrepareRoundRoster(matchSequence, m_bBodylessTransitionHold);
	}

	bool IsRoundRosterPrepared(int matchSequence)
	{
		return m_RosterPreparation.IsRoundRosterPrepared(matchSequence);
	}

	int GetRoundRosterResetCount(int matchSequence)
	{
		return m_RosterPreparation.GetRoundRosterResetCount(matchSequence);
	}

	int GetRoundRosterApplyAttemptCount(int matchSequence)
	{
		return m_RosterPreparation.GetRoundRosterApplyAttemptCount(matchSequence);
	}

	int GetRoundRosterBatchLockCount(int matchSequence)
	{
		return m_RosterPreparation.GetRoundRosterBatchLockCount(matchSequence);
	}

	int GetRoundRosterEligibleCount(int matchSequence)
	{
		return m_RosterPreparation.GetRoundRosterEligibleCount(matchSequence);
	}

	int GetRoundRosterAppliedCount(int matchSequence)
	{
		return m_RosterPreparation.GetRoundRosterAppliedCount(matchSequence);
	}

	int GetRoundRosterSaltLineSequence(int matchSequence)
	{
		return m_RosterPreparation.GetRoundRosterSaltLineSequence(matchSequence);
	}

	bool WasRoundRosterGeographic(int matchSequence)
	{
		return m_RosterPreparation.WasRoundRosterGeographic(matchSequence);
	}

	bool DoesRoundRosterMatchAppliedState(int matchSequence)
	{
		return m_RosterPreparation.DoesRoundRosterMatchAppliedState(matchSequence);
	}

	bool DoesRoundRosterMatchControlledEntities(int matchSequence)
	{
		return m_RosterPreparation.DoesRoundRosterMatchControlledEntities(matchSequence);
	}

	bool DoesRoundRosterMatchTargets(int matchSequence)
	{
		return m_RosterPreparation.DoesRoundRosterMatchTargets(matchSequence);
	}

	// Called only after the authoritative PREPARING -> STARTING transition has
	// retired every warm-up body and restored RainbowVeil. Resolve and
	// materialize replacements while the players are bodyless.
	int RespawnAllPlayersForRoundStart(int matchSequence)
	{
		if (!GetGame())
			return -1;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return -1;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		m_iRoundStartStatsSequence = matchSequence;
		m_iRoundStartIssuedCount = 0;
		m_iRoundStartCompletedCount = 0;
		m_iRoundStartFailedCount = 0;
		SL_TeamSelectionComponent saltLine =
			SL_TeamSelectionComponent.GetInstance();
		foreach (int playerId : playerIds)
		{
			if (playerId <= 0 || !playerManager.GetPlayerController(playerId))
				continue;
			if (!saltLine
				|| !saltLine.IsPlayerTeamDisplayMetadataReady(playerId))
			{
				QueueDisplayMetadataSpawnRetry(playerId);
				continue;
			}

			if (m_RespawnDelayController)
			{
				m_RespawnDelayController.Cancel(
					playerId,
					"round_start_replacement"
				);
			}
			m_sOrdinaryDeathCandidates.RemoveItem(playerId);
			m_mRoundStartRespawnSequences.Set(playerId, matchSequence);
			m_iRoundStartIssuedCount++;

			DoSpawn_S(playerId);
		}

		return m_iRoundStartIssuedCount;
	}

	int GetRoundStartIssuedCount(int matchSequence)
	{
		if (matchSequence != m_iRoundStartStatsSequence)
			return -1;

		return m_iRoundStartIssuedCount;
	}

	int GetRoundStartCompletedCount(int matchSequence)
	{
		if (matchSequence != m_iRoundStartStatsSequence)
			return -1;

		return m_iRoundStartCompletedCount;
	}

	int GetRoundStartFailedCount(int matchSequence)
	{
		if (matchSequence != m_iRoundStartStatsSequence)
			return -1;

		return m_iRoundStartFailedCount;
	}

	override protected void DoSpawn_S(int playerId)
	{
		if (IsHostFailureSpawnBlocked(playerId))
			return;
		if (m_bBodylessTransitionHold)
			return;

		SL_TeamSelectionComponent displaySaltLine =
			SL_TeamSelectionComponent.GetInstance();
		if (!displaySaltLine
			|| !displaySaltLine.IsPlayerTeamDisplayMetadataReady(playerId))
		{
			QueueDisplayMetadataSpawnRetry(playerId);
			return;
		}
		displaySaltLine.SetConnectorEligible(playerId, true);
		ClearMetadataSpawnRetry(playerId);
		if (m_RespawnDelayController
			&& m_RespawnDelayController.IsPending(playerId))
		{
			return;
		}
		// Warmup resets SaltLine's committed assignments. The connection-local
		// faction cache can survive an interrupted match, while loadout requests
		// require a current committed assignment. Re-establish it before spawning.
		FactionKey cachedFaction;
		FactionKey committedFaction = m_RosterPreparation.GetFactionKeyForSaltLineTeam(
			displaySaltLine.GetAssignedTeam(playerId));
		if (!m_RosterPreparation.FindAssignedFaction(playerId, cachedFaction)
			|| cachedFaction != committedFaction)
		{
			SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
			SL_FactionIntegrationComponent factionIntegration =
				SL_FactionIntegrationComponent.GetInstance();
			bool saltLineReady = saltLine
				&& saltLine.IsServerAuthoritative()
				&& saltLine.IsTeamDisplayStateReady()
				&& factionIntegration
				&& factionIntegration.IsConfigurationReady();
			if (!saltLineReady)
			{
				QueueSpawnRetry(playerId, "integration_services_not_ready");
				return;
			}

			if (!m_RosterPreparation.AssignPlayerWithSaltLine(playerId))
			{
				QueueSpawnRetry(playerId, "team_assignment_failed");
				return;
			}
		}

		if (!GetGame() || !GetGame().GetGameMode())
			return;
		MS_VoroSpawnAdapterComponent adapter =
			MS_VoroSpawnAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_VoroSpawnAdapterComponent
				)
			);
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (!adapter || !adapter.IsHumanReady() || !deploymentState)
		{
			QueueSpawnRetry(playerId, "deployment_services_not_ready");
			return;
		}
		if (adapter.IsHumanPlacementPending(playerId)
			|| adapter.IsHumanPlacementRetryBlocked(playerId))
		{
			m_mAdmissionRetries.Remove(playerId);
			return;
		}

		MS_EPlayerEntry entry = MS_EPlayerEntry.LATE_JOIN;
		if (m_mGameplayAdmissionSequences.Contains(playerId)
			&& m_mGameplayAdmissionSequences.Get(playerId) == deploymentState.GetMatchSequence())
			entry = MS_EPlayerEntry.RESPAWN;
		else if (m_mRoundStartRespawnSequences.Contains(playerId) || deploymentState.ShouldUseRoundStartDeployment())
			entry = MS_EPlayerEntry.ROUND_START;
		if (deploymentState.HandlePlayerEntry(playerId, entry))
		{
			m_mAdmissionRetries.Remove(playerId);
			return;
		}
		MS_EPlayerAdmission admission = deploymentState.GetPlayerAdmission(playerId, entry);
		deploymentState.SetWaitingForNextMatch(playerId, admission == MS_EPlayerAdmission.WAIT_FOR_NEXT_MATCH);
		if (admission == MS_EPlayerAdmission.DEFER)
		{
			m_mAdmissionRetries.Remove(playerId);
			return;
		}
		if (admission == MS_EPlayerAdmission.WAIT_FOR_NEXT_MATCH)
		{
			m_mAdmissionRetries.Remove(playerId);
			return;
		}
		bool submitted;
		if (deploymentState.ShouldUseWarmupDeployment())
			submitted = adapter.SubmitWarmupSpawn(playerId);
		else
		{
			bool roundStart = entry == MS_EPlayerEntry.ROUND_START;
			if (roundStart && !m_mRoundStartRespawnSequences.Contains(playerId))
			{
				m_mRoundStartRespawnSequences.Set(
					playerId,
					deploymentState.GetMatchSequence()
				);
				if (m_iRoundStartStatsSequence
					== deploymentState.GetMatchSequence())
				{
					m_iRoundStartIssuedCount++;
				}
			}
			submitted = adapter.SubmitHumanSpawn(
				playerId,
				entry
			);
		}
		if (!submitted)
		{
			QueueSpawnRetry(playerId, "submission_refused");
			return;
		}
		m_mAdmissionRetries.Remove(playerId);
	}

	override void OnPlayerSpawned_S(int playerId, IEntity entity)
	{
		super.OnPlayerSpawned_S(playerId, entity);
		m_mAdmissionRetries.Remove(playerId);
		if (m_RespawnDelayController)
			m_RespawnDelayController.Cancel(playerId, "spawn_completed");
		m_sOrdinaryDeathCandidates.RemoveItem(playerId);

		if (!entity)
			return;
		MS_VoroSpawnAdapterComponent adapter =
			MS_VoroSpawnAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_VoroSpawnAdapterComponent
				)
			);
		if (adapter && adapter.OnPlayerPossessed(playerId, entity))
			return;

		bool isRoundStartDeployment =
			m_mRoundStartRespawnSequences.Contains(playerId)
			|| IsRoundStartDeploymentEntity(
				playerId,
				entity,
				m_iRoundStartStatsSequence
			);
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (deploymentState)
			deploymentState.ConfigurePlayerForCurrentPhase(
				playerId,
				entity,
				"player_spawned"
			);

		if (deploymentState
			&& deploymentState.ShouldUseWarmupDeployment()
			&& !isRoundStartDeployment)
		{
			if (!EnsureFreshWarmupBody(
				playerId,
				entity,
				deploymentState.GetMatchSequence()
			))
			{
				PrintFormat(
					"MS_GEO_DEPLOYMENT event=spawn_placement_deferred sequence=%1 playerId=%2",
					deploymentState.GetMatchSequence(),
					playerId,
					level: LogLevel.WARNING
				);
			}
			return;
		}

	}

	VDEP_ESpawnMaterializeOutcome MaterializeVoroHumanPlacement(
		int playerId,
		int matchSequence,
		string saltLineTeam,
		bool roundStart,
		SCR_BasePlayerLoadout playerLoadout,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!result || !playerLoadout || !GetGame())
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;

		PlayerManager playerManager = GetGame().GetPlayerManager();
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (!playerManager || !saltLine || !deploymentState
			|| !playerManager.GetPlayerController(playerId)
			|| saltLine.GetAssignedTeam(playerId) != saltLineTeam
			|| deploymentState.GetMatchSequence() != matchSequence
			|| deploymentState.GetMatchPhase()
				== MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}
		IEntity controlledEntity =
			playerManager.GetPlayerControlledEntity(playerId);
		if (controlledEntity && !controlledEntity.IsDeleted())
		{
			SCR_CharacterControllerComponent characterController =
				SCR_CharacterControllerComponent.Cast(
					controlledEntity.FindComponent(
						SCR_CharacterControllerComponent
					)
				);
			bool controlsDeadBody = characterController
				&& characterController.GetLifeState()
					== ECharacterLifeState.DEAD;
			// Both ordinary and round-start replacement may retain the corpse
			// while the fresh final-position body is created.
			if (!controlsDeadBody)
				return VDEP_ESpawnMaterializeOutcome.RETRY;
		}

		IEntity character = SpawnVoroPlayerCharacter(
			playerId,
			playerLoadout,
			result
		);
		if (!character)
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		SCR_ChimeraCharacter chimeraCharacter =
			SCR_ChimeraCharacter.Cast(character);
		FactionKey expectedFactionKey =
			m_RosterPreparation.GetFactionKeyForSaltLineTeam(saltLineTeam);
		if (expectedFactionKey.IsEmpty() || !chimeraCharacter
			|| chimeraCharacter.GetFactionKey() != expectedFactionKey)
		{
			RplComponent.DeleteRplEntity(character, false);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		int spawnCount = 1;
		if (m_mSpawnCounts.Contains(playerId))
			spawnCount = m_mSpawnCounts.Get(playerId) + 1;
		m_mSpawnCounts.Set(playerId, spawnCount);
		string spawnKind = "initial";
		if (spawnCount > 1)
			spawnKind = "respawn";

		FactionKey factionKey = expectedFactionKey;
		string placementCheckpoint = string.Format(
			"MS_RESPAWN event=placed actor=human kind=%1 playerId=%2 faction=%3 spawnCount=%4 enemySafety=%5 allySeparation=%6 positionSource=%7",
			spawnKind,
			playerId,
			factionKey,
			spawnCount,
			typename.EnumToString(VDEP_EEnemySafetyTier, result.m_eEnemySafety),
			typename.EnumToString(VDEP_EAllySeparationTier, result.m_eAllySeparation),
			typename.EnumToString(VDEP_ESpawnPositionSource, result.m_ePositionSource)
		);
		placementCheckpoint += string.Format(
			" position=%1 snapshot=%2 teamSpawnAreaApplied=%3",
			result.m_vPosition,
			result.m_iOverallAreaSerial,
			result.m_bTeamSpawnAreaApplied
		);
		placementCheckpoint += string.Format(
			" overallCapacityFallbackApplied=%1",
			result.m_bOverallCapacityFallbackApplied
		);
		Print(placementCheckpoint, level: LogLevel.DEBUG);

		GetGame().GetCallqueue().CallLater(
			VerifyHumanSpawnPlacement,
			100,
			false,
			playerId,
			character,
			result,
			spawnCount
		);

		if (m_Validation) m_Validation.OnHumanMaterialized(playerId, character, factionKey, result, spawnCount);

		committedEntity = character;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	void OnVoroHumanPlacementCancelled(int playerId, IEntity entity)
	{
		if (!entity || entity.IsDeleted() || !GetGame())
			return;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager
			|| playerManager.GetPlayerControlledEntity(playerId) != entity)
		{
			return;
		}
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (deploymentState)
			deploymentState.ConfigurePlayerForCurrentPhase(
				playerId,
				entity,
				"voro_placement_cancelled"
			);
	}

	bool IsRoundStartRespawnPending(int playerId)
	{
		return m_mRoundStartRespawnSequences.Contains(playerId);
	}

	// The adapter owns failure retry identity; spawn logic rechecks the active
	// match before entering its normal faction, metadata, and respawn gates.
	void RetryFailedVoroSpawn(int playerId, int matchSequence)
	{
		if (playerId <= 0 || !GetGame() || !GetGame().GetGameMode()
			|| !GetGame().GetPlayerManager()
			|| !GetGame().GetPlayerManager().GetPlayerController(playerId))
		{
			return;
		}
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (!deploymentState || !deploymentState.IsInitialized()
			|| deploymentState.GetMatchSequence() != matchSequence
			|| deploymentState.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE)
		{
			return;
		}
		DoSpawn_S(playerId);
	}

	void OnVoroPlayerPossessed(
		int playerId,
		IEntity entity,
		int matchSequence,
		bool warmup)
	{
		if (!entity || entity.IsDeleted())
			return;
		if (!warmup) m_mGameplayAdmissionSequences.Set(playerId, matchSequence);
		// A metadata-delayed warm-up intent can outlive its spawn scope. The
		// committed transaction identifies this body; the old intent does not.
		if (!warmup && m_mWarmupRespawnSequences.Contains(playerId)
			&& m_mWarmupRespawnSequences.Get(playerId) == matchSequence)
		{
			m_mWarmupRespawnSequences.Remove(playerId);
			m_mWarmupPlacementSequences.Remove(playerId);
			m_mWarmupPlacedEntities.Remove(playerId);
			PrintFormat("MS_RESPAWN event=stale_warmup_intent_cleared sequence=%1 playerId=%2", matchSequence, playerId, level: LogLevel.DEBUG);
		}
		if (warmup && m_mWarmupRespawnSequences.Contains(playerId)
			&& m_mWarmupRespawnSequences.Get(playerId) == matchSequence)
		{
			m_BodyRetirement.TrackWarmupBodyForCleanup(matchSequence, entity);
			m_mWarmupPlacementSequences.Set(playerId, matchSequence);
			m_mWarmupPlacedEntities.Set(playerId, entity);
			GetGame().GetCallqueue().CallLater(
				VerifyWarmupSpawnPlacement,
				100,
				false,
				playerId,
				entity,
				matchSequence,
				entity.GetOrigin()
			);
			SL_TeamSelectionComponent saltLine =
				SL_TeamSelectionComponent.GetInstance();
			if (saltLine)
			{
				saltLine.SampleConnectorPosition(
					playerId,
					entity.GetOrigin(),
					GetOperationTimestampMs()
				);
			}
			CompleteWarmupRespawn(playerId, entity);
		}
		if (m_mRoundStartRespawnSequences.Contains(playerId)
			&& m_mRoundStartRespawnSequences.Get(playerId) == matchSequence)
		{
			CompleteRoundStartRespawn(playerId, entity);
		}
		PrintFormat(
			"MS_RESPAWN event=possession_complete playerId=%1 sequence=%2 entity=%3",
			playerId,
			matchSequence,
			entity,
			level: LogLevel.DEBUG
		);
	}

	protected void CompleteWarmupRespawn(int playerId, IEntity entity)
	{
		if (!m_mWarmupRespawnSequences.Contains(playerId))
			return;

		int sequence = m_mWarmupRespawnSequences.Get(playerId);
		bool replaced = entity && !entity.IsDeleted();
		if (sequence == m_iWarmupRespawnStatsSequence)
		{
			if (replaced)
				m_iWarmupRespawnCompletedCount++;
			else
				m_iWarmupRespawnFailedCount++;
		}

		if (replaced)
		{
			m_mWarmupRespawnCompletedSequences.Set(playerId, sequence);
			IssueWarmupLoadout(playerId, entity, "warmup_respawn_complete");
		}
		else
		{
			PrintFormat(
				"MS_MATCH checkpoint=warmup_respawn_complete result=%1 sequence=%2 playerId=%3 oldEntity=%4 newEntity=%5",
				replaced,
				sequence,
				playerId,
				null,
				entity,
				level: LogLevel.ERROR
			);
		}
		m_mWarmupRespawnSequences.Remove(playerId);
	}

	// Best-effort dressing of a created but not yet possessed warm-up body. The
	// guaranteed application is IssueWarmupLoadout at possession, which re-checks
	// the body rather than trusting that this one succeeded.
	protected void PrestageWarmupLoadout(int playerId, IEntity entity)
	{
		MS_WarmupLoadoutComponent warmupLoadout =
			MS_WarmupLoadoutComponent.GetInstance();
		if (warmupLoadout && warmupLoadout.IsEnabled())
		{
			int benchmarkTick;
			int benchmarkAllocations;
			MS_SpawnBenchmark.StartPhase(benchmarkTick, benchmarkAllocations);
			warmupLoadout.PrestageWarmupLoadout(playerId, entity);
			MS_SpawnBenchmark.EndPhase("prestage", playerId, entity, benchmarkTick, benchmarkAllocations);
		}
	}

	// Every staged body reaches the player through this completion, so the
	// neutral warm-up profile is guaranteed here even when the pre-possession
	// attempt was refused or was undone by the possession itself.
	protected void IssueWarmupLoadout(
		int playerId,
		IEntity entity,
		string reason)
	{
		MS_WarmupLoadoutComponent warmupLoadout =
			MS_WarmupLoadoutComponent.GetInstance();
		if (!warmupLoadout || !warmupLoadout.IsEnabled())
			return;

		int benchmarkTick;
		int benchmarkAllocations;
		MS_SpawnBenchmark.StartPhase(benchmarkTick, benchmarkAllocations);
		bool applied = warmupLoadout.ApplyWarmupLoadout(playerId, entity, reason);
		MS_SpawnBenchmark.EndPhase("warmup_loadout", playerId, entity, benchmarkTick, benchmarkAllocations);
		if (applied)
			return;

		PrintFormat(
			"MS_MATCH checkpoint=warmup_loadout result=0 playerId=%1 entity=%2 context=%3",
			playerId,
			entity,
			reason,
			level: LogLevel.ERROR
		);
	}

	protected void CompleteRoundStartRespawn(int playerId, IEntity entity)
	{
		if (!m_mRoundStartRespawnSequences.Contains(playerId))
			return;

		int sequence = m_mRoundStartRespawnSequences.Get(playerId);
		bool replaced = entity && !entity.IsDeleted();
		if (sequence == m_iRoundStartStatsSequence)
		{
			if (replaced)
				m_iRoundStartCompletedCount++;
			else
				m_iRoundStartFailedCount++;
		}
		if (replaced)
		{
			// Retain the exact replacement identity through the rest of PREPARING
			// so a late entity-change callback cannot submit a warm-up replacement.
			m_mRoundStartDeploymentSequences.Set(playerId, sequence);
			m_mRoundStartDeploymentEntities.Set(playerId, entity);
		}
		else
		{
			PrintFormat(
				"MS_MATCH checkpoint=start_respawn_complete result=%1 sequence=%2 playerId=%3 oldEntity=%4 newEntity=%5",
				replaced,
				sequence,
				playerId,
				null,
				entity,
				level: LogLevel.ERROR
			);
		}
		m_mRoundStartRespawnSequences.Remove(playerId);
	}

	protected bool IsRoundStartDeploymentEntity(
		int playerId,
		IEntity entity,
		int matchSequence)
	{
		return entity
			&& m_mRoundStartDeploymentSequences.Contains(playerId)
			&& m_mRoundStartDeploymentSequences.Get(playerId) == matchSequence
			&& m_mRoundStartDeploymentEntities.Contains(playerId)
			&& m_mRoundStartDeploymentEntities.Get(playerId) == entity;
	}

	protected void VerifyHumanSpawnPlacement(
		int playerId,
		IEntity entity,
		VDEP_SpawnResult result,
		int spawnCount)
	{
		if (!entity || entity.IsDeleted())
			return;
		if (!m_mSpawnCounts.Contains(playerId)
			|| m_mSpawnCounts.Get(playerId) != spawnCount)
		{
			return;
		}

		vector expectedPosition = result.m_vPosition;
		bool surfaceAvailable = !result.m_Surface || result.m_Surface.TryGetBodyPosition(
			entity, result.m_vSurfaceLocalPosition, expectedPosition);
		vector actualPosition = entity.GetOrigin();
		float horizontalError = vector.DistanceXZ(
			actualPosition,
			expectedPosition
		);
		VDEP_SpawnGeometryComponent spawnGeometry =
			VDEP_SpawnGeometryComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					VDEP_SpawnGeometryComponent
				)
			);
		bool inside = spawnGeometry
			&& spawnGeometry.IsPositionInArea(actualPosition);
		bool placed = horizontalError <= 0.25 && inside && surfaceAvailable;
		LogLevel logLevel = LogLevel.DEBUG;
		if (!placed)
		{
			logLevel = LogLevel.ERROR;
			PrintFormat(
				"MS_RESPAWN checkpoint=placement result=%1 actor=human playerId=%2 spawnCount=%3 expected=%4 actual=%5 horizontalError=%6 playZoneInside=%7",
				placed,
				playerId,
				spawnCount,
				expectedPosition,
				actualPosition,
				horizontalError,
				inside,
				level: logLevel
			);
		}

		if (m_Validation) m_Validation.OnHumanPlacementVerified(playerId, spawnCount, placed, expectedPosition, actualPosition, horizontalError, inside, logLevel);
	}

	void OnHostConfigurationFailed()
	{
		if (!GetGame())
			return;
		GetGame().GetCallqueue().Remove(RetrySpawn);
		GetGame().GetCallqueue().Remove(RetrySpawnAfterDisplayMetadata);
		PlayerManager players = GetGame().GetPlayerManager();
		if (!players)
			return;
		array<int> playerIds = {};
		players.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
			IsHostFailureSpawnBlocked(playerId);
	}

	// Read the retained failure for both queued admissions and later joins.
	// Report once per connected controller and invalidate both retry tickets.
	protected bool IsHostFailureSpawnBlocked(int playerId)
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return false;
		MS_DeploymentStateComponent configuration = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent));
		if (!configuration || !configuration.HasHostFailed())
			return false;
		MS_PlayerSpawnRetry retry = GetAdmissionRetry(playerId);
		if (retry && !retry.m_bHostFailureReported)
		{
			retry.m_bSpawnScheduled = false;
			retry.m_bMetadataScheduled = false;
			retry.m_iSpawnTicket++;
			retry.m_iMetadataTicket++;
			retry.m_bHostFailureReported = true;
			PrintFormat("MS_ASSIGNMENT event=spawn_blocked playerId=%1 reason=host_failed detail=%2 action=restart_session",
				playerId, configuration.GetHostFailureReason(), level: LogLevel.ERROR);
		}
		return true;
	}

	protected bool IsCurrentCallbackPlayer(int playerId, PlayerController controller)
	{
		return playerId > 0 && controller && GetGame()
			&& GetGame().GetPlayerManager()
			&& GetGame().GetPlayerManager().GetPlayerController(playerId) == controller;
	}

	protected MS_PlayerSpawnRetry GetAdmissionRetry(int playerId)
	{
		if (playerId <= 0 || !GetGame() || !GetGame().GetPlayerManager())
			return null;
		PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(playerId);
		if (!controller)
			return null;
		MS_PlayerSpawnRetry retry;
		if (m_mAdmissionRetries.Find(playerId, retry) && retry
			&& retry.m_Controller == controller)
		{
			return retry;
		}
		retry = new MS_PlayerSpawnRetry(playerId, controller);
		m_mAdmissionRetries.Set(playerId, retry);
		return retry;
	}

	protected bool IsCurrentAdmissionRetry(MS_PlayerSpawnRetry retry)
	{
		if (!retry || !IsCurrentCallbackPlayer(retry.m_iPlayerId, retry.m_Controller))
			return false;
		MS_PlayerSpawnRetry current;
		return m_mAdmissionRetries.Find(retry.m_iPlayerId, current) && current == retry;
	}

	protected void ClearMetadataSpawnRetry(int playerId)
	{
		MS_PlayerSpawnRetry retry;
		if (!m_mAdmissionRetries.Find(playerId, retry) || !retry)
			return;
		retry.m_iMetadataAttempts = 0;
		retry.m_bMetadataScheduled = false;
		retry.m_iMetadataTicket++;
	}

	protected void QueueSpawnRetry(int playerId, string reason)
	{
		MS_PlayerSpawnRetry retry = GetAdmissionRetry(playerId);
		if (!retry || retry.m_bSpawnScheduled)
			return;
		retry.m_iSpawnAttempts++;
		int retryDelay = MS_SPAWN_RETRY_MS;
		if (retry.m_iSpawnAttempts >= MS_SPAWN_SLOW_RETRY_ATTEMPTS)
			retryDelay = MS_SPAWN_SLOW_RETRY_MS;
		retry.m_bSpawnScheduled = true;
		retry.m_iSpawnTicket++;
		GetGame().GetCallqueue().CallLater(
			RetrySpawn, retryDelay, false, retry, retry.m_iSpawnTicket
		);
		if (retry.m_iSpawnAttempts != MS_SPAWN_SLOW_RETRY_ATTEMPTS)
			return;

		PrintFormat(
			"MS_ASSIGNMENT event=spawn_blocked playerId=%1 reason=%2 attempts=%3",
			playerId,
			reason,
			retry.m_iSpawnAttempts,
			level: LogLevel.ERROR
		);
		MS_VoroSpawnAdapterComponent adapter = MS_VoroSpawnAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_VoroSpawnAdapterComponent)
		);
		if (adapter)
			adapter.TryReleaseTransitionPossessionWave();
	}

	// Still retried, but nobody else waits for this player.
	bool IsSpawnBlocked(int playerId)
	{
		MS_PlayerSpawnRetry retry;
		return m_mAdmissionRetries.Find(playerId, retry) && retry
			&& retry.m_iSpawnAttempts >= MS_SPAWN_SLOW_RETRY_ATTEMPTS;
	}

	protected void QueueDisplayMetadataSpawnRetry(int playerId)
	{
		if (IsHostFailureSpawnBlocked(playerId))
			return;
		MS_PlayerSpawnRetry retry = GetAdmissionRetry(playerId);
		if (!retry || retry.m_bMetadataScheduled)
			return;

		retry.m_iMetadataAttempts++;
		if (retry.m_iMetadataAttempts == MS_DISPLAY_METADATA_SLOW_RETRY_ATTEMPTS)
		{
			PrintFormat(
				"MS_ASSIGNMENT event=player_gated playerId=%1 reason=team_display_metadata_unacknowledged attempts=%2",
				playerId,
				retry.m_iMetadataAttempts,
				level: LogLevel.WARNING
			);
		}

		int retryDelay = MS_DISPLAY_METADATA_RETRY_MS;
		if (retry.m_iMetadataAttempts >= MS_DISPLAY_METADATA_SLOW_RETRY_ATTEMPTS)
			retryDelay = MS_DISPLAY_METADATA_SLOW_RETRY_MS;
		retry.m_bMetadataScheduled = true;
		retry.m_iMetadataTicket++;
		GetGame().GetCallqueue().CallLater(
			RetrySpawnAfterDisplayMetadata,
			retryDelay,
			false,
			retry,
			retry.m_iMetadataTicket
		);
	}

	protected void RetrySpawnAfterDisplayMetadata(MS_PlayerSpawnRetry retry, int ticket)
	{
		if (!IsCurrentAdmissionRetry(retry) || !retry.m_bMetadataScheduled
			|| retry.m_iMetadataTicket != ticket)
		{
			return;
		}
		retry.m_bMetadataScheduled = false;
		int playerId = retry.m_iPlayerId;
		PlayerManager playerManager = GetGame().GetPlayerManager();

		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (deploymentState && deploymentState.ShouldUseWarmupDeployment())
		{
			RequestFreshWarmupBody(
				playerId,
				playerManager.GetPlayerControlledEntity(playerId),
				deploymentState.GetMatchSequence()
			);
			return;
		}

		DoSpawn_S(playerId);
	}

	protected void RetrySpawn(MS_PlayerSpawnRetry retry, int ticket)
	{
		if (!IsCurrentAdmissionRetry(retry) || !retry.m_bSpawnScheduled
			|| retry.m_iSpawnTicket != ticket)
		{
			return;
		}
		retry.m_bSpawnScheduled = false;
		DoSpawn_S(retry.m_iPlayerId);
	}

	override void OnPlayerKilled_S(
		int playerId,
		IEntity playerEntity,
		IEntity killerEntity,
		notnull Instigator killer)
	{
		bool transitionKillConfirmed = m_BodyRetirement.ConfirmTransitionPlayerKilled(
			playerId,
			playerEntity
		);
		if (!transitionKillConfirmed)
		{
			if (BeginOrReuseOrdinaryRespawnDelay(playerId, "player_killed"))
				m_sOrdinaryDeathCandidates.Insert(playerId);
			else
				m_sOrdinaryDeathCandidates.RemoveItem(playerId);
		}
		super.OnPlayerKilled_S(
			playerId,
			playerEntity,
			killerEntity,
			killer
		);
	}

	override void OnPlayerEntityLost_S(int playerId)
	{
		m_BodyRetirement.OnPlayerEntityLost(playerId);
		if (m_sOrdinaryDeathCandidates.Contains(playerId))
		{
			if (!BeginOrReuseOrdinaryRespawnDelay(playerId, "entity_lost"))
				m_sOrdinaryDeathCandidates.RemoveItem(playerId);
		}
		super.OnPlayerEntityLost_S(playerId);
	}

	protected bool BeginOrReuseOrdinaryRespawnDelay(
		int playerId,
		string eventContext)
	{
		if (!m_RespawnDelayController || !m_RespawnDelayListener
			|| playerId <= 0 || !GetGame() || !GetGame().GetGameMode())
		{
			return false;
		}
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (!deploymentState || deploymentState.GetMatchPhase()
			!= MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
		{
			return false;
		}
		if (!deploymentState.CanSpawnPlayer(playerId, MS_EPlayerEntry.RESPAWN)) return false;
		// The spawn attempt that follows this death then waits for the next match.
		if (!deploymentState.HasTimeToRespawn())
		{
			deploymentState.SetWaitingForNextMatch(playerId, true);
			return false;
		}
		MS_DeploymentStateComponent runtimeConfig =
			MS_DeploymentStateComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_DeploymentStateComponent
				)
			);
		int delaySeconds;
		if (runtimeConfig)
			delaySeconds = runtimeConfig.GetRespawnDelaySeconds();
		if (delaySeconds <= 0)
			return false;

		return m_RespawnDelayController.BeginOrReuse(
			playerId,
			eventContext,
			delaySeconds * 1000,
			m_RespawnDelayListener
		) > 0;
	}

	void OnRespawnDelayElapsed(int playerId, int generation)
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager || !playerManager.GetPlayerController(playerId))
		{
			m_sOrdinaryDeathCandidates.RemoveItem(playerId);
			return;
		}
		IEntity controlledEntity =
			playerManager.GetPlayerControlledEntity(playerId);
		if (controlledEntity && !controlledEntity.IsDeleted())
		{
			SCR_CharacterControllerComponent characterController =
				SCR_CharacterControllerComponent.Cast(
					controlledEntity.FindComponent(
						SCR_CharacterControllerComponent
					)
				);
			if (!characterController || characterController.GetLifeState()
				!= ECharacterLifeState.DEAD)
			{
				m_sOrdinaryDeathCandidates.RemoveItem(playerId);
				return;
			}
		}
		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (!deploymentState || deploymentState.GetMatchPhase()
			!= MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
		{
			m_sOrdinaryDeathCandidates.RemoveItem(playerId);
			return;
		}

		m_sOrdinaryDeathCandidates.RemoveItem(playerId);
		DoSpawn_S(playerId);
	}

	override void OnPlayerEntityChanged_S(
		int playerId,
		IEntity previousEntity,
		IEntity newEntity)
	{
		super.OnPlayerEntityChanged_S(playerId, previousEntity, newEntity);
		if (!newEntity)
			return;
		MS_VoroSpawnAdapterComponent spawnAdapter =
			MS_VoroSpawnAdapterComponent.Cast(
				GetGame().GetGameMode().FindComponent(
					MS_VoroSpawnAdapterComponent
				)
			);
		if (spawnAdapter
			&& spawnAdapter.OnPlayerPossessed(playerId, newEntity))
			return;

		MS_DeploymentStateComponent deploymentState = MS_DeploymentStateComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent)
		);
		if (deploymentState)
		{
			deploymentState.ConfigurePlayerForCurrentPhase(
				playerId,
				newEntity,
				"player_entity_changed"
			);
			bool isRoundStartDeployment =
				m_mRoundStartRespawnSequences.Contains(playerId)
				|| IsRoundStartDeploymentEntity(
					playerId,
					newEntity,
					deploymentState.GetMatchSequence()
				);
			if (deploymentState.ShouldUseWarmupDeployment()
				&& !isRoundStartDeployment)
			{
				EnsureFreshWarmupBody(
					playerId,
					newEntity,
					deploymentState.GetMatchSequence()
				);
			}
		}
	}

	override void OnPlayerDisconnected_S(int playerId, KickCauseCode cause, int timeout)
	{
		m_mAdmissionRetries.Remove(playerId);
		if (m_Validation) m_Validation.CancelPlayerValidationCallbacks(playerId);
		m_BodyRetirement.OnPlayerDisconnected(playerId);
		if (m_RespawnDelayController)
			m_RespawnDelayController.Cancel(playerId, "disconnect");
		m_sOrdinaryDeathCandidates.RemoveItem(playerId);
		MS_VoroSpawnAdapterComponent adapter = MS_VoroSpawnAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_VoroSpawnAdapterComponent)
		);
		if (adapter)
			adapter.CancelHuman(playerId);
		m_mSpawnCounts.Remove(playerId);
		m_mGameplayAdmissionSequences.Remove(playerId);
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (state) state.SetWaitingForNextMatch(playerId, false);
		m_mRoundStartRespawnSequences.Remove(playerId);
		m_mRoundStartDeploymentSequences.Remove(playerId);
		m_mRoundStartDeploymentEntities.Remove(playerId);
		m_mWarmupRespawnSequences.Remove(playerId);
		m_mWarmupRespawnCompletedSequences.Remove(playerId);
		m_mWarmupPlacementSequences.Remove(playerId);
		m_mWarmupPlacedEntities.Remove(playerId);
		m_RosterPreparation.OnPlayerDisconnected(playerId);

		super.OnPlayerDisconnected_S(playerId, cause, timeout);
		// Engine callbacks during disconnection cannot leave another retry armed
		// for the departing controller.
		m_mAdmissionRetries.Remove(playerId);
	}

	// Placement receipts and admission remain owned by the engine spawn bridge.
	void ResetWarmupPlacementReceipts()
	{
		m_mRoundStartDeploymentSequences.Clear();
		m_mRoundStartDeploymentEntities.Clear();
		m_mWarmupPlacementSequences.Clear();
		m_mWarmupPlacedEntities.Clear();
	}

	void OnWarmupBodiesCleaned()
	{
		m_mWarmupRespawnCompletedSequences.Clear();
		m_mWarmupPlacementSequences.Clear();
		m_mWarmupPlacedEntities.Clear();
	}

	bool IsWarmupRespawnPending(int playerId)
	{
		return m_mWarmupRespawnSequences.Contains(playerId);
	}

	void HoldTransitionSpawns()
	{
		m_bBodylessTransitionHold = true;
	}

	void CancelRespawnForRetirement(int playerId, string context)
	{
		if (m_RespawnDelayController)
			m_RespawnDelayController.Cancel(playerId, context);
		m_sOrdinaryDeathCandidates.RemoveItem(playerId);
	}

	void ForgetOrdinaryDeath(int playerId)
	{
		m_sOrdinaryDeathCandidates.RemoveItem(playerId);
	}

	void ScheduleFactionIntegrationValidation(int playerId, FactionKey factionKey)
	{
		if (m_Validation) m_Validation.ScheduleFactionIntegrationValidation(playerId, factionKey);
	}
}
