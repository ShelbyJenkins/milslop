// Local-session instrumentation. Enable -alSpawnBenchmark on both processes.
class MS_SpawnBenchmark
{
	protected static int s_iEnabled = -1;

	static bool IsEnabled()
	{
		if (s_iEnabled < 0)
		{
			s_iEnabled = 0;
			if (System.IsCLIParam("alSpawnBenchmark"))
				s_iEnabled = 1;
		}
		return s_iEnabled == 1;
	}

	static string BodyKey(IEntity entity)
	{
		if (!entity || entity.IsDeleted())
			return "none";
		RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!replication || replication.Id() == RplId.Invalid())
			return "none";
		return replication.Id().AsString();
	}

	static void ConfigurePlaylist(MS_Playlist playlist, MS_ArenaCatalog arenas)
	{
		int tick = System.GetTickCount();
		bool fullPopulation = System.IsCLIParam("alSpawnBenchmarkFullPopulation");
		for (int i = 0; i < playlist.Count(); i++)
		{
			MS_PlaylistEntry entry = playlist.Get(i);
			if (fullPopulation && entry.m_iMinimumPlayers == 0) entry.m_iMinimumPlayers = 1;
			MS_ArenaDefinition arena = arenas.FindArena(entry.m_sArenaId);
			if (!arena) continue;
			int limit = arena.m_iMaximumPlayers;
			if (entry.m_iMaximumPlayers > 0) limit = Math.Min(limit, entry.m_iMaximumPlayers);
			PrintFormat("MS_SPAWN_BENCH event=playlist_entry schema=1 side=server playerId=0 tick=%1 logTick=%1 entry=%2 minHumans=%3 maxHumans=%4",
				tick, entry.m_sEntryId, Math.Max(arena.m_iMinimumPlayers, entry.m_iMinimumPlayers), limit, level: LogLevel.DEBUG);
		}
	}

	static void StartPhase(out int tick, out int allocations)
	{
		tick = -1;
		allocations = -1;
		if (!IsEnabled())
			return;
		allocations = System.MemoryAllocationCount();
		tick = System.GetTickCount();
	}

	static void EndPhase(string eventName, int playerId, IEntity entity, int tick, int allocations)
	{
		if (tick < 0)
			return;
		int elapsed = System.GetTickCount() - tick;
		int allocationDelta = System.MemoryAllocationCount() - allocations;
		LogEntity(eventName, playerId, entity, elapsed, allocationDelta);
	}

	static void LogEntity(string eventName, int playerId, IEntity entity,
		int elapsedMs = -1, int allocations = -1, int observedTick = -1)
	{
		if (!IsEnabled() || !GetGame() || !GetGame().GetWorld())
			return;
		int logTick = System.GetTickCount();
		if (observedTick < 0)
			observedTick = logTick;
		string side = "client";
		if (Replication.IsServer())
			side = "server";
		string line = string.Format("MS_SPAWN_BENCH event=%1 schema=1 side=%2 playerId=%3 body=%4 tick=%5 logTick=%6 frame=%7 elapsedMs=%8 allocations=%9",
			eventName, side, playerId, BodyKey(entity), observedTick, logTick,
			GetGame().GetWorld().GetFrameNumber(), elapsedMs, allocations);
		if (entity && !entity.IsDeleted())
		{
			vector position = entity.GetOrigin();
			vector angles = entity.GetYawPitchRoll();
			line += string.Format(" x=%1 y=%2 z=%3 yaw=%4", position[0], position[1], position[2], angles[0]);
			PlayerController localController = GetGame().GetPlayerController();
			if (side == "client" && localController && localController.GetControlledEntity() == entity)
			{
				vector camera[4];
				GetGame().GetWorld().GetCurrentCamera(camera);
				vector cameraForward = camera[2];
				float cameraYaw = Math.Atan2(cameraForward[0], cameraForward[2]) * Math.RAD2DEG;
				line += string.Format(" cameraYaw=%1", cameraYaw);
			}
		}
		PrintFormat("%1", line, level: LogLevel.DEBUG);
	}

	static void LogTransaction(string eventName, MS_HumanSpawnTransaction spawn, int elapsedMs = -1)
	{
		if (!IsEnabled() || !spawn || !GetGame() || !GetGame().GetWorld())
			return;
		int logTick = System.GetTickCount();
		int tick = logTick;
		if (eventName == "queued")
			tick = spawn.m_iBenchmarkQueuedTick;
		string line = string.Format("MS_SPAWN_BENCH event=%1 schema=1 side=server playerId=%2 body=%3 tick=%4 logTick=%5 frame=%6 sequence=%7 request=%8 elapsedMs=%9",
			eventName, spawn.m_iPlayerId, BodyKey(spawn.m_Entity), tick, logTick,
			GetGame().GetWorld().GetFrameNumber(), spawn.m_iMatchSequence, spawn.m_iRequestHandle, elapsedMs);
		if (spawn.m_Context)
			line += string.Format(" warmup=%1 roundStart=%2", spawn.m_Context.m_bWarmup, spawn.m_Context.m_bRoundStart);
		if (spawn.m_Result)
		{
			VDEP_SpawnResult result = spawn.m_Result;
			vector angles = result.GetFacingYawPitchRoll();
			line += string.Format(" batchId=%1 batchIndex=%2 batchSize=%3 x=%4 y=%5 z=%6 yaw=%7",
				result.m_iBatchId, result.m_iBatchIndex, result.m_iBatchSize,
				result.m_vPosition[0], result.m_vPosition[1], result.m_vPosition[2], angles[0]);
		}
		if (spawn.m_Entity && !spawn.m_Entity.IsDeleted())
		{
			vector actualAngles = spawn.m_Entity.GetYawPitchRoll();
			line += string.Format(" actualYaw=%1", actualAngles[0]);
		}
		PrintFormat("%1", line, level: LogLevel.DEBUG);
	}

	// Entity EOnInit can precede registration by its RplComponent. Keep the
	// actual observation tick, and resolve the stable ID on the next callback.
	static void LogProxyInit(IEntity entity, int observedTick)
	{
		if (entity && !entity.IsDeleted())
			LogEntity("proxy_init", 0, entity, -1, -1, observedTick);
	}
}

modded class MS_HostComponent
{
	protected int m_iBenchmarkPopulationTick;

	override protected void PublishSnapshot()
	{
		super.PublishSnapshot();
		if (!MS_SpawnBenchmark.IsEnabled() || !m_Coordinator || m_Coordinator.GetPhase() != MS_EHostPhase.LIVE
			|| System.GetTickCount(m_iBenchmarkPopulationTick) < 1000) return;
		m_iBenchmarkPopulationTick = System.GetTickCount();
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		if (!state || !teams || !state.GetBotProvider()) return;
		int livingBots, livingHumans, assignedHumans;
		foreach (MS_BotActorBinding bot : state.GetBotProvider().GetManagedBotActorBindings())
		{
			if (MS_DisconnectStandIns.IsAlive(bot.m_Actor)) livingBots++;
		}
		PlayerManager manager = GetGame().GetPlayerManager();
		array<int> players = {};
		manager.GetPlayers(players);
		foreach (int playerId : players)
		{
			if (teams.GetAssignedTeam(playerId) == SL_TeamKey.UNASSIGNED) continue;
			assignedHumans++;
			if (MS_DisconnectStandIns.IsAlive(manager.GetPlayerControlledEntity(playerId))) livingHumans++;
		}
		string line = string.Format("AL_SPAWN_BENCH event=population schema=1 side=server playerId=0 body=none tick=%1 logTick=%1 sequence=%2 phase=LIVE livingBots=%3 livingHumans=%4 connectedHumans=%5 assignedHumans=%6 desiredBots=%7 totalLiving=%8",
			m_iBenchmarkPopulationTick, state.GetMatchSequence(), livingBots, livingHumans, players.Count(),
			assignedHumans, teams.GetDesiredBotSlotCount(), livingBots + livingHumans);
		PrintFormat("%1", line, level: LogLevel.DEBUG);
	}
}

modded class SCR_ChimeraCharacter
{
	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		if (MS_SpawnBenchmark.IsEnabled() && !Replication.IsServer())
			GetGame().GetCallqueue().CallLater(MS_SpawnBenchmark.LogProxyInit, 1, false, this, System.GetTickCount());
	}
}

modded class SCR_PlayerController
{
	protected IEntity m_ALBenchmarkBody;
	protected int m_iALBenchmarkControlledTick;
	protected int m_iALBenchmarkControlledFrame;
	protected bool m_bALBenchmarkFirstUpdate;
	protected int m_iALBenchmarkFacingSample;
	protected int m_iALBenchmarkPreviousTick;
	protected int m_iALBenchmarkWindowTick;
	protected int m_iALBenchmarkFrames;
	protected int m_iALBenchmarkTotalMs;
	protected int m_iALBenchmarkMaxMs;
	protected int m_iALBenchmarkOver16;
	protected int m_iALBenchmarkOver33;
	protected int m_iALBenchmarkOver50;
	protected int m_iALBenchmarkOver100;

	override void OnControlledEntityChanged(IEntity from, IEntity to)
	{
		super.OnControlledEntityChanged(from, to);
		if (!MS_SpawnBenchmark.IsEnabled() || this != GetGame().GetPlayerController())
			return;
		m_ALBenchmarkBody = to;
		m_iALBenchmarkControlledTick = System.GetTickCount();
		m_iALBenchmarkControlledFrame = GetGame().GetWorld().GetFrameNumber();
		m_bALBenchmarkFirstUpdate = false;
		m_iALBenchmarkFacingSample = 0;
		MS_SpawnBenchmark.LogEntity("client_controlled", GetPlayerId(), to);
	}

	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (!MS_SpawnBenchmark.IsEnabled() || this != GetGame().GetPlayerController())
			return;
		int tick = System.GetTickCount();
		if (m_iALBenchmarkPreviousTick == 0)
		{
			m_iALBenchmarkPreviousTick = tick;
			m_iALBenchmarkWindowTick = tick;
		}
		else
		{
			int frameMs = tick - m_iALBenchmarkPreviousTick;
			m_iALBenchmarkPreviousTick = tick;
			m_iALBenchmarkFrames++;
			m_iALBenchmarkTotalMs += frameMs;
			m_iALBenchmarkMaxMs = Math.Max(m_iALBenchmarkMaxMs, frameMs);
			if (frameMs > 16.667) m_iALBenchmarkOver16++;
			if (frameMs > 33.333) m_iALBenchmarkOver33++;
			if (frameMs > 50) m_iALBenchmarkOver50++;
			if (frameMs > 100) m_iALBenchmarkOver100++;
		}
		if (!m_bALBenchmarkFirstUpdate && m_ALBenchmarkBody && !m_ALBenchmarkBody.IsDeleted()
			&& GetControlledEntity() == m_ALBenchmarkBody
			&& GetGame().GetWorld().GetFrameNumber() > m_iALBenchmarkControlledFrame)
		{
			m_bALBenchmarkFirstUpdate = true;
			MS_SpawnBenchmark.LogEntity("client_first_update", GetPlayerId(), m_ALBenchmarkBody,
				tick - m_iALBenchmarkControlledTick);
		}
		// First-control transforms can precede the character's network state.
		// Observe convergence without adjusting the body, camera, or input.
		if (m_iALBenchmarkFacingSample < 3 && m_ALBenchmarkBody && !m_ALBenchmarkBody.IsDeleted()
			&& GetControlledEntity() == m_ALBenchmarkBody)
		{
			int sampleAtMs = 100;
			if (m_iALBenchmarkFacingSample == 1) sampleAtMs = 500;
			else if (m_iALBenchmarkFacingSample == 2) sampleAtMs = 1000;
			int controlledElapsedMs = tick - m_iALBenchmarkControlledTick;
			if (controlledElapsedMs >= sampleAtMs)
			{
				MS_SpawnBenchmark.LogEntity("client_facing", GetPlayerId(), m_ALBenchmarkBody, controlledElapsedMs);
				m_iALBenchmarkFacingSample++;
			}
		}
		if (tick - m_iALBenchmarkWindowTick < 1000)
			return;
		string line = string.Format("MS_SPAWN_BENCH event=client_frames schema=1 side=client playerId=%1 body=%2 tick=%3 logTick=%3 startTick=%4 samples=%5 totalMs=%6 maxMs=%7",
			GetPlayerId(), MS_SpawnBenchmark.BodyKey(GetControlledEntity()), tick,
			m_iALBenchmarkWindowTick, m_iALBenchmarkFrames, m_iALBenchmarkTotalMs, m_iALBenchmarkMaxMs);
		line += string.Format(" over16=%1 over33=%2 over50=%3 over100=%4",
			m_iALBenchmarkOver16, m_iALBenchmarkOver33, m_iALBenchmarkOver50, m_iALBenchmarkOver100);
		PrintFormat("%1", line, level: LogLevel.DEBUG);
		m_iALBenchmarkWindowTick = tick;
		m_iALBenchmarkFrames = 0;
		m_iALBenchmarkTotalMs = 0;
		m_iALBenchmarkMaxMs = 0;
		m_iALBenchmarkOver16 = 0;
		m_iALBenchmarkOver33 = 0;
		m_iALBenchmarkOver50 = 0;
		m_iALBenchmarkOver100 = 0;
	}
}
