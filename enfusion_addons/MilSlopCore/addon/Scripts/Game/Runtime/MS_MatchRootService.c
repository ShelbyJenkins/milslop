// Engine-free seam for the host coordinator's existing world-free fixtures.
class MS_MatchLifecycleService
{
	bool OnMatchCreated(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		return true;
	}

	void CloseMatch()
	{
	}

	void CloseWarmup()
	{
	}

	MS_EOperationStatus PollWarmupDisposal(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	MS_EOperationStatus PollMatchDisposal(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	bool PollMatchPeerRetirement(int generation)
	{
		return true;
	}

	MS_EOperationStatus PollPlayerRetirement(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	void ReportDisposalFailure() {}

	void DisposeMatch()
	{
	}
}

class MS_MatchOwnershipService : MS_MatchLifecycleService
{
	static const ResourceName MATCH_ROOT_PREFAB =
		"{6E2B48D1A97C3502}Prefabs/Runtime/MS_MatchRoot.et";
	protected IEntity m_Host;
	protected MS_SpawnLogic m_Spawn;
	protected ref MS_MatchEntityRegistry m_Registry;
	protected ref MS_MatchEntityRegistry m_WarmupRegistry;
	protected MS_HostComponent m_HostComponent;
	protected bool m_bWarmupClosed;
	protected bool m_bWarmupDisposalStarted;
	protected int m_iMatchSequence;
	protected bool m_bDisposalStarted;
	protected bool m_bDisposalLogged;
	protected ref array<RplId> m_aRetiringRoots;

	void MS_MatchOwnershipService(IEntity host)
	{
		m_Host = host;
		if (host)
			m_HostComponent = MS_HostComponent.Cast(host.FindComponent(MS_HostComponent));
	}

	override bool OnMatchCreated(MS_MatchContext context, out string failureReason)
	{
		failureReason = "";
		if (!Replication.IsServer() || !m_Host || !GetGame() || !context)
		{
			failureReason = "match ownership requires the server game mode";
			return false;
		}
		if ((m_Registry && !m_Registry.IsDisposalComplete())
			|| (m_WarmupRegistry && !m_WarmupRegistry.IsDisposalComplete()))
		{
			failureReason = "the previous match has not finished disposal";
			return false;
		}
		m_aRetiringRoots = {};
		m_Registry = new MS_MatchEntityRegistry(context.m_iGeneration, m_aRetiringRoots);
		m_WarmupRegistry = new MS_MatchEntityRegistry(context.m_iGeneration, m_aRetiringRoots);
		context.m_Entities = m_Registry;
		context.m_WarmupEntities = m_WarmupRegistry;
		if (m_HostComponent)
			m_HostComponent.ResetRetirement(context.m_iGeneration);
		m_iMatchSequence = context.m_iMatchSequence;
		m_bDisposalStarted = false;
		m_bDisposalLogged = false;
		m_bWarmupClosed = false;
		m_bWarmupDisposalStarted = false;
		context.m_MatchRoot = CreateLayer("MatchRoot", null);
		if (context.m_MatchRoot)
		{
			context.m_ArenaLayer = CreateLayer("Arena", context.m_MatchRoot);
			context.m_WarmupLayer = CreateLayer("Warmup", context.m_MatchRoot, m_WarmupRegistry);
			context.m_ActorsLayer = CreateLayer("Actors", context.m_MatchRoot);
		}
		if (!context.m_MatchRoot || !context.m_ArenaLayer || !context.m_WarmupLayer || !context.m_ActorsLayer)
		{
			failureReason = "match logical layers could not be created";
			m_Registry.Dispose();
			m_WarmupRegistry.Dispose();
			return false;
		}
		PrintFormat("MS_MATCH_ROOT event=created matchSequence=%1 root=%2 logicalLayers=4",
			m_iMatchSequence, context.m_MatchRoot.GetID(), level: LogLevel.DEBUG);
		return true;
	}

	override void CloseMatch()
	{
		if (m_Registry)
			m_Registry.Close();
		if (m_WarmupRegistry)
			m_WarmupRegistry.Close();
		HoldPlayerSpawns();
		MS_VoroSpawnAdapterComponent placement = MS_VoroSpawnAdapterComponent.Cast(m_Host.FindComponent(MS_VoroSpawnAdapterComponent));
		if (placement) placement.CloseActiveScope();
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (state)
		{
			state.ConfigureGameplay(null, 0, 0);
			state.Publish(m_iMatchSequence, MS_EMatchPhase.MS_MATCH_PHASE_INVALID, 0, "", "", true);
		}
		MS_GeoDeploymentComponent geo = MS_GeoDeploymentComponent.Cast(m_Host.FindComponent(MS_GeoDeploymentComponent));
		if (geo) geo.ClearWarmupPresentation();
	}

	protected void HoldPlayerSpawns()
	{
		SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.GetInstance();
		if (respawn) m_Spawn = MS_SpawnLogic.Cast(respawn.GetSpawnLogic());
		if (!m_Spawn) return;
		m_Spawn.HoldForRetirement();
		m_Spawn.CancelMatchGenerationCallbacks("match_teardown");
	}

	override MS_EOperationStatus PollPlayerRetirement(out string failureReason)
	{
		failureReason = "";
		if (!m_Registry) return MS_EOperationStatus.SUCCEEDED;
		if (!GetGame() || !GetGame().GetPlayerManager()) return MS_EOperationStatus.PENDING;
		if (!m_Spawn) HoldPlayerSpawns();
		if (!m_Spawn) return MS_EOperationStatus.PENDING;
		// Release native compartments on the controlling peer before any body
		// or vehicle is deleted, including an interrupted warmup.
		bool occupantsReleased = m_Registry.ReleaseVehicleOccupants();
		if (m_WarmupRegistry && !m_WarmupRegistry.ReleaseVehicleOccupants()) occupantsReleased = false;
		if (!occupantsReleased) return MS_EOperationStatus.PENDING;
		// An interrupted STARTING phase can still be retiring warmup players.
		// Finish that barrier before beginning the match-wide retirement.
		MS_ETransitionRetireBarrierStatus status = m_Spawn.GetTransitionRetireBarrierStatus();
		if (status == MS_ETransitionRetireBarrierStatus.PENDING)
		{
			status = m_Spawn.PollTransitionRetireBarrier();
			if (status == MS_ETransitionRetireBarrierStatus.PENDING) return MS_EOperationStatus.PENDING;
			if (status == MS_ETransitionRetireBarrierStatus.FAILED)
			{
				failureReason = m_Spawn.GetTransitionRetireBarrierFailureReason();
				return MS_EOperationStatus.FAILED;
			}
		}
		status = m_Spawn.BeginMatchRetirementBarrier(m_iMatchSequence);
		if (status == MS_ETransitionRetireBarrierStatus.PENDING) return MS_EOperationStatus.PENDING;
		if (status != MS_ETransitionRetireBarrierStatus.SUCCEEDED)
		{
			failureReason = m_Spawn.GetTransitionRetireBarrierFailureReason();
			return MS_EOperationStatus.FAILED;
		}
		return MS_EOperationStatus.SUCCEEDED;
	}

	override void CloseWarmup()
	{
		if (m_bWarmupClosed || !m_WarmupRegistry)
			return;
		m_bWarmupClosed = true;
		m_WarmupRegistry.Close();
		m_WarmupRegistry.CaptureCurrentContents();
		array<RplId> ids = {};
		m_WarmupRegistry.GetReplicationIds(ids);
		if (m_HostComponent)
			m_HostComponent.BeginRetirement(MS_ERetirementScope.WARMUP, m_WarmupRegistry.GetGeneration(), ids);
	}

	override MS_EOperationStatus PollWarmupDisposal(out string failureReason)
	{
		failureReason = "";
		if (!m_WarmupRegistry || !m_bWarmupClosed || !m_HostComponent)
		{
			failureReason = "warmup disposal requires a closed ownership scope and host";
			return MS_EOperationStatus.FAILED;
		}
		if (!m_bWarmupDisposalStarted)
		{
			if (!m_WarmupRegistry.ReleaseVehicleOccupants())
				return MS_EOperationStatus.PENDING;
			m_bWarmupDisposalStarted = true;
			// Include inventory events that completed during player retirement.
			m_WarmupRegistry.CaptureCurrentContents();
			array<RplId> ids = {};
			m_WarmupRegistry.GetReplicationIds(ids);
			m_HostComponent.BeginRetirement(MS_ERetirementScope.WARMUP, m_WarmupRegistry.GetGeneration(), ids);
			m_WarmupRegistry.Dispose();
			return MS_EOperationStatus.PENDING;
		}
		if (!m_WarmupRegistry.IsDisposalComplete())
		{
			m_WarmupRegistry.Dispose();
			if (!m_WarmupRegistry.IsDisposalComplete()) return MS_EOperationStatus.PENDING;
		}
		if (!m_HostComponent.PollRetirement())
			return MS_EOperationStatus.PENDING;
		m_aRetiringRoots.Clear();
		return MS_EOperationStatus.SUCCEEDED;
	}

	override MS_EOperationStatus PollMatchDisposal(out string failureReason)
	{
		failureReason = "";
		if (!m_Registry)
			return MS_EOperationStatus.SUCCEEDED;
		if (!m_bDisposalStarted)
		{
			m_bDisposalStarted = true;
			if (m_WarmupRegistry)
				m_WarmupRegistry.Dispose();
			m_Registry.Dispose();
			// Verify on a later host tick so replicated deletions can finish.
			return MS_EOperationStatus.PENDING;
		}
		if (!m_Registry.IsDisposalComplete()
			|| (m_WarmupRegistry && !m_WarmupRegistry.IsDisposalComplete()))
		{
			if (m_WarmupRegistry)
				m_WarmupRegistry.Dispose();
			m_Registry.Dispose();
			if (!m_Registry.IsDisposalComplete()
				|| (m_WarmupRegistry && !m_WarmupRegistry.IsDisposalComplete()))
				return MS_EOperationStatus.PENDING;
		}
		if (!m_bDisposalLogged)
		{
			m_bDisposalLogged = true;
			int remaining = m_Registry.CountRemaining() + m_WarmupRegistry.CountRemaining();
			int succeeded = 1;
			if (remaining > 0)
				succeeded = 0;
			PrintFormat("MS_MATCH_ROOT event=verify matchSequence=%1 succeeded=%2 recorded=%3 remaining=%4 globalFlush=0 warmupRecorded=%5",
				m_iMatchSequence, succeeded, m_Registry.GetRecordedCount(), remaining, m_WarmupRegistry.GetRecordedCount(), level: LogLevel.DEBUG);
			if (m_HostComponent)
				m_HostComponent.BeginRetirement(MS_ERetirementScope.MATCH, m_Registry.GetGeneration(), m_aRetiringRoots);
			m_aRetiringRoots.Clear();
		}
		ReleaseRoundBotColors();
		return MS_EOperationStatus.SUCCEEDED;
	}

	override bool PollMatchPeerRetirement(int generation)
	{
		return !m_HostComponent || !m_Registry || m_Registry.GetGeneration() != generation || m_HostComponent.PollRetirement();
	}

	// World shutdown only. Rotation always waits for verified disposal.
	override void DisposeMatch()
	{
		if (m_WarmupRegistry) m_WarmupRegistry.Dispose();
		if (m_Registry) m_Registry.Dispose();
		ReleaseRoundBotColors();
	}

	protected MS_BotIdentityConsumerComponent GetBotIdentity()
	{
		if (!m_Host)
			return null;

		return MS_BotIdentityConsumerComponent.Cast(m_Host.FindComponent(MS_BotIdentityConsumerComponent));
	}

	// The round's bots are gone, so all of their colors go back at once.
	protected void ReleaseRoundBotColors()
	{
		MS_BotIdentityConsumerComponent identity = GetBotIdentity();
		if (identity)
			identity.ReleaseRoundBotColors();
	}

	override void ReportDisposalFailure()
	{
		if (m_WarmupRegistry) m_WarmupRegistry.ReportRemaining();
		if (m_Registry) m_Registry.ReportRemaining();
	}

	protected IEntity CreateLayer(string name, IEntity parent, MS_MatchEntityRegistry registry = null)
	{
		if (!registry)
			registry = m_Registry;
		Resource resource = Resource.Load(MATCH_ROOT_PREFAB);
		if (!resource || !resource.IsValid() || !m_Host.GetWorld())
			return null;
		EntitySpawnParams spawn = new EntitySpawnParams();
		spawn.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(spawn.Transform);
		spawn.Transform[3] = m_Host.GetOrigin();
		IEntity layer = GetGame().SpawnEntityPrefab(resource, m_Host.GetWorld(), spawn);
		if (!registry.Adopt(layer, name))
			return null;
		layer.SetName(name);
		RplComponent replication = RplComponent.Cast(layer.FindComponent(RplComponent));
		if (!replication || replication.IsProxy()
			|| !SCR_EditableEntityComponent.GetEditableEntity(layer)
			|| (parent && !MS_MatchEntityRegistry.SetLogicalParent(layer, parent)))
		{
			return null;
		}
		return layer;
	}
}
