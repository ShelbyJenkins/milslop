[BaseContainerProps()]
class AL_BotCharacterSettings
{
	[Attribute("", UIWidgets.EditBox, "Native faction key for this bot character.")]
	string m_sFactionKey;

	[Attribute("", UIWidgets.ResourceNamePicker, "Character prefab with this native faction affiliation.", "et")]
	ResourceName m_rCharacterPrefab;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional native CHARACTER catalog. When set, choose uniformly from its enabled entries on every spawn/refill instead of the single prefab.", "conf class=SCR_EntityCatalog")]
	ResourceName m_rCharacterCatalog;

	// A malformed authored pool is an error, not a silent fallback to a rifleman.
	bool LoadResources(notnull array<ref Resource> resources, out string reason)
	{
		resources.Clear();
		reason = "";
		array<ResourceName> prefabs = {};
		if (m_rCharacterCatalog.IsEmpty())
		{
			if (!m_rCharacterPrefab.IsEmpty())
				prefabs.Insert(m_rCharacterPrefab);
		}
		else
		{
			Resource resource = Resource.Load(m_rCharacterCatalog);
			if (!resource || !resource.IsValid() || !resource.GetResource())
			{
				reason = "bot_character_catalog_invalid:" + m_sFactionKey;
				return false;
			}
			BaseContainer container = resource.GetResource().ToBaseContainer();
			SCR_EntityCatalog catalog;
			if (container)
				catalog = SCR_EntityCatalog.Cast(BaseContainerTools.CreateInstanceFromContainer(container));
			if (!catalog || catalog.GetCatalogType() != EEntityCatalogType.CHARACTER)
			{
				reason = "bot_character_catalog_wrong_type:" + m_sFactionKey;
				return false;
			}
			// Read-only use: do not InitCatalog/register this selection pool as a
			// faction catalog. Uninitialized entries must be filtered explicitly.
			array<SCR_EntityCatalogEntry> entries = {};
			catalog.GetEntityList(entries);
			foreach (SCR_EntityCatalogEntry entry : entries)
			{
				if (!entry || !entry.IsEnabled())
					continue;
				ResourceName prefab = entry.GetPrefab();
				if (prefab.IsEmpty() || prefabs.Contains(prefab))
				{
					reason = "bot_character_catalog_empty_or_duplicate_entry:" + m_sFactionKey;
					return false;
				}
				prefabs.Insert(prefab);
			}
		}
		if (prefabs.IsEmpty())
		{
			reason = "bot_character_pool_empty:" + m_sFactionKey;
			return false;
		}
		foreach (ResourceName prefab : prefabs)
		{
			Resource resource = Resource.Load(prefab);
			if (!AL_FactionResourceValidation.ValidateCharacter(resource, m_sFactionKey, reason))
			{
				resources.Clear();
				return false;
			}
			resources.Insert(resource);
		}
		return true;
	}
}

// Positions are match-local. Delayed work also carries the key and sequence.
class AL_BotTeamState
{
	string m_sTeamKey;
	bool m_bHoldBotsAtSpawn;
	ref array<ref Resource> m_aCharacterResources = {};
	int m_iSpawned;
	int m_iDeaths;
	bool m_bInitialFillComplete;
	int m_iRefillCredits;
	bool m_bRefillScheduled;

	Resource SelectCharacterResource()
	{
		if (m_aCharacterResources.IsEmpty())
			return null;
		// Single-prefab configurations retain their old behavior and do not
		// consume an extra random draw. Pools are sampled per materialization.
		if (m_aCharacterResources.Count() == 1)
			return m_aCharacterResources[0];
		return m_aCharacterResources[Math.RandomInt(0, m_aCharacterResources.Count())];
	}
}

class AL_BotRecord
{
	int m_iTeam;
	string m_sTeamKey;
	int m_iMatchSequence;
	int m_iSerial;
	string m_sBotKey;
	IEntity m_Entity;
	SCR_AIGroup m_Group;
	AIWaypoint m_Waypoint;

	void AL_BotRecord(
		int team,
		int serial,
		string botKey,
		IEntity entity,
		SCR_AIGroup group,
		AIWaypoint waypoint,
		string teamKey,
		int matchSequence)
	{
		m_iTeam = team;
		m_sTeamKey = teamKey;
		m_iMatchSequence = matchSequence;
		m_iSerial = serial;
		m_sBotKey = botKey;
		m_Entity = entity;
		m_Group = group;
		m_Waypoint = waypoint;
	}
}

[ComponentEditorProps(category: "GameScripted/AggressiveLoitering", description: "Fills configured Aggressive Loitering teams with AI and keeps them filled.")]
class AL_BotPopulationComponentClass : MS_BotSpawnProviderComponentClass
{
}

class AL_BotPopulationComponent : MS_BotSpawnProviderComponent
{
	protected static const int AL_RESPAWN_VALIDATION_KILL_DELAY_MS = 20000;

	// Bot timing policy. Deliberately not authorable on this component: the
	// resolved AL server configuration (the world root's pacing and the selected
	// matchup's rules, or their JSON/CLI override) replaces all six numeric policy
	// values through ApplyServerConfiguration before population starts.
	protected int m_iRefillDelayMs = 10000;
	protected int m_iSpawnIntervalMs = 100;
	protected int m_iReconcileIntervalMs = 500;
	protected int m_iDiagnosticIntervalMs = 30000;

	[Attribute("{4D8F21C7B3A95E10}Prefabs/AI/MS_Group_Base.et", UIWidgets.ResourceNamePicker, "Native AI group with logical match-layer membership. Aggressive Loitering gives every bot a dedicated group.", "et", category: "Aggressive Loitering Resources")]
	protected ResourceName m_rGroupPrefab;

	[Attribute("", UIWidgets.Object, "One character or combat catalog per faction key. Only teams configured with bot slots require a mapping.", category: "Aggressive Loitering Resources")]
	protected ref array<ref AL_BotCharacterSettings> m_aTeamCharacters;
	protected ref array<ref AL_BotTeamState> m_aTeams = {};

	[Attribute("{4D8F21C7B3A95E12}Prefabs/AI/AL_Waypoint_SearchAndDestroy.et", UIWidgets.ResourceNamePicker, "Combat waypoint retained by match ownership and placed inside the active play zone for every bot group.", "et", category: "Aggressive Loitering Resources")]
	protected ResourceName m_rWaypointPrefab;

	// Waypoint placement policy: same runtime-config ownership as the timing
	// values above.
	protected float m_fWaypointRadius = 20;
	protected float m_fCombatWaypointSpread = 10;
	protected vector m_vResolvedCombatCentre;
	protected int m_iResolvedCombatCentreSequence = -1;
	// False for a matchup without a convene marker: its bots get no waypoint.
	protected bool m_bBotsConvene;
	protected string m_sLastCombatCentreReason;

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	protected bool m_bComponentStarted;
	// The registry retains bots after they leave the live roster. Only groups
	// join the logical layer; character transforms remain independent.
	protected IEntity m_MatchActorsLayer;
	protected ref MS_MatchEntityRegistry m_MatchEntities;
	protected ref MS_BotVehicleBoarding m_Boarding;
	protected ref MS_BotWalkAboard m_WalkAboard;
	protected bool m_bLivePopulationEnabled;
	protected bool m_bInitialPopulationEnabled;
	protected bool m_bInitialAdvanceScheduled;
	protected bool m_bInitialPopulationReadyLogged;
	protected int m_iInitialPopulationSequence;
	protected int m_iInitialTeamCursor;
	protected float m_fInitialPopulationStartedAtMs;
	protected int m_iNextSerial;
	protected float m_fStartedAtMs;
	protected bool m_bRosterSyncSeen;
	protected bool m_bRespawnValidationRequested;
	protected bool m_bRespawnValidationKillIssued;
	protected bool m_bRespawnValidationReplacementSeen;
	protected string m_sRespawnValidationBotKey;
	protected int m_iRespawnValidationOriginalSerial;

	protected ref Resource m_GroupResource;
	protected ref Resource m_WaypointResource;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected VDEP_SpawnGeometryComponent m_SpawnGeometry;
	protected AL_TeamScoreComponent m_TeamScore;
	protected RV_PlayZoneComponent m_PlayZone;
	protected AL_RuntimeConfigComponent m_RuntimeConfig;
	protected MS_VoroSpawnAdapterComponent m_VoroSpawnAdapter;
	protected ref array<ref AL_BotRecord> m_aBots = {};
	// A replacement request reserves, but does not consume, one delayed refill
	// credit.  The team value lets roster churn release the exact reservation
	// without guessing from a bot-key namespace.
	protected ref map<string, int> m_mRefillCreditReservations =
		new map<string, int>();
	// A deterministic materialization failure must not be turned into a hot
	// resubmit loop by the population poll. The logical slot stays absent until
	// roster churn removes it or a new match generation resets fill state.
	protected ref map<string, bool> m_mTerminalSpawnFailures =
		new map<string, bool>();
	protected ref array<string> m_aKnownBotSlotKeys = {};
	protected ref AL_BotAvailabilityTracker m_Availability =
		new AL_BotAvailabilityTracker();
	// A destroyed bot moves out of the live population immediately, but remains
	// resolvable for the rest of the current death-event dispatch. This keeps
	// score resolution independent of game-mode component callback order.
	protected ref array<ref AL_BotRecord> m_aRecentlyDestroyedBots = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		// Attribute data is already loaded here; never initialize the authored
		// array at declaration/construction time and discard its entries.
		if (!m_aTeamCharacters)
			m_aTeamCharacters = {};
		m_Owner = owner;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
		m_RuntimeConfig = AL_RuntimeConfigComponent.Cast(
			owner.FindComponent(AL_RuntimeConfigComponent)
		);
	}

	void ActivateGameplay()
	{
		if (m_bIsProxy || m_bComponentStarted)
			return;
		m_bRespawnValidationRequested = System.IsCLIParam("alRespawnKillBot")
			|| System.IsCLIParam("alRespawnKillUS");
		if (m_bRespawnValidationRequested)
		{
			PrintFormat(
				"AL_RESPAWN_VALIDATION event=armed command=-alRespawnKillBot faction=first_active_bot killDelayMs=%1",
				AL_RESPAWN_VALIDATION_KILL_DELAY_MS
			);
		}

		m_GroupResource = Resource.Load(m_rGroupPrefab);
		m_WaypointResource = Resource.Load(m_rWaypointPrefab);
		m_bComponentStarted = true;

		BaseWorld world = GetGame().GetWorld();
		if (world)
			m_fStartedAtMs = world.GetWorldTime();

		InitialiseStaticBotSubsystem();
	}

	protected void InitialiseStaticBotSubsystem()
	{
		if (!m_bComponentStarted || m_bIsProxy)
			return;

		string failureReason;
		if (!ValidateResources(failureReason))
		{
			SetStaticAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_SERVER,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_SERVER,
				failureReason
			);
			return;
		}

		ResolveStaticServices();
		if (!ValidateStaticServiceReferences(failureReason))
		{
			SetStaticAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_MODE,
				failureReason
			);
			return;
		}

		SetStaticAvailability(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DORMANT,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			"static_resources_ready"
		);
	}

	override void OnGameEnd()
	{
		if (!m_bIsProxy)
		{
			StopMatchPopulation();
			foreach (AL_BotRecord record : m_aBots)
				NotifyBotActorReleased(record);
			m_bComponentStarted = false;
			GetGame().GetCallqueue().Remove(CleanupFailedGeneration);
			GetGame().GetCallqueue().Remove(DeleteGroup);
			GetGame().GetCallqueue().Remove(DeleteEntity);
			GetGame().GetCallqueue().Remove(DetachCorpseAndDeleteGroup);
			GetGame().GetCallqueue().Remove(ForgetDestroyedBotRecord);
		}
		m_aRecentlyDestroyedBots.Clear();

		super.OnGameEnd();
	}

	// PREPARING remains bot-free. Initial reconciliation is explicitly opened by
	// the match lifecycle after it publishes STARTING.
	bool IsReadyForMatch()
	{
		if (m_bIsProxy || !m_bComponentStarted || !m_Availability)
			return false;

		AL_EBotAvailabilityState state = m_Availability.GetState();
		return state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DORMANT
			|| state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE
			|| state
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DISABLED_BY_POLICY
			|| state
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_GENERATION;
	}

	bool IsDormant()
	{
		return !m_bIsProxy && m_Availability && m_Availability.IsDormant();
	}

	override bool IsActiveForGeneration(int matchSequence)
	{
		return !m_bIsProxy && m_Availability
			&& m_Availability.IsActiveForSequence(matchSequence);
	}

	bool IsDegradedForGeneration(int matchSequence)
	{
		return !m_bIsProxy && m_Availability
			&& m_Availability.IsDegradedForSequence(matchSequence);
	}

	AL_EBotAvailabilityState GetAvailabilityState()
	{
		if (!m_Availability)
		{
			return AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_UNINITIALIZED;
		}
		return m_Availability.GetState();
	}

	string GetAvailabilityStateName()
	{
		return typename.EnumToString(
			AL_EBotAvailabilityState,
			GetAvailabilityState()
		);
	}

	string GetAvailabilityReason()
	{
		if (!m_Availability)
			return "tracker_unavailable";
		return m_Availability.GetReason();
	}

	int GetActivationAttemptCount()
	{
		if (!m_Availability)
			return 0;
		return m_Availability.GetActivationAttempts();
	}

	bool ActivateGeneration(MS_MatchContext hostContext)
	{
		if (m_bIsProxy || !m_bComponentStarted || !m_Availability
			|| !hostContext)
		{
			return false;
		}

		AL_BotGenerationContext context = AL_BotGenerationContext.Create(
			hostContext.m_sArenaId,
			hostContext.m_iGeneration,
			hostContext.m_iMatchSequence,
			hostContext.m_sModeId,
			hostContext.m_sRulesetId,
			GetConfigRevision()
		);
		if (!m_Availability.BeginGenerationAttempt(context))
			return m_Availability.IsActiveForSequence(
				hostContext.m_iMatchSequence
			);

		string failureReason;
		if (!ValidateResources(failureReason))
		{
			SetGenerationAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_SERVER,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_SERVER,
				failureReason
			);
			return false;
		}

		ResolveStaticServices();
		if (!ValidateStaticServiceReferences(failureReason))
		{
			SetGenerationAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_MODE,
				failureReason
			);
			return false;
		}
		if (!m_RuntimeConfig.IsReady())
		{
			SetGenerationAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_MODE,
				"runtime_config_not_ready"
			);
			return false;
		}
		AL_Ruleset rules = m_TeamScore.GetRules();
		if (!rules || !rules.AllowsBots())
		{
			SetGenerationAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DISABLED_BY_POLICY,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_POLICY,
				"ruleset_disables_bots"
			);
			return false;
		}
		if (!ConfigureBotTeams(failureReason))
		{
			SetGenerationAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_MODE,
				failureReason
			);
			return false;
		}

		SynchronizeKnownBotSlots();
		array<ref SL_BotSlot> configuredBotSlots = m_SaltLine.GetBotSlots();
		if (!configuredBotSlots || configuredBotSlots.IsEmpty())
		{
			SetGenerationAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_DISABLED_BY_POLICY,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_POLICY,
				"configuration_disables_bots"
			);
			return false;
		}

		if (!m_PlayZone.IsReady())
			failureReason = "play_zone_snapshot_not_ready";
		else if (m_PlayZone.GetActiveZoneId() != hostContext.m_sArenaId)
			failureReason = "selected_arena_binding_mismatch";
		else if (!m_SpawnGeometry.IsReady())
			failureReason = "bot_spawn_geometry_not_ready";
		else if (!m_VoroSpawnAdapter.IsBotRoutingReadyForArena(
			hostContext.m_sArenaId,
			hostContext.m_iMatchSequence))
		{
			failureReason = "bot_voro_routing_not_ready";
		}
		else if (!ResolveCombatCentre(
			hostContext.m_iMatchSequence,
			hostContext.m_sPlaylistEntryId))
		{
			failureReason = m_sLastCombatCentreReason;
		}

		if (!failureReason.IsEmpty())
		{
			SetGenerationAvailability(
				AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_GENERATION,
				AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_GENERATION,
				failureReason
			);
			return false;
		}

		SetGenerationAvailability(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_NONE,
			"generation_validated"
		);
		BeginPlayerStandIns(hostContext);

		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(PollPopulation);
			GetGame().GetCallqueue().Remove(LogRoster);
			GetGame().GetCallqueue().Remove(CleanupFailedGeneration);
			GetGame().GetCallqueue().CallLater(PollPopulation, 500, false);
			GetGame().GetCallqueue().CallLater(LogRoster, 4000, false);
		}
		return true;
	}

	bool ApplyServerConfiguration(AL_BotServerConfig config)
	{
		if (m_bIsProxy || !config)
			return false;

		m_iRefillDelayMs = config.refillDelayMs;
		m_iSpawnIntervalMs = config.spawnIntervalMs;
		m_iReconcileIntervalMs = config.reconcileIntervalMs;
		m_iDiagnosticIntervalMs = config.diagnosticIntervalMs;
		m_fWaypointRadius = config.waypointRadius;
		m_fCombatWaypointSpread = config.combatWaypointSpread;
		return true;
	}

	// Read-only lifecycle diagnostics used by the opt-in live validator.
	bool IsLivePopulationEnabled()
	{
		return m_bLivePopulationEnabled;
	}

	int GetManagedLivingBotCount()
	{
		return m_aBots.Count();
	}

	override array<ref MS_BotActorBinding> GetManagedBotActorBindings()
	{
		array<ref MS_BotActorBinding> bindings = {};
		foreach (AL_BotRecord record : m_aBots)
		{
			if (record && record.m_Entity && !record.m_Entity.IsDeleted())
			{
				bindings.Insert(new MS_BotActorBinding(
					record.m_sBotKey,
					record.m_Entity,
					record.m_sTeamKey
				));
			}
		}
		return bindings;
	}

	override bool IsManagedBotActor(string botKey, IEntity actor)
	{
		if (!actor || actor.IsDeleted())
			return false;
		AL_BotRecord record = FindRecordByBotKey(botKey);
		return record && record.m_Entity == actor;
	}

	// COMPLETE keeps the standing actors, but closes every population producer.
	// Disarm before cancelling requests: terminal observers run synchronously
	// and must not schedule replacement work while the queue is being drained.
	void StopMatchPopulation()
	{
		StopPlayerStandIns();
		if (m_bIsProxy)
			return;
		m_bLivePopulationEnabled = false;
		m_bInitialPopulationEnabled = false;
		if (m_Boarding) m_Boarding.Stop();
		m_Boarding = null;
		m_WalkAboard = null;
		m_bInitialAdvanceScheduled = false;
		// Stop the orders before the host retires the standing actors.
		foreach (AL_BotRecord record : m_aBots)
		{
			if (!record || !record.m_Group || record.m_Group.IsDeleted()) continue;
			if (record.m_Waypoint) record.m_Group.RemoveWaypoint(record.m_Waypoint);
		}
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(ReconcileTeamForGeneration);
			GetGame().GetCallqueue().Remove(AdvanceInitialPopulation);
			GetGame().GetCallqueue().Remove(PollPopulation);
			GetGame().GetCallqueue().Remove(LogRoster);
			GetGame().GetCallqueue().Remove(MarkRefillReady);
			GetGame().GetCallqueue().Remove(IssueRespawnValidationKill);
			GetGame().GetCallqueue().Remove(VerifyRespawnValidationReplacement);
		}
		if (m_VoroSpawnAdapter)
			m_VoroSpawnAdapter.CancelObsoleteBotRequests(null);
	}

	// Results end new spawns: refills already need a live match. Standing bots
	// keep their orders until teardown.
	void CancelPendingSpawns()
	{
		if (!m_bIsProxy && m_VoroSpawnAdapter)
			m_VoroSpawnAdapter.CancelObsoleteBotRequests(null);
	}

	void DeactivateGameplay(int matchSequence)
	{
		if (m_bIsProxy || !m_bComponentStarted)
			return;
		ClearManagedPopulation(matchSequence, "gameplay_stopped");
		ResetAvailabilityToDormant("gameplay_stopped");
		m_bComponentStarted = false;
	}

	protected void ClearManagedPopulation(int matchSequence, string eventName)
	{
		StopMatchPopulation();
		m_iResolvedCombatCentreSequence = -1;
		m_vResolvedCombatCentre = vector.Zero;
		m_bInitialPopulationReadyLogged = false;
		m_iInitialPopulationSequence = 0;
		m_fInitialPopulationStartedAtMs = 0;
		GetGame().GetCallqueue().Remove(CleanupFailedGeneration);
		GetGame().GetCallqueue().Remove(ForgetDestroyedBotRecord);
		GetGame().GetCallqueue().Remove(DetachCorpseAndDeleteGroup);

		int livingBefore = m_aBots.Count();
		for (int index = m_aBots.Count() - 1; index >= 0; index--)
		{
			AL_BotRecord record = m_aBots[index];
			m_aBots.Remove(index);
			if (!record)
				continue;

			if (m_SaltLine)
				m_SaltLine.SetBotActorPresent(record.m_sBotKey, false);
			NotifyBotActorReleased(record);
			if (record.m_Group
				&& !record.m_Group.IsDeleted()
				&& record.m_Entity
				&& !record.m_Entity.IsDeleted())
			{
				record.m_Group.RemoveAIEntityFromGroup(record.m_Entity);
			}
			DeleteEntity(record.m_Entity);
			DeleteGroup(record.m_Group);
			DeleteEntity(record.m_Waypoint);
		}

		foreach (AL_BotRecord destroyedRecord : m_aRecentlyDestroyedBots)
		{
			if (!destroyedRecord)
				continue;
			DeleteGroup(destroyedRecord.m_Group);
			DeleteEntity(destroyedRecord.m_Waypoint);
		}
		m_aRecentlyDestroyedBots.Clear();
		m_sRespawnValidationBotKey = "";
		m_iRespawnValidationOriginalSerial = 0;
		m_bRespawnValidationKillIssued = false;
		m_bRespawnValidationReplacementSeen = false;
		ResetFillState();
		m_aTeams.Clear();
		m_bRosterSyncSeen = false;

		bool cleared = m_aBots.IsEmpty();
		LogLevel resultLevel = LogLevel.DEBUG;
		if (!cleared)
			resultLevel = LogLevel.ERROR;
		PrintFormat(
			"AL_POPULATION event=%1 result=%2 sequence=%3 livingBefore=%4 livingBots=%5",
			eventName,
			cleared,
			matchSequence,
			livingBefore,
			m_aBots.Count(),
			level: resultLevel
		);
	}

	void BeginStartingPopulation(int matchSequence)
	{
		if (m_bIsProxy)
			return;
		if (!IsActiveForGeneration(matchSequence))
		{
			PrintFormat(
				"AL_POPULATION event=starting_skipped sequence=%1 availability=%2 reason=%3",
				matchSequence,
				GetAvailabilityStateName(),
				GetAvailabilityReason(),
				level: LogLevel.WARNING
			);
			return;
		}
		if (!m_TeamScore
			|| m_TeamScore.GetMatchSequence() != matchSequence
			|| m_TeamScore.GetMatchPhase()
				!= MS_EMatchPhase.MS_MATCH_PHASE_STARTING)
		{
			PrintFormat(
				"AL_POPULATION event=starting_begin_failed sequence=%1 reason=phase",
				matchSequence,
				level: LogLevel.ERROR
			);
			return;
		}
		if (m_bInitialPopulationEnabled
			&& m_iInitialPopulationSequence == matchSequence)
			return;
		if (m_iResolvedCombatCentreSequence != matchSequence)
		{
			PrintFormat(
				"AL_POPULATION event=starting_begin_failed sequence=%1 reason=activation_combat_centre_missing",
				matchSequence,
				level: LogLevel.ERROR
			);
			return;
		}

		m_bInitialPopulationEnabled = true;
		m_bLivePopulationEnabled = false;
		m_iInitialPopulationSequence = matchSequence;
		m_iInitialTeamCursor = 0;
		m_bInitialPopulationReadyLogged = false;
		m_fInitialPopulationStartedAtMs = System.GetTickCount();
		PrintFormat(
			"AL_POPULATION event=starting_begin sequence=%1 teams=%2 combatCentre=%3 zoneId=%4",
			matchSequence,
			DescribePopulationTargets(),
			m_vResolvedCombatCentre,
			m_PlayZone.GetActiveZoneId(),
			level: LogLevel.DEBUG
		);
		ScheduleInitialPopulationAdvance(1);
	}

	void BeginLivePopulation(int matchSequence)
	{
		if (m_bIsProxy)
			return;
		if (!IsActiveForGeneration(matchSequence))
		{
			PrintFormat(
				"AL_POPULATION event=live_skipped sequence=%1 availability=%2 reason=%3",
				matchSequence,
				GetAvailabilityStateName(),
				GetAvailabilityReason(),
				level: LogLevel.WARNING
			);
			return;
		}
		if (!m_TeamScore
			|| m_TeamScore.GetMatchSequence() != matchSequence)
		{
			PrintFormat(
				"AL_POPULATION event=live_begin_failed sequence=%1 reason=%2",
				matchSequence,
				"match_sequence",
				level: LogLevel.ERROR
			);
			return;
		}
		if (m_bLivePopulationEnabled)
			return;

		m_bInitialPopulationEnabled = false;
		m_bInitialAdvanceScheduled = false;
		GetGame().GetCallqueue().Remove(AdvanceInitialPopulation);
		m_bLivePopulationEnabled = true;
		PrintFormat(
			"AL_POPULATION event=live_begin sequence=%1 teams=%2 livingBots=%3 initialPopulationReady=%4",
			matchSequence,
			DescribePopulationTargets(),
			m_aBots.Count(),
			IsInitialPopulationReadyForLive(matchSequence),
			level: LogLevel.DEBUG
		);
		ReconcileAllTeams();
	}

	protected void ScheduleInitialPopulationAdvance(int delayMs)
	{
		if (!m_bInitialPopulationEnabled || m_bInitialAdvanceScheduled
			|| !GetGame())
		{
			return;
		}
		m_bInitialAdvanceScheduled = true;
		GetGame().GetCallqueue().CallLater(
			AdvanceInitialPopulation,
			Math.Max(delayMs, 1),
			false
		);
	}

	protected void AdvanceInitialPopulation()
	{
		m_bInitialAdvanceScheduled = false;
		if (!IsActiveForGeneration(m_iInitialPopulationSequence)
			|| !m_bInitialPopulationEnabled || !m_TeamScore
			|| m_TeamScore.GetMatchSequence() != m_iInitialPopulationSequence
			|| m_TeamScore.GetMatchPhase()
				!= MS_EMatchPhase.MS_MATCH_PHASE_STARTING)
		{
			return;
		}
		CleanDeletedRecords();
		// Enqueue only publishes QUEUED synchronously; materialization and roster
		// callbacks run after this advance returns. Reuse one detached slot
		// snapshot for its targets, while checking actor/pending/failure ownership
		// live before every submission. MaterializeVoroBot rechecks desired state.
		array<ref SL_BotSlot> slots = m_SaltLine.GetBotSlots();
		array<int> desiredCounts = {};
		desiredCounts.Resize(m_aTeams.Count());
		int submissionBudget;
		foreach (SL_BotSlot slot : slots)
		{
			if (!slot || !slot.desired)
				continue;
			for (int slotTeam = 0; slotTeam < m_aTeams.Count(); slotTeam++)
			{
				if (slot.teamKey != GetSaltLineTeamKey(slotTeam))
					continue;
				desiredCounts[slotTeam] = desiredCounts[slotTeam] + 1;
				submissionBudget++;
				break;
			}
		}
		int submittedCount;
		for (int submissionIndex = 0; submissionIndex < submissionBudget; submissionIndex++)
		{
			bool submitted;
			for (int offset = 0; offset < m_aTeams.Count(); offset++)
			{
				int team = (m_iInitialTeamCursor + offset) % m_aTeams.Count();
				if (GetBotCount(team) >= desiredCounts[team])
				{
					CompleteInitialFill(team);
					continue;
				}
				SL_BotSlot missingSlot = FindMissingDesiredSlot(team, slots);
				if (!missingSlot)
					continue;
				if (!m_VoroSpawnAdapter.SubmitBotPlacement(
					team,
					missingSlot.botKey,
					false,
					false))
				{
					FailActiveGeneration("initial_bot_request_rejected");
					return;
				}
				m_iInitialTeamCursor = (team + 1) % m_aTeams.Count();
				submitted = true;
				submittedCount++;
				break;
			}
			if (!submitted)
				break;
		}
		if (submittedCount > 0)
		{
			PrintFormat(
				"AL_POPULATION event=starting_requests_enqueued sequence=%1 submitted=%2",
				m_iInitialPopulationSequence,
				submittedCount,
				level: LogLevel.DEBUG
			);
		}

		CompleteSatisfiedInitialTeams(desiredCounts);
		if (!m_bInitialPopulationReadyLogged
			&& IsInitialPopulationReadyForLive(m_iInitialPopulationSequence, desiredCounts))
		{
			m_bInitialPopulationReadyLogged = true;
			PrintFormat(
				"AL_POPULATION event=starting_population_ready sequence=%1 livingBots=%2 desiredBots=%3 waveElapsedMs=%4 sessionElapsedMs=%5",
				m_iInitialPopulationSequence,
				m_aBots.Count(),
				submissionBudget,
				GetInitialPopulationElapsedMs(),
				GetElapsedMs(),
				level: LogLevel.DEBUG
			);
		}
	}

	protected void CompleteSatisfiedInitialTeams(notnull array<int> desiredCounts)
	{
		for (int team = 0; team < m_aTeams.Count(); team++)
		{
			if (GetBotCount(team) >= desiredCounts[team])
				CompleteInitialFill(team);
		}
	}

	bool IsInitialPopulationReadyForLive(int matchSequence)
	{
		return IsInitialPopulationReadyForLive(matchSequence, null);
	}

	protected bool IsInitialPopulationReadyForLive(
		int matchSequence,
		array<int> desiredCounts)
	{
		if (!IsActiveForGeneration(matchSequence) || matchSequence <= 0
			|| matchSequence != m_iInitialPopulationSequence
			|| m_mTerminalSpawnFailures.Count() > 0)
		{
			return false;
		}
		for (int team = 0; team < m_aTeams.Count(); team++)
		{
			int desired = GetDesiredBotCount(team);
			if (desiredCounts)
				desired = desiredCounts[team];
			if (GetBotCount(team) < desired)
				return false;
		}
		return true;
	}

	protected void ScheduleTeamReconciliation(int team, int delayMs)
	{
		GetGame().GetCallqueue().CallLater(
			ReconcileTeamForGeneration, delayMs, false,
			GetSaltLineTeamKey(team), m_iInitialPopulationSequence);
	}

	protected void ReconcileTeamForGeneration(string teamKey, int matchSequence)
	{
		if (matchSequence != m_iInitialPopulationSequence)
			return;
		int team = FindTeamIndex(teamKey);
		if (team >= 0)
			ReconcileTeam(team);
	}

	protected void ReconcileTeam(int team)
	{
		if (!IsActiveForGeneration(m_iInitialPopulationSequence)
			|| !m_bLivePopulationEnabled || !m_TeamScore
			|| !m_TeamScore.IsMatchLive()
			|| m_TeamScore.GetMatchSequence() != m_iInitialPopulationSequence)
			return;

		if (!GetTeamState(team))
			return;
		CleanDeletedRecords();

		int desired = GetDesiredBotCount(team);
		int current = GetBotCount(team);
		if (current < desired)
		{
			bool initialFillComplete = IsInitialFillComplete(team);
			SL_BotSlot missingSlot = FindMissingDesiredSlot(team);
			AL_Ruleset rules = m_TeamScore.GetRules();
			if (!missingSlot || !rules || !rules.CanSpawnBot(missingSlot.botKey, !initialFillComplete)) return;
			if (initialFillComplete && GetAvailableRefillCredits(team) <= 0)
			{
				ScheduleRefill(team);
				return;
			}

			if (!m_VoroSpawnAdapter.SubmitBotPlacement(
				team,
				missingSlot.botKey,
				initialFillComplete,
				initialFillComplete))
			{
				FailActiveGeneration("replacement_bot_request_rejected");
				return;
			}

			if (initialFillComplete)
				m_mRefillCreditReservations.Set(missingSlot.botKey, team);

			ScheduleTeamReconciliation(team, Math.Max(m_iSpawnIntervalMs, 10));
			return;
		}

		// A lower SaltLine target creates retirement debt. Living bots are never
		// removed here; subsequent deaths reduce current until it reaches desired.
		CompleteInitialFill(team);
	}

	// The host supplies a new registry and logical layer for each match.
	void SetMatchOwnership(MS_MatchEntityRegistry entities, IEntity actorsLayer)
	{
		m_MatchEntities = entities;
		m_MatchActorsLayer = actorsLayer;
	}


	protected VDEP_ESpawnMaterializeOutcome SpawnBotAtPosition(
		int team,
		SL_BotSlot slot,
		vector spawnPosition,
		VDEP_SpawnResult coordinatedResult,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!m_bLivePopulationEnabled && !m_bInitialPopulationEnabled)
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;

		BaseWorld world = GetGame().GetWorld();
		if (!world || !slot || slot.teamKey != GetSaltLineTeamKey(team) || !slot.desired)
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;

		Faction faction = GetFactionForTeam(team);
		if (!faction)
		{
			PrintFormat("AL_POPULATION event=spawn_failed reason=missing_faction team=%1", GetTeamName(team), level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		MS_MatchEntityRegistry entities = m_MatchEntities;
		IEntity actorsLayer = m_MatchActorsLayer;
		if (entities && (!entities.IsOpen() || !actorsLayer || actorsLayer.IsDeleted()))
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}

		// World-space creation precedes logical membership. Physical parenting
		// would couple movement and reinterpret the spawn transform.
		EntitySpawnParams groupParams = new EntitySpawnParams();
		groupParams.TransformMode = ETransformMode.WORLD;
		groupParams.Transform[3] = spawnPosition;
		SCR_AIGroup group = SCR_AIGroup.Cast(GetGame().SpawnEntityPrefab(m_GroupResource, world, groupParams));
		if (!group)
		{
			PrintFormat("AL_POPULATION event=spawn_failed reason=group team=%1 prefab=%2", GetTeamName(team), m_rGroupPrefab, level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		}
		if (entities && (!entities.Adopt(group, "bot_group")
			|| !MS_MatchEntityRegistry.SetLogicalParent(group, actorsLayer)))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=group_unparented team=%1 prefab=%2", GetTeamName(team), m_rGroupPrefab, level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		group.SetDeleteWhenEmpty(false);
		string factionKey = GetFactionKeyForTeam(team);
		bool factionInitialized = group.InitFactionKey(factionKey);
		if (group.GetFaction() != faction)
			factionInitialized = group.SetFaction(faction);

		if (!factionInitialized || group.GetFaction() != faction)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=group_faction team=%1 faction=%2", GetTeamName(team), factionKey, level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		MS_BotActor.RequestNavigation(group, spawnPosition);
		EntitySpawnParams characterParams = new EntitySpawnParams();
		characterParams.TransformMode = ETransformMode.WORLD;
		vector characterAngles = vector.Zero;
		if (coordinatedResult)
			characterAngles = coordinatedResult.GetFacingYawPitchRoll();
		Math3D.AnglesToMatrix(characterAngles, characterParams.Transform);
		characterParams.Transform[3] = spawnPosition;
		// Never parent the character itself: a hierarchy child never gets
		// ground support, so the animation graph latches FALL and the bot
		// freezes at its spawn point (the "swimming bots" of 2026-08-31).
		AL_BotTeamState teamState = GetTeamState(team);
		Resource characterResource;
		if (teamState)
			characterResource = MS_OPZOIdentityAdapterComponent.ResolveBotCharacter(slot.botKey, factionKey, teamState.SelectCharacterResource());
		if (!characterResource)
		{
			DeleteGroup(group);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		IEntity character = GetGame().SpawnEntityPrefab(characterResource, world, characterParams);
		if (!character)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=character team=%1", GetTeamName(team), level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		}
		if (entities && !entities.Adopt(character, "bot"))
		{
			DeleteGroup(group);
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}
		SCR_CharacterFactionAffiliationComponent affiliation = SCR_CharacterFactionAffiliationComponent.Cast(
			character.FindComponent(SCR_CharacterFactionAffiliationComponent)
		);
		if (!affiliation)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(character);
			SCR_EntityHelper.DeleteEntityAndChildren(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=character_faction_component team=%1", GetTeamName(team), level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		affiliation.SetAffiliatedFaction(faction);
		if (affiliation.GetAffiliatedFaction() != faction)
		{
			DeleteEntity(character);
			DeleteGroup(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=character_faction_mismatch team=%1", factionKey, level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		// Use the same active simulation policy as the other match-owned bots,
		// including teams whose spawn area is far from the connected human.
		if (!MS_BotActor.TakeControl(character, group))
		{
			SCR_EntityHelper.DeleteEntityAndChildren(character);
			SCR_EntityHelper.DeleteEntityAndChildren(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=group_rejected_character team=%1", GetTeamName(team), level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		}

		vector waypointPosition = GetWaypointPosition(team);
		EntitySpawnParams waypointParams = new EntitySpawnParams();
		waypointParams.TransformMode = ETransformMode.WORLD;
		waypointParams.Transform[3] = waypointPosition;
		Resource waypointResource = m_WaypointResource;
		if (m_Boarding) waypointResource = Resource.Load(MS_BotVehicleBoarding.APPROACH_WAYPOINT);
		if (m_WalkAboard) waypointResource = Resource.Load(MS_BotActor.MOVE_WAYPOINT_PREFAB);
		AIWaypoint waypoint;
		bool convene = m_bBotsConvene && !teamState.m_bHoldBotsAtSpawn;
		if (convene)
			waypoint = AIWaypoint.Cast(GetGame().SpawnEntityPrefab(waypointResource, world, waypointParams));
		if (convene && !waypoint)
		{
			group.RemoveAIEntityFromGroup(character);
			SCR_EntityHelper.DeleteEntityAndChildren(character);
			SCR_EntityHelper.DeleteEntityAndChildren(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=waypoint team=%1", GetTeamName(team), level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		}

		// Waypoints have no native editable component. The registry retains them
		// without attaching their transform to the moving group.
		if (waypoint && entities && !entities.Adopt(waypoint, "bot_waypoint"))
		{
			group.RemoveAIEntityFromGroup(character);
			SCR_EntityHelper.DeleteEntityAndChildren(waypoint);
			SCR_EntityHelper.DeleteEntityAndChildren(character);
			SCR_EntityHelper.DeleteEntityAndChildren(group);
			PrintFormat("AL_POPULATION event=spawn_failed reason=waypoint_ownership_closed team=%1", GetTeamName(team), level: LogLevel.ERROR);
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		if (waypoint && vector.DistanceXZ(waypoint.GetOrigin(), waypointPosition) > 1)
		{
			PrintFormat(
				"AL_POPULATION event=waypoint_misplaced team=%1 botKey=%2 intended=%3 actual=%4 groupOrigin=%5",
				GetTeamName(team),
				slot.botKey,
				waypointPosition,
				waypoint.GetOrigin(),
				group.GetOrigin(),
				level: LogLevel.ERROR
			);
		}
		float completionRadius = m_fWaypointRadius;
		if (m_Boarding) completionRadius = Math.Min(completionRadius, m_Boarding.GetArrivalRadius() * 0.5);
		if (m_WalkAboard) completionRadius = MS_BotWalkAboard.COMPLETION_RADIUS;
		if (waypoint)
		{
			waypoint.SetCompletionRadius(completionRadius);
			group.AddWaypointToGroup(waypoint);
		}
		if (teamState.m_bHoldBotsAtSpawn)
			HoldBotPosition(group);
		group.ActivateAI();
		if (group.GetCurrentWaypoint() != waypoint)
		{
			array<AIWaypoint> groupWaypoints = {};
			PrintFormat(
				"AL_POPULATION event=waypoint_not_current team=%1 botKey=%2 waypoints=%3 current=%4",
				GetTeamName(team),
				slot.botKey,
				group.GetWaypoints(groupWaypoints),
				group.GetCurrentWaypoint(),
				level: LogLevel.WARNING
			);
		}

		m_iNextSerial++;
		if (m_iNextSerial <= 0)
			m_iNextSerial = 1;

		m_aBots.Insert(new AL_BotRecord(
			team,
			m_iNextSerial,
			slot.botKey,
			character,
			group,
			waypoint,
			slot.teamKey,
			m_iInitialPopulationSequence
		));

		if (!m_SaltLine.SetBotActorPresent(slot.botKey, true))
		{
			m_aBots.Remove(m_aBots.Count() - 1);
			group.RemoveAIEntityFromGroup(character);
			SCR_EntityHelper.DeleteEntityAndChildren(character);
			DeleteGroup(group);
			DeleteEntity(waypoint);
			PrintFormat(
				"AL_POPULATION event=spawn_failed reason=saltline_actor_bind team=%1 botKey=%2",
				GetTeamName(team),
				slot.botKey,
				level: LogLevel.ERROR
			);
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		}
		if (m_OnBotActorReady)
			m_OnBotActorReady.Invoke(slot.botKey, character);

		// SpawnEntityPrefab can publish the generic controllable-spawn callback
		// before a new character's damage manager is ready.  Register once more
		// after the managed actor and its stable SaltLine identity are committed.
		m_TeamScore.RegisterControllableForScoring(character);

		teamState.m_iSpawned++;


		if (m_bRespawnValidationKillIssued
			&& !m_bRespawnValidationReplacementSeen
			&& slot.botKey == m_sRespawnValidationBotKey
			&& m_iNextSerial != m_iRespawnValidationOriginalSerial)
		{
			m_bRespawnValidationReplacementSeen = true;
			PrintFormat(
				"AL_RESPAWN_VALIDATION checkpoint=replacement_spawned result=PASS botKey=%1 originalSerial=%2 replacementSerial=%3 spawnPosition=%4 enemySafety=%5 positionSource=%6 playZoneInside=%7",
				slot.botKey,
				m_iRespawnValidationOriginalSerial,
				m_iNextSerial,
				spawnPosition,
				typename.EnumToString(VDEP_EEnemySafetyTier, coordinatedResult.m_eEnemySafety),
				typename.EnumToString(VDEP_ESpawnPositionSource, coordinatedResult.m_ePositionSource),
				m_SpawnGeometry.IsPositionInArea(spawnPosition)
			);
			GetGame().GetCallqueue().CallLater(
				VerifyRespawnValidationReplacement,
				250,
				false,
				character,
				m_iNextSerial,
				spawnPosition,
				m_iInitialPopulationSequence
			);
		}

		committedEntity = character;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	override void OnControllableDestroyed(notnull SCR_InstigatorContextData instigatorContextData)
	{
		if (m_bIsProxy)
			return;

		IEntity victim = instigatorContextData.GetVictimEntity();
		if (!victim)
			return;

		AL_BotRecord record = FindRecordByEntity(victim);
		if (!record || record.m_iMatchSequence != m_iInitialPopulationSequence
			|| record.m_sTeamKey != GetSaltLineTeamKey(record.m_iTeam))
			return;

		if (m_bRespawnValidationKillIssued
			&& record.m_sBotKey == m_sRespawnValidationBotKey
			&& record.m_iSerial == m_iRespawnValidationOriginalSerial)
		{
			PrintFormat(
				"AL_RESPAWN_VALIDATION checkpoint=subject_destroyed result=PASS botKey=%1 serial=%2 position=%3",
				record.m_sBotKey,
				record.m_iSerial,
				record.m_Entity.GetOrigin()
			);
		}

		int victimTeam = record.m_iTeam;

		AL_BotTeamState victimState = GetTeamState(victimTeam);
		if (victimState)
			victimState.m_iDeaths++;


		SCR_AIGroup group = record.m_Group;
		IEntity corpse = record.m_Entity;
		m_SaltLine.SetBotActorPresent(record.m_sBotKey, false);
		NotifyBotActorReleased(record);
		m_aRecentlyDestroyedBots.Insert(record);
		RemoveRecord(record);
		DeleteEntity(record.m_Waypoint);
		GetGame().GetCallqueue().CallLater(
			ForgetDestroyedBotRecord,
			1,
			false,
			record
		);
		GetGame().GetCallqueue().CallLater(DetachCorpseAndDeleteGroup, 1, false, corpse, group);
		HandleBotVacancy(victimTeam);
	}

	override void OnSaltLineRosterChanged()
	{
		if (m_bIsProxy || !m_bComponentStarted
			|| GetAvailabilityState()
				!= AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE)
			return;
		SynchronizeKnownBotSlots();

		array<string> desiredBotKeys = {};
		foreach (SL_BotSlot slot : m_SaltLine.GetBotSlots())
		{
			if (slot && slot.desired)
				desiredBotKeys.Insert(slot.botKey);
		}
		if (m_VoroSpawnAdapter)
			m_VoroSpawnAdapter.CancelObsoleteBotRequests(desiredBotKeys);
		ClearObsoleteTerminalSpawnFailures(desiredBotKeys);

		if (m_bLivePopulationEnabled)
		{
			ReconcileAllTeams();
		}
		else if (m_bInitialPopulationEnabled)
		{
			ScheduleInitialPopulationAdvance(1);
		}
		EmitRoster();
	}

	// Without a waypoint, autonomous movement can still take a bot off its deck.
	protected void HoldBotPosition(SCR_AIGroup group)
	{
		SCR_AIGroupSettingsComponent settings = SCR_AIGroupSettingsComponent.Cast(
			group.FindComponent(SCR_AIGroupSettingsComponent));
		if (!settings || !settings.AddSetting(SCR_AICharacterMovementSpeedSetting.Create(
			SCR_EAISettingOrigin.SCENARIO, SCR_EAIBehaviorCause.ALWAYS, EMovementType.IDLE), false))
			Print("AL_POPULATION event=bot_hold_unavailable", LogLevel.WARNING);
	}

	// Narrow public surface used by MS_VoroSpawnAdapterComponent.  SaltLine owns
	// team identity; the adapter must never infer it from a faction or bot key.
	override bool CreatePlayerStandIn(MS_DisconnectedPlayer standIn, IEntity body)
	{
		int team = FindTeamIndex(standIn.m_sTeamKey);
		if (team < 0) return false;
		Resource waypointResource = m_WaypointResource;
		float completionRadius = m_fWaypointRadius;
		if (m_Boarding)
		{
			waypointResource = Resource.Load(MS_BotVehicleBoarding.APPROACH_WAYPOINT);
			completionRadius = Math.Min(completionRadius, m_Boarding.GetArrivalRadius() * 0.5);
		}
		if (!m_bBotsConvene || m_aTeams[team].m_bHoldBotsAtSpawn)
			waypointResource = null;
		if (!standIn.ReplacePlayer(m_MatchEntities, m_GroupResource, waypointResource,
			body, GetFactionKeyForTeam(team), GetWaypointPosition(team), completionRadius)) return false;
		if (m_aTeams[team].m_bHoldBotsAtSpawn)
			HoldBotPosition(standIn.m_Group);
		m_iNextSerial++;
		m_aBots.Insert(new AL_BotRecord(team, m_iNextSerial, standIn.m_sBotKey, standIn.m_Actor,
			standIn.m_Group, standIn.m_Waypoint, standIn.m_sTeamKey, m_iInitialPopulationSequence));
		m_TeamScore.RegisterControllableForScoring(standIn.m_Actor);
		return true;
	}

	override bool CanRespawnPlayerStandIn(MS_DisconnectedPlayer standIn)
	{
		AL_Ruleset rules = m_TeamScore.GetRules();
		return m_bLivePopulationEnabled && rules && rules.CanSpawnBot(standIn.m_sBotKey, false);
	}

	override void ReleasePlayerStandIn(MS_DisconnectedPlayer standIn, int playerId)
	{
		AL_BotRecord record = FindRecordByBotKey(standIn.m_sBotKey);
		if (!record) return;
		NotifyBotActorReleased(record);
		record.m_Group.RemoveAIEntityFromGroup(record.m_Entity);
		DeleteEntity(record.m_Waypoint);
		DeleteGroup(record.m_Group);
		m_SaltLine.SetBotActorPresent(record.m_sBotKey, false);
		RemoveRecord(record);
		HandleBotVacancy(record.m_iTeam);
	}

	override string GetSaltLineTeamKeyForVoro(int team)
	{
		return GetSaltLineTeamKey(team);
	}

	override FactionKey GetFactionKeyForVoro(int team)
	{
		return GetFactionKeyForTeam(team);
	}

	override void AppendVoroParticipants(
		VDEP_SpawnRequest request,
		VDEP_SpawnParticipantSnapshot snapshot)
	{
		if (!request || !snapshot)
			return;

		foreach (AL_BotRecord record : m_aBots)
		{
			if (!IsRecordAlive(record)
				|| record.m_Entity == request.m_SubjectEntity)
			{
				continue;
			}

			string saltLineTeam = record.m_sTeamKey;
			VDEP_SpawnParticipant participant = new VDEP_SpawnParticipant(
				record.m_Entity,
				record.m_Entity.GetOrigin(),
				0.5,
				0.25,
				saltLineTeam
			);
			if (saltLineTeam.IsEmpty())
				snapshot.m_aOccupants.Insert(participant);
			else if (participant.m_sTeamKey == request.m_sTeamKey)
				snapshot.m_aFriendlies.Insert(participant);
			else
				snapshot.m_aEnemies.Insert(participant);
		}
	}

	override VDEP_ESpawnMaterializeOutcome MaterializeVoroBot(
		int team,
		string botKey,
		int matchSequence,
		bool initialPlacement,
		bool consumeRefillCredit,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!IsActiveForGeneration(matchSequence) || !m_TeamScore
			|| matchSequence != m_TeamScore.GetMatchSequence())
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}
		AL_Ruleset rules = m_TeamScore.GetRules();
		if (!rules || !rules.CanSpawnBot(botKey, initialPlacement))
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		if (initialPlacement)
		{
			// The initial wave is allowed to finish after LIVE starts. It keeps
			// its original requests and does not consume replacement credits.
			bool starting = m_bInitialPopulationEnabled
				&& m_TeamScore.GetMatchPhase()
					== MS_EMatchPhase.MS_MATCH_PHASE_STARTING;
			bool live = m_bLivePopulationEnabled && m_TeamScore.IsMatchLive();
			if (matchSequence != m_iInitialPopulationSequence
				|| (!starting && !live))
			{
				return VDEP_ESpawnMaterializeOutcome.CANCELLED;
			}
		}
		else if (!m_bLivePopulationEnabled
			|| m_TeamScore.GetMatchPhase()
				!= MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}
		if (!result || FindRecordByBotKey(botKey))
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;

		SL_BotSlot slot = FindDesiredSlotByKey(team, botKey);
		if (!slot)
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		if (consumeRefillCredit
			&& (!m_mRefillCreditReservations.Contains(botKey)
				|| m_mRefillCreditReservations.Get(botKey) != team))
		{
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}

		VDEP_ESpawnMaterializeOutcome materializeOutcome = SpawnBotAtPosition(
			team,
			slot,
			result.m_vPosition,
			result,
			committedEntity
		);
		if (materializeOutcome != VDEP_ESpawnMaterializeOutcome.COMMITTED)
			return materializeOutcome;

		if (consumeRefillCredit)
		{
			ConsumeRefillCredit(team);
			m_mRefillCreditReservations.Remove(botKey);
		}
		if (GetBotCount(team) >= GetDesiredBotCount(team))
			CompleteInitialFill(team);
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	override void OnVoroBotRequestTerminal(
		int team,
		string botKey,
		string teamKey,
		int matchSequence,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (matchSequence != m_iInitialPopulationSequence
			|| teamKey.IsEmpty() || GetSaltLineTeamKey(team) != teamKey)
			return;
		if (m_mRefillCreditReservations.Contains(botKey))
			m_mRefillCreditReservations.Remove(botKey);
		if (state == VDEP_ESpawnRequestState.FAILED)
		{
			m_mTerminalSpawnFailures.Set(botKey, true);
			string failureName = "unknown";
			if (result)
			{
				failureName = typename.EnumToString(
					VDEP_ESpawnFailure,
					result.m_eFailure
				);
			}
			FailActiveGeneration("coordinated_spawn_failed_" + failureName);
			return;
		}

		if (IsActiveForGeneration(m_iInitialPopulationSequence)
			&& m_bInitialPopulationEnabled)
		{
			// The whole initial wave is normally already queued. Re-evaluate after
			// each terminal request so cancellations can be resubmitted and the last
			// commit can publish readiness without serializing queue admission here.
			ScheduleInitialPopulationAdvance(1);
		}
		else if (state != VDEP_ESpawnRequestState.FAILED
			&& IsActiveForGeneration(m_iInitialPopulationSequence)
			&& m_bLivePopulationEnabled && GetGame())
			ScheduleTeamReconciliation(team, 1);
	}

	protected void FailActiveGeneration(string reason)
	{
		if (!m_Availability
			|| m_Availability.GetState()
				!= AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE)
		{
			return;
		}

		int matchSequence = m_Availability.GetMatchSequence();
		SetGenerationAvailability(
			AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_GENERATION,
			AL_EBotFailureScope.AL_BOT_FAILURE_SCOPE_GENERATION,
			reason
		);
		m_bInitialPopulationEnabled = false;
		m_bLivePopulationEnabled = false;
		if (GetGame())
		{
			GetGame().GetCallqueue().CallLater(
				CleanupFailedGeneration,
				1,
				false,
				matchSequence
			);
		}
	}

	protected void CleanupFailedGeneration(int matchSequence)
	{
		if (!m_Availability
			|| m_Availability.GetState()
				!= AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_GENERATION
			|| m_Availability.GetMatchSequence() != matchSequence)
		{
			return;
		}

		ClearManagedPopulation(matchSequence, "generation_failure_cleared");
	}

	// Score consumers receive a SaltLine team key, never the population
	// component's internal zero-based index or an inferred faction identity.
	bool TryResolveSaltLineTeamForActor(IEntity actor, out string teamKey)
	{
		teamKey = SL_TeamKey.UNASSIGNED;
		if (!actor)
			return false;

		AL_BotRecord record = FindRecordByEntity(actor);
		if (!record)
		{
			foreach (AL_BotRecord destroyedRecord : m_aRecentlyDestroyedBots)
			{
				if (destroyedRecord && destroyedRecord.m_Entity == actor)
				{
					record = destroyedRecord;
					break;
				}
			}
		}

		if (!record)
			return false;

		if (record.m_iMatchSequence != m_iInitialPopulationSequence)
			return false;
		teamKey = record.m_sTeamKey;
		return !teamKey.IsEmpty();
	}

	protected bool ValidateResources(out string failureReason)
	{
		failureReason = "";
		if (!m_GroupResource || !m_GroupResource.IsValid())
			failureReason = "group_resource_invalid";
		else if (!m_WaypointResource || !m_WaypointResource.IsValid())
			failureReason = "waypoint_resource_invalid";
		return failureReason.IsEmpty();
	}

	protected AL_BotCharacterSettings FindCharacterSettings(string teamKey)
	{
		foreach (AL_BotCharacterSettings settings : m_aTeamCharacters)
		{
			if (settings && settings.m_sFactionKey == teamKey)
				return settings;
		}
		return null;
	}

	// Startup check of the resources every AL bot uses, whichever team it joins.
	bool ValidateBotResources(out string failureReason)
	{
		failureReason = "";
		if (!MS_StartupValidator.IsPrefabOf(m_rGroupPrefab, SCR_AIGroup))
			failureReason = "bot group prefab is not a loadable SCR_AIGroup: " + m_rGroupPrefab;
		else if (!MS_StartupValidator.IsPrefabOf(m_rWaypointPrefab, AIWaypoint))
			failureReason = "bot waypoint prefab is not a loadable AIWaypoint: " + m_rWaypointPrefab;
		return failureReason.IsEmpty();
	}

	bool ValidateTeamCharacterResources(
		notnull array<ref SL_TeamDefinition> teams, out string failureReason)
	{
		failureReason = "";
		array<string> configuredKeys = {};
		foreach (AL_BotCharacterSettings settings : m_aTeamCharacters)
		{
			if (!settings || settings.m_sFactionKey.IsEmpty()
				|| configuredKeys.Contains(settings.m_sFactionKey))
			{
				failureReason = "bot_character_mapping_empty_or_duplicate";
				return false;
			}
			configuredKeys.Insert(settings.m_sFactionKey);
		}
		foreach (SL_TeamDefinition team : teams)
		{
			if (!team || !team.enabled || team.replacementBotCount <= 0)
				continue;
			AL_BotCharacterSettings character = FindCharacterSettings(team.teamKey);
			if (!character)
			{
				failureReason = string.Format("bot_character_mapping_missing:%1:configured=%2",
					team.teamKey, m_aTeamCharacters.Count());
				return false;
			}
			array<ref Resource> resources = {};
			if (!character.LoadResources(resources, failureReason))
				return false;
		}
		return true;
	}

	protected void ResolveStaticServices()
	{
		if (!m_SaltLine)
			m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		if (!m_Owner)
			return;
		if (!m_RuntimeConfig)
		{
			m_RuntimeConfig = AL_RuntimeConfigComponent.Cast(
				m_Owner.FindComponent(AL_RuntimeConfigComponent)
			);
		}
		if (!m_SpawnGeometry)
		{
			m_SpawnGeometry = VDEP_SpawnGeometryComponent.Cast(
				m_Owner.FindComponent(VDEP_SpawnGeometryComponent)
			);
		}
		if (!m_PlayZone)
		{
			m_PlayZone = RV_PlayZoneComponent.Cast(
				m_Owner.FindComponent(RV_PlayZoneComponent)
			);
		}
		if (!m_TeamScore)
		{
			m_TeamScore = AL_TeamScoreComponent.Cast(
				m_Owner.FindComponent(AL_TeamScoreComponent)
			);
		}
		if (!m_VoroSpawnAdapter)
		{
			m_VoroSpawnAdapter = MS_VoroSpawnAdapterComponent.Cast(
				m_Owner.FindComponent(MS_VoroSpawnAdapterComponent)
			);
		}
	}

	protected bool ValidateStaticServiceReferences(out string failureReason)
	{
		failureReason = "";
		if (!m_RuntimeConfig)
			failureReason = "runtime_config_component_missing";
		else if (!m_SaltLine)
			failureReason = "saltline_component_missing";
		else if (!m_SpawnGeometry)
			failureReason = "spawn_geometry_component_missing";
		else if (!m_TeamScore)
			failureReason = "team_score_component_missing";
		else if (!m_PlayZone)
			failureReason = "play_zone_component_missing";
		else if (!m_VoroSpawnAdapter)
			failureReason = "voro_adapter_component_missing";
		return failureReason.IsEmpty();
	}

	protected bool ConfigureBotTeams(out string failureReason)
	{
		failureReason = "";
		if (!m_SaltLine || !m_SaltLine.IsServerAuthoritative())
		{
			failureReason = "saltline_authority_not_ready";
			return false;
		}
		array<ref SL_TeamDefinition> teams = {};
		foreach (SL_TeamDefinition definition : m_SaltLine.GetActiveTeamConfig())
		{
			if (definition && definition.enabled)
				teams.Insert(definition);
		}
		if (!AL_TeamScorePolicy.ValidateSupportedRoster(teams, failureReason)
			|| !ValidateTeamCharacterResources(teams, failureReason))
			return false;
		if (!m_aBots.IsEmpty() || !m_aRecentlyDestroyedBots.IsEmpty())
		{
			failureReason = "previous_bot_population_not_retired";
			return false;
		}
		m_aTeams.Clear();
		foreach (SL_TeamDefinition team : teams)
		{
			AL_BotTeamState state = new AL_BotTeamState();
			state.m_sTeamKey = team.teamKey;
			if (team.replacementBotCount > 0)
			{
				AL_BotCharacterSettings character = FindCharacterSettings(team.teamKey);
				if (!character.LoadResources(state.m_aCharacterResources, failureReason))
				{
					m_aTeams.Clear();
					return false;
				}
			}
			m_aTeams.Insert(state);
		}
		return true;
	}

	protected AL_BotTeamState GetTeamState(int team)
	{
		if (team < 0 || team >= m_aTeams.Count())
			return null;
		return m_aTeams[team];
	}

	protected int FindTeamIndex(string teamKey)
	{
		foreach (int index, AL_BotTeamState team : m_aTeams)
		{
			if (team.m_sTeamKey == teamKey)
				return index;
		}
		return -1;
	}

	protected void ReconcileAllTeams()
	{
		for (int team = 0; team < m_aTeams.Count(); team++)
			ReconcileTeam(team);
	}

	protected string DescribePopulationTargets()
	{
		string summary;
		foreach (int index, AL_BotTeamState team : m_aTeams)
		{
			if (!summary.IsEmpty())
				summary += ",";
			summary += string.Format("%1:bots=%2:humans=%3",
				team.m_sTeamKey, GetDesiredBotCount(index), GetHumanCount(index));
		}
		return summary;
	}

	protected string GetConfigRevision()
	{
		if (!m_RuntimeConfig)
			return "runtime-config:unavailable";

		string source = m_RuntimeConfig.GetConfigSource();
		if (source.IsEmpty())
			source = "unresolved";
		return source + ":" + m_RuntimeConfig.GetConfigId();
	}

	protected void SetStaticAvailability(
		AL_EBotAvailabilityState state,
		AL_EBotFailureScope failureScope,
		string reason)
	{
		if (!m_Availability)
			m_Availability = new AL_BotAvailabilityTracker();
		if (m_Availability.MarkStaticState(
			state,
			failureScope,
			reason,
			GetConfigRevision()))
		{
			EmitAvailabilityTransition();
		}
	}

	protected void SetGenerationAvailability(
		AL_EBotAvailabilityState state,
		AL_EBotFailureScope failureScope,
		string reason)
	{
		if (m_Availability && m_Availability.CompleteGenerationAttempt(
			state,
			failureScope,
			reason))
		{
			EmitAvailabilityTransition();
		}
	}

	protected void ResetAvailabilityToDormant(string reason)
	{
		if (m_Availability && m_Availability.ResetToDormant(
			reason,
			GetConfigRevision()))
		{
			EmitAvailabilityTransition();
		}
	}

	protected void EmitAvailabilityTransition()
	{
		if (!m_Availability)
			return;

		AL_EBotAvailabilityState state = m_Availability.GetState();
		LogLevel level = LogLevel.DEBUG;
		if (state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_SERVER
			|| state == AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_MODE
			|| state
				== AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_FAILED_GENERATION)
		{
			level = LogLevel.ERROR;
		}
		string transition = string.Format(
			"AL_BOT_AVAILABILITY event=state_transition state=%1 failureScope=%2 reason=%3 arena=%4 generation=%5 sequence=%6",
			typename.EnumToString(AL_EBotAvailabilityState, state),
			typename.EnumToString(
				AL_EBotFailureScope,
				m_Availability.GetFailureScope()
			),
			m_Availability.GetReason(),
			m_Availability.GetArenaId(),
			m_Availability.GetGeneration(),
			m_Availability.GetMatchSequence()
		);
		string context = string.Format(
			" mode=%1 ruleset=%2 configRevision=%3 activationAttempts=%4",
			m_Availability.GetModeId(),
			m_Availability.GetRulesetId(),
			m_Availability.GetConfigRevision(),
			m_Availability.GetActivationAttempts()
		);
		Print(transition + context, level);
	}

	// The combat centre is the active matchup's own convene marker, so two
	// matchups in one arena may fight around different points.
	protected bool ResolveCombatCentre(int matchSequence, string matchupId)
	{
		if (matchSequence <= 0)
			return false;
		if (m_iResolvedCombatCentreSequence == matchSequence)
			return true;

		if (!m_PlayZone && GetGame() && GetGame().GetGameMode())
		{
			m_PlayZone = RV_PlayZoneComponent.Cast(
				GetGame().GetGameMode().FindComponent(RV_PlayZoneComponent)
			);
		}
		if (!m_PlayZone || !m_PlayZone.IsReady())
			return FailCombatCentre("provider_not_ready");

		RV_ZoneQuery query;
		if (!m_PlayZone.AcquireQuery(query) || !query || !query.IsValid())
			return FailCombatCentre("snapshot_unavailable");

		RV_ZoneShape shape = query.GetShape();
		if (!shape)
			return FailCombatCentre("shape_unavailable");

		string zoneId = m_PlayZone.GetActiveZoneId();
		if (zoneId.IsEmpty())
			return FailCombatCentre("active_zone_id_empty");

		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();
		if (!world)
			return FailCombatCentre("world_unavailable");

		MS_CompiledArenaAuthoring arena;
		string authoringFailure;
		if (!MS_MatchupCompiler.FindArenaById(
			world,
			zoneId,
			arena,
			authoringFailure))
		{
			return FailCombatCentre(
				"arena_authoring_rejected:" + authoringFailure
			);
		}
		MS_CompiledMatchupAuthoring matchup =
			arena.FindCompiledMatchupById(matchupId);
		if (!matchup)
		{
			return FailCombatCentre(
				"matchup_authoring_missing:" + matchupId
			);
		}
		MS_BotConveneMarkerEntity marker = matchup.m_BotConveneMarker;
		m_bBotsConvene = marker != null;
		foreach (MS_CompiledMatchupTeamAuthoring binding : matchup.m_aTeams)
		{
			AL_BotTeamState state = GetTeamState(FindTeamIndex(binding.m_sTeamKey));
			if (state)
				state.m_bHoldBotsAtSpawn = binding.m_bHoldBotsAtSpawn;
		}
		if (!marker)
		{
			// Without a marker the bots get no order and stay where they spawn.
			m_iResolvedCombatCentreSequence = matchSequence;
			m_sLastCombatCentreReason = "";
			return true;
		}

		MS_BotBoardVehicleMarkerEntity boarding = matchup.m_BotBoardVehicleMarker;
		if (boarding)
		{
			m_Boarding = new MS_BotVehicleBoarding();
			if (!m_Boarding.Begin(boarding, marker, m_MatchEntities, authoringFailure))
				return FailCombatCentre(authoringFailure);
		}
		MS_BotWalkAboardMarkerEntity walkAboard = MS_BotWalkAboardMarkerEntity.Cast(marker);
		if (walkAboard)
		{
			m_WalkAboard = new MS_BotWalkAboard();
			if (!m_WalkAboard.Begin(walkAboard, m_MatchEntities, authoringFailure))
				return FailCombatCentre(authoringFailure);
		}
		vector resolved = marker.GetConvenePosition();
		if (!boarding && !walkAboard) resolved[1] = world.GetSurfaceY(resolved[0], resolved[2]);
		float signedDistance = shape.SignedDistance(resolved);
		if (signedDistance > 0)
		{
			if (boarding || walkAboard) return FailCombatCentre("boarding_marker_outside_playzone");
			vector authored = resolved;
			if (!shape.FindNearestInterior(resolved, 0.25, resolved))
			{
				return FailCombatCentre(
					"convene_marker_outside_playzone"
				);
			}
			resolved[1] = world.GetSurfaceY(resolved[0], resolved[2]);
			PrintFormat(
				"AL_POPULATION event=combat_centre_adjusted sequence=%1 reason=outside_playzone marker=%2 authored=%3 resolved=%4",
				matchSequence,
				marker.GetName(),
				authored,
				resolved,
				level: LogLevel.WARNING
			);
		}

		m_vResolvedCombatCentre = resolved;
		m_iResolvedCombatCentreSequence = matchSequence;
		m_sLastCombatCentreReason = "";
		return true;
	}

	protected bool FailCombatCentre(string reason)
	{
		m_sLastCombatCentreReason = reason;
		return false;
	}

	protected vector GetWaypointPosition(int team)
	{
		if (m_Boarding) return m_Boarding.GetPosition();
		if (m_WalkAboard) return m_vResolvedCombatCentre;
		float angle = Math.RandomFloat(0, 6.28318530718);
		float radius = Math.RandomFloat(0, Math.Max(m_fCombatWaypointSpread, 0));

		vector position = Vector(
			m_vResolvedCombatCentre[0] + Math.Cos(angle) * radius,
			m_vResolvedCombatCentre[1],
			m_vResolvedCombatCentre[2] + Math.Sin(angle) * radius
		);

		BaseWorld world = GetGame().GetWorld();
		if (world)
			position[1] = world.GetSurfaceY(position[0], position[2]);

		RV_ZoneQuery query;
		if (m_PlayZone && m_PlayZone.AcquireQuery(query) && query && query.IsValid())
		{
			RV_ZoneShape shape = query.GetShape();
			if (shape && !shape.Contains(position))
			{
				vector adjusted;
				if (shape.FindNearestInterior(position, 0.25, adjusted))
					position = adjusted;
				else
					position = m_vResolvedCombatCentre;

				if (world)
					position[1] = world.GetSurfaceY(position[0], position[2]);
			}
		}

		return position;
	}

	protected Faction GetFactionForTeam(int team)
	{
		FactionManager manager = GetGame().GetFactionManager();
		if (!manager)
			return null;

		return manager.GetFactionByKey(GetFactionKeyForTeam(team));
	}

	protected FactionKey GetFactionKeyForTeam(int team)
	{
		return GetSaltLineTeamKey(team);
	}

	protected string GetSaltLineTeamKey(int team)
	{
		AL_BotTeamState state = GetTeamState(team);
		if (state)
			return state.m_sTeamKey;
		return SL_TeamKey.UNASSIGNED;
	}

	protected int GetDesiredBotCount(int team)
	{
		int count;
		array<ref SL_BotSlot> slots = m_SaltLine.GetBotSlots(GetSaltLineTeamKey(team));
		foreach (SL_BotSlot slot : slots)
		{
			if (slot && slot.desired)
				count++;
		}

		return count;
	}

	protected SL_BotSlot FindMissingDesiredSlot(int team)
	{
		array<ref SL_BotSlot> slots = m_SaltLine.GetBotSlots(GetSaltLineTeamKey(team));
		return FindMissingDesiredSlot(team, slots);
	}

	protected SL_BotSlot FindMissingDesiredSlot(
		int team,
		notnull array<ref SL_BotSlot> slots)
	{
		string teamKey = GetSaltLineTeamKey(team);
		foreach (SL_BotSlot slot : slots)
		{
			if (slot && slot.teamKey == teamKey && slot.desired
				&& !FindRecordByBotKey(slot.botKey)
				&& !m_mTerminalSpawnFailures.Contains(slot.botKey)
				&& (!m_VoroSpawnAdapter
					|| !m_VoroSpawnAdapter.HasPendingBot(slot.botKey)))
			{
				return slot;
			}
		}

		return null;
	}

	protected void ClearObsoleteTerminalSpawnFailures(array<string> desiredBotKeys)
	{
		array<string> obsolete = {};
		foreach (string botKey, bool failed : m_mTerminalSpawnFailures)
		{
			if (!desiredBotKeys || !desiredBotKeys.Contains(botKey))
				obsolete.Insert(botKey);
		}
		foreach (string obsoleteBotKey : obsolete)
			m_mTerminalSpawnFailures.Remove(obsoleteBotKey);
	}

	protected SL_BotSlot FindDesiredSlotByKey(int team, string botKey)
	{
		array<ref SL_BotSlot> slots = m_SaltLine.GetBotSlots(GetSaltLineTeamKey(team));
		foreach (SL_BotSlot slot : slots)
		{
			if (slot && slot.desired && slot.botKey == botKey)
				return slot;
		}
		return null;
	}

	protected int GetBotCount(int team)
	{
		int count;
		foreach (AL_BotRecord record : m_aBots)
		{
			if (record && record.m_iTeam == team)
				count++;
		}

		return count;
	}

	protected int GetAgentCount(int team)
	{
		int count;
		foreach (AL_BotRecord record : m_aBots)
		{
			if (!record || record.m_iTeam != team || !record.m_Group || record.m_Group.IsDeleted())
				continue;

			count += record.m_Group.GetAgentsCount();
		}

		return count;
	}

	protected int GetHumanCount(int team)
	{
		map<string, int> counts = m_SaltLine.GetTeamCounts();
		string saltLineTeamKey = GetSaltLineTeamKey(team);
		if (!counts.Contains(saltLineTeamKey))
			return 0;

		return counts.Get(saltLineTeamKey);
	}

	protected SL_TeamBotPopulation GetBotPopulation(int team)
	{
		string saltLineTeamKey = GetSaltLineTeamKey(team);
		array<ref SL_TeamBotPopulation> populations = m_SaltLine.GetBotPopulation();
		foreach (SL_TeamBotPopulation population : populations)
		{
			if (population && population.teamKey == saltLineTeamKey)
				return population;
		}

		return null;
	}

	protected int GetHumanCapacity(int team)
	{
		SL_TeamBotPopulation population = GetBotPopulation(team);
		if (!population)
			return 0;

		return population.hardLimit;
	}

	protected AL_BotRecord FindRecordByEntity(IEntity entity)
	{
		foreach (AL_BotRecord record : m_aBots)
		{
			if (record && record.m_Entity == entity)
				return record;
		}

		return null;
	}

	protected AL_BotRecord FindRecordByBotKey(string botKey)
	{
		foreach (AL_BotRecord record : m_aBots)
		{
			if (record && record.m_sBotKey == botKey)
				return record;
		}

		return null;
	}

	protected void RemoveRecord(AL_BotRecord record)
	{
		if (!record)
			return;

		int index = m_aBots.Find(record);
		if (index >= 0)
			m_aBots.Remove(index);
	}

	protected void ForgetDestroyedBotRecord(AL_BotRecord record)
	{
		if (record)
			m_aRecentlyDestroyedBots.RemoveItem(record);
	}

	protected void CleanDeletedRecords()
	{
		for (int i = m_aBots.Count() - 1; i >= 0; i--)
		{
			AL_BotRecord record = m_aBots[i];
			if (IsRecordAlive(record))
				continue;

			m_aBots.Remove(i);
			if (!record)
				continue;

			m_SaltLine.SetBotActorPresent(record.m_sBotKey, false);
			NotifyBotActorReleased(record);
			HandleBotVacancy(record.m_iTeam);
			DeleteEntity(record.m_Waypoint);
			bool entityDead = IsEntityDead(record.m_Entity);
			if (entityDead)
			{
				AL_BotTeamState state = GetTeamState(record.m_iTeam);
				if (state)
					state.m_iDeaths++;

				PrintFormat(
					"AL_COMBAT event=unattributed_death elapsedMs=%1 victimFaction=%2 victimSerial=%3",
					GetElapsedMs(),
					GetFactionKeyForTeam(record.m_iTeam),
					record.m_iSerial,
					level: LogLevel.DEBUG
				);
			}
			else
			{
				PrintFormat(
					"AL_POPULATION event=pruned_invalid team=%1 serial=%2 elapsedMs=%3",
					GetTeamName(record.m_iTeam),
					record.m_iSerial,
					GetElapsedMs(),
					level: LogLevel.DEBUG
				);
			}

			if (entityDead)
			{
				GetGame().GetCallqueue().CallLater(
					DetachCorpseAndDeleteGroup,
					1,
					false,
					record.m_Entity,
					record.m_Group
				);
			}
			else
			{
				DeleteGroup(record.m_Group);
			}
		}
	}

	protected bool IsRecordAlive(AL_BotRecord record)
	{
		if (!record || !record.m_Entity || record.m_Entity.IsDeleted())
			return false;

		// Group/agent bookkeeping may be repaired independently. It must never
		// classify an existing non-dead actor as disposable.
		return !IsEntityDead(record.m_Entity);
	}

	protected bool IsEntityDead(IEntity entity)
	{
		if (!entity || entity.IsDeleted())
			return false;

		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(
			entity.FindComponent(SCR_CharacterControllerComponent)
		);
		return controller && controller.GetLifeState() == ECharacterLifeState.DEAD;
	}

	protected void DeleteGroup(SCR_AIGroup group)
	{
		if (group && !group.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(group);
	}

	protected void DetachCorpseAndDeleteGroup(IEntity corpse, SCR_AIGroup group)
	{
		if (group && !group.IsDeleted() && corpse && !corpse.IsDeleted())
			group.RemoveAIEntityFromGroup(corpse);

		DeleteGroup(group);
	}

	protected void DeleteEntity(IEntity entity)
	{
		if (entity && !entity.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(entity);
	}

	protected float GetElapsedMs()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return 0;

		return world.GetWorldTime() - m_fStartedAtMs;
	}

	protected float GetInitialPopulationElapsedMs()
	{
		if (m_fInitialPopulationStartedAtMs <= 0)
			return 0;

		return System.GetTickCount() - m_fInitialPopulationStartedAtMs;
	}

	protected void ScheduleRefill(int team)
	{
		AL_BotTeamState state = GetTeamState(team);
		if (!m_bLivePopulationEnabled || !state || state.m_bRefillScheduled)
			return;
		SL_BotSlot missingSlot = FindMissingDesiredSlot(team);
		AL_Ruleset rules = m_TeamScore.GetRules();
		if (!missingSlot || !rules || !rules.CanSpawnBot(missingSlot.botKey, false)) return;
		state.m_bRefillScheduled = true;
		GetGame().GetCallqueue().CallLater(
			MarkRefillReady, Math.Max(m_iRefillDelayMs, 1), false,
			state.m_sTeamKey, m_iInitialPopulationSequence);
	}

	protected void MarkRefillReady(string teamKey, int matchSequence)
	{
		if (!m_bLivePopulationEnabled || matchSequence != m_iInitialPopulationSequence
			|| !IsActiveForGeneration(matchSequence))
			return;
		int team = FindTeamIndex(teamKey);
		AL_BotTeamState state = GetTeamState(team);
		if (!state)
			return;
		state.m_bRefillScheduled = false;
		state.m_iRefillCredits++;
		ReconcileTeam(team);
	}

	protected int GetRefillCredits(int team)
	{
		AL_BotTeamState state = GetTeamState(team);
		if (state)
			return state.m_iRefillCredits;
		return 0;
	}

	protected int GetAvailableRefillCredits(int team)
	{
		int reserved;
		foreach (string botKey, int reservedTeam : m_mRefillCreditReservations)
		{
			if (reservedTeam == team)
				reserved++;
		}
		return Math.Max(GetRefillCredits(team) - reserved, 0);
	}

	protected int GetRetirementDebt(int team)
	{
		return m_SaltLine.GetBotRetirementDebt(GetSaltLineTeamKey(team));
	}

	protected void HandleBotVacancy(int team)
	{
		if (m_bInitialPopulationEnabled)
		{
			ScheduleInitialPopulationAdvance(1);
			return;
		}
		if (!m_bLivePopulationEnabled)
			return;

		int current = GetBotCount(team);
		int desired = GetDesiredBotCount(team);
		int missingActors = m_SaltLine.GetMissingDesiredBotActorCount(
			GetSaltLineTeamKey(team)
		);
		if (missingActors > 0)
		{
			ScheduleRefill(team);
			return;
		}

		CompleteInitialFill(team);
	}

	protected void ConsumeRefillCredit(int team)
	{
		AL_BotTeamState state = GetTeamState(team);
		if (state)
			state.m_iRefillCredits = Math.Max(state.m_iRefillCredits - 1, 0);
	}

	protected bool IsInitialFillComplete(int team)
	{
		AL_BotTeamState state = GetTeamState(team);
		return !state || state.m_bInitialFillComplete;
	}

	protected void ResetFillState()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(MarkRefillReady);
		foreach (AL_BotTeamState state : m_aTeams)
		{
			state.m_bInitialFillComplete = false;
			state.m_iRefillCredits = 0;
			state.m_bRefillScheduled = false;
		}
		m_mRefillCreditReservations.Clear();
		m_mTerminalSpawnFailures.Clear();
	}

	protected void CompleteInitialFill(int team)
	{
		AL_BotTeamState state = GetTeamState(team);
		if (!state)
			return;
		if (state.m_bInitialFillComplete)
		{
			state.m_iRefillCredits = 0;
			return;
		}
		state.m_bInitialFillComplete = true;
	}

	protected string GetTeamName(int team)
	{
		return GetSaltLineTeamKey(team);
	}

	protected void PollPopulation()
	{
		if (GetAvailabilityState()
			!= AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE)
			return;

		ReconcileAllTeams();
		if ((m_Boarding || m_WalkAboard) && m_bLivePopulationEnabled)
		{
			float now = GetGame().GetWorld().GetWorldTime() * 0.001;
			if (m_WalkAboard) m_WalkAboard.Update();
			foreach (AL_BotRecord record : m_aBots)
			{
				if (m_Boarding) m_Boarding.Tick(record.m_Entity, record.m_Group, record.m_Waypoint, now);
				if (m_WalkAboard) m_WalkAboard.Tick(record.m_Group, record.m_Waypoint);
			}
		}
		GetGame().GetCallqueue().CallLater(
			PollPopulation,
			Math.Max(m_iReconcileIntervalMs, 100),
			false
		);
	}

	protected void LogRoster()
	{
		if (GetAvailabilityState()
			!= AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE)
			return;

		EmitRoster();
		ReconcileAllTeams();
		GetGame().GetCallqueue().CallLater(LogRoster, Math.Max(m_iDiagnosticIntervalMs, 1000), false);
	}

	protected void EmitRoster()
	{
		if (GetAvailabilityState() != AL_EBotAvailabilityState.AL_BOT_AVAILABILITY_ACTIVE)
			return;
		CleanDeletedRecords();
		bool synchronized = true;
		foreach (int index, AL_BotTeamState team : m_aTeams)
		{
			int desired = GetDesiredBotCount(index);
			int living = GetBotCount(index);
			if (living != desired)
				synchronized = false;
			string population = string.Format(
				"AL_ROSTER elapsedMs=%1 sequence=%2 teamKey=%3 bots=%4 agents=%5 desiredBots=%6 retirementDebt=%7 humans=%8 target=%9",
				GetElapsedMs(), m_iInitialPopulationSequence, team.m_sTeamKey,
				living, GetAgentCount(index), desired,
				GetRetirementDebt(index), GetHumanCount(index), GetHumanCapacity(index));
			population += string.Format(" spawned=%1 deaths=%2 refillCredits=%3",
				team.m_iSpawned, team.m_iDeaths, team.m_iRefillCredits);
			Print(population, level: LogLevel.DEBUG);
		}
		if (!m_bRosterSyncSeen && synchronized)
		{
			m_bRosterSyncSeen = true;
			if (m_bRespawnValidationRequested)
				BeginRespawnValidation();
		}
	}

	// Observer-only validation seam. Normal sessions never enter this path: the
	// explicit -alRespawnKillBot command is required (old alias retained). It kills one managed actor
	// through the same default hit zone used by ordinary damage so the normal
	// death, SaltLine vacancy, refill-delay, and VoroDeploy replacement path all
	// remain under test.
	protected void BeginRespawnValidation()
	{
		AL_BotRecord subject;
		foreach (AL_BotRecord record : m_aBots)
		{
			if (record && IsRecordAlive(record))
			{
				subject = record;
				break;
			}
		}

		if (!subject)
		{
			Print(
				"AL_RESPAWN_VALIDATION checkpoint=subject_selected result=FAIL reason=no_living_bot",
				LogLevel.ERROR
			);
			return;
		}

		m_sRespawnValidationBotKey = subject.m_sBotKey;
		m_iRespawnValidationOriginalSerial = subject.m_iSerial;
		PrintFormat(
			"AL_RESPAWN_VALIDATION checkpoint=subject_selected result=PASS botKey=%1 serial=%2 position=%3 killDelayMs=%4",
			subject.m_sBotKey,
			subject.m_iSerial,
			subject.m_Entity.GetOrigin(),
			AL_RESPAWN_VALIDATION_KILL_DELAY_MS
		);

		GetGame().GetCallqueue().CallLater(
			IssueRespawnValidationKill,
			AL_RESPAWN_VALIDATION_KILL_DELAY_MS,
			false,
			m_iInitialPopulationSequence
		);
	}

	protected bool IsRespawnValidationMatchLive(int matchSequence)
	{
		return m_bLivePopulationEnabled && m_TeamScore
			&& m_TeamScore.IsMatchLive()
			&& matchSequence == m_iInitialPopulationSequence
			&& matchSequence == m_TeamScore.GetMatchSequence();
	}

	protected void IssueRespawnValidationKill(int matchSequence)
	{
		if (!IsRespawnValidationMatchLive(matchSequence))
			return;

		AL_BotRecord subject = FindRecordByBotKey(m_sRespawnValidationBotKey);
		if (!subject
			|| subject.m_iSerial != m_iRespawnValidationOriginalSerial
			|| !IsRecordAlive(subject))
		{
			Print(
				"AL_RESPAWN_VALIDATION checkpoint=kill_command result=FAIL reason=subject_not_alive",
				LogLevel.ERROR
			);
			return;
		}

		SCR_CharacterDamageManagerComponent damageManager =
			SCR_CharacterDamageManagerComponent.Cast(
				SCR_DamageManagerComponent.GetDamageManager(subject.m_Entity)
			);
		HitZone defaultHitZone;
		if (damageManager)
			defaultHitZone = damageManager.GetDefaultHitZone();

		if (!defaultHitZone || defaultHitZone.IsProxy())
		{
			Print(
				"AL_RESPAWN_VALIDATION checkpoint=kill_command result=FAIL reason=no_authority_hit_zone",
				LogLevel.ERROR
			);
			return;
		}

		m_bRespawnValidationKillIssued = true;
		PrintFormat(
			"AL_RESPAWN_VALIDATION checkpoint=kill_command result=ISSUED command=defaultHitZone.SetHealth(0) botKey=%1 serial=%2 position=%3 healthBefore=%4",
			subject.m_sBotKey,
			subject.m_iSerial,
			subject.m_Entity.GetOrigin(),
			defaultHitZone.GetHealth()
		);
		defaultHitZone.SetHealth(0);
	}

	protected void VerifyRespawnValidationReplacement(
		IEntity replacement,
		int replacementSerial,
		vector expectedPosition,
		int matchSequence)
	{
		if (!IsRespawnValidationMatchLive(matchSequence))
			return;
		bool exists = replacement && !replacement.IsDeleted();
		vector actualPosition;
		if (exists)
			actualPosition = replacement.GetOrigin();

		bool inside = exists && m_SpawnGeometry.IsPositionInArea(actualPosition);
		float displacement;
		if (exists)
			displacement = Math.Sqrt(vector.DistanceSqXZ(actualPosition, expectedPosition));

		LogLevel logLevel = LogLevel.NORMAL;
		if (!exists || !inside)
			logLevel = LogLevel.ERROR;

		PrintFormat(
			"AL_RESPAWN_VALIDATION checkpoint=replacement_verified result=%1 botKey=%2 originalSerial=%3 replacementSerial=%4 expectedPosition=%5 actualPosition=%6 displacement=%7 playZoneInside=%8",
			exists && inside,
			m_sRespawnValidationBotKey,
			m_iRespawnValidationOriginalSerial,
			replacementSerial,
			expectedPosition,
			actualPosition,
			displacement,
			inside,
			level: logLevel
		);
	}

	protected void NotifyBotActorReleased(AL_BotRecord record)
	{
		if (record && m_Boarding) m_Boarding.Cancel(record.m_Entity);
		if (record && m_OnBotActorReleased)
			m_OnBotActorReleased.Invoke(record.m_sBotKey, record.m_Entity);
	}

	protected void SynchronizeKnownBotSlots()
	{
		if (!m_SaltLine)
			return;

		array<string> currentKeys = {};
		foreach (SL_BotSlot slot : m_SaltLine.GetBotSlots())
		{
			if (slot && !slot.botKey.IsEmpty())
				currentKeys.Insert(slot.botKey);
		}

		foreach (string knownKey : m_aKnownBotSlotKeys)
		{
			if (!currentKeys.Contains(knownKey) && m_OnBotSlotRetired)
				m_OnBotSlotRetired.Invoke(knownKey);
		}
		m_aKnownBotSlotKeys = currentKeys;
	}

}
