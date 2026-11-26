// Runtime play-zone curtains.
//
// The inner wall sits on the inner reference path. Extra walls are offset
// copies of the inner or the outer path. Each of these pass-through walls has
// its own material, backing and object occluders, and may own particle-only
// containment that characters ignore. Outer Wall is derived from canonical
// Outer Bounds and may own ordinary static collision. The optional invisible
// roof contains particles over the band between the inner and outer paths.
// All meshes are generated deterministically from frozen RV_ZoneShape
// snapshots; no wall or roof entities are replicated.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Builds the pass-through inner and extra walls and a distance-derived outer wall")]
class RV_BoundaryCurtainComponentClass : RV_BoundaryPresentationComponentClass
{
}

class RV_BoundaryCurtainComponent : RV_BoundaryPresentationComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Log detailed runtime events for diagnostics.", category: "Debug")]
	protected bool m_bDebugLogging;

	protected static const ResourceName RV_DEFAULT_SURFACE_PREFAB =
		"{87298A823B8260E2}Prefabs/Presentation/RV_RuntimeBoundarySurface.et";
	// Variant 1 is the MatWaterPool water material; it is also the fallback.
	protected static const ResourceName RV_VARIANT_1_CURTAIN_MATERIAL =
		"{B0255D39AD19F663}Materials/RainbowVeil/RV_BoundaryCurtainVariant1.emat";
	// Hidden collision and particle-containment hosts. Fully transparent, so
	// nothing draws even where the zero camera mask does not hide the mesh.
	protected static const ResourceName RV_HIDDEN_HOST_MATERIAL =
		"{8FBC3A6E946F056E}Common/Materials/Default_Transparent.emat";
	// The base game uses this material for invisible helicopter shadow proxies.
	// It deliberately has no local GUID: RainbowVeil consumes it from the
	// ArmaReforger dependency by canonical resource path.
	protected static const ResourceName RV_DEFAULT_SHADOW_CASTER_MATERIAL =
		"Assets/Vehicles/Helicopters/Mi8/Data/Mi8_Shadowcaster.emat";
	// Longest side of one shadow caster tile, in metres, and the most tiles
	// one band may place. Not settings: change them here.
	protected static const float RV_SHADOW_CASTER_TILE_SIZE = 50;
	protected static const int RV_SHADOW_CASTER_MAX_TILES = 4096;
	// The inner wall and every extra wall. Not a setting: change it here.
	static const float RV_PASS_THROUGH_WALL_THICKNESS = 0.01;
	// The game material on the collider, not the mesh or its .emat, supplies the
	// impact visual and sound: HitEffectInfo.ParticleEffect for projectiles and
	// SoundInfo.SurfaceSignalValue for the impact sound bank.
	protected static const string RV_DEFAULT_COLLISION_MATERIAL =
		"{202C6C32F1824715}Materials/RainbowVeil/RV_VeilImpactBlocking.gamemat";
	protected static const int RV_REBUILD_MAX_ATTEMPTS = 12;
	// Minimum usable edge length and wall height for connected meshes.
	protected static const float RV_VISUAL_SPAN_EPSILON = 0.001;
	// Two top vertices of one wall may differ by no more than this: the top
	// is one flat plane, and a larger spread is a build error, not a style.
	protected static const float RV_WALL_TOP_FLATNESS_TOLERANCE = 0.001;
	// Step, in metres, at which a built wall is walked over the heightmap to
	// measure the highest ground beneath it, independently of the layout's
	// grid-crossing search. A cross-check, so coarser than the terrain grid.
	protected static const float RV_WALL_CLEARANCE_CHECK_STEP = 2;
	// Allowance for small height-query and vertex precision differences between
	// the layout datum and the additional clearance samples.
	protected static const float RV_WALL_CLEARANCE_TOLERANCE = 0.1;
	// Build steps after the pass-through walls, whose steps are their indices.
	protected static const int RV_BUILD_STEP_OUTER = -1;
	protected static const int RV_BUILD_STEP_ROOF = -2;
	protected static const int RV_BUILD_STEP_SHADOW_CASTER = -3;
	protected static const int RV_BUILD_STEP_FINISH = -4;

	// Runtime cache populated from RV_ZoneConfigurationComponent.
	protected bool m_bCurtainEnabled;
	protected bool m_bRoofEnabled;
	protected bool m_bEnvironmentEnabled;
	protected bool m_bOuterCurtainEnabled;
	protected bool m_bOuterCurtainCollisionEnabled;
	// The inner wall, when enabled, and every enabled extra wall, in authored order.
	protected ref array<ref RV_PassThroughWall> m_aPassThroughWalls;
	protected float m_fOuterThickness;
	protected ResourceName m_rOuterCurtainMaterial;
	protected ref RV_ShadowCasterSettings m_ShadowCaster;
	protected ref RV_EnvironmentProbeSettings m_EnvironmentProbe;
	protected float m_fOuterBounds;
	// PhysicsGeomDef stores only the material's resource name. Keep the loaded
	// game-material resource alive for the lifetime of the generated colliders;
	// otherwise contact callbacks can receive a released SurfaceProperties
	// object when a vehicle hits a runtime wall.
	protected ref Resource m_CollisionMaterialResource;

	protected ref RV_BoundaryCurtainGeneration m_ActiveGeneration;
	// The generation being built over several frames, if any.
	protected ref RV_CurtainBuildJob m_BuildJob;
	protected int m_iGenerationBuilds;
	protected int m_iTranslationUpdates;
	protected ref RV_WallContact m_WallContact = new RV_WallContact();
	protected int m_iRebuildRetryDelayMs = RV_RETRY_MS;
	protected int m_iRebuildAttempts;
	// Cleared, disabled or committed presentation; invalidated before any rebuild.
	protected int m_iSettledSnapshot = -1;
	protected int m_iLastBuildFailureSnapshot = -1;
	protected string m_sLastBuildFailureReason;
	// Producer-lifecycle state supplied by the match coordinator: this curtain
	// spawns its runtime entities beneath the given parent and stops producing
	// on request. Garbage ownership stays with the coordinator.
	protected IEntity m_MatchSpawnParent;
	protected bool m_bSpawningStopped;
	// Reused native arrays live on the component because Enfusion limits each
	// method's VM stack to 80 KB. MeshObject requires fixed rather than dynamic
	// arrays, so these cannot be allocated from the terrain segment count.
	// Wall chunks share station/height vertices across adjacent faces and caps.
	protected vector m_aMeshVertices[12288];
	// World-space wall vertices from BuildWallVertices, measured for the
	// wall_top report before subdivision and upload into m_aMeshVertices.
	protected ref array<vector> m_aWallVertexScratch = {};
	protected float m_aMeshTextureCoordinates[24576];
	protected int m_aMeshIndices[49152];

	int GetGenerationBuildCount() { return m_iGenerationBuilds; }
	int GetTranslationUpdateCount() { return m_iTranslationUpdates; }

	bool ExcludeStraightWallWreck(IEntity vehicle)
	{
		RV_BoundaryCurtainGeneration generation = m_ActiveGeneration;
		if (m_bSpawningStopped || !generation || !generation.SourceShape.HasOpenBoundary() || generation.ActiveOuterCollisionMeshes < 1)
			return false;
		return RV_StraightWallWrecks.Exclude(generation, vehicle, m_Owner);
	}

	override void RequestRebuild()
	{
		if (m_bSpawningStopped || !m_bPresentationInitialized || !m_Owner || !GetGame())
			return;

		CancelCurtainRebuildRetry();
		m_iSettledSnapshot = -1;
		GetGame().GetCallqueue().CallLater(RebuildCurtains, 0, false);
	}

	// Match callers supply destination identity, never their own revision number.
	bool IsPresentationReady(string zoneId, string overrideKey, bool cleared)
	{
		if (m_bSpawningStopped || !m_bPresentationInitialized || !m_PlayZoneProvider)
			return false;
		RV_ZoneShape snapshot;
		int serial;
		RV_EPlayZoneStatus status;
		m_PlayZoneProvider.GetSnapshotState(snapshot, serial, status);
		if (zoneId.IsEmpty() || m_PlayZoneProvider.GetActiveZoneId() != zoneId
			|| m_PlayZoneProvider.GetActiveOverrideKey() != overrideKey || serial != m_iSettledSnapshot)
			return false;
		if (cleared)
			return status == RV_EPlayZoneStatus.CLEARED;
		return status == RV_EPlayZoneStatus.READY && m_ActiveGeneration;
	}

	// Read the committed wall plane, including collider-free soft contact.
	// An availability change invalidates it.
	bool GetStraightOuterFrame(out vector start, out vector end, out float bottom, out float top)
	{
		if (m_bSpawningStopped || !m_bPresentationInitialized || !m_PlayZoneProvider
			|| m_PlayZoneProvider.GetStatus() != RV_EPlayZoneStatus.READY)
			return false;
		RV_BoundaryCurtainGeneration generation = m_ActiveGeneration;
		if (!generation || !generation.Layout || !generation.SourceShape
			|| !generation.SourceShape.HasOpenBoundary())
			return false;
		start = generation.StraightOuterStart;
		end = generation.StraightOuterEnd;
		bottom = 0;
		top = 0;
		if (generation.Layout)
		{
			bottom = generation.Layout.BottomY;
			top = generation.Layout.WallTopY;
		}
		return vector.Distance(start, end) > 0.01;
	}

	int GetActiveInnerMeshCount()
	{
		if (!m_ActiveGeneration)
			return 0;
		return m_ActiveGeneration.ActiveInnerMeshes;
	}

	int GetActivePassThroughWallCount()
	{
		if (!m_ActiveGeneration)
			return 0;
		return m_ActiveGeneration.ActivePassThroughWalls;
	}

	int GetActiveOuterMeshCount()
	{
		if (!m_ActiveGeneration)
			return 0;
		return m_ActiveGeneration.ActiveOuterMeshes;
	}

	// The host owns the lifetime of this static spawn parent. The curtain owns
	// its presentation generation, including client-local runtime entities.
	void SetMatchSpawnParent(IEntity matchSpawnParent)
	{
		m_MatchSpawnParent = matchSpawnParent;
		m_bSpawningStopped = false;
		TryInitializePresentation();
	}

	// Producer-lifecycle stop: cancels pending retries and rebuilds so no
	// delayed callback recreates curtain entities after the match coordinator
	// begins disposing of the match's owned entities.
	void StopSpawning()
	{
		m_bSpawningStopped = true;
		CancelCurtainBuildJob();
		StopWallCollisionActivity();
		if (m_ActiveGeneration)
			ReleaseUnparentedResources(m_ActiveGeneration);
		m_bPresentationInitialized = false;
		m_MatchSpawnParent = null;
		CancelPresentationInitializationRetry();
		CancelCurtainRebuildRetry();
		UnbindPlayZoneProvider();
		if (m_bDebugLogging)
			Print("RV_CURTAIN event=spawning_stopped", LogLevel.DEBUG);
	}

	override protected string GetPresentationLogTag() { return "RV_CURTAIN"; }
	override protected string GetMissingProviderReason() { return "missing_provider_or_inline_shape"; }
	override protected string GetConfigurationUnavailableAction() { return "retrying"; }
	// Outer collision is built on every machine, including a dedicated server.
	override protected bool RequiresPlayerController() { return false; }
	override protected bool IsPresentationStopped() { return m_bSpawningStopped; }

	override protected void OnPresentationInitialized()
	{
		if (m_RuntimeShape && m_RuntimeShape.IsValid())
			RequestRebuild();
	}

	protected void RebuildCurtains()
	{
		m_iSettledSnapshot = -1;
		CancelCurtainBuildJob();
		if (m_bSpawningStopped || !m_bPresentationInitialized)
			return;

		RV_ZoneShape shape = m_RuntimeShape;
		if (!shape || !shape.IsValid() || !m_Owner)
		{
			LogCurtainBuildFailure("missing_or_invalid_shape", m_iLastProviderSnapshotSerial, false);
			return;
		}

		BaseWorld world = m_Owner.GetWorld();
		if (!world)
		{
			LogCurtainBuildFailure("missing_world", m_iLastProviderSnapshotSerial);
			return;
		}

		shape.BeginQuery();
		m_fOuterThickness = RV_OuterCurtainSettings.ResolveThickness(shape);
		bool createVisuals = !System.IsConsoleApp();
		// The master gates wall and roof meshes, collision and occluders; the
		// layout still serves environmental effects with the walls disabled.
		// Pass-through walls carry only visuals and particle containment, so a
		// console host builds none of them.
		bool needsPassThroughWalls = createVisuals && m_bCurtainEnabled && m_aPassThroughWalls
			&& !m_aPassThroughWalls.IsEmpty();
		bool needsOuterVisual = createVisuals && m_bCurtainEnabled && m_bOuterCurtainEnabled && m_rOuterCurtainMaterial != "";
		bool needsShadowCasterVisual = createVisuals && m_bEnvironmentEnabled && m_ShadowCaster
			&& m_ShadowCaster.m_bShadowCasterEnabled;
		bool needsEnvironmentProbe = createVisuals && m_bEnvironmentEnabled && m_EnvironmentProbe
			&& m_EnvironmentProbe.m_bCurtainEnvironmentProbeEnabled;
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZoneProvider);
		RV_OuterCurtainSettings outer = configuration.GetOuterCurtainSettings();
		bool needsSoftContact = m_bCurtainEnabled && m_bOuterCurtainCollisionEnabled
			&& outer.m_bSoftContactEnabled;
		string softContactFailure;
		if (needsSoftContact && !outer.IsLiftValid(shape, configuration.GetOuterBounds() - configuration.GetInnerCurtainPositionOffset(), softContactFailure))
		{
			LogCurtainBuildFailure(softContactFailure, m_iLastProviderSnapshotSerial, false);
			return;
		}
		bool needsOuterCollision = m_bCurtainEnabled && m_bOuterCurtainCollisionEnabled && !needsSoftContact;
		bool needsRoof = createVisuals && m_bCurtainEnabled && m_bRoofEnabled;
		bool needsInnerGeometry = needsPassThroughWalls || needsRoof || needsShadowCasterVisual || needsEnvironmentProbe;
		bool needsOuterGeometry = needsOuterVisual || needsOuterCollision || needsRoof || needsShadowCasterVisual
			|| needsEnvironmentProbe || needsSoftContact;
		RV_BoundaryCurtainGeneration nextGeneration = new RV_BoundaryCurtainGeneration();
		nextGeneration.SnapshotSerial = m_iLastProviderSnapshotSerial;
		nextGeneration.SourceShape = shape;
		nextGeneration.EffectsCentre = shape.GetCentre();
		// A path zone's moving wall stands to the zone's wall heights, which the layout holds.
		RV_ZoneStraightWall movingWall = ResolveZoneMovingWall();
		if (!needsInnerGeometry && !needsOuterGeometry && !movingWall)
		{
			CommitCurtainGeneration(nextGeneration);
			PrintCurtainBuildComplete(nextGeneration);
			return;
		}

		RV_CurtainLayoutResult curtainLayout;
		string curtainLayoutFailureReason;
		int curtainLayoutStartedAt = System.GetTickCount();
		if (!RV_CurtainLayoutResolver.ResolveRevision(m_PlayZoneProvider, nextGeneration.SnapshotSerial, shape, world,
			configuration, curtainLayout, curtainLayoutFailureReason))
		{
			LogCurtainBuildFailure(curtainLayoutFailureReason, nextGeneration.SnapshotSerial, false);
			return;
		}
		nextGeneration.Layout = curtainLayout;
		if (shape.HasOpenBoundary() && curtainLayout.OuterLoop.Count() == 2)
		{
			nextGeneration.StraightOuterStart = curtainLayout.OuterLoop[0];
			nextGeneration.StraightOuterEnd = curtainLayout.OuterLoop[1];
		}
		// The resolve runs synchronously on the main thread; this line is the
		// first thing to read when a rebuild coincides with a frame stall.
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=layout_resolved snapshot=%1 innerPoints=%2 outerPoints=%3 pairedPoints=%4 paired=%5 resolveMs=%6",
				nextGeneration.SnapshotSerial, curtainLayout.InnerLoop.Count(), curtainLayout.OuterLoop.Count(),
				curtainLayout.PairedInnerLoop.Count(), curtainLayout.HasPairedLoops,
				System.GetTickCount() - curtainLayoutStartedAt, level: LogLevel.DEBUG);
		// Corner-only maxima beside the true maxima: the difference is how much
		// terrain between two corners raised the shared top.
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=terrain_search snapshot=%1 samples=%2 cellSizeX=%3 cellSizeZ=%4 innerCornerMaxY=%5 innerPathMaxY=%6 outerCornerMaxY=%7 outerPathMaxY=%8",
				nextGeneration.SnapshotSerial, curtainLayout.TerrainSampleCount, curtainLayout.TerrainCellSizeX,
				curtainLayout.TerrainCellSizeZ, curtainLayout.InnerPathCornerMaximumY, curtainLayout.InnerPathTerrainMaximumY,
				curtainLayout.OuterPathCornerMaximumY, curtainLayout.OuterPathTerrainMaximumY, level: LogLevel.DEBUG);
		if (!RV_CurtainLayoutResolver.ValidatePresentationLayout(shape, configuration, curtainLayout, curtainLayoutFailureReason,
			movingWall))
		{
			LogCurtainBuildFailure(curtainLayoutFailureReason, nextGeneration.SnapshotSerial, false);
			return;
		}
		LogOffsetFallback("inner", curtainLayout.InnerFallbackCornerCount);
		foreach (RV_PassThroughWallLayout reportedWall : curtainLayout.PassThroughWalls)
			LogOffsetFallback(reportedWall.Wall.Label, reportedWall.FallbackCornerCount);
		LogOffsetFallback("outer", curtainLayout.OuterFallbackCornerCount);

		nextGeneration.HasInnerGeometry = needsInnerGeometry;
		nextGeneration.HasOuterGeometry = needsOuterGeometry;

		RV_CurtainBuildJob job = new RV_CurtainBuildJob();
		job.Generation = nextGeneration;
		job.SpawnWorld = world;
		job.NeedsOuterVisual = needsOuterVisual;
		job.NeedsOuterCollision = needsOuterCollision;
		job.NeedsShadowCasterVisual = needsShadowCasterVisual;
		job.NeedsEnvironmentProbe = needsEnvironmentProbe;
		if (needsPassThroughWalls)
		{
			for (int wallIndex = 0; wallIndex < curtainLayout.PassThroughWalls.Count(); wallIndex++)
				job.Steps.Insert(wallIndex);
		}
		if (needsOuterVisual || needsOuterCollision)
			job.Steps.Insert(RV_BUILD_STEP_OUTER);
		if (needsRoof)
			job.Steps.Insert(RV_BUILD_STEP_ROOF);
		if (needsShadowCasterVisual)
			job.Steps.Insert(RV_BUILD_STEP_SHADOW_CASTER);
		job.Steps.Insert(RV_BUILD_STEP_FINISH);
		// A first build replaces nothing on screen and a closed zone holds still,
		// so its entities may arrive over several frames before it commits.
		// Every other build stays in one frame.
		job.Staged = createVisuals && !m_ActiveGeneration && !shape.HasOpenBoundary();
		m_BuildJob = job;
		if (job.Staged)
			GetGame().GetCallqueue().CallLater(ContinueCurtainBuild, 0, false);
		else
			ContinueCurtainBuild();
	}

	// The job's next step, or all of them when it is not staged.
	protected void ContinueCurtainBuild()
	{
		RV_CurtainBuildJob job = m_BuildJob;
		while (job && job == m_BuildJob)
		{
			int step = job.Steps[job.NextStep];
			job.NextStep++;
			if (!RunCurtainBuildStep(job, step) || step == RV_BUILD_STEP_FINISH)
			{
				if (job == m_BuildJob)
					m_BuildJob = null;
				return;
			}
			if (job.Staged)
			{
				GetGame().GetCallqueue().CallLater(ContinueCurtainBuild, 0, false);
				return;
			}
		}
	}

	// False when the step failed the build, which has then released it.
	protected bool RunCurtainBuildStep(notnull RV_CurtainBuildJob job, int step)
	{
		RV_BoundaryCurtainGeneration generation = job.Generation;
		RV_CurtainLayoutResult layout = generation.Layout;
		if (step >= 0)
			return BuildPassThroughWall(job, layout.PassThroughWalls[step]);
		if (step == RV_BUILD_STEP_OUTER)
			return BuildOuterWall(job);
		if (step == RV_BUILD_STEP_ROOF)
		{
			if (BuildParticleRoof(generation, job.SpawnWorld, layout))
				return true;
			FailCurtainBuild(generation, "roof_generation");
			return false;
		}
		if (step == RV_BUILD_STEP_SHADOW_CASTER)
		{
			string shadowCasterFailure;
			if (!BuildShadowCaster(generation, job.SpawnWorld, generation.SourceShape, layout, layout.WallTopY,
				shadowCasterFailure))
			{
				// A missing shadow must not take the walls down with it, and
				// is not a failed visual.
				if (generation.ShadowCasterTileRoot && !generation.ShadowCasterTileRoot.IsDeleted())
					SCR_EntityHelper.DeleteEntityAndChildren(generation.ShadowCasterTileRoot);
				generation.ShadowCasterTileRoot = null;
				generation.ShadowCasterTileMesh = null;
				generation.ActiveShadowCasterTiles = 0;
				job.NeedsShadowCasterVisual = false;
				PrintFormat("RV_CURTAIN event=shadow_caster_skipped reason=%1 snapshot=%2", shadowCasterFailure,
					generation.SnapshotSerial, level: LogLevel.ERROR);
			}
			return true;
		}
		return FinishCurtainBuild(job);
	}

	// Disabling the inner wall with no extra walls is a legitimate way to look
	// through the boundary, so it builds nothing here rather than failing the
	// whole curtain build. A wall with a blank material is a hidden host that
	// exists only for its particle containment.
	protected bool BuildPassThroughWall(notnull RV_CurtainBuildJob job, notnull RV_PassThroughWallLayout passThroughWall)
	{
		RV_BoundaryCurtainGeneration generation = job.Generation;
		RV_CurtainLayoutResult layout = generation.Layout;
		BaseWorld world = job.SpawnWorld;
		RV_PassThroughWall wall = passThroughWall.Wall;
		bool visible = wall.MaterialResource != "";
		int collisionLayers = 0;
		if (wall.ParticleContainmentEnabled)
			collisionLayers = EPhysicsLayerDefs.Foliage;
		if (!visible && collisionLayers == 0)
			return true;
		if (visible)
			job.RequestedPassThroughVisual = true;

		RV_CurtainWallMeshLayout wallMeshLayout;
		string wallValidationFailure;
		if (!BuildWallGeometry(world, passThroughWall.Loop, wall.Label, layout, passThroughWall.PathTopDatumY,
			RV_PASS_THROUGH_WALL_THICKNESS, wallMeshLayout, wallValidationFailure))
		{
			HandleWallGeometryFailure(generation, wall.Label, wallValidationFailure);
			return false;
		}

		// A hidden host still needs a loadable mesh material: the mesh
		// supplies native spatial bounds with its camera mask disabled.
		ResourceName wallMaterial = RV_HIDDEN_HOST_MATERIAL;
		if (visible)
			wallMaterial = wall.MaterialResource;
		if (!BuildWallSurfaces(generation, world, wallMeshLayout, wall.Label, wallMaterial, -1, true, visible,
			wall.BackingEnabled, collisionLayers, wall.CastShadowEnabled))
		{
			FailCurtainBuild(generation, "pass_through_wall_generation");
			return false;
		}
		generation.ActivePassThroughWalls++;
		if (!visible)
			return true;

		if (!RV_CurtainObjectOccluders.Build(generation, world, passThroughWall.Loop, wall.Label, true, layout.WallTopY,
			layout.BottomY, RV_PASS_THROUGH_WALL_THICKNESS))
		{
			FailCurtainBuild(generation, "pass_through_object_occluder_generation");
			return false;
		}
		if (wall.CastShadowEnabled)
		{
			RV_FarShadowProxies.Build(world, passThroughWall.Loop, wall.Label, layout.WallTopY, layout.BottomY,
				generation.FarShadowProxies);
		}
		return true;
	}

	protected bool BuildOuterWall(notnull RV_CurtainBuildJob job)
	{
		RV_BoundaryCurtainGeneration generation = job.Generation;
		RV_CurtainLayoutResult layout = generation.Layout;
		BaseWorld world = job.SpawnWorld;
		array<vector> outerLoop = layout.OuterLoop;
		RV_CurtainWallMeshLayout outerWallMeshLayout;
		string outerWallValidationFailure;
		if (!BuildWallGeometry(world, outerLoop, "outer", layout, layout.OuterPathTopDatumY, m_fOuterThickness,
			outerWallMeshLayout, outerWallValidationFailure))
		{
			HandleWallGeometryFailure(generation, "outer", outerWallValidationFailure);
			return false;
		}

		// The same wall mesh supplies native spatial bounds even with its
		// camera mask disabled. Empty hosts are missed by entity traces.
		// The outer wall never draws its away-facing skin.
		ResourceName outerMaterial = RV_HIDDEN_HOST_MATERIAL;
		if (job.NeedsOuterVisual)
			outerMaterial = m_rOuterCurtainMaterial;
		// Static + FireGeometry matches a blocking wall without claiming
		// Water, Foliage, vehicle, or dynamic-object membership.
		int outerCollisionLayers = 0;
		if (job.NeedsOuterCollision)
			outerCollisionLayers = EPhysicsLayerDefs.Static | EPhysicsLayerDefs.FireGeometry;
		if (!BuildWallSurfaces(generation, world, outerWallMeshLayout, "outer", outerMaterial, -1, false,
			job.NeedsOuterVisual, false, outerCollisionLayers))
		{
			FailCurtainBuild(generation, "outer_wall_generation");
			return false;
		}

		if (generation.ActiveOuterMeshes > 0)
		{
			if (!RV_CurtainObjectOccluders.Build(generation, world, outerLoop, "outer", false, layout.WallTopY,
				layout.BottomY, m_fOuterThickness))
			{
				FailCurtainBuild(generation, "outer_object_occluder_generation");
				return false;
			}
			RV_FarShadowProxies.Build(world, outerLoop, "outer", layout.WallTopY, layout.BottomY,
				generation.FarShadowProxies);
		}
		return true;
	}

	protected bool FinishCurtainBuild(notnull RV_CurtainBuildJob job)
	{
		RV_BoundaryCurtainGeneration generation = job.Generation;
		RV_CurtainLayoutResult layout = generation.Layout;
		if (job.NeedsEnvironmentProbe && !RV_CurtainCaveProbes.Build(generation, job.SpawnWorld, m_EnvironmentProbe,
			layout.PairedInnerLoop, layout.PairedOuterLoop, layout.WallTopY, layout.BottomY))
		{
			FailCurtainBuild(generation, "environment_probe_generation");
			return false;
		}

		bool requestedVisual = job.RequestedPassThroughVisual || job.NeedsShadowCasterVisual || job.NeedsOuterVisual;
		bool createdVisual = generation.ActiveInnerMeshes > 0 || generation.ActiveShadowCasterTiles > 0
			|| generation.ActiveOuterMeshes > 0;
		bool createdEnvironmentProbe = generation.ActiveProbeVolumes > 0;
		if ((requestedVisual || job.NeedsEnvironmentProbe) && !createdVisual && !createdEnvironmentProbe
			&& !job.NeedsOuterCollision)
		{
			FailCurtainBuild(generation, "visual_generation");
			return false;
		}

		if (!BuildZoneMovingWall(generation, job.SpawnWorld))
		{
			FailCurtainBuild(generation, "moving_wall_generation");
			return false;
		}

		m_BuildJob = null;
		CommitCurtainGeneration(generation);
		PrintCurtainBuildComplete(generation);
		return true;
	}

	// The active path zone's moving wall where it now stands; null when the zone has none.
	protected RV_ZoneStraightWall ResolveZoneMovingWall()
	{
		if (!m_bCurtainEnabled || !m_PlayZoneProvider)
			return null;
		RV_VeilMotionComponent motion = RV_VeilMotionComponent.Cast(
			m_PlayZoneProvider.GetOwner().FindComponent(RV_VeilMotionComponent));
		if (!motion)
			return null;
		return motion.GetZoneMovingWall();
	}

	// A path zone's Movement Path moves one more wall, across the zone. It
	// stands to the zone's wall heights on its own translation root and has
	// no collider.
	protected bool BuildZoneMovingWall(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world)
	{
		RV_ZoneStraightWall wall = ResolveZoneMovingWall();
		if (!wall || !generation.Layout)
			return true;
		RV_BoundaryCurtainGeneration moving = new RV_BoundaryCurtainGeneration();
		generation.MovingWall = moving;
		moving.SourceShape = wall.CreateSnapshot();
		moving.Layout = generation.Layout;
		array<vector> line = {};
		wall.GetStraightBoundarySegments(line);
		moving.StraightOuterStart = line[0];
		moving.StraightOuterEnd = line[1];
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZoneProvider);
		ResourceName material = configuration.GetOuterCurtainSettings().m_rMovingWallMaterial;
		if (System.IsConsoleApp() || material == "")
			return true;
		float topY = generation.Layout.WallTopY;
		float bottomY = generation.Layout.BottomY;
		if (!RV_BoundaryCurtainGeometry.BuildWallVertices(line, topY, bottomY, RV_OuterCurtainSettings.ResolveThickness(wall),
			m_aWallVertexScratch))
			return false;
		RV_CurtainWallMeshLayout mesh = new RV_CurtainWallMeshLayout();
		mesh.Build(m_aWallVertexScratch, line, topY, bottomY);
		// Both faces draw: the eliminated watch the wall from behind.
		return BuildWallSurfaces(moving, world, mesh, "moving", material, -1, false, true, true, 0, false);
	}

	// No collider keeps up with the moving wall, so it always pushes with the soft field.
	protected void BindZoneMovingWallContact(notnull RV_BoundaryCurtainGeneration generation, notnull RV_OuterCurtainSettings outer)
	{
		if (!generation.MovingWall)
			return;
		generation.MovingWallContact = new RV_WallContact();
		generation.MovingWallContact.Bind(generation.MovingWall, m_Owner, outer, m_bOuterCurtainCollisionEnabled);
	}

	// The motion component moved the path zone's wall or returned it to its start.
	void MoveZoneWall(notnull RV_ZoneStraightWall wall)
	{
		if (m_bSpawningStopped || !m_ActiveGeneration || !m_ActiveGeneration.MovingWall)
			return;
		RV_BoundaryCurtainGeneration moving = m_ActiveGeneration.MovingWall;
		array<vector> line = {};
		wall.GetStraightBoundarySegments(line);
		RV_WallContact contact = m_ActiveGeneration.MovingWallContact;
		if (contact && contact.Enabled())
			contact.BeforeMove(m_Owner.GetWorld(), line, moving.Layout.BottomY, moving.Layout.WallTopY,
				RV_OuterCurtainSettings.ResolveThickness(wall), line[0] - moving.StraightOuterStart, this);
		moving.StraightOuterStart = line[0];
		moving.StraightOuterEnd = line[1];
		if (!moving.WallTranslationRoot || !RV_VeilMotionComponent.ShouldUpdateStraightWallVisuals(m_PlayZoneProvider))
			return;
		vector transform[4];
		moving.WallTranslationRoot.GetWorldTransform(transform);
		transform[3] = wall.GetCentre();
		moving.WallTranslationRoot.SetWorldTransform(transform);
	}

	// A staged generation that will not commit releases what it spawned.
	protected void CancelCurtainBuildJob()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(ContinueCurtainBuild);
		if (!m_BuildJob)
			return;
		RV_BoundaryCurtainGeneration generation = m_BuildJob.Generation;
		m_BuildJob = null;
		DestroyCurtainGeneration(generation);
	}

	protected static void LogOffsetFallback(string wall, int count)
	{
		if (count > 0)
			PrintFormat("RV_CURTAIN event=offset_corner_fallback wall=%1 count=%2", wall, count, level: LogLevel.WARNING);
	}

	// A double-sided, zero-thickness physics mesh at the shared wall top.
	// A non-rendering bounds mesh keeps native particle traces linked without
	// submitting a roof surface to the colour, depth or shadow passes.
	protected bool BuildParticleRoof(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world,
		notnull RV_CurtainLayoutResult layout)
	{
		RV_CurtainWallMeshLayout roof = new RV_CurtainWallMeshLayout();
		if (!roof.BuildRoof(layout.PairedInnerLoop, layout.PairedOuterLoop, layout.WallTopY))
			return false;
		if (roof.OpenPath)
		{
			// The rigid-translation path commits this root's physics immediately,
			// including when the roof is the only enabled curtain geometry.
			if (!generation.WallTranslationRoot)
			{
				generation.WallTranslationRoot = SpawnSurface(world, "translation_root", generation.SourceShape.GetCentre());
				if (!generation.WallTranslationRoot)
					return false;
				generation.WallTranslationRoot.SetFlags(EntityFlags.ACTIVE);
			}
			if (!generation.CollisionTranslationRoot)
			{
				generation.CollisionTranslationRoot = SpawnSurface(world, "collision_translation_root", generation.SourceShape.GetCentre());
				if (!generation.CollisionTranslationRoot)
					return false;
			}
		}
		int maxSpans = Math.Min(StaticArray.Length(m_aMeshVertices) / 2 - 1, StaticArray.Length(m_aMeshIndices) / 12);
		// Moving collision keeps the same 128 m bound as straight wall sections.
		if (roof.OpenPath)
			maxSpans = Math.Min(maxSpans, 2);
		int lastSpan = roof.InnerSkin.Count() - 1;
		for (int firstSpan = 0; firstSpan < lastSpan;)
		{
			int endSpan = roof.FindChunkEnd(firstSpan, maxSpans);
			string label = "roof_chunk_" + generation.ActiveRoofCollisionMeshes;
			RV_BoundaryWallChunkResources chunk = new RV_BoundaryWallChunkResources();
			chunk.Surface = SpawnSurface(world, label, roof.ResolveChunkOrigin(firstSpan, endSpan, 0, 0));
			if (!chunk.Surface)
				return false;
			generation.WallChunks.Insert(chunk);
			if (generation.CollisionTranslationRoot)
				generation.CollisionTranslationRoot.AddChild(chunk.Surface, -1,
					EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			int vertexCount = (endSpan - firstSpan + 1) * 2;
			int indexCount = (endSpan - firstSpan) * 12;
			for (int station = firstSpan; station <= endSpan; station++)
			{
				int vertex = (station - firstSpan) * 2;
				m_aMeshVertices[vertex] = chunk.Surface.CoordToLocal(roof.InnerSkin[station]);
				m_aMeshVertices[vertex + 1] = chunk.Surface.CoordToLocal(roof.OuterSkin[station]);
				if (station < endSpan)
					WriteDoubleSidedQuadIndices((station - firstSpan) * 12, vertex, vertex + 2, vertex + 3, vertex + 1);
			}
			chunk.MeshResource = CreateParticleRoofBounds(chunk.Surface, vertexCount);
			if (!chunk.MeshResource
				|| !AttachWallCollision(chunk.Surface, label, vertexCount, indexCount, EPhysicsLayerDefs.Foliage))
				return false;
			generation.ActiveRoofCollisionMeshes++;
			firstSpan = endSpan;
		}
		return generation.ActiveRoofCollisionMeshes > 0;
	}

	protected Resource CreateParticleRoofBounds(IEntity surface, int vertexCount)
	{
		vector minimum = Vector(float.MAX, float.MAX, float.MAX);
		vector maximum = -minimum;
		for (int vertex = 0; vertex < vertexCount; vertex++)
		{
			for (int axis = 0; axis < 3; axis++)
			{
				minimum[axis] = Math.Min(minimum[axis], m_aMeshVertices[vertex][axis]);
				maximum[axis] = Math.Max(maximum[axis], m_aMeshVertices[vertex][axis]);
			}
		}
		// A collinear triangle provides bounds but has no rasterizable area.
		// Keep these buffers separate from the real collision triangles.
		vector vertices[3] = {minimum, (minimum + maximum) * 0.5, maximum};
		float uv[6] = {0, 0, 0, 0, 0, 0};
		int indices[3] = {0, 1, 2};
		int vertexCounts[1] = {3};
		int indexCounts[1] = {3};
		string materials[1];
		materials[0] = RV_VARIANT_1_CURTAIN_MATERIAL;
		Resource resource = MeshObject.Create(1, vertexCounts, indexCounts, materials, MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!resource || !resource.IsValid())
			return null;
		MeshObject mesh = resource.GetResource().ToMeshObject();
		if (!mesh)
			return null;
		mesh.UpdateVerts(0, vertices, uv);
		mesh.UpdateIndices(0, indices);
		surface.SetObject(mesh, "");
		surface.ClearFlags(EntityFlags.VISIBLE);
		return resource;
	}

	// The shadow caster's paired edge loops and tile grid, before any tile
	// spawns. Startup validation plans an enabled caster the same way.
	static bool PlanShadowCaster(notnull RV_ZoneShape shape, notnull array<vector> boundarySegments,
		notnull RV_ShadowCasterSettings settings, float outerBounds, notnull array<vector> pairedInnerLoop,
		notnull array<vector> pairedOuterLoop, notnull array<int> spanColumnCounts, out int rowCount,
		out string failureReason, float outerWallMinimum = 0)
	{
		array<vector> innerLoop = {};
		int innerFallbackCornerCount;
		vector failurePosition;
		if (!RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(shape, boundarySegments,
			settings.m_fShadowCasterInnerEdgeOffset, innerLoop, innerFallbackCornerCount, failurePosition, null,
			outerWallMinimum))
		{
			failureReason = "shadow_caster_inner_offset_failed";
			return false;
		}
		array<vector> outerLoop = {};
		int outerFallbackCornerCount;
		if (!RV_BoundaryCurtainGeometry.BuildOutwardOffsetLoop(shape, boundarySegments,
			outerBounds + settings.m_fShadowCasterOuterEdgeOffset, outerLoop, outerFallbackCornerCount, outerWallMinimum))
		{
			failureReason = "shadow_caster_outer_offset_failed";
			return false;
		}
		LogOffsetFallback("shadow_caster", innerFallbackCornerCount);
		LogOffsetFallback("shadow_caster_outer", outerFallbackCornerCount);

		if (!RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(innerLoop, outerLoop, pairedInnerLoop, pairedOuterLoop))
		{
			failureReason = "shadow_caster_non_crossing_pairing_unavailable";
			return false;
		}

		int pointCount = pairedInnerLoop.Count();
		int spanCount = RV_BoundaryCurtainGeometry.CountSpans(pairedInnerLoop);
		float bandDepth = 0;
		for (int depthIndex = 0; depthIndex < pointCount; depthIndex++)
			bandDepth = Math.Max(bandDepth, vector.DistanceXZ(pairedInnerLoop[depthIndex], pairedOuterLoop[depthIndex]));
		rowCount = Math.Max(1, Math.Ceil(bandDepth / RV_SHADOW_CASTER_TILE_SIZE));
		spanColumnCounts.Clear();
		int plannedTileCount = 0;
		for (int countSpanIndex = 0; countSpanIndex < spanCount; countSpanIndex++)
		{
			int countNextIndex = (countSpanIndex + 1) % pointCount;
			float spanLength = Math.Max(vector.DistanceXZ(pairedInnerLoop[countSpanIndex], pairedInnerLoop[countNextIndex]),
				vector.DistanceXZ(pairedOuterLoop[countSpanIndex], pairedOuterLoop[countNextIndex]));
			int spanColumnCount = Math.Max(1, Math.Ceil(spanLength / RV_SHADOW_CASTER_TILE_SIZE));
			spanColumnCounts.Insert(spanColumnCount);
			plannedTileCount += spanColumnCount * rowCount;
		}
		if (plannedTileCount > RV_SHADOW_CASTER_MAX_TILES)
		{
			PrintFormat("RV_CURTAIN event=shadow_caster_tile_cap tiles=%1 cap=%2 tileSize=%3", plannedTileCount,
				RV_SHADOW_CASTER_MAX_TILES, RV_SHADOW_CASTER_TILE_SIZE, level: LogLevel.ERROR);
			failureReason = "shadow_caster_tile_cap";
			return false;
		}
		failureReason = "";
		return true;
	}

	// The static shadow caster: invisible flat tiles at the wall top over the
	// band from the boundary out to the outer wall. Every tile stretches one
	// shared unit square, and all spans share one row count and cell corners.
	protected bool BuildShadowCaster(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world,
		notnull RV_ZoneShape shape, notnull RV_CurtainLayoutResult layout, float topY, out string failureReason)
	{
		array<vector> pairedInnerLoop = {};
		array<vector> pairedOuterLoop = {};
		array<int> spanColumnCounts = {};
		int rowCount;
		if (!PlanShadowCaster(shape, layout.BoundarySegments, m_ShadowCaster, m_fOuterBounds, pairedInnerLoop,
			pairedOuterLoop, spanColumnCounts, rowCount, failureReason, layout.OuterWallMinimum))
			return false;
		int pointCount = pairedInnerLoop.Count();
		int spanCount = spanColumnCounts.Count();

		failureReason = "shadow_caster_generation";
		generation.ShadowCasterTileRoot = SpawnSurface(world, "shadow_caster", ResolveSurfaceOrigin(pairedOuterLoop));
		if (!generation.ShadowCasterTileRoot)
			return false;
		// Like the wall's translation root: a moved root carries its tiles.
		if (pointCount == 2)
			generation.ShadowCasterTileRoot.SetFlags(EntityFlags.ACTIVE);

		ResourceName material = m_ShadowCaster.m_rShadowCasterMaterial;
		if (material == "")
			material = RV_DEFAULT_SHADOW_CASTER_MATERIAL;
		generation.ShadowCasterTileMesh = CreateShadowCasterTileMesh(material);
		if (!generation.ShadowCasterTileMesh)
			return false;
		MeshObject tileMesh = generation.ShadowCasterTileMesh.GetResource().ToMeshObject();
		if (!tileMesh)
			return false;

		array<vector> cellCorners = {};
		for (int spanIndex = 0; spanIndex < spanCount; spanIndex++)
		{
			int nextIndex = (spanIndex + 1) % pointCount;
			int columnCount = spanColumnCounts[spanIndex];
			vector bandOutward = pairedOuterLoop[spanIndex] + pairedOuterLoop[nextIndex]
				- pairedInnerLoop[spanIndex] - pairedInnerLoop[nextIndex];
			bool stopAtSpanStart = RV_BoundaryCurtainGeometry.IsLoopVertexTurningTowardXZ(pairedInnerLoop, spanIndex,
				pairedOuterLoop[spanIndex] - pairedInnerLoop[spanIndex]);
			bool stopAtSpanEnd = RV_BoundaryCurtainGeometry.IsLoopVertexTurningTowardXZ(pairedInnerLoop, nextIndex,
				pairedOuterLoop[nextIndex] - pairedInnerLoop[nextIndex]);
			// Column-major corners: column * (rowCount + 1) + row.
			cellCorners.Clear();
			for (int column = 0; column <= columnCount; column++)
			{
				float along = column / (columnCount * 1.0);
				vector innerPoint = vector.Lerp(pairedInnerLoop[spanIndex], pairedInnerLoop[nextIndex], along);
				vector outerPoint = vector.Lerp(pairedOuterLoop[spanIndex], pairedOuterLoop[nextIndex], along);
				for (int row = 0; row <= rowCount; row++)
				{
					vector corner = vector.Lerp(innerPoint, outerPoint, row / (rowCount * 1.0));
					corner[1] = topY;
					cellCorners.Insert(corner);
				}
			}

			for (int cellColumn = 0; cellColumn < columnCount; cellColumn++)
			{
				for (int cellRow = 0; cellRow < rowCount; cellRow++)
				{
					int startCorner = cellColumn * (rowCount + 1) + cellRow;
					int endCorner = startCorner + rowCount + 1;
					if (!SpawnShadowCasterTile(generation, world, tileMesh, cellCorners[startCorner], cellCorners[endCorner],
						cellCorners[startCorner + 1], cellCorners[endCorner + 1], bandOutward,
						stopAtSpanStart && cellColumn == 0, stopAtSpanEnd && cellColumn == columnCount - 1))
						return false;
				}
			}
		}

		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=shadow_caster_tiles spans=%1 rows=%2 tiles=%3 tileSize=%4 casterY=%5 material=%6",
				spanCount, rowCount, generation.ActiveShadowCasterTiles, RV_SHADOW_CASTER_TILE_SIZE, topY, material, level: LogLevel.DEBUG);
		failureReason = "";
		return true;
	}

	// Covers one cell with the smallest rectangle square to its inner edge, at
	// the corners' shared height. It never reaches inward of that edge or past
	// an end flagged as a reflex vertex; what those limits cut off stays a gap.
	// Returns false only when the tile fails to spawn.
	protected bool SpawnShadowCasterTile(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world,
		notnull MeshObject tileMesh, vector innerStart, vector innerEnd, vector outerStart, vector outerEnd,
		vector bandOutward, bool stopAtStart, bool stopAtEnd)
	{
		float minimumEdgeLengthSq = RV_VISUAL_SPAN_EPSILON * RV_VISUAL_SPAN_EPSILON;
		vector edgeDirection = innerEnd - innerStart;
		edgeDirection[1] = 0;
		bool alignedToInnerEdge = edgeDirection.LengthSq() > minimumEdgeLengthSq;
		// At an offset corner one inner point can pair with several outer points.
		if (!alignedToInnerEdge)
		{
			edgeDirection = outerEnd - outerStart;
			edgeDirection[1] = 0;
		}
		if (edgeDirection.LengthSq() <= minimumEdgeLengthSq)
			return true;

		edgeDirection.Normalize();
		vector outward = Vector(-edgeDirection[2], 0, edgeDirection[0]);
		if (vector.Dot(bandOutward, outward) < 0)
			outward = -outward;
		// The identity frame's handedness, so a stretched tile never mirrors.
		vector along = Vector(outward[2], 0, -outward[0]);

		float minimumAlong = 0;
		float maximumAlong = 0;
		float tileDepth = 0;
		array<vector> otherCorners = {innerEnd, outerStart, outerEnd};
		foreach (vector corner : otherCorners)
		{
			vector fromStart = corner - innerStart;
			fromStart[1] = 0;
			float alongDistance = vector.Dot(fromStart, along);
			minimumAlong = Math.Min(minimumAlong, alongDistance);
			maximumAlong = Math.Max(maximumAlong, alongDistance);
			tileDepth = Math.Max(tileDepth, vector.Dot(fromStart, outward));
		}
		if (alignedToInnerEdge)
		{
			vector innerEdge = innerEnd - innerStart;
			innerEdge[1] = 0;
			float innerEndAlong = vector.Dot(innerEdge, along);
			float innerLowAlong = Math.Min(0, innerEndAlong);
			float innerHighAlong = Math.Max(0, innerEndAlong);
			bool lowIsStart = innerEndAlong >= 0;
			if ((stopAtStart && lowIsStart) || (stopAtEnd && !lowIsStart))
				minimumAlong = Math.Max(minimumAlong, innerLowAlong);
			if ((stopAtStart && !lowIsStart) || (stopAtEnd && lowIsStart))
				maximumAlong = Math.Min(maximumAlong, innerHighAlong);
		}
		float tileLength = maximumAlong - minimumAlong;
		if (tileLength <= RV_VISUAL_SPAN_EPSILON || tileDepth <= RV_VISUAL_SPAN_EPSILON)
			return true;

		vector tileOrigin = innerStart + along * minimumAlong;
		tileOrigin[1] = innerStart[1];
		IEntity tile = SpawnSurface(world, "shadow_caster_tile", tileOrigin);
		if (!tile)
			return false;

		generation.ShadowCasterTileRoot.AddChild(tile, -1,
			EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
		vector tileTransform[4];
		tileTransform[0] = along * tileLength;
		tileTransform[1] = Vector(0, 1, 0);
		tileTransform[2] = outward * tileDepth;
		tileTransform[3] = tileOrigin;
		tile.SetWorldTransform(tileTransform);
		tile.SetObject(tileMesh, "");
		tile.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		tile.SetFlags(EntityFlags.UPDATE_LINK);
		tile.Update();
		generation.ActiveShadowCasterTiles++;
		return true;
	}

	protected void PrintCurtainBuildComplete(notnull RV_BoundaryCurtainGeneration generation)
	{
		PrintFormat("RV_CURTAIN event=build_complete passThroughWalls=%1 innerMeshes=%2 outerMeshes=%3 innerOccluders=%4 outerOccluders=%5 outerCollisionMeshes=%6 innerCollisionMeshes=%7",
			generation.ActivePassThroughWalls, generation.ActiveInnerMeshes, generation.ActiveOuterMeshes,
			generation.ActiveInnerOccluders, generation.ActiveOuterOccluders, generation.ActiveOuterCollisionMeshes,
			generation.ActiveInnerCollisionMeshes, level: LogLevel.DEBUG);
		if (!m_bDebugLogging)
			return;

		PrintFormat("RV_CURTAIN event=build_auxiliary shadowCasterTiles=%1 probeVolumes=%2 roofCollisionMeshes=%3",
			generation.ActiveShadowCasterTiles, generation.ActiveProbeVolumes, generation.ActiveRoofCollisionMeshes, level: LogLevel.DEBUG);
		foreach (RV_PassThroughWall loggedWall : m_aPassThroughWalls)
		{
			PrintFormat("RV_CURTAIN event=pass_through_wall label=%1 reference=%2 horizontalOffset=%3 resource=%4 particleContainment=%5 backing=%6 castShadow=%7",
				loggedWall.Label, typename.EnumToString(RV_ECurtainSmokeWallReference, loggedWall.WallReference),
				loggedWall.HorizontalOffset, loggedWall.MaterialResource, loggedWall.ParticleContainmentEnabled,
				loggedWall.BackingEnabled, loggedWall.CastShadowEnabled, level: LogLevel.DEBUG);
		}
		PrintFormat("RV_CURTAIN event=outer_material resource=%1 blockingCollision=%2", m_rOuterCurtainMaterial,
			m_bOuterCurtainCollisionEnabled, level: LogLevel.DEBUG);
		RV_CurtainLayoutResult layout = generation.Layout;
		if (!layout)
			return;

		PrintFormat("RV_CURTAIN event=height_settings minimumClearanceAboveHighestTerrain=%1",
			layout.MinimumClearanceAboveHighestTerrain, level: LogLevel.DEBUG);
		if (generation.HasInnerGeometry)
			PrintFormat("RV_CURTAIN event=appearance wall=inner pathMaxTerrainY=%1 pathHasWater=%2 pathMaxWaterY=%3 topDatumY=%4 occlusionTopY=%5",
				layout.InnerPathTerrainMaximumY, layout.InnerPathHasWaterSurface, layout.InnerPathWaterSurfaceMaximumY,
				layout.InnerPathTopDatumY, layout.WallTopY, level: LogLevel.DEBUG);
		if (generation.HasOuterGeometry)
			PrintFormat("RV_CURTAIN event=appearance wall=outer pathMaxTerrainY=%1 pathHasWater=%2 pathMaxWaterY=%3 topDatumY=%4 occlusionTopY=%5",
				layout.OuterPathTerrainMaximumY, layout.OuterPathHasWaterSurface, layout.OuterPathWaterSurfaceMaximumY,
				layout.OuterPathTopDatumY, layout.WallTopY, level: LogLevel.DEBUG);
	}

	protected IEntity SpawnSurface(BaseWorld world, string label, vector origin)
	{
		Resource surfaceResource = Resource.Load(RV_DEFAULT_SURFACE_PREFAB);
		if (!surfaceResource || !surfaceResource.IsValid())
		{
			PrintFormat("RV_CURTAIN event=surface_spawn_failed wall=%1 reason=invalid_prefab resource=%2", label,
				RV_DEFAULT_SURFACE_PREFAB, level: LogLevel.ERROR);
			return null;
		}

		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.TransformMode = ETransformMode.WORLD;
		spawnParams.Transform[0] = Vector(1, 0, 0);
		spawnParams.Transform[1] = Vector(0, 1, 0);
		spawnParams.Transform[2] = Vector(0, 0, 1);
		// Generated mesh and collision data are authored relative to a nearby
		// origin. Keeping the scene-tree anchor inside the curtain avoids both
		// large-coordinate precision loss and origin-based culling artifacts.
		spawnParams.Transform[3] = origin;
		// Spawn top-level, then attach beneath the per-match cleanup root: a
		// parent named in the spawn params makes the engine read this WORLD
		// transform as parent-local.
		IEntity surface = GetGame().SpawnEntityPrefabLocal(surfaceResource, world, spawnParams);
		if (!surface)
		{
			PrintFormat("RV_CURTAIN event=surface_spawn_failed wall=%1 reason=spawn_returned_null", label,
				level: LogLevel.ERROR);
			return null;
		}

		IEntity cleanupRoot;
		if (m_MatchSpawnParent && !m_MatchSpawnParent.IsDeleted())
			cleanupRoot = m_MatchSpawnParent;
		if (cleanupRoot)
			cleanupRoot.AddChild(surface, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
		// A prefab without a Hierarchy component silently ignores the attach;
		// that entity would then outlive the match cleanup root. Fail the build
		// loudly instead of leaking.
		if (cleanupRoot && surface.GetParent() != cleanupRoot)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(surface);
			PrintFormat("RV_CURTAIN event=surface_spawn_failed wall=%1 reason=unparented prefab=%2", label,
				RV_DEFAULT_SURFACE_PREFAB, level: LogLevel.ERROR);
			return null;
		}
		if (vector.Distance(surface.GetOrigin(), origin) > 0.01)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(surface);
			PrintFormat("RV_CURTAIN event=surface_spawn_failed wall=%1 reason=misplaced intended=%2 actual=%3", label,
				origin, surface.GetOrigin(), level: LogLevel.ERROR);
			return null;
		}

		return surface;
	}

	protected bool ResolveAvailableMaterial(ResourceName configuredMaterial, string label,
		out ResourceName resolvedMaterial)
	{
		resolvedMaterial = configuredMaterial;
		if (resolvedMaterial == "")
			resolvedMaterial = RV_VARIANT_1_CURTAIN_MATERIAL;

		Resource materialResource = Resource.Load(resolvedMaterial);
		if (materialResource && materialResource.IsValid())
			return true;

		if (resolvedMaterial != RV_VARIANT_1_CURTAIN_MATERIAL)
		{
			PrintFormat("RV_CURTAIN event=material_fallback wall=%1 configured=%2 fallback=%3", label, resolvedMaterial,
				RV_VARIANT_1_CURTAIN_MATERIAL, level: LogLevel.WARNING);
			resolvedMaterial = RV_VARIANT_1_CURTAIN_MATERIAL;
			materialResource = Resource.Load(resolvedMaterial);
			if (materialResource && materialResource.IsValid())
				return true;
		}

		PrintFormat("RV_CURTAIN event=material_unavailable wall=%1 resource=%2 action=opaque_fallback", label,
			resolvedMaterial, level: LogLevel.ERROR);
		resolvedMaterial = "";
		return false;
	}

	protected static bool IsRiverMaterial(ResourceName material)
	{
		Resource container = BaseContainerTools.LoadContainer(material);
		return container && container.IsValid()
			&& container.GetResource().ToBaseContainer().GetClassName() == "MatRiver";
	}

	// Validate the original wall once, then subdivide its existing skins.
	// Clearance sampling remains per wall, not per chunk or vertical band.
	protected bool BuildWallGeometry(BaseWorld world, notnull array<vector> surfaceLoop, string label,
		notnull RV_CurtainLayoutResult layout, float pathTopDatumY, float thickness,
		out RV_CurtainWallMeshLayout wallMeshLayout, out string validationFailure)
	{
		wallMeshLayout = null;
		validationFailure = "";
		float topY = layout.WallTopY;
		float bottomY = layout.BottomY;
		if (!world || surfaceLoop.Count() < 2 || topY - bottomY <= RV_VISUAL_SPAN_EPSILON)
			return false;

		if (!RV_BoundaryCurtainGeometry.BuildWallVertices(surfaceLoop, topY, bottomY, thickness, m_aWallVertexScratch))
			return false;
		if (!VerifyWallTop(world, label, surfaceLoop, m_aWallVertexScratch, layout, pathTopDatumY, validationFailure))
			return false;

		wallMeshLayout = new RV_CurtainWallMeshLayout();
		wallMeshLayout.Build(m_aWallVertexScratch, surfaceLoop, topY, bottomY);
		return true;
	}

	// Each chunk has one mesh and, when enabled, one static collider consuming
	// those same buffers. The caller owns rollback of the whole generation.
	// Without backing a visible mesh omits the skin facing away from the play
	// area; the collider still consumes every index.
	protected bool BuildWallSurfaces(notnull RV_BoundaryCurtainGeneration generation, BaseWorld world,
		notnull RV_CurtainWallMeshLayout layout, string label, ResourceName configuredMaterial, int curtainColor,
		bool innerWall, bool visible, bool backing, int collisionLayers, bool castShadow = true)
	{
		if (generation.SourceShape && generation.SourceShape.HasOpenBoundary() && !generation.WallTranslationRoot)
		{
			generation.WallTranslationRoot = SpawnSurface(world, "translation_root", generation.SourceShape.GetCentre());
			if (!generation.WallTranslationRoot)
				return false;
			// Visible geometry can use the native automatic update. Collision has
			// a separate root that is committed before a publication returns.
			generation.WallTranslationRoot.SetFlags(EntityFlags.ACTIVE);
		}
		ResourceName resolvedMaterial;
		if (!ResolveAvailableMaterial(configuredMaterial, label, resolvedMaterial))
			return false;
		// Variant 1 (MatWaterPool) follows the object frame, so its hosts turn;
		// MatRiver flows along its UVs, so a river wall turns those instead.
		bool rotateWaterObject = visible && resolvedMaterial == RV_VARIANT_1_CURTAIN_MATERIAL;
		bool rotateRiverTextureCoordinates = visible && !rotateWaterObject && IsRiverMaterial(resolvedMaterial);
		bool rainbowTextureCoordinates = resolvedMaterial == "{0BDC7455F836B8AC}Materials/RainbowVeil/RV_BoundaryCurtainRainbow.emat";
		float textureRepeatDistance = 0;
		if (rainbowTextureCoordinates)
		{
			textureRepeatDistance = 100;
			layout.SplitTextureRepeats(textureRepeatDistance);
		}
		// Straight prisms collide through short sections, not render chunks. Moving a
		// map-wide diagonal static body makes the native broadphase update enormous bounds.
		int straightCollisionLayers = 0;
		if (layout.OpenPath)
		{
			straightCollisionLayers = collisionLayers;
			collisionLayers = 0;
		}
		int chunkCount = 0;
		int totalVertices = 0;
		int totalIndices = 0;
		int lastRow = layout.Heights.Count() - 1;
		int lastSpan = layout.InnerSkin.Count() - 1;
		for (int firstRow = 0; firstRow < lastRow; firstRow += RV_CurtainWallMeshLayout.MAX_CHUNK_ROWS)
		{
			int endRow = Math.Min(firstRow + RV_CurtainWallMeshLayout.MAX_CHUNK_ROWS, lastRow);
			int rows = endRow - firstRow;
			int verticesPerColumn = (rows + 1) * 2;
			int indicesPerSpan = rows * 12;
			if (firstRow == 0)
				indicesPerSpan += 6;
			if (endRow == lastRow)
				indicesPerSpan += 6;
			// Reserve the last column for an open chunk's shared boundary.
			int maxSpans = Math.Min(StaticArray.Length(m_aMeshVertices) / verticesPerColumn - 1,
				StaticArray.Length(m_aMeshTextureCoordinates) / (verticesPerColumn * 2) - 1);
			maxSpans = Math.Min(maxSpans, StaticArray.Length(m_aMeshIndices) / indicesPerSpan);
			if (maxSpans < 1)
				return false;
			int firstSpan = 0;
			while (firstSpan < lastSpan)
			{
				int endSpan = layout.FindChunkEnd(firstSpan, maxSpans, rotateWaterObject, textureRepeatDistance);
				string chunkLabel = string.Format("%1_chunk_%2", label, chunkCount);
				RV_BoundaryWallChunkResources chunk = new RV_BoundaryWallChunkResources();
				chunk.Surface = SpawnSurface(world, chunkLabel,
					layout.ResolveChunkOrigin(firstSpan, endSpan, firstRow, endRow));
				if (!chunk.Surface)
					return false;
				// Register immediately so every failure path deletes this host.
				generation.WallChunks.Insert(chunk);
				if (generation.WallTranslationRoot)
					generation.WallTranslationRoot.AddChild(chunk.Surface, -1,
						EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
				int vertexCount;
				int indexCount;
				if (!BuildWallChunkGeometry(chunk.Surface, layout, firstSpan, endSpan, firstRow, endRow, vertexCount,
					indexCount, rotateRiverTextureCoordinates, rainbowTextureCoordinates))
					return false;
				// The away-facing skin is the tail of the index buffer.
				int renderIndexCount = indexCount;
				if (visible && !backing)
					renderIndexCount -= (endSpan - firstSpan) * (endRow - firstRow) * 6;
				chunk.MeshResource = CreateWallMesh(chunk.Surface, chunkLabel, vertexCount, renderIndexCount, indexCount,
					resolvedMaterial, curtainColor, visible, castShadow, layout.SpanDirection(firstSpan), rotateWaterObject);
				if (!chunk.MeshResource)
					return false;
				// Attach before another chunk or auxiliary mesh reuses the buffers.
				if (collisionLayers != 0
					&& !AttachWallCollision(chunk.Surface, chunkLabel, vertexCount, indexCount, collisionLayers))
					return false;
				if (innerWall)
				{
					if (visible)
						generation.ActiveInnerMeshes++;
					if (collisionLayers != 0)
						generation.ActiveInnerCollisionMeshes++;
				}
				else
				{
					if (visible)
						generation.ActiveOuterMeshes++;
					if (collisionLayers != 0)
						generation.ActiveOuterCollisionMeshes++;
				}
				chunkCount++;
				totalVertices += vertexCount;
				totalIndices += indexCount;
				firstSpan = endSpan;
			}
		}
		if (straightCollisionLayers != 0
			&& !BuildStraightWallCollision(generation, world, layout, label, innerWall, straightCollisionLayers))
			return false;
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=wall_chunks wall=%1 chunks=%2 spans=%3 rows=%4 vertices=%5 triangles=%6",
				label, chunkCount, lastSpan, lastRow, totalVertices, totalIndices / 3, level: LogLevel.DEBUG);
		return chunkCount > 0;
	}

	protected bool BuildStraightWallCollision(RV_BoundaryCurtainGeneration generation, BaseWorld world,
		RV_CurtainWallMeshLayout visualLayout, string label, bool innerWall, int layers)
	{
		if (!generation.CollisionTranslationRoot)
		{
			generation.CollisionTranslationRoot = SpawnSurface(world, "collision_translation_root", generation.SourceShape.GetCentre());
			if (!generation.CollisionTranslationRoot)
				return false;
		}
		int lastSpan = visualLayout.InnerSkin.Count() - 1;
		int lastRow = visualLayout.Heights.Count() - 1;
		float first = 0;
		float last = 1;
		if (!innerWall)
		{
			vector worldMin, worldMax, travelStart, travelEnd;
			world.GetBoundBox(worldMin, worldMax);
			RV_ZoneStraightWall wall = RV_ZoneStraightWall.Cast(generation.SourceShape);
			if (wall && wall.GetTravel())
			{
				travelStart = wall.GetTravel().GetStart() - wall.GetCentre();
				travelEnd = wall.GetTravel().GetDestination() - wall.GetCentre();
			}
			RV_StraightOuterCollisionSpan.Resolve(worldMin, worldMax, visualLayout.InnerSkin[0],
				visualLayout.InnerSkin[lastSpan], travelStart, travelEnd, m_fOuterThickness, first, last);
		}
		float fullLength = vector.DistanceXZ(visualLayout.InnerSkin[0], visualLayout.InnerSkin[lastSpan]);
		int sections = Math.Max(1, Math.Ceil(fullLength * (last - first) / 128));
		for (int section = 0; section < sections; section++)
		{
			float start = first + (last - first) * section / sections;
			float end = first + (last - first) * (section + 1) / sections;
			string sectionLabel = label + "_collision_" + section;
			RV_CurtainWallMeshLayout collisionLayout = new RV_CurtainWallMeshLayout();
			collisionLayout.OpenPath = true;
			collisionLayout.InnerSkin = {vector.Lerp(visualLayout.InnerSkin[0], visualLayout.InnerSkin[lastSpan], start),
				vector.Lerp(visualLayout.InnerSkin[0], visualLayout.InnerSkin[lastSpan], end)};
			collisionLayout.OuterSkin = {vector.Lerp(visualLayout.OuterSkin[0], visualLayout.OuterSkin[lastSpan], start),
				vector.Lerp(visualLayout.OuterSkin[0], visualLayout.OuterSkin[lastSpan], end)};
			collisionLayout.PerimeterU = {0, 1};
			collisionLayout.Heights = {visualLayout.Heights[0], visualLayout.Heights[lastRow]};
			RV_BoundaryWallChunkResources collision = new RV_BoundaryWallChunkResources();
			collision.Surface = SpawnSurface(world, sectionLabel, collisionLayout.ResolveChunkOrigin(0, 1, 0, 1));
			if (!collision.Surface)
				return false;
			generation.WallChunks.Insert(collision);
			generation.CollisionTranslationRoot.AddChild(collision.Surface, -1,
				EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			int vertexCount, indexCount;
			if (!BuildWallChunkGeometry(collision.Surface, collisionLayout, 0, 1, 0, 1, vertexCount, indexCount)
				|| !AttachWallCollision(collision.Surface, sectionLabel, vertexCount, indexCount, layers))
				return false;
			collision.OuterCollision = !innerWall;
			if (innerWall)
				generation.ActiveInnerCollisionMeshes++;
			else
				generation.ActiveOuterCollisionMeshes++;
		}
		return true;
	}

	// Open boundaries between chunks have no end caps or intermediate shelves.
	// Only the global top and bottom are capped. Adjacent faces share vertices
	// inside a chunk; a chunk spanning the whole loop also welds its closing seam.
	protected bool BuildWallChunkGeometry(IEntity surface, notnull RV_CurtainWallMeshLayout layout, int firstSpan,
		int endSpan, int firstRow, int endRow, out int vertexCount, out int indexCount,
		bool quarterTurnTextureCoordinates = false, bool rainbowTextureCoordinates = false)
	{
		int spans = endSpan - firstSpan;
		int rows = endRow - firstRow;
		bool closedLoop = !rainbowTextureCoordinates && !layout.OpenPath && firstSpan == 0 && endSpan == layout.InnerSkin.Count() - 1;
		bool bottomCap = firstRow == 0;
		bool topCap = endRow == layout.Heights.Count() - 1;
		int columns = spans + 1;
		if (closedLoop)
			columns = spans;
		int verticesPerColumn = (rows + 1) * 2;
		vertexCount = columns * verticesPerColumn;
		indexCount = spans * rows * 12;
		if (bottomCap)
			indexCount += spans * 6;
		if (topCap)
			indexCount += spans * 6;
		if (!surface || spans < 1 || rows < 1 || vertexCount > StaticArray.Length(m_aMeshVertices)
			|| vertexCount * 2 > StaticArray.Length(m_aMeshTextureCoordinates)
			|| indexCount > StaticArray.Length(m_aMeshIndices))
			return false;

		float wallTopY = layout.Heights[layout.Heights.Count() - 1];
		// Keep rainbow UVs within 0..1, with one turn per 100 m.
		// Whole-turn offsets preserve the colour phase across chunk boundaries.
		float rainbowOrigin = Math.Floor(layout.PerimeterU[firstSpan] / 100.0);
		for (int column = 0; column < columns; column++)
		{
			int station = firstSpan + column;
			for (int level = 0; level <= rows; level++)
			{
				float height = layout.Heights[firstRow + level];
				vector inner = layout.InnerSkin[station];
				vector outer = layout.OuterSkin[station];
				inner[1] = height;
				outer[1] = height;
				int vertex = column * verticesPerColumn + level * 2;
				m_aMeshVertices[vertex] = surface.CoordToLocal(inner);
				m_aMeshVertices[vertex + 1] = surface.CoordToLocal(outer);
				float alongWall = layout.PerimeterU[station];
				float belowTop = wallTopY - height;
				for (int skin = 0; skin < 2; skin++)
				{
					int coordinate = (vertex + skin) * 2;
					if (rainbowTextureCoordinates)
					{
						m_aMeshTextureCoordinates[coordinate] = alongWall / 100.0 - rainbowOrigin;
						m_aMeshTextureCoordinates[coordinate + 1] = 0;
					}
					else if (quarterTurnTextureCoordinates)
					{
						// A quarter turn maps (U, V) to (-V, U), keeping the handedness.
						m_aMeshTextureCoordinates[coordinate] = belowTop;
						m_aMeshTextureCoordinates[coordinate + 1] = alongWall;
					}
					else
					{
						m_aMeshTextureCoordinates[coordinate] = alongWall;
						m_aMeshTextureCoordinates[coordinate + 1] = -belowTop;
					}
				}
			}
		}
		int index = 0;
		// The outer skin is written last so a mesh without backing can stop
		// before it while collision still consumes every index.
		int outerSkinIndex = indexCount - spans * rows * 6;
		for (int span = 0; span < spans; span++)
		{
			int firstVertex = span * verticesPerColumn;
			int nextVertex = ((span + 1) % columns) * verticesPerColumn;
			for (int row = 0; row < rows; row++)
			{
				int start = firstVertex + row * 2;
				int end = nextVertex + row * 2;
				WriteQuadIndices(index, start, end, end + 2, start + 2, layout.ReverseWinding);
				WriteQuadIndices(outerSkinIndex, start + 1, end + 1, end + 3, start + 3, !layout.ReverseWinding);
				index += 6;
				outerSkinIndex += 6;
			}
			if (bottomCap)
			{
				WriteQuadIndices(index, firstVertex + 1, nextVertex + 1, nextVertex, firstVertex, layout.ReverseWinding);
				index += 6;
			}
			if (topCap)
			{
				int topStart = firstVertex + rows * 2;
				int topEnd = nextVertex + rows * 2;
				WriteQuadIndices(index, topStart, topEnd, topEnd + 1, topStart + 1, layout.ReverseWinding);
				index += 6;
			}
		}
		return true;
	}

	// Checks what was built: one flat top on the resolved plane, at least the
	// minimum clearance above the ground walked beneath the wall. The resolved
	// datum floors that walk, so water and peaks between samples still count.
	// GetSurfaceY does not prove the heightmap is ready.
	protected bool VerifyWallTop(BaseWorld world, string label, notnull array<vector> surfaceLoop,
		notnull array<vector> vertices, notnull RV_CurtainLayoutResult layout, float pathTopDatumY,
		out string failureReason)
	{
		failureReason = "";
		float topY = layout.WallTopY;
		float bottomY = layout.BottomY;
		float lowestTopY;
		float highestTopY;
		float lowestBottomY;
		float highestBottomY;
		bool measured = RV_BoundaryCurtainGeometry.MeasureWallVertices(vertices, lowestTopY, highestTopY, lowestBottomY,
			highestBottomY);
		float spread = highestTopY - lowestTopY;
		bool flat = measured && spread <= RV_WALL_TOP_FLATNESS_TOLERANCE
			&& Math.AbsFloat(highestTopY - topY) <= RV_WALL_TOP_FLATNESS_TOLERANCE
			&& Math.AbsFloat(lowestTopY - topY) <= RV_WALL_TOP_FLATNESS_TOLERANCE;
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=wall_top wall=%1 points=%2 topY=%3 lowestTopY=%4 highestTopY=%5 spread=%6 bottomY=%7 flat=%8",
				label, surfaceLoop.Count(), topY, lowestTopY, highestTopY, spread, bottomY, flat, level: LogLevel.DEBUG);
		if (!flat)
		{
			failureReason = "top_not_flat";
			PrintFormat("RV_CURTAIN event=wall_top_violation wall=%1 reason=top_not_flat spread=%2 tolerance=%3 topY=%4",
				label, spread, RV_WALL_TOP_FLATNESS_TOLERANCE, topY, level: LogLevel.ERROR);
			return false;
		}
		if (!world)
		{
			failureReason = "surface_height_unavailable";
			PrintFormat("RV_CURTAIN event=wall_top_violation wall=%1 reason=%2", label, failureReason, level: LogLevel.ERROR);
			return false;
		}

		int startedAt = System.GetTickCount();
		int reads;
		float highestGroundY = RV_CurtainSurfaceHeightResolver.MeasureHighestSurfaceAlongLoop(world, surfaceLoop,
			RV_WALL_CLEARANCE_CHECK_STEP, reads);
		highestGroundY = Math.Max(highestGroundY, pathTopDatumY);
		float measuredClearance = lowestTopY - highestGroundY;
		float minimumClearance = layout.MinimumClearanceAboveHighestTerrain;
		bool met = measuredClearance >= minimumClearance - RV_WALL_CLEARANCE_TOLERANCE;
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=wall_clearance wall=%1 minimumClearance=%2 highestGroundY=%3 measuredClearance=%4 step=%5 reads=%6 elapsedMs=%7 met=%8",
				label, minimumClearance, highestGroundY, measuredClearance, RV_WALL_CLEARANCE_CHECK_STEP, reads,
				System.GetTickCount() - startedAt, met, level: LogLevel.DEBUG);
		if (!met)
		{
			failureReason = "below_minimum_clearance";
			PrintFormat("RV_CURTAIN event=wall_top_violation wall=%1 reason=below_minimum_clearance measuredClearance=%2 minimumClearance=%3 highestGroundY=%4 topY=%5",
				label, measuredClearance, minimumClearance, highestGroundY, topY, level: LogLevel.ERROR);
		}
		return met;
	}

	// Uploads the wall buffers; a collision-only host stays hidden. A visible
	// wall that casts also carries the shadow-caster material over both skins
	// (shadowIndexCount), because water and glass wall materials never draw
	// into the shadow map, whatever their CastShadow flag.
	protected Resource CreateWallMesh(IEntity surface, string label, int vertexCount, int indexCount, int shadowIndexCount,
		ResourceName material, int curtainColor, bool visible, bool castShadow, vector wallTangent, bool quarterTurnObject)
	{
		if (!surface)
			return null;

		// The engine skips a one-span quarter-turned host while its small
		// footprint sits in a band about 160 to 166 m ahead of the camera (at a
		// 62 degree field of view). A zero-area triangle 12 m to either side
		// widens the bounds past that band. The static collider reads the
		// caller's counts, so the three borrowed index slots are restored.
		int visualVertexCount = vertexCount;
		int visualIndexCount = indexCount;
		int borrowedIndices[3];
		if (quarterTurnObject)
		{
			float boundsReach = 12;
			m_aMeshVertices[vertexCount] = Vector(-boundsReach, 0, -boundsReach);
			m_aMeshVertices[vertexCount + 1] = Vector(boundsReach, 0, boundsReach);
			m_aMeshVertices[vertexCount + 2] = vector.Zero;
			for (int coordinate = vertexCount * 2; coordinate < (vertexCount + 3) * 2; coordinate++)
				m_aMeshTextureCoordinates[coordinate] = 0;
			for (int borrowedSlot = 0; borrowedSlot < 3; borrowedSlot++)
				borrowedIndices[borrowedSlot] = m_aMeshIndices[indexCount + borrowedSlot];
			m_aMeshIndices[indexCount] = vertexCount;
			m_aMeshIndices[indexCount + 1] = vertexCount + 2;
			m_aMeshIndices[indexCount + 2] = vertexCount + 1;
			visualVertexCount += 3;
			visualIndexCount += 3;
		}

		int surfaceCount = 1;
		if (visible && castShadow)
			surfaceCount = 2;
		int surfaceVertexCounts[2];
		surfaceVertexCounts[0] = visualVertexCount;
		surfaceVertexCounts[1] = vertexCount;
		int surfaceIndexCounts[2];
		surfaceIndexCounts[0] = visualIndexCount;
		surfaceIndexCounts[1] = shadowIndexCount;
		string materials[2];
		materials[0] = material;
		// Passed straight to the mesh as the roof tiles do: the default names no
		// GUID, and loading it logs a resource error for every chunk. The roof's
		// material setting does not reach the walls.
		materials[1] = RV_DEFAULT_SHADOW_CASTER_MATERIAL;
		Resource meshResource = MeshObject.Create(surfaceCount, surfaceVertexCounts, surfaceIndexCounts, materials,
			MeshObjectFlags.UPDATE_BOUNDBOX);
		if ((!meshResource || !meshResource.IsValid()) && material != RV_VARIANT_1_CURTAIN_MATERIAL)
		{
			PrintFormat("RV_CURTAIN event=material_fallback wall=%1 configured=%2 fallback=%3", label, material,
				RV_VARIANT_1_CURTAIN_MATERIAL, level: LogLevel.WARNING);
			material = RV_VARIANT_1_CURTAIN_MATERIAL;
			materials[0] = material;
			meshResource = MeshObject.Create(surfaceCount, surfaceVertexCounts, surfaceIndexCounts, materials,
				MeshObjectFlags.UPDATE_BOUNDBOX);
		}
		if (!meshResource || !meshResource.IsValid())
		{
			PrintFormat("RV_CURTAIN event=mesh_failed wall=%1 reason=create_failed material=%2", label, material,
				level: LogLevel.ERROR);
			return null;
		}

		MeshObject meshObject = meshResource.GetResource().ToMeshObject();
		if (!meshObject)
		{
			PrintFormat("RV_CURTAIN event=mesh_failed wall=%1 reason=conversion_failed", label, level: LogLevel.ERROR);
			return null;
		}

		// MatWaterPool responds to the object frame, not the uploaded UV turn.
		// Rotate the host and counter-transform its vertices before either the
		// visual mesh or static collider consumes them. World geometry stays put.
		if (quarterTurnObject)
		{
			vector originalTransform[4];
			surface.GetWorldTransform(originalTransform);
			// Before the quarter turn: X is the face normal, Y is world up,
			// Z follows the wall. Afterward Y follows the wall and Z points down.
			vector rotatedTransform[4];
			rotatedTransform[0] = Vector(wallTangent[2], 0, -wallTangent[0]);
			rotatedTransform[1] = wallTangent;
			rotatedTransform[2] = Vector(0, -1, 0);
			rotatedTransform[3] = originalTransform[3];
			surface.SetTransform(rotatedTransform);
			for (int vertex = 0; vertex < visualVertexCount; vertex++)
			{
				vector worldVertex = m_aMeshVertices[vertex].Multiply4(originalTransform);
				m_aMeshVertices[vertex] = surface.CoordToLocal(worldVertex);
			}
		}
		meshObject.UpdateVerts(0, m_aMeshVertices, m_aMeshTextureCoordinates);
		meshObject.UpdateIndices(0, m_aMeshIndices);
		if (quarterTurnObject)
		{
			for (int restoredSlot = 0; restoredSlot < 3; restoredSlot++)
				m_aMeshIndices[indexCount + restoredSlot] = borrowedIndices[restoredSlot];
		}
		// After the restore: the borrowed slots can hold away-skin indices.
		if (surfaceCount == 2)
		{
			meshObject.UpdateVerts(1, m_aMeshVertices, m_aMeshTextureCoordinates);
			meshObject.UpdateIndices(1, m_aMeshIndices);
		}
		surface.SetObject(meshObject, "");
		if (!visible)
			surface.SetCameraMask(0);
		FinalizeSurfaceLink(surface, label);
		if (visible)
			ApplyCurtainColor(surface, label, curtainColor);
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=wall_chunk wall=%1 vertices=%2 triangles=%3", label, vertexCount, indexCount / 3, level: LogLevel.DEBUG);
		return meshResource;
	}

	protected void WriteQuadIndices(int firstIndex, int bottomStart, int bottomEnd, int topEnd, int topStart,
		bool reverseWinding)
	{
		if (reverseWinding)
		{
			m_aMeshIndices[firstIndex] = bottomStart;
			m_aMeshIndices[firstIndex + 1] = topEnd;
			m_aMeshIndices[firstIndex + 2] = bottomEnd;
			m_aMeshIndices[firstIndex + 3] = bottomStart;
			m_aMeshIndices[firstIndex + 4] = topStart;
			m_aMeshIndices[firstIndex + 5] = topEnd;
			return;
		}

		m_aMeshIndices[firstIndex] = bottomStart;
		m_aMeshIndices[firstIndex + 1] = bottomEnd;
		m_aMeshIndices[firstIndex + 2] = topEnd;
		m_aMeshIndices[firstIndex + 3] = bottomStart;
		m_aMeshIndices[firstIndex + 4] = topEnd;
		m_aMeshIndices[firstIndex + 5] = topStart;
	}

	protected void WriteDoubleSidedQuadIndices(int firstIndex, int firstVertex, int secondVertex, int thirdVertex,
		int fourthVertex)
	{
		m_aMeshIndices[firstIndex] = firstVertex;
		m_aMeshIndices[firstIndex + 1] = secondVertex;
		m_aMeshIndices[firstIndex + 2] = thirdVertex;
		m_aMeshIndices[firstIndex + 3] = firstVertex;
		m_aMeshIndices[firstIndex + 4] = thirdVertex;
		m_aMeshIndices[firstIndex + 5] = fourthVertex;
		m_aMeshIndices[firstIndex + 6] = thirdVertex;
		m_aMeshIndices[firstIndex + 7] = secondVertex;
		m_aMeshIndices[firstIndex + 8] = firstVertex;
		m_aMeshIndices[firstIndex + 9] = fourthVertex;
		m_aMeshIndices[firstIndex + 10] = thirdVertex;
		m_aMeshIndices[firstIndex + 11] = firstVertex;
	}

	protected void ApplyCurtainColor(IEntity surface, string label, int curtainColor)
	{
		if (!surface)
			return;

		ParametricMaterialInstanceComponent materialInstance = ParametricMaterialInstanceComponent.Cast(
			surface.FindComponent(ParametricMaterialInstanceComponent));
		if (!materialInstance)
		{
			PrintFormat("RV_CURTAIN event=color_unavailable wall=%1 reason=missing_parametric_material_component", label,
				level: LogLevel.WARNING);
			return;
		}

		materialInstance.SetColor(curtainColor);
	}

	protected static vector ResolveSurfaceOrigin(notnull array<vector> loop)
	{
		if (loop.IsEmpty())
			return vector.Zero;

		vector minimum = loop[0];
		vector maximum = loop[0];
		foreach (vector point : loop)
		{
			for (int axis = 0; axis < 3; axis++)
			{
				minimum[axis] = Math.Min(minimum[axis], point[axis]);
				maximum[axis] = Math.Max(maximum[axis], point[axis]);
			}
		}
		return (minimum + maximum) * 0.5;
	}

	// One flat, double-sided unit square on local X and Z. Every shadow caster
	// tile shares it and stretches it to its own rectangle.
	protected Resource CreateShadowCasterTileMesh(ResourceName material)
	{
		m_aMeshVertices[0] = Vector(0, 0, 0);
		m_aMeshVertices[1] = Vector(0, 0, 1);
		m_aMeshVertices[2] = Vector(1, 0, 1);
		m_aMeshVertices[3] = Vector(1, 0, 0);
		m_aMeshTextureCoordinates[0] = 0;
		m_aMeshTextureCoordinates[1] = 0;
		m_aMeshTextureCoordinates[2] = 0;
		m_aMeshTextureCoordinates[3] = 1;
		m_aMeshTextureCoordinates[4] = 1;
		m_aMeshTextureCoordinates[5] = 1;
		m_aMeshTextureCoordinates[6] = 1;
		m_aMeshTextureCoordinates[7] = 0;
		WriteDoubleSidedQuadIndices(0, 0, 1, 2, 3);

		int surfaceVertexCounts[1];
		surfaceVertexCounts[0] = 4;
		int surfaceIndexCounts[1];
		surfaceIndexCounts[0] = 12;
		string materials[1];
		materials[0] = material;
		Resource meshResource = MeshObject.Create(1, surfaceVertexCounts, surfaceIndexCounts, materials,
			MeshObjectFlags.UPDATE_BOUNDBOX);
		if (!meshResource || !meshResource.IsValid())
			return null;

		MeshObject meshObject = meshResource.GetResource().ToMeshObject();
		if (!meshObject)
			return null;

		meshObject.UpdateVerts(0, m_aMeshVertices, m_aMeshTextureCoordinates);
		meshObject.UpdateIndices(0, m_aMeshIndices);
		return meshResource;
	}

	protected void FinalizeSurfaceLink(IEntity surface, string label)
	{
		if (!surface || surface.IsDeleted())
			return;

		if (surface.GetVObject())
			surface.SetVComponentFlags(VCFlags.DYNAMICBBOX | VCFlags.NOFILTER);
		surface.SetFlags(EntityFlags.UPDATE_LINK);
		surface.Update();
		vector worldMinimum;
		vector worldMaximum;
		surface.GetWorldBounds(worldMinimum, worldMaximum);
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=world_bounds wall=%1 phase=relinked minimum=%2 maximum=%3 size=%4", label,
				worldMinimum, worldMaximum, worldMaximum - worldMinimum, level: LogLevel.DEBUG);
	}

	protected bool AttachWallCollision(IEntity surface, string label, int vertexCount, int indexCount, int layers)
	{
		if (!surface || surface.IsDeleted() || layers == 0 || surface.GetPhysics())
			return false;

		if (!m_CollisionMaterialResource || !m_CollisionMaterialResource.IsValid())
			m_CollisionMaterialResource = Resource.Load(RV_DEFAULT_COLLISION_MATERIAL);
		if (!m_CollisionMaterialResource || !m_CollisionMaterialResource.IsValid())
		{
			PrintFormat("RV_CURTAIN event=wall_collision_failed wall=%1 reason=invalid_collision_material resource=%2",
				label, RV_DEFAULT_COLLISION_MATERIAL, level: LogLevel.ERROR);
			return false;
		}

		// Straight Static walls use one native box per collision section of at
		// most 128 m and never fall back to a mesh.
		if (m_RuntimeShape && m_RuntimeShape.HasOpenBoundary() && (layers & EPhysicsLayerDefs.Static) != 0)
			return AttachStraightWallBoxCollision(surface, label, vertexCount, layers);

		PhysicsGeom geometry = PhysicsGeom.CreateTriMesh(m_aMeshVertices, m_aMeshIndices, vertexCount, indexCount);
		if (!geometry)
			return false;

		PhysicsGeomDef geometries[1];
		geometries[0] = new PhysicsGeomDef("RV_" + label + "_Wall", geometry, RV_DEFAULT_COLLISION_MATERIAL, layers);
		Math3D.MatrixIdentity4(geometries[0].Frame);
		Physics physics = Physics.CreateStaticEx(surface, geometries);
		if (!physics)
		{
			geometry.Destroy();
			PrintFormat("RV_CURTAIN event=wall_collision_failed wall=%1 reason=create_static", label, level: LogLevel.ERROR);
			return false;
		}

		surface.SetFlags(EntityFlags.TRACEABLE, true);
		FinalizeSurfaceLink(surface, label);
		// Report the mask stored on the native collider after surface linking.
		int geometryCount = physics.GetNumGeoms();
		int actualLayers = -1;
		if (geometryCount > 0)
			actualLayers = physics.GetGeomInteractionLayer(0);
		bool layersMatch = geometryCount == 1 && actualLayers == layers;
		if (m_bDebugLogging)
			PrintFormat("RV_CURTAIN event=wall_collision wall=%1 geometries=%2 vertices=%3 triangles=%4 requestedLayers=%5 actualLayers=%6 layersMatch=%7",
				label, geometryCount, vertexCount, indexCount / 3, layers, actualLayers, layersMatch, level: LogLevel.DEBUG);
		return true;
	}

	protected bool AttachStraightWallBoxCollision(IEntity surface, string label, int vertexCount, int layers)
	{
		array<vector> edge = {};
		m_RuntimeShape.GetStraightBoundarySegments(edge);
		vector tangent = edge[1] - edge[0];
		tangent[1] = 0;
		tangent.Normalize();
		vector normal = Vector(-tangent[2], 0, tangent[0]);
		vector axes[3];
		// Box hosts are never rotated, so the wall's world basis is also local.
		axes[0] = tangent;
		axes[1] = vector.Up;
		axes[2] = normal;
		vector minimum = Vector(float.MAX, float.MAX, float.MAX);
		vector maximum = -minimum;
		for (int vertexIndex = 0; vertexIndex < vertexCount; vertexIndex++)
		{
			for (int component = 0; component < 3; component++)
			{
				float projection = vector.Dot(m_aMeshVertices[vertexIndex], axes[component]);
				minimum[component] = Math.Min(minimum[component], projection);
				maximum[component] = Math.Max(maximum[component], projection);
			}
		}
		vector dimensions = maximum - minimum;
		vector centre = (minimum + maximum) * 0.5;
		PhysicsGeom geometry = PhysicsGeom.CreateBox(dimensions);
		if (!geometry)
			return false;
		PhysicsGeomDef geometries[1];
		geometries[0] = new PhysicsGeomDef("RV_" + label + "_Box", geometry, RV_DEFAULT_COLLISION_MATERIAL, layers);
		geometries[0].Frame[0] = axes[0];
		geometries[0].Frame[1] = axes[1];
		geometries[0].Frame[2] = axes[2];
		geometries[0].Frame[3] = axes[0] * centre[0] + axes[1] * centre[1] + axes[2] * centre[2];
		Physics physics = Physics.CreateStaticEx(surface, geometries);
		if (!physics)
		{
			geometry.Destroy();
			return false;
		}
		surface.SetFlags(EntityFlags.TRACEABLE, true);
		FinalizeSurfaceLink(surface, label);
		return true;
	}

	// Validation fixtures that trace the whole wall far from any subject
	// override this to keep every collision host live.
	protected bool UseWallCollisionProximity() { return true; }

	// Every machine gates the collision it built. The first refresh runs at
	// commit, so far hosts of a new generation leave physics immediately.
	protected void StartWallCollisionActivity(RV_BoundaryCurtainGeneration generation)
	{
		StopWallCollisionActivity();
		if (!GetGame())
			return;
		if (UseWallCollisionProximity())
		{
			RV_WallCollisionActivity activity = new RV_WallCollisionActivity();
			activity.Register(generation.WallChunks, generation.CollisionTranslationRoot);
			if (activity.GetSectionCount() > 0) generation.CollisionActivity = activity;
		}
		if (!generation.CollisionActivity && !HasSoftContact(generation)) return;
		RefreshWallCollision();
		GetGame().GetCallqueue().CallLater(RefreshWallCollision, RV_WallCollisionActivity.REFRESH_MS, true);
	}

	protected void StopWallCollisionActivity()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RefreshWallCollision);
	}

	protected void RefreshWallCollision()
	{
		if (m_bSpawningStopped || !m_ActiveGeneration)
			return;
		if (m_ActiveGeneration.CollisionActivity) m_ActiveGeneration.CollisionActivity.Refresh();
		m_WallContact.Refresh();
		if (m_ActiveGeneration.MovingWallContact) m_ActiveGeneration.MovingWallContact.Refresh();
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		m_WallContact.Step(timeSlice);
		if (m_ActiveGeneration && m_ActiveGeneration.MovingWallContact)
			m_ActiveGeneration.MovingWallContact.Step(timeSlice);
	}

	protected bool HasSoftContact(notnull RV_BoundaryCurtainGeneration generation)
	{
		return m_WallContact.Enabled() || (generation.MovingWallContact && generation.MovingWallContact.Enabled());
	}

	protected void RefreshProbeBoundsDebug(RV_BoundaryCurtainGeneration generation)
	{
		if (!generation)
			return;
		generation.ProbeBoundsDebug = null;
		if (!m_EnvironmentProbe || !m_EnvironmentProbe.m_bCurtainEnvironmentProbeDebugBounds || System.IsConsoleApp()
			|| generation.ActiveProbeVolumes < 1)
			return;
		generation.ProbeBoundsDebug = new RV_ProbeBoundsDebug();
		foreach (RV_BoundaryProbeVolumeResources box : generation.ProbeVolumeResources)
			generation.ProbeBoundsDebug.AddBox(box.Centre, box.Tangent, box.Outward, box.Size);
	}

	protected void CommitCurtainGeneration(notnull RV_BoundaryCurtainGeneration generation)
	{
		m_iGenerationBuilds++;
		RV_BoundaryCurtainGeneration previousGeneration = m_ActiveGeneration;
		m_ActiveGeneration = generation;
		// Terrain/settings rebuilds replace collider entities. Install the same
		// pairs before disposing the old generation, with no collision gap.
		if (previousGeneration)
		{
			foreach (IEntity vehicle, RV_StraightWallWreckCollisionResources resources : previousGeneration.WreckCollisions)
				ExcludeStraightWallWreck(vehicle);
		}
		RefreshProbeBoundsDebug(generation);
		m_iSettledSnapshot = generation.SnapshotSerial;
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZoneProvider);
		RV_OuterCurtainSettings outer = configuration.GetOuterCurtainSettings();
		m_WallContact.Bind(generation, m_Owner, outer,
			m_bCurtainEnabled && m_bOuterCurtainCollisionEnabled && outer.m_bSoftContactEnabled);
		BindZoneMovingWallContact(generation, outer);
		StartWallCollisionActivity(generation);
		if (HasSoftContact(generation))
		{
			SetEventMask(m_Owner, EntityEvent.FIXEDFRAME);
			m_Owner.SetFlags(EntityFlags.ACTIVE);
		}
		else
			ClearEventMask(m_Owner, EntityEvent.FIXEDFRAME);
		DestroyCurtainGeneration(previousGeneration);
		CancelCurtainRebuildRetry();
	}

	// What the match root does not delete with the wall hosts: wreck pair
	// exclusions, the collision gate and the top-level runtime entities.
	protected void ReleaseUnparentedResources(notnull RV_BoundaryCurtainGeneration generation)
	{
		if (generation == m_ActiveGeneration)
			m_WallContact.Release();
		if (generation.MovingWallContact)
			generation.MovingWallContact.Release();
		generation.MovingWallContact = null;
		// PhysicsBlock is a native pointer requiring explicit removal before
		// either wall host deletion or world teardown.
		foreach (IEntity vehicle, RV_StraightWallWreckCollisionResources resources : generation.WreckCollisions)
			resources.Release(m_Owner);
		generation.WreckCollisions.Clear();
		if (generation.CollisionActivity)
			generation.CollisionActivity.Release();
		generation.CollisionActivity = null;
		foreach (RV_BoundaryProbeVolumeResources probeResources : generation.ProbeVolumeResources)
		{
			if (!probeResources || !probeResources.ProbeEntity || probeResources.ProbeEntity.IsDeleted())
				continue;

			SCR_EntityHelper.DeleteEntityAndChildren(probeResources.ProbeEntity);
			probeResources.ProbeEntity = null;
		}
		foreach (RV_BoundaryOccluderResources occluderResources : generation.ObjectOccluderResources)
		{
			if (!occluderResources || !occluderResources.OccluderEntity || occluderResources.OccluderEntity.IsDeleted())
				continue;

			SCR_EntityHelper.DeleteEntityAndChildren(occluderResources.OccluderEntity);
			occluderResources.OccluderEntity = null;
		}
		foreach (IEntity proxy : generation.FarShadowProxies)
		{
			if (proxy && !proxy.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(proxy);
		}
		generation.FarShadowProxies.Clear();
		generation.ProbeVolumeResources.Clear();
		generation.ProbeBoundsDebug = null;
		generation.ObjectOccluderResources.Clear();
		generation.ActiveProbeVolumes = 0;
		generation.ActiveInnerOccluders = 0;
		generation.ActiveOuterOccluders = 0;
	}

	protected void DestroyCurtainGeneration(RV_BoundaryCurtainGeneration generation)
	{
		if (!generation)
			return;

		DestroyCurtainGeneration(generation.MovingWall);
		generation.MovingWall = null;
		ReleaseUnparentedResources(generation);

		if (generation.ShadowCasterTileRoot && !generation.ShadowCasterTileRoot.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(generation.ShadowCasterTileRoot);
		generation.ShadowCasterTileRoot = null;
		generation.ShadowCasterTileMesh = null;

		foreach (RV_BoundaryWallChunkResources chunk : generation.WallChunks)
		{
			if (!chunk)
				continue;

			if (chunk.Surface && !chunk.Surface.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(chunk.Surface);
			chunk.Surface = null;
			chunk.MeshResource = null;
		}
		if (generation.WallTranslationRoot && !generation.WallTranslationRoot.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(generation.WallTranslationRoot);
		generation.WallTranslationRoot = null;
		if (generation.CollisionTranslationRoot && !generation.CollisionTranslationRoot.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(generation.CollisionTranslationRoot);
		generation.CollisionTranslationRoot = null;

		generation.WallChunks.Clear();
		generation.ActivePassThroughWalls = 0;
		generation.ActiveInnerMeshes = 0;
		generation.ActiveOuterMeshes = 0;
		generation.ActiveShadowCasterTiles = 0;
		generation.ActiveOuterCollisionMeshes = 0;
		generation.ActiveInnerCollisionMeshes = 0;
		generation.ActiveRoofCollisionMeshes = 0;
	}

	protected void ClearCurtains()
	{
		CancelCurtainBuildJob();
		StopWallCollisionActivity();
		m_WallContact.Release();
		ClearEventMask(m_Owner, EntityEvent.FIXEDFRAME);
		m_iSettledSnapshot = -1;
		RV_BoundaryCurtainGeneration previousGeneration = m_ActiveGeneration;
		m_ActiveGeneration = null;
		DestroyCurtainGeneration(previousGeneration);
	}

	// A failed rebuild of the active revision keeps serving it. A different
	// authoritative revision clears it, so old collision never outlives the
	// rules' boundary and all consumers stay on the same revision.
	protected bool ClearStaleCurtainGeneration(int requestedSnapshotSerial)
	{
		if (!m_ActiveGeneration || m_ActiveGeneration.SnapshotSerial == requestedSnapshotSerial)
			return false;

		ClearCurtains();
		return true;
	}

	// Resource failures may retry against a retained generation. A wall that
	// violates its resolved height contract must clear every generation,
	// including runtime probes and a prior build of the same revision.
	protected void HandleWallGeometryFailure(notnull RV_BoundaryCurtainGeneration generation, string wall,
		string validationFailure)
	{
		if (validationFailure.IsEmpty())
		{
			FailCurtainBuild(generation, wall + "_wall_geometry");
			return;
		}

		int snapshotSerial = generation.SnapshotSerial;
		DestroyCurtainGeneration(generation);
		CancelCurtainRebuildRetry();
		ClearCurtains();
		// Withdrawal publishes synchronously, so release the rejected resources
		// before notifying the provider and its other presentation consumers.
		bool zoneUnavailable = false;
		if (m_PlayZoneProvider)
			zoneUnavailable = m_PlayZoneProvider.RejectPresentation(snapshotSerial, validationFailure);
		PrintFormat("RV_CURTAIN event=build_failed reason=%1 wall=%2 action=cleared_invalid_generation snapshot=%3 retry=stopped zoneUnavailable=%4",
			validationFailure, wall, snapshotSerial, zoneUnavailable, level: LogLevel.ERROR);
	}

	protected void FailCurtainBuild(notnull RV_BoundaryCurtainGeneration generation, string reason, bool retry = true)
	{
		DestroyCurtainGeneration(generation);
		LogCurtainBuildFailure(reason, generation.SnapshotSerial, retry);
	}

	protected void LogCurtainBuildFailure(string reason, int requestedSnapshotSerial, bool retry = true)
	{
		string action = "retained_same_revision";
		if (ClearStaleCurtainGeneration(requestedSnapshotSerial))
			action = "cleared_stale_revision";

		if (m_iLastBuildFailureSnapshot != requestedSnapshotSerial || m_sLastBuildFailureReason != reason)
		{
			string retryAction = "stopped";
			if (retry)
				retryAction = "scheduled";
			PrintFormat("RV_CURTAIN event=build_failed reason=%1 action=%2 snapshot=%3 retry=%4 retryMs=%5", reason,
				action, requestedSnapshotSerial, retryAction, m_iRebuildRetryDelayMs, level: LogLevel.ERROR);
			m_iLastBuildFailureSnapshot = requestedSnapshotSerial;
			m_sLastBuildFailureReason = reason;
		}

		if (retry)
			ScheduleCurtainRebuildRetry(reason, requestedSnapshotSerial);
	}

	protected void ScheduleCurtainRebuildRetry(string reason, int requestedSnapshotSerial)
	{
		if (m_bSpawningStopped || !m_bPresentationInitialized || !m_Owner || !GetGame())
			return;
		if (m_iRebuildAttempts >= RV_REBUILD_MAX_ATTEMPTS)
		{
			if (m_iRebuildAttempts == RV_REBUILD_MAX_ATTEMPTS)
			{
				PrintFormat("RV_CURTAIN event=build_retry_exhausted reason=%1 snapshot=%2 attempts=%3", reason,
					requestedSnapshotSerial, RV_REBUILD_MAX_ATTEMPTS, level: LogLevel.ERROR);
				m_iRebuildAttempts++;
			}
			return;
		}

		m_iRebuildAttempts++;
		GetGame().GetCallqueue().Remove(RebuildCurtains);
		GetGame().GetCallqueue().CallLater(RebuildCurtains, m_iRebuildRetryDelayMs, false);
		m_iRebuildRetryDelayMs = Math.Min(m_iRebuildRetryDelayMs * 2, RV_RETRY_MAX_MS);
	}

	protected void CancelCurtainRebuildRetry()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RebuildCurtains);

		m_iRebuildRetryDelayMs = RV_RETRY_MS;
		m_iRebuildAttempts = 0;
		m_iLastBuildFailureSnapshot = -1;
		m_sLastBuildFailureReason = "";
	}

	override protected bool ApplyConfiguration(notnull RV_ZoneConfigurationComponent configuration)
	{
		m_ShadowCaster = configuration.GetShadowCaster();
		m_EnvironmentProbe = configuration.GetEnvironmentProbe();
		m_bCurtainEnabled = configuration.GetCurtainEnabled();
		m_bRoofEnabled = configuration.GetRoofEnabled();
		m_bEnvironmentEnabled = configuration.GetEnvironmentEnabled();
		m_bOuterCurtainEnabled = configuration.GetOuterCurtainEnabled();
		m_bOuterCurtainCollisionEnabled = configuration.GetOuterCurtainCollisionEnabled();
		m_aPassThroughWalls = {};
		configuration.ResolvePassThroughWalls(m_aPassThroughWalls);
		m_rOuterCurtainMaterial = configuration.GetOuterCurtainMaterial();
		m_fOuterBounds = configuration.GetOuterBounds();
		return true;
	}

	override protected void CancelPresentation()
	{
		CancelCurtainRebuildRetry();
		ClearCurtains();
	}

	override protected void OnProviderCleared(int snapshotSerial)
	{
		super.OnProviderCleared(snapshotSerial);
		m_iSettledSnapshot = snapshotSerial;
		if (m_bPresentationInitialized)
			CancelPresentationInitializationRetry();
		if (m_bDebugLogging)
			Print("RV_CURTAIN event=provider_cleared action=cleared", LogLevel.DEBUG);
	}

	override protected void OnConfigurationUnavailable(int snapshotSerial)
	{
		CancelCurtainBuildJob();
		if (ClearStaleCurtainGeneration(snapshotSerial))
			PrintFormat("RV_CURTAIN event=configuration_unavailable action=cleared_stale_revision snapshot=%1",
				snapshotSerial, level: LogLevel.ERROR);
		m_bPresentationInitialized = false;
		CancelCurtainRebuildRetry();
		SchedulePresentationInitializationRetry();
	}

	override protected void OnProviderUnavailable(RV_EPlayZoneStatus status, int snapshotSerial)
	{
		super.OnProviderUnavailable(status, snapshotSerial);
		PrintFormat("RV_CURTAIN event=provider_unavailable action=cleared status=%1 snapshot=%2", status, snapshotSerial,
			level: LogLevel.WARNING);
	}

	override protected bool ShouldDeferMotionPresentation(RV_PlayZoneComponent provider) { return false; }

	override protected bool TryTranslatePresentation(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int serial)
	{
		if (!m_bPresentationInitialized || !m_ActiveGeneration || m_bSpawningStopped)
			return false;
		vector delta;
		if (!RV_StraightWallTranslation.Resolve(provider, m_ActiveGeneration.SourceShape, snapshot, delta))
			return false;
		// A generation that built nothing, such as a dedicated server with outer
		// collision off, has no heights to match; resolving a layout for it
		// would fail the match below and rebuild on every movement step. Soft
		// contact keeps its layout on such a server, and its field must follow.
		if (!m_WallContact.Enabled() && m_ActiveGeneration.WallChunks.IsEmpty() && !m_ActiveGeneration.ShadowCasterTileRoot
			&& m_ActiveGeneration.ProbeVolumeResources.IsEmpty() && m_ActiveGeneration.ObjectOccluderResources.IsEmpty()
			&& m_ActiveGeneration.FarShadowProxies.IsEmpty())
		{
			CommitTranslation(snapshot, serial);
			return true;
		}
		float builtBottomY = 0;
		float builtTopY = 0;
		if (m_ActiveGeneration.Layout)
		{
			builtBottomY = m_ActiveGeneration.Layout.BottomY;
			builtTopY = m_ActiveGeneration.Layout.WallTopY;
		}
		RV_CurtainLayoutResult layout;
		string failure;
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, provider);
		if (!RV_CurtainLayoutResolver.ResolveRevision(provider, serial, snapshot, m_Owner.GetWorld(), configuration, layout, failure))
			return false;
		// Update the contact plane or wake native bodies before translating
		// collision or scheduling its terrain rebuild.
		if (m_ActiveGeneration.ActiveOuterCollisionMeshes > 0 || m_WallContact.Enabled())
			m_WallContact.BeforeMove(m_Owner.GetWorld(), layout.OuterLoop, Math.Min(layout.BottomY, builtBottomY),
				Math.Max(layout.WallTopY, builtTopY), m_fOuterThickness, delta, this);
		if (Math.AbsFloat(layout.WallTopY - builtTopY) > 0.001 || Math.AbsFloat(layout.BottomY - builtBottomY) > 0.001)
			return false;
		m_ActiveGeneration.StraightOuterStart = layout.OuterLoop[0];
		m_ActiveGeneration.StraightOuterEnd = layout.OuterLoop[1];
		if (RV_VeilMotionComponent.ShouldUpdateStraightWallVisuals(provider) && m_ActiveGeneration.WallTranslationRoot)
		{
			// Use the absolute published centre, avoiding accumulated per-step
			// float error at the far ends of a world-spanning wall.
			vector wallTransform[4];
			m_ActiveGeneration.WallTranslationRoot.GetWorldTransform(wallTransform);
			wallTransform[3] = snapshot.GetCentre();
			m_ActiveGeneration.WallTranslationRoot.SetWorldTransform(wallTransform);
		}
		if (!RV_VeilMotionComponent.ShouldUpdateStraightWallEffects(provider))
		{
			CommitTranslation(snapshot, serial);
			return true;
		}
		// Effects catch up from their last displayed position. Native blocking
		// walls never skip an effects update, so their collision stays in step.
		delta = snapshot.GetCentre() - m_ActiveGeneration.EffectsCentre;
		delta[1] = 0;
		if (m_ActiveGeneration.CollisionTranslationRoot)
		{
			vector collisionTransform[4];
			m_ActiveGeneration.CollisionTranslationRoot.GetWorldTransform(collisionTransform);
			collisionTransform[3] = snapshot.GetCentre();
			m_ActiveGeneration.CollisionTranslationRoot.SetWorldTransform(collisionTransform);
			// With every section suspended there is nothing to commit. A section
			// applies the current transform itself when it becomes live again.
			if (!m_ActiveGeneration.CollisionActivity || m_ActiveGeneration.CollisionActivity.GetLiveCount() > 0)
				m_ActiveGeneration.CollisionTranslationRoot.Update();
		}
		RV_StraightWallTranslation.MoveEntity(m_ActiveGeneration.ShadowCasterTileRoot, delta);
		foreach (RV_BoundaryOccluderResources occluder : m_ActiveGeneration.ObjectOccluderResources)
			RV_StraightWallTranslation.MoveEntity(occluder.OccluderEntity, delta);
		foreach (IEntity proxy : m_ActiveGeneration.FarShadowProxies)
			RV_StraightWallTranslation.MoveEntity(proxy, delta);
		foreach (RV_BoundaryProbeVolumeResources volume : m_ActiveGeneration.ProbeVolumeResources)
		{
			volume.Centre = volume.Centre + delta;
			RV_StraightWallTranslation.MoveEntity(volume.ProbeEntity, delta);
			EnvironmentProbeEntity probe = EnvironmentProbeEntity.Cast(volume.ProbeEntity);
			if (probe)
				probe.SetProbePosition(volume.Centre, true);
		}
		RefreshProbeBoundsDebug(m_ActiveGeneration);
		m_ActiveGeneration.EffectsCentre = snapshot.GetCentre();
		CommitTranslation(snapshot, serial);
		return true;
	}

	protected void CommitTranslation(RV_ZoneShape snapshot, int serial)
	{
		m_ActiveGeneration.SourceShape = snapshot;
		m_ActiveGeneration.SnapshotSerial = serial;
		m_iSettledSnapshot = serial;
		m_iTranslationUpdates++;
		CancelCurtainRebuildRetry();
	}
}
