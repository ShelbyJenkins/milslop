[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Checks synchronized forward, reverse, and disabled current on a server-owned buoyant prop")]
class NS_CurrentNetworkTrialComponentClass : ScriptComponentClass
{
}

class NS_CurrentNetworkTrialComponent : ScriptComponent
{
	[RplProp()]
	protected int m_iNetworkPhase = -1;
	[RplProp(onRplName: "OnPhaseReplicated")]
	protected int m_iNetworkRevision;

	protected NS_SeaStateComponent m_Sea;
	protected NS_CurrentComponent m_Current;
	protected IEntity m_Target;
	protected RplComponent m_TargetRpl;
	protected BuoyancyComponent m_Buoyancy;
	protected float m_fPlayerReadyAt = -1;
	protected float m_fPhaseStart;
	protected float m_fOnStartX;
	protected float m_fClientOnStartX;
	protected float m_fNextClientLog;
	protected float m_fClientOnDX;
	protected float m_fClientReverseDX;
	protected int m_iImpulsesAtPhase;
	protected int m_iRemotePlayerId = -1;
	protected bool m_bClientSawCurrent;
	protected bool m_bClientSawOff;
	protected bool m_bClientReadyLogged;
	protected bool m_bFinished;
	protected float m_fNextSyncSample;
	protected float m_fMaximumSyncError;
	protected int m_aSyncSamples[6];
	protected ref array<IEntity> m_aNearFloater = {};

	static const string SHOT_DIRECTORY = "$profile:NS_NetShots";
	static const int SHOT_STATIONS = 3;
	protected bool m_bShots;
	protected ref NS_TrialCamera m_ShotCamera = new NS_TrialCamera();
	protected string m_sShotSet;
	protected int m_iShotStation = -1;
	protected bool m_bShotTaken;
	protected float m_fShotAt;
	protected int m_iShotPhase = -2;
	protected float m_fShotPhaseAt;
	protected bool m_bOffShotsTaken;
	protected bool m_bOnShotsTaken;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!NS_TrialUtils.Begin(this, owner, false))
			return;
		m_bShots = Replication.IsClient() && NS_TestSettings.Get().m_bNetworkShots;
		Print(string.Format("NS_NET event=world_ready client=%1", Replication.IsClient()), LogLevel.DEBUG);
		if (Replication.IsClient() && m_iNetworkRevision > 0)
			OnPhaseReplicated();
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished)
			return;
		if (!m_Current && !InitializeControllers(owner))
		{
			Fail("controller_missing_component");
			return;
		}
		if (!m_Target)
		{
			m_Target = owner.GetWorld().FindEntityByName("NS_SmoothFloater");
			if (!m_Target)
				return;
			m_TargetRpl = RplComponent.Cast(m_Target.FindComponent(RplComponent));
			m_Buoyancy = BuoyancyComponent.Cast(m_Target.FindComponent(BuoyancyComponent));
			Physics body = m_Target.GetPhysics();
			if (!m_TargetRpl || !m_Buoyancy || !body || (!Replication.IsClient() && !body.IsDynamic()) || !m_Target.FindComponent(NwkPhysicsMovementComponent))
			{
				Fail("target_not_replicated_dynamic_buoyant");
				return;
			}
			if (!Replication.IsClient())
				m_TargetRpl.EnableStreaming(false);
			Print(string.Format("NS_NET event=target_ready client=%1 owner=%2 proxy=%3 wet=%4", Replication.IsClient(), m_TargetRpl.IsOwner(), m_TargetRpl.IsProxy(), m_Buoyancy.IsInWater()), LogLevel.NORMAL);
		}
		if (Replication.IsClient())
		{
			if (m_TargetRpl.IsOwner() || !m_TargetRpl.IsProxy() || m_Current.GetAppliedImpulseCount() != 0)
				Fail("client_prop_authority_or_impulses");
			else
				ObserveClient(owner);
		}
		else if (!m_TargetRpl.IsOwner() || m_TargetRpl.IsProxy())
			Fail("server_lost_prop_authority");
		else
			DriveServer(owner);
	}

	protected bool InitializeControllers(IEntity owner)
	{
		m_Sea = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
		m_Current = NS_CurrentComponent.Cast(owner.FindComponent(NS_CurrentComponent));
		return m_Sea && m_Current;
	}

	protected bool SetTrialCurrent(bool enabled)
	{
		float speed;
		if (enabled)
		{
			speed = 0.8;
			if (m_iNetworkPhase == 2)
				speed = -0.8;
		}
		return m_Sea.SetSeaState(0, 0) && m_Sea.SetIndependentCurrent(speed, 0);
	}

	protected float TrialCurrentSpeed() { return m_Sea.GetCurrentVelocity().Length(); }

	protected void DriveServer(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (m_iNetworkPhase >= 0 && now >= m_fNextSyncSample)
		{
			m_fNextSyncSample = now + 0.5;
			SendSyncSample();
		}
		if (m_iNetworkPhase < 0)
		{
			IEntity player = NS_TrialUtils.FirstPlayer();
			if (!player)
				return;
			if (m_fPlayerReadyAt < 0)
			{
				m_fPlayerReadyAt = now;
				m_iRemotePlayerId = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(player);
				ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
				if (world && world.GetTimeAndWeatherManager())
					world.GetTimeAndWeatherManager().SetWindSpeedOverride(true, 0);
				Print(string.Format("NS_NET event=player_ready owner=%1 proxy=%2 wet=%3", m_TargetRpl.IsOwner(), m_TargetRpl.IsProxy(), m_Buoyancy.IsInWater()), LogLevel.DEBUG);
				return;
			}
			if (now - m_fPlayerReadyAt < 2)
				return;
			if (!SetTrialCurrent(false))
			{
				Fail("zero_template_rejected");
				return;
			}
			SetPhase(0, now);
			return;
		}

		float elapsed = now - m_fPhaseStart;
		int impulses = m_Current.GetAppliedImpulseCount() - m_iImpulsesAtPhase;
		bool pushing = m_iNetworkPhase == 1 || m_iNetworkPhase == 3;
		if (!pushing)
		{
			if (impulses != 0 || TrialCurrentSpeed() >= 0.001)
			{
				Fail("disabled_current_applied_impulse");
				return;
			}
			float wait = 2;
			if (m_iNetworkPhase == 0)
				wait = 3;
			if (elapsed < wait)
				return;
			Print(string.Format("NS_NET event=off_end phase=%1 impulses=%2 current=%3", m_iNetworkPhase, impulses, TrialCurrentSpeed()), LogLevel.NORMAL);
			if (m_iNetworkPhase == 4)
			{
				SetPhase(5, now);
				SendSyncSample();
				m_bFinished = true;
				Print("NS_NET event=complete", LogLevel.NORMAL);
				return;
			}
			if (!SetTrialCurrent(true))
			{
				Fail("active_template_rejected");
				return;
			}
			SetPhase(m_iNetworkPhase + 1, now);
			return;
		}
		if (elapsed < 6)
			return;
		float dx = m_Target.GetOrigin()[0] - m_fOnStartX;
		float direction = 1;
		if (m_iNetworkPhase == 3)
			direction = -1;
		Print(string.Format("NS_NET event=on_end phase=%1 dx=%2 impulses=%3 wet=%4", m_iNetworkPhase, dx.ToString(-1, 4), impulses, m_Buoyancy.IsInWater()), LogLevel.NORMAL);
		if (dx * direction < 0.3 || impulses < 10)
		{
			Fail("server_current_did_not_move_floater");
			return;
		}
		if (!SetTrialCurrent(false))
		{
			Fail("return_to_zero_rejected");
			return;
		}
		SetPhase(m_iNetworkPhase + 1, now);
	}

	protected void SetPhase(int phase, float now)
	{
		m_iNetworkPhase = phase;
		m_fPhaseStart = now;
		m_fNextSyncSample = now + 0.5;
		m_fOnStartX = m_Target.GetOrigin()[0];
		m_iImpulsesAtPhase = m_Current.GetAppliedImpulseCount();
		m_iNetworkRevision++;
		Replication.BumpMe();
		Print(string.Format("NS_NET event=phase phase=%1 x=%2 current=%3 impulses=%4", phase, m_fOnStartX, TrialCurrentSpeed(), m_iImpulsesAtPhase), LogLevel.DEBUG);
	}

	protected void OnPhaseReplicated()
	{
		if (!Replication.IsClient() || m_iNetworkRevision <= 0)
			return;
		float current = -1;
		float x = -1;
		if (m_Current)
			current = TrialCurrentSpeed();
		if (m_Target)
		{
			x = m_Target.GetOrigin()[0];
			if (m_iNetworkPhase == 1 || m_iNetworkPhase == 3)
				m_fClientOnStartX = x;
			else if (m_iNetworkPhase == 2)
				m_fClientOnDX = x - m_fClientOnStartX;
			else if (m_iNetworkPhase == 4)
				m_fClientReverseDX = x - m_fClientOnStartX;
		}
		Print(string.Format("NS_NET_CLIENT event=phase phase=%1 revision=%2 current=%3 x=%4", m_iNetworkPhase, m_iNetworkRevision, current, x), LogLevel.DEBUG);
		TryFinishClient();
	}

	protected void SendSyncSample()
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(GetOwner().GetWorld());
		Rpc(RpcDo_SyncSample, m_iNetworkPhase, world.GetServerTimestamp(), m_Target.GetOrigin(), m_Target.GetPhysics().GetVelocity());
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_SyncSample(int phase, WorldTimestamp timestamp, vector position, vector velocity)
	{
		if (!Replication.IsClient() || m_bFinished)
			return;
		if (!m_Target || phase < 0 || phase > 5)
		{
			Fail("sync_target_or_phase_missing");
			return;
		}
		ChimeraWorld world = ChimeraWorld.CastFrom(GetOwner().GetWorld());
		float age = world.GetServerTimestamp().DiffSeconds(timestamp);
		// Compare at the receiving peer's server time; allow native interpolation lag.
		float error = vector.Distance(m_Target.GetOrigin(), position + velocity * age);
		m_fMaximumSyncError = Math.Max(m_fMaximumSyncError, error);
		string sample = string.Format("NS_NET_CLIENT event=sync phase=%1 age=%2 error=%3 server_position=%4 client_position=%5", phase, age.ToString(-1, 3), error.ToString(-1, 4), position, m_Target.GetOrigin());
		if (Math.AbsFloat(age) > 0.5 || error > 0.35)
		{
			Print(sample, LogLevel.ERROR);
			Fail("peer_positions_diverged_or_sample_stale");
			return;
		}
		Print(sample, LogLevel.DEBUG);
		m_aSyncSamples[phase] = m_aSyncSamples[phase] + 1;
		TryFinishClient();
	}

	protected void TryFinishClient()
	{
		if (m_bFinished || m_iNetworkPhase != 5 || m_aSyncSamples[5] == 0)
			return;
		for (int phase = 1; phase <= 4; phase++)
		{
			if (m_aSyncSamples[phase] < 2)
			{
				Fail("peer_sync_phase_samples_missing");
				return;
			}
		}
		float current = TrialCurrentSpeed();
		int impulses = m_Current.GetAppliedImpulseCount();
		string summary = string.Format("NS_NET_CLIENT event=result saw_current=%1 saw_off=%2 forward_dx=%3 reverse_dx=%4 impulses=%5 current=%6", m_bClientSawCurrent, m_bClientSawOff, m_fClientOnDX.ToString(-1, 4), m_fClientReverseDX.ToString(-1, 4), impulses, current);
		summary += string.Format(" maximum_sync_error=%1 sync_checks=%2,%3,%4,%5,%6", m_fMaximumSyncError.ToString(-1, 4), m_aSyncSamples[1], m_aSyncSamples[2], m_aSyncSamples[3], m_aSyncSamples[4], m_aSyncSamples[5]);
		Print(summary, LogLevel.NORMAL);
		if (!m_bClientSawCurrent || !m_bClientSawOff || m_fClientOnDX < 0.2 || m_fClientReverseDX > -0.2 || impulses != 0 || current >= 0.001 || !m_TargetRpl || m_TargetRpl.IsOwner() || !m_TargetRpl.IsProxy())
			Fail("client_replication_or_authority_failed");
		else
		{
			m_bFinished = true;
			Print("NS_NET_CLIENT event=complete", LogLevel.NORMAL);
		}
	}

	protected void ObserveClient(IEntity owner)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		UpdateShots(now);
		if (!m_bClientReadyLogged)
		{
			m_bClientReadyLogged = true;
			Print(string.Format("NS_NET_CLIENT event=target_ready owner=%1 proxy=%2 wet=%3", m_TargetRpl.IsOwner(), m_TargetRpl.IsProxy(), m_Buoyancy.IsInWater()), LogLevel.NORMAL);
		}
		float current = TrialCurrentSpeed();
		if (current > 0.7)
			m_bClientSawCurrent = true;
		if (m_iNetworkPhase >= 2 && current < 0.001)
			m_bClientSawOff = true;
		if (now < m_fNextClientLog)
			return;
		m_fNextClientLog = now + 1;
		Print(string.Format("NS_NET_CLIENT event=sample phase=%1 current=%2 x=%3 vx=%4 wet=%5 impulses=%6", m_iNetworkPhase, current.ToString(-1, 3), m_Target.GetOrigin()[0].ToString(-1, 4), m_Target.GetPhysics().GetVelocity()[0].ToString(-1, 3), m_Buoyancy.IsInWater(), m_Current.GetAppliedImpulseCount()), LogLevel.DEBUG);
	}

	// Context for a floater that does not move: where it floats, what it would
	// hit along +x, the direction the checks require, what lies beneath it,
	// what touches it and where the client's player is.
	protected void LogFloater(string label, bool context)
	{
		BaseWorld world = m_Target.GetWorld();
		Physics body = m_Target.GetPhysics();
		vector mins, maxs;
		m_Target.GetBounds(mins, maxs);
		vector centre = m_Target.CoordToParent((mins + maxs) * 0.5);
		float radius = (maxs[0] - mins[0]) * 0.5;
		float bed = world.GetSurfaceY(centre[0], centre[2]);
		float water = -1000;
		vector surface;
		EWaterSurfaceType kind;
		vector transform[4];
		vector extents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, Vector(centre[0], bed + 0.05, centre[2]), surface, kind, transform, extents))
			water = surface[1];
		Print(string.Format("NS_NET event=floater label=%1 centre=%2 velocity=%3 radius=%4 bed_y=%5 water_y=%6 wet=%7 centre_wet=%8", label, centre, body.GetVelocity(), radius.ToString(-1, 3), bed.ToString(-1, 3), water.ToString(-1, 3), m_Buoyancy.IsInWater(), m_Buoyancy.IsCenterOfMassInWater()), LogLevel.NORMAL);
		if (!context)
			return;

		// The floater's own interaction layer makes the sweeps stop only where
		// the floater itself would collide.
		TraceSphere ahead = new TraceSphere();
		ahead.Radius = radius * 0.9;
		ahead.Start = centre;
		ahead.End = centre + Vector(1, 0, 0);
		ahead.Exclude = m_Target;
		ahead.LayerMask = body.GetInteractionLayer();
		ahead.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		float clear = world.TraceMove(ahead, null);
		Print(string.Format("NS_NET event=floater_ahead label=%1 clear_m=%2 hit=%3 normal=%4", label, clear.ToString(-1, 3), DescribeEntity(ahead.TraceEnt), ahead.TraceNorm), LogLevel.NORMAL);

		TraceSphere below = new TraceSphere();
		below.Radius = radius * 0.9;
		below.Start = centre;
		below.End = centre - Vector(0, 1, 0);
		below.Exclude = m_Target;
		below.LayerMask = body.GetInteractionLayer();
		below.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		float drop = world.TraceMove(below, null);
		Print(string.Format("NS_NET event=floater_below label=%1 clear_m=%2 hit=%3", label, drop.ToString(-1, 3), DescribeEntity(below.TraceEnt)), LogLevel.NORMAL);

		m_aNearFloater.Clear();
		world.QueryEntitiesBySphere(centre, radius + 0.5, AddNearFloater);
		string near;
		foreach (IEntity entity : m_aNearFloater)
		{
			near += " " + DescribeEntity(entity);
		}
		Print(string.Format("NS_NET event=floater_near label=%1 count=%2%3", label, m_aNearFloater.Count(), near), LogLevel.NORMAL);

		IEntity player;
		if (m_iRemotePlayerId >= 0)
			player = GetGame().GetPlayerManager().GetPlayerControlledEntity(m_iRemotePlayerId);
		if (player)
			Print(string.Format("NS_NET event=floater_player label=%1 player=%2 distance=%3", label, player.GetOrigin(), vector.Distance(player.GetOrigin(), centre).ToString(-1, 2)), LogLevel.NORMAL);
	}

	protected bool AddNearFloater(IEntity entity)
	{
		if (entity != m_Target && m_aNearFloater.Count() < 8)
			m_aNearFloater.Insert(entity);
		return true;
	}

	protected static string DescribeEntity(IEntity entity)
	{
		if (!entity)
			return "none";
		string prefab = "-";
		EntityPrefabData data = entity.GetPrefabData();
		if (data && !data.GetPrefabName().IsEmpty())
			prefab = FilePath.StripPath(data.GetPrefabName());
		return string.Format("%1:%2:%3@%4", entity.ClassName(), entity.GetName(), prefab, entity.GetOrigin());
	}

	protected void UpdateShots(float now)
	{
		if (!m_bShots)
			return;
		if (m_iShotPhase != m_iNetworkPhase)
		{
			m_iShotPhase = m_iNetworkPhase;
			m_fShotPhaseAt = now;
		}
		if (m_iShotStation < 0)
		{
			// The server judges the push 6 s after it starts and the runner
			// then stops the client, so the second set must be done by then.
			if (m_iNetworkPhase == 0 && !m_bOffShotsTaken && now - m_fShotPhaseAt >= 1)
			{
				m_bOffShotsTaken = true;
				BeginShots("off", now);
			}
			else if (m_iNetworkPhase == 1 && !m_bOnShotsTaken && now - m_fShotPhaseAt >= 4)
			{
				m_bOnShotsTaken = true;
				BeginShots("on", now);
			}
			return;
		}
		// The picture is taken at the end of the frame that asked for it, so
		// the camera moves on only in the next frame.
		if (m_bShotTaken)
		{
			m_bShotTaken = false;
			m_iShotStation++;
			if (m_iShotStation >= SHOT_STATIONS)
			{
				EndShots();
				return;
			}
			PlaceShotCamera();
			m_fShotAt = now + 0.25;
			return;
		}
		if (now < m_fShotAt)
			return;
		string path = string.Format("%1/%2_%3", SHOT_DIRECTORY, m_sShotSet, ShotStationName(m_iShotStation));
		System.MakeScreenshot(path);
		m_bShotTaken = true;
		Print(string.Format("NS_NET_CLIENT event=shot path=%1 floater=%2 camera=%3", path, m_Target.GetOrigin(), m_ShotCamera.GetOrigin()), LogLevel.NORMAL);
	}

	protected void BeginShots(string shotSet, float now)
	{
		FileIO.MakeDirectory(SHOT_DIRECTORY);
		if (!m_ShotCamera.Show(GetOwner().GetWorld(), 500))
		{
			Fail("shot_camera_not_spawned");
			return;
		}
		m_sShotSet = shotSet;
		m_iShotStation = 0;
		PlaceShotCamera();
		m_fShotAt = now + 0.5;
	}

	protected void EndShots()
	{
		m_iShotStation = -1;
		m_ShotCamera.Release();
	}

	protected static string ShotStationName(int station)
	{
		if (station == 0)
			return "side";
		if (station == 1)
			return "downstream";
		return "above";
	}

	// Views of the floater and the water ahead of it along +x.
	protected void PlaceShotCamera()
	{
		vector floater = m_Target.GetOrigin();
		if (m_iShotStation == 0)
			m_ShotCamera.Aim(floater + Vector(1.5, 2.5, -7), floater + Vector(1.5, 0, 0), 50);
		else if (m_iShotStation == 1)
			m_ShotCamera.Aim(floater + Vector(-4, 1.2, 0.5), floater + Vector(6, 0, 0), 60);
		else
			m_ShotCamera.Aim(floater + Vector(2, 20, 0), floater + Vector(2, 19, 0), 60, Vector(1, 0, 0));
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		if (m_Target && m_Target.GetPhysics() && m_Buoyancy)
			LogFloater(reason, true);
		Print(string.Format("NS_NET event=error client=%1 reason=%2", Replication.IsClient(), reason), LogLevel.ERROR);
	}
}
