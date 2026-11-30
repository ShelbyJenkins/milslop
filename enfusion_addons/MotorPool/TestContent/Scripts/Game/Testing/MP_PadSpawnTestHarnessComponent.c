// Exercises pad spawning, seating, reclamation and round cleanup through the
// public API. The harness acts as the consuming game mode and owns vehicles
// after they leave their pads.
class MP_PadHarnessRecord
{
	string m_sPadKey;
	int m_iServedSerial;
	bool m_bWantsVehicle;
	float m_fRespawnAtMs;
	float m_fAutoKillAtMs;
	float m_fWreckAtMs;
	float m_fAfkRequestAtMs;
	// The last set this pad served. The spawner lets go of a set once it leaves
	// the pad, so the harness keeps its own references to watch the crew.
	IEntity m_Vehicle;
	SCR_AIGroup m_Group;
	ref array<IEntity> m_aCrew = {};
	// The character seated on this pad in place of a player, replaced once a new
	// round removes it with its vehicle.
	IEntity m_StandIn;

	void MP_PadHarnessRecord(string padKey)
	{
		m_sPadKey = padKey;
	}
}

[ComponentEditorProps(category: "GameScripted/MotorPool/Testing", description: "Test-only loop that sends pad crews away or leaves them on their pads to be wrecked or treated as AFK, kills them on a timer, requests replacements, and starts new rounds. Not shipping behaviour.")]
class MP_PadSpawnTestHarnessComponentClass : SCR_BaseGameModeComponentClass
{
}

class MP_PadSpawnTestHarnessComponent : SCR_BaseGameModeComponent
{
	protected static const int READY_RETRY_MS = 500;
	protected static const int READY_MAX_ATTEMPTS = 60;
	// Far enough to the side of a pad that a stand-in is outside any slot's box.
	protected static const float STAND_IN_OFFSET_M = 15;

	[Attribute("0", UIWidgets.CheckBox, "Run the unattended pad exercise.", category: "MotorPool/Pad Spawn Harness")]
	protected bool m_bEnabled;

	[Attribute("0 0 0 0", UIWidgets.ColorPicker, "Requested vehicle color. Alpha zero keeps the prefab appearance. The base color component stores it; visible recoloring requires a vehicle adapter.", category: "MotorPool/Pad Spawn Harness")]
	protected ref Color m_VehicleColor;

	[Attribute("", UIWidgets.EditBox, "World entity the crews drive to. Leave empty to leave them parked.", category: "MotorPool/Pad Spawn Harness")]
	protected string m_sDriveDestinationEntityName;

	[Attribute("{750A8D1695BD6998}Prefabs/AI/Waypoints/AIWaypoint_Move.et", UIWidgets.ResourceNamePicker, "Waypoint that sends the crew off the pad.", "et", category: "MotorPool/Pad Spawn Harness")]
	protected ResourceName m_rDriveWaypointPrefab;

	[Attribute("25", UIWidgets.EditBox, "Completion radius of the drive waypoint, in metres.", "5 200 5", category: "MotorPool/Pad Spawn Harness")]
	protected float m_fWaypointCompletionRadius;

	[Attribute("10000", UIWidgets.EditBox, "Delay between losing a crew and requesting its replacement, in milliseconds.", "0 120000 500", category: "MotorPool/Pad Spawn Harness")]
	protected int m_iRespawnDelayMs;

	[Attribute("1000", UIWidgets.EditBox, "Interval between pad occupancy checks, in milliseconds.", "250 10000 250", category: "MotorPool/Pad Spawn Harness")]
	protected int m_iMonitorIntervalMs;

	[Attribute("0", UIWidgets.EditBox, "Kill every crew this long after it spawns, exercising the replacement path. Zero disables it.", "0 600000 1000", category: "MotorPool/Pad Spawn Harness")]
	protected int m_iAutoKillDelayMs;

	[Attribute("0", UIWidgets.EditBox, "Log each live set's distance from its pad this often, in milliseconds. Zero disables it.", "0 60000 1000", category: "MotorPool/Pad Spawn Harness")]
	protected int m_iHeartbeatIntervalMs;

	[Attribute("0", UIWidgets.EditBox, "Start a new round this long after the last one, exercising the pad reset and refill. Zero disables it.", "0 3600000 1000", category: "MotorPool/Pad Spawn Harness")]
	protected int m_iRoundLengthMs;

	[Attribute("0", UIWidgets.EditBox, "Keep each served vehicle on its pad and destroy it with its crew this long after it spawns, exercising wreck clearing. Zero disables it.", "0 600000 1000", category: "MotorPool/Pad Spawn Harness")]
	protected int m_iWreckOnPadDelayMs;

	[Attribute("0", UIWidgets.EditBox, "Keep each served vehicle parked on its pad with its crew and ask for the pad again this long after it spawns, exercising AFK removal. Zero disables it.", "0 600000 1000", category: "MotorPool/Pad Spawn Harness")]
	protected int m_iAfkRequestDelayMs;

	[Attribute("0", UIWidgets.CheckBox, "Seat each player as the driver of a vehicle on their own pad, one pad per player, again after every respawn.", category: "MotorPool/Pad Spawn Harness")]
	protected bool m_bSeatPlayers;

	[Attribute("", UIWidgets.EditBox, "Optional exact pad key for a single-player seating check. Empty distributes players across pads.", category: "MotorPool/Pad Spawn Harness")]
	protected string m_sPlayerPadKey;

	[Attribute("", UIWidgets.ResourceNamePicker, "Character spawned on foot beside each pad and seated as the driver of a new vehicle there, the way Seat Players seats a player, so seating runs without one. Leave empty to seat none.", "et", category: "MotorPool/Pad Spawn Harness")]
	protected ResourceName m_rStandInPrefab;

	protected bool m_bRunning;
	protected int m_iReadyAttempts;
	protected int m_iLostSets;
	protected float m_fNextHeartbeatAtMs;
	protected float m_fNextRoundAtMs;
	// Every crew member, group and vehicle handed over this round, in deletion
	// order.
	protected ref array<IEntity> m_aRoundEntities = {};
	// Player bodies already sent to a pad; a respawned player has a new body.
	protected ref array<IEntity> m_aSeatedBodies = {};
	protected ref Resource m_WaypointResource;
	protected IEntity m_DriveDestination;
	protected MP_PadVehicleSpawnComponent m_Spawner;
	protected ref array<ref MP_PadHarnessRecord> m_aRecords = {};

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!m_bEnabled || !Replication.IsServer())
			return;

		m_Spawner = MP_PadVehicleSpawnComponent.Cast(
			GetGameMode().FindComponent(MP_PadVehicleSpawnComponent)
		);
		if (m_Spawner)
			m_Spawner.GetOnPadVehicleSpawned().Insert(OnPadVehicleSpawned);

		m_bRunning = true;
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
		super.OnDelete(owner);
	}

	protected void Shutdown()
	{
		if (!m_bRunning)
			return;

		m_bRunning = false;
		GetGame().GetCallqueue().Remove(InitializeWhenReady);
		GetGame().GetCallqueue().Remove(Tick);
		if (m_Spawner)
			m_Spawner.GetOnPadVehicleSpawned().Remove(OnPadVehicleSpawned);
	}

	protected void InitializeWhenReady()
	{
		if (!m_bRunning)
			return;

		if (!m_Spawner || m_Spawner.GetPadCount() == 0)
		{
			m_iReadyAttempts++;
			if (m_iReadyAttempts < READY_MAX_ATTEMPTS)
			{
				GetGame().GetCallqueue().CallLater(InitializeWhenReady, READY_RETRY_MS, false);
				return;
			}

			Print(
				"MOTORPOOL_HARNESS event=start_failed reason=spawner_unavailable",
				LogLevel.ERROR
			);
			m_bRunning = false;
			return;
		}

		BaseWorld world = GetGame().GetWorld();
		if (world && !m_sDriveDestinationEntityName.IsEmpty())
			m_DriveDestination = world.FindEntityByName(m_sDriveDestinationEntityName);

		m_WaypointResource = Resource.Load(m_rDriveWaypointPrefab);
		if (m_WaypointResource && !m_WaypointResource.IsValid())
			m_WaypointResource = null;

		for (int index = 0; index < m_Spawner.GetPadCount(); index++)
		{
			MP_PadHarnessRecord record = new MP_PadHarnessRecord(m_Spawner.GetPadKeyAt(index));
			record.m_bWantsVehicle = true;
			m_aRecords.Insert(record);
		}

		PrintFormat(
			"MOTORPOOL_HARNESS event=start pads=%1 driveDestination=%2 autoKillMs=%3 respawnMs=%4 roundMs=%5 wreckMs=%6 afkMs=%7",
			m_aRecords.Count(),
			m_DriveDestination != null,
			m_iAutoKillDelayMs,
			m_iRespawnDelayMs,
			m_iRoundLengthMs,
			m_iWreckOnPadDelayMs,
			m_iAfkRequestDelayMs
		);
		m_fNextRoundAtMs = System.GetTickCount() + m_iRoundLengthMs;
		GetGame().GetCallqueue().CallLater(Tick, GetMonitorIntervalMs(), true);
	}

	protected void Tick()
	{
		if (!m_bRunning || !m_Spawner)
			return;

		float now = System.GetTickCount();
		if (m_iRoundLengthMs > 0 && now >= m_fNextRoundAtMs)
		{
			StartNextRound();
			m_fNextRoundAtMs = now + m_iRoundLengthMs;
		}

		if (m_bSeatPlayers)
			SeatPlayers();
		if (!m_rStandInPrefab.IsEmpty())
			SeatStandIns();

		bool heartbeat = m_iHeartbeatIntervalMs > 0 && now >= m_fNextHeartbeatAtMs;
		if (heartbeat)
			m_fNextHeartbeatAtMs = now + m_iHeartbeatIntervalMs;

		foreach (MP_PadHarnessRecord record : m_aRecords)
		{
			// A new serial means the spawner served a set, which needs its own
			// waypoint and its own kill deadline.
			int serial = m_Spawner.GetPadSerial(record.m_sPadKey);
			if (serial != record.m_iServedSerial && m_Spawner.IsPadSetActive(record.m_sPadKey))
			{
				record.m_iServedSerial = serial;
				record.m_bWantsVehicle = false;
				record.m_fAutoKillAtMs = now + m_iAutoKillDelayMs;
				record.m_fWreckAtMs = now + m_iWreckOnPadDelayMs;
				record.m_fAfkRequestAtMs = now + m_iAfkRequestDelayMs;
				TrackServedSet(record);
				if (m_iWreckOnPadDelayMs <= 0 && m_iAfkRequestDelayMs <= 0)
					AttachDriveWaypoint(record);
				// A set seated with players has no AI crew for the harness to drive,
				// kill or replace.
				if (record.m_aCrew.IsEmpty())
					record.m_Vehicle = null;
			}

			// The spawner refuses while a request is pending, so asking every tick
			// is safe.
			if (record.m_bWantsVehicle)
			{
				if (now >= record.m_fRespawnAtMs)
					m_Spawner.RequestPadVehicle(record.m_sPadKey, packedColor: GetRequestedColor(), startEngine: true);
				continue;
			}

			if (!record.m_Vehicle)
				continue;

			if (heartbeat)
			{
				PrintFormat(
					"MOTORPOOL_HARNESS event=heartbeat pad=%1 serial=%2 metresFromPad=%3 engineOn=%4 crewAlive=%5 padHolds=%6",
					record.m_sPadKey,
					record.m_iServedSerial,
					GetMetresFromPad(record),
					IsEngineOn(record.m_Vehicle),
					CountLivingCrew(record),
					m_Spawner.GetPadVehicle(record.m_sPadKey) == record.m_Vehicle
				);
			}

			if (m_iAfkRequestDelayMs > 0 && now >= record.m_fAfkRequestAtMs)
			{
				PrintFormat(
					"MOTORPOOL_HARNESS event=afk_request pad=%1 serial=%2 metresFromPad=%3",
					record.m_sPadKey,
					record.m_iServedSerial,
					GetMetresFromPad(record)
				);
				// The spawner removes the parked set, so its crew is not watched.
				record.m_Vehicle = null;
				record.m_Group = null;
				record.m_aCrew.Clear();
				record.m_fAfkRequestAtMs = float.MAX;
				record.m_bWantsVehicle = true;
				record.m_fRespawnAtMs = now;
				m_Spawner.RequestPadVehicle(record.m_sPadKey, packedColor: GetRequestedColor(), startEngine: true);
				continue;
			}

			if (m_iWreckOnPadDelayMs > 0 && now >= record.m_fWreckAtMs)
			{
				PrintFormat(
					"MOTORPOOL_HARNESS event=wreck_on_pad pad=%1 serial=%2 metresFromPad=%3",
					record.m_sPadKey,
					record.m_iServedSerial,
					GetMetresFromPad(record)
				);
				KillCrew(record);
				WreckVehicle(record.m_Vehicle);
				record.m_fWreckAtMs = float.MAX;
			}

			if (m_iAutoKillDelayMs > 0 && now >= record.m_fAutoKillAtMs)
			{
				PrintFormat(
					"MOTORPOOL_HARNESS event=auto_kill pad=%1 serial=%2 metresFromPad=%3",
					record.m_sPadKey,
					record.m_iServedSerial,
					GetMetresFromPad(record)
				);
				KillCrew(record);
				record.m_fAutoKillAtMs = now + m_iAutoKillDelayMs;
			}

			if (CountLivingCrew(record) == 0)
			{
				m_iLostSets++;
				PrintFormat(
					"MOTORPOOL_HARNESS event=crew_lost pad=%1 serial=%2 metresFromPad=%3 lostSets=%4",
					record.m_sPadKey,
					record.m_iServedSerial,
					GetMetresFromPad(record),
					m_iLostSets
				);
				record.m_bWantsVehicle = true;
				record.m_fRespawnAtMs = now + Math.Max(m_iRespawnDelayMs, 0);
			}
		}
	}

	// Each living player on foot asks for a vehicle on their own pad. A pad still
	// holding a vehicle gives it up as AFK, so a player is seated even on a pad
	// the harness has already filled.
	protected void SeatPlayers()
	{
		array<int> playerIds = {};
		GetGame().GetPlayerManager().GetPlayers(playerIds);
		for (int playerIndex = 0; playerIndex < playerIds.Count(); playerIndex++)
		{
			ChimeraCharacter body = ChimeraCharacter.Cast(
				GetGame().GetPlayerManager().GetPlayerControlledEntity(playerIds[playerIndex])
			);
			if (!body || body.IsInVehicle() || IsCharacterDead(body)
				|| m_aSeatedBodies.Contains(body))
			{
				continue;
			}

			MP_PadHarnessRecord record = m_aRecords[playerIndex % m_aRecords.Count()];
			if (!m_sPlayerPadKey.IsEmpty())
			{
				if (playerIndex != 0)
					continue;
				record = null;
				foreach (MP_PadHarnessRecord candidate : m_aRecords)
				{
					if (candidate.m_sPadKey == m_sPlayerPadKey)
						record = candidate;
				}
				if (!record)
					continue;
			}
			array<IEntity> occupants = {body};
			string teamKey;
			Faction faction = SCR_FactionManager.SGetPlayerFaction(playerIds[playerIndex]);
			if (faction)
				teamKey = faction.GetFactionKey();
			if (!m_Spawner.RequestPadVehicle(record.m_sPadKey, occupants, teamKey, packedColor: GetRequestedColor(), startEngine: true))
				continue;

			// Whatever AI set the pad held is gone or no longer the harness's to
			// replace.
			record.m_bWantsVehicle = false;
			record.m_Vehicle = null;
			record.m_Group = null;
			record.m_aCrew.Clear();
			m_aSeatedBodies.Insert(body);
			PrintFormat(
				"MOTORPOOL_HARNESS event=seat_player pad=%1 playerId=%2 team=%3",
				record.m_sPadKey,
				playerIds[playerIndex],
				teamKey
			);
		}
	}

	// Seats a character on foot as the driver of a new vehicle on each pad, as
	// SeatPlayers does for a player. It waits for the pad to hold a vehicle,
	// which the new one replaces as AFK, just as a player's request would.
	protected void SeatStandIns()
	{
		foreach (MP_PadHarnessRecord record : m_aRecords)
		{
			if (record.m_StandIn && !record.m_StandIn.IsDeleted())
				continue;
			if (!m_Spawner.IsPadSetActive(record.m_sPadKey))
				continue;

			IEntity standIn = SpawnStandIn(record);
			if (!standIn)
				continue;

			array<IEntity> occupants = {standIn};
			if (!m_Spawner.RequestPadVehicle(record.m_sPadKey, occupants, packedColor: GetRequestedColor(), startEngine: true))
			{
				SCR_EntityHelper.DeleteEntityAndChildren(standIn);
				continue;
			}

			record.m_StandIn = standIn;
			record.m_bWantsVehicle = false;
			record.m_Vehicle = null;
			record.m_Group = null;
			record.m_aCrew.Clear();
			PrintFormat("MOTORPOOL_HARNESS event=seat_stand_in pad=%1", record.m_sPadKey);
		}
	}

	protected IEntity SpawnStandIn(MP_PadHarnessRecord record)
	{
		IEntity pad = m_Spawner.GetPadEntity(record.m_sPadKey);
		BaseWorld world = GetGame().GetWorld();
		Resource resource = Resource.Load(m_rStandInPrefab);
		if (!pad || !world || !resource.IsValid())
			return null;

		vector transform[4];
		pad.GetWorldTransform(transform);
		vector position = transform[3] + transform[0] * STAND_IN_OFFSET_M;
		position[1] = world.GetSurfaceY(position[0], position[2]);

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		return GetGame().SpawnEntityPrefab(resource, world, params);
	}

	protected int GetRequestedColor()
	{
		if (!m_VehicleColor || m_VehicleColor.A() <= 0)
			return 0;
		return m_VehicleColor.PackToInt() | 0xFF000000;
	}

	// The game mode's side of the handover: everything a pad creates belongs to
	// the round until StartNextRound removes it.
	protected void OnPadVehicleSpawned(string padKey, IEntity vehicle)
	{
		array<IEntity> crew = {};
		m_Spawner.GetPadCrew(padKey, crew);
		foreach (IEntity member : crew)
			m_aRoundEntities.Insert(member);
		m_aRoundEntities.Insert(m_Spawner.GetPadGroup(padKey));
		m_aRoundEntities.Insert(vehicle);

		MP_VehicleColorComponent color = MP_VehicleColorComponent.Cast(vehicle.FindComponent(MP_VehicleColorComponent));
		if (color)
			PrintFormat("MOTORPOOL_HARNESS event=vehicle_color pad=%1 requested=%2 stored=%3", padKey, GetRequestedColor(), color.GetColor());
	}

	protected void TrackServedSet(MP_PadHarnessRecord record)
	{
		record.m_Vehicle = m_Spawner.GetPadVehicle(record.m_sPadKey);
		record.m_Group = m_Spawner.GetPadGroup(record.m_sPadKey);
		m_Spawner.GetPadCrew(record.m_sPadKey, record.m_aCrew);
	}

	// Ends a round the way a game mode would: the spawner removes what its pads
	// still hold, and the harness removes every set that had already left its pad
	// and asks for every pad again.
	protected void StartNextRound()
	{
		if (!m_Spawner.StartRound())
			return;

		int removed;
		foreach (IEntity entity : m_aRoundEntities)
		{
			if (!entity || entity.IsDeleted())
				continue;

			SCR_EntityHelper.DeleteEntityAndChildren(entity);
			removed++;
		}
		m_aRoundEntities.Clear();

		foreach (MP_PadHarnessRecord record : m_aRecords)
		{
			record.m_bWantsVehicle = true;
			record.m_fRespawnAtMs = 0;
			record.m_Vehicle = null;
			record.m_Group = null;
			record.m_aCrew.Clear();
		}

		PrintFormat("MOTORPOOL_HARNESS event=round_ended removedEntities=%1", removed);
	}

	protected void AttachDriveWaypoint(MP_PadHarnessRecord record)
	{
		if (!m_WaypointResource || !m_DriveDestination)
			return;

		SCR_AIGroup group = record.m_Group;
		if (!group)
			return;

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Parent = group;
		params.Transform[3] = m_DriveDestination.GetOrigin();

		AIWaypoint waypoint = AIWaypoint.Cast(
			GetGame().SpawnEntityPrefab(m_WaypointResource, GetGame().GetWorld(), params)
		);
		if (!waypoint)
			return;

		waypoint.SetCompletionRadius(m_fWaypointCompletionRadius);
		group.AddWaypointToGroup(waypoint);
	}

	protected void KillCrew(MP_PadHarnessRecord record)
	{
		foreach (IEntity member : record.m_aCrew)
		{
			if (IsCharacterDead(member))
				continue;

			SCR_CharacterDamageManagerComponent damageManager =
				SCR_CharacterDamageManagerComponent.Cast(
					SCR_DamageManagerComponent.GetDamageManager(member)
				);
			if (!damageManager)
				continue;

			HitZone defaultHitZone = damageManager.GetDefaultHitZone();
			if (defaultHitZone && !defaultHitZone.IsProxy())
				defaultHitZone.SetHealth(0);
		}
	}

	protected void WreckVehicle(IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted())
			return;

		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(vehicle);
		if (damage && !damage.IsDestroyed())
			damage.Kill(Instigator.CreateInstigator(null));
	}

	protected int CountLivingCrew(MP_PadHarnessRecord record)
	{
		int living = 0;
		foreach (IEntity member : record.m_aCrew)
		{
			if (!IsCharacterDead(member))
				living++;
		}
		return living;
	}

	protected bool IsCharacterDead(IEntity character)
	{
		if (!character || character.IsDeleted())
			return true;

		SCR_CharacterControllerComponent controller = SCR_CharacterControllerComponent.Cast(
			character.FindComponent(SCR_CharacterControllerComponent)
		);
		return controller && controller.GetLifeState() == ECharacterLifeState.DEAD;
	}

	// Evidence that the crew actually drove off rather than idling on the pad.
	protected float GetMetresFromPad(MP_PadHarnessRecord record)
	{
		IEntity pad = m_Spawner.GetPadEntity(record.m_sPadKey);
		if (!record.m_Vehicle || record.m_Vehicle.IsDeleted() || !pad || pad.IsDeleted())
			return -1;

		return vector.Distance(record.m_Vehicle.GetOrigin(), pad.GetOrigin());
	}

	protected bool IsEngineOn(IEntity vehicle)
	{
		if (!vehicle || vehicle.IsDeleted())
			return false;

		BaseVehicleControllerComponent controller = BaseVehicleControllerComponent.Cast(
			vehicle.FindComponent(BaseVehicleControllerComponent)
		);
		return controller && controller.IsEngineOn();
	}

	protected int GetMonitorIntervalMs()
	{
		return Math.Max(m_iMonitorIntervalMs, 250);
	}
}
