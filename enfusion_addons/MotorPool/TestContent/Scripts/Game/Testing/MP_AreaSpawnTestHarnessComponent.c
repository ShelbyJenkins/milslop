[ComponentEditorProps(category: "GameScripted/MotorPool/Testing", description: "Live area-spawn exercise: successive batches, insufficient capacity, creation rollback, and ground/water placement. Waits for connected players before starting.")]
class MP_AreaSpawnTestHarnessComponentClass : MP_PeerValidationComponentClass
{
}

class MP_AreaSpawnTestHarnessComponent : MP_PeerValidationComponent
{
	[Attribute("2", UIWidgets.EditBox, "Connected players required before the exercise starts, including the listen host. Set one for a manual Workbench Play inspection.", "1 3 1", category: "MotorPool/Area Harness")]
	protected int m_iRequiredPlayers;

	[Attribute("20000", UIWidgets.EditBox, "Time to inspect each stage, in milliseconds.", "1000 120000 1000", category: "MotorPool/Area Harness")]
	protected int m_iStageDelayMs;

	[Attribute("4", UIWidgets.EditBox, "Vehicles requested by the first obstacle-area batch.", "1 32 1", category: "MotorPool/Area Harness")]
	protected int m_iBatchSize;

	protected MP_PadVehicleSpawnComponent m_Spawner;
	protected ref array<ref MP_AreaVehicleResult> m_aSpawned = {};
	protected int m_iStage;
	protected ref array<string> m_aQueued = {};
	protected int m_iQueuedCommitted;
	protected int m_iBeforeRelease;
	protected int m_iAfterCancellation;
	protected IEntity m_Borrowed;
	protected ref array<IEntity> m_aBaseline = {};
	protected ref array<string> m_aReleased = {};
	protected ref array<string> m_aColdSpawns = {};

	override string ValidationSuite() { return "area"; }

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!Replication.IsServer())
			return;
		m_Spawner = MP_PadVehicleSpawnComponent.Cast(GetGameMode().FindComponent(MP_PadVehicleSpawnComponent));
		if (!m_Spawner)
		{
			RecordHost("spawner_available", false);
			FinishPeerValidation();
			return;
		}
		m_Spawner.GetOnPadVehicleSpawned().Insert(OnQueuedVehicle);
		GetGame().GetCallqueue().CallLater(WaitForPlayers, 1000, true);
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(WaitForPlayers);
		GetGame().GetCallqueue().Remove(RunStage);
		GetGame().GetCallqueue().Remove(VerifyStage);
		if (m_Spawner)
			m_Spawner.GetOnPadVehicleSpawned().Remove(OnQueuedVehicle);
		super.OnDelete(owner);
	}

	protected void WaitForPlayers()
	{
		if (!m_Spawner || m_Spawner.GetSpawnAreaCount() == 0 || GetGame().GetPlayerManager().GetPlayerCount() < m_iRequiredPlayers)
			return;
		GetGame().GetCallqueue().Remove(WaitForPlayers);
		m_aBaseline.Copy(Census());
		GetGame().GetCallqueue().CallLater(RunStage, 5000, false);
	}

	protected array<ref MP_AreaVehicleRequest> MakeBatch(int count, bool startEngine = true)
	{
		array<ref MP_AreaVehicleRequest> requests = {};
		for (int index = 0; index < count; index++)
		{
			MP_AreaVehicleRequest request = new MP_AreaVehicleRequest();
			request.m_sTeamKey = "US";
			request.m_bAIControlled = true;
			request.m_bStartEngine = startEngine;
			requests.Insert(request);
		}
		return requests;
	}

	protected void SpawnBatch(string areaKey, int count, bool expectedSuccess = true, bool startEngine = true)
	{
		array<ref MP_AreaVehicleResult> results;
		string reason;
		bool success = m_Spawner.TrySpawnAreaBatch(areaKey, MakeBatch(count, startEngine), results, reason);
		PrintFormat("MOTORPOOL_AREA_HARNESS stage=%1 area=%2 requested=%3 success=%4 returned=%5 reason=%6", m_iStage, areaKey, count, success, results.Count(), reason);
		if (expectedSuccess)
			RecordHost("batch_" + areaKey + "_" + count, success && results.Count() == count, reason);
		else
			RecordHost("oversized_batch_rejected", !success && results.IsEmpty() && reason.StartsWith("batch_does_not_fit_"), reason);
		foreach (MP_AreaVehicleResult result : results)
		{
			m_aSpawned.Insert(result);
			if (!startEngine) m_aColdSpawns.Insert(result.m_sSpawnKey);
		}
	}

	protected void RunStage()
	{
		if (m_iStage == 0)
		{
			SpawnBatch("obstacles", m_iBatchSize, startEngine: false);
			// Same-frame requests must see the first batch's reserved space even
			// before physics has indexed its new bodies.
			SpawnBatch("obstacles", 2);
		}
		else if (m_iStage == 1)
		{
			SpawnBatch("obstacles", 128, false);
			ExerciseRollback();
		}
		else if (m_iStage == 2)
		{
			if (!m_aSpawned.IsEmpty())
				Release(m_aSpawned[0].m_sSpawnKey);
			SpawnBatch("obstacles", 3);
			SpawnBatch("beach", 4);
			SpawnBatch("shore", 2);
		}
		else if (m_iStage == 3)
		{
			foreach (MP_AreaVehicleRequest request : MakeBatch(32))
			{
				string key;
				if (m_Spawner.QueueAreaVehicle("obstacles", request, key))
					m_aQueued.Insert(key);
			}
			PrintFormat("MOTORPOOL_AREA_HARNESS queued=%1", m_aQueued.Count());
			RecordHost("queue_accepts_requests", m_aQueued.Count() == 32);
		}
		else if (m_iStage == 4)
		{
			int waiting;
			foreach (string key : m_aQueued)
			{
				if (m_Spawner.IsWaitingForAreaCapacity(key))
					waiting++;
			}
			m_iBeforeRelease = m_iQueuedCommitted;
			PrintFormat("MOTORPOOL_AREA_HARNESS before_release committed=%1 waiting=%2", m_iBeforeRelease, waiting);
			array<string> releaseKeys = {};
			foreach (MP_AreaVehicleResult result : m_aSpawned)
			{
				if (result.m_sSpawnKey.StartsWith("obstacles:"))
					releaseKeys.Insert(result.m_sSpawnKey);
			}
			foreach (string key : releaseKeys) Release(key);
		}
		else
		{
			PrintFormat("MOTORPOOL_AREA_HARNESS queue_recovered before=%1 after=%2 progressed=%3",
				m_iBeforeRelease, m_iQueuedCommitted, m_iQueuedCommitted > m_iBeforeRelease);
			foreach (string key : m_aQueued)
			{
				if (m_Spawner.IsAreaRequestPending(key))
					Release(key);
			}
			int ready;
			int alive;
			foreach (MP_AreaVehicleResult result : m_aSpawned)
			{
				if (result.m_Vehicle && !result.m_Vehicle.IsDeleted())
					alive++;
				if (m_Spawner.IsPadReady(result.m_sSpawnKey))
					ready++;
			}
			PrintFormat("MOTORPOOL_AREA_HARNESS cancellation_started alive=%1 ready=%2", alive, ready);
			m_iAfterCancellation = m_iQueuedCommitted;
		}
		GetGame().GetCallqueue().CallLater(VerifyStage, m_iStageDelayMs, false);
	}

	protected void Release(string key)
	{
		if (!m_aReleased.Contains(key)) m_aReleased.Insert(key);
		m_Spawner.ReleasePadSet(key);
	}

	protected void VerifyStage()
	{
		array<IEntity> expected = {};
		foreach (IEntity baseline : m_aBaseline)
			if (baseline && !baseline.IsDeleted()) expected.Insert(baseline);
		foreach (MP_AreaVehicleResult result : m_aSpawned)
		{
			bool alive = result.m_Vehicle && !result.m_Vehicle.IsDeleted();
			if (m_aReleased.Contains(result.m_sSpawnKey))
			{
				RecordHost("released_" + result.m_sSpawnKey, !alive);
				continue;
			}
			RecordHost("alive_" + result.m_sSpawnKey, MP_VehicleCrew.IsAlive(result.m_Vehicle));
			if (!alive) continue;
			expected.Insert(result.m_Vehicle);
			CarControllerComponent controller = CarControllerComponent.Cast(result.m_Vehicle.FindComponent(CarControllerComponent));
			RecordHost("ready_" + result.m_sSpawnKey, m_Spawner.IsPadReady(result.m_sSpawnKey));
			RecordHost("engine_" + result.m_sSpawnKey, controller && controller.IsEngineOn() != m_aColdSpawns.Contains(result.m_sSpawnKey));
			array<IEntity> crew = {};
			bool seated = m_Spawner.GetPadCrew(result.m_sSpawnKey, crew) > 0;
			foreach (IEntity member : crew)
			{
				expected.Insert(member);
				SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(member.FindComponent(SCR_CompartmentAccessComponent));
				if (!MP_VehicleCrew.IsAlive(member) || !access || access.GetVehicle() != result.m_Vehicle)
				{
					seated = false;
					LogCrewSeatingFailure(result, member, access);
				}
			}
			RecordHost("crew_seated_" + result.m_sSpawnKey, seated, "crew=" + crew.Count());
		}
		if (m_iStage >= 1)
		{
			bool borrowedAlive = m_Borrowed && !m_Borrowed.IsDeleted();
			RecordHost("rollback_borrowed_actor_survives", borrowedAlive);
			if (borrowedAlive)
			{
				expected.Insert(m_Borrowed);
				SCR_CompartmentAccessComponent borrowedAccess = SCR_CompartmentAccessComponent.Cast(m_Borrowed.FindComponent(SCR_CompartmentAccessComponent));
				RecordHost("rollback_borrowed_actor_on_foot", borrowedAccess && !borrowedAccess.GetVehicle());
			}
		}
		array<IEntity> actual = Census();
		bool exact = actual.Count() == expected.Count();
		foreach (IEntity actor : actual)
			if (!expected.Contains(actor)) exact = false;
		RecordHost("no_untracked_actors_stage_" + m_iStage, exact, string.Format("expected=%1 actual=%2", expected.Count(), actual.Count()));
		if (m_iStage == 3)
		{
			int waiting;
			foreach (string key : m_aQueued)
				if (m_Spawner.IsWaitingForAreaCapacity(key)) waiting++;
			RecordHost("queue_partially_commits", m_iQueuedCommitted > 0 && m_iQueuedCommitted < m_aQueued.Count());
			RecordHost("queue_defers_for_capacity", waiting > 0);
		}
		if (m_iStage == 4) RecordHost("queue_recovers_after_release", m_iQueuedCommitted > m_iBeforeRelease);
		if (m_iStage == 5)
		{
			bool cancelled = true;
			foreach (string key : m_aQueued)
				if (m_Spawner.IsAreaRequestPending(key)) cancelled = false;
			RecordHost("no_pending_requests_after_cancel", cancelled);
			RecordHost("cancelled_requests_stay_cancelled", m_iQueuedCommitted == m_iAfterCancellation);
		}
		BeginPeerCheckpoint("stage_" + m_iStage);
	}

	protected void LogCrewSeatingFailure(MP_AreaVehicleResult result, IEntity member, SCR_CompartmentAccessComponent access)
	{
		CharacterControllerComponent controller = CharacterControllerComponent.Cast(member.FindComponent(CharacterControllerComponent));
		string lifeState = "missing_controller";
		if (controller) lifeState = typename.EnumToString(ECharacterLifeState, controller.GetLifeState());
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(member);
		AIControlComponent control = AIControlComponent.Cast(member.FindComponent(AIControlComponent));
		AIAgent agent;
		if (control) agent = control.GetControlAIAgent();
		int lod = -1;
		if (agent) lod = agent.GetLOD();
		PrintFormat("MOTORPOOL_AREA_HARNESS event=crew_state key=%1 member=%2 alive=%3 life=%4 destroyed=%5 ai_active=%6 ai_lod=%7 position=%8",
			result.m_sSpawnKey, ActorId(member), MP_VehicleCrew.IsAlive(member), lifeState,
			damage && damage.IsDestroyed(), control && control.IsAIActivated(), lod, member.GetOrigin());

		BaseCompartmentSlot seat;
		IEntity actualVehicle, seatOwner, seatOccupant, pilotOccupant;
		if (access)
		{
			seat = access.GetCompartment();
			actualVehicle = access.GetVehicle();
		}
		if (seat)
		{
			seatOwner = seat.GetOwner();
			seatOccupant = seat.GetOccupant();
		}
		BaseCompartmentSlot pilot = MP_VehicleCrew.PilotSeat(result.m_Vehicle);
		if (pilot) pilotOccupant = pilot.GetOccupant();
		PrintFormat("MOTORPOOL_AREA_HARNESS event=crew_seat key=%1 member=%2 expected_vehicle=%3 get_vehicle=%4 seat_owner=%5 seat_occupant=%6 pilot_occupant=%7 getting_in=%8 getting_out=%9",
			result.m_sSpawnKey, ActorId(member), ActorId(result.m_Vehicle), ActorId(actualVehicle),
			ActorId(seatOwner), ActorId(seatOccupant), ActorId(pilotOccupant), access && access.IsGettingIn(), access && access.IsGettingOut());
	}

	override protected void OnPeerCheckpointFinished()
	{
		if (m_iStage == 5) FinishPeerValidation();
		else
		{
			m_iStage++;
			RunStage();
		}
	}

	protected void OnQueuedVehicle(string key, IEntity vehicle)
	{
		m_iQueuedCommitted++;
		MP_AreaVehicleResult result = new MP_AreaVehicleResult();
		result.m_sSpawnKey = key;
		result.m_Vehicle = vehicle;
		m_aSpawned.Insert(result);
	}

	protected void ExerciseRollback()
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = Vector(4772, 28, 11025);
		IEntity standIn = GetGame().SpawnEntityPrefab(Resource.Load("{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et"), GetGame().GetWorld(), params);
		RecordHost("rollback_borrowed_actor_created", standIn != null);
		if (!standIn)
			return;
		m_Borrowed = standIn;
		vector before = standIn.GetOrigin();
		array<ref MP_AreaVehicleRequest> requests = MakeBatch(2);
		requests[0].m_aOccupants.Insert(standIn);
		// Valid resource, invalid occupant: force creation failure after the
		// first vehicle and its seats have been staged.
		requests[1].m_aOccupantPrefabs.Insert("{038844285FEE0D7A}Prefabs/Rocks/Granite/GraniteStone_01.et");
		array<ref MP_AreaVehicleResult> results;
		string reason;
		Print("MP_VALIDATION suite=area peer=host event=rollback_begin");
		bool success = m_Spawner.TrySpawnAreaBatch("obstacles", requests, results, reason);
		Print("MP_VALIDATION suite=area peer=host event=rollback_end");
		bool borrowedAlive = standIn && !standIn.IsDeleted();
		SCR_CompartmentAccessComponent access;
		if (borrowedAlive) access = SCR_CompartmentAccessComponent.Cast(standIn.FindComponent(SCR_CompartmentAccessComponent));
		RecordHost("rollback_rejects_entire_batch", !success && results.IsEmpty() && reason == "batch_materialization_failed", reason);
		RecordHost("rollback_preserves_borrowed_actor", borrowedAlive && access && !access.GetVehicle() && before == standIn.GetOrigin());
		PrintFormat("MOTORPOOL_AREA_HARNESS rollback success=%1 returned=%2 reason=%3", success, results.Count(), reason);
	}
}
