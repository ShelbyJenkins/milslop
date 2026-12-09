// Mil Slop bridge between RainbowVeil's single authoritative
// play-zone definition and VoroDeploy's dependency-free area/authoring API.

class MS_VoroRainbowVeilArenaAuthoringSource : VDEP_SpawnArenaAuthoringSource
{
	// Random In Arena teams by combat arena and team key, for their spawn filters.
	protected ref map<string, ref MS_CompiledMatchupTeamAuthoring> m_mRandomTeams =
		new map<string, ref MS_CompiledMatchupTeamAuthoring>();
	protected ref MS_CompiledMatchupCatalog m_Catalog;

	void MS_VoroRainbowVeilArenaAuthoringSource(MS_CompiledMatchupCatalog catalog = null)
	{
		m_Catalog = catalog;
	}

	MS_CompiledMatchupTeamAuthoring FindRandomTeam(string arenaKey, string teamKey)
	{
		return m_mRandomTeams.Get(arenaKey + "|" + teamKey);
	}

	override void Collect(
		BaseWorld world,
		notnull array<ref VDEP_SpawnArenaAuthoringRoot> roots)
	{
		roots.Clear();
		m_mRandomTeams.Clear();
		MS_CompiledMatchupCatalog mode = m_Catalog;
		string failureReason;
		if (!mode && !MS_MatchupCompiler.CompileWorld(
			world,
			mode,
			failureReason))
		{
			PrintFormat(
				"MS_AUTHORING event=voro_source_rejected reason=%1",
				failureReason,
				level: LogLevel.ERROR
			);
			return;
		}

		// One VoroDeploy arena per authored warm-up area, each keyed by its own
		// ID. Sharing one key would make two areas the same spawn arena.
		foreach (MS_CompiledWarmupAreaAuthoring warmupArea : mode.m_aWarmupAreas)
		{
			if (!warmupArea || !warmupArea.m_Area)
				continue;

			VDEP_PlayAreaPolylineEntity areaBounds =
				new VDEP_PlayAreaPolylineEntity();
			areaBounds.ConfigureForEntity(warmupArea.m_Area);
			VDEP_SpawnArenaAuthoringRoot root = new VDEP_SpawnArenaAuthoringRoot(
				warmupArea.m_Area,
				warmupArea.GetVoroArenaKey(),
				areaBounds
			);
			roots.Insert(root);
			VDEP_PlayAreaPolylineEntity teamlessWarmupZone =
				new VDEP_PlayAreaPolylineEntity();
			teamlessWarmupZone.ConfigureForEntity(warmupArea.m_Area);
			VDEP_TeamSpawnRegionBinding region = new VDEP_TeamSpawnRegionBinding();
			region.ConfigureForTests("teamless_region", teamlessWarmupZone);
			// Teamless warm-up uses the physical clearance checks for separation.
			region.m_fPreferredThreatDistance = 0;
			VDEP_TeamSpawnAreaBinding binding = new VDEP_TeamSpawnAreaBinding();
			array<ref VDEP_TeamSpawnRegionBinding> regions = {region};
			binding.ConfigureTeamlessForTests(regions);
			root.m_aTeamBindingOverrides = {};
			root.m_aTeamBindingOverrides.Insert(binding);
		}

		foreach (MS_CompiledArenaAuthoring arena : mode.m_aArenas)
		{
			if (!arena || !arena.m_RainbowVeilZone)
				continue;

			// Every effective matchup owns its spawn set: one VoroDeploy arena
			// per effective matchup id, with bindings compiled
			// from the matchup tree. Combat arenas still use the service's
			// one active RainbowVeil overall-area provider.
			foreach (MS_CompiledMatchupAuthoring entry :
				arena.m_aCompiledMatchups)
			{
				if (!entry || !entry.m_Matchup)
					continue;
				VDEP_SpawnArenaAuthoringRoot entryRoot = BuildMatchupRoot(
					arena,
					entry
				);
				if (!entryRoot)
				{
					roots.Clear();
					return;
				}
				roots.Insert(entryRoot);
			}
		}

		// Arenas authored the standard VoroDeploy way, such as a matchup's
		// MotorPool pads, keep their own spawn sets beside the compiled ones.
		array<ref VDEP_SpawnArenaAuthoringRoot> registeredRoots = {};
		VDEP_SpawnArenaConfigurationComponent.CollectRegisteredArenaRoots(
			world,
			registeredRoots
		);
		foreach (VDEP_SpawnArenaAuthoringRoot registeredRoot : registeredRoots)
			roots.Insert(registeredRoot);
	}

	protected VDEP_SpawnArenaAuthoringRoot BuildMatchupRoot(
		notnull MS_CompiledArenaAuthoring arena,
		notnull MS_CompiledMatchupAuthoring entry)
	{
		string arenaKey = MS_MatchupCompiler.BuildCombatArenaKey(
			entry.m_sMatchupId
		);
		VDEP_SpawnArenaAuthoringRoot root = new VDEP_SpawnArenaAuthoringRoot(
			entry.m_Matchup,
			arenaKey
		);
		// The matchup tree already compiled team ownership; raw shapes under
		// the matchup must not be republished by VoroDeploy's own scan.
		if (arena.m_SpawnArea)
		{
			MS_VoroRainbowVeilPlayArea bounded = new MS_VoroRainbowVeilPlayArea();
			bounded.SetSpawnBounds(arena.m_SpawnArea);
			root.m_OverallAreaOverride = bounded;
		}
		root.m_bIgnoreScannedDescendants = true;
		root.m_aTeamBindingOverrides = {};
		root.m_aNoSpawnOverrides = {};

		foreach (MS_CompiledMatchupTeamAuthoring team : entry.m_aTeams)
		{
			if (team.m_bRandomSpawnInArena)
			{
				m_mRandomTeams.Set(arenaKey + "|" + team.m_sTeamKey, team);
				continue;
			}

			array<ref VDEP_TeamSpawnRegionBinding> regions = {};
			foreach (int zoneIndex, MS_TeamSpawnZoneEntity zone :
				team.m_aSpawnZones)
			{
				VDEP_TeamSpawnRegionBinding regionBinding;
				string regionFailure;
				if (!zone || !zone.TryBuildBinding(
					zoneIndex,
					regionBinding,
					regionFailure))
				{
					PrintFormat(
						"MS_AUTHORING event=voro_entry_zone_rejected arena=%1 team=%2 reason=%3",
						arenaKey,
						team.m_sTeamKey,
						regionFailure,
						level: LogLevel.ERROR
					);
					return null;
				}
				regions.Insert(regionBinding);
			}
			if (regions.IsEmpty())
			{
				PrintFormat(
					"MS_AUTHORING event=voro_entry_zone_rejected arena=%1 team=%2 reason=no_enabled_zones",
					arenaKey,
					team.m_sTeamKey,
					level: LogLevel.ERROR
				);
				return null;
			}

			VDEP_TeamSpawnAreaBinding binding =
				new VDEP_TeamSpawnAreaBinding();
			if (entry.m_Matchup.UsesIndividualSpawns())
				binding.ConfigureTeamlessForTests(regions, team.m_eSpawnCapacityBehavior);
			else
				binding.ConfigureForTests(team.m_sTeamKey, regions, team.m_eSpawnCapacityBehavior);
			root.m_aTeamBindingOverrides.Insert(binding);
		}

		foreach (int noSpawnIndex, MS_NoSpawnZoneEntity noSpawn :
			entry.m_aNoSpawnShapes)
		{
			VDEP_NoSpawnAreaBinding noSpawnBinding;
			if (!noSpawn || !noSpawn.TryBuildBinding(
				noSpawnIndex,
				noSpawnBinding))
			{
				PrintFormat(
					"MS_AUTHORING event=voro_entry_no_spawn_rejected arena=%1",
					arenaKey,
					level: LogLevel.ERROR
				);
				return null;
			}
			root.m_aNoSpawnOverrides.Insert(noSpawnBinding);
		}
		return root;
	}
}

// Adapter over the play-zone shape owned by RainbowVeil.
//
// No geometry is authored here. At the start of every solver query the adapter
// resolves the game mode's RV_PlayZoneComponent, latches its current shape, and
// answers the VDEP_PlayArea contract from that one snapshot. SetZoneShape exists
// for world-free fixtures and for consumers that explicitly own a runtime shape;
// normal game modes leave it unset and configure RV_PlayZoneComponent once.
[BaseContainerProps(category: "Mil Slop/VoroDeploy")]
class MS_VoroRainbowVeilPlayArea : VDEP_PlayArea
{
	protected RV_PlayZoneComponent m_Provider;
	protected ref RV_ZoneShape m_InjectedShape;
	protected ref RV_ZoneShape m_LatchedShape;
	protected ref RV_ZoneShape m_LastObservedShape;
	protected int m_iLastSourceSnapshotSerial = -1;
	protected int m_iSnapshotSerial;

	protected ref RV_ZoneShape m_SpawnBounds;
	protected ref RV_ZoneShape m_LastWallForSpawnBounds;
	protected ref RV_ZoneShape m_BoundedSpawnSnapshot;

	void SetSpawnBounds(RV_ZoneShape bounds)
	{
		m_SpawnBounds = bounds;
	}

	protected RV_ZoneShape ApplySpawnBounds(RV_ZoneShape wall)
	{
		if (!wall || !m_SpawnBounds)
			return wall;
		if (wall != m_LastWallForSpawnBounds)
		{
			m_BoundedSpawnSnapshot = null;
			array<vector> segments = {};
			wall.GetStraightBoundarySegments(segments);
			vector inward;
			array<vector> clipped = {};
			// Clip a convex envelope, then intersect with the authored polygon.
			// Clipping the polygon itself can turn a concave area into several
			// islands, which cannot be represented by one polygon outline.
			vector centre = m_SpawnBounds.GetCentre();
			float radius = m_SpawnBounds.GetBoundingRadius() + 1;
			array<vector> envelope = {
				centre + Vector(-radius, 0, -radius), centre + Vector(radius, 0, -radius),
				centre + Vector(radius, 0, radius), centre + Vector(-radius, 0, radius)
			};
			if (segments.Count() == 2
				&& wall.GetBoundaryInwardNormal(segments[0], inward)
				&& RV_VeilGeometry.ClipPolygonByLine(envelope, segments[0], inward, clipped))
			{
				RV_ZonePolygon available = new RV_ZonePolygon();
				available.Configure(clipped);
				if (available.IsValid())
				{
					RV_ZoneIntersection intersection = new RV_ZoneIntersection();
					intersection.Configure(m_SpawnBounds, available);
					m_BoundedSpawnSnapshot = intersection.CreateSnapshot();
				}
			}
			m_LastWallForSpawnBounds = wall;
		}
		return m_BoundedSpawnSnapshot;
	}

	void SetZoneShape(RV_ZoneShape shape)
	{
		m_InjectedShape = shape;
		m_Provider = null;
		m_LatchedShape = null;
		m_LastObservedShape = null;
		m_iLastSourceSnapshotSerial = -1;
	}

	override void BeginQuery()
	{
		RV_ZoneShape shape;
		int sourceSerial;

		if (m_InjectedShape)
		{
			m_InjectedShape.BeginQuery();
			sourceSerial = m_InjectedShape.GetSnapshotSerial();
			shape = CreateValidatedInjectedSnapshot();
			ObserveSnapshot(m_InjectedShape, sourceSerial);
		}
		else
		{
			RV_PlayZoneComponent provider = ResolveProvider();
			if (provider)
			{
				RV_ZoneQuery query;
				if (provider.AcquireQuery(query))
				{
					shape = query.GetShape();
					sourceSerial = query.GetSnapshotSerial();
				}
			}
		}

		m_LatchedShape = ApplySpawnBounds(shape);
		if (!m_InjectedShape)
			ObserveSnapshot(shape, sourceSerial);
	}

	override int GetSnapshotSerial()
	{
		if (m_InjectedShape)
		{
			ObserveSnapshot(
				m_InjectedShape,
				m_InjectedShape.GetSnapshotSerial()
			);
		}
		else
		{
			RV_PlayZoneComponent provider = ResolveProvider();
			if (provider)
			{
				RV_ZoneShape snapshot;
				int snapshotSerial;
				RV_EPlayZoneStatus status;
				provider.GetSnapshotState(
					snapshot,
					snapshotSerial,
					status
				);
				if (status != RV_EPlayZoneStatus.READY)
					snapshot = null;

				ObserveSnapshot(snapshot, snapshotSerial);
			}
		}

		return m_iSnapshotSerial;
	}

	override int GetQuerySnapshotSerial()
	{
		return m_iSnapshotSerial;
	}

	override bool Contains(vector position)
	{
		RV_ZoneShape shape = GetShapeForRead();
		return shape && shape.Contains(position);
	}

	override float DistanceToEdge(vector position)
	{
		RV_ZoneShape shape = GetShapeForRead();
		if (!shape)
			return 0;

		return shape.DistanceToEdge(position);
	}

	override vector GetCentre()
	{
		RV_ZoneShape shape = GetShapeForRead();
		if (!shape)
			return vector.Zero;

		return shape.GetCentre();
	}

	override float GetBoundingRadius()
	{
		RV_ZoneShape shape = GetShapeForRead();
		if (!shape)
			return 0;

		return shape.GetBoundingRadius();
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		RV_ZoneShape shape = GetShapeForRead();
		if (shape)
			shape.GetBoundarySamples(count, outSamples);
	}

	override bool FindNearestInterior(
		vector position,
		float edgeClearance,
		out vector interior)
	{
		RV_ZoneShape shape = GetShapeForRead();
		if (!shape)
			return false;
		float requestedClearance = Math.Max(edgeClearance, 0);
		for (int attempt = 0; attempt < 2; attempt++)
		{
			if (!shape.FindNearestInterior(position, requestedClearance, interior) || !shape.Contains(interior))
				return false;
			float shortfall = edgeClearance - shape.DistanceToEdge(interior);
			if (shortfall <= 0.001)
				return true;
			// RV permits projection tolerance; VoroDeploy requires the full clearance.
			requestedClearance += shortfall + 0.01;
		}
		return false;
	}

	override bool IsValid()
	{
		RV_ZoneShape shape = GetShapeForRead();
		return shape && shape.IsValid();
	}

	override bool IsOverallAreaProviderOnly()
	{
		// A bounded straight-arena adapter is a legal per-matchup area.
		// The unbounded provider remains restricted to the global service.
		return m_SpawnBounds == null;
	}

	override bool CanResolveAtRuntime()
	{
		// Without an injected fixture shape this adapter follows RainbowVeil's
		// host-selected provider, which intentionally becomes ready after game
		// mode startup when Mil Slop activates the first arena.
		return !m_InjectedShape;
	}

	override string GetDebugName()
	{
		RV_ZoneShape shape = GetShapeForRead();
		if (!shape)
			return "MS_VoroRainbowVeilPlayArea(unresolved)";

		return string.Format(
			"MS_VoroRainbowVeilPlayArea(shape=%1 snapshot=%2)",
			shape.GetDebugName(),
			GetQuerySnapshotSerial()
		);
	}

	protected RV_PlayZoneComponent ResolveProvider()
	{
		if (m_Provider)
			return m_Provider;

		if (!GetGame())
			return null;

		IEntity gameMode = GetGame().GetGameMode();
		if (!gameMode)
			return null;

		m_Provider = RV_PlayZoneComponent.Cast(
			gameMode.FindComponent(RV_PlayZoneComponent)
		);
		return m_Provider;
	}

	protected RV_ZoneShape GetShapeForRead()
	{
		if (m_LatchedShape)
			return m_LatchedShape;

		if (m_InjectedShape)
		{
			m_InjectedShape.BeginQuery();
			int sourceSerial = m_InjectedShape.GetSnapshotSerial();
			m_LatchedShape = ApplySpawnBounds(CreateValidatedInjectedSnapshot());
			ObserveSnapshot(m_InjectedShape, sourceSerial);
			return m_LatchedShape;
		}

		RV_PlayZoneComponent provider = ResolveProvider();
		if (provider)
			m_LatchedShape = ApplySpawnBounds(provider.GetZoneShape());

		return m_LatchedShape;
	}

	protected RV_ZoneShape CreateValidatedInjectedSnapshot()
	{
		if (!m_InjectedShape)
			return null;

		RV_ZoneShape snapshot = m_InjectedShape.CreateSnapshot();
		if (!snapshot || snapshot == m_InjectedShape
			|| !snapshot.IsSnapshotReadOnly() || !snapshot.IsValid())
		{
			return null;
		}

		if (snapshot.GetPlayableInteriorStatus()
			!= RV_EPlayableInteriorStatus.PRESENT)
		{
			return null;
		}

		return snapshot;
	}

	protected void ObserveSnapshot(RV_ZoneShape shape, int sourceSerial)
	{
		if (m_LastObservedShape == shape
			&& m_iLastSourceSnapshotSerial == sourceSerial)
		{
			return;
		}

		m_LastObservedShape = shape;
		m_iLastSourceSnapshotSerial = sourceSerial;
		m_iSnapshotSerial++;
		if (m_iSnapshotSerial <= 0)
			m_iSnapshotSerial = 1;
	}
}

