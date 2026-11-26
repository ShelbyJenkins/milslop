// Client-local play-zone glints and ground line, never replicated: every client
// derives the same positions from the shared geometry.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Places Rainbow Veil glints and boundary diagnostics around the active play-zone boundary")]
class RV_BoundaryMarkerComponentClass : RV_WallParticlePresentationComponentClass
{
}

class RV_BoundaryMarkerComponent : RV_WallParticlePresentationComponent
{
	protected static const ResourceName RV_DEFAULT_GLINT_EFFECT = "{F25571FF8F6B2501}Particles/RainbowVeil/RV_BoundaryGlints.ptc";
	protected static const float RV_GROUND_LINE_MIN_SEGMENT_LENGTH = 0.25;

	protected bool m_bEnvironmentEnabled;
	protected ref RV_GlintsSettings m_Glints;
	protected ref RV_GroundLineSettings m_GroundLine;
	protected RV_ZoneConfigurationComponent m_RGBConfiguration;
	protected ref RV_RGBGroundLineMesh m_RGBLineMesh;
	// The snapshot the strip was fitted to; null once a later change was reported.
	protected ref RV_ZoneShape m_RGBLineShape;
	protected string m_sRGBLineZoneId;
	protected ref RV_ZoneShape m_BuiltShape;
	protected ref Resource m_GlintResource;
	protected ref array<ParticleEffectEntity> m_aGlintEffects = {};
	protected ref array<vector> m_aGlintPositions = {};
	protected ref array<ref Shape> m_aGroundLineShapes = {};
	protected ref array<vector> m_aGroundLinePoints = {};
	protected vector m_vGroundLineTranslation;
	protected vector m_vEffectFacingCentre;
	protected int m_iActiveGroundLineSegments;
	protected bool m_bGroundLineLimitLogged;
	protected int m_iGlintSpawnFailures;

	override protected string GetPresentationLogTag() { return "RV_MARKERS"; }
	override protected bool StartsOnReadyPublication() { return true; }

	override void RequestRebuild()
	{
		if (!m_bPresentationInitialized || !m_Owner || !GetGame())
			return;

		GetGame().GetCallqueue().Remove(RebuildMarkers);
		GetGame().GetCallqueue().CallLater(RebuildMarkers, 1, false);
	}

	protected void RebuildMarkers()
	{
		if (!m_bPresentationInitialized)
			return;
		if (!GetGame() || !GetGame().GetPlayerController())
		{
			PausePresentationForMissingController();
			return;
		}

		ClearMarkers();
		if (!m_Owner)
			return;

		RV_ZoneShape shape = AcquirePresentationShape();
		if (!shape || !shape.IsValid())
		{
			ClearRGBGroundLine();
			Print("RV_MARKERS event=build_skipped reason=missing_or_invalid_shape", LogLevel.WARNING);
			return;
		}

		BaseWorld world = m_Owner.GetWorld();
		if (!world)
			return;

		m_BuiltShape = shape;
		m_vEffectFacingCentre = ResolveEffectFacingCentre(shape);
		BuildGroundLine(shape, world);
		RequestRGBGroundLine(shape, world);
		if (!m_bEnvironmentEnabled)
		{
			PrintFormat("RV_MARKERS event=build_complete effectsEnabled=0 active=0 groundLineSegments=%1", m_iActiveGroundLineSegments, level: LogLevel.DEBUG);
			return;
		}

		if (m_Glints && m_Glints.m_bGlintsEnabled)
		{
			ResourceName glintEffectName = GetGlintEffectName();
			m_GlintResource = Resource.Load(glintEffectName);
			if (!m_GlintResource || !m_GlintResource.IsValid())
			{
				PrintFormat("RV_MARKERS event=effect_unavailable effect=glints resource=%1", glintEffectName, level: LogLevel.WARNING);
				m_GlintResource = null;
			}
			else
			{
				BuildGlintPositions(shape, world);
			}
		}

		if (m_aGlintPositions.IsEmpty())
		{
			PrintFormat("RV_MARKERS event=build_complete glints=0 groundLineSegments=%1", m_iActiveGroundLineSegments, level: LogLevel.DEBUG);
			return;
		}

		m_aGlintEffects.Resize(m_aGlintPositions.Count());
		PrintFormat("RV_MARKERS event=build_started glints=%1 snapshot=%2", m_aGlintPositions.Count(), m_iLastProviderSnapshotSerial, level: LogLevel.DEBUG);
		StartParticleLayout(m_Glints.m_iGlintSpawnBatchSize);
	}

	override protected bool ApplyConfiguration(notnull RV_ZoneConfigurationComponent configuration)
	{
		super.ApplyConfiguration(configuration);
		m_RGBConfiguration = configuration;
		m_bEnvironmentEnabled = configuration.GetEnvironmentEnabled();
		m_Glints = configuration.GetGlints();
		m_GroundLine = configuration.GetGroundLine();
		return true;
	}

	override protected void OnConfigurationApplied(RV_PlayZoneComponent provider, RV_ZoneShape snapshot)
	{
		if (m_sRGBLineZoneId != provider.GetActiveZoneId())
			ClearRGBGroundLine();
		m_sRGBLineZoneId = provider.GetActiveZoneId();
	}

	override protected bool TryTranslatePresentation(RV_PlayZoneComponent provider, RV_ZoneShape snapshot, int serial)
	{
		vector translation;
		if (!m_bPresentationInitialized || !RV_StraightWallTranslation.Resolve(provider, m_BuiltShape, snapshot, translation))
			return false;

		BaseWorld world = m_Owner.GetWorld();
		for (int index = 0; index < m_aGlintPositions.Count(); index++)
		{
			vector point = m_aGlintPositions[index] + translation;
			point[1] = world.GetSurfaceY(point[0], point[2]) + m_Glints.m_fGlintTerrainOffset;
			m_aGlintPositions[index] = point;
			ParticleEffectEntity glint = m_aGlintEffects[index];
			if (glint)
				RV_StraightWallTranslation.MoveEntity(glint, point - glint.GetOrigin());
		}
		if (!TranslateGroundLine(translation, world))
		{
			m_aGroundLineShapes.Clear();
			m_iActiveGroundLineSegments = 0;
			BuildGroundLine(snapshot, world);
		}
		m_BuiltShape = snapshot;
		return true;
	}

	// The authored zone's origin keeps glint orientation in the boundary's world
	// space even when a shape reports a derived centre.
	protected vector ResolveEffectFacingCentre(RV_ZoneShape shape)
	{
		RV_PlayZoneComponent provider = ResolvePlayZoneProvider();
		if (provider)
		{
			IEntity authoredZone = provider.GetAuthoredZoneEntity();
			if (authoredZone)
				return authoredZone.GetOrigin();
		}

		if (shape)
			return shape.GetCentre();

		return vector.Zero;
	}

	protected ResourceName GetGlintEffectName()
	{
		if (m_Glints.m_rGlintEffect != "")
			return m_Glints.m_rGlintEffect;

		return RV_DEFAULT_GLINT_EFFECT;
	}

	protected void BuildGlintPositions(RV_ZoneShape shape, BaseWorld world)
	{
		array<vector> rawPositions = {};
		float spacing = Math.Max(m_Glints.m_fGlintSpacing, 1);
		int maximum = Math.Max(m_Glints.m_iMaximumGlints, 1);
		if (shape.HasOpenBoundary())
			shape.GetBoundarySamples(Math.Min(maximum, Math.Max(2, Math.Ceil(shape.GetBoundaryLength() / spacing) + 1)),
				rawPositions);
		else
			shape.GetBoundaryMarkerPositions(spacing, rawPositions);

		RV_NearPointFilter accepted = new RV_NearPointFilter(Math.Min(spacing * 0.1, 1.0));
		int requestedCount = rawPositions.Count();
		int selectedCount = Math.Min(requestedCount, maximum);
		float selectionStep = 1;
		if (requestedCount > maximum)
			selectionStep = requestedCount / (maximum * 1.0);

		for (int selectedIndex = 0; selectedIndex < selectedCount; selectedIndex++)
		{
			int rawIndex = Math.Floor(selectedIndex * selectionStep);
			vector position = rawPositions[rawIndex];
			if (accepted.HasNear(position))
				continue;

			position[1] = world.GetSurfaceY(position[0], position[2]) + m_Glints.m_fGlintTerrainOffset;
			m_aGlintPositions.Insert(position);
			accepted.Insert(position);
		}

		if (requestedCount > maximum)
			PrintFormat("RV_MARKERS event=effect_limit effect=glints requested=%1 limit=%2 spacing=%3",
				requestedCount, maximum, spacing, level: LogLevel.WARNING);
	}

	protected bool TranslateGroundLine(vector delta, BaseWorld world)
	{
		vector offset = m_vGroundLineTranslation + delta;
		// Check terrain at each retained station. Flat paths can move the
		// existing ribbons; hills still rebuild their fitted strip.
		for (int index = 0; index < m_aGroundLinePoints.Count(); index++)
		{
			if (index % 2 == 1 && index != m_aGroundLinePoints.Count() - 1)
				continue;
			vector point = m_aGroundLinePoints[index] + offset;
			if (Math.AbsFloat(world.GetSurfaceY(point[0], point[2]) + m_GroundLine.m_fGroundLineTerrainOffset - point[1]) > 0.001)
				return false;
		}
		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		transform[3] = offset;
		foreach (Shape ribbon : m_aGroundLineShapes)
			ribbon.SetMatrix(transform);
		m_vGroundLineTranslation = offset;
		return true;
	}

	protected void BuildGroundLine(RV_ZoneShape shape, BaseWorld world)
	{
		m_aGroundLinePoints.Clear();
		m_vGroundLineTranslation = vector.Zero;
		if (!m_GroundLine.m_bGroundLineEnabled || !shape || !world)
			return;
		if (!shape.HasOrderedBoundaryLoop() && !shape.HasOpenBoundary())
		{
			Print("RV_MARKERS event=ground_line_skipped reason=unordered_boundary_topology", LogLevel.WARNING);
			return;
		}

		float boundaryLength = shape.GetBoundaryLength();
		if (boundaryLength <= 0)
			return;

		float segmentLength = Math.Max(m_GroundLine.m_fGroundLineSegmentLength, RV_GROUND_LINE_MIN_SEGMENT_LENGTH);
		int requestedSegments = Math.Max(Math.Ceil(boundaryLength / segmentLength), 3);
		int maximumSegments = Math.Max(m_GroundLine.m_iMaximumGroundLineSegments, 16);
		array<vector> linePoints = {};
		array<vector> straightSegments = {};
		shape.GetStraightBoundarySegments(straightSegments);
		if (!straightSegments.IsEmpty())
		{
			array<vector> boundaryLoop = {};
			if (!RV_BoundaryCurtainGeometry.BuildBoundaryLoop(straightSegments, boundaryLoop))
			{
				Print("RV_MARKERS event=ground_line_skipped reason=invalid_straight_boundary_loop", LogLevel.ERROR);
				return;
			}
			if (boundaryLoop.Count() > maximumSegments)
			{
				PrintFormat("RV_MARKERS event=ground_line_skipped reason=edge_count_exceeds_limit edges=%1 limit=%2",
					boundaryLoop.Count(), maximumSegments, level: LogLevel.ERROR);
				return;
			}

			requestedSegments = BuildStraightGroundLinePoints(straightSegments, world, segmentLength,
				m_GroundLine.m_fGroundLineTerrainOffset, maximumSegments, linePoints);
		}
		else
		{
			int sampleCount = Math.Min(requestedSegments, maximumSegments);
			BuildSampledGroundLinePoints(shape, world, sampleCount, segmentLength, m_GroundLine.m_fGroundLineTerrainOffset,
				linePoints);
		}

		if (linePoints.IsEmpty())
			return;

		int activeSegmentCount = linePoints.Count() / 2;
		float effectiveStep = boundaryLength / Math.Max(activeSegmentCount, 1);
		int color = Color.FromRGBA(180, 80, 255, 255).PackToInt();
		if (m_GroundLine.m_GroundLineColor)
			color = m_GroundLine.m_GroundLineColor.PackToInt();

		m_iActiveGroundLineSegments = CreateThickLineShapes(linePoints, color, m_GroundLine.m_fGroundLineWidth,
			m_aGroundLineShapes);
		if (shape.HasOpenBoundary())
			m_aGroundLinePoints.Copy(linePoints);

		if (requestedSegments > maximumSegments && !m_bGroundLineLimitLogged)
		{
			m_bGroundLineLimitLogged = true;
			PrintFormat("RV_MARKERS event=ground_line_limit requested=%1 limit=%2 effectiveSegmentLength=%3",
				requestedSegments, maximumSegments, effectiveStep, level: LogLevel.WARNING);
		}
	}

	// Returns the requested segment count before the safety limit.
	protected int BuildStraightGroundLinePoints(notnull array<vector> straightSegments, BaseWorld world, float segmentLength,
		float terrainOffset, int maximumSegments, notnull array<vector> outLinePoints)
	{
		int edgeCount = straightSegments.Count() / 2;
		if (edgeCount < 1)
			return 0;

		// Allocate at least one complete terrain segment to every authored edge.
		// When the requested density exceeds the safety limit, repeatedly split
		// the widest remaining span. This preserves the closed loop and every
		// exact corner instead of truncating the final edges.
		array<int> edgeSubdivisionCounts = {};
		array<int> edgeRequestedCounts = {};
		array<float> edgeLengths = {};
		int requestedSegmentCount;
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
		{
			float edgeLength = vector.DistanceXZ(straightSegments[edgeIndex * 2], straightSegments[(edgeIndex * 2) + 1]);
			int requestedEdgeSegments = Math.Max(Math.Ceil(edgeLength / segmentLength), 1);
			edgeLengths.Insert(edgeLength);
			edgeRequestedCounts.Insert(requestedEdgeSegments);
			edgeSubdivisionCounts.Insert(1);
			requestedSegmentCount += requestedEdgeSegments;
		}

		int targetSegmentCount = Math.Min(requestedSegmentCount, maximumSegments);
		int assignedSegmentCount = edgeCount;
		while (assignedSegmentCount < targetSegmentCount)
		{
			int widestEdgeIndex = -1;
			float widestSpan;
			for (int candidateIndex = 0; candidateIndex < edgeCount; candidateIndex++)
			{
				if (edgeSubdivisionCounts[candidateIndex] >= edgeRequestedCounts[candidateIndex])
					continue;

				float candidateSpan = edgeLengths[candidateIndex] / edgeSubdivisionCounts[candidateIndex];
				if (widestEdgeIndex < 0 || candidateSpan > widestSpan)
				{
					widestEdgeIndex = candidateIndex;
					widestSpan = candidateSpan;
				}
			}

			if (widestEdgeIndex < 0)
				break;

			edgeSubdivisionCounts[widestEdgeIndex] = edgeSubdivisionCounts[widestEdgeIndex] + 1;
			assignedSegmentCount++;
		}

		for (int outputEdgeIndex = 0; outputEdgeIndex < edgeCount; outputEdgeIndex++)
		{
			vector outputEdgeStart = straightSegments[outputEdgeIndex * 2];
			vector outputEdgeEnd = straightSegments[(outputEdgeIndex * 2) + 1];
			int edgeSegments = edgeSubdivisionCounts[outputEdgeIndex];
			for (int edgeSegment = 0; edgeSegment < edgeSegments; edgeSegment++)
			{
				float startFraction = edgeSegment / (edgeSegments * 1.0);
				float endFraction = (edgeSegment + 1) / (edgeSegments * 1.0);
				vector start = outputEdgeStart + ((outputEdgeEnd - outputEdgeStart) * startFraction);
				vector end = outputEdgeStart + ((outputEdgeEnd - outputEdgeStart) * endFraction);
				InsertTerrainLineSegment(world, start, end, terrainOffset, outLinePoints);
			}
		}

		return requestedSegmentCount;
	}

	protected void BuildSampledGroundLinePoints(RV_ZoneShape shape, BaseWorld world, int sampleCount, float segmentLength,
		float terrainOffset, notnull array<vector> outLinePoints)
	{
		array<vector> samples = {};
		shape.GetBoundarySamples(sampleCount, samples);
		if (samples.Count() < 2)
			return;

		// Sampling is boundary ordered for primitive shapes. Composition can
		// return more than one boundary run, so reject any discontinuity much
		// longer than the effective sampling step instead of drawing a bridge
		// between unrelated islands or clipped seams.
		float effectiveStep = shape.GetBoundaryLength() / sampleCount;
		float maximumConnectionLength = Math.Max(effectiveStep * 2.5, segmentLength * 2.5);
		for (int sampleIndex = 0; sampleIndex < samples.Count(); sampleIndex++)
		{
			vector start = samples[sampleIndex];
			vector end = samples[(sampleIndex + 1) % samples.Count()];
			float connectionLength = vector.DistanceXZ(start, end);
			if (connectionLength <= 0.001 || connectionLength > maximumConnectionLength)
				continue;

			InsertTerrainLineSegment(world, start, end, terrainOffset, outLinePoints);
		}
	}

	protected void InsertTerrainLineSegment(BaseWorld world, vector start, vector end, float terrainOffset,
		notnull array<vector> outLinePoints)
	{
		start[1] = world.GetSurfaceY(start[0], start[2]) + terrainOffset;
		end[1] = world.GetSurfaceY(end[0], end[2]) + terrainOffset;
		outLinePoints.Insert(start);
		outLinePoints.Insert(end);
	}

	// Shape.CreateLines is always one screen pixel wide. Convert each requested
	// segment into a small horizontal triangle ribbon so its width is stable in
	// world space and remains legible from the editor free camera.
	protected int CreateThickLineShapes(notnull array<vector> linePoints, int color, float configuredWidth,
		notnull array<ref Shape> outShapes)
	{
		int totalSegments = linePoints.Count() / 2;
		int sourceSegmentIndex;
		int activeSegments;
		float halfWidth = Math.Max(configuredWidth, 0.05) * 0.5;
		while (sourceSegmentIndex < totalSegments)
		{
			// Six vertices per quad; 42 quads fit in the native 256-vector
			// fixed buffer while preserving complete triangle pairs.
			int chunkSegmentCount = Math.Min(42, totalSegments - sourceSegmentIndex);
			vector shapePoints[252];
			int shapePointCount;
			int visibleSegmentCount;
			for (int segmentOffset = 0; segmentOffset < chunkSegmentCount; segmentOffset++)
			{
				int segmentIndex = sourceSegmentIndex + segmentOffset;
				vector start = linePoints[segmentIndex * 2];
				vector end = linePoints[(segmentIndex * 2) + 1];
				vector direction = end - start;
				direction[1] = 0;
				if (direction.Length() <= 0.001)
					continue;

				vector lateral = Vector(-direction[2], 0, direction[0]);
				lateral.Normalize();
				vector widthOffset = lateral * halfWidth;
				vector startLeft = start - widthOffset;
				vector startRight = start + widthOffset;
				vector endRight = end + widthOffset;
				vector endLeft = end - widthOffset;

				shapePoints[shapePointCount++] = startLeft;
				shapePoints[shapePointCount++] = startRight;
				shapePoints[shapePointCount++] = endRight;
				shapePoints[shapePointCount++] = startLeft;
				shapePoints[shapePointCount++] = endRight;
				shapePoints[shapePointCount++] = endLeft;
				visibleSegmentCount++;
			}

			if (shapePointCount > 0)
			{
				Shape ribbonShape = Shape.CreateTris(color,
					ShapeFlags.NOZWRITE | ShapeFlags.DOUBLESIDE | ShapeFlags.NOOUTLINE | ShapeFlags.FLAT | ShapeFlags.CULL_FAR,
					shapePoints, shapePointCount / 3);
				if (ribbonShape)
				{
					outShapes.Insert(ribbonShape);
					activeSegments += visibleSegmentCount;
				}
			}

			sourceSegmentIndex += chunkSegmentCount;
		}

		return activeSegments;
	}

	protected RV_CurtainRGBConfiguration GetRGBLineColors()
	{
		if (!m_RGBConfiguration || !m_RGBConfiguration.GetRGBGroundLineEnabled())
			return null;
		RV_CurtainSmokeConfiguration smoke = m_RGBConfiguration.GetCurtainSmoke();
		RV_CurtainRGBConfiguration colors = smoke.GetRainbowSmoke();
		if (!colors || !colors.GetEnabled())
			colors = smoke.GetPlasma();
		return colors;
	}

	// The strip is fitted once per zone and never rebuilt during a match: a
	// build costs tens of milliseconds. Zone validation rejects it on a veil
	// that moves; a host that skipped validation gets no strip and an error,
	// as does a boundary that changes under a built strip.
	protected void RequestRGBGroundLine(RV_ZoneShape shape, BaseWorld world)
	{
		if (!GetRGBLineColors())
		{
			ClearRGBGroundLine();
			return;
		}
		RV_CompiledVeilDescriptor veil;
		if (m_PlayZoneProvider)
			veil = m_PlayZoneProvider.GetActiveVeilDescriptor();
		if (veil && veil.HasMotion())
		{
			ClearRGBGroundLine();
			Print("RV_MARKERS event=rgb_line_skipped reason=rgb_ground_line_requires_static_veil", LogLevel.ERROR);
			return;
		}
		if (!m_RGBLineMesh)
		{
			BuildRGBGroundLine(shape, world);
			return;
		}
		if (m_RGBLineShape && HasBoundaryChanged(m_RGBLineShape, shape))
		{
			PrintFormat("RV_MARKERS event=rgb_line_stale zoneId=%1 reason=boundary_changed_after_build action=kept_built_strip",
				m_sRGBLineZoneId, level: LogLevel.ERROR);
			m_RGBLineShape = null;
		}
	}

	protected bool HasBoundaryChanged(RV_ZoneShape before, RV_ZoneShape after)
	{
		array<vector> first = {};
		array<vector> second = {};
		before.GetStraightBoundarySegments(first);
		after.GetStraightBoundarySegments(second);
		if (first.Count() != second.Count()
			|| Math.AbsFloat(before.GetConstantBoundaryRadius() - after.GetConstantBoundaryRadius()) > 0.01
			|| vector.DistanceXZ(before.GetCentre(), after.GetCentre()) > 0.01)
			return true;
		foreach (int index, vector point : first)
		{
			if (vector.DistanceXZ(point, second[index]) > 0.01)
				return true;
		}
		return false;
	}

	protected void ClearRGBGroundLine()
	{
		m_RGBLineMesh = null;
		m_RGBLineShape = null;
	}

	protected void BuildRGBGroundLine(RV_ZoneShape shape, BaseWorld world)
	{
		RV_CurtainRGBConfiguration colors = GetRGBLineColors();
		if (!colors || !shape || !shape.IsValid() || !world)
		{
			ClearRGBGroundLine();
			return;
		}
		RV_RGBGroundLineSettings line = m_RGBConfiguration.GetCurtainSmoke().m_RGBGroundLine;

		RV_ZoneShape wall;
		float radius = shape.GetConstantBoundaryRadius();
		if (radius > 0)
		{
			float offset = m_RGBConfiguration.GetInnerCurtainPositionOffset();
			if (line.m_eWallReference == RV_ECurtainSmokeWallReference.OUTER_WALL)
				offset = m_RGBConfiguration.GetOuterBounds();
			RV_ZoneCircle circle = new RV_ZoneCircle();
			circle.Configure(shape.GetCentre(), radius + offset);
			wall = circle;
		}
		else
		{
			RV_CurtainLayoutResult layout;
			string failure;
			if (!RV_CurtainLayoutResolver.ResolveRevision(m_PlayZoneProvider, m_iLastProviderSnapshotSerial, shape, world,
				m_RGBConfiguration, layout, failure))
			{
				PrintFormat("RV_MARKERS event=rgb_line_failed reason=%1", failure, level: LogLevel.ERROR);
				ClearRGBGroundLine();
				return;
			}
			array<vector> loop = layout.InnerLoop;
			if (line.m_eWallReference == RV_ECurtainSmokeWallReference.OUTER_WALL)
				loop = layout.OuterLoop;
			if (loop.Count() == 2)
			{
				RV_ZoneStraightWall straight = new RV_ZoneStraightWall();
				straight.ConfigureWall(loop[0], loop[1], true);
				wall = straight;
			}
			else
			{
				RV_ZonePolygon polygon = new RV_ZonePolygon();
				polygon.Configure(loop);
				wall = polygon;
			}
		}
		if (!wall.IsValid())
		{
			ClearRGBGroundLine();
			return;
		}
		float cycle = colors.GetRGBCycleDistance();
		bool reverse;
		RV_PlayZoneComponent provider = ResolvePlayZoneProvider();
		if (wall.HasOpenBoundary() && provider)
		{
			RV_CompiledVeilDescriptor descriptor = provider.GetActiveVeilDescriptor();
			if (descriptor)
			{
				cycle = descriptor.m_fRGBCycleDistance;
				reverse = !descriptor.m_bLineInsideIsLeft;
			}
		}
		array<ref RV_BoundarySmokeAnchor> anchors = {};
		bool matched = !wall.HasOpenBoundary() && colors.GetMatchAcross()
			&& RV_CurtainSmokeAnchorLayout.BuildMatchedRainbowAnchors(wall, world, 2, 8192, 0, anchors, line.m_eWallReference, cycle);
		if (!matched)
			RV_CurtainSmokeAnchorLayout.BuildContinuousRainbowAnchors(wall, world, 2, 8192, 0, anchors, line.m_eWallReference, cycle, reverse);
		TW_StaticSmokeHueRing ring = TW_StaticSmokePalette.SelectHueRing(colors.GetSaturation(), colors.GetValue(), 360, colors.GetPaletteDefinition());
		if (!ring || anchors.Count() < 2)
		{
			ClearRGBGroundLine();
			return;
		}
		m_RGBLineMesh = new RV_RGBGroundLineMesh();
		if (!m_RGBLineMesh.Initialize(m_Owner, ring, line))
		{
			ClearRGBGroundLine();
			Print("RV_MARKERS event=rgb_line_failed reason=surface_prefab", LogLevel.ERROR);
			return;
		}
		int count = anchors.Count();
		if (wall.HasOpenBoundary()) count--;
		float halfWidth = Math.Max(line.m_fWidth, 0.01) * 0.5;
		vector height = vector.Up * Math.Max(line.m_fThickness, 0);
		vector leftA;
		vector rightA;
		for (int i = 0; i < count; i++)
		{
			RV_BoundarySmokeAnchor a = anchors[i];
			RV_BoundarySmokeAnchor b = anchors[(i + 1) % anchors.Count()];
			if (i == 0)
			{
				leftA = a.Position + a.Inward * (line.m_fHorizontalOffset - halfWidth);
				rightA = a.Position + a.Inward * (line.m_fHorizontalOffset + halfWidth);
				leftA[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(world, leftA) + line.m_fVerticalOffset;
				rightA[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(world, rightA) + line.m_fVerticalOffset;
			}
			vector leftB = b.Position + b.Inward * (line.m_fHorizontalOffset - halfWidth);
			vector rightB = b.Position + b.Inward * (line.m_fHorizontalOffset + halfWidth);
			leftB[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(world, leftB) + line.m_fVerticalOffset;
			rightB[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(world, rightB) + line.m_fVerticalOffset;
			float phaseA;
			float phaseB;
			if (a.RainbowCycleDistance > 0)
			{
				phaseA = a.RainbowDistance / a.RainbowCycleDistance;
				phaseB = b.RainbowDistance / a.RainbowCycleDistance;
				if (!wall.HasOpenBoundary() && !matched && i == count - 1)
					phaseB = wall.GetBoundaryLength() / a.RainbowCycleDistance;
			}
			m_RGBLineMesh.AddSegment(leftA, rightA, leftB, rightB, height, phaseA, phaseB,
				wall.HasOpenBoundary() && i == 0, wall.HasOpenBoundary() && i == count - 1);
			leftA = leftB;
			rightA = rightB;
		}
		if (!m_RGBLineMesh.Finish())
		{
			ClearRGBGroundLine();
			Print("RV_MARKERS event=rgb_line_failed reason=mesh_creation", LogLevel.ERROR);
			return;
		}
		m_RGBLineShape = shape;
	}

	override protected int GetParticleSiteCount() { return m_aGlintPositions.Count(); }

	int GetActiveGlintCount()
	{
		int count;
		foreach (ParticleEffectEntity glint : m_aGlintEffects)
		{
			if (glint)
				count++;
		}
		return count;
	}

	override protected bool UpdateParticleSite(int index)
	{
		vector position = m_aGlintPositions[index];
		ParticleEffectEntity glint = m_aGlintEffects[index];
		if (IsParticleInRange(position, glint))
		{
			if (glint)
				return false;
			m_aGlintEffects[index] = SpawnGlint(position);
			return true;
		}
		if (!glint)
			return false;
		SCR_EntityHelper.DeleteEntityAndChildren(glint);
		m_aGlintEffects[index] = null;
		return true;
	}

	override protected void OnParticleLayoutReady()
	{
		LogLevel level = LogLevel.DEBUG;
		if (m_iGlintSpawnFailures > 0)
			level = LogLevel.WARNING;
		PrintFormat("RV_MARKERS event=effect_complete effect=glints active=%1 failed=%2", GetActiveGlintCount(), m_iGlintSpawnFailures, level: level);
	}

	protected ParticleEffectEntity SpawnGlint(vector position)
	{
		ParticleEffectEntitySpawnParams spawnParams = new ParticleEffectEntitySpawnParams();
		spawnParams.TargetWorld = m_Owner.GetWorld();
		spawnParams.TransformMode = ETransformMode.WORLD;
		BuildBoundaryAlignedTransform(position, spawnParams.Transform);
		spawnParams.AutoTransform = m_RuntimeShape && m_RuntimeShape.HasOpenBoundary();
		spawnParams.PlayOnSpawn = true;
		spawnParams.PlayOnHeadlessClient = false;
		spawnParams.UseFrameEvent = false;
		spawnParams.DeleteWhenStopped = false;
		spawnParams.UseParentAsVelocitySource = false;

		ParticleEffectEntity glints = ParticleEffectEntity.SpawnParticleEffect(GetGlintEffectName(), spawnParams);
		if (!glints)
			m_iGlintSpawnFailures++;
		return glints;
	}

	// Boundary effects are authored lengthwise on local X. Align X with the
	// boundary tangent, keep Y vertical, and point local Z into the zone.
	protected void BuildBoundaryAlignedTransform(vector position, out vector transform[4])
	{
		vector inward;
		if (!m_RuntimeShape || !m_RuntimeShape.GetBoundaryInwardNormal(position, inward))
		{
			inward = m_vEffectFacingCentre - position;
			inward[1] = 0;
			if (inward.Length() <= 0.001)
				inward = Vector(1, 0, 0);
			else
				inward.Normalize();
		}

		inward[1] = 0;
		if (inward.Length() <= 0.001)
			inward = Vector(0, 0, 1);
		else
			inward.Normalize();

		// This orientation satisfies X cross Y = Z while selecting the tangent
		// direction that follows counter-clockwise authored boundaries.
		vector tangent = Vector(inward[2], 0, -inward[0]);
		tangent.Normalize();
		transform[0] = tangent;
		transform[1] = vector.Up;
		transform[2] = inward;
		transform[3] = position;
	}

	override protected void CancelPresentation()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RebuildMarkers);
		ClearPresentation();
	}

	override protected void ClearPresentation()
	{
		ClearRGBGroundLine();
		ClearMarkers();
	}

	protected void ClearMarkers()
	{
		m_BuiltShape = null;
		m_bGroundLineLimitLogged = false;
		CancelParticleBatches();

		foreach (ParticleEffectEntity glints : m_aGlintEffects)
		{
			if (!glints || glints.IsDeleted())
				continue;

			glints.Stop();
			glints.Show(false);
			SCR_EntityHelper.DeleteEntityAndChildren(glints);
		}

		m_aGlintEffects.Clear();
		m_aGlintPositions.Clear();
		m_iGlintSpawnFailures = 0;
		m_aGroundLineShapes.Clear();
		m_iActiveGroundLineSegments = 0;
		m_GlintResource = null;
	}
}
