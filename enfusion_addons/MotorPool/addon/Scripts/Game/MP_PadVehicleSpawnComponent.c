// Server-authoritative vehicle materialization on VoroDeploy pads and MotorPool areas.
//
// Fixed pads submit EXACT_PAD requests through VoroDeploy. Areas supply fresh
// vehicle-footprint layouts to its batch planner, transaction and retry queue.
// Both paths use the authored slot's clearance box and seat occupants. Engine
// startup is requested by the caller. No area placement becomes a permanent pad.
//
// A vehicle that leaves its pad belongs to the game mode. While it remains on
// the pad, MotorPool clears dead or empty vehicles after the inactivity timeout.
// A new request can also reclaim a vehicle whose living occupants are inactive.
// StartRound removes vehicles still on their pads. Respawning pads request
// their own uncrewed replacements; ordinary requests belong to the game mode.

enum MP_EPadCrewState
{
	IDLE,
	REQUESTED,
	ACTIVE
}

enum MP_EPadRequestStatus
{
	ACCEPTED,
	BUSY,
	UNAVAILABLE
}

// The pads and spawn areas beneath one root, served in their own VoroDeploy
// arena and session.
class MP_PadGroup
{
	IEntity m_Root;
	string m_sArenaKey;
	ResourceName m_rVehicleOverride;
	MP_ESpawnCamera m_eSpawnCamera;
	int m_iSessionId;
}

// One authored pad and whatever MotorPool currently has standing on it.
class MP_PadCrewRecord
{
	string m_sPadKey;
	MP_VehiclePadEntity m_PadEntity;
	ref MP_PadGroup m_PadGroup;
	// VoroDeploy's view of the pad, whose access a request's team is checked
	// against, and the team of the latest request.
	ref VDEP_SpawnPadBinding m_Binding;
	ref VDEP_SpawnSurface m_Surface;
	vector m_vSurfaceLocalSpawn[4];
	string m_sTeamKey;
	MP_EPadCrewState m_eState;
	int m_iSerial;
	int m_iRequestHandle;
	int m_iDeferrals;
	VDEP_ESpawnFailure m_eLastDeferral;
	bool m_bTerminallyInvalid;
	// The request the pad holds while its slot is blocked, the pad checks
	// between looks at the slot, the check the next look is due, and the
	// vehicle last found blocking it.
	ref VDEP_SpawnRequest m_HeldRequest;
	int m_iHoldPasses;
	int m_iHoldUntilPass;
	IEntity m_Blocker;
	bool m_bSeatingComplete;
	bool m_bPreparationFailed;
	bool m_bStartEngine;
	bool m_bWaterPad;
	bool m_bAreaPlacement;
	ref MP_AreaPlacementProvider m_PlacementProvider;
	IEntity m_Vehicle;
	SCR_AIGroup m_Group;
	ref array<IEntity> m_aCrew;
	ref array<AIAgent> m_aBoardingAgents = {};
	// Characters the request carries, driver first. Empty for generated AI crew.
	ref array<IEntity> m_aOccupants;
	// Assigned slots for supplied occupants or generated crew, in matching order.
	ref array<BaseCompartmentSlot> m_aSeats;
	// Prefabs of the occupants the pad creates with the vehicle, seated after the
	// characters the request carries.
	ref array<ResourceName> m_aOccupantPrefabs;
	ref array<IEntity> m_aCreatedOccupants = {};
	ResourceName m_rCrewCharacterPrefab;
	// Where the current vehicle was created; its clearance box is traced from
	// here to tell when the vehicle has left the pad.
	vector m_vSpawnTransform[4];
	// The pad's vehicle and the box of its slot, resolved once at startup.
	ref Resource m_VehicleResource;
	MP_RespawningVehicleComponent m_Respawn;
	ref array<ref Resource> m_aVehicleChoices = {};
	vector m_vSlotMins;
	vector m_vSlotMaxs;

	void MP_PadCrewRecord(string padKey, VDEP_SpawnPadEntity padEntity)
	{
		m_sPadKey = padKey;
		m_PadEntity = MP_VehiclePadEntity.Cast(padEntity);
		m_eState = MP_EPadCrewState.IDLE;
		m_aCrew = {};
		m_aOccupants = {};
		m_aSeats = {};
		m_aOccupantPrefabs = {};
	}
}

// Carries the pad identity and requested color through VoroDeploy retries.
class MP_PadSpawnContext : VDEP_SpawnScenarioContext
{
	string m_sPadKey;
	int m_iPackedColor;
	bool m_bStartEngine;
	bool m_bNotifySpawned;
	ref MP_VehicleAreaSlot m_Placement;
	int m_iClearanceSamplesScanned;
	ref array<IEntity> m_aBorrowed = {};
	ref array<ResourceName> m_aPrefabs = {};
	ResourceName m_rCrewPrefab;
}

class MP_PadParticipantProvider : VDEP_SpawnParticipantProvider
{
	MP_PadVehicleSpawnComponent m_Owner;

	void MP_PadParticipantProvider(MP_PadVehicleSpawnComponent owner)
	{
		m_Owner = owner;
	}

	override VDEP_ESpawnParticipantOutcome Collect(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		if (!m_Owner)
		{
			snapshot = null;
			return VDEP_ESpawnParticipantOutcome.FATAL;
		}

		return m_Owner.CollectParticipants(request, effectiveArea, snapshot);
	}
}

class MP_PadVehicleMaterializer : VDEP_SpawnMaterializer
{
	MP_PadVehicleSpawnComponent m_Owner;

	void MP_PadVehicleMaterializer(MP_PadVehicleSpawnComponent owner)
	{
		m_Owner = owner;
	}

	override VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		if (!m_Owner)
		{
			committedEntity = null;
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		}

		return m_Owner.Materialize(request, result, committedEntity);
	}

	override bool SupportsBatchRollback(VDEP_SpawnRequest request)
	{
		return request.m_PlacementProvider != null;
	}

	override bool Rollback(VDEP_SpawnRequest request, VDEP_SpawnResult result, IEntity committedEntity)
	{
		return m_Owner && m_Owner.RollbackAreaVehicle(request);
	}
}

class MP_PadRequestObserver : VDEP_SpawnRequestObserver
{
	MP_PadVehicleSpawnComponent m_Owner;

	void MP_PadRequestObserver(MP_PadVehicleSpawnComponent owner)
	{
		m_Owner = owner;
	}

	override void OnSpawnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (m_Owner)
			m_Owner.OnRequestStateChanged(requestHandle, request, state, result);
	}
}

void MP_PadVehicleSpawnedMethod(string padKey, IEntity vehicle);
typedef func MP_PadVehicleSpawnedMethod;
typedef ScriptInvokerBase<MP_PadVehicleSpawnedMethod> MP_PadVehicleSpawnedInvoker;

[ComponentEditorProps(category: "GameScripted/MotorPool", description: "Serves fixed vehicle pads and fresh vehicle batches inside authored areas, using VoroDeploy session constraints.")]
class MP_PadVehicleSpawnComponentClass : SCR_BaseGameModeComponentClass
{
}

class MP_PadVehicleSpawnComponent : SCR_BaseGameModeComponent
{
	protected static const int READY_RETRY_MS = 250;
	protected static const int READY_MAX_ATTEMPTS = 80;
	// Boarding and engine startup need a few frames; aircraft rotors then need
	// time to spin up. Roadblock Runners gave an aircraft 30 seconds.
	protected static const int ENGINE_RETRY_MS = 500;
	protected static const int ENGINE_MAX_ATTEMPTS = 60;
	// Attempts spent on the ordinary input request before forcing the start.
	protected static const int ENGINE_POLITE_ATTEMPTS = 3;
	// An aircraft is ready once every rotor reaches this share of its target RPM.
	protected static const float ROTOR_READY_FRACTION = 0.95;
	// How often a pad checks on the vehicle it holds, or clears wrecks while it
	// waits for one.
	static const int PAD_CHECK_MS = 500;
	// A blocked slot is looked at again after one pad check, then after twice
	// as many each time it is still blocked, up to this many.
	protected static const int BLOCKED_CHECK_MAX_PASSES = 8;
	// How far an authored pad may sit from its ground before it is called out.
	protected static const float PAD_GROUNDING_TOLERANCE_M = 0.5;
	// The slot's floor is the spawn height; a parked vehicle settles a few
	// centimetres below it and still counts as standing in the slot.
	protected static const float PAD_SETTLE_TOLERANCE_M = 0.5;

	protected static MP_PadVehicleSpawnComponent s_Instance;
	protected Vehicle m_TraceCarrier;
	// Every group here has an open session.
	protected ref array<ref MP_PadGroup> m_aGroups = {};

	[Attribute("0", UIWidgets.CheckBox, "Serve vehicle requests for authored pads and spawn areas.", category: "MotorPool/Pad Vehicle Spawn")]
	protected bool m_bEnabled;

	[Attribute("motorpool-pads", UIWidgets.EditBox, "Arena key of the VoroDeploy arena whose pads are used. Must match the arena root's VDEP_SpawnArenaConfigurationComponent.", category: "MotorPool/Pad Vehicle Spawn")]
	protected string m_sArenaKey;

	[Attribute("MP_PadSpawnRoot", UIWidgets.EditBox, "World entity whose descendants are searched for enabled vehicle pads and spawn areas. A missing named root leaves the spawner inactive. Leave empty when the game mode selects a pad root for each round.", category: "MotorPool/Pad Vehicle Spawn")]
	protected string m_sPadRootEntityName;

	[Attribute("{000CD338713F2B5A}Prefabs/AI/Groups/Group_Base.et", UIWidgets.ResourceNamePicker, "Empty AI group that owns each pad crew.", "et", category: "MotorPool/Pad Vehicle Spawn/Resources")]
	protected ResourceName m_rGroupPrefab;

	[Attribute("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et", UIWidgets.ResourceNamePicker, "Character used for the driver and every passenger.", "et", category: "MotorPool/Pad Vehicle Spawn/Resources")]
	protected ResourceName m_rCharacterPrefab;

	[Attribute("US", UIWidgets.EditBox, "Faction key applied to the group and every crew member. Also the VoroDeploy team of a request that names none, so the pads must allow it.", category: "MotorPool/Pad Vehicle Spawn")]
	protected string m_sFactionKey;

	[Attribute("2", UIWidgets.EditBox, "AI crew size per vehicle, including the driver. Zero leaves vehicles empty when a request supplies no occupants.", "0 8 1", category: "MotorPool/Pad Vehicle Spawn")]
	protected int m_iCrewSize;

	[Attribute("30", UIWidgets.EditBox, "Seconds without vehicle movement with a running engine and a living, conscious seated driver before a pad can reclaim it. Crew changes start the same grace period. Dead or empty vehicles clear automatically. Zero permits immediate reclamation.", "0 300 1", category: "MotorPool/Pad Vehicle Spawn")]
	protected int m_iInactivitySeconds;

	[Attribute("0.5", UIWidgets.EditBox, "Distance in metres from the last activity position that counts as movement. Requires a running engine and a living, conscious seated driver; smaller movements accumulate until this distance is reached.", "0.05 10 0.05", category: "MotorPool/Pad Vehicle Spawn")]
	protected float m_fActivityMovementMeters;

	[Attribute("20", UIWidgets.EditBox, "Combined maximum of wrecks and abandoned vehicles spawned by this MotorPool. Above this count, old-enough vehicles are removed farthest from human players first. Living occupants are protected. Zero retains no eligible vehicles.", "0 1000 1", category: "MotorPool/Cleanup")]
	protected int m_iMaxAbandonedVehicles;

	[Attribute("60", UIWidgets.EditBox, "Minimum seconds continuously without living occupants before overflow cleanup may remove a vehicle. Boarding restarts the grace period. Native expiry and pad reclamation retain their own rules.", "0 604800 1", category: "MotorPool/Cleanup")]
	protected float m_fMinimumCleanupSeconds;

	// VoroDeploy's ground validator is built around a standing actor and caps its
	// test cylinder at two metres, so this is deliberately an actor-sized probe
	// for terrain, water, slope and containment. The vehicle's own volume is
	// checked separately against the box of the pad's slot.
	[Attribute("1.5", UIWidgets.EditBox, "Horizontal actor-cylinder radius VoroDeploy validates, in metres.", "0.5 2 0.1", category: "MotorPool/Pad Vehicle Spawn/Clearance")]
	protected float m_fVehicleRadius;

	[Attribute("2.5", UIWidgets.EditBox, "Actor-cylinder height VoroDeploy validates, in metres.", "0.5 3 0.1", category: "MotorPool/Pad Vehicle Spawn/Clearance")]
	protected float m_fVehicleHeight;

	protected bool m_bRunning;
	protected bool m_bVehiclesHeld;
	// Every machine reads the held vehicles from here.
	protected static MP_PadVehicleSpawnComponent s_Holder;
	[RplProp()]
	protected ref array<RplId> m_aHeldVehicles = {};
	protected int m_iLastSessionId;
	protected int m_iReadyAttempts;
	protected int m_iSerialCounter;
	protected IEntity m_DepartureSubject;
	protected VDEP_SpawnServiceComponent m_SpawnService;
	protected ref MP_PadParticipantProvider m_ParticipantProvider;
	protected ref MP_PadVehicleMaterializer m_Materializer;
	protected ref MP_PadRequestObserver m_Observer;
	protected ref MP_PadVehicleSpawnedInvoker m_OnPadVehicleSpawned;
	protected ref array<ref MP_PadCrewRecord> m_aRecords = {};
	protected ref array<ref MP_VehicleActivity> m_aActivity = {};
	protected int m_iActivityCheck;
	protected ref array<ref MP_PadCrewRecord> m_aAreaTemplates = {};
	protected int m_iFixedPadCount;
	protected ref MP_VehicleCleanup m_VehicleCleanup = new MP_VehicleCleanup();

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		s_Holder = this;
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!m_bEnabled || !Replication.IsServer())
			return;

		s_Instance = this;
		m_bRunning = true;
		m_ParticipantProvider = new MP_PadParticipantProvider(this);
		m_Materializer = new MP_PadVehicleMaterializer(this);
		m_Observer = new MP_PadRequestObserver(this);
		GetGame().GetCallqueue().CallLater(CheckVehicleCleanup, PAD_CHECK_MS, true);
		if (!m_sPadRootEntityName.IsEmpty())
			GetGame().GetCallqueue().CallLater(InitializeWhenReady, READY_RETRY_MS, false);
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		Shutdown();
		super.OnGameModeEnd(data);
	}

	override void OnDelete(IEntity owner)
	{
		Shutdown();
		if (s_Holder == this) s_Holder = null;
		super.OnDelete(owner);
	}

	ResourceName GetDefaultCrewCharacter() { return m_rCharacterPrefab; }

	static MP_PadVehicleSpawnComponent GetInstance()
	{
		return s_Instance;
	}

	protected void Shutdown()
	{
		if (!m_bRunning)
			return;

		m_bRunning = false;
		foreach (MP_PadCrewRecord record : m_aRecords)
			ReleaseCrewBoarding(record);
		GetGame().GetCallqueue().Remove(InitializeWhenReady);
		GetGame().GetCallqueue().Remove(CheckPads);
		GetGame().GetCallqueue().Remove(CheckVehicleCleanup);
		m_VehicleCleanup.Clear();
		if (m_SpawnService)
		{
			foreach (MP_PadGroup group : m_aGroups)
				m_SpawnService.CloseSession(group.m_sArenaKey, group.m_iSessionId);
		}
		m_aGroups.Clear();
		if (s_Instance == this)
			s_Instance = null;
	}

	// --- Bring-up -----------------------------------------------------------

	// Serves this root alone, after VoroDeploy is ready and before requesting any
	// vehicles for the round. Every group served until now is removed first.
	bool SelectPadRoot(IEntity padRoot, bool rebindSources = false)
	{
		string arenaKey = GetServableArenaKey(padRoot);
		if (arenaKey.IsEmpty())
			return false;
		if (m_aGroups.Count() == 1 && m_aGroups[0].m_Root == padRoot && m_aGroups[0].m_sArenaKey == arenaKey
			&& m_aGroups[0].m_rVehicleOverride.IsEmpty() && m_aGroups[0].m_eSpawnCamera == MP_ESpawnCamera.USE_PAD_SETTING && !rebindSources)
			return true;

		return ServeNewRoot(padRoot, arenaKey, rebindSources);
	}

	protected bool ServeNewRoot(IEntity padRoot, string arenaKey, bool rebindSources, ResourceName vehicleOverride = ResourceName.Empty)
	{
		StopPads();
		SetVehiclesHeld(false);
		m_aActivity.Clear();
		// A root that cannot be served leaves the spawner off, as a named root does.
		m_bRunning = AddGroup(padRoot, arenaKey, rebindSources, vehicleOverride);
		return m_bRunning;
	}

	// Serves this root's pads and spawn areas beside the groups already served,
	// in the root's own arena. Pad and area keys stay unique across groups.
	bool AddPadRoot(IEntity padRoot, bool rebindSources = false)
	{
		string arenaKey = GetServableArenaKey(padRoot);
		return !arenaKey.IsEmpty() && AddGroup(padRoot, arenaKey, rebindSources);
	}

	// Cancels this root's requests and clears the vehicles its pads still hold.
	// Vehicles that left stay mode-owned, and the other groups keep serving.
	void RemovePadRoot(IEntity padRoot)
	{
		foreach (MP_PadGroup group : m_aGroups)
		{
			if (group.m_Root != padRoot)
				continue;
			RemoveGroup(group);
			return;
		}
	}

	protected string GetServableArenaKey(IEntity padRoot)
	{
		if (!m_bRunning || !Replication.IsServer() || !padRoot || padRoot.IsDeleted())
			return "";
		VDEP_SpawnArenaConfigurationComponent arena = VDEP_SpawnArenaConfigurationComponent.Cast(padRoot.FindComponent(VDEP_SpawnArenaConfigurationComponent));
		ResolveSpawnService();
		if (!arena || !m_SpawnService || !m_SpawnService.IsReady())
			return "";
		return arena.GetArenaKey();
	}

	// Serving a group's other pads would hide a pad that cannot serve its
	// vehicle, so one such pad keeps the whole group from starting.
	protected bool AddGroup(IEntity padRoot, string arenaKey, bool rebindSources, ResourceName vehicleOverride = ResourceName.Empty)
	{
		MP_PadGroup group = new MP_PadGroup();
		group.m_Root = padRoot;
		group.m_sArenaKey = arenaKey;
		group.m_rVehicleOverride = vehicleOverride;
		array<ref MP_PadCrewRecord> pads = {};
		array<ref MP_PadCrewRecord> areas = {};
		array<ResourceName> vehicles = {};
		if (!vehicleOverride.IsEmpty()) vehicles.Insert(vehicleOverride);
		array<string> errors = {};
		FactionManager factions = GetGame().GetFactionManager();
		if (m_iCrewSize > 0 && (!factions || !factions.GetFactionByKey(m_sFactionKey)))
			errors.Insert("crew faction " + m_sFactionKey + ": not_in_faction_manager");
		BuildPadRecords(padRoot, pads, areas, vehicles, errors);
		BaseWorld world = GetGame().GetWorld();
		array<ref VDEP_SpawnPadBinding> bindings = {};
		string duplicate;
		foreach (MP_PadCrewRecord built : pads)
		{
			if (!built.m_Surface && !built.m_bWaterPad && built.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE)
				ReportPadGrounding(built.m_Binding, world);
			bindings.Insert(built.m_Binding);
			if (FindRecord(built.m_sPadKey))
				duplicate = built.m_sPadKey;
		}
		foreach (MP_PadCrewRecord builtArea : areas)
		{
			if (FindArea(builtArea.m_sPadKey))
				duplicate = builtArea.m_sPadKey;
		}

		string failure;
		VDEP_ESpawnFailure sessionFailure;
		if (!errors.IsEmpty())
		{
			foreach (string problem : errors)
				PrintFormat("MOTORPOOL_PADSPAWN event=pad_invalid %1", problem, level: LogLevel.ERROR);
			failure = string.Format("invalid_pads: %1", errors[0]);
		}
		else if (pads.IsEmpty() && areas.IsEmpty())
			failure = string.Format("no_enabled_pads padRoot=%1", padRoot);
		else if (!duplicate.IsEmpty())
			failure = "key_in_use key=" + duplicate;
		else if (rebindSources && !m_SpawnService.RebindPadSources(arenaKey, bindings))
			failure = "pad_source_rebind arena=" + arenaKey;
		else if (!OpenNextSession(group, sessionFailure))
			failure = string.Format("session_open arena=%1 failure=%2", arenaKey, typename.EnumToString(VDEP_ESpawnFailure, sessionFailure));
		if (!failure.IsEmpty())
		{
			PrintFormat("MOTORPOOL_PADSPAWN event=start_failed reason=%1", failure, level: LogLevel.ERROR);
			return false;
		}

		foreach (MP_PadCrewRecord pad : pads)
		{
			pad.m_PadGroup = group;
			// Fixed pads stay ahead of the area placements appended behind them.
			m_aRecords.InsertAt(pad, m_iFixedPadCount);
			m_iFixedPadCount++;
		}
		foreach (MP_PadCrewRecord area : areas)
		{
			area.m_PadGroup = group;
			m_aAreaTemplates.Insert(area);
		}
		m_aGroups.Insert(group);
		PrintFormat("MOTORPOOL_PADSPAWN event=ready arena=%1 pads=%2 areas=%3", arenaKey, pads.Count(), areas.Count(), level: LogLevel.DEBUG);
		if (m_aGroups.Count() == 1)
			GetGame().GetCallqueue().CallLater(CheckPads, PAD_CHECK_MS, true);
		return true;
	}

	protected void RemoveGroup(MP_PadGroup group)
	{
		for (int index = m_aRecords.Count() - 1; index >= 0; index--)
		{
			MP_PadCrewRecord record = m_aRecords[index];
			if (record.m_PadGroup != group)
				continue;
			ClearPadForRound(record);
			m_aRecords.RemoveOrdered(index);
			if (index < m_iFixedPadCount)
				m_iFixedPadCount--;
		}
		for (int area = m_aAreaTemplates.Count() - 1; area >= 0; area--)
		{
			if (m_aAreaTemplates[area].m_PadGroup == group)
				m_aAreaTemplates.RemoveOrdered(area);
		}
		// Closing the session cancels whatever the group still had queued.
		if (m_SpawnService)
			m_SpawnService.CloseSession(group.m_sArenaKey, group.m_iSessionId);
		m_aGroups.RemoveItemOrdered(group);
		if (m_aGroups.IsEmpty())
			GetGame().GetCallqueue().Remove(CheckPads);
	}

	protected void InitializeWhenReady()
	{
		if (!m_bRunning)
			return;

		BaseWorld world = GetGame().GetWorld();
		ResolveSpawnService();
		bool serviceReady = m_SpawnService && m_SpawnService.IsReady();

		// The spawn service compiles its arenas asynchronously, so retrying for a
		// second or two after the mode starts is normal.
		if (!world || !serviceReady)
		{
			m_iReadyAttempts++;
			if (m_iReadyAttempts < READY_MAX_ATTEMPTS)
			{
				GetGame().GetCallqueue().CallLater(InitializeWhenReady, READY_RETRY_MS, false);
				return;
			}

			PrintFormat(
				"MOTORPOOL_PADSPAWN event=start_failed reason=not_ready service=%1",
				serviceReady,
				level: LogLevel.ERROR
			);
			m_bRunning = false;
			return;
		}

		// A game mode shared by several worlds also runs in worlds without its
		// pads. The service compiled the loaded world, so no root will appear later,
		// and a mode that needs the pads fails on finding none.
		IEntity padRoot = world.FindEntityByName(m_sPadRootEntityName);
		if (!padRoot || padRoot.IsDeleted())
		{
			m_bRunning = false;
			return;
		}
		m_bRunning = AddGroup(padRoot, m_sArenaKey, false);
	}

	// Areas contribute vehicle/access metadata; only fixed pads contribute positions.
	protected void BuildPadRecords(IEntity padRoot, notnull array<ref MP_PadCrewRecord> records,
		notnull array<ref MP_PadCrewRecord> areas, array<ResourceName> vehicleOverrides, notnull array<string> errors)
	{
		array<VDEP_SpawnPadEntity> pads = {};
		CollectPads(padRoot, pads);
		array<string> keys = {};
		bool overrideVehicles = vehicleOverrides && !vehicleOverrides.IsEmpty();
		foreach (VDEP_SpawnPadEntity pad : pads)
		{
			array<ref VDEP_SpawnPadBinding> bindings = {};
			string bindingFailure;
			bool valid;
			MP_VehicleSpawnAreaEntity area = MP_VehicleSpawnAreaEntity.Cast(pad);
			if (pad.IsExactPadSource()) area = null;
			if (area)
			{
				VDEP_SpawnPadBinding metadata;
				valid = area.ValidateAuthoring(bindingFailure) && area.TryBuildBinding(metadata, bindingFailure);
				if (valid)
					bindings.Insert(metadata);
			}
			else
				valid = pad.TryBuildBindings(bindings, bindingFailure);
			if (!valid || bindings.IsEmpty())
			{
				errors.Insert("pad " + pad.GetName() + ": " + bindingFailure);
				continue;
			}
			foreach (VDEP_SpawnPadBinding binding : bindings)
			{
				MP_PadCrewRecord record = new MP_PadCrewRecord(binding.m_sPadKey, pad);
				record.m_Binding = binding;
				record.m_Surface = binding.CaptureSpawnSurface();
				if (!record.m_PadEntity)
				{
					errors.Insert("pad " + record.m_sPadKey + ": not_a_vehicle_pad");
					continue;
				}
				if (keys.Contains(record.m_sPadKey))
				{
					errors.Insert("pad " + record.m_sPadKey + ": duplicate_key");
					continue;
				}
				record.m_Respawn = MP_RespawningVehicleComponent.Cast(pad.FindComponent(MP_RespawningVehicleComponent));
				if (record.m_Respawn && overrideVehicles)
				{
					errors.Insert("pad " + record.m_sPadKey + ": autonomous Respawning Vehicle stock cannot take a vehicle override");
					continue;
				}
				string slotFailure = ResolvePadSlot(record);
				if (!slotFailure.IsEmpty())
				{
					errors.Insert("pad " + record.m_sPadKey + ": " + slotFailure);
					continue;
				}
				array<ResourceName> vehiclePrefabs = {};
				if (record.m_Respawn)
				{
					if (area || record.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND || !record.m_Respawn.HasValidTimers())
					{
						errors.Insert("pad " + record.m_sPadKey + ": respawn_requires_ground_or_water_pad_and_valid_timers");
						continue;
					}
					// Respawning stock is requested with standard timing.
					if (!binding.IsEligibleForStandardTiming())
					{
						errors.Insert("pad " + record.m_sPadKey + ": respawn_pad_is_round_start_only");
						continue;
					}
					string respawnTeam = GetRespawnTeamKey(record);
					if (respawnTeam.IsEmpty() || !binding.Allows(VDEP_ESpawnAffiliation.NAMED_TEAM, respawnTeam))
					{
						errors.Insert("pad " + record.m_sPadKey + ": respawn_team_not_admitted");
						continue;
					}
					record.m_Respawn.GetVehiclePrefabs(record.m_PadEntity.GetVehiclePrefab(), vehiclePrefabs);
				}
				else if (overrideVehicles)
					vehiclePrefabs.Copy(vehicleOverrides);
				else
					record.m_PadEntity.GetVehiclePrefabs(vehiclePrefabs);
				foreach (int candidate, ResourceName vehiclePrefab : vehiclePrefabs)
				{
					string problem = ResolvePadVehicle(record, vehiclePrefab);
					if (!problem.IsEmpty())
					{
						errors.Insert(string.Format("pad %1 vehicle %2 (%3): %4", record.m_sPadKey, candidate + 1, vehiclePrefab, problem));
						continue;
					}
					record.m_aVehicleChoices.Insert(record.m_VehicleResource);
				}
				keys.Insert(record.m_sPadKey);
				if (area)
				{
					record.m_PlacementProvider = new MP_AreaPlacementProvider();
					record.m_PlacementProvider.m_Area = area;
					record.m_PlacementProvider.m_aRecords = m_aRecords;
					areas.Insert(record);
				}
				else
					records.Insert(record);
			}
		}
	}

	bool ValidatePadRoot(IEntity padRoot, notnull array<ref MP_PadCrewRecord> records, out string reason,
		array<ResourceName> vehicleOverrides = null, array<string> errors = null)
	{
		reason = "";
		records.Clear();
		if (!m_bEnabled)
		{
			reason = "MotorPool pad vehicle spawning is disabled on the game mode";
			return false;
		}
		VDEP_SpawnArenaConfigurationComponent arena;
		if (padRoot)
			arena = VDEP_SpawnArenaConfigurationComponent.Cast(padRoot.FindComponent(VDEP_SpawnArenaConfigurationComponent));
		if (!arena || arena.GetArenaKey().IsEmpty())
		{
			reason = "pad root must have a VoroDeploy arena key";
			return false;
		}
		array<ref MP_PadCrewRecord> areas = {};
		array<string> problems = {};
		BuildPadRecords(padRoot, records, areas, vehicleOverrides, problems);
		foreach (MP_PadCrewRecord area : areas) records.Insert(area);
		// Only startup checks the ground, while the world stands as authored. A pad
		// that play blocks later, such as with a ruin, just stays empty.
		VDEP_SpawnGeometryComponent geometry = VDEP_SpawnGeometryComponent.Cast(GetOwner().FindComponent(VDEP_SpawnGeometryComponent));
		foreach (MP_PadCrewRecord record : records)
		{
			VDEP_SpawnActorProfile profile = CreatePadVehicleProfile(record);
			VDEP_EGroundValidationFailure failure;
			if (geometry && profile.m_bCovered && !record.m_Surface
				&& geometry.HasFixedGroundFailure(padRoot.GetWorld(), record.m_Binding.m_vPosition, profile, failure))
				problems.Insert("pad " + record.m_sPadKey + ": ground_" + typename.EnumToString(VDEP_EGroundValidationFailure, failure));
		}
		if (errors) errors.InsertAll(problems);
		if (!problems.IsEmpty())
			reason = problems[0];
		else if (records.IsEmpty())
			reason = "no enabled pads beneath " + padRoot.GetName();
		return reason.IsEmpty();
	}

	string GetCrewFactionKey()
	{
		return m_sFactionKey;
	}

	int GetCrewSize()
	{
		return m_iCrewSize;
	}

	// Each round runs in its own VoroDeploy session, so closing the previous one
	// cancels whatever that round still had queued.
	protected bool OpenNextSession(MP_PadGroup group, out VDEP_ESpawnFailure failure)
	{
		group.m_iSessionId = ++m_iLastSessionId;
		return m_SpawnService.OpenSession(group.m_sArenaKey, group.m_iSessionId, failure);
	}

	// A pad dragged off its ground in the editor no longer shows where its
	// vehicle will stand. Saying so at startup turns that into an authoring
	// error someone can fix.
	protected void ReportPadGrounding(VDEP_SpawnPadBinding binding, BaseWorld world)
	{
		float surfaceY = GetPadGroundY(world, binding.m_vPosition);
		float delta = binding.m_vPosition[1] - surfaceY;
		if (Math.AbsFloat(delta) <= PAD_GROUNDING_TOLERANCE_M)
			return;

		PrintFormat(
			"MOTORPOOL_PADSPAWN event=pad_off_ground pad=%1 position=%2 surfaceY=%3 deltaM=%4",
			binding.m_sPadKey,
			binding.m_vPosition,
			surfaceY,
			delta,
			level: LogLevel.WARNING
		);
	}

	// A pad's ground is the first solid surface beneath its footprint: the
	// terrain, or an object such as a deck or ramp.
	protected float GetPadGroundY(BaseWorld world, vector position)
	{
		float groundY = world.GetSurfaceY(position[0], position[2]);
		TraceCylinder trace = new TraceCylinder();
		Math3D.AnglesToMatrix(vector.Zero, trace.Mat);
		trace.Radius = m_fVehicleRadius;
		trace.Height = 0.01;
		trace.Flags = TraceFlags.ENTS;
		trace.Start = position + vector.Up * PAD_GROUNDING_TOLERANCE_M;
		trace.End = Vector(position[0], groundY, position[2]);
		if (trace.Start[1] > groundY)
			groundY = Math.Lerp(trace.Start[1], groundY, world.TraceMove(trace, VDEP_GroundValidator.WaterClearanceTraceCallback));
		return groundY;
	}

	protected string ResolvePadSlot(MP_PadCrewRecord record)
	{
		MP_VehiclePadEntity pad = record.m_PadEntity;
		SCR_EEntitySpawnerSlotType slotType;
		if (!pad.GetSlot(slotType, record.m_vSlotMins, record.m_vSlotMaxs))
			return "slot_invalid";
		record.m_bWaterPad = pad.SpawnsOnWater();
		MP_VehicleSpawnAreaEntity area = MP_VehicleSpawnAreaEntity.Cast(pad);
		if (area && pad.IsExactPadSource() && !record.m_Surface) record.m_bWaterPad = area.UsesWaterAt(record.m_Binding.m_vPosition);
		if (record.m_Surface && pad.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND)
			return "moving_surface_requires_ground_or_water_pad";
		// An area checks the surface under each slot it plans.
		float waterY;
		bool checkWater = true;
#ifdef WORKBENCH
		// Inland water surfaces are unavailable in the authoring world.
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (record.m_bWaterPad && editor && editor.GetApi() && pad.GetWorld() == editor.GetApi().GetWorld())
		{
			BaseWorld world = pad.GetWorld();
			checkWater = world.IsOcean() && world.GetSurfaceY(record.m_Binding.m_vPosition[0], record.m_Binding.m_vPosition[2]) < world.GetOceanBaseHeight();
		}
#endif
		if (checkWater && !record.m_Surface && pad.IsExactPadSource() && pad.GetSpawnMode() == MP_EVehicleSpawnMode.GROUND
			&& TryGetStillWaterY(pad.GetWorld(), record.m_Binding.m_vPosition, waterY) != record.m_bWaterPad)
		{
			if (record.m_bWaterPad)
				return "water_pad_not_over_water";
			// A ground pad may stand on a deck above the water.
			if (waterY > GetPadGroundY(pad.GetWorld(), record.m_Binding.m_vPosition))
				return "pad_over_water_needs_water_pad";
		}
		if (pad.CanSpawnOnWater() && pad.GetWaterDepth() <= 0)
			return "water_depth_invalid";
		if (pad.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND)
		{
			MP_AirborneAirplanePadEntity airborne = MP_AirborneAirplanePadEntity.Cast(pad);
			MP_ParkedAirplanePadEntity parked = MP_ParkedAirplanePadEntity.Cast(pad);
			if ((airborne && (airborne.GetAirSpeed() <= 0 || airborne.GetAirThrottle() < 0 || airborne.GetAirThrottle() > 1))
				|| (parked && parked.GetParkingHold() <= 0))
				return "airplane_settings_invalid";
		}

		return "";
	}

	protected string ResolvePadVehicle(MP_PadCrewRecord record, ResourceName vehiclePrefab)
	{
		if (vehiclePrefab.IsEmpty()) return "vehicle_missing";
		Resource vehicle = Resource.Load(vehiclePrefab);
		if (!vehicle || !vehicle.IsValid()) return "vehicle_missing";
		IEntitySource source = vehicle.GetResource().ToEntitySource();
		typename vehicleType;
		if (source) vehicleType = source.GetClassName().ToType();
		if (!vehicleType || !vehicleType.IsInherited(Vehicle)) return "not_a_vehicle_prefab";
		MP_VehiclePadEntity pad = record.m_PadEntity;
		if (pad.CanSpawnOnWater() && !pad.SupportsWater(vehicle, vehiclePrefab)) return "vehicle_not_water_compatible";
		if (pad.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND && !SCR_BaseContainerTools.FindComponentSource(vehicle, MP_AirplaneSpawnComponent))
			return "airplane_adapter_missing";
		record.m_VehicleResource = vehicle;
		return "";
	}

	protected void ResolveSpawnService()
	{
		if (m_SpawnService)
			return;

		SCR_BaseGameMode gameMode = GetGameMode();
		if (gameMode)
		{
			m_SpawnService = VDEP_SpawnServiceComponent.Cast(
				gameMode.FindComponent(VDEP_SpawnServiceComponent)
			);
		}
	}

	// Mirrors VoroDeploy's own descendant walk so hierarchy stays organizational.
	protected void CollectPads(IEntity parent, notnull array<VDEP_SpawnPadEntity> pads)
	{
		if (!parent)
			return;

		IEntity child = parent.GetChildren();
		while (child)
		{
			VDEP_SpawnPadEntity pad = VDEP_SpawnPadEntity.Cast(child);
			if (pad && pad.IsEnabled())
				pads.Insert(pad);

			CollectPads(child, pads);
			child = child.GetSibling();
		}
	}

	protected void PruneAreaRecords()
	{
		for (int index = m_aRecords.Count() - 1; index >= m_iFixedPadCount; index--)
		{
			if (m_aRecords[index].m_eState == MP_EPadCrewState.IDLE)
				m_aRecords.Remove(index);
		}
	}

	int GetSpawnAreaCount()
	{
		if (!m_bRunning)
			return 0;
		return m_aAreaTemplates.Count();
	}

	MP_PadCrewRecord GetSpawnAreaAt(int index)
	{
		return m_aAreaTemplates[index];
	}

	bool IsWaitingForAreaCapacity(string spawnKey)
	{
		MP_PadCrewRecord record = FindRecord(spawnKey);
		return record && record.m_bAreaPlacement && m_SpawnService
			&& m_SpawnService.IsRequestWaitingForCapacity(record.m_iRequestHandle);
	}

	bool IsPadRequestPending(string spawnKey)
	{
		MP_PadCrewRecord record = FindRecord(spawnKey);
		return record && record.m_eState == MP_EPadCrewState.REQUESTED && (record.m_HeldRequest
			|| (m_SpawnService && m_SpawnService.IsRequestPending(record.m_iRequestHandle)));
	}

	bool IsPadRequestDeferred(string spawnKey)
	{
		MP_PadCrewRecord record = FindRecord(spawnKey);
		if (!record || record.m_eState != MP_EPadCrewState.REQUESTED) return false;
		if (record.m_bAreaPlacement)
		{
			if (m_SpawnService && m_SpawnService.IsRequestWaitingForCapacity(record.m_iRequestHandle))
				return true;
			// Round-start callers can release a capacity wait. A search that is
			// still scanning should keep the racer in normal staging.
			if (record.m_eLastDeferral == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED
				|| record.m_eLastDeferral == VDEP_ESpawnFailure.NO_VALID_POSITION)
				return false;
		}
		return record.m_iDeferrals > 0;
	}

	bool IsAreaRequestPending(string spawnKey)
	{
		MP_PadCrewRecord record = FindRecord(spawnKey);
		return record && record.m_bAreaPlacement && m_SpawnService
			&& m_SpawnService.IsRequestPending(record.m_iRequestHandle);
	}

	bool ValidatePlacement(MP_PadCrewRecord source, string arenaKey, MP_AreaVehicleRequest payload,
		VDEP_PlayArea overallArea, VDEP_TeamSpawnAreaRouter router, bool checkSlot, out string reason)
	{
		VDEP_SpawnServiceComponent service = VDEP_SpawnServiceComponent.Cast(GetOwner().FindComponent(VDEP_SpawnServiceComponent));
		reason = "spawn service missing";
		if (!service)
			return false;
		if (!source.m_Binding.Allows(VDEP_ESpawnAffiliation.NAMED_TEAM, payload.m_sTeamKey)
			|| (payload.m_eTiming != VDEP_ESpawnTiming.ROUND_START && !source.m_Binding.IsEligibleForStandardTiming()))
		{
			reason = "source does not admit this team or timing";
			return false;
		}
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(source.m_sPadKey, arenaKey, 1, payload.m_sTeamKey,
			CreatePadVehicleProfile(source),
			new MP_PadParticipantProvider(this), new MP_PadVehicleMaterializer(this), null);
		request.m_PlacementProvider = source.m_PlacementProvider;
		request.m_bAIControlled = payload.m_bAIControlled;
		request.m_eTiming = payload.m_eTiming;
		bool exact = source.m_PadEntity.IsExactPadSource();
		if (exact) ConfigureExactPadRequest(request, source);
		VDEP_SpawnPlacementQuery query;
		if (!service.BuildPlacementValidationQuery(request, overallArea, router, query, reason))
			return false;
		if (!exact) return source.m_PlacementProvider.m_Area.ValidatePlacement(query, reason);

		VDEP_SpawnResult result;
		if (!query.m_Geometry.ResolveExactSpawnPositionNow(request, query.m_Participants, query.m_Area, query.m_Anchors,
			source.m_Binding.GetCurrentPosition(), VDEP_ESpawnPositionSource.AUTHORED_PAD, source.m_sPadKey,
			source.m_Binding.GetCurrentFacingDirection(), result, null, source.m_Surface))
		{
			reason = result.m_sDetail;
			return false;
		}
		if (!checkSlot) return true;
		vector transform[4];
		BuildSpawnTransform(source, result, transform);
		IEntity blocker;
		if (!IsPadClearanceBlocked(source, transform, blocker, null, true)) return true;
		reason = "fixed pad slot is obstructed or lacks water depth";
		return false;
	}

	// Queued callers receive the normal vehicle-spawned callback on commit.
	// Capacity failures remain in VoroDeploy until space opens or cancellation.
	bool QueueAreaVehicle(string areaKey, MP_AreaVehicleRequest payload, out string spawnKey)
	{
		spawnKey = "";
		MP_PadCrewRecord record;
		string reason;
		VDEP_SpawnRequest request = PrepareAreaRequest(areaKey, payload, true, record, reason);
		if (!request)
		{
			PrintFormat("MOTORPOOL_PADSPAWN event=request_refused area=%1 reason=%2", areaKey, reason, level: LogLevel.WARNING);
			return false;
		}
		VDEP_ESpawnFailure failure;
		if (!m_SpawnService.Enqueue(request, record.m_iRequestHandle, failure))
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=request_rejected area=%1 failure=%2",
				areaKey,
				typename.EnumToString(VDEP_ESpawnFailure, failure),
				level: LogLevel.ERROR
			);
			m_aRecords.RemoveItem(record);
			return false;
		}
		spawnKey = record.m_sPadKey;
		return true;
	}

	// Explicit batches require the complete count before VoroDeploy creates any
	// member. Queued race requests instead commit each available prefix.
	bool TrySpawnAreaBatch(string areaKey, array<ref MP_AreaVehicleRequest> requests,
		out array<ref MP_AreaVehicleResult> results, out string failureReason)
	{
		results = {};
		failureReason = "invalid_area_or_batch";
		if (!requests || requests.IsEmpty() || requests.Count() > 128)
			return false;
		array<ref VDEP_SpawnRequest> submissions = {};
		array<ref MP_PadCrewRecord> records = {};
		foreach (MP_AreaVehicleRequest payload : requests)
		{
			MP_PadCrewRecord record;
			VDEP_SpawnRequest request = PrepareAreaRequest(areaKey, payload, false, record, failureReason);
			if (!request)
				break;
			submissions.Insert(request);
			records.Insert(record);
		}
		bool success = submissions.Count() == requests.Count()
			&& m_SpawnService.TrySpawnPlacementBatchNow(submissions, failureReason);
		foreach (MP_PadCrewRecord record : records)
		{
			if (!success)
			{
				m_aRecords.RemoveItem(record);
				continue;
			}
			MP_AreaVehicleResult result = new MP_AreaVehicleResult();
			result.m_sSpawnKey = record.m_sPadKey;
			result.m_Vehicle = record.m_Vehicle;
			results.Insert(result);
		}
		if (!success)
			PrintFormat("MOTORPOOL_PADSPAWN event=area_batch_finished area=%1 requested=%2 committed=%3 reason=%4", areaKey, requests.Count(), results.Count(), failureReason, level: LogLevel.DEBUG);
		return success;
	}

	protected VDEP_SpawnRequest PrepareAreaRequest(string areaKey, MP_AreaVehicleRequest payload,
		bool notifySpawned, out MP_PadCrewRecord record, out string reason)
	{
		reason = "invalid_area_or_request";
		if (!Replication.IsServer() || !m_bRunning || !payload)
			return null;
		MP_PadCrewRecord source = FindArea(areaKey);
		if (!source || !source.m_PadEntity.IsEnabled())
			return null;
		string team = payload.m_sTeamKey;
		if (team.IsEmpty())
			team = m_sFactionKey;
		reason = "area_access_denied";
		if (!source.m_Binding.Allows(VDEP_ESpawnAffiliation.NAMED_TEAM, team)
			|| (!source.m_Binding.IsEligibleForStandardTiming() && payload.m_eTiming != VDEP_ESpawnTiming.ROUND_START))
			return null;
		array<IEntity> borrowed = {};
		foreach (IEntity occupant : payload.m_aOccupants)
		{
			reason = "occupant_unavailable_or_repeated";
			if (!occupant || occupant.IsDeleted() || !occupant.FindComponent(SCR_CompartmentAccessComponent) || borrowed.Contains(occupant))
				return null;
			foreach (MP_PadCrewRecord pending : m_aRecords)
			{
				if (pending.m_eState == MP_EPadCrewState.REQUESTED && pending.m_aOccupants.Contains(occupant))
					return null;
			}
			borrowed.Insert(occupant);
		}
		record = new MP_PadCrewRecord(areaKey + ":spawn:" + (++m_iSerialCounter).ToString(), source.m_PadEntity);
		record.m_bAreaPlacement = true;
		record.m_PadGroup = source.m_PadGroup;
		record.m_Binding = source.m_Binding;
		record.m_VehicleResource = source.m_VehicleResource;
		if (source.m_aVehicleChoices.Count() > 1)
			record.m_VehicleResource = source.m_aVehicleChoices[Math.RandomInt(0, source.m_aVehicleChoices.Count())];
		record.m_vSlotMins = source.m_vSlotMins;
		record.m_vSlotMaxs = source.m_vSlotMaxs;
		record.m_bWaterPad = source.m_bWaterPad;
		record.m_sTeamKey = team;
		record.m_aOccupants.Copy(payload.m_aOccupants);
		record.m_aOccupantPrefabs.Copy(payload.m_aOccupantPrefabs);
		record.m_rCrewCharacterPrefab = payload.m_rCrewCharacterPrefab;
		record.m_eState = MP_EPadCrewState.REQUESTED;
		MP_PadSpawnContext context = new MP_PadSpawnContext();
		context.m_sPadKey = record.m_sPadKey;
		context.m_iPackedColor = payload.m_iPackedColor;
		context.m_bStartEngine = payload.m_bStartEngine;
		context.m_bNotifySpawned = notifySpawned;
		context.m_aBorrowed.Copy(payload.m_aOccupants);
		context.m_aPrefabs.Copy(payload.m_aOccupantPrefabs);
		context.m_rCrewPrefab = payload.m_rCrewCharacterPrefab;
		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(record.m_sPadKey, record.m_PadGroup.m_sArenaKey, record.m_PadGroup.m_iSessionId, team,
			CreatePadVehicleProfile(source),
			m_ParticipantProvider, m_Materializer, m_Observer);
		request.m_Context = context;
		request.m_PlacementProvider = source.m_PlacementProvider;
		request.m_bAIControlled = payload.m_bAIControlled;
		request.m_eTiming = payload.m_eTiming;
		request.m_sFairnessKey = string.Format("%1:%2:%3:%4", team, areaKey, payload.m_bAIControlled, payload.m_eTiming);
		request.m_iMaximumEligibleQueueTimeOverrideMs = 0;
		m_aRecords.Insert(record);
		reason = "";
		return request;
	}

	// --- Public API ---------------------------------------------------------

	// Submits one exact-pad request. VoroDeploy owns admission and every check
	// from here until it calls back into Materialize. Occupants are existing
	// characters, such as player bodies, seated driver first; occupant prefabs
	// are characters the pad creates in the seats after them, together with the
	// vehicle. Without either the vehicle gets the spawner's own AI crew. The
	// team is the VoroDeploy team the vehicle is for, and the spawner's faction
	// key when it is empty. An optional crew prefab overrides the configured
	// character for this request. Color is opaque ARGB, or zero for the prefab's
	// original appearance; vehicles without a color component ignore it. Engine
	// startup is opt-in and waits for every occupant to be seated.
	bool RequestPadVehicle(string padKey, array<IEntity> occupants = null, string teamKey = "", array<ResourceName> occupantPrefabs = null, ResourceName crewCharacterPrefab = ResourceName.Empty, int packedColor = 0, bool startEngine = false)
	{
		return TryRequestPadVehicle(padKey, occupants, teamKey, occupantPrefabs, crewCharacterPrefab, packedColor, startEngine) == MP_EPadRequestStatus.ACCEPTED;
	}

	VDEP_SpawnActorProfile CreatePadVehicleProfile(MP_PadCrewRecord record)
	{
		VDEP_SpawnActorProfile profile = VDEP_SpawnActorProfile.Create(m_fVehicleRadius, m_fVehicleHeight, 0.25, 0.25, false);
		profile.m_bAirborne = record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE;
		profile.m_bWaterborne = record.m_bWaterPad;
		// A ground pad may sit under a roof or net; the slot's box checks the vehicle's own fit.
		profile.m_bCovered = record.m_PadEntity.IsExactPadSource() && !profile.m_bAirborne && !record.m_bWaterPad;
		return profile;
	}

	// Busy requests can be retried or sent to another pad. Occupancy and
	// reclamation are decided here, without a caller checking IsPadFree first.
	MP_EPadRequestStatus TryRequestPadVehicle(string padKey, array<IEntity> occupants = null, string teamKey = "", array<ResourceName> occupantPrefabs = null, ResourceName crewCharacterPrefab = ResourceName.Empty, int packedColor = 0, bool startEngine = false, VDEP_ESpawnTiming timing = VDEP_ESpawnTiming.STANDARD, bool aiControlled = false)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record || record.m_bAreaPlacement || !m_bRunning || !m_SpawnService)
			return MP_EPadRequestStatus.UNAVAILABLE;
		if (record.m_eState == MP_EPadCrewState.REQUESTED)
			return MP_EPadRequestStatus.BUSY;
		// A terminal verdict is about the pad itself, not about conditions that
		// might pass later. Re-asking cannot change the answer, so the pad is left
		// out of service until the authoring is corrected and the world reloaded.
		if (record.m_bTerminallyInvalid || !IsPadAvailable(record)
			|| (timing == VDEP_ESpawnTiming.STANDARD && !record.m_Binding.IsEligibleForStandardTiming()))
			return MP_EPadRequestStatus.UNAVAILABLE;

		string team = teamKey;
		if (team.IsEmpty())
			team = m_sFactionKey;

		// VoroDeploy reports a team the pad does not admit as a fault in the pad,
		// which would take it out of service, so such a request stops here.
		if (!record.m_Binding.Allows(VDEP_ESpawnAffiliation.NAMED_TEAM, team))
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=request_refused pad=%1 team=%2 reason=team_not_admitted",
				padKey,
				team,
				level: LogLevel.WARNING
			);
			return MP_EPadRequestStatus.UNAVAILABLE;
		}

		if (record.m_eState == MP_EPadCrewState.ACTIVE)
		{
			// Recheck departure now: the periodic pad check may not have run yet.
			if (!record.m_Vehicle || record.m_Vehicle.IsDeleted() || !IsVehicleOnPad(record))
				ClearPadSet(record, false);
			else
			{
				// Respawning stock is reclaimed only by its wreck/abandonment policy.
				if (record.m_Respawn)
					return MP_EPadRequestStatus.BUSY;
				MP_VehicleActivity activity = ObserveActivity(record.m_Vehicle, record.m_bWaterPad);
				if (!activity.IsInactive(m_iInactivitySeconds))
					return MP_EPadRequestStatus.BUSY;
				ClearPadSet(record, true, true);
			}
		}

		if (record.m_Respawn || record.m_aVehicleChoices.Count() > 1)
			record.m_VehicleResource = record.m_aVehicleChoices[Math.RandomInt(0, record.m_aVehicleChoices.Count())];

		MP_PadSpawnContext context = new MP_PadSpawnContext();
		context.m_sPadKey = padKey;
		context.m_iPackedColor = packedColor;
		context.m_bStartEngine = startEngine;

		VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
			string.Format("motorpool-pad:%1", padKey),
			record.m_PadGroup.m_sArenaKey,
			record.m_PadGroup.m_iSessionId,
			team,
			CreatePadVehicleProfile(record),
			m_ParticipantProvider,
			m_Materializer,
			m_Observer
		);
		ConfigureExactPadRequest(request, record);
		request.m_eTiming = timing;
		request.m_bAIControlled = aiControlled;
		// One vehicle per pad is its own destination; batching pad vehicles with
		// player bodies would be a materially different materialization intent.
		request.m_bAllowBatching = false;
		request.m_sBatchCompatibilityKey = "motorpool-vehicle";
		request.m_AllySeparation = VDEP_AllySeparationPolicy.Create(
			m_fVehicleRadius * 2,
			m_fVehicleRadius * 2
		);
		request.m_Context = context;

		int requestHandle;
		VDEP_ESpawnFailure failure;
		if (!m_SpawnService.Enqueue(request, requestHandle, failure))
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=request_rejected pad=%1 failure=%2",
				padKey,
				typename.EnumToString(VDEP_ESpawnFailure, failure),
				level: LogLevel.ERROR
			);
			return MP_EPadRequestStatus.UNAVAILABLE;
		}

		record.m_iRequestHandle = requestHandle;
		record.m_eState = MP_EPadCrewState.REQUESTED;
		record.m_sTeamKey = team;
		record.m_rCrewCharacterPrefab = crewCharacterPrefab;
		record.m_iDeferrals = 0;
		record.m_iHoldPasses = 0;
		record.m_aOccupants.Clear();
		if (occupants)
		{
			foreach (IEntity occupant : occupants)
				record.m_aOccupants.Insert(occupant);
		}
		record.m_aOccupantPrefabs.Clear();
		if (occupantPrefabs)
		{
			foreach (ResourceName prefab : occupantPrefabs)
				record.m_aOccupantPrefabs.Insert(prefab);
		}
		return MP_EPadRequestStatus.ACCEPTED;
	}

	protected void ConfigureExactPadRequest(VDEP_SpawnRequest request, MP_PadCrewRecord record)
	{
		request.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
		request.m_sRequiredPadKey = record.m_sPadKey;
		request.m_bPlayerSpawnRequest = false;
	}

	// Removes a set and releases its VoroDeploy anchor, leaving the pad idle and
	// eligible for another request.
	void ReleasePadSet(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return;
		if (record.m_eState == MP_EPadCrewState.REQUESTED && m_SpawnService)
			m_SpawnService.CancelRequest(record.m_iRequestHandle);
		ClearPadSet(record, true);
	}

	// Starts a round: requests still queued from the last round are cancelled,
	// and every vehicle a pad still holds is removed with its crew. Vehicles that
	// have left their pads belong to the game mode and are not touched.
	bool StartRound(IEntity padRoot = null, ResourceName vehicleOverride = ResourceName.Empty, MP_ESpawnCamera spawnCamera = MP_ESpawnCamera.USE_PAD_SETTING)
	{
		if (padRoot)
		{
			if (!vehicleOverride.IsEmpty())
			{
				string arenaKey = GetServableArenaKey(padRoot);
				if (arenaKey.IsEmpty() || !ServeNewRoot(padRoot, arenaKey, false, vehicleOverride))
					return false;
				m_aGroups[0].m_eSpawnCamera = spawnCamera;
				return true;
			}
			if (!SelectPadRoot(padRoot)) return false;
		}
		if (!m_bRunning || m_aGroups.IsEmpty() || !m_SpawnService)
			return false;

		foreach (MP_PadCrewRecord record : m_aRecords)
			ClearPadForRound(record);
		PruneAreaRecords();
		m_aActivity.Clear();
		SetVehiclesHeld(false);

		foreach (MP_PadGroup group : m_aGroups)
		{
			m_SpawnService.CloseSession(group.m_sArenaKey, group.m_iSessionId);
			group.m_eSpawnCamera = spawnCamera;
			VDEP_ESpawnFailure sessionFailure;
			if (OpenNextSession(group, sessionFailure))
				continue;
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=round_failed reason=session_open arena=%1 failure=%2",
				group.m_sArenaKey,
				typename.EnumToString(VDEP_ESpawnFailure, sessionFailure),
				level: LogLevel.ERROR
			);
			// A served group always has an open session.
			StopPads();
			return false;
		}

		return true;
	}

	// Removes every group, as RemovePadRoot removes one.
	void StopPads()
	{
		GetGame().GetCallqueue().Remove(InitializeWhenReady);
		while (!m_aGroups.IsEmpty())
			RemoveGroup(m_aGroups[m_aGroups.Count() - 1]);
	}

	// Every vehicle a pad creates is passed here once its AI crew is created or its
	// occupants have been asked in, before its engine is started, so the game
	// mode can take ownership of it. A mode that deletes the vehicle instead
	// leaves that request with nothing created.
	MP_PadVehicleSpawnedInvoker GetOnPadVehicleSpawned()
	{
		if (!m_OnPadVehicleSpawned)
			m_OnPadVehicleSpawned = new MP_PadVehicleSpawnedInvoker();

		return m_OnPadVehicleSpawned;
	}

	MP_PadCrewRecord GetFixedPadAt(int index)
	{
		return m_aRecords[index];
	}

	int GetPadCount()
	{
		return m_iFixedPadCount;
	}

	string GetPadKeyAt(int index)
	{
		if (index < 0 || index >= m_iFixedPadCount)
			return "";
		return m_aRecords[index].m_sPadKey;
	}

	bool IsPadSetActive(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		return record && record.m_eState == MP_EPadCrewState.ACTIVE;
	}

	bool HasPadPreparationFailed(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		return record && record.m_bPreparationFailed;
	}

	bool IsPadReady(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		return record && record.m_eState == MP_EPadCrewState.ACTIVE && record.m_Vehicle
			&& AreSeatsVerified(record) && (!record.m_bStartEngine
				|| (IsEngineOn(record.m_Vehicle) && AreRotorsAtSpeed(record.m_Vehicle)));
	}

	// Consumers can stage a complete field, then release it together. Every vehicle
	// delivered while held stays where it spawned and its crew can neither drive nor
	// leave it (MP_VehicleHold); an air spawn waits to launch.
	void SetVehiclesHeld(bool held)
	{
		if (m_bVehiclesHeld == held) return;
		m_bVehiclesHeld = held;
		if (held) return;
		m_aHeldVehicles.Clear();
		Replication.BumpMe();
		foreach (MP_PadCrewRecord record : m_aRecords)
		{
			if (record.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE || !IsPadReady(record.m_sPadKey))
				continue;
			MP_AirplaneSpawnComponent airplane = MP_AirplaneSpawnComponent.Cast(record.m_Vehicle.FindComponent(MP_AirplaneSpawnComponent));
			if (airplane) airplane.ReleaseSpawn();
		}
	}

	// Null unless vehicles are held.
	static array<RplId> GetHeldVehicles()
	{
		if (!s_Holder || s_Holder.m_aHeldVehicles.IsEmpty()) return null;
		return s_Holder.m_aHeldVehicles;
	}

	protected void HoldVehicle(IEntity vehicle)
	{
		RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
		if (!replication) return;
		m_aHeldVehicles.Insert(replication.Id());
		Replication.BumpMe();
	}

	// A free pad is in service, holds no vehicle and serves no request, so a
	// request there removes nothing.
	bool IsPadFree(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		return record && record.m_eState == MP_EPadCrewState.IDLE
			&& !record.m_bTerminallyInvalid;
	}

	// Rises by one every time a pad is served, so a caller can tell a replacement
	// set apart from the one it was watching.
	int GetPadSerial(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return 0;
		return record.m_iSerial;
	}

	IEntity GetPadVehicle(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return null;
		return record.m_Vehicle;
	}

	IEntity GetPadEntity(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return null;
		return record.m_PadEntity;
	}

	vector GetPadPosition(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return vector.Zero;
		return record.m_Binding.GetCurrentPosition();
	}

	SCR_AIGroup GetPadGroup(string padKey)
	{
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return null;
		return record.m_Group;
	}

	int GetPadCrew(string padKey, notnull array<IEntity> outCrew)
	{
		outCrew.Clear();
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return 0;

		foreach (IEntity member : record.m_aCrew)
		{
			if (member && !member.IsDeleted())
				outCrew.Insert(member);
		}
		return outCrew.Count();
	}

	// The characters seated for the request, driver first, including those the
	// pad created.
	int GetPadOccupants(string padKey, notnull array<IEntity> outOccupants)
	{
		outOccupants.Clear();
		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record)
			return 0;

		foreach (IEntity occupant : record.m_aOccupants)
		{
			if (occupant && !occupant.IsDeleted())
				outOccupants.Insert(occupant);
		}
		return outOccupants.Count();
	}

	// Seats the spawner's crew character as the driver of a vehicle that has left
	// its pad, with a group of its own, then releases the parking brake and
	// starts the engine. Null while the driver's seat is taken.
	IEntity SeatDriver(IEntity vehicle, out SCR_AIGroup group, ResourceName characterPrefab = ResourceName.Empty)
	{
		group = null;
		Faction faction;
		FactionManager factionManager = GetGame().GetFactionManager();
		if (factionManager)
			faction = factionManager.GetFactionByKey(m_sFactionKey);
		SCR_BaseCompartmentManagerComponent compartments;
		if (vehicle)
			compartments = SCR_BaseCompartmentManagerComponent.Cast(vehicle.FindComponent(SCR_BaseCompartmentManagerComponent));
		if (!faction || !compartments)
			return null;
		BaseCompartmentSlot slot = compartments.GetFirstFreeCompartmentOfType(ECompartmentType.PILOT);
		if (!slot)
			return null;

		AIGroup crewGroup;
		if (characterPrefab.IsEmpty())
			characterPrefab = m_rCharacterPrefab;
		IEntity driver = slot.SpawnCharacterInCompartment(characterPrefab, crewGroup, m_rGroupPrefab);
		group = SCR_AIGroup.Cast(crewGroup);
		if (!driver || !group)
			return driver;
		SCR_CharacterFactionAffiliationComponent affiliation = SCR_CharacterFactionAffiliationComponent.Cast(
			driver.FindComponent(SCR_CharacterFactionAffiliationComponent));
		if (affiliation)
			affiliation.SetAffiliatedFaction(faction);
		group.SetDeleteWhenEmpty(false);
		group.InitFactionKey(m_sFactionKey);
		if (group.GetFaction() != faction)
			group.SetFaction(faction);

		// The base game parks a vehicle whose player driver disconnects.
		CarControllerComponent car = CarControllerComponent.Cast(vehicle.FindComponent(CarControllerComponent));
		if (car)
			car.SetPersistentHandBrake(false);
		RequestEngineStart(vehicle, true);
		return driver;
	}

	// --- Pad lifecycle ------------------------------------------------------

	// Departed vehicles stay with the mode. Dead and empty vehicles still on
	// their pads expire without another request; occupied AFK sets need a request.
	protected void CheckPads()
	{
		if (!m_bRunning)
			return;

		m_iActivityCheck++;
		foreach (MP_PadCrewRecord record : m_aRecords)
		{
			if (!IsPadAvailable(record))
			{
				if (record.m_eState == MP_EPadCrewState.REQUESTED)
					m_SpawnService.CancelRequest(record.m_iRequestHandle);
				ClearPadSet(record, false);
				continue;
			}
			if (record.m_Respawn)
			{
				CheckRespawningPad(record);
				continue;
			}
			if (record.m_eState == MP_EPadCrewState.REQUESTED)
			{
				if (record.m_HeldRequest && m_iActivityCheck < record.m_iHoldUntilPass)
				{
					// Keeps the blocker's inactivity measured between looks.
					if (record.m_Blocker && !record.m_Blocker.IsDeleted())
						ObserveActivity(record.m_Blocker, record.m_bWaterPad, record.m_Surface);
					continue;
				}
				if (!record.m_bAreaPlacement)
					record.m_Blocker = RemoveBlockingVehicle(record);
				if (record.m_HeldRequest)
					ResubmitHeldRequest(record);
				continue;
			}
			if (record.m_eState != MP_EPadCrewState.ACTIVE)
				continue;

			string reason;
			if (!record.m_Vehicle || record.m_Vehicle.IsDeleted())
				reason = "deleted";
			else if (!IsVehicleOnPad(record))
				reason = "departed";
			else
			{
				MP_VehicleActivity activity = ObserveActivity(record.m_Vehicle, record.m_bWaterPad);
				if (!activity.IsAbandoned(m_iInactivitySeconds))
					continue;
				reason = "inactive";
			}

			ClearPadSet(record, reason == "inactive", true);
		}
		PruneAreaRecords();
		for (int index = m_aActivity.Count() - 1; index >= 0; index--)
		{
			if (m_aActivity[index].m_iLastCheck != m_iActivityCheck)
				m_aActivity.Remove(index);
		}
	}

	protected string GetRespawnTeamKey(MP_PadCrewRecord record)
	{
		VDEP_SpawnPadBinding binding = record.m_Binding;
		if (!binding.m_bAllowAllNamedTeams && binding.m_aAllowedTeamKeys
			&& binding.m_aAllowedTeamKeys.Count() == 1)
			return binding.m_aAllowedTeamKeys[0];
		return m_sFactionKey;
	}

	protected void CheckRespawningPad(MP_PadCrewRecord record)
	{
		if (record.m_bTerminallyInvalid)
			return;
		RemoveBlockingVehicle(record);
		bool present = record.m_Vehicle && !record.m_Vehicle.IsDeleted();
		if (!present && record.m_eState == MP_EPadCrewState.ACTIVE)
			ClearPadSet(record, false);
		bool onPad = present && IsVehicleOnPad(record);
		bool blocked = onPad;
		if (!blocked)
		{
			vector transform[4];
			GetPadTransform(record, transform);
			blocked = IsRespawnSlotOccupied(record, transform);
		}
		if (record.m_eState == MP_EPadCrewState.REQUESTED)
		{
			// Wait outside VoroDeploy's bounded materializer retry window.
			bool delayRequired = record.m_Respawn.NeedsEmptyDelay(blocked);
			if (blocked || delayRequired)
				m_SpawnService.CancelRequest(record.m_iRequestHandle);
			return;
		}
		MP_VehicleActivity activity;
		if (present)
		{
			activity = ObserveActivity(record.m_Vehicle, record.m_bWaterPad);
			if (!onPad)
				activity.MarkUsed();
		}
		string reason = record.m_Respawn.GetReplacementReason(activity, blocked, present && FindWreck(record.m_Vehicle));
		if (reason.IsEmpty())
			return;
		bool removeVehicle = reason == "wrecked" || reason == "abandoned";
		ClearPadSet(record, removeVehicle, true);
		if (removeVehicle)
		{
			record.m_Respawn.OnCleared();
			return;
		}
		record.m_Respawn.OnRequested(reason);
		TryRequestPadVehicle(record.m_sPadKey, teamKey: GetRespawnTeamKey(record));
	}

	// The pad's own replacement policy governs these vehicles until handover.
	bool IsRespawnVehicle(IEntity vehicle)
	{
		foreach (MP_PadCrewRecord record : m_aRecords)
		{
			if (record.m_Respawn && record.m_Vehicle == vehicle)
				return true;
		}
		return false;
	}

	// Any part of the vehicle left in the box keeps the pad, so the next vehicle
	// is never created into the tail of the last one. The origin test holds the
	// pad even if the trace cannot see the vehicle.
	protected bool IsVehicleOnPad(MP_PadCrewRecord record)
	{
		if (record.m_Surface && record.m_Surface.IsAvailable())
		{
			vector carrier[4];
			record.m_Surface.m_Vehicle.GetWorldTransform(carrier);
			Math3D.MatrixMultiply4(carrier, record.m_vSurfaceLocalSpawn, record.m_vSpawnTransform);
		}
		if (record.m_bWaterPad)
			return HasWaterPadOverlap(record);
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return true;

		vector offset = record.m_Vehicle.GetOrigin() - record.m_vSpawnTransform[3];
		bool originInBox = true;
		for (int axis = 0; axis < 3; axis++)
		{
			float local = vector.Dot(offset, record.m_vSpawnTransform[axis]);
			float lowest = record.m_vSlotMins[axis];
			if (axis == 1)
				lowest -= PAD_SETTLE_TOLERANCE_M;
			if (local < lowest || local > record.m_vSlotMaxs[axis])
				originInBox = false;
		}
		// A launched plane leaves at flying speed, so its origin leaving the slot is
		// departure. A field released together would otherwise trace every pad at once.
		if (originInBox || record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE)
			return originInBox;

		TraceOBB trace = CreateClearanceTrace(record, record.m_vSpawnTransform);
		// The filter passes this vehicle alone, so its collision shapes are enough.
		// Under the projectile preset the same test took 20 ms a pad.
		trace.TargetLayers = EPhysicsLayerDefs.VehicleSimple | EPhysicsLayerDefs.VehicleComplex;
		m_DepartureSubject = record.m_Vehicle;
		world.TracePosition(trace, DepartureTraceCallback);
		m_DepartureSubject = null;
		return trace.TraceEnt != null;
	}

	// Waves change height and attitude without departing the berth.
	protected bool HasWaterPadOverlap(MP_PadCrewRecord record)
	{
		vector mins;
		vector maxs;
		record.m_Vehicle.GetBounds(mins, maxs);
		vector vehicleTransform[4];
		record.m_Vehicle.GetWorldTransform(vehicleTransform);
		vector vehicleCentre = ((mins + maxs) * 0.5).Multiply4(vehicleTransform);
		vector halfExtents = (maxs - mins) * 0.5;
		vector padCentre = ((record.m_vSlotMins + record.m_vSlotMaxs) * 0.5).Multiply4(record.m_vSpawnTransform);
		vector padHalfExtents = (record.m_vSlotMaxs - record.m_vSlotMins) * 0.5;
		vector offset = vehicleCentre - padCentre;
		// Test the pad axes and normals to all three projected vehicle edges.
		// Pitch and roll can make the projected box a hexagon rather than a rectangle.
		for (int axis = 0; axis < 5; axis++)
		{
			vector projectionAxis;
			if (axis < 2)
				projectionAxis = record.m_vSpawnTransform[axis * 2];
			else
			{
				vector edge = vehicleTransform[axis - 2];
				projectionAxis = Vector(-edge[2], 0, edge[0]);
			}
			projectionAxis[1] = 0;
			if (projectionAxis.LengthSq() < 0.000001)
				continue;
			float vehicleRadius = 0;
			for (int dimension = 0; dimension < 3; dimension++)
				vehicleRadius += halfExtents[dimension] * Math.AbsFloat(vector.Dot(vehicleTransform[dimension], projectionAxis));
			float padRadius = padHalfExtents[0] * Math.AbsFloat(vector.Dot(record.m_vSpawnTransform[0], projectionAxis))
				+ padHalfExtents[2] * Math.AbsFloat(vector.Dot(record.m_vSpawnTransform[2], projectionAxis));
			if (Math.AbsFloat(vector.Dot(offset, projectionAxis)) > vehicleRadius + padRadius)
				return false;
		}
		return true;
	}

	protected bool DepartureTraceCallback(IEntity ent)
	{
		return ent && m_DepartureSubject
			&& (ent == m_DepartureSubject || ent.GetRootParent() == m_DepartureSubject);
	}

	// Ordinary requests reclaim inactive blockers; respawning pads only clear
	// unoccupied wrecks. Characters on foot never qualify for this cleanup.
	// Returns the vehicle left blocking the pad, if any.
	protected IEntity RemoveBlockingVehicle(MP_PadCrewRecord record)
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world || !record.m_PadEntity)
			return null;

		vector transform[4];
		GetPadTransform(record, transform);
		TraceOBB trace = CreateClearanceTrace(record, transform);
		if (record.m_Surface) m_TraceCarrier = record.m_Surface.m_Vehicle;
		if (record.m_Respawn)
			world.TracePosition(trace, WreckCleanupTraceCallback);
		else if (record.m_bWaterPad)
			world.TracePosition(trace, WaterCleanupTraceCallback);
		else
			world.TracePosition(trace, CleanupTraceCallback);
		m_TraceCarrier = null;

		Vehicle vehicle = FindVehicle(trace.TraceEnt);
		if (!vehicle)
			return null;
		MP_VehicleActivity activity = ObserveActivity(vehicle, record.m_bWaterPad, record.m_Surface);
		if (record.m_Respawn)
		{
			if (!activity.CanRemoveWreck(record.m_Respawn.GetWreckSeconds()))
				return vehicle;
			record.m_Respawn.OnCleared();
		}
		else if (!activity.IsInactive(m_iInactivitySeconds))
			return vehicle;

		if (record.m_Respawn && record.m_Vehicle == vehicle)
			ClearPadSet(record, true, true);
		else
			SCR_EntityHelper.DeleteEntityAndChildren(vehicle);
		return null;
	}

	// Something left in the slot can stay longer than VoroDeploy's materializer
	// retry window, which would fail the request and take the pad out of
	// service. The pad holds the request instead and looks again after one pad
	// check, then twice as long each time the slot is still blocked. Areas keep
	// VoroDeploy's retries, and respawning pads cancel theirs while blocked.
	protected VDEP_ESpawnMaterializeOutcome HoldBlockedRequest(MP_PadCrewRecord record, VDEP_SpawnRequest request, IEntity blocker)
	{
		if (record.m_bAreaPlacement)
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		if (record.m_iDeferrals == 0)
			PrintFormat("MOTORPOOL_PADSPAWN event=fit_blocked pad=%1 blocker=%2", record.m_sPadKey, blocker, level: LogLevel.DEBUG);
		if (record.m_Respawn)
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		record.m_HeldRequest = request;
		record.m_iDeferrals++;
		record.m_iHoldPasses = Math.ClampInt(record.m_iHoldPasses * 2, 1, BLOCKED_CHECK_MAX_PASSES);
		record.m_iHoldUntilPass = m_iActivityCheck + record.m_iHoldPasses;
		return VDEP_ESpawnMaterializeOutcome.CANCELLED;
	}

	protected void ResubmitHeldRequest(MP_PadCrewRecord record)
	{
		VDEP_SpawnRequest request = record.m_HeldRequest;
		record.m_HeldRequest = null;
		VDEP_ESpawnFailure failure;
		if (m_SpawnService.Enqueue(request, record.m_iRequestHandle, failure))
			return;
		PrintFormat(
			"MOTORPOOL_PADSPAWN event=request_rejected pad=%1 failure=%2",
			record.m_sPadKey,
			typename.EnumToString(VDEP_ESpawnFailure, failure),
			level: LogLevel.ERROR
		);
		record.m_eState = MP_EPadCrewState.IDLE;
	}

	protected void GetPadTransform(MP_PadCrewRecord record, out vector transform[4])
	{
		record.m_PadEntity.GetWorldTransform(transform);
		transform[3] = record.m_Binding.GetCurrentPosition();
		if (record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.GROUND && (!record.m_Surface || record.m_bWaterPad))
			BuildGroundTransform(transform[3], transform[2], transform);
		vector waterPosition;
		if (record.m_bWaterPad && VDEP_GroundValidator.TryGetWaterPosition(record.m_PadEntity.GetWorld(), transform[3], waterPosition))
			transform[3] = waterPosition;
	}

	protected bool CleanupTraceCallback(IEntity ent)
	{
		Vehicle vehicle = FindVehicle(ent);
		return vehicle && vehicle != m_TraceCarrier && !vehicle.IsLoaded() && !vehicle.IsDeleted();
	}

	protected bool WaterCleanupTraceCallback(IEntity ent)
	{
		Vehicle vehicle = FindVehicle(ent);
		return vehicle && vehicle != m_TraceCarrier && !vehicle.IsDeleted();
	}

	protected bool WreckCleanupTraceCallback(IEntity ent)
	{
		Vehicle vehicle = FindWreck(ent);
		return vehicle && vehicle != m_TraceCarrier && !vehicle.IsDeleted();
	}

	protected MP_VehicleActivity FindActivity(IEntity vehicle)
	{
		foreach (MP_VehicleActivity activity : m_aActivity)
		{
			if (activity.m_Vehicle == vehicle)
				return activity;
		}
		return null;
	}

	protected MP_VehicleActivity ObserveActivity(IEntity vehicle, bool waterPad = false, VDEP_SpawnSurface surface = null)
	{
		array<IEntity> occupants = {};
		CollectLivingOccupants(vehicle, occupants);
		MP_VehicleActivity activity = FindActivity(vehicle);
		if (!activity)
		{
			activity = new MP_VehicleActivity();
			activity.Initialize(vehicle);
			m_aActivity.Insert(activity);
		}
		activity.m_iLastCheck = m_iActivityCheck;
		IEntity motionFrame;
		if (surface && surface.IsAvailable()) motionFrame = surface.m_Vehicle;
		foreach (MP_PadCrewRecord record : m_aRecords)
		{
			if (record.m_Vehicle == vehicle && record.m_Surface && record.m_Surface.IsAvailable())
			{
				motionFrame = record.m_Surface.m_Vehicle;
				break;
			}
		}
		activity.SetMotionFrame(motionFrame);
		activity.Observe(occupants, m_fActivityMovementMeters, waterPad);
		// A held vehicle cannot move, so its inactivity starts at release.
		if (m_bVehiclesHeld) activity.m_fLastActiveMs = GetGame().GetWorld().GetWorldTime();
		return activity;
	}

	protected void CheckVehicleCleanup()
	{
		if (m_bRunning)
			m_VehicleCleanup.Check(this, m_iMaxAbandonedVehicles, m_fMinimumCleanupSeconds, m_fActivityMovementMeters);
	}

	void CollectLivingOccupants(IEntity vehicle, array<IEntity> occupants)
	{
		MP_VehicleCrew.CollectLivingOccupants(vehicle, occupants);
		// Newly created bodies need a few frames to settle into their seats. Once
		// the pad gives up on seating them, only bodies in the seats count.
		foreach (MP_PadCrewRecord pending : m_aRecords)
		{
			if (pending.m_Vehicle != vehicle || pending.m_bSeatingComplete || pending.m_bPreparationFailed)
				continue;
			foreach (IEntity occupant : GetSeatingOccupants(pending))
			{
				if (IsLivingCharacter(occupant) && !occupants.Contains(occupant))
					occupants.Insert(occupant);
			}
		}
	}

	protected bool IsLivingCharacter(IEntity occupant)
	{
		if (!occupant || occupant.IsDeleted())
			return false;
		CharacterControllerComponent controller = CharacterControllerComponent.Cast(occupant.FindComponent(CharacterControllerComponent));
		return !controller || !controller.IsDead();
	}

	// Respawn tracking retains departed vehicles until replacement, beyond pad ownership.
	protected void ClearPadForRound(MP_PadCrewRecord record)
	{
		bool departed = record.m_Respawn && record.m_Vehicle && !record.m_Vehicle.IsDeleted() && !IsVehicleOnPad(record);
		ClearPadSet(record, !departed);
	}

	// Empties a pad record so the pad can serve again. With deleteSet the crew,
	// group and vehicle are deleted, and with the vehicle anyone still seated in
	// it; without it they stay in the world and only stop belonging to the pad.
	protected void ClearPadSet(MP_PadCrewRecord record, bool deleteSet, bool preserveUnseatedCrew = false)
	{
		ReleaseCrewBoarding(record);
		if (m_SpawnService && record.m_iRequestHandle > 0 && record.m_Vehicle)
			m_SpawnService.ReleaseCommittedAnchor(record.m_iRequestHandle, record.m_Vehicle);
		record.m_iRequestHandle = 0;
		record.m_HeldRequest = null;

		if (deleteSet)
		{
			bool keepGroup;
			array<IEntity> ownedCharacters = {};
			ownedCharacters.Copy(record.m_aCrew);
			ownedCharacters.InsertAll(record.m_aCreatedOccupants);
			foreach (IEntity member : ownedCharacters)
			{
				if (preserveUnseatedCrew && IsLivingCharacter(member))
				{
					SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(member.FindComponent(SCR_CompartmentAccessComponent));
					if (!access || access.GetVehicle() != record.m_Vehicle)
					{
						keepGroup = true;
						continue;
					}
				}
				if (member && !member.IsDeleted())
					SCR_EntityHelper.DeleteEntityAndChildren(member);
			}

			if (!keepGroup && record.m_Group && !record.m_Group.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(record.m_Group);

			if (record.m_Vehicle && !record.m_Vehicle.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(record.m_Vehicle);
		}

		record.m_aCrew.Clear();
		record.m_aCreatedOccupants.Clear();
		record.m_aOccupants.Clear();
		record.m_aSeats.Clear();
		record.m_aOccupantPrefabs.Clear();
		record.m_Group = null;
		record.m_rCrewCharacterPrefab = ResourceName.Empty;
		record.m_Vehicle = null;
		record.m_bSeatingComplete = false;
		record.m_bPreparationFailed = false;
		record.m_bStartEngine = false;
		record.m_eState = MP_EPadCrewState.IDLE;
	}

	// --- VoroDeploy callbacks -----------------------------------------------

	// VoroDeploy asks who is already present so it can keep the new vehicle clear
	// of them. Every live MotorPool set is reported as an occupant.
	VDEP_ESpawnParticipantOutcome CollectParticipants(
		VDEP_SpawnRequest request,
		VDEP_PlayArea effectiveArea,
		out VDEP_SpawnParticipantSnapshot snapshot)
	{
		snapshot = new VDEP_SpawnParticipantSnapshot();
		if (!m_bRunning)
			return VDEP_ESpawnParticipantOutcome.CANCELLED;
		MP_PadSpawnContext context = MP_PadSpawnContext.Cast(request.m_Context);
		if (request.UsesExactPadConstraint() && context && !IsPadAvailable(FindRecord(context.m_sPadKey)))
			return VDEP_ESpawnParticipantOutcome.CANCELLED;

		foreach (MP_PadCrewRecord record : m_aRecords)
		{
			if (record.m_eState != MP_EPadCrewState.ACTIVE)
				continue;
			if (!record.m_Vehicle || record.m_Vehicle.IsDeleted())
				continue;

			snapshot.m_aOccupants.Insert(new VDEP_SpawnParticipant(
				record.m_Vehicle,
				record.m_Vehicle.GetOrigin(),
				m_fVehicleRadius,
				0.25,
				record.m_sTeamKey
			));
		}

		return VDEP_ESpawnParticipantOutcome.READY;
	}

	void OnRequestStateChanged(
		int requestHandle,
		VDEP_SpawnRequest request,
		VDEP_ESpawnRequestState state,
		VDEP_SpawnResult result)
	{
		if (!m_bRunning || state == VDEP_ESpawnRequestState.QUEUED)
		{
			return;
		}

		MP_PadCrewRecord record;
		if (request)
		{
			MP_PadSpawnContext context = MP_PadSpawnContext.Cast(request.m_Context);
			if (context)
				record = FindRecord(context.m_sPadKey);
		}
		if (!record || record.m_eState != MP_EPadCrewState.REQUESTED)
			return;
		// VoroDeploy has let go of a request the pad now holds.
		if (record.m_HeldRequest)
		{
			record.m_iRequestHandle = 0;
			return;
		}

		if (state == VDEP_ESpawnRequestState.COMMITTED)
		{
			if (record.m_bAreaPlacement)
			{
				MP_PadSpawnContext context = MP_PadSpawnContext.Cast(request.m_Context);
				record.m_iRequestHandle = requestHandle;
				MoveOccupants(record);
				record.m_eState = MP_EPadCrewState.ACTIVE;
				CompleteSeating(record);
				ObserveActivity(record.m_Vehicle, record.m_bWaterPad);
				if (context.m_bNotifySpawned && m_OnPadVehicleSpawned)
					m_OnPadVehicleSpawned.Invoke(record.m_sPadKey, record.m_Vehicle);
				if (!record.m_Vehicle || record.m_Vehicle.IsDeleted())
				{
					ReleasePadSet(record.m_sPadKey);
					return;
				}
				bool gridStart = m_bVehiclesHeld && !record.m_bWaterPad && request.m_eTiming == VDEP_ESpawnTiming.ROUND_START;
				if (record.m_bStartEngine && record.m_bSeatingComplete)
					RequestEngineStart(record.m_Vehicle, gridStart);
				GetGame().GetCallqueue().CallLater(ConfirmSpawn, ENGINE_RETRY_MS, false, record.m_sPadKey, record.m_iSerial, 1, gridStart);
			}
			return;
		}

		// Synchronous batches report one aggregate result to their caller.
		bool reportRequest = !record.m_bAreaPlacement || MP_PadSpawnContext.Cast(request.m_Context).m_bNotifySpawned;

		VDEP_ESpawnFailure failure = VDEP_ESpawnFailure.NONE;
		VDEP_ESpawnFailureDisposition disposition = VDEP_ESpawnFailureDisposition.NONE;
		if (result)
		{
			failure = result.m_eFailure;
			disposition = result.GetFailureDisposition();
		}

		LogLevel level = LogLevel.WARNING;
		if (disposition == VDEP_ESpawnFailureDisposition.TERMINAL)
			level = LogLevel.ERROR;
		else if (state == VDEP_ESpawnRequestState.CANCELLED || disposition == VDEP_ESpawnFailureDisposition.CANCELLED
			|| failure == VDEP_ESpawnFailure.NONE || failure == VDEP_ESpawnFailure.CAPACITY_EXHAUSTED
			|| failure == VDEP_ESpawnFailure.NO_VALID_POSITION || failure == VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED)
			level = LogLevel.DEBUG;

		// A deferred request carries its placement verdict before its next attempt.
		if (state == VDEP_ESpawnRequestState.DEFERRED)
		{
			record.m_iDeferrals++;
			record.m_eLastDeferral = failure;
			if (reportRequest && result && record.m_iDeferrals <= 2)
			{
				PrintFormat(
					"MOTORPOOL_PADSPAWN event=request_deferred pad=%1 failure=%2 detail=%3",
					record.m_sPadKey,
					typename.EnumToString(VDEP_ESpawnFailure, failure),
					result.m_sDetail,
					level: level
				);
			}
			return;
		}

		// VoroDeploy is done with this request and nothing was created, so the pad
		// goes back to idle and may be requested again.
		bool terminal = disposition == VDEP_ESpawnFailureDisposition.TERMINAL;
		if (terminal)
			record.m_bTerminallyInvalid = true;

		if (reportRequest)
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=request_ended pad=%1 state=%2 failure=%3 disposition=%4 retrying=%5",
				record.m_sPadKey,
				typename.EnumToString(VDEP_ESpawnRequestState, state),
				typename.EnumToString(VDEP_ESpawnFailure, failure),
				typename.EnumToString(VDEP_ESpawnFailureDisposition, disposition),
				!terminal && state != VDEP_ESpawnRequestState.CANCELLED,
				level: level
			);
		}
		record.m_eState = MP_EPadCrewState.IDLE;
		record.m_iRequestHandle = 0;
	}

	bool RollbackAreaVehicle(VDEP_SpawnRequest request)
	{
		MP_PadSpawnContext context = MP_PadSpawnContext.Cast(request.m_Context);
		MP_PadCrewRecord record = FindRecord(context.m_sPadKey);
		if (!record)
			return false;
		ClearPadSet(record, true);
		record.m_aOccupants.Copy(context.m_aBorrowed);
		record.m_aOccupantPrefabs.Copy(context.m_aPrefabs);
		record.m_rCrewCharacterPrefab = context.m_rCrewPrefab;
		record.m_iRequestHandle = request.m_iRequestId;
		record.m_eState = MP_EPadCrewState.REQUESTED;
		return true;
	}

	// --- Materialization ----------------------------------------------------
	protected bool IsPadAvailable(MP_PadCrewRecord record)
	{
		return record && record.m_PadEntity && !record.m_PadEntity.IsDeleted()
			&& record.m_PadEntity.IsEnabled() && (!record.m_Surface || record.m_Surface.IsAvailable());
	}

	// Moving-surface integrations settle the instantiated vehicle before seating.
	protected bool PlaceVehicleOnSurface(IEntity vehicle, VDEP_SpawnSurface surface, out vector transform[4])
	{
		return true;
	}

	protected void BuildSpawnTransform(MP_PadCrewRecord record, VDEP_SpawnResult result, out vector transform[4])
	{
		if (record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE)
			record.m_PadEntity.GetWorldTransform(transform);
		else if (result.m_Surface && !record.m_bWaterPad)
			Math3D.MatrixCopy(result.m_Surface.m_Transform, transform);
		else
		{
			BuildGroundTransform(result.m_vPosition, result.m_vFacingDirection, transform);
			return;
		}
		for (int axis = 0; axis < 3; axis++) transform[axis].Normalize();
		transform[3] = result.m_vPosition;
	}

	// Called by VoroDeploy once a destination has passed every check. Everything
	// here is vehicle-specific work; the position and facing are already decided.
	VDEP_ESpawnMaterializeOutcome Materialize(
		VDEP_SpawnRequest request,
		VDEP_SpawnResult result,
		out IEntity committedEntity)
	{
		committedEntity = null;
		if (!m_bRunning)
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;

		MP_PadSpawnContext context = MP_PadSpawnContext.Cast(request.m_Context);
		if (!context)
			return VDEP_ESpawnMaterializeOutcome.FATAL;

		MP_PadCrewRecord record = FindRecord(context.m_sPadKey);
		if (!record)
			return VDEP_ESpawnMaterializeOutcome.FATAL;
		if (!IsPadAvailable(record))
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;

		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return VDEP_ESpawnMaterializeOutcome.RETRY;

		if (record.m_bAreaPlacement)
		{
			MP_VehicleSpawnAreaEntity area = MP_VehicleSpawnAreaEntity.Cast(record.m_PadEntity);
			if (!context.m_Placement || !area)
				return VDEP_ESpawnMaterializeOutcome.FATAL;
			if (!area.IsPlacementClear(context.m_Placement))
				return VDEP_ESpawnMaterializeOutcome.RETRY;
			record.m_bWaterPad = context.m_Placement.m_bWater;
		}

		EntitySpawnParams vehicleParams = new EntitySpawnParams();
		vehicleParams.TransformMode = ETransformMode.WORLD;
		if (record.m_bAreaPlacement)
			Math3D.MatrixCopy(context.m_Placement.m_vTransform, vehicleParams.Transform);
		else
			BuildSpawnTransform(record, result, vehicleParams.Transform);

		IEntity blocker;
		bool clearanceBlocked;
		bool respawnReady = true;
		if (!record.m_bAreaPlacement)
		{
			clearanceBlocked = IsPadClearanceBlocked(record, vehicleParams.Transform, blocker);
			if (record.m_Respawn)
				respawnReady = !record.m_Respawn.NeedsEmptyDelay(IsRespawnSlotOccupied(record, vehicleParams.Transform));
		}
		if (clearanceBlocked)
			return HoldBlockedRequest(record, request, blocker);
		if (!respawnReady)
			return VDEP_ESpawnMaterializeOutcome.RETRY;

		IEntity vehicle = GetGame().SpawnEntityPrefab(record.m_VehicleResource, world, vehicleParams);
		if (!vehicle)
		{
			if (record.m_bAreaPlacement)
				return VDEP_ESpawnMaterializeOutcome.FATAL;
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		}
		Vehicle spawnedVehicle = Vehicle.Cast(vehicle);
		if (result.m_Surface && !record.m_bWaterPad)
		{
			bool placed = PlaceVehicleOnSurface(vehicle, result.m_Surface, vehicleParams.Transform);
			if (!placed || IsPadClearanceBlocked(record, vehicleParams.Transform, blocker, vehicle))
			{
				SCR_EntityHelper.DeleteEntityAndChildren(vehicle);
				if (!placed)
					return VDEP_ESpawnMaterializeOutcome.RETRY;
				return HoldBlockedRequest(record, request, blocker);
			}
		}
		if (spawnedVehicle) spawnedVehicle.MP_SetGarbageLifetime(record.m_PadEntity.GetVehicleLifetimeSeconds());
		if (spawnedVehicle) m_VehicleCleanup.Track(spawnedVehicle, record.m_bWaterPad);
		if (record.m_bWaterPad)
		{
			// Measure the instantiated hull before physics advances or anyone seats.
			bool afloat = PlaceAboveWater(vehicle, vehicleParams.Transform);
			if (!afloat || IsPadClearanceBlocked(record, vehicleParams.Transform, blocker, vehicle))
			{
				SCR_EntityHelper.DeleteEntityAndChildren(vehicle);
				if (!afloat)
					return VDEP_ESpawnMaterializeOutcome.RETRY;
				return HoldBlockedRequest(record, request, blocker);
			}
		}

		record.m_iSerial = ++m_iSerialCounter;
		record.m_Vehicle = vehicle;
		record.m_bStartEngine = context.m_bStartEngine;
		if (m_bVehiclesHeld) HoldVehicle(vehicle);
		MP_AirplaneSpawnComponent airplane = MP_AirplaneSpawnComponent.Cast(vehicle.FindComponent(MP_AirplaneSpawnComponent));
		if (record.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND)
		{
			if (!airplane)
			{
				ReleasePadSet(record.m_sPadKey);
				return VDEP_ESpawnMaterializeOutcome.FATAL;
			}
			airplane.Prepare(record.m_PadEntity, record.m_bStartEngine);
		}
		else if (airplane)
			airplane.ConfigureGround();
		record.m_aCrew.Clear();
		for (int axis = 0; axis < 4; axis++)
			record.m_vSpawnTransform[axis] = vehicleParams.Transform[axis];
		if (record.m_Surface)
		{
			vector carrier[4];
			record.m_Surface.m_Vehicle.GetWorldTransform(carrier);
			Math3D.MatrixInvMultiply4(carrier, vehicleParams.Transform, record.m_vSurfaceLocalSpawn);
		}

		bool suppliedOccupants = !record.m_aOccupants.IsEmpty() || !record.m_aOccupantPrefabs.IsEmpty();
		bool crewReady;
		if (suppliedOccupants)
			crewReady = SeatOccupants(record, record.m_bAreaPlacement);
		else
			crewReady = SpawnCrew(record);
		if (!crewReady)
		{
			// VoroDeploy rolls back every staged area member, including this one.
			if (record.m_bAreaPlacement)
			{
				committedEntity = vehicle;
				return VDEP_ESpawnMaterializeOutcome.FATAL;
			}
			ReleasePadSet(record.m_sPadKey);
			if (suppliedOccupants)
				return VDEP_ESpawnMaterializeOutcome.CANCELLED;
			return VDEP_ESpawnMaterializeOutcome.RETRY;
		}

		if (context.m_iPackedColor != 0)
		{
			MP_VehicleColorComponent color = MP_VehicleColorComponent.Cast(vehicle.FindComponent(MP_VehicleColorComponent));
			if (color)
				color.SetColor(context.m_iPackedColor);
		}
		MP_SpawnLightsComponent spawnLights = MP_SpawnLightsComponent.Cast(vehicle.FindComponent(MP_SpawnLightsComponent));
		if (spawnLights && record.m_bStartEngine)
			spawnLights.SwitchOn();

		// Area observers move borrowed occupants and activate only after batch commit.
		if (record.m_bAreaPlacement)
		{
			committedEntity = vehicle;
			return VDEP_ESpawnMaterializeOutcome.COMMITTED;
		}

		MP_WaterPadEntity waterPad = MP_WaterPadEntity.Cast(record.m_PadEntity);
		if (waterPad && !waterPad.TieOff(vehicle))
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=tie_off_failed pad=%1 slot=%2",
				record.m_sPadKey,
				waterPad.GetTieOffSlot(),
				level: LogLevel.ERROR
			);
		}

		if (m_OnPadVehicleSpawned)
			m_OnPadVehicleSpawned.Invoke(record.m_sPadKey, vehicle);
		if (!vehicle || vehicle.IsDeleted())
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=vehicle_refused pad=%1 serial=%2",
				record.m_sPadKey,
				record.m_iSerial,
				level: LogLevel.WARNING
			);
			ReleasePadSet(record.m_sPadKey);
			return VDEP_ESpawnMaterializeOutcome.CANCELLED;
		}

		record.m_eState = MP_EPadCrewState.ACTIVE;
		CompleteSeating(record);
		if (record.m_Respawn)
			record.m_Respawn.OnSpawned();
		ObserveActivity(record.m_Vehicle, record.m_bWaterPad);
		if (record.m_bStartEngine && record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.GROUND && record.m_bSeatingComplete)
			RequestEngineStart(record.m_Vehicle, false);
		GetGame().GetCallqueue().CallLater(ConfirmSpawn, ENGINE_RETRY_MS, false, record.m_sPadKey, record.m_iSerial, 1, false);

		committedEntity = vehicle;
		return VDEP_ESpawnMaterializeOutcome.COMMITTED;
	}

	// Still water at a point: sea level wherever the terrain lies below it,
	// otherwise the surface of an inland water body. Water pads measure their
	// water from it, so waves never hold a request; they only raise the drop
	// height.
	static bool TryGetStillWaterY(BaseWorld world, vector position, out float waterY)
	{
		if (!world)
			return false;
		position[1] = world.GetSurfaceY(position[0], position[2]);
		return TryGetStillWaterAboveTerrain(world, position, waterY);
	}

	static bool TryGetStillWaterAboveTerrain(BaseWorld world, vector terrainPosition, out float waterY)
	{
		float terrainY = terrainPosition[1];
		if (world.IsOcean() && terrainY < world.GetOceanBaseHeight())
		{
			waterY = world.GetOceanBaseHeight();
			return true;
		}
		vector surface;
		EWaterSurfaceType waterType;
		vector waterTransform[4];
		vector waterExtents;
		if (!ChimeraWorldUtils.TryGetWaterSurface(world, terrainPosition, surface, waterType, waterTransform, waterExtents)
			|| waterType == EWaterSurfaceType.WST_OCEAN || surface[1] <= terrainY)
			return false;
		waterY = surface[1];
		return true;
	}

	protected bool PlaceAboveWater(IEntity vehicle, out vector transform[4])
	{
		vector mins;
		vector maxs;
		vehicle.GetBounds(mins, maxs);
		BaseWorld world = GetGame().GetWorld();
		float highestWater = -float.MAX;
		for (int x = 0; x < 3; x++)
		{
			for (int z = 0; z < 3; z++)
			{
				vector sample = Vector(Math.Lerp(mins[0], maxs[0], x * 0.5), 0, Math.Lerp(mins[2], maxs[2], z * 0.5));
				sample = sample.Multiply4(transform);
				float waterY;
				if (!TryGetStillWaterY(world, sample, waterY))
					return false;
				vector wave;
				if (VDEP_GroundValidator.TryGetWaterPosition(world, sample, wave))
					waterY = Math.Max(waterY, wave[1]);
				highestWater = Math.Max(highestWater, waterY);
			}
		}
		vector position = transform[3];
		// An area's larger slot may need more height than the hull on sloping water.
		position[1] = Math.Max(position[1], highestWater - mins[1] + 0.05);
		transform[3] = position;
		vehicle.SetWorldTransform(transform);
		vehicle.Update();
		return true;
	}

	protected void BuildGroundTransform(vector position, vector facing, out vector transform[4])
	{
		vector angles = vector.Zero;
		facing[1] = 0;
		if (facing.LengthSq() > 0.000001)
		{
			facing.Normalize();
			angles[0] = Math.Atan2(facing[0], facing[2]) * Math.RAD2DEG;
		}

		Math3D.AnglesToMatrix(angles, transform);
		transform[3] = position;
	}

	// VoroDeploy validates a standing-actor cylinder; it cannot answer whether a
	// vehicle-sized volume is clear. That is MotorPool's half of the ownership
	// split, and the volume is the box of the base-game slot the pad names - the
	// same box the editor draws - traced the way that slot traces it.
	protected bool IsPadClearanceBlocked(
		MP_PadCrewRecord record,
		vector transform[4],
		out IEntity blocker,
		IEntity excluded = null,
		bool staticOnly = false)
	{
		blocker = null;
		BaseWorld world = record.m_PadEntity.GetWorld();
		if (!world)
			return true;

		TraceOBB trace = CreateClearanceTrace(record, transform);
		array<IEntity> exclusions = {};
		if (excluded)
		{
			exclusions.Insert(excluded);
			SCR_EntityHelper.GetHierarchyEntityList(excluded, exclusions);
			trace.ExcludeArray = exclusions;
		}
		if (record.m_bWaterPad)
		{
			float highestWater = -float.MAX;
			for (int corner = 0; corner < 4; corner++)
			{
				vector sample = record.m_vSlotMins;
				if (corner & 1)
					sample[0] = record.m_vSlotMaxs[0];
				if (corner & 2)
					sample[2] = record.m_vSlotMaxs[2];
				sample = sample.Multiply4(transform);
				float waterY;
				if (!TryGetStillWaterY(world, sample, waterY)
					|| waterY - world.GetSurfaceY(sample[0], sample[2]) < record.m_PadEntity.GetWaterDepth())
					return true;
				highestWater = Math.Max(highestWater, waterY);
			}
			trace.Mins[1] = Math.Min(record.m_vSlotMins[1], highestWater - transform[3][1] - record.m_PadEntity.GetWaterDepth());
			trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		}
		else if (record.m_Surface || record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE)
		{
			// Deck and air pads must also clear terrain, water and map geometry.
			trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN;
		}
		else if (staticOnly)
			trace.Mins[1] = Math.Max(trace.Mins[1], 0.5);
		else
		{
			if (record.m_Respawn) world.TracePosition(trace, RespawnClearanceTraceCallback);
			else world.TracePosition(trace, ClearanceTraceCallback);
			blocker = trace.TraceEnt;
			return blocker != null;
		}

		float penetration;
		if (staticOnly)
		{
			if (record.m_Surface) m_TraceCarrier = record.m_Surface.m_Vehicle;
			penetration = world.TracePosition(trace, IsAuthoredPadObstacle);
			m_TraceCarrier = null;
		}
		else if (record.m_bWaterPad)
			penetration = world.TracePosition(trace, VDEP_GroundValidator.WaterClearanceTraceCallback);
		else
			penetration = world.TracePosition(trace, null);
		blocker = trace.TraceEnt;
		return penetration < 0;
	}

	protected bool IsAuthoredPadObstacle(IEntity entity)
	{
		if (m_TraceCarrier && VDEP_SpawnSurface.FindParentVehicle(entity) == m_TraceCarrier) return true;
		return IsPermanentSlotObstacle(entity);
	}

	static bool IsPermanentSlotObstacle(IEntity entity)
	{
		if (!entity || VDEP_SpawnSurface.FindParentVehicle(entity) || ChimeraCharacter.Cast(entity)
			|| !VDEP_GroundValidator.WaterClearanceTraceCallback(entity)) return false;
#ifdef WORKBENCH
		// A map prop in the editor can report IsLoaded() false until Play.
		if (SCR_Global.IsEditMode()) return true;
#endif
		return entity.IsLoaded();
	}

	protected TraceOBB CreateClearanceTrace(MP_PadCrewRecord record, vector transform[4])
	{
		TraceOBB trace = new TraceOBB();
		for (int axis = 0; axis < 3; axis++)
			trace.Mat[axis] = transform[axis];
		trace.Start = transform[3];
		trace.Mins = record.m_vSlotMins;
		trace.Maxs = record.m_vSlotMaxs;
		if (record.m_bWaterPad)
		{
			float waterY;
			if (TryGetStillWaterY(record.m_PadEntity.GetWorld(), transform[3], waterY))
				trace.Mins[1] = Math.Min(trace.Mins[1], waterY - transform[3][1] - record.m_PadEntity.GetWaterDepth());
		}
		trace.LayerMask = EPhysicsLayerPresets.Projectile;
		if (record.m_Surface && !record.m_bWaterPad)
		{
			// Use physical deck geometry; a ship's coarse fire hull can fill its interior.
			trace.TargetLayers = EPhysicsLayerDefs.Static | EPhysicsLayerDefs.VehicleSimple
				| EPhysicsLayerDefs.VehicleComplex | EPhysicsLayerDefs.CharCollide;
			trace.Mins[1] = trace.Mins[1] + 0.12;
		}
		trace.Flags = TraceFlags.ENTS;
		return trace;
	}

	// Mirrors the base game's vehicle-slot filter: ignore map-loaded entities,
	// inert bodies, dropped gear, proxies and corpses. A wreck blocks until the
	// pad removes it, where the slot deletes the destroyed vehicles it finds.
	// It differs on characters, which block here. The base game teleports them
	// off its slots instead; MotorPool has no such behaviour yet, so refusing to
	// drop a vehicle on somebody is the safe half.
	protected bool ClearanceTraceCallback(IEntity ent)
	{
		if (!ent || ent.IsLoaded())
			return false;

		Physics physics = ent.GetPhysics();
		if (!physics || physics.GetSimulationState() == 0)
			return false;

		if (ent.FindComponent(BaseLoadoutClothComponent)
			|| ent.FindComponent(WeaponComponent))
		{
			return false;
		}

		if (ent.GetFlags() & EntityFlags.PROXY)
			return false;

		if (FindWreck(ent))
			return true;

		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(
			ent.FindComponent(SCR_DamageManagerComponent)
		);
		if (damage && damage.IsDestroyed())
			return false;

		return true;
	}

	protected bool IsRespawnSlotOccupied(MP_PadCrewRecord record, vector transform[4])
	{
		IEntity blocker;
		if (!record.m_Surface)
			return IsPadClearanceBlocked(record, transform, blocker);
		// Count occupants separately from the moving support hull. The full
		// geometry and water-depth checks still run before materialization.
		TraceOBB trace = CreateClearanceTrace(record, transform);
		m_TraceCarrier = record.m_Surface.m_Vehicle;
		GetGame().GetWorld().TracePosition(trace, RespawnClearanceTraceCallback);
		m_TraceCarrier = null;
		return trace.TraceEnt != null;
	}

	protected bool RespawnClearanceTraceCallback(IEntity ent)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(ent);
		if (character)
			return MP_VehicleCrew.IsAlive(character);
		Vehicle vehicle = FindVehicle(ent);
		if (vehicle)
			return vehicle != m_TraceCarrier;
		return ClearanceTraceCallback(ent);
	}

	// The destroyed vehicle an entity belongs to, if any. The walk stops at the
	// first vehicle, so it never reaches whatever might be carrying that vehicle.
	protected Vehicle FindWreck(IEntity ent)
	{
		Vehicle vehicle = FindVehicle(ent);
		if (!vehicle)
			return null;

		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(vehicle);
		if (!damage || !damage.IsDestroyed())
			return null;

		return vehicle;
	}

	protected Vehicle FindVehicle(IEntity ent)
	{
		IEntity candidate = ent;
		while (candidate && !Vehicle.Cast(candidate))
			candidate = candidate.GetParent();
		return Vehicle.Cast(candidate);
	}

	protected bool SpawnCrew(MP_PadCrewRecord record)
	{
		if (m_iCrewSize == 0 || record.m_Respawn)
			return true;

		Faction faction;
		FactionManager factionManager = GetGame().GetFactionManager();
		if (factionManager)
			faction = factionManager.GetFactionByKey(m_sFactionKey);

		if (!faction)
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=materialize_failed pad=%1 reason=faction_missing factionKey=%2",
				record.m_sPadKey,
				m_sFactionKey,
				level: LogLevel.ERROR
			);
			return false;
		}

		SCR_BaseCompartmentManagerComponent compartments =
			SCR_BaseCompartmentManagerComponent.Cast(
				record.m_Vehicle.FindComponent(SCR_BaseCompartmentManagerComponent)
			);
		if (!compartments)
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=materialize_failed pad=%1 reason=no_compartment_manager",
				record.m_sPadKey,
				level: LogLevel.ERROR
			);
			return false;
		}

		// Native compartment spawning requests boarding; distant AI can reach
		// inactive LOD 10 before that request finishes.
		AIGroup group;
		array<BaseCompartmentSlot> slots = {};
		compartments.GetCompartments(slots);
		ResourceName characterPrefab = record.m_rCrewCharacterPrefab;
		if (characterPrefab.IsEmpty())
			characterPrefab = m_rCharacterPrefab;
		int requestedCrew = Math.Max(m_iCrewSize, 1);
		for (int crewIndex = 0; crewIndex < requestedCrew; crewIndex++)
		{
			bool wantsDriverSeat = crewIndex == 0;
			ECompartmentType seatType = ECompartmentType.CARGO;
			if (wantsDriverSeat) seatType = ECompartmentType.PILOT;
			BaseCompartmentSlot slot;
			foreach (BaseCompartmentSlot candidate : slots)
			{
				if (candidate && candidate.GetType() == seatType && !candidate.IsOccupied()
					&& candidate.IsCompartmentAccessible() && !record.m_aSeats.Contains(candidate))
				{
					slot = candidate;
					break;
				}
			}

			if (!slot)
			{
				if (!wantsDriverSeat)
					break;

				PrintFormat(
					"MOTORPOOL_PADSPAWN event=materialize_failed pad=%1 reason=no_free_pilot_compartment",
					record.m_sPadKey,
					level: LogLevel.ERROR
				);
				return false;
			}

			IEntity character = slot.SpawnCharacterInCompartment(
				characterPrefab,
				group,
				m_rGroupPrefab
			);
			record.m_Group = SCR_AIGroup.Cast(group);
			if (!character)
			{
				if (!wantsDriverSeat)
					break;

				PrintFormat(
					"MOTORPOOL_PADSPAWN event=materialize_failed pad=%1 reason=driver_spawn_failed",
					record.m_sPadKey,
					level: LogLevel.ERROR
				);
				return false;
			}

			SCR_CharacterFactionAffiliationComponent affiliation =
				SCR_CharacterFactionAffiliationComponent.Cast(
					character.FindComponent(SCR_CharacterFactionAffiliationComponent)
				);
			if (affiliation)
				affiliation.SetAffiliatedFaction(faction);

			record.m_aCrew.Insert(character);
			record.m_aSeats.Insert(slot);
			AIControlComponent control = AIControlComponent.Cast(character.FindComponent(AIControlComponent));
			AIAgent agent = control.GetControlAIAgent();
			if (agent)
			{
				agent.PreventMaxLOD();
				// PreventMaxLOD alone does not wake an agent already at LOD 10.
				agent.SetLOD(0);
				control.ActivateAI();
				record.m_aBoardingAgents.Insert(agent);
			}
		}

		// The compartment spawn creates the group on the first crew member and
		// reuses it for the rest.
		record.m_Group = SCR_AIGroup.Cast(group);
		if (!record.m_Group)
			return false;

		record.m_Group.SetDeleteWhenEmpty(false);
		record.m_Group.InitFactionKey(m_sFactionKey);
		if (record.m_Group.GetFaction() != faction)
			record.m_Group.SetFaction(faction);

		RetryCrewBoarding(record);
		return true;
	}

	protected void RetryCrewBoarding(MP_PadCrewRecord record)
	{
		if (record.m_aBoardingAgents.IsEmpty()) return;
		for (int index = 0; index < record.m_aCrew.Count(); index++)
		{
			IEntity member = record.m_aCrew[index];
			BaseCompartmentSlot seat = record.m_aSeats[index];
			if (!MP_VehicleCrew.IsAlive(member) || MP_VehicleCrew.IsPlayer(member) || !seat || seat.GetOccupant()) continue;
			CompartmentAccessComponent access = CompartmentAccessComponent.Cast(member.FindComponent(CompartmentAccessComponent));
			if (access && !access.GetCompartment() && !access.IsGettingIn() && !access.IsGettingOut())
				access.GetInVehicle(seat.GetOwner(), seat, true, -1, ECloseDoorAfterActions.INVALID, false);
		}
	}

	protected void ReleaseCrewBoarding(MP_PadCrewRecord record)
	{
		foreach (AIAgent agent : record.m_aBoardingAgents)
			if (agent) agent.AllowMaxLOD();
		record.m_aBoardingAgents.Clear();
	}

	protected IEntity SpawnOccupant(IEntity vehicle, ResourceName prefab)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
			return null;

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		vehicle.GetWorldTransform(params.Transform);
		return GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
	}

	// Roadblock Runners' seating: the first occupant takes the pilot seat and the
	// rest fill weapon stations before ordinary passenger seats. Every seat is
	// chosen before anyone is created or moved, so a request that cannot be seated
	// moves nobody. MoveInVehicle asks the machine that owns each character to
	// seat it, so the seats are verified afterwards rather than here.
	protected bool SeatOccupants(MP_PadCrewRecord record, bool deferMovement = false)
	{
		BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(
			record.m_Vehicle.FindComponent(BaseCompartmentManagerComponent)
		);
		array<BaseCompartmentSlot> slots = {};
		if (compartments)
			compartments.GetCompartments(slots);

		array<BaseCompartmentSlot> pilotSlots = {};
		array<BaseCompartmentSlot> turretSlots = {};
		array<BaseCompartmentSlot> cargoSlots = {};
		// The base game's test for a free seat. IsPiloting() would say whether
		// someone is driving, not whether this is the driver's seat.
		foreach (BaseCompartmentSlot slot : slots)
		{
			if (!slot || slot.IsOccupied() || !slot.IsCompartmentAccessible())
				continue;

			if (slot.GetType() == ECompartmentType.PILOT)
				pilotSlots.Insert(slot);
			else if (slot.GetType() == ECompartmentType.TURRET)
				turretSlots.Insert(slot);
			else if (slot.GetType() == ECompartmentType.CARGO)
				cargoSlots.Insert(slot);
		}

		int occupantCount = record.m_aOccupants.Count() + record.m_aOccupantPrefabs.Count();
		if (pilotSlots.IsEmpty() || 1 + turretSlots.Count() + cargoSlots.Count() < occupantCount)
		{
			PrintFormat(
				"MOTORPOOL_PADSPAWN event=seating_rejected pad=%1 reason=not_enough_seats occupants=%2 pilotSeats=%3 turretSeats=%4 cargoSeats=%5",
				record.m_sPadKey,
				occupantCount,
				pilotSlots.Count(),
				turretSlots.Count(),
				cargoSlots.Count(),
				level: LogLevel.ERROR
			);
			return false;
		}

		foreach (IEntity occupant : record.m_aOccupants)
		{
			if (!occupant || occupant.IsDeleted()
				|| !occupant.FindComponent(SCR_CompartmentAccessComponent))
			{
				PrintFormat(
					"MOTORPOOL_PADSPAWN event=seating_rejected pad=%1 reason=occupant_unavailable",
					record.m_sPadKey,
					level: LogLevel.ERROR
				);
				return false;
			}
		}

		// The pad's own occupants are created where the vehicle stands, as the base
		// game's compartment spawn creates a crew member, and are in their seats a
		// few frames later, as that crew is.
		array<IEntity> created = {};
		foreach (ResourceName prefab : record.m_aOccupantPrefabs)
		{
			IEntity character = SpawnOccupant(record.m_Vehicle, prefab);
			if (character)
				created.Insert(character);
			if (!character || !character.FindComponent(SCR_CompartmentAccessComponent))
			{
				foreach (IEntity unseated : created)
					SCR_EntityHelper.DeleteEntityAndChildren(unseated);
				PrintFormat(
					"MOTORPOOL_PADSPAWN event=seating_rejected pad=%1 reason=occupant_not_created prefab=%2",
					record.m_sPadKey,
					prefab,
					level: LogLevel.ERROR
				);
				return false;
			}
		}
		record.m_aOccupants.InsertAll(created);
		record.m_aCreatedOccupants.InsertAll(created);

		record.m_aSeats.Clear();
		record.m_aSeats.Insert(pilotSlots[0]);
		int turretIndex;
		int cargoIndex;
		for (int occupantIndex = 1; occupantIndex < occupantCount; occupantIndex++)
		{
			if (turretIndex < turretSlots.Count())
			{
				record.m_aSeats.Insert(turretSlots[turretIndex]);
				turretIndex++;
			}
			else
			{
				record.m_aSeats.Insert(cargoSlots[cargoIndex]);
				cargoIndex++;
			}
		}

		if (!deferMovement)
			MoveOccupants(record);
		return true;
	}

	protected void MoveOccupants(MP_PadCrewRecord record)
	{
		for (int seatIndex = 0; seatIndex < record.m_aOccupants.Count(); seatIndex++)
		{
			BaseCompartmentSlot seat = record.m_aSeats[seatIndex];
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(
				record.m_aOccupants[seatIndex].FindComponent(SCR_CompartmentAccessComponent)
			);
			if (!access.MoveInVehicle(record.m_Vehicle, seat.GetType(), false, seat))
			{
				PrintFormat(
					"MOTORPOOL_PADSPAWN event=seat_request_refused pad=%1 occupant=%2",
					record.m_sPadKey,
					seatIndex,
					level: LogLevel.WARNING
				);
			}
		}
	}

	protected array<IEntity> GetSeatingOccupants(MP_PadCrewRecord record)
	{
		if (!record.m_aOccupants.IsEmpty()) return record.m_aOccupants;
		return record.m_aCrew;
	}

	// The base game marks a body's agent while a player's possession of it is in
	// progress: its spawn preload can take up to ten seconds.
	protected bool IsPilotPendingPlayer(MP_PadCrewRecord record)
	{
		array<IEntity> occupants = GetSeatingOccupants(record);
		if (occupants.IsEmpty() || !occupants[0])
			return false;
		AIControlComponent control = AIControlComponent.Cast(occupants[0].FindComponent(AIControlComponent));
		if (!control)
			return false;
		SCR_ChimeraAIAgent agent = SCR_ChimeraAIAgent.Cast(control.GetControlAIAgent());
		return agent && agent.IsPlayerPending_S();
	}

	protected bool CompleteSeating(MP_PadCrewRecord record)
	{
		if (!AreSeatsVerified(record))
			return false;
		if (record.m_bSeatingComplete)
			return true;
		record.m_bSeatingComplete = true;
		MP_ESpawnCamera spawnCamera = record.m_PadGroup.m_eSpawnCamera;
		if (spawnCamera == MP_ESpawnCamera.USE_PAD_SETTING)
		{
			if (!record.m_PadEntity.SpawnInThirdPerson())
				return true;
			spawnCamera = MP_ESpawnCamera.THIRD_PERSON;
		}
		array<IEntity> occupants = {};
		occupants.Copy(record.m_aOccupants);
		occupants.InsertAll(record.m_aCrew);
		foreach (IEntity occupant : occupants)
		{
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(occupant.FindComponent(SCR_CompartmentAccessComponent));
			if (access)
				access.MP_RequestSpawnCamera(record.m_Vehicle, spawnCamera == MP_ESpawnCamera.THIRD_PERSON);
		}
		return true;
	}

	protected bool AreSeatsVerified(MP_PadCrewRecord record)
	{
		array<IEntity> occupants = GetSeatingOccupants(record);
		for (int seatIndex = 0; seatIndex < occupants.Count(); seatIndex++)
		{
			if (!IsSeatVerified(record, seatIndex))
				return false;
		}

		return true;
	}

	// A seat is the occupant's only when the slot and the character agree on it.
	protected bool IsSeatVerified(MP_PadCrewRecord record, int seatIndex)
	{
		if (seatIndex >= record.m_aSeats.Count())
			return false;

		array<IEntity> occupants = GetSeatingOccupants(record);
		IEntity occupant = occupants[seatIndex];
		BaseCompartmentSlot seat = record.m_aSeats[seatIndex];
		if (!MP_VehicleCrew.IsAlive(occupant) || !seat || seat.GetOccupant() != occupant)
			return false;

		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(
			occupant.FindComponent(SCR_CompartmentAccessComponent)
		);
		return access && access.GetCompartment() == seat;
	}

	// --- Engine -------------------------------------------------------------

	// StartEngine() issues a driver *input* request, which only lands once a
	// controlling driver is actually driving, and the start routine it kicks off
	// is animation-event driven so it never completes on a headless server. The
	// request therefore escalates to the forced start the engine exposes for
	// scripted use.
	protected bool RequestEngineStart(IEntity vehicle, bool force)
	{
		if (!vehicle || vehicle.IsDeleted())
			return false;
		MP_AirplaneSpawnComponent airplane = MP_AirplaneSpawnComponent.Cast(vehicle.FindComponent(MP_AirplaneSpawnComponent));
		if (airplane)
		{
			airplane.RequestGroundStart();
			return airplane.IsPrepared();
		}

		BaseVehicleControllerComponent controller = BaseVehicleControllerComponent.Cast(
			vehicle.FindComponent(BaseVehicleControllerComponent)
		);
		if (controller)
		{
			if (!force)
				return controller.StartEngine();

			controller.ForceStartEngine();
			if (controller.IsEngineOn())
				return true;
		}

		// Fallback for prefabs that only accept the request on their simulation.
		VehicleWheeledSimulation_SA_B wheeledB = VehicleWheeledSimulation_SA_B.Cast(
			vehicle.FindComponent(VehicleWheeledSimulation_SA_B)
		);
		if (wheeledB)
		{
			wheeledB.EngineStart();
			return true;
		}

		VehicleWheeledSimulation wheeled = VehicleWheeledSimulation.Cast(
			vehicle.FindComponent(VehicleWheeledSimulation)
		);
		if (wheeled)
		{
			wheeled.EngineStart();
			return true;
		}

		return false;
	}

	protected bool IsEngineOn(IEntity vehicle)
	{
		return MP_VehicleActivity.IsEngineOn(vehicle);
	}

	// Roadblock Runners' readiness rule: an aircraft is ready only when every
	// rotor has a positive target and has reached 95 percent of it. A vehicle
	// without rotors is ready as soon as its engine runs.
	protected bool AreRotorsAtSpeed(IEntity vehicle)
	{
		VehicleHelicopterSimulation helicopter = VehicleHelicopterSimulation.Cast(
			vehicle.FindComponent(VehicleHelicopterSimulation)
		);
		if (!helicopter)
			return true;

		int rotorCount = helicopter.RotorCount();
		if (rotorCount < 1)
			return false;

		for (int rotor = 0; rotor < rotorCount; rotor++)
		{
			float target = helicopter.RotorGetRPMTarget(rotor);
			if (target <= 0 || helicopter.RotorGetRPM(rotor) < target * ROTOR_READY_FRACTION)
				return false;
		}

		return true;
	}

	protected void LogUnverifiedSeats(MP_PadCrewRecord record)
	{
		array<IEntity> occupants = GetSeatingOccupants(record);
		for (int seatIndex = 0; seatIndex < occupants.Count(); seatIndex++)
		{
			if (IsSeatVerified(record, seatIndex))
				continue;

			IEntity occupant = occupants[seatIndex];
			SCR_CompartmentAccessComponent access;
			if (occupant)
				access = SCR_CompartmentAccessComponent.Cast(occupant.FindComponent(SCR_CompartmentAccessComponent));
			BaseCompartmentSlot seat;
			if (seatIndex < record.m_aSeats.Count())
				seat = record.m_aSeats[seatIndex];

			PrintFormat(
				"MOTORPOOL_PADSPAWN event=seating_failed pad=%1 serial=%2 occupant=%3 present=%4 inVehicle=%5 seatTaken=%6",
				record.m_sPadKey,
				record.m_iSerial,
				seatIndex,
				occupant && !occupant.IsDeleted(),
				access && access.GetVehicle() == record.m_Vehicle,
				seat && seat.GetOccupant() != null,
				level: LogLevel.ERROR
			);
		}
	}

	protected void ConfirmSpawn(string padKey, int serial, int attempt, bool gridStart = false)
	{
		if (!m_bRunning)
			return;

		MP_PadCrewRecord record = FindRecord(padKey);
		if (!record || record.m_iSerial != serial
			|| record.m_eState != MP_EPadCrewState.ACTIVE
			|| !record.m_Vehicle || record.m_Vehicle.IsDeleted())
		{
			return;
		}

		RetryCrewBoarding(record);
		bool seated = CompleteSeating(record);
		if (seated)
			ReleaseCrewBoarding(record);
		bool engineOn = IsEngineOn(record.m_Vehicle);
		bool awaitingPilot;
		if (record.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND)
		{
			MP_AirplaneSpawnComponent airplane = MP_AirplaneSpawnComponent.Cast(record.m_Vehicle.FindComponent(MP_AirplaneSpawnComponent));
			engineOn = airplane && airplane.IsPrepared();
			// Released now, an air spawn would fly pilotless until its player has control.
			awaitingPilot = record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE
				&& attempt < ENGINE_MAX_ATTEMPTS && IsPilotPendingPlayer(record);
			if (seated && (!record.m_bStartEngine || engineOn) && !awaitingPilot
				&& (record.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.AIRBORNE_AIRPLANE || !m_bVehiclesHeld))
				airplane.ReleaseSpawn();
		}
		if (seated && !record.m_bStartEngine && !awaitingPilot)
			return;
		// Uncrewed replacements await pilot throttle before their rotors spool.
		if (seated && engineOn && !awaitingPilot && (record.m_aOccupants.IsEmpty()
			|| record.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND || AreRotorsAtSpeed(record.m_Vehicle)))
		{
			return;
		}

		if (attempt >= ENGINE_MAX_ATTEMPTS)
		{
			record.m_bPreparationFailed = true;
			ReleaseCrewBoarding(record);
			// A failed air spawn must not leave a permanently restrained aircraft.
			if (record.m_PadEntity.GetSpawnMode() != MP_EVehicleSpawnMode.GROUND)
			{
				PrintFormat("MOTORPOOL_PADSPAWN event=airplane_start_failed pad=%1 seated=%2 engineOn=%3", padKey, seated, engineOn, level: LogLevel.ERROR);
				ReleasePadSet(padKey);
				return;
			}
			if (!seated)
			{
				LogUnverifiedSeats(record);
				return;
			}

			PrintFormat(
				"MOTORPOOL_PADSPAWN event=engine_start_failed pad=%1 serial=%2 attempts=%3 engineOn=%4",
				padKey,
				serial,
				attempt,
				engineOn,
				level: LogLevel.ERROR
			);
			return;
		}

		// The engine starts only once every occupant is seated, as in Roadblock
		// Runners, and a running engine only needs time for its rotors to spin up.
		if (record.m_bStartEngine && seated && !engineOn && record.m_PadEntity.GetSpawnMode() == MP_EVehicleSpawnMode.GROUND)
			RequestEngineStart(record.m_Vehicle, (gridStart && m_bVehiclesHeld) || attempt >= ENGINE_POLITE_ATTEMPTS);
		GetGame().GetCallqueue().CallLater(
			ConfirmSpawn,
			ENGINE_RETRY_MS,
			false,
			padKey,
			serial,
			attempt + 1,
			gridStart
		);
	}

	protected MP_PadCrewRecord FindRecord(string padKey)
	{
		if (padKey.IsEmpty())
			return null;

		foreach (MP_PadCrewRecord record : m_aRecords)
		{
			if (record.m_sPadKey == padKey)
				return record;
		}

		return null;
	}

	protected MP_PadCrewRecord FindArea(string areaKey)
	{
		foreach (MP_PadCrewRecord area : m_aAreaTemplates)
		{
			if (area.m_sPadKey == areaKey)
				return area;
		}

		return null;
	}
}
