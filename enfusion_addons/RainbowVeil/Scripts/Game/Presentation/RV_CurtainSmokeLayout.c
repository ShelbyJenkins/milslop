class RV_BoundarySmokeAnchor
{
	vector Position;
	vector PresentationPosition;
	vector Tangent;
	vector Inward;
	RV_ECurtainSmokeWallReference WallReference = RV_ECurtainSmokeWallReference.INNER_WALL;
	int SnapshotSerial = -1;
	int RainbowSequenceIndex = -1;
	// Distance along the wall, or walking distance with Match Across; a zero
	// cycle means the closed-loop index mapping.
	float RainbowDistance;
	float RainbowCycleDistance;
	bool HasPresentationPosition;
}

class RV_SmokeEmitterLayout
{
	static bool ResolveCornerFill(RV_ZoneShape shape, vector previousPoint, vector corner, vector nextPoint,
		float minimumTurnDegrees, out float turnDegrees, out vector inwardBisector)
	{
		turnDegrees = 0;
		inwardBisector = vector.Zero;
		if (!shape)
			return false;

		vector toPrevious = previousPoint - corner;
		vector toNext = nextPoint - corner;
		toPrevious[1] = 0;
		toNext[1] = 0;
		float previousLength = toPrevious.Length();
		float nextLength = toNext.Length();
		if (previousLength <= 0.001 || nextLength <= 0.001)
			return false;

		toPrevious.Normalize();
		toNext.Normalize();
		float neighbourRayAngle = Math.Acos(Math.Clamp((toPrevious[0] * toNext[0]) + (toPrevious[2] * toNext[2]), -1, 1))
			* Math.RAD2DEG;
		turnDegrees = 180 - neighbourRayAngle;
		if (turnDegrees < Math.Max(minimumTurnDegrees, 0))
			return false;

		// The smaller wedge is inside at a convex corner and outside at a
		// concave corner. The signed-distance probe is winding-independent.
		vector smallerWedgeBisector = toPrevious + toNext;
		if (smallerWedgeBisector.Length() <= 0.001)
			return false;

		smallerWedgeBisector.Normalize();
		float probeDistance = Math.Max(Math.Min(Math.Min(previousLength, nextLength) * 0.1, 0.25), 0.01);
		if (shape.SignedDistance(corner + (smallerWedgeBisector * probeDistance)) >= 0)
			return false;

		inwardBisector = smallerWedgeBisector;
		return true;
	}

	static bool ShouldFillCorner(RV_ZoneShape shape, vector previousPoint, vector corner, vector nextPoint,
		float minimumTurnDegrees, out float turnDegrees)
	{
		vector inwardBisector;
		return ResolveCornerFill(shape, previousPoint, corner, nextPoint, minimumTurnDegrees, turnDegrees, inwardBisector);
	}
}

// Closed loops are fitted over the whole ordered boundary with a three-point
// minimum; open walls map colour by distance along the wall.
class RV_RainbowSmokeEmitterLayout
{
	protected static const int RV_MINIMUM_POINT_COUNT = 3;

	static int CalculateRequiredEmitterCount(float boundaryLength, float configuredSpacing, out float actualSpacing)
	{
		actualSpacing = 0;
		if (boundaryLength <= 0)
			return 0;

		int emitterCount = RV_MINIMUM_POINT_COUNT;
		if (configuredSpacing > 0)
		{
			emitterCount = Math.Ceil(boundaryLength / configuredSpacing);
			emitterCount = Math.Max(emitterCount, RV_MINIMUM_POINT_COUNT);
		}

		actualSpacing = boundaryLength / emitterCount;
		return emitterCount;
	}

	static void BuildPositions(RV_ZoneShape shape, float configuredSpacing, int configuredMaximum,
		notnull array<vector> outPositions, out int requestedCount, out float actualSpacing)
	{
		outPositions.Clear();
		requestedCount = 0;
		actualSpacing = 0;
		if (!shape || !shape.IsValid() || (!shape.HasOrderedBoundaryLoop() && !shape.HasOpenBoundary()))
			return;

		float boundaryLength = shape.GetBoundaryLength();
		if (shape.HasOpenBoundary())
		{
			requestedCount = 2;
			if (configuredSpacing > 0)
				requestedCount = Math.Max(2, Math.Ceil(boundaryLength / configuredSpacing) + 1);
			int openCount = Math.Min(requestedCount, Math.Max(configuredMaximum, 2));
			actualSpacing = boundaryLength / (openCount - 1);
			shape.GetBoundarySamples(openCount, outPositions);
			return;
		}
		requestedCount = CalculateRequiredEmitterCount(boundaryLength, configuredSpacing, actualSpacing);
		if (requestedCount < RV_MINIMUM_POINT_COUNT)
			return;

		int maximum = Math.Max(configuredMaximum, RV_MINIMUM_POINT_COUNT);
		int selectedCount = Math.Min(requestedCount, maximum);
		actualSpacing = boundaryLength / selectedCount;
		RV_SmokeBoundarySampler.BuildPositions(shape, selectedCount, outPositions);
	}

	// Whole cycles around a closed wall, so the loop closes without a color jump.
	// Zero keeps one cycle fitted to the emitter count.
	static float FitClosedCycleDistance(float boundaryLength, float cycleDistance)
	{
		if (boundaryLength <= 0 || cycleDistance <= 0)
			return 0;

		return boundaryLength / Math.Max(Math.Round(boundaryLength / cycleDistance), 1);
	}
}

// Match Across: color follows walking distance from one end of the zone, so wall
// points across a winding zone share it. Emitters sit where the wall crosses
// each spacing of that distance, which pairs them across the zone.
class RV_MatchedRainbowSmokeLayout
{
	protected static const int FIT_ATTEMPTS = 4;
	// A stretch of wall this many spacings long with no crossing, such as the
	// zone's far end, gets evenly spaced fillers.
	protected static const float FILL_GAP_SPACINGS = 1.5;
	// Across the end of a long zone, distance from a far point varies by about
	// width squared over twice the length; this share of it covers that.
	protected static const float END_SPAN_FRACTION = 0.05;

	ref array<vector> Positions = {};
	ref array<float> Distances = {};
	float WalkingLength;
	float LevelSpacing;
	float CellSize;

	protected ref array<vector> m_aSamples = {};
	protected ref array<float> m_aSampleArcs = {};
	protected ref array<float> m_aSampleDistances = {};
	protected float m_fBoundaryLength;

	bool Build(RV_ZoneShape shape, float configuredSpacing, int configuredMaximum)
	{
		Positions.Clear();
		Distances.Clear();
		if (!shape || !shape.IsValid() || !shape.HasOrderedBoundaryLoop())
			return false;

		array<vector> segments = {};
		shape.GetStraightBoundarySegments(segments);
		array<vector> loop = {};
		for (int segmentIndex = 0; segmentIndex < segments.Count(); segmentIndex += 2)
			loop.Insert(segments[segmentIndex]);
		if (loop.Count() < 3)
		{
			loop.Clear();
			int loopSamples = Math.Max(Math.Ceil(shape.GetBoundaryLength() * 0.5), 64);
			shape.GetBoundarySamples(loopSamples, loop);
		}

		RV_ZoneWalkingDistance field = new RV_ZoneWalkingDistance();
		int maximum = Math.Max(configuredMaximum, 1);
		float spacing = configuredSpacing;
		if (spacing <= 0)
			spacing = shape.GetBoundaryLength() / 3;
		// Emitters sit at most FILL_GAP_SPACINGS apart, so a wall this long is
		// always thinned to the cap. Start at the spacing the cap allows rather
		// than sample and place the configured density first.
		if (shape.GetBoundaryLength() > spacing * maximum * FILL_GAP_SPACINGS)
			spacing = shape.GetBoundaryLength() / maximum;

		// A sweep from any wall point ends at one end of the zone. Distance from
		// the middle of that end is equal on both sides of a straight zone all the
		// way along. A round zone has no ends, so its first wall point decides.
		int farthest;
		float requestedCellSize;
		CellSize = 0;
		while (true)
		{
			if (!field.Configure(loop, requestedCellSize)
				|| (requestedCellSize > 0 && field.GetCellSize() >= CellSize))
				return false;

			CellSize = field.GetCellSize();
			BuildSamples(loop, Math.Min(CellSize, spacing) * 0.5);
			if (m_aSamples.IsEmpty())
				return false;
			if (SolveFrom(field, m_aSamples[0], farthest)
				&& SolveFrom(field, FindEndCentre(farthest), farthest))
				break;

			// A coarse grid can sever narrow passages. Refine until all wall
			// samples are reachable or Configure reaches its grid-size limit.
			requestedCellSize = CellSize / Math.Sqrt(2);
		}

		WalkingLength = m_aSampleDistances[farthest];
		if (WalkingLength <= 0)
			return false;

		for (int attempt = 0; attempt < FIT_ATTEMPTS; attempt++)
		{
			Place(spacing);
			if (Positions.Count() <= maximum)
				break;

			spacing = spacing * Positions.Count() / maximum;
		}
		while (Positions.Count() > maximum)
		{
			Positions.Remove(Positions.Count() - 1);
			Distances.Remove(Distances.Count() - 1);
		}

		LevelSpacing = spacing;
		return !Positions.IsEmpty();
	}

	protected void BuildSamples(notnull array<vector> loop, float step)
	{
		m_aSamples.Clear();
		m_aSampleArcs.Clear();
		m_fBoundaryLength = 0;
		int pointCount = loop.Count();
		for (int pointIndex = 0; pointIndex < pointCount; pointIndex++)
		{
			int nextPointIndex = (pointIndex + 1) % pointCount;
			vector start = loop[pointIndex];
			vector end = loop[nextPointIndex];
			float length = vector.DistanceXZ(start, end);
			if (length <= 0.0001)
				continue;

			int pieces = Math.Ceil(length / step);
			for (int piece = 0; piece < pieces; piece++)
			{
				float fraction = piece * (1.0 / pieces);
				m_aSamples.Insert(start + ((end - start) * fraction));
				m_aSampleArcs.Insert(m_fBoundaryLength + (length * fraction));
			}
			m_fBoundaryLength += length;
		}
	}

	protected bool SolveFrom(RV_ZoneWalkingDistance field, vector source, out int farthest)
	{
		farthest = 0;
		m_aSampleDistances.Clear();
		if (!field.Solve(source))
			return false;

		foreach (int sampleIndex, vector sample : m_aSamples)
		{
			float distance = field.Sample(sample);
			if (distance < 0)
				return false;

			m_aSampleDistances.Insert(distance);
			if (distance > m_aSampleDistances[farthest])
				farthest = sampleIndex;
		}

		return true;
	}

	// The middle of the wall around the farthest sample that stays within the
	// end span of its distance, which takes in the whole end of a long zone.
	protected vector FindEndCentre(int farthest)
	{
		int sampleCount = m_aSamples.Count();
		float farDistance = m_aSampleDistances[farthest];
		float threshold = farDistance - Math.Max(farDistance * END_SPAN_FRACTION, CellSize * 2);
		int backward;
		while (backward < sampleCount - 1)
		{
			int previous = (farthest - backward - 1 + sampleCount) % sampleCount;
			if (m_aSampleDistances[previous] < threshold)
				break;

			backward++;
		}
		int forward;
		while (backward + forward < sampleCount - 1)
		{
			int next = (farthest + forward + 1) % sampleCount;
			if (m_aSampleDistances[next] < threshold)
				break;

			forward++;
		}

		int first = (farthest - backward + sampleCount) % sampleCount;
		int last = (farthest + forward) % sampleCount;
		float span = m_aSampleArcs[last] - m_aSampleArcs[first];
		if (span < 0)
			span += m_fBoundaryLength;
		vector centre;
		float centreDistance;
		Interpolate(m_aSampleArcs[first] + (span * 0.5), centre, centreDistance);
		return centre;
	}

	protected void Place(float spacing)
	{
		Positions.Clear();
		Distances.Clear();
		array<float> arcs = {};
		int sampleCount = m_aSamples.Count();
		for (int sampleIndex = 0; sampleIndex < sampleCount; sampleIndex++)
		{
			int nextSampleIndex = (sampleIndex + 1) % sampleCount;
			float startDistance = m_aSampleDistances[sampleIndex];
			float endDistance = m_aSampleDistances[nextSampleIndex];
			float startArc = m_aSampleArcs[sampleIndex];
			float endArc = m_aSampleArcs[nextSampleIndex];
			if (nextSampleIndex == 0)
				endArc = m_fBoundaryLength;

			float high = Math.Max(startDistance, endDistance);
			for (int level = Math.Floor(Math.Min(startDistance, endDistance) / spacing) + 1; level * spacing <= high; level++)
			{
				float fraction = ((level * spacing) - startDistance) / (endDistance - startDistance);
				float arc = startArc + ((endArc - startArc) * fraction);
				// Sampling noise crosses a level repeatedly where the wall runs along it.
				if (!arcs.IsEmpty() && arc - arcs[arcs.Count() - 1] < spacing * 0.5)
					continue;

				arcs.Insert(arc);
				vector start = m_aSamples[sampleIndex];
				vector end = m_aSamples[nextSampleIndex];
				Positions.Insert(start + ((end - start) * fraction));
				Distances.Insert(level * spacing);
			}
		}
		int lastCrossing = arcs.Count() - 1;
		if (lastCrossing > 0 && arcs[0] + m_fBoundaryLength - arcs[lastCrossing] < spacing * 0.5)
		{
			arcs.Remove(lastCrossing);
			Positions.Remove(lastCrossing);
			Distances.Remove(lastCrossing);
		}

		array<vector> positions = {};
		array<float> distances = {};
		vector fillerPosition;
		float fillerDistance;
		if (arcs.IsEmpty())
		{
			int loopFillers = Math.Max(Math.Ceil(m_fBoundaryLength / spacing), 1);
			for (int loopFiller = 0; loopFiller < loopFillers; loopFiller++)
			{
				Interpolate(m_fBoundaryLength * loopFiller / loopFillers, fillerPosition, fillerDistance);
				positions.Insert(fillerPosition);
				distances.Insert(fillerDistance);
			}
		}
		foreach (int crossing, float gapStart : arcs)
		{
			positions.Insert(Positions[crossing]);
			distances.Insert(Distances[crossing]);
			int nextCrossing = (crossing + 1) % arcs.Count();
			float gap = arcs[nextCrossing] - gapStart;
			if (nextCrossing == 0)
				gap += m_fBoundaryLength;
			if (gap <= spacing * FILL_GAP_SPACINGS)
				continue;

			int fillers = Math.Ceil(gap / spacing) - 1;
			for (int filler = 1; filler <= fillers; filler++)
			{
				Interpolate(gapStart + (gap * filler / (fillers + 1)), fillerPosition, fillerDistance);
				positions.Insert(fillerPosition);
				distances.Insert(fillerDistance);
			}
		}
		Positions.Copy(positions);
		Distances.Copy(distances);
	}

	protected void Interpolate(float arc, out vector position, out float distance)
	{
		if (arc >= m_fBoundaryLength)
			arc -= m_fBoundaryLength;

		int low;
		int high = m_aSampleArcs.Count() - 1;
		while (low < high)
		{
			int middle = (low + high + 1) / 2;
			if (m_aSampleArcs[middle] <= arc)
				low = middle;
			else
				high = middle - 1;
		}

		int next = (low + 1) % m_aSamples.Count();
		float endArc = m_aSampleArcs[next];
		if (next == 0)
			endArc = m_fBoundaryLength;
		float fraction;
		if (endArc > m_aSampleArcs[low])
			fraction = (arc - m_aSampleArcs[low]) / (endArc - m_aSampleArcs[low]);
		vector start = m_aSamples[low];
		vector end = m_aSamples[next];
		position = start + ((end - start) * fraction);
		distance = m_aSampleDistances[low] + ((m_aSampleDistances[next] - m_aSampleDistances[low]) * fraction);
	}
}

// Spaces the requested count evenly by accumulated length over the whole loop.
class RV_SmokeBoundarySampler
{
	static void BuildPositions(RV_ZoneShape shape, int count, notnull array<vector> outPositions)
	{
		outPositions.Clear();
		if (!shape || !shape.IsValid() || count < 1)
			return;
		if (shape.HasOpenBoundary())
		{
			shape.GetBoundarySamples(count, outPositions);
			return;
		}

		array<vector> segments = {};
		shape.GetStraightBoundarySegments(segments);
		if (segments.Count() < 2 || segments.Count() % 2 != 0)
		{
			shape.GetBoundarySamples(count, outPositions);
			return;
		}

		array<float> edgeLengths = {};
		float boundaryLength;
		for (int segmentIndex = 0; segmentIndex + 1 < segments.Count(); segmentIndex += 2)
		{
			float edgeLength = vector.DistanceXZ(segments[segmentIndex], segments[segmentIndex + 1]);
			if (edgeLength <= 0.000001)
			{
				shape.GetBoundarySamples(count, outPositions);
				return;
			}

			edgeLengths.Insert(edgeLength);
			boundaryLength += edgeLength;
		}

		float step = boundaryLength / count;
		int edgeIndex;
		float edgeStartDistance;
		for (int sampleIndex = 0; sampleIndex < count; sampleIndex++)
		{
			float targetDistance = step * sampleIndex;
			while (edgeIndex < edgeLengths.Count() - 1 && targetDistance > edgeStartDistance + edgeLengths[edgeIndex])
			{
				edgeStartDistance += edgeLengths[edgeIndex];
				edgeIndex++;
			}

			float edgeFraction = (targetDistance - edgeStartDistance) / edgeLengths[edgeIndex];
			int pairIndex = edgeIndex * 2;
			vector start = segments[pairIndex];
			vector end = segments[pairIndex + 1];
			outPositions.Insert(start + ((end - start) * edgeFraction));
		}
	}
}

class RV_CurtainSmokeGeometryChangeDetector
{
	protected static const float POSITION_TOLERANCE = 0.01;
	protected static const float DIRECTION_TOLERANCE = 0.001;

	static bool HasChanged(notnull array<ref RV_BoundarySmokeAnchor> previousAnchors,
		notnull array<ref RV_BoundarySmokeAnchor> currentAnchors)
	{
		if (previousAnchors.Count() != currentAnchors.Count())
			return true;

		for (int anchorIndex = 0; anchorIndex < currentAnchors.Count(); anchorIndex++)
		{
			RV_BoundarySmokeAnchor previous = previousAnchors[anchorIndex];
			RV_BoundarySmokeAnchor current = currentAnchors[anchorIndex];
			if (!previous || !current || previous.WallReference != current.WallReference)
				return true;

			vector previousPosition = previous.Position;
			if (previous.HasPresentationPosition)
				previousPosition = previous.PresentationPosition;
			vector currentPosition = current.Position;
			if (current.HasPresentationPosition)
				currentPosition = current.PresentationPosition;
			if (vector.Distance(previousPosition, currentPosition) > POSITION_TOLERANCE
				|| vector.Distance(previous.Tangent, current.Tangent) > DIRECTION_TOLERANCE
				|| vector.Distance(previous.Inward, current.Inward) > DIRECTION_TOLERANCE)
				return true;
		}

		return false;
	}
}

class RV_CurtainSmokePlacement
{
	// Bottom attachment is where the wall meets the ground or a water surface.
	// Probe from terrain height: TryGetWaterSurface only reports submerged points,
	// so probing from an authored anchor Y or after adding an offset can miss water.
	static float ResolveSurfaceY(notnull BaseWorld world, vector position)
	{
		float surfaceY = world.GetSurfaceY(position[0], position[2]);
		position[1] = surfaceY;
		// Ocean attachment uses the same fixed datum as the wall. Wave height
		// must not move a zero-offset origin away from nominal sea level.
		if (world.IsOcean())
			surfaceY = Math.Max(surfaceY, world.GetOceanBaseHeight());
		vector waterSurfacePosition;
		EWaterSurfaceType waterType;
		vector waterTransform[4];
		vector waterExtents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, position, waterSurfacePosition, waterType, waterTransform, waterExtents)
			&& waterType != EWaterSurfaceType.WST_OCEAN)
		{
			surfaceY = Math.Max(surfaceY, waterSurfacePosition[1]);
		}
		return surfaceY;
	}

	static bool ResolveGroupPosition(RV_BoundarySmokeAnchor anchor, float horizontalOffset, float verticalOffset,
		bool placeAtCurtainTop, bool hasWallTop, float wallTopY, out vector groupPosition,
		BaseWorld world = null)
	{
		return ResolveLocalOffsetPosition(anchor, Vector(0, verticalOffset, horizontalOffset), placeAtCurtainTop, hasWallTop,
			wallTopY, groupPosition, world);
	}

	// With a world, the ground or water contact is re-resolved at placement time.
	// Zero height sits on the contact; signed offsets stay relative to it even
	// inside terrain or water.
	static bool ResolveLocalOffsetPosition(RV_BoundarySmokeAnchor anchor, vector localOffset, bool placeAtCurtainTop,
		bool hasWallTop, float wallTopY, out vector position, BaseWorld world = null)
	{
		position = vector.Zero;
		if (!anchor || (placeAtCurtainTop && !hasWallTop))
			return false;

		float originY = anchor.Position[1];
		if (placeAtCurtainTop)
			originY = wallTopY;
		else if (world)
			originY = ResolveSurfaceY(world, anchor.Position);

		position = anchor.Position + (anchor.Tangent * localOffset[0]) + (anchor.Inward * localOffset[2]);
		position[1] = originY + localOffset[1];
		return true;
	}

	static void BuildBoundaryAlignedTransform(RV_BoundarySmokeAnchor anchor, vector position, out vector transform[4])
	{
		transform[0] = anchor.Tangent;
		transform[1] = vector.Up;
		transform[2] = anchor.Inward;
		transform[3] = position;
	}
}

class RV_CurtainSmokeAnchorLayout
{
	// One RGB effect's points on its wall, each carrying its color distance and
	// its authored offset: Match Across where it applies, otherwise fitted along the wall.
	static bool BuildRGBAnchors(RV_CurtainRGBConfiguration configuration, RV_ZoneShape wallShape,
		RV_PlayZoneComponent provider, BaseWorld world, int configuredMaximum, int snapshotSerial, bool hasWallTop,
		float wallTopY, notnull array<ref RV_BoundarySmokeAnchor> outAnchors)
	{
		outAnchors.Clear();
		if (!world || configuredMaximum < 1 || !configuration || !configuration.GetEnabled() || !wallShape
			|| !wallShape.IsValid())
			return false;

		float rgbCycleDistance = configuration.GetRGBCycleDistance();
		bool reverseRGBDirection;
		if (wallShape.HasOpenBoundary())
			rgbCycleDistance = GetStraightWallRGBCycleDistance(provider, reverseRGBDirection);
		if (wallShape.HasOpenBoundary() || !configuration.GetMatchAcross()
			|| !BuildMatchedRainbowAnchors(wallShape, world, configuration.GetSpacing(), configuredMaximum, snapshotSerial,
				outAnchors, configuration.GetWallReference(), rgbCycleDistance))
			BuildContinuousRainbowAnchors(wallShape, world, configuration.GetSpacing(), configuredMaximum, snapshotSerial,
				outAnchors, configuration.GetWallReference(), rgbCycleDistance, reverseRGBDirection);

		foreach (RV_BoundarySmokeAnchor anchor : outAnchors)
		{
			vector presentationPosition;
			if (!RV_CurtainSmokePlacement.ResolveLocalOffsetPosition(anchor, configuration.GetOffset(),
				configuration.GetPlaceAtCurtainTop(), hasWallTop, wallTopY, presentationPosition))
			{
				outAnchors.Clear();
				return false;
			}

			anchor.PresentationPosition = presentationPosition;
			anchor.HasPresentationPosition = true;
		}

		return !outAnchors.IsEmpty();
	}

	static float GetStraightWallRGBCycleDistance(RV_PlayZoneComponent provider, out bool reverseRGBDirection)
	{
		reverseRGBDirection = false;
		RV_CompiledVeilDescriptor descriptor;
		if (provider)
			descriptor = provider.GetActiveVeilDescriptor();
		if (!descriptor || !descriptor.IsStraightWall())
			return 1000;
		// Curtain loops are wound with the safe side on the left. Color
		// distance begins at the expanded wall end in the authored direction.
		reverseRGBDirection = !descriptor.m_bLineInsideIsLeft;
		return descriptor.m_fRGBCycleDistance;
	}

	// A wall path as a zone shape: a line for a straight wall, otherwise a polygon.
	static RV_ZoneShape CreateWallShape(notnull array<vector> wallLoop)
	{
		if (wallLoop.Count() == 2)
		{
			RV_ZoneStraightWall line = new RV_ZoneStraightWall();
			line.ConfigureWall(wallLoop[0], wallLoop[1], true);
			if (!line.IsValid())
				return null;
			return line;
		}
		if (wallLoop.Count() < 3)
			return null;

		RV_ZonePolygon wallShape = new RV_ZonePolygon();
		wallShape.Configure(wallLoop);
		if (!wallShape.IsValid())
			return null;

		return wallShape;
	}

	static void BuildContinuousRainbowAnchors(RV_ZoneShape shape, BaseWorld world, float configuredSpacing, int configuredMaximum,
		int snapshotSerial, notnull array<ref RV_BoundarySmokeAnchor> outAnchors, RV_ECurtainSmokeWallReference wallReference,
		float rgbCycleDistance, bool reverseRGBDirection)
	{
		outAnchors.Clear();
		if (!shape || !world)
			return;

		array<vector> rawPositions = {};
		int requestedCount;
		float actualSpacing;
		RV_RainbowSmokeEmitterLayout.BuildPositions(shape, configuredSpacing, configuredMaximum, rawPositions, requestedCount,
			actualSpacing);
		float cycleDistance = rgbCycleDistance;
		if (!shape.HasOpenBoundary())
			cycleDistance = RV_RainbowSmokeEmitterLayout.FitClosedCycleDistance(shape.GetBoundaryLength(), rgbCycleDistance);
		array<vector> inwards = {};
		BuildOrderedInwards(shape, rawPositions, inwards);
		for (int emitterIndex = 0; emitterIndex < rawPositions.Count(); emitterIndex++)
		{
			vector rawPosition = rawPositions[emitterIndex];
			RV_BoundarySmokeAnchor anchor = InsertAnchor(world, rawPosition, inwards[emitterIndex], wallReference,
				snapshotSerial, emitterIndex, outAnchors);
			anchor.RainbowDistance = actualSpacing * emitterIndex;
			anchor.RainbowCycleDistance = cycleDistance;
			if (reverseRGBDirection)
				anchor.RainbowDistance = shape.GetBoundaryLength() - anchor.RainbowDistance;
		}

		float hueStepDegrees;
		if (cycleDistance > 0)
			hueStepDegrees = 360.0 * actualSpacing / cycleDistance;
		else if (!outAnchors.IsEmpty())
			hueStepDegrees = 360.0 / outAnchors.Count();
		PrintFormat("RV_CURTAIN_SMOKE event=rainbow_layout boundaryLength=%1 configuredSpacing=%2 actualSpacing=%3 requested=%4 selected=%5 hueStepDegrees=%6 cycleDistance=%7 snapshot=%8",
			shape.GetBoundaryLength(), configuredSpacing, actualSpacing, requestedCount, outAnchors.Count(), hueStepDegrees,
			cycleDistance, snapshotSerial, level: LogLevel.DEBUG);
		if (cycleDistance > 0 && actualSpacing > cycleDistance / 3)
			PrintFormat("RV_CURTAIN_SMOKE event=rainbow_cycle_undersampled actualSpacing=%1 rgbCycleDistance=%2 action=reduce_spacing_or_raise_occurrence_limit",
				actualSpacing, cycleDistance, level: LogLevel.WARNING);

		if (requestedCount > outAnchors.Count())
		{
			int minimumLimit = 3;
			if (shape.HasOpenBoundary())
				minimumLimit = 2;
			PrintFormat("RV_CURTAIN_SMOKE event=rainbow_occurrence_limit requested=%1 limit=%2 configuredSpacing=%3 actualSpacing=%4 snapshot=%5",
				requestedCount, Math.Max(configuredMaximum, minimumLimit), configuredSpacing, actualSpacing, snapshotSerial,
				level: LogLevel.DEBUG);
		}
	}

	// False leaves outAnchors empty, so the caller can fit the loop instead.
	static bool BuildMatchedRainbowAnchors(RV_ZoneShape shape, BaseWorld world, float configuredSpacing, int configuredMaximum,
		int snapshotSerial, notnull array<ref RV_BoundarySmokeAnchor> outAnchors, RV_ECurtainSmokeWallReference wallReference,
		float rgbCycleDistance)
	{
		outAnchors.Clear();
		if (!shape || !world)
			return false;

		int startedAt = System.GetTickCount();
		RV_MatchedRainbowSmokeLayout layout = new RV_MatchedRainbowSmokeLayout();
		if (!layout.Build(shape, configuredSpacing, configuredMaximum))
		{
			PrintFormat("RV_CURTAIN_SMOKE event=rainbow_match_unavailable boundaryLength=%1 cellSize=%2 snapshot=%3 action=fit_around_wall",
				shape.GetBoundaryLength(), layout.CellSize, snapshotSerial, level: LogLevel.ERROR);
			return false;
		}

		float cycleDistance = rgbCycleDistance;
		if (cycleDistance <= 0)
			cycleDistance = layout.WalkingLength;
		array<vector> inwards = {};
		BuildOrderedInwards(shape, layout.Positions, inwards);
		foreach (int index, vector position : layout.Positions)
		{
			RV_BoundarySmokeAnchor anchor = InsertAnchor(world, position, inwards[index], wallReference,
				snapshotSerial, index, outAnchors);
			anchor.RainbowDistance = layout.Distances[index];
			anchor.RainbowCycleDistance = cycleDistance;
		}

		PrintFormat("RV_CURTAIN_SMOKE event=rainbow_matched_layout boundaryLength=%1 walkingLength=%2 cellSize=%3 configuredSpacing=%4 levelSpacing=%5 cycleDistance=%6 selected=%7 elapsedMs=%8 snapshot=%9",
			shape.GetBoundaryLength(), layout.WalkingLength, layout.CellSize, configuredSpacing, layout.LevelSpacing,
			cycleDistance, outAnchors.Count(), System.GetTickCount() - startedAt, snapshotSerial, level: LogLevel.DEBUG);
		if (configuredSpacing > 0 && layout.LevelSpacing > configuredSpacing)
			PrintFormat("RV_CURTAIN_SMOKE event=rainbow_occurrence_limit limit=%1 configuredSpacing=%2 levelSpacing=%3 snapshot=%4",
				configuredMaximum, configuredSpacing, layout.LevelSpacing, snapshotSerial, level: LogLevel.DEBUG);
		if (layout.LevelSpacing > cycleDistance / 3)
			PrintFormat("RV_CURTAIN_SMOKE event=rainbow_cycle_undersampled actualSpacing=%1 rgbCycleDistance=%2 action=reduce_spacing_or_raise_occurrence_limit",
				layout.LevelSpacing, cycleDistance, level: LogLevel.WARNING);
		return true;
	}

	static void BuildAnchors(RV_ZoneShape shape, BaseWorld world, float spacing, float cornerMinimumTurnDegrees,
		int configuredMaximum, int snapshotSerial, notnull array<ref RV_BoundarySmokeAnchor> outAnchors,
		RV_ECurtainSmokeWallReference wallReference)
	{
		outAnchors.Clear();
		if (!shape || !world)
			return;

		int maximum = Math.Max(configuredMaximum, 1);
		float boundaryLength = shape.GetBoundaryLength();
		if (boundaryLength <= 0)
			return;
		RV_NearPointFilter accepted = new RV_NearPointFilter(Math.Min(spacing * 0.1, 1.0));

		array<vector> straightSegments = {};
		shape.GetStraightBoundarySegments(straightSegments);
		int edgeCount = straightSegments.Count() / 2;
		int requestedRegularCount = Math.Max(Math.Ceil(boundaryLength / spacing), 1);
		if (shape.HasOpenBoundary())
			requestedRegularCount++;

		// Corner fillers go first so the cap cannot preferentially recreate uncovered convex wedges.
		int cornerAnchorCount;
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
		{
			int previousEdgeIndex = edgeIndex - 1;
			if (previousEdgeIndex < 0)
				previousEdgeIndex = edgeCount - 1;

			vector previousEdgeStart = straightSegments[previousEdgeIndex * 2];
			vector previousEdgeEnd = straightSegments[(previousEdgeIndex * 2) + 1];
			vector corner = straightSegments[edgeIndex * 2];
			vector nextEdgeEnd = straightSegments[(edgeIndex * 2) + 1];
			if (vector.DistanceSqXZ(previousEdgeEnd, corner) > 0.0001)
				continue;

			float turnDegrees;
			vector cornerInward;
			if (!RV_SmokeEmitterLayout.ResolveCornerFill(shape, previousEdgeStart, corner, nextEdgeEnd, cornerMinimumTurnDegrees,
				turnDegrees, cornerInward))
				continue;

			cornerAnchorCount++;
			if (outAnchors.Count() < maximum)
			{
				InsertAnchor(world, corner, cornerInward, wallReference, snapshotSerial, -1, outAnchors);
				accepted.Insert(corner);
			}
		}

		if (edgeCount > 0)
			PrintFormat("RV_CURTAIN_SMOKE event=corner_occurrences qualifyingCorners=%1 occurrences=%2 occurrencesPerCorner=1 minimumTurnDegrees=%3 snapshot=%4",
				cornerAnchorCount, cornerAnchorCount, cornerMinimumTurnDegrees, snapshotSerial, level: LogLevel.DEBUG);

		int requestedCount = requestedRegularCount + cornerAnchorCount;
		int remaining = maximum - outAnchors.Count();
		int selectedCount = Math.Min(requestedRegularCount, remaining);
		array<vector> rawPositions = {};
		RV_SmokeBoundarySampler.BuildPositions(shape, selectedCount, rawPositions);
		for (int selectedIndex = 0; selectedIndex < selectedCount; selectedIndex++)
		{
			vector rawPosition = rawPositions[selectedIndex];
			if (accepted.HasNear(rawPosition))
				continue;

			InsertAnchor(world, rawPosition, ResolveInward(shape, rawPosition), wallReference, snapshotSerial, -1,
				outAnchors);
			accepted.Insert(rawPosition);
		}

		float fittedSpacing;
		if (!rawPositions.IsEmpty())
			fittedSpacing = boundaryLength / rawPositions.Count();
		PrintFormat("RV_CURTAIN_SMOKE event=regular_layout boundaryLength=%1 configuredSpacing=%2 fittedSpacing=%3 requested=%4 selected=%5 cornerFillers=%6 snapshot=%7",
			boundaryLength, spacing, fittedSpacing, requestedCount, outAnchors.Count(), cornerAnchorCount, snapshotSerial, level: LogLevel.DEBUG);

		if (requestedCount > maximum)
			PrintFormat("RV_CURTAIN_SMOKE event=occurrence_limit requested=%1 limit=%2 spacing=%3 wallIncomplete=1 reason=limit_cannot_preserve_maximum_gap snapshot=%4",
				requestedCount, maximum, spacing, snapshotSerial, level: LogLevel.WARNING);
	}

	// These positions follow the boundary in order, so one edge cursor replaces
	// a full signed-distance gradient at every anchor.
	protected static void BuildOrderedInwards(RV_ZoneShape shape, notnull array<vector> positions,
		notnull array<vector> outInwards)
	{
		array<vector> segments = {};
		array<vector> loop = {};
		shape.GetStraightBoundarySegments(segments);
		if (!RV_BoundaryCurtainGeometry.BuildBoundaryLoop(segments, loop) || loop.Count() < 3)
		{
			foreach (vector position : positions)
				outInwards.Insert(ResolveInward(shape, position));
			return;
		}

		float area = RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(loop);
		int edge;
		foreach (vector position : positions)
		{
			while (edge + 3 < segments.Count()
				&& RV_LoopSegmentMath.PointSegmentDistanceXZ(position, segments[edge], segments[edge + 1]) > 0.05)
				edge += 2;

			vector outward;
			RV_BoundaryCurtainGeometry.ResolveEdgeOutwardNormal(segments[edge], segments[edge + 1], area, outward);
			outInwards.Insert(-outward);
		}
	}

	protected static vector ResolveInward(RV_ZoneShape shape, vector position)
	{
		vector inward;
		if (!shape || !shape.GetBoundaryInwardNormal(position, inward))
		{
			inward = vector.Zero;
			if (shape)
				inward = shape.GetCentre() - position;
		}

		inward[1] = 0;
		if (inward.Length() <= 0.001)
			return Vector(0, 0, 1);

		inward.Normalize();
		return inward;
	}

	protected static RV_BoundarySmokeAnchor InsertAnchor(BaseWorld world, vector rawPosition, vector inward,
		RV_ECurtainSmokeWallReference wallReference, int snapshotSerial, int rainbowSequenceIndex,
		notnull array<ref RV_BoundarySmokeAnchor> outAnchors)
	{
		vector tangent = Vector(inward[2], 0, -inward[0]);
		tangent.Normalize();
		RV_BoundarySmokeAnchor anchor = new RV_BoundarySmokeAnchor();
		anchor.Position = rawPosition;
		anchor.Position[1] = RV_CurtainSmokePlacement.ResolveSurfaceY(world, rawPosition);
		anchor.Tangent = tangent;
		anchor.Inward = inward;
		anchor.WallReference = wallReference;
		anchor.SnapshotSerial = snapshotSerial;
		anchor.RainbowSequenceIndex = rainbowSequenceIndex;
		outAnchors.Insert(anchor);
		return anchor;
	}
}
