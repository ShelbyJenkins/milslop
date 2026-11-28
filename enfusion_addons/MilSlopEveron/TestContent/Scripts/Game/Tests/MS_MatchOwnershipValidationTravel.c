// Observes native arena rotation and join in progress. Inert without the
// explicit flag; the runner drives ordinary teardown through control files.
modded class MS_HostComponent
{
	[RplProp()]
	protected int m_MS_TravelGeneration;
	[RplProp()]
	protected string m_MS_TravelArena;
	[RplProp()]
	protected bool m_MS_TravelDisposed;
	[RplProp()]
	protected ref array<RplId> m_MS_TravelRoots = {};
	protected int m_MS_TravelClientGeneration;
	protected bool m_MS_TravelClientReady;
	protected bool m_MS_TravelClientDisposed;
	protected ref set<RplId> m_MS_TravelSeen = new set<RplId>();
	protected ref array<ref MS_ContentClientObservation> m_MS_TravelRetired = {};

	override protected void MS_ObserveOwnership()
	{
		super.MS_ObserveOwnership();
		if (!System.IsCLIParam("msArenaContentRotation"))
			return;
		if (!m_bIsProxy)
		{
			if (!m_Coordinator || m_Coordinator.GetPhase() != MS_EHostPhase.LIVE)
				return;
			// Native destruction may replace a captured root before a late
			// join. Retain its original ID for cleanup, but count only living
			// roots for arrival; the Skau observer separately tracks the ruin.
			int surviving;
			foreach (RplId contentId : m_MS_ContentIds)
				if (Replication.FindItem(contentId))
					surviving++;
			if (m_MS_ContentExpected != surviving)
			{
				m_MS_ContentExpected = surviving;
				Replication.BumpMe();
				PrintFormat("MS_ROTATION event=content_state generation=%1 surviving=%2 authored=%3",
					m_MS_ContentGeneration, surviving, m_MS_ContentIds.Count());
			}
			MS_MatchContext context = m_Coordinator.MS_GetOwnershipValidationContext();
			if (!context || m_MS_TravelGeneration == context.m_iGeneration)
				return;
			m_MS_TravelGeneration = context.m_iGeneration;
			m_MS_TravelArena = context.m_sArenaId;
			m_MS_TravelDisposed = false;
			m_MS_TravelRoots.Clear();
			m_MS_TravelRoots.Insert(MS_OwnershipId(context.m_MatchRoot));
			m_MS_TravelRoots.Insert(MS_OwnershipId(context.m_ArenaLayer));
			// Warmup has already been disposed before combat construction.
			m_MS_TravelRoots.Insert(MS_OwnershipId(context.m_ActorsLayer));
			Replication.BumpMe();
			PrintFormat("MS_ROTATION event=server_live generation=%1 arena=%2 placements=%3 roots=%4",
				m_MS_TravelGeneration, m_MS_TravelArena, m_MS_ContentExpected, m_MS_TravelRoots.Count());
			return;
		}
		if (m_MS_TravelGeneration == 0)
			return;
		if (m_MS_TravelClientGeneration != m_MS_TravelGeneration)
		{
			if (m_MS_TravelClientGeneration > 0 && !m_MS_TravelClientDisposed)
				MS_RetireTravelObservation();
			m_MS_TravelClientGeneration = m_MS_TravelGeneration;
			m_MS_TravelClientReady = false;
			m_MS_TravelClientDisposed = false;
			m_MS_TravelSeen = new set<RplId>();
		}
		int present;
		foreach (RplId id : m_MS_TravelRoots)
		{
			if (!Replication.FindItem(id))
				continue;
			present++;
			m_MS_TravelSeen.Insert(id);
		}
		if (m_MS_TravelDisposed && !m_MS_TravelClientDisposed)
		{
			MS_RetireTravelObservation();
			m_MS_TravelClientDisposed = true;
		}
		for (int index = m_MS_TravelRetired.Count() - 1; index >= 0; index--)
		{
			MS_ContentClientObservation retired = m_MS_TravelRetired[index];
			int remaining;
			foreach (RplId oldId : retired.m_Ids)
				if (Replication.FindItem(oldId))
					remaining++;
			if (remaining != 0)
				continue;
			PrintFormat("MS_ROTATION event=client_roots_removed generation=%1 present=0 previouslySeen=%2",
				retired.m_iGeneration, retired.m_Ids.Count());
			m_MS_TravelRetired.Remove(index);
		}
		if (m_MS_TravelDisposed || m_MS_TravelClientReady || m_MS_TravelRoots.Count() == 0
			|| present != m_MS_TravelRoots.Count()
			|| m_MS_ContentGeneration != m_MS_TravelGeneration || m_MS_ContentClientStage != 1)
			return;
		RV_PlayZoneComponent zone = RV_BoundaryRuntime.ResolvePlayZone(GetOwner());
		IEntity feature = RV_RuntimeComponent.ResolveFeatureOwner(GetOwner());
		if (!feature || !zone || zone.GetActiveZoneId() != m_MS_TravelArena)
			return;
		RV_BoundaryCurtainComponent curtain = RV_BoundaryCurtainComponent.Cast(feature.FindComponent(RV_BoundaryCurtainComponent));
		if (!curtain || curtain.GetActiveOuterMeshCount() == 0)
			return;
		if (m_MS_TravelGeneration == 1)
		{
			MS_ArenaEntity skau = MS_ArenaEntity.Cast(GetOwner().GetWorld().FindEntityByName("SkauPoint"));
			if (!skau || !skau.MS_AreContentOriginalsRemoved())
				return;
		}
		m_MS_TravelClientReady = true;
		PrintFormat("MS_ROTATION event=client_ready generation=%1 arena=%2 placements=%3 roots=%4 passThroughWalls=%5 outerMeshes=%6",
			m_MS_TravelGeneration, m_MS_TravelArena, m_MS_ContentSeen.Count(), present,
			curtain.GetActivePassThroughWallCount(), curtain.GetActiveOuterMeshCount());
	}

	protected void MS_RetireTravelObservation()
	{
		MS_ContentClientObservation retired = new MS_ContentClientObservation();
		retired.m_iGeneration = m_MS_TravelClientGeneration;
		retired.m_Ids = m_MS_TravelSeen;
		m_MS_TravelRetired.Insert(retired);
	}

	override void MS_OnOwnershipDisposed(MS_MatchEntityRegistry registry)
	{
		super.MS_OnOwnershipDisposed(registry);
		if (!System.IsCLIParam("msArenaContentRotation") || registry.GetGeneration() != m_MS_TravelGeneration)
			return;
		m_MS_TravelDisposed = true;
		Replication.BumpMe();
	}
}
