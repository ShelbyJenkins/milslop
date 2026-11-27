[ComponentEditorProps(category: "GameScripted/MotorPool/Testing", description: "Exercises respawning pads after two players connect and requires both peers to verify the replicated actors.")]
class MP_RespawnPadTestHarnessComponentClass : MP_PeerValidationComponentClass
{
}

class MP_RespawnPadTestHarnessComponent : MP_PeerValidationComponent
{
	protected MP_PadVehicleSpawnComponent m_Spawner;
	protected IEntity m_Vehicle;
	protected IEntity m_Driver;
	protected SCR_AIGroup m_Group;
	protected ref MP_VehicleCleanup m_Cleanup = new MP_VehicleCleanup();
	protected IEntity m_CleanupVehicle;
	protected IEntity m_CleanupDriver;
	protected SCR_AIGroup m_CleanupGroup;
	protected IEntity m_Blocker;
	protected IEntity m_RemovedGroupVehicle;
	protected vector m_vPadTransform[4];
	protected int m_iSerial;
	protected int m_iWaterSerial;
	protected IEntity m_WaterVehicle;
	protected string m_sWaterMove;
	protected float m_fWaterMovedMs;
	protected float m_fStageDueMs;
	protected int m_iStage;
	protected int m_iFailures;
	protected ref array<string> m_aKeys = {"respawn-fixed", "respawn-random", "respawn-water", "respawn-second"};
	protected ref array<ResourceName> m_aRandomPrefabs = {};
	protected bool m_bInitialCheckpoint;
	protected bool m_bFinishing;

	override string ValidationSuite() { return "respawn"; }

	override protected bool IsPeerCheckpointReady(out string reason)
	{
		if (m_bFinishing) return true;
		foreach (string key : m_aKeys)
		{
			if (m_Spawner.IsPadReady(key)) continue;
			reason = "pad_not_ready key=" + key;
			return false;
		}
		return true;
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (Replication.IsServer())
		{
			m_Spawner = MP_PadVehicleSpawnComponent.Cast(GetGameMode().FindComponent(MP_PadVehicleSpawnComponent));
			if (!m_Spawner)
			{
				RecordHost("spawner_available", false);
				FinishPeerValidation();
				return;
			}
			GetGame().GetCallqueue().CallLater(WaitForPlayers, 1000, true);
		}
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(WaitForPlayers);
		GetGame().GetCallqueue().Remove(RunStage);
		super.OnDelete(owner);
	}

	protected void WaitForPlayers()
	{
		if (GetGame().GetPlayerManager().GetPlayerCount() < 2)
			return;
		if (!m_Blocker)
		{
			m_Blocker = GetGame().GetWorld().FindEntityByName("MP_Respawn_Blocker");
			Check("authored_vehicle_blocks_initial_spawn", m_Blocker && m_Blocker.IsLoaded() && !m_Spawner.GetPadVehicle("respawn-fixed"));
			// The spawner's named root is the first pad group; this root joins it.
			bool added = m_Spawner.AddPadRoot(GetGame().GetWorld().FindEntityByName("MP_RespawnSecondRoot"));
			Check("second_group_added", added);
			if (!m_Blocker || !added)
			{
				GetGame().GetCallqueue().Remove(WaitForPlayers);
				Finish();
				return;
			}
			Check("engine_start_request_accepted", m_Spawner.RequestPadVehicle("respawn-second", startEngine: true));
			MoveVehicle(m_Blocker, m_Blocker.GetOrigin() + Vector(0, 0, -50));
		}
		foreach (string key : m_aKeys)
		{
			if (!m_Spawner.GetPadVehicle(key))
				return;
		}
		GetGame().GetCallqueue().Remove(WaitForPlayers);
		m_Vehicle = m_Spawner.GetPadVehicle("respawn-fixed");
		m_Vehicle.GetWorldTransform(m_vPadTransform);
		m_iSerial = m_Spawner.GetPadSerial("respawn-fixed");
		Print("MOTORPOOL_RESPAWN_HARNESS event=started players=2");
		m_bInitialCheckpoint = true;
		BeginPeerCheckpoint("initial_roster");
	}

	protected void Check(string name, bool passed)
	{
		if (!passed)
			m_iFailures++;
		PrintFormat("MOTORPOOL_RESPAWN_HARNESS check=%1 passed=%2 stage=%3", name, passed, m_iStage);
		RecordHost(name, passed);
	}

	protected void MoveVehicle(IEntity vehicle, vector position)
	{
		if (!vehicle || vehicle.IsDeleted())
			return;
		vector previous = vehicle.GetOrigin();
		vector transform[4];
		vehicle.GetWorldTransform(transform);
		transform[3] = position;
		BaseGameEntity.Cast(vehicle).Teleport(transform);
		Physics physics = vehicle.GetPhysics();
		if (physics)
		{
			physics.SetVelocity(vector.Zero);
			physics.SetAngularVelocity(vector.Zero);
			physics.SetActive(ActiveState.ACTIVE);
		}
		RplComponent.Cast(vehicle.FindComponent(RplComponent)).ForceNodeMovement(previous);
	}

	protected void Wreck(IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted())
			return;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(vehicle);
		if (damage)
			damage.Kill(Instigator.CreateInstigator(null));
	}

	protected void ScheduleStage(int delayMs)
	{
		m_fStageDueMs = GetGame().GetWorld().GetWorldTime() + delayMs;
		GetGame().GetCallqueue().CallLater(RunStage, delayMs, false);
	}

	protected void RunStage()
	{
		// Production timers use world time; the game call queue only wakes this check.
		int remainingMs = Math.Ceil(m_fStageDueMs - GetGame().GetWorld().GetWorldTime());
		if (remainingMs > 0)
		{
			GetGame().GetCallqueue().CallLater(RunStage, remainingMs, false);
			return;
		}
		// Judge the authored deadlines before waiting for peer observations.
		// The next timed action starts only after the checkpoint has closed.
		IEntity current = m_Spawner.GetPadVehicle("respawn-fixed");
		if (m_iStage == 3)
		{
			Check("continuous_vacancy_replaces", current && m_Spawner.GetPadSerial("respawn-fixed") != m_iSerial);
			Check("replacement_engine_off", current && !MP_VehicleActivity.IsEngineOn(current));
			Check("departed_vehicle_preserved", m_Vehicle && !m_Vehicle.IsDeleted());
			if (!m_Vehicle || m_Vehicle.IsDeleted()) { Finish(); return; }
		}
		else if (m_iStage == 4)
			Check("wreck_replaces", current && m_Spawner.GetPadSerial("respawn-fixed") != m_iSerial);
		else if (m_iStage == 5)
		{
			Check("living_occupant_protected", current == m_Vehicle && m_Driver && !m_Driver.IsDeleted());
			Check("driver_starts_engine", current && MP_VehicleActivity.IsEngineOn(current));
			m_Cleanup.Check(m_Spawner, 0, 15, 0.5);
			Check("overflow_living_occupant_protected", m_CleanupVehicle && !m_CleanupVehicle.IsDeleted());
		}
		else if (m_iStage == 6)
		{
			Check("abandoned_replaces", current && m_Spawner.GetPadSerial("respawn-fixed") != m_iSerial);
			Check("abandoned_vehicle_removed", !m_Vehicle || m_Vehicle.IsDeleted());
			m_Cleanup.Check(m_Spawner, 0, 15, 0.5);
			Check("overflow_abandoned_removed", !m_CleanupVehicle || m_CleanupVehicle.IsDeleted());
		}
		else if (m_iStage == 7)
		{
			IEntity water = m_Spawner.GetPadVehicle("respawn-water");
			Check("water_wreck_replaces", water && m_Spawner.GetPadSerial("respawn-water") != m_iWaterSerial);
			if (!water) { Finish(); return; }
		}
		else if (m_iStage == 8)
		{
			IEntity water = m_Spawner.GetPadVehicle("respawn-water");
			bool replaced = water && m_Spawner.GetPadSerial("respawn-water") != m_iWaterSerial;
			if (!replaced)
			{
				Print(m_sWaterMove);
				PrintFormat("MOTORPOOL_RESPAWN_HARNESS event=water_vacancy_failure elapsed_world_ms=%1 previous_serial=%2 moved_id=%3 moved_vehicle=%4 current_serial=%5 current_id=%6 current_vehicle=%7",
					GetGame().GetWorld().GetWorldTime() - m_fWaterMovedMs, m_iWaterSerial, ActorId(m_WaterVehicle), m_WaterVehicle,
					m_Spawner.GetPadSerial("respawn-water"), ActorId(water), water);
			}
			Check("water_vacancy_replaces", replaced);
		}
		else if (m_iStage == 11)
		{
			Check("queued_restock_recovers", current != null);
			if (!current) { Finish(); return; }
		}
		else if (m_iStage == 13)
		{
			Check("round_preserves_departed_occupant", m_Vehicle && m_Driver && MP_VehicleCrew.IsAlive(m_Driver));
			Check("round_restocks_pad", current && current != m_Vehicle);
		}
		else if (m_iStage == 14)
		{
			Check("removed_group_vehicle_cleared", !m_RemovedGroupVehicle || m_RemovedGroupVehicle.IsDeleted());
			Check("remaining_group_restocks", m_Spawner.GetPadVehicle("respawn-second") && m_Spawner.GetPadSerial("respawn-second") != m_iSerial);
			Check("automatic_restock_engine_off", !MP_VehicleActivity.IsEngineOn(m_Spawner.GetPadVehicle("respawn-second")));
			Finish();
			return;
		}
		else
		{
			ApplyStage();
			return;
		}
		BeginPeerCheckpoint("stage_" + m_iStage);
	}

	override protected void OnPeerCheckpointFinished()
	{
		if (m_bFinishing)
		{
			PrintFormat("MOTORPOOL_RESPAWN_HARNESS event=finished failures=%1", m_iFailures);
			FinishPeerValidation();
		}
		else if (m_bInitialCheckpoint)
		{
			m_bInitialCheckpoint = false;
			ScheduleStage(17000);
		}
		else ApplyStage();
	}

	protected void ApplyStage()
	{
		int delay = 2000;
		IEntity current = m_Spawner.GetPadVehicle("respawn-fixed");
		if (m_iStage == 0)
		{
			Check("untouched_vehicle_stays", current == m_Vehicle);
			Check("requested_engine_running", MP_VehicleActivity.IsEngineOn(m_Spawner.GetPadVehicle("respawn-second")));
			array<IEntity> crew = {};
			foreach (string key : m_aKeys)
			{
				if (key != "respawn-second")
					Check("stock_engine_off_" + key, !MP_VehicleActivity.IsEngineOn(m_Spawner.GetPadVehicle(key)));
				Check("uncrewed_" + key, m_Spawner.GetPadCrew(key, crew) == 0);
			}
			MoveVehicle(m_Vehicle, m_vPadTransform[3] + Vector(-35, 0, 0));
			delay = 3000;
		}
		else if (m_iStage == 1)
		{
			Check("vacancy_waits", current == m_Vehicle);
			MoveVehicle(m_Vehicle, m_vPadTransform[3]);
			delay = 3000;
		}
		else if (m_iStage == 2)
		{
			Check("return_resets_vacancy", current == m_Vehicle);
			MoveVehicle(m_Vehicle, m_vPadTransform[3] + Vector(-35, 0, 0));
			delay = 6500;
		}
		else if (m_iStage == 3)
		{
			m_CleanupVehicle = m_Vehicle;
			m_Cleanup.Track(Vehicle.Cast(m_CleanupVehicle), false);
			m_Cleanup.Check(m_Spawner, 0, 15, 0.5);
			Check("overflow_initial_grace", m_CleanupVehicle && !m_CleanupVehicle.IsDeleted());
			m_iSerial = m_Spawner.GetPadSerial("respawn-fixed");
			Wreck(current);
			delay = 12500;
		}
		else if (m_iStage == 4)
		{
			m_Vehicle = current;
			m_Driver = m_Spawner.SeatDriver(current, m_Group);
			Check("living_driver_boarded", m_Driver != null);
			m_CleanupDriver = m_Spawner.SeatDriver(m_CleanupVehicle, m_CleanupGroup);
			Check("overflow_driver_boarded", m_CleanupDriver != null);
			delay = 17000;
		}
		else if (m_iStage == 5)
		{
			if (m_CleanupDriver)
				SCR_EntityHelper.DeleteEntityAndChildren(m_CleanupDriver);
			if (m_CleanupGroup)
				SCR_EntityHelper.DeleteEntityAndChildren(m_CleanupGroup);
			m_Cleanup.Check(m_Spawner, 0, 15, 0.5);
			Check("overflow_exit_restarts_grace", m_CleanupVehicle && !m_CleanupVehicle.IsDeleted());
			if (m_Driver)
				SCR_EntityHelper.DeleteEntityAndChildren(m_Driver);
			if (m_Group)
				SCR_EntityHelper.DeleteEntityAndChildren(m_Group);
			m_iSerial = m_Spawner.GetPadSerial("respawn-fixed");
			delay = 23000;
		}
		else if (m_iStage == 6)
		{
			m_iWaterSerial = m_Spawner.GetPadSerial("respawn-water");
			Wreck(m_Spawner.GetPadVehicle("respawn-water"));
			delay = 12500;
		}
		else if (m_iStage == 7)
		{
			IEntity water = m_Spawner.GetPadVehicle("respawn-water");
			m_iWaterSerial = m_Spawner.GetPadSerial("respawn-water");
			m_WaterVehicle = water;
			vector previous = water.GetOrigin();
			vector target = previous + Vector(0, 0, 40);
			m_fWaterMovedMs = GetGame().GetWorld().GetWorldTime();
			MoveVehicle(water, target);
			m_sWaterMove = string.Format("MOTORPOOL_RESPAWN_HARNESS event=water_move id=%1 serial=%2 before=%3 target=%4 after=%5 world_ms=%6",
				ActorId(water), m_iWaterSerial, previous, target, water.GetOrigin(), m_fWaterMovedMs);
			delay = 6500;
		}
		else if (m_iStage == 8)
		{
			m_Vehicle = current;
			MoveVehicle(m_Vehicle, m_vPadTransform[3] + Vector(35, 0, 0));
			MoveVehicle(m_Blocker, m_vPadTransform[3]);
			MP_RespawningVehicleComponent respawn = MP_RespawningVehicleComponent.Cast(m_Spawner.GetPadEntity("respawn-fixed").FindComponent(MP_RespawningVehicleComponent));
			respawn.OnRequested("empty");
			Check("blocked_restock_queued", m_Spawner.TryRequestPadVehicle("respawn-fixed") == MP_EPadRequestStatus.ACCEPTED);
			delay = 3000;
		}
		else if (m_iStage == 9)
		{
			Check("queued_restock_waits_for_blocker", !current);
			MoveVehicle(m_Blocker, m_vPadTransform[3] + Vector(0, 0, -50));
			delay = 3000;
		}
		else if (m_iStage == 10)
		{
			Check("queued_restock_restarts_vacancy_timer", !current);
			delay = 3500;
		}
		else if (m_iStage == 11)
		{
			m_Vehicle = current;
			m_Driver = m_Spawner.SeatDriver(current, m_Group);
			MoveVehicle(current, m_vPadTransform[3] + Vector(-35, 0, 0));
			delay = 1000;
		}
		else if (m_iStage == 12)
		{
			Check("round_driver_seated", MP_VehicleCrew.IsPilotSeated(m_Vehicle, m_Driver));
			Check("round_started", m_Spawner.StartRound());
			Check("round_preserves_departed_vehicle", m_Vehicle && !m_Vehicle.IsDeleted());
			delay = 6500;
		}
		else if (m_iStage == 13)
		{
			MP_VehicleCrew.DeleteOwnedCrew(m_Driver, m_Group);
		}

		IEntity randomVehicle = m_Spawner.GetPadVehicle("respawn-random");
		if (randomVehicle)
		{
			ResourceName prefab = randomVehicle.GetPrefabData().GetPrefabName();
			if (!m_aRandomPrefabs.Contains(prefab))
				m_aRandomPrefabs.Insert(prefab);
		}
		if (m_iStage == 13)
		{
			bool choicesValid = !m_aRandomPrefabs.IsEmpty();
			foreach (ResourceName prefab : m_aRandomPrefabs)
			{
				if (prefab != "{86D830868F026D54}Prefabs/Vehicles/Wheeled/M151A2/M151A2_MERDC.et"
					&& prefab != "{AF0578D66D51946B}Prefabs/Vehicles/Wheeled/M998/M998_covered_MERDC.et")
					choicesValid = false;
			}
			Check("random_choices_valid", choicesValid);
			// Removing the group that started first leaves the other group serving.
			m_RemovedGroupVehicle = current;
			IEntity second = m_Spawner.GetPadVehicle("respawn-second");
			m_Spawner.RemovePadRoot(GetGame().GetWorld().FindEntityByName("MP_RespawnRoot"));
			Check("first_group_removed", m_Spawner.GetPadCount() == 1 && m_Spawner.GetPadKeyAt(0) == "respawn-second");
			Check("remaining_group_keeps_vehicle", second && !second.IsDeleted() && m_Spawner.GetPadVehicle("respawn-second") == second);
			m_iSerial = m_Spawner.GetPadSerial("respawn-second");
			Wreck(second);
			delay = 12500;
		}
		if (m_iStage < 8)
			Wreck(randomVehicle);
		m_iStage++;
		ScheduleStage(delay);
	}

	protected void Finish()
	{
		m_bFinishing = true;
		GetGame().GetCallqueue().Remove(WaitForPlayers);
		GetGame().GetCallqueue().Remove(RunStage);
		BeginPeerCheckpoint("final_cleanup");
	}
}
