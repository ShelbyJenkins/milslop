// Opt-in scenarios around the real native builder and host. This filename
// follows ValidationContent so its observer hooks are already defined.
modded class MS_ArenaContentEntity
{
	override bool IsContentEnabled()
	{
		// Enable the sample's deliberately incomplete placement to exercise
		// the ordinary assembly compiler's missing-prefab rejection.
		return System.IsCLIParam("msArenaContentInvalidAuthoring") || super.IsContentEnabled();
	}
}

modded class MS_ArenaContentBuild
{
	protected int m_MS_AcceptanceStartedAt;
	protected bool m_MS_AcceptanceHoldLogged;
	protected bool m_MS_AcceptanceReleased;

	override MS_EOperationStatus Poll(out string failureReason)
	{
		if (m_sContentKind != "arena" || !System.IsCLIParam("msArenaContentAcceptance")
			|| System.IsCLIParam("msArenaContentPlayOnly") || m_bCancelled)
			return super.Poll(failureReason);
		int generation = m_Registry.GetGeneration();
		if (m_iNextPlacement > 0 && generation <= 3)
		{
			bool hold;
			if (generation == 1)
				hold = !FileIO.FileExists("$profile:MSContentValidation/release.txt");
			else if (generation == 2)
				hold = System.GetTickCount() - m_MS_AcceptanceStartedAt < 10000;
			else
				hold = true; // The real host preparation deadline must expire.
			if (hold)
			{
				if (!m_MS_AcceptanceHoldLogged)
				{
					m_MS_AcceptanceHoldLogged = true;
					PrintFormat("MS_CONTENT_ACCEPTANCE event=held generation=%1 built=%2", generation, m_iNextPlacement);
				}
				failureReason = "";
				return MS_EOperationStatus.PENDING;
			}
			if (!m_MS_AcceptanceReleased)
			{
				m_MS_AcceptanceReleased = true;
				PrintFormat("MS_CONTENT_ACCEPTANCE event=released generation=%1 built=%2", generation, m_iNextPlacement);
			}
		}
		MS_EOperationStatus status = super.Poll(failureReason);
		if (!m_MS_AcceptanceStartedAt)
			m_MS_AcceptanceStartedAt = System.GetTickCount();
		return status;
	}

	override protected bool SpawnPlacement(MS_ArenaPrefabPlacement placement, out string failureReason)
	{
		if (m_sContentKind == "arena" && System.IsCLIParam("msArenaContentAcceptance") && !System.IsCLIParam("msArenaContentPlayOnly")
			&& m_Registry.GetGeneration() == 2
			&& m_iNextPlacement == m_Definition.m_aPlacements.Count() - 1)
		{
			// This real, loadable authoring prefab has no RplComponent. The
			// production builder must adopt it, reject its root, and clean it up.
			MS_ArenaPrefabPlacement invalidRoot = new MS_ArenaPrefabPlacement();
			invalidRoot.m_rPrefab = "{D3F92B106748AC5E}Prefabs/Authoring/MS_ArenaPrefab.et";
			for (int axis = 0; axis < 4; axis++)
				invalidRoot.m_aTransform[axis] = placement.m_aTransform[axis];
			Print("MS_CONTENT_ACCEPTANCE event=invalid_root generation=2");
			return super.SpawnPlacement(invalidRoot, failureReason);
		}
		return super.SpawnPlacement(placement, failureReason);
	}
}

modded class MS_HostCoordinator
{
	override protected void TickSelecting(WorldTimestamp now)
	{
		if (System.IsCLIParam("msArenaContentAcceptance"))
		{
			m_Policy.m_iPrepareTimeoutMs = 120000;
			m_Policy.m_iStartTimeoutMs = 120000;
			if (m_iGeneration == 2 && !System.IsCLIParam("msArenaContentPlayOnly")) // Next is three.
				m_Policy.m_iStartTimeoutMs = 12000;
		}
		super.TickSelecting(now);
	}

	override protected void TickLive(WorldTimestamp now)
	{
		if (System.IsCLIParam("msArenaContentAcceptance") && !System.IsCLIParam("msArenaContentPlayOnly") && m_iGeneration == 1
			&& now.DiffMilliseconds(m_State.GetPhaseEnteredAt()) >= 5000)
		{
			Print("MS_CONTENT_ACCEPTANCE event=normal_stop generation=1");
			RequestStop(now);
			return;
		}
		super.TickLive(now);
	}
}

modded class MS_HostComponent
{
	[RplProp()]
	protected int m_MS_AcceptancePlacementRequest;
	[RplProp()]
	protected int m_MS_AcceptancePlacementPlayer;
	[RplProp()]
	protected vector m_MS_AcceptancePlacementPosition;
	protected int m_MS_AcceptanceLocalRequest;
	protected bool m_MS_AcceptanceStopRequested;
	protected bool m_MS_AcceptanceArrived;
	protected IEntity m_MS_AcceptanceHuman;
	protected int m_MS_AcceptanceHumanGeneration;
	protected vector m_MS_AcceptanceHumanStart;
	protected float m_MS_AcceptanceHumanMovement;

	override protected void TickHost()
	{
		if (System.IsCLIParam("msArenaContentAcceptance") && !m_bIsProxy && m_Coordinator)
		{
			if (FileIO.FileExists("$profile:MSContentValidation/rebuild.txt"))
			{
				FileIO.DeleteFile("$profile:MSContentValidation/rebuild.txt");
				PrintFormat("MS_CONTENT_ACCEPTANCE event=rebuild_requested generation=%1", m_Coordinator.GetGeneration());
				m_Coordinator.RequestStop(GetOwner().GetWorld().GetTimestamp());
			}
			if (!m_MS_AcceptanceStopRequested && FileIO.FileExists("$profile:MSContentValidation/stop.txt"))
			{
				m_MS_AcceptanceStopRequested = true;
				m_Coordinator.RequestStop(GetOwner().GetWorld().GetTimestamp());
			}
			if (MS_StopAcceptedSession())
				return;
		}
		super.TickHost();
		MS_StopAcceptedSession();
	}

	protected bool MS_StopAcceptedSession()
	{
		if (!m_MS_AcceptanceStopRequested || !m_Coordinator || m_Coordinator.GetPhase() != MS_EHostPhase.LOBBY)
			return false;
		m_bRunning = false;
		GetGame().GetCallqueue().Remove(TickHost);
		Print("MS_CONTENT_ACCEPTANCE event=stopped");
		return true;
	}

	override protected void MS_ObserveOwnership()
	{
		super.MS_ObserveOwnership();
		if (!System.IsCLIParam("msArenaContentAcceptance"))
			return;
		if (m_bIsProxy)
		{
			// Character movement is owned by the controlling client. A server
			// transform alone can be overwritten by its next movement update.
			if (m_MS_AcceptancePlacementRequest != m_MS_AcceptanceLocalRequest
				&& m_MS_AcceptancePlacementPlayer == SCR_PlayerController.GetLocalPlayerId()
				&& SCR_Global.TeleportLocalPlayer(m_MS_AcceptancePlacementPosition))
			{
				m_MS_AcceptanceLocalRequest = m_MS_AcceptancePlacementRequest;
				PrintFormat("MS_CONTENT_ACCEPTANCE event=client_placement request=%1 position=%2",
					m_MS_AcceptanceLocalRequest, m_MS_AcceptancePlacementPosition);
			}
			return;
		}
		if (!m_Coordinator || m_Coordinator.GetPhase() != MS_EHostPhase.LIVE
			|| (m_Coordinator.GetGeneration() < 4 && !System.IsCLIParam("msArenaContentPlayOnly")))
			return;
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int playerId : players)
		{
			IEntity human = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
			if (!human)
				continue;
			if (human != m_MS_AcceptanceHuman || m_MS_AcceptanceHumanGeneration != m_Coordinator.GetGeneration())
			{
				vector position = m_MS_ContentBarrelOrigin + Vector(-4, 0, 0);
				if (!m_MS_ContentBarrel)
				{
					MS_MatchContext context = m_Coordinator.MS_GetOwnershipValidationContext();
					if (!context || !context.m_MatchRoot)
						continue;
					position = context.m_MatchRoot.GetOrigin();
				}
				position[1] = human.GetWorld().GetSurfaceY(position[0], position[2]) + 0.2;
				DamageManagerComponent damage = DamageManagerComponent.Cast(human.FindComponent(DamageManagerComponent));
				if (damage)
					damage.EnableDamageHandling(false);
				m_MS_AcceptanceHuman = human;
				m_MS_AcceptanceHumanGeneration = m_Coordinator.GetGeneration();
				m_MS_AcceptanceHumanStart = position;
				m_MS_AcceptanceHumanMovement = 0;
				m_MS_AcceptanceArrived = false;
				m_MS_AcceptancePlacementPosition = position;
				m_MS_AcceptancePlacementPlayer = playerId;
				m_MS_AcceptancePlacementRequest++;
				Replication.BumpMe();
				PrintFormat("MS_CONTENT_ACCEPTANCE event=placement_requested generation=%1 player=%2 position=%3 damageProtected=%4",
					m_Coordinator.GetGeneration(), playerId, position, damage != null);
			}
			float distance = vector.DistanceXZ(m_MS_AcceptanceHumanStart, human.GetOrigin());
			if (!m_MS_AcceptanceArrived)
			{
				if (vector.Distance(m_MS_AcceptanceHumanStart, human.GetOrigin()) > 3)
					return;
				m_MS_AcceptanceArrived = true;
				PrintFormat("MS_CONTENT_ACCEPTANCE event=ready generation=%1 player=%2 position=%3 barrel=%4",
					m_Coordinator.GetGeneration(), playerId, human.GetOrigin(), m_MS_ContentBarrelOrigin);
			}
			if (distance > m_MS_AcceptanceHumanMovement + 2)
			{
				m_MS_AcceptanceHumanMovement = distance;
				PrintFormat("MS_CONTENT_ACCEPTANCE event=human_movement generation=%1 distance=%2", m_Coordinator.GetGeneration(), distance);
			}
		}
	}
}
