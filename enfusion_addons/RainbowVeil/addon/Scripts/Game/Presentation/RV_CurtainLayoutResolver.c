// Shared curtain-path and flat-top resolution for the curtain and its smoke.
// Every wall shares one flat top: the highest terrain or water on any path plus
// the minimum clearance. Moving straight walls fit their buried floor to the route.

// One resolved pass-through wall path: the inner wall or an extra wall.
class RV_PassThroughWallLayout
{
	ref RV_PassThroughWall Wall;
	// Signed distance from the authored boundary; positive is outward.
	float BoundaryOffset;
	ref array<vector> Loop = {};
	int FallbackCornerCount;
	float PathTerrainMaximumY;
	float PathCornerMaximumY;
	bool HasWaterSurface;
	float PathWaterSurfaceMaximumY;
	float PathTopDatumY;
}

class RV_ShadowCasterPlan
{
	float InnerOffset;
	float OuterOffset;
	ref array<vector> Inner = {};
	ref array<vector> Outer = {};
	ref array<int> Columns = {};
	int Rows;
}

class RV_CurtainLayoutResult
{
	ref RV_ShadowCasterPlan Shadow;
	ref array<vector> BoundarySegments = {};
	ref array<vector> BoundaryLoop = {};
	// The inner reference path; the inner wall sits on it.
	ref array<vector> InnerLoop = {};
	// The inner wall and every enabled extra wall, outermost first.
	ref array<ref RV_PassThroughWallLayout> PassThroughWalls = {};
	ref array<vector> OuterLoop = {};
	ref array<vector> PairedInnerLoop = {};
	ref array<vector> PairedOuterLoop = {};
	int InnerFallbackCornerCount;
	int OuterFallbackCornerCount;
	bool HasPairedLoops;
	string PairingFailureLocation;
	bool InnerPathHasWaterSurface;
	bool OuterPathHasWaterSurface;
	float InnerPathTerrainMaximumY;
	float OuterPathTerrainMaximumY;
	// Corner-only maxima and the heightmap reads taken between corners, so a
	// log can show how much terrain between two corners raised the top.
	float InnerPathCornerMaximumY;
	float OuterPathCornerMaximumY;
	int TerrainSampleCount;
	float TerrainCellSizeX;
	float TerrainCellSizeZ;
	float InnerPathWaterSurfaceMaximumY;
	float OuterPathWaterSurfaceMaximumY;
	float InnerPathTopDatumY;
	float OuterPathTopDatumY;
	float MinimumClearanceAboveHighestTerrain;
	// The one flat top plane every wall is built to.
	float WallTopY;
	float BottomY;
	// The closest the outer wall may stand to the boundary where facing parts
	// of it leave no room for Outer Bounds; zero when it never stands closer.
	float OuterWallMinimum;
}

// Presentation cache, separate from immutable zone geometry. Startup
// validation and the runtime compile the same route into separate travels, so
// routes match by value; offsets identify the corridor of enabled walls.
class RV_CurtainTravelHeight
{
	ref RV_StraightWallTravel Travel;
	float MinimumOffset;
	float MaximumOffset;
	float BottomY;
	float TerrainMaximumY;
	// Lakes and rivers only: the ocean datum is read on every resolve.
	bool HasWater;
	float WaterMaximumY;
	float CellSizeX;
	float CellSizeZ;
}

// The settings and exact world outline that a retained or baked layout must match.
class RV_KeptCurtainLayout
{
	float InnerPositionOffset;
	float OuterBounds;
	float Clearance;
	float OuterWallMinimum;
	ref array<ref RV_PassThroughWall> Walls = {};
	ref RV_CurtainLayoutResult Layout;

	static RV_KeptCurtainLayout Request(notnull RV_ZoneConfigurationComponent configuration)
	{
		RV_KeptCurtainLayout kept = new RV_KeptCurtainLayout();
		kept.InnerPositionOffset = configuration.GetInnerCurtainPositionOffset();
		kept.OuterBounds = configuration.GetOuterBounds();
		kept.Clearance = configuration.GetMinimumClearanceAboveHighestTerrain();
		kept.OuterWallMinimum = configuration.GetOuterWallMinimum();
		configuration.ResolvePassThroughWalls(kept.Walls);
		return kept;
	}

	bool Matches(notnull RV_KeptCurtainLayout request, notnull array<vector> segments, bool pairLoops)
	{
		if (!Layout || (pairLoops && !Layout.HasPairedLoops) || InnerPositionOffset != request.InnerPositionOffset
			|| OuterBounds != request.OuterBounds || Clearance != request.Clearance
			|| OuterWallMinimum != request.OuterWallMinimum || Walls.Count() != request.Walls.Count()
			|| Layout.BoundarySegments.Count() != segments.Count())
			return false;
		foreach (int wallIndex, RV_PassThroughWall wall : Walls)
			if (!wall.Matches(request.Walls[wallIndex])) return false;
		foreach (int pointIndex, vector point : segments)
			if (point != Layout.BoundarySegments[pointIndex]) return false;
		return true;
	}
}

class RV_CurtainLayoutResolver
{
	// Stationary and skybox walls use complete terrain bounds; moving normal
	// walls fit their floor to the route. Terrain-less fixtures use a fixed plane.
	static const float RV_BELOW_MAP_DEPTH = 100;
	static const float RV_TERRAINLESS_BOTTOM_Y = -1000;
	static const float RV_BELOW_ROUTE_TERRAIN_DEPTH = 3;

	// Walls closer together than this are treated as coincident: legal to
	// author, but excluded from the strict nesting check that would reject a
	// loop for failing to contain a copy of itself.
	protected static const float RV_COINCIDENT_WALL_EPSILON = 0.001;
	// Keep the initial height snapshot under 1 KiB. Unsent routes resolve locally.
	protected static const int RV_MAX_REPLICATED_TRAVELS = 15;
	protected static BaseWorld s_TravelHeightWorld;
	protected static ref array<ref RV_CurtainTravelHeight> s_aTravelHeights = {};
	// The last successful layout and the provider revision it was resolved for.
	protected static RV_PlayZoneComponent s_RevisionProvider;
	protected static int s_iRevisionSerial;
	protected static ref RV_ZoneShape s_RevisionShape;
	protected static RV_ZoneConfigurationComponent s_RevisionConfiguration;
	protected static BaseWorld s_RevisionWorld;
	protected static ref RV_CurtainLayoutResult s_RevisionLayout;
	protected static BaseWorld s_KeptLayoutWorld;
	protected static ref array<ref RV_KeptCurtainLayout> s_aKeptLayouts = {};

	static bool ValidateAuthoredConfiguration(notnull RV_ZoneConfigurationComponent configuration,
		RV_CompiledVeilDescriptor veil, out string failureReason)
	{
		failureReason = "";
		IEntity owner = configuration.GetZoneOwner();
		if (!owner)
		{
			failureReason = "zone_owner_unavailable";
			return false;
		}
		RV_ZoneShape shape;
		if (veil)
		{
			// Corner roundness can be overridden by a matchup. Recompile into a
			// fresh descriptor, preserving the arena's compiled base descriptor.
			RV_CompiledVeilDescriptor resolvedVeil;
			if (!RV_ZoneAuthoringCompiler.BuildVeilDescriptor(owner, veil.m_LineEntity, veil.m_MotionEntity,
				resolvedVeil, failureReason)
				|| !RV_VeilShapeEvaluator.BuildStaticVeil(resolvedVeil, shape, failureReason))
				return false;
		}
		else if (!RV_ZoneAuthoringCompiler.TryBuildZoneShape(owner, shape))
		{
			failureReason = "missing_or_invalid_shape";
			return false;
		}
		RV_CurtainLayoutResult layout;
		if (!ValidateAuthoredShape(configuration, shape, layout, failureReason))
			return false;
		// Mil Slop validates every zone and matchup at server start, so keep the layout
		// a match will resolve. A straight wall's also depends on its travel and top.
		if (GetGame().InPlayMode() && !shape.HasOpenBoundary())
		{
			BaseWorld world = owner.GetWorld();
			RV_CurtainLayoutResult runtimeLayout;
			string keepFailure;
			Resolve(shape, world, configuration, runtimeLayout, keepFailure, layout);
		}
		return true;
	}

	// The same checks for a shape the caller has already built from the zone,
	// and the layout that passed them.
	static bool ValidateAuthoredShape(notnull RV_ZoneConfigurationComponent configuration, RV_ZoneShape shape,
		out RV_CurtainLayoutResult layout, out string failureReason)
	{
		RV_EnvironmentProbeSettings probe = configuration.GetEnvironmentProbe();
		bool needsProbes = configuration.GetEnvironmentEnabled() && probe && probe.m_bCurtainEnvironmentProbeEnabled;
		bool pairLoops = NeedsPairing(configuration);
		array<ref RV_PassThroughWall> walls = {};
		configuration.ResolvePassThroughWalls(walls, true);
		// Preserve the native world handle while the remaining arguments are evaluated.
		BaseWorld world = configuration.GetOwner().GetWorld();
		if (!ResolveWithSettings(shape, world, configuration.GetInnerCurtainPositionOffset(), walls,
			configuration.GetOuterBounds(), configuration.GetMinimumClearanceAboveHighestTerrain(), pairLoops, layout,
			failureReason, configuration.GetOuterWallMinimum())
			|| !ValidatePresentationLayout(shape, configuration, layout, failureReason))
			return false;

		float outerThickness = RV_OuterCurtainSettings.ResolveThickness(shape);
		if (!RV_BoundaryCurtainGeometry.IsWallOutsideBoundaryLoops(layout.BoundaryLoop, layout.OuterLoop, outerThickness))
		{
			failureReason = "wall_inner_skin_crosses_boundary";
			return false;
		}
		array<vector> vertices = {};
		if (!RV_BoundaryCurtainGeometry.BuildWallVertices(layout.OuterLoop, layout.WallTopY, layout.BottomY,
			outerThickness, vertices))
		{
			failureReason = "outer_wall_geometry";
			return false;
		}
		foreach (RV_PassThroughWallLayout wall : layout.PassThroughWalls)
		{
			if (!RV_BoundaryCurtainGeometry.BuildWallVertices(wall.Loop, layout.WallTopY, layout.BottomY,
				RV_BoundaryCurtainComponent.RV_PASS_THROUGH_WALL_THICKNESS, vertices))
			{
				failureReason = wall.Wall.Label + "_wall_geometry";
				return false;
			}
		}
		if (pairLoops && !layout.HasPairedLoops)
		{
			failureReason = "non_crossing_pairing_unavailable" + layout.PairingFailureLocation;
			return false;
		}
		array<ref RV_CaveProbeBox> boxes = {};
		if (needsProbes && !RV_CurtainCaveProbes.PlanBoxes(probe, layout.PairedInnerLoop, layout.PairedOuterLoop, boxes))
		{
			failureReason = "environment_probe_generation";
			return false;
		}
		RV_ShadowCasterPlan shadow;
		return RV_BoundaryCurtainComponent.PlanShadowCaster(shape, layout, configuration, shadow, failureReason);
	}

	static bool ValidatePresentationLayout(RV_ZoneShape shape, notnull RV_ZoneConfigurationComponent configuration,
		notnull RV_CurtainLayoutResult layout, out string failureReason)
	{
		failureReason = "";
		RV_OuterCurtainSettings outer = configuration.GetOuterCurtainSettings();
		if (configuration.GetCurtainEnabled() && configuration.GetOuterCurtainCollisionEnabled() && shape
			&& outer.m_bSoftContactEnabled
			&& !outer.IsLiftValid(shape, configuration.GetOuterBounds() - configuration.GetInnerCurtainPositionOffset(), failureReason))
			return false;
		// Vehicle impairment brakes climbs and inbound speed, which cancels the
		// soft-contact lift and shove, so one zone may not run both.
		RV_VehicleEffectsSettings vehicleEffects = configuration.GetVehicleEffects();
		if (configuration.GetCurtainEnabled() && configuration.GetOuterCurtainCollisionEnabled() && shape
			&& outer.m_bSoftContactEnabled
			&& configuration.GetRulesEnabled() && vehicleEffects && vehicleEffects.m_bVehicleEffectsEnabled
			&& vehicleEffects.m_bVehicleImpairmentEnabled)
		{
			failureReason = "soft_contact_requires_vehicle_impairment_off";
			return false;
		}
		if (configuration.GetCurtainEnabled() && configuration.GetOuterCurtainCollisionEnabled()
			&& !RV_BoundaryCurtainGeometry.IsWallOutsideBoundaryLoops(layout.BoundaryLoop, layout.OuterLoop,
				RV_OuterCurtainSettings.ResolveThickness(shape)))
		{
			failureReason = "wall_inner_skin_crosses_boundary";
			return false;
		}
		// Only a host that draws builds the roof and the probes, so only it pairs.
		bool drawn = !System.IsConsoleApp();
		if (drawn && configuration.GetCurtainEnabled() && configuration.GetRoofEnabled() && !layout.HasPairedLoops)
		{
			failureReason = "roof_non_crossing_pairing_unavailable" + layout.PairingFailureLocation;
			return false;
		}
		RV_EnvironmentProbeSettings probe = configuration.GetEnvironmentProbe();
		if (drawn && configuration.GetEnvironmentEnabled() && probe && probe.m_bCurtainEnvironmentProbeEnabled
			&& !layout.HasPairedLoops)
		{
			failureReason = "non_crossing_pairing_unavailable" + layout.PairingFailureLocation;
			return false;
		}
		return true;
	}

	protected static bool NeedsPairing(notnull RV_ZoneConfigurationComponent configuration)
	{
		RV_EnvironmentProbeSettings probe = configuration.GetEnvironmentProbe();
		return (configuration.GetCurtainEnabled() && configuration.GetRoofEnabled())
			|| (configuration.GetEnvironmentEnabled() && probe && probe.m_bCurtainEnvironmentProbeEnabled);
	}

	// Increment the format key when the path or shadow planning algorithm changes.
	protected static const string RV_GEOMETRY_KEY = "curtain1";

#ifdef WORKBENCH
	static bool BakeGeometry(notnull RV_ZoneConfigurationComponent configuration, out string data, out string failureReason)
	{
		RV_ZoneShape shape;
		if (!RV_ZoneAuthoringCompiler.TryBuildZoneShape(configuration.GetZoneOwner(), shape, failureReason)
			|| !shape.IsValid() || shape.HasOpenBoundary())
			return false;
		RV_KeptCurtainLayout kept = RV_KeptCurtainLayout.Request(configuration);
		bool pairs = NeedsPairing(configuration);
		RV_CurtainLayoutResult layout;
		if (!BuildPaths(shape, kept.InnerPositionOffset, kept.Walls, kept.OuterBounds, kept.Clearance,
			pairs, layout, failureReason, kept.OuterWallMinimum))
			return false;
		if (pairs && !layout.HasPairedLoops)
		{
			failureReason = "non_crossing_pairing_unavailable" + layout.PairingFailureLocation;
			return false;
		}
		if (!RV_BoundaryCurtainComponent.PlanShadowCaster(shape, layout, configuration, layout.Shadow, failureReason))
			return false;
		kept.Layout = layout;
		JsonSaveContext writer = new JsonSaveContext();
		writer.SetMaxDecimalPlaces(12);
		if (!writer.WriteValue(RV_GEOMETRY_KEY, kept)) return false;
		data = writer.SaveToString();
		return !data.IsEmpty();
	}
#endif

	protected static RV_CurtainLayoutResult LoadGeometry(notnull RV_ZoneConfigurationComponent configuration,
		notnull RV_ZoneShape shape, notnull RV_KeptCurtainLayout request, bool pairLoops)
	{
		RV_ZonePolylineEntity owner = RV_ZonePolylineEntity.Cast(configuration.GetZoneOwner());
		if (!owner) return null;
		string data = owner.GetCurtainGeometry();
		if (data.IsEmpty()) return null;
		JsonLoadContext reader = new JsonLoadContext();
		RV_KeptCurtainLayout saved;
		if (!reader.LoadFromString(data) || !reader.ReadValue(RV_GEOMETRY_KEY, saved) || !saved)
			return null;
		shape.BeginQuery();
		array<vector> segments = {};
		shape.GetStraightBoundarySegments(segments);
		if (!saved.Matches(request, segments, pairLoops)) return null;
		RV_CurtainLayoutResult layout = saved.Layout;
		if (layout.OuterLoop.Count() < 3 || layout.InnerLoop.Count() < 3 || layout.PassThroughWalls.Count() != request.Walls.Count())
			return null;
		if (pairLoops && (layout.PairedInnerLoop.Count() < 3 || layout.PairedInnerLoop.Count() != layout.PairedOuterLoop.Count()))
			return null;
		return layout;
	}

	// Given the layout startup validation resolved, the result is kept for activation.
	static bool Resolve(RV_ZoneShape shape, BaseWorld world, RV_ZoneConfigurationComponent configuration,
		out RV_CurtainLayoutResult result, out string failureReason, RV_CurtainLayoutResult validated = null)
	{
		result = null;
		failureReason = "";
		if (!configuration)
		{
			failureReason = "missing_configuration";
			return false;
		}

		RV_KeptCurtainLayout kept = RV_KeptCurtainLayout.Request(configuration);
		bool pairLoops = !System.IsConsoleApp() && NeedsPairing(configuration);

		result = FindKeptLayout(shape, world, kept, pairLoops);
		if (result)
			return true;
		// Validation pairs whenever the runtime might and also plans a disabled
		// inner wall, so only that wall makes the runtime layout differ.
		if (validated && configuration.GetInnerCurtainEnabled())
			result = validated;
		else if (!validated && world && !System.IsConsoleApp() && shape && shape.IsValid() && !shape.HasOpenBoundary())
		{
			RV_CurtainLayoutResult baked = LoadGeometry(configuration, shape, kept, pairLoops);
			if (baked)
				return FitHeights(shape, world, kept.InnerPositionOffset, kept.OuterBounds, baked, result, failureReason);
		}
		if (!result && !ResolveWithSettings(shape, world, kept.InnerPositionOffset, kept.Walls, kept.OuterBounds, kept.Clearance,
			pairLoops, result, failureReason, kept.OuterWallMinimum))
			return false;
		if (validated)
		{
			kept.Layout = result;
			s_aKeptLayouts.Insert(kept);
		}
		return true;
	}

	// A layout with paired loops also serves a host that does not pair.
	protected static RV_CurtainLayoutResult FindKeptLayout(RV_ZoneShape shape, BaseWorld world,
		notnull RV_KeptCurtainLayout request, bool pairLoops)
	{
		if (s_KeptLayoutWorld != world)
		{
			s_aKeptLayouts.Clear();
			s_KeptLayoutWorld = world;
		}
		if (s_aKeptLayouts.IsEmpty() || !shape || !shape.IsValid())
			return null;
		shape.BeginQuery();
		array<vector> segments = {};
		shape.GetStraightBoundarySegments(segments);
		foreach (RV_KeptCurtainLayout kept : s_aKeptLayouts)
			if (kept.Matches(request, segments, pairLoops)) return kept.Layout;
		return null;
	}

	// The curtain, its smoke and the ground line each resolve the same provider
	// revision, so the first success serves the others. Every snapshot or
	// settings change publishes a new serial; a failure is never kept, so a
	// retry resolves again. Consumers only read the shared layout.
	static bool ResolveRevision(RV_PlayZoneComponent provider, int snapshotSerial, RV_ZoneShape shape, BaseWorld world,
		RV_ZoneConfigurationComponent configuration, out RV_CurtainLayoutResult result, out string failureReason)
	{
		if (provider && s_RevisionLayout && provider == s_RevisionProvider && snapshotSerial == s_iRevisionSerial
			&& shape == s_RevisionShape && configuration == s_RevisionConfiguration && world == s_RevisionWorld)
		{
			result = s_RevisionLayout;
			failureReason = "";
			return true;
		}
		if (!Resolve(shape, world, configuration, result, failureReason))
			return false;
		s_RevisionProvider = provider;
		s_iRevisionSerial = snapshotSerial;
		s_RevisionShape = shape;
		s_RevisionConfiguration = configuration;
		s_RevisionWorld = world;
		s_RevisionLayout = result;
		return true;
	}

	// The settings seam: standalone fixtures reach the resolver by passing
	// their own values directly; an empty wall list resolves the reference
	// paths only.
	static bool ResolveWithSettings(RV_ZoneShape shape, BaseWorld world, float innerPositionOffset,
		array<ref RV_PassThroughWall> passThroughWalls, float outerBounds, float minimumClearanceAboveHighestTerrain,
		bool pairLoops, out RV_CurtainLayoutResult result, out string failureReason, float outerWallMinimum = 0)
	{
		result = null;
		failureReason = "";
		if (!shape || !shape.IsValid())
		{
			failureReason = "missing_or_invalid_shape";
			return false;
		}
		if (!world)
		{
			failureReason = "missing_world";
			return false;
		}

		RV_CurtainLayoutResult next;
		if (!BuildPaths(shape, innerPositionOffset, passThroughWalls, outerBounds, minimumClearanceAboveHighestTerrain,
			pairLoops, next, failureReason, outerWallMinimum))
			return false;
		return FitHeights(shape, world, innerPositionOffset, outerBounds, next, result, failureReason);
	}

	protected static bool BuildPaths(notnull RV_ZoneShape shape, float innerPositionOffset,
		array<ref RV_PassThroughWall> passThroughWalls, float outerBounds, float minimumClearanceAboveHighestTerrain,
		bool pairLoops, out RV_CurtainLayoutResult next, out string failureReason, float outerWallMinimum)
	{
		shape.BeginQuery();
		next = new RV_CurtainLayoutResult();
		next.MinimumClearanceAboveHighestTerrain = minimumClearanceAboveHighestTerrain;
		next.OuterWallMinimum = outerWallMinimum;
		shape.GetStraightBoundarySegments(next.BoundarySegments);
		// Every offset, nesting check and the pairing share each loop's grid.
		RV_LoopIndexCache loopIndexes = new RV_LoopIndexCache();
		next.BoundaryLoop = loopIndexes.GetBoundaryLoop(next.BoundarySegments);
		if (!next.BoundaryLoop)
		{
			failureReason = "requires_closed_polygon_segments";
			return false;
		}

		vector failurePosition;
		if (!RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(shape, next.BoundarySegments, innerPositionOffset,
			next.InnerLoop, next.InnerFallbackCornerCount, failurePosition, loopIndexes))
		{
			failureReason = string.Format("inner_offset_failed:world=%1", failurePosition);
			return false;
		}

		if (outerBounds <= 0)
		{
			failureReason = "outer_position_not_exterior";
			return false;
		}
		if (!RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(shape, next.BoundarySegments, outerBounds,
			next.OuterLoop, next.OuterFallbackCornerCount, failurePosition, loopIndexes, outerWallMinimum))
		{
			failureReason = string.Format("outer_offset_failed:world=%1", failurePosition);
			return false;
		}

		if (passThroughWalls)
		{
			foreach (RV_PassThroughWall wall : passThroughWalls)
			{
				if (!wall)
					continue;

				RV_PassThroughWallLayout wallLayout = new RV_PassThroughWallLayout();
				wallLayout.Wall = wall;
				wallLayout.BoundaryOffset = wall.ResolveBoundaryOffset(innerPositionOffset, outerBounds);
				if (!RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(shape, next.BoundarySegments,
					wallLayout.BoundaryOffset, wallLayout.Loop, wallLayout.FallbackCornerCount, failurePosition, loopIndexes,
					outerWallMinimum))
				{
					failureReason = string.Format("pass_through_wall_%1_offset_failed:world=%2", wall.Label, failurePosition);
					return false;
				}
				InsertOutermostFirst(next.PassThroughWalls, wallLayout);
			}
		}

		// Walls are ordered outermost first. Neighbours that are actually apart
		// must stay nested, and so must each wall and the outer wall, or a large
		// offset has folded a loop through itself. Coincident paths are legal
		// but z-fight.
		foreach (int nestedIndex, RV_PassThroughWallLayout nestedWall : next.PassThroughWalls)
		{
			if (nestedIndex > 0)
			{
				RV_PassThroughWallLayout enclosingWall = next.PassThroughWalls[nestedIndex - 1];
				if (!AreNestedOrCoincident(enclosingWall.BoundaryOffset, enclosingWall.Loop,
					nestedWall.BoundaryOffset, nestedWall.Loop, loopIndexes))
				{
					failureReason = string.Format("pass_through_wall_%1_not_inside_%2", nestedWall.Wall.Label,
						enclosingWall.Wall.Label);
					return false;
				}
			}

			bool nestedWithOuter;
			if (nestedWall.BoundaryOffset < outerBounds)
				nestedWithOuter = AreNestedOrCoincident(outerBounds, next.OuterLoop,
					nestedWall.BoundaryOffset, nestedWall.Loop, loopIndexes);
			else
				nestedWithOuter = AreNestedOrCoincident(nestedWall.BoundaryOffset, nestedWall.Loop,
					outerBounds, next.OuterLoop, loopIndexes);
			if (!nestedWithOuter)
			{
				failureReason = string.Format("pass_through_wall_%1_crosses_outer", nestedWall.Wall.Label);
				return false;
			}
		}

		bool outerEnclosesInner = RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(next.OuterLoop, next.BoundaryLoop,
				RV_BoundaryCurtainGeometry.RV_CONNECTION_EPSILON, loopIndexes)
			&& RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(next.OuterLoop, next.InnerLoop,
				RV_BoundaryCurtainGeometry.RV_CONNECTION_EPSILON, loopIndexes);
		if (!outerEnclosesInner)
		{
			failureReason = "outer_does_not_enclose_inner";
			return false;
		}

		if (pairLoops)
		{
			string failureLocation;
			next.HasPairedLoops = RV_BoundaryCurtainGeometry.BuildPairedNestedLoops(next.InnerLoop, next.OuterLoop,
				next.PairedInnerLoop, next.PairedOuterLoop, loopIndexes, failureLocation);
			next.PairingFailureLocation = failureLocation;
		}

		return true;
	}

	// Workbench may have only a portion of the terrain loaded. Fit the top and floor in the live world.
	protected static bool FitHeights(notnull RV_ZoneShape shape, notnull BaseWorld world, float innerPositionOffset,
		float outerBounds, notnull RV_CurtainLayoutResult next, out RV_CurtainLayoutResult result, out string failureReason)
	{
		RV_ZoneStraightWall straightWall = RV_ZoneStraightWall.Cast(shape);
		if (straightWall && straightWall.GetAbsoluteTopY() > 0)
		{
			// Absolute tops need no terrain/water clearance search at all.
			RV_CurtainSurfaceHeightResolver floorResolver = new RV_CurtainSurfaceHeightResolver(world, shape.GetCentre());
			next.BottomY = floorResolver.ResolveMapBottomY();
			return FinishLayout(next, straightWall.GetAbsoluteTopY(), result, failureReason);
		}
		if (straightWall && straightWall.GetTravel())
		{
			if (!ResolveTravelHeights(straightWall.GetTravel(), world, innerPositionOffset, outerBounds, next))
			{
				failureReason = "travel_surface_height_unavailable";
				return false;
			}
			return FinishLayout(next, next.InnerPathTopDatumY + next.MinimumClearanceAboveHighestTerrain, result, failureReason);
		}
		RV_CurtainSurfaceHeightResolver heightResolver = new RV_CurtainSurfaceHeightResolver(world, next.OuterLoop[0]);
		next.BottomY = heightResolver.ResolveMapBottomY();
		if (!heightResolver.ResolveLoop(next.InnerLoop, next.InnerPathTerrainMaximumY, next.InnerPathCornerMaximumY,
			next.InnerPathHasWaterSurface, next.InnerPathWaterSurfaceMaximumY))
		{
			failureReason = "inner_surface_height_unavailable";
			return false;
		}
		next.TerrainSampleCount += heightResolver.GetEdgeSampleCount();
		foreach (RV_PassThroughWallLayout fittedWall : next.PassThroughWalls)
		{
			if (!heightResolver.ResolveLoop(fittedWall.Loop, fittedWall.PathTerrainMaximumY,
				fittedWall.PathCornerMaximumY, fittedWall.HasWaterSurface, fittedWall.PathWaterSurfaceMaximumY))
			{
				failureReason = string.Format("pass_through_wall_%1_surface_height_unavailable", fittedWall.Wall.Label);
				return false;
			}
			next.TerrainSampleCount += heightResolver.GetEdgeSampleCount();
			fittedWall.PathTopDatumY = ResolveCurtainTopDatumY(fittedWall.PathTerrainMaximumY,
				fittedWall.HasWaterSurface, fittedWall.PathWaterSurfaceMaximumY);
		}
		if (!heightResolver.ResolveLoop(next.OuterLoop, next.OuterPathTerrainMaximumY, next.OuterPathCornerMaximumY,
			next.OuterPathHasWaterSurface, next.OuterPathWaterSurfaceMaximumY))
		{
			failureReason = "outer_surface_height_unavailable";
			return false;
		}
		next.TerrainSampleCount += heightResolver.GetEdgeSampleCount();
		next.TerrainCellSizeX = heightResolver.GetCellSizeX();
		next.TerrainCellSizeZ = heightResolver.GetCellSizeZ();
		next.InnerPathTopDatumY = ResolveCurtainTopDatumY(next.InnerPathTerrainMaximumY, next.InnerPathHasWaterSurface,
			next.InnerPathWaterSurfaceMaximumY);
		next.OuterPathTopDatumY = ResolveCurtainTopDatumY(next.OuterPathTerrainMaximumY, next.OuterPathHasWaterSurface,
			next.OuterPathWaterSurfaceMaximumY);
		// The InnerPath and OuterPath metrics cover each reference path and every
		// wall placed from it, so one level top seals the whole stack.
		foreach (RV_PassThroughWallLayout aggregatedWall : next.PassThroughWalls)
		{
			if (aggregatedWall.Wall.WallReference == RV_ECurtainSmokeWallReference.OUTER_WALL)
			{
				AggregateWallPathMetrics(aggregatedWall, next.OuterPathTerrainMaximumY, next.OuterPathCornerMaximumY,
					next.OuterPathHasWaterSurface, next.OuterPathWaterSurfaceMaximumY, next.OuterPathTopDatumY);
			}
			else
			{
				AggregateWallPathMetrics(aggregatedWall, next.InnerPathTerrainMaximumY, next.InnerPathCornerMaximumY,
					next.InnerPathHasWaterSurface, next.InnerPathWaterSurfaceMaximumY, next.InnerPathTopDatumY);
			}
		}

		float sharedTopY = ResolveSharedCurtainTopY(next.InnerPathTopDatumY, next.OuterPathTopDatumY,
			next.MinimumClearanceAboveHighestTerrain);
		return FinishLayout(next, sharedTopY, result, failureReason);
	}

	// Equal offsets keep their authored order.
	protected static void InsertOutermostFirst(notnull array<ref RV_PassThroughWallLayout> walls,
		notnull RV_PassThroughWallLayout wall)
	{
		int insertAt = 0;
		while (insertAt < walls.Count() && walls[insertAt].BoundaryOffset >= wall.BoundaryOffset)
			insertAt++;
		walls.InsertAt(wall, insertAt);
	}

	protected static bool AreNestedOrCoincident(float enclosingOffset, notnull array<vector> enclosingLoop,
		float enclosedOffset, notnull array<vector> enclosedLoop, notnull RV_LoopIndexCache loopIndexes)
	{
		if (enclosingOffset - enclosedOffset <= RV_COINCIDENT_WALL_EPSILON)
			return true;
		return RV_BoundaryCurtainGeometry.DoesLoopStrictlyContainXZ(enclosingLoop, enclosedLoop,
			RV_BoundaryCurtainGeometry.RV_CONNECTION_EPSILON, loopIndexes);
	}

	protected static void AggregateWallPathMetrics(notnull RV_PassThroughWallLayout wall,
		inout float pathTerrainMaximumY, inout float pathCornerMaximumY, inout bool pathHasWaterSurface,
		inout float pathWaterSurfaceMaximumY, inout float pathTopDatumY)
	{
		pathTerrainMaximumY = Math.Max(pathTerrainMaximumY, wall.PathTerrainMaximumY);
		pathCornerMaximumY = Math.Max(pathCornerMaximumY, wall.PathCornerMaximumY);
		if (wall.HasWaterSurface)
			RV_CurtainSurfaceHeightResolver.RaiseWaterMaximum(wall.PathWaterSurfaceMaximumY, pathHasWaterSurface,
				pathWaterSurfaceMaximumY);
		pathTopDatumY = Math.Max(pathTopDatumY, wall.PathTopDatumY);
	}

	protected static bool FinishLayout(RV_CurtainLayoutResult next, float sharedTopY,
		out RV_CurtainLayoutResult result, out string failureReason)
	{
		if (sharedTopY <= next.BottomY + 0.001)
		{
			failureReason = "top_not_above_map_floor";
			return false;
		}
		next.WallTopY = sharedTopY;
		result = next;
		return true;
	}

	static void WriteTravelHeights(ScriptBitWriter writer, BaseWorld world)
	{
		int count;
		if (world && s_TravelHeightWorld == world)
			count = Math.Min(s_aTravelHeights.Count(), RV_MAX_REPLICATED_TRAVELS);
		writer.WriteIntRange(count, 0, RV_MAX_REPLICATED_TRAVELS);
		for (int i = 0; i < count; i++)
		{
			RV_CurtainTravelHeight heights = s_aTravelHeights[i];
			writer.WriteVector(heights.Travel.GetStart());
			writer.WriteVector(heights.Travel.GetDestination());
			writer.WriteVector(heights.Travel.GetInward());
			writer.WriteFloat(heights.MinimumOffset);
			writer.WriteFloat(heights.MaximumOffset);
			writer.WriteFloat(heights.BottomY);
			writer.WriteFloat(heights.TerrainMaximumY);
			writer.WriteBool(heights.HasWater);
			writer.WriteFloat(heights.WaterMaximumY);
			writer.WriteFloat(heights.CellSizeX);
			writer.WriteFloat(heights.CellSizeZ);
		}
	}

	static bool ReadTravelHeights(ScriptBitReader reader, BaseWorld world)
	{
		int count;
		if (!reader.ReadIntRange(count, 0, RV_MAX_REPLICATED_TRAVELS))
			return false;

		array<ref RV_CurtainTravelHeight> received = {};
		for (int i = 0; i < count; i++)
		{
			vector start, destination, inward;
			RV_CurtainTravelHeight heights = new RV_CurtainTravelHeight();
			if (!reader.ReadVector(start) || !reader.ReadVector(destination) || !reader.ReadVector(inward)
				|| !reader.ReadFloat(heights.MinimumOffset) || !reader.ReadFloat(heights.MaximumOffset)
				|| !reader.ReadFloat(heights.BottomY) || !reader.ReadFloat(heights.TerrainMaximumY)
				|| !reader.ReadBool(heights.HasWater) || !reader.ReadFloat(heights.WaterMaximumY)
				|| !reader.ReadFloat(heights.CellSizeX) || !reader.ReadFloat(heights.CellSizeZ))
				return false;
			heights.Travel = new RV_StraightWallTravel(start, destination, inward);
			received.Insert(heights);
		}
		s_TravelHeightWorld = world;
		s_aTravelHeights = received;
		return true;
	}

	protected static bool ResolveTravelHeights(RV_StraightWallTravel travel, BaseWorld world,
		float innerOffset, float outerOffset, RV_CurtainLayoutResult next)
	{
		float minimumOffset = Math.Min(innerOffset, outerOffset);
		float maximumOffset = Math.Max(innerOffset, outerOffset);
		foreach (RV_PassThroughWallLayout wall : next.PassThroughWalls)
		{
			minimumOffset = Math.Min(minimumOffset, wall.BoundaryOffset);
			maximumOffset = Math.Max(maximumOffset, wall.BoundaryOffset);
		}
		if (s_TravelHeightWorld != world)
		{
			s_aTravelHeights.Clear();
			s_TravelHeightWorld = world;
		}
		RV_CurtainTravelHeight heights = FindTravelHeight(travel, minimumOffset, maximumOffset);
		if (!heights)
		{
			RV_CurtainSurfaceHeightResolver resolver = new RV_CurtainSurfaceHeightResolver(world, travel.GetStart());
			heights = new RV_CurtainTravelHeight();
			heights.Travel = travel;
			heights.MinimumOffset = minimumOffset;
			heights.MaximumOffset = maximumOffset;
			float terrainMinimumY;
			bool usedTerrainBounds;
			if (!resolver.ResolveTravelStrip(travel, minimumOffset, maximumOffset,
				terrainMinimumY, heights.TerrainMaximumY, heights.HasWater, heights.WaterMaximumY, usedTerrainBounds))
				return false;
			heights.BottomY = resolver.ResolveTravelBottomY(terrainMinimumY);
			heights.CellSizeX = resolver.GetCellSizeX();
			heights.CellSizeZ = resolver.GetCellSizeZ();
			next.TerrainSampleCount = resolver.GetEdgeSampleCount();
			s_aTravelHeights.Insert(heights);
			if (usedTerrainBounds)
				PrintFormat("RV_CURTAIN event=travel_height_resolved samples=%1 terrainMaximumY=%2 waterMaximumY=%3 terrainBoundsFallback=1 terrainMinimumY=%4 bottomY=%5",
					next.TerrainSampleCount, heights.TerrainMaximumY, heights.WaterMaximumY,
					terrainMinimumY, heights.BottomY, level: LogLevel.DEBUG);
		}
		bool hasWater = heights.HasWater;
		float waterMaximumY = heights.WaterMaximumY;
		if (world.IsOcean())
			RV_CurtainSurfaceHeightResolver.RaiseWaterMaximum(world.GetOceanBaseHeight(), hasWater, waterMaximumY);
		next.BottomY = heights.BottomY;
		next.TerrainCellSizeX = heights.CellSizeX;
		next.TerrainCellSizeZ = heights.CellSizeZ;
		// These maxima cover the entire travel corridor. Corner-only
		// diagnostics stay zero because no individual path is sampled.
		next.InnerPathTerrainMaximumY = heights.TerrainMaximumY;
		next.OuterPathTerrainMaximumY = heights.TerrainMaximumY;
		next.InnerPathHasWaterSurface = hasWater;
		next.OuterPathHasWaterSurface = hasWater;
		next.InnerPathWaterSurfaceMaximumY = waterMaximumY;
		next.OuterPathWaterSurfaceMaximumY = waterMaximumY;
		next.InnerPathTopDatumY = ResolveCurtainTopDatumY(heights.TerrainMaximumY, hasWater, waterMaximumY);
		next.OuterPathTopDatumY = next.InnerPathTopDatumY;
		foreach (RV_PassThroughWallLayout fittedWall : next.PassThroughWalls)
			fittedWall.PathTopDatumY = next.InnerPathTopDatumY;
		return true;
	}

	protected static RV_CurtainTravelHeight FindTravelHeight(notnull RV_StraightWallTravel travel,
		float minimumOffset, float maximumOffset)
	{
		foreach (RV_CurtainTravelHeight cached : s_aTravelHeights)
		{
			RV_StraightWallTravel route = cached.Travel;
			if (cached.MinimumOffset == minimumOffset && cached.MaximumOffset == maximumOffset
				&& route.GetStart() == travel.GetStart() && route.GetDestination() == travel.GetDestination()
				&& route.GetInward() == travel.GetInward())
				return cached;
		}
		return null;
	}

	// A path without a water datum keeps its terrain maximum. Nominal ocean
	// level and lake/river bounds can raise this datum above submerged terrain.
	static float ResolveCurtainTopDatumY(float pathTerrainMaximumY, bool pathHasWaterSurface,
		float pathWaterSurfaceMaximumY)
	{
		if (!pathHasWaterSurface)
			return pathTerrainMaximumY;

		return Math.Max(pathTerrainMaximumY, pathWaterSurfaceMaximumY);
	}

	// Every curtain shares one completely flat top: the highest terrain/water
	// datum on any path plus the minimum clearance. Lower ground under the wall
	// gives a taller wall, never a lower top.
	static float ResolveSharedCurtainTopY(float innerPathTopDatumY, float outerPathTopDatumY,
		float minimumClearanceAboveHighestTerrain)
	{
		return Math.Max(innerPathTopDatumY, outerPathTopDatumY) + minimumClearanceAboveHighestTerrain;
	}
}
