// World-free polygon offset helpers kept separate from runtime rendering and
// physics so offset behavior can be validated without entering Play mode.
class RV_BoundaryCurtainGeometry
{
	protected static const float RV_EDGE_EPSILON = 0.001;
	static const float RV_CONNECTION_EPSILON = 0.1;
	// Inner vertices whose nearest outer points lie closer than this along the
	// outer loop share one point, a fan; its members are spread this far apart.
	protected static const float RV_FAN_TOLERANCE = 0.01;
	protected static const float RV_FAN_SPACING = 0.05;
	// Metres left between two outer walls that snap together.
	static const float RV_SNAP_GAP = 0.1;
	// A boundary edge is judged for snapping in pieces no longer than this.
	protected static const float RV_SNAP_PIECE_LENGTH = 5;
	// Two parts of the boundary no farther apart along it than this many times
	// their straight distance belong to one inside corner.
	protected static const float RV_SNAP_SAME_CORNER_RATIO = 2;
	// Two walls with less outside turning than this between them are the sides
	// of one notch.
	protected static const float RV_SNAP_NOTCH_OUTSIDE_DEGREES = 5;
	// A notch takes the offset of snapped walls no farther apart along the
	// boundary than this many offsets plus 20 m.
	protected static const float RV_SNAP_NOTCH_REACH = 4;
	// Metres a snapped offset may change per metre along the boundary.
	protected static const float RV_SNAP_TAPER = 1;
	// A snapped loop cuts an outside corner sharper than the first with chords
	// no larger than the second.
	protected static const float RV_SNAP_MITRE_DEGREES = 4;
	protected static const float RV_SNAP_FAN_DEGREES = 15;
	// Two snapped edges closer to parallel than this sine meet halfway between
	// their ends.
	protected static const float RV_SNAP_PARALLEL_SINE = 0.001;

	static bool BuildBoundaryLoop(notnull array<vector> boundarySegments, notnull array<vector> outLoop)
	{
		outLoop.Clear();
		if (boundarySegments.Count() == 2)
		{
			if (vector.DistanceXZ(boundarySegments[0], boundarySegments[1]) <= RV_EDGE_EPSILON)
				return false;
			outLoop.Copy(boundarySegments);
			return true;
		}
		if (boundarySegments.Count() < 6 || (boundarySegments.Count() % 2) != 0)
			return false;

		int edgeCount = boundarySegments.Count() / 2;
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
		{
			vector start = boundarySegments[edgeIndex * 2];
			vector end = boundarySegments[(edgeIndex * 2) + 1];
			if (vector.DistanceXZ(start, end) <= RV_EDGE_EPSILON)
				return false;

			int nextEdgeIndex = (edgeIndex + 1) % edgeCount;
			vector nextStart = boundarySegments[nextEdgeIndex * 2];
			if (vector.DistanceXZ(end, nextStart) > RV_CONNECTION_EPSILON)
				return false;

			start[1] = 0;
			outLoop.Insert(start);
		}

		return outLoop.Count() >= 3;
	}

	static bool BuildOutwardOffsetLoop(RV_ZoneShape shape, notnull array<vector> boundarySegments, float offset,
		notnull array<vector> outLoop, out int fallbackCornerCount, float snapMinimum = 0)
	{
		outLoop.Clear();
		fallbackCornerCount = 0;
		if (offset <= 0)
			return false;

		vector failurePosition;
		return BuildSignedOffsetLoop(shape, boundarySegments, offset, outLoop, fallbackCornerCount, failurePosition, null,
			snapMinimum);
	}

	// Signed distance is measured from the authored boundary: positive is the
	// SDF exterior and negative is the playable interior. Zero preserves the
	// exact source loop without running an unnecessary polygon offset. A
	// positive snapMinimum lets a larger outward offset stand as close as that
	// where facing parts of the boundary leave no room for it.
	static bool BuildSignedOffsetLoop(RV_ZoneShape shape, notnull array<vector> boundarySegments, float signedOffset,
		notnull array<vector> outLoop, out int fallbackCornerCount, out vector failurePosition = vector.Zero,
		RV_LoopIndexCache sharedCache = null, float snapMinimum = 0)
	{
		outLoop.Clear();
		fallbackCornerCount = 0;
		failurePosition = vector.Zero;
		if (!shape || !shape.IsValid())
			return false;

		RV_LoopIndexCache cache = sharedCache;
		if (!cache)
			cache = new RV_LoopIndexCache();
		array<vector> boundaryLoop = cache.GetBoundaryLoop(boundarySegments);
		if (!boundaryLoop)
			return false;
		failurePosition = boundarySegments[0];
		if (shape.HasOpenBoundary() && boundaryLoop.Count() == 2)
		{
			vector inward;
			shape.GetBoundaryInwardNormal(boundaryLoop[0], inward);
			outLoop.Insert(boundaryLoop[0] - inward * signedOffset);
			outLoop.Insert(boundaryLoop[1] - inward * signedOffset);
			return true;
		}

		float absoluteOffset = Math.AbsFloat(signedOffset);
		if (absoluteOffset <= RV_EDGE_EPSILON)
		{
			outLoop.Copy(boundaryLoop);
			return true;
		}
		if (snapMinimum > 0 && signedOffset > snapMinimum)
			return BuildSnappedOffsetLoop(boundarySegments, boundaryLoop, signedOffset, snapMinimum, outLoop, failurePosition, cache);

		int edgeCount = boundaryLoop.Count();
		// The loop is one closed polygon, so its winding fixes the exterior
		// side of every edge.
		float loopSignedDoubleArea = CalculateSignedDoubleAreaXZ(boundaryLoop);
		array<vector> shiftedStarts = {};
		array<vector> shiftedEnds = {};
		array<vector> edgeDirections = {};
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
		{
			vector start = boundarySegments[edgeIndex * 2];
			vector end = boundarySegments[(edgeIndex * 2) + 1];
			vector outward;
			if (!ResolveEdgeOutwardNormal(start, end, loopSignedDoubleArea, outward))
				return false;

			vector direction = end - start;
			direction[1] = 0;
			edgeDirections.Insert(direction);
			start += outward * signedOffset;
			end += outward * signedOffset;
			start[1] = 0;
			end[1] = 0;
			shiftedStarts.Insert(start);
			shiftedEnds.Insert(end);
		}

		// Each corner is the miter of its neighbouring offset lines. An edge that
		// runs against its source folded around an arc tighter than the offset:
		// drop it, and any sliver the skins cannot miter around, then re-miter.
		// Offsets that cross other edges still fail the topology check below.
		float maximumMiterLength = Math.Max(absoluteOffset * 4, 10);
		float minimumEdgeLength = Math.Max(absoluteOffset * 0.01, 0.05);
		array<int> survivors = {};
		for (int edgeIndex = 0; edgeIndex < edgeCount; edgeIndex++)
			survivors.Insert(edgeIndex);
		array<int> folded = {};
		for (int pass = 0; pass <= edgeCount; pass++)
		{
			outLoop.Clear();
			fallbackCornerCount = 0;
			int survivorCount = survivors.Count();
			if (survivorCount < 3)
				return false;

			for (int cornerIndex = 0; cornerIndex < survivorCount; cornerIndex++)
			{
				int previousEdgeIndex = survivors[(cornerIndex + survivorCount - 1) % survivorCount];
				int currentEdgeIndex = survivors[cornerIndex];
				vector corner;
				bool hasIntersection = IntersectLinesXZ(shiftedStarts[previousEdgeIndex], shiftedEnds[previousEdgeIndex],
					shiftedStarts[currentEdgeIndex], shiftedEnds[currentEdgeIndex], corner);
				vector originalCorner = boundaryLoop[currentEdgeIndex];
				if (!hasIntersection || vector.DistanceXZ(originalCorner, corner) > maximumMiterLength)
				{
					// A bevel midpoint stays finite for parallel and pathological joins;
					// the topology validation rejects one that folds to the wrong side.
					corner = (shiftedEnds[previousEdgeIndex] + shiftedStarts[currentEdgeIndex]) * 0.5;
					fallbackCornerCount++;
				}

				corner[1] = 0;
				outLoop.Insert(corner);
			}

			folded.Clear();
			for (int cornerIndex = 0; cornerIndex < survivorCount; cornerIndex++)
			{
				vector offsetEdge = outLoop[(cornerIndex + 1) % survivorCount] - outLoop[cornerIndex];
				if (vector.Dot(offsetEdge, edgeDirections[survivors[cornerIndex]]) <= 0
					|| offsetEdge.Length() < minimumEdgeLength)
					folded.Insert(cornerIndex);
			}
			if (folded.IsEmpty())
				break;

			for (int foldedIndex = folded.Count() - 1; foldedIndex >= 0; foldedIndex--)
				survivors.RemoveOrdered(folded[foldedIndex]);
		}

		if (!folded.IsEmpty() || outLoop.Count() < 3)
			return false;

		int failedCorner;
		if (ValidateSignedOffsetLoop(boundarySegments, boundaryLoop, outLoop, signedOffset, failedCorner, cache))
			return true;
		// Map the generated corner back to an authored world position, including its height.
		failurePosition = boundarySegments[survivors[Math.Max(failedCorner, 0)] * 2];
		return false;
	}

	// The outward offset loop of a zone whose outer wall may stand closer than
	// the offset. Where two parts of the boundary face each other across less
	// than two offsets, each wall stops half RV_SNAP_GAP short of the middle,
	// and the offset eases back along the boundary from there. A notch too
	// narrow for two walls at the minimum closes as one corner; any other two
	// parts that close fail.
	protected static bool BuildSnappedOffsetLoop(notnull array<vector> boundarySegments, notnull array<vector> boundaryLoop,
		float offset, float minimum, notnull array<vector> outLoop, out vector failurePosition, notnull RV_LoopIndexCache cache)
	{
		int edgeCount = boundaryLoop.Count();
		float area = CalculateSignedDoubleAreaXZ(boundaryLoop);

		// The boundary in pieces, each with the offset it may keep.
		array<vector> pieceStarts = {};
		array<vector> pieceEnds = {};
		array<vector> pieceDirections = {};
		array<vector> pieceNormals = {};
		array<float> pieceArcs = {};
		array<float> pieceLengths = {};
		array<int> pieceEdges = {};
		array<float> limits = {};
		// Outside turning summed along the boundary, up to and including each
		// edge's first corner.
		array<float> outsideTurning = {};
		float perimeter;
		float turning;
		for (int edge = 0; edge < edgeCount; edge++)
		{
			vector start = boundarySegments[edge * 2];
			vector end = boundarySegments[(edge * 2) + 1];
			start[1] = 0;
			end[1] = 0;
			vector outward;
			if (!ResolveEdgeOutwardNormal(start, end, area, outward))
				return false;

			vector span = end - start;
			float edgeLength = span.Length();
			vector previousStart = boundarySegments[((edge + edgeCount - 1) % edgeCount) * 2];
			previousStart[1] = 0;
			vector incoming = start - previousStart;
			float turn = Math.Atan2(RV_LoopSegmentMath.CrossXZ(incoming, span), vector.Dot(incoming, span)) * Math.RAD2DEG;
			if (area < 0)
				turn = -turn;
			if (turn > 0)
				turning += turn;
			outsideTurning.Insert(turning);

			float pieceCount = Math.Max(1.0, Math.Ceil(edgeLength / RV_SNAP_PIECE_LENGTH));
			for (int piece = 0; piece < pieceCount; piece++)
			{
				pieceStarts.Insert(start + span * (piece / pieceCount));
				pieceEnds.Insert(start + span * ((piece + 1) / pieceCount));
				pieceDirections.Insert(span * (1 / edgeLength));
				pieceNormals.Insert(outward);
				pieceArcs.Insert(perimeter + edgeLength * piece / pieceCount);
				pieceLengths.Insert(edgeLength / pieceCount);
				pieceEdges.Insert(edge);
				limits.Insert(offset);
			}
			perimeter += edgeLength;
		}

		RV_LoopSegmentIndex pieceIndex = RV_LoopSegmentIndex.FromSegments(pieceStarts, pieceEnds);
		RV_LoopSegmentIndex boundaryIndex = cache.GetIndex(boundaryLoop);
		if (!pieceIndex || !boundaryIndex)
			return false;

		int count = pieceStarts.Count();
		float reach = offset * 2 + RV_SNAP_GAP;
		float tolerance = Math.Max(Math.Min(minimum * 0.05, 0.5), 0.01);
		array<int> nearby = {};
		array<int> notchFirsts = {};
		array<int> notchLasts = {};
		array<float> notchLimits = {};
		for (int index = 0; index < count; index++)
		{
			vector a = pieceStarts[index];
			vector b = pieceEnds[index];
			vector normal = pieceNormals[index];
			pieceIndex.CollectSegmentsNearSegment(a, b, reach, nearby);
			foreach (int otherIndex : nearby)
			{
				if (otherIndex == index)
					continue;

				// Only walls that face each other hold each other back.
				vector c = pieceStarts[otherIndex];
				vector d = pieceEnds[otherIndex];
				if (Math.Max(vector.Dot(normal, c - a), vector.Dot(normal, d - a)) <= RV_EDGE_EPSILON)
					continue;
				vector otherNormal = pieceNormals[otherIndex];
				if (Math.Max(vector.Dot(otherNormal, a - c), vector.Dot(otherNormal, b - c)) <= RV_EDGE_EPSILON)
					continue;

				float distance = RV_LoopSegmentMath.SegmentDistanceXZ(a, b, c, d);
				float limit = (distance - RV_SNAP_GAP) * 0.5;
				if (limit >= offset)
					continue;

				// Two parts of one inside corner mitre as they always did.
				float along;
				float fromFraction;
				float toFraction;
				ResolveNearestAlongBoundary(a, b, c, d, distance, pieceArcs[index], pieceLengths[index],
					pieceArcs[otherIndex], pieceLengths[otherIndex], perimeter, along, fromFraction, toFraction);
				if (along <= RV_SNAP_SAME_CORNER_RATIO * distance + RV_EDGE_EPSILON)
					continue;

				// Walls with part of the zone between them do not share the
				// ground they face.
				vector middle = ((a + (b - a) * fromFraction) + (c + (d - c) * toFraction)) * 0.5;
				if (boundaryIndex.IsPointInside(middle))
					continue;

				// The sides of one notch have nothing but inside corners between them.
				int notchFirst = index;
				int notchLast = otherIndex;
				float forward = (pieceArcs[otherIndex] + toFraction * pieceLengths[otherIndex])
					- (pieceArcs[index] + fromFraction * pieceLengths[index]);
				if (forward < 0)
					forward += perimeter;
				if (forward > perimeter * 0.5)
				{
					notchFirst = otherIndex;
					notchLast = index;
				}
				float between = outsideTurning[pieceEdges[notchLast]] - outsideTurning[pieceEdges[notchFirst]];
				if (notchLast < notchFirst)
					between += outsideTurning[edgeCount - 1];
				bool sidesOfNotch = between <= RV_SNAP_NOTCH_OUTSIDE_DEGREES;
				if (limit < minimum - tolerance)
				{
					// No room for two walls. A notch closes as a corner;
					// anything else is two parts of the zone too close.
					if (sidesOfNotch)
						continue;
					failurePosition = a;
					return false;
				}
				if (sidesOfNotch && index == notchFirst && along <= offset * RV_SNAP_NOTCH_REACH + 20)
				{
					notchFirsts.Insert(notchFirst);
					notchLasts.Insert(notchLast);
					notchLimits.Insert(limit);
				}
				if (limit < limits[index])
					limits[index] = limit;
			}
		}

		// Below two snapped walls a notch takes their offset, so its end is
		// one uniform offset.
		for (int notchIndex = 0; notchIndex < notchFirsts.Count(); notchIndex++)
		{
			int inside = (notchFirsts[notchIndex] + 1) % count;
			while (inside != notchLasts[notchIndex])
			{
				if (notchLimits[notchIndex] < limits[inside])
					limits[inside] = notchLimits[notchIndex];
				inside = (inside + 1) % count;
			}
		}
		// The offset changes gently along the boundary, so the walls either
		// side of a corner agree on it.
		for (int sweep = 0; sweep < 2; sweep++)
		{
			for (int step = 0; step < count * 2; step++)
			{
				int at = step % count;
				int neighbour = (at + count - 1) % count;
				if (sweep == 1)
				{
					at = count - 1 - at;
					neighbour = (at + 1) % count;
				}
				float allowed = limits[neighbour] + RV_SNAP_TAPER * (pieceLengths[neighbour] + pieceLengths[at]) * 0.5;
				if (allowed < limits[at])
					limits[at] = allowed;
			}
		}

		// Offset edges: each piece between the offsets of its two junctions,
		// and chords around each outside corner.
		array<vector> starts = {};
		array<vector> ends = {};
		array<vector> directions = {};
		array<vector> corners = {};
		for (int built = 0; built < count; built++)
		{
			int nextPiece = (built + 1) % count;
			float beforeLimit = Math.Min(limits[(built + count - 1) % count], limits[built]);
			float afterLimit = Math.Min(limits[built], limits[nextPiece]);
			starts.Insert(pieceStarts[built] + pieceNormals[built] * beforeLimit);
			ends.Insert(pieceEnds[built] + pieceNormals[built] * afterLimit);
			directions.Insert(pieceDirections[built]);
			corners.Insert(pieceStarts[built]);
			if (pieceEdges[nextPiece] == pieceEdges[built])
				continue;

			float rawTurn = Math.Atan2(RV_LoopSegmentMath.CrossXZ(pieceDirections[built], pieceDirections[nextPiece]),
				vector.Dot(pieceDirections[built], pieceDirections[nextPiece]));
			float outsideTurn = rawTurn * Math.RAD2DEG;
			if (area < 0)
				outsideTurn = -outsideTurn;
			// A mitre reaches past the offset, which two walls RV_SNAP_GAP
			// apart cannot spare, so an outside corner is cut by chords.
			if (outsideTurn <= RV_SNAP_MITRE_DEGREES)
				continue;

			float chordCount = Math.Ceil(outsideTurn / RV_SNAP_FAN_DEGREES);
			vector last = ends[ends.Count() - 1];
			vector spoke = pieceNormals[built];
			for (int chord = 1; chord <= chordCount; chord++)
			{
				float angle = rawTurn * chord / chordCount;
				float cosine = Math.Cos(angle);
				float sine = Math.Sin(angle);
				vector point = pieceEnds[built]
					+ Vector(spoke[0] * cosine - spoke[2] * sine, 0, spoke[0] * sine + spoke[2] * cosine) * afterLimit;
				vector chordSpan = point - last;
				float chordLength = chordSpan.Length();
				if (chordLength <= RV_EDGE_EPSILON)
					continue;
				starts.Insert(last);
				ends.Insert(point);
				directions.Insert(chordSpan * (1 / chordLength));
				corners.Insert(pieceEnds[built]);
				last = point;
			}
		}

		// Each corner is where its neighbouring edges meet. An edge left
		// running against its source folded; drop it and meet again.
		int total = starts.Count();
		float maximumMiterLength = Math.Max(offset * 4, 10);
		array<int> survivors = {};
		for (int kept = 0; kept < total; kept++)
			survivors.Insert(kept);
		array<int> folded = {};
		array<vector> loop = {};
		for (int pass = 0; pass <= total; pass++)
		{
			loop.Clear();
			int survivorCount = survivors.Count();
			if (survivorCount < 3)
				return false;

			for (int cornerIndex = 0; cornerIndex < survivorCount; cornerIndex++)
			{
				int previousEdge = survivors[(cornerIndex + survivorCount - 1) % survivorCount];
				int currentEdge = survivors[cornerIndex];
				vector corner = starts[currentEdge];
				// Two edges that already meet keep their meeting point:
				// lines that are almost parallel cross anywhere along them.
				if (vector.DistanceXZ(ends[previousEdge], corner) > RV_EDGE_EPSILON)
				{
					vector first = ends[previousEdge] - starts[previousEdge];
					vector second = ends[currentEdge] - starts[currentEdge];
					float denominator = RV_LoopSegmentMath.CrossXZ(first, second);
					bool meets = Math.AbsFloat(denominator) > RV_SNAP_PARALLEL_SINE * first.Length() * second.Length();
					if (meets)
					{
						corner = starts[previousEdge] + first
							* (RV_LoopSegmentMath.CrossXZ(starts[currentEdge] - starts[previousEdge], second) / denominator);
					}
					if (!meets || vector.DistanceXZ(corners[currentEdge], corner) > maximumMiterLength)
						corner = (ends[previousEdge] + starts[currentEdge]) * 0.5;
				}
				corner[1] = 0;
				loop.Insert(corner);
			}

			folded.Clear();
			for (int testedEdge = 0; testedEdge < survivorCount; testedEdge++)
			{
				vector offsetEdge = loop[(testedEdge + 1) % survivorCount] - loop[testedEdge];
				if (vector.Dot(offsetEdge, directions[survivors[testedEdge]]) <= 0)
					folded.Insert(testedEdge);
			}
			if (folded.IsEmpty())
				break;

			for (int foldedIndex = folded.Count() - 1; foldedIndex >= 0; foldedIndex--)
				survivors.RemoveOrdered(folded[foldedIndex]);
		}
		if (!folded.IsEmpty())
			return false;

		// An edge too short for the wall skins becomes one point. Dropping it
		// would let the two walls of a snapped pair run on to wherever their
		// lines cross.
		float minimumEdgeLength = Math.Min(Math.Max(offset * 0.01, 0.05), RV_SNAP_GAP * 0.5);
		array<vector> welded = {};
		foreach (vector loopPoint : loop)
		{
			int weldedCount = welded.Count();
			if (weldedCount > 0 && vector.DistanceXZ(loopPoint, welded[weldedCount - 1]) < minimumEdgeLength)
			{
				welded[weldedCount - 1] = (welded[weldedCount - 1] + loopPoint) * 0.5;
				continue;
			}
			welded.Insert(loopPoint);
		}
		int weldedTotal = welded.Count();
		if (weldedTotal > 1 && vector.DistanceXZ(welded[0], welded[weldedTotal - 1]) < minimumEdgeLength)
		{
			welded[0] = (welded[0] + welded[weldedTotal - 1]) * 0.5;
			welded.RemoveOrdered(weldedTotal - 1);
			weldedTotal--;
		}

		// Points on the straight line between their neighbours add nothing.
		for (int straight = 0; straight < weldedTotal; straight++)
		{
			vector arriving = welded[straight] - welded[(straight + weldedTotal - 1) % weldedTotal];
			vector leaving = welded[(straight + 1) % weldedTotal] - welded[straight];
			float arrivingLength = arriving.Length();
			float leavingLength = leaving.Length();
			if (arrivingLength > RV_EDGE_EPSILON && leavingLength > RV_EDGE_EPSILON && vector.Dot(arriving, leaving) > 0
				&& Math.AbsFloat(RV_LoopSegmentMath.CrossXZ(arriving, leaving)) <= 0.0005 * arrivingLength * leavingLength)
				continue;
			outLoop.Insert(welded[straight]);
		}
		if (outLoop.Count() < 3)
			return false;

		int failedCorner;
		if (ValidateSignedOffsetLoop(boundarySegments, boundaryLoop, outLoop, minimum, failedCorner, cache))
			return true;
		failurePosition = outLoop[Math.Max(failedCorner, 0)];
		return false;
	}

	// Of the points where two segments are nearest each other, the pair nearest
	// along the boundary: how far apart they are along it, and how far along
	// each segment they lie.
	protected static void ResolveNearestAlongBoundary(vector firstStart, vector firstEnd, vector secondStart, vector secondEnd,
		float distance, float firstArc, float firstLength, float secondArc, float secondLength, float perimeter,
		out float along, out float firstFraction, out float secondFraction)
	{
		along = perimeter;
		firstFraction = 0;
		secondFraction = 0;
		for (int end = 0; end < 4; end++)
		{
			float onFirst = end;
			float onSecond = end - 2;
			vector point;
			vector nearest;
			if (end < 2)
			{
				point = firstStart + (firstEnd - firstStart) * onFirst;
				nearest = RV_LoopSegmentMath.NearestPointOnSegmentXZ(point, secondStart, secondEnd);
				onSecond = vector.DistanceXZ(secondStart, nearest) / Math.Max(vector.DistanceXZ(secondStart, secondEnd), RV_EDGE_EPSILON);
			}
			else
			{
				point = secondStart + (secondEnd - secondStart) * onSecond;
				nearest = RV_LoopSegmentMath.NearestPointOnSegmentXZ(point, firstStart, firstEnd);
				onFirst = vector.DistanceXZ(firstStart, nearest) / Math.Max(vector.DistanceXZ(firstStart, firstEnd), RV_EDGE_EPSILON);
			}
			if (vector.DistanceXZ(point, nearest) > distance + RV_EDGE_EPSILON)
				continue;

			float separation = Math.AbsFloat((firstArc + onFirst * firstLength) - (secondArc + onSecond * secondLength));
			separation = Math.Min(separation, perimeter - separation);
			if (separation < along)
			{
				along = separation;
				firstFraction = onFirst;
				secondFraction = onSecond;
			}
		}
	}

	// Reject an offset that folds a narrow feature rather than build collision
	// on the wrong side. Collapsed arcs may leave fewer corners than the source.
	protected static bool ValidateSignedOffsetLoop(notnull array<vector> boundarySegments,
		notnull array<vector> boundaryLoop, notnull array<vector> offsetLoop, float signedOffset, out int failedCorner,
		notnull RV_LoopIndexCache cache)
	{
		if (!IsSimpleLoopWoundLike(boundaryLoop, offsetLoop, failedCorner, cache))
			return false;

		float absoluteOffset = Math.AbsFloat(signedOffset);
		// A valid miter around tessellated rounded corners can sit a few
		// decimetres closer to another source segment than the nominal offset.
		// Keep this tolerance bounded; topology and sidedness still must pass.
		float tolerance = Math.Max(Math.Min(absoluteOffset * 0.05, 0.5), 0.01);
		float minimumOffset = Math.Max(absoluteOffset - tolerance, 0.001);
		// Each offset edge keeps the requested distance from every source
		// segment and lies on the requested side of the source loop.
		RV_LoopSegmentIndex sourceSegmentIndex = cache.GetBoundarySegmentIndex(boundarySegments);
		RV_LoopSegmentIndex sourceLoopIndex = cache.GetIndex(boundaryLoop);
		if (!sourceSegmentIndex || !sourceLoopIndex)
			return false;

		int edgeCount = offsetLoop.Count();
		for (int outerEdgeIndex = 0; outerEdgeIndex < edgeCount; outerEdgeIndex++)
		{
			failedCorner = outerEdgeIndex;
			vector outerStart = offsetLoop[outerEdgeIndex];
			vector outerEnd = offsetLoop[(outerEdgeIndex + 1) % edgeCount];
			if (sourceSegmentIndex.NearestDistanceToSegment(outerStart, outerEnd, minimumOffset) < minimumOffset)
			{
				if (sourceSegmentIndex.NearestDistanceToSegment(outerEnd, outerEnd, minimumOffset)
					< sourceSegmentIndex.NearestDistanceToSegment(outerStart, outerStart, minimumOffset))
					failedCorner = (outerEdgeIndex + 1) % edgeCount;
				return false;
			}

			vector midpoint = outerStart + ((outerEnd - outerStart) * 0.5);
			bool midpointInside = sourceLoopIndex.IsPointInside(midpoint);
			if ((signedOffset > 0 && midpointInside) || (signedOffset < 0 && !midpointInside))
				return false;
		}

		return true;
	}

	// World-space wall vertices, four per centreline point in the order the
	// mesh and collision builders consume them: inner-skin bottom, inner-skin
	// top, outer-skin bottom, outer-skin top. Every top vertex sits on the one
	// flat plane topY and every bottom vertex on bottomY; the centreline's own
	// Y values are ignored, so the top never follows the ground beneath it.
	static bool BuildWallVertices(notnull array<vector> surfaceLoop, float topY, float bottomY, float thickness,
		notnull array<vector> outVertices)
	{
		outVertices.Clear();
		if (surfaceLoop.Count() < 2 || topY - bottomY <= RV_EDGE_EPSILON)
			return false;

		array<vector> innerSkin = {};
		array<vector> outerSkin = {};
		if (!BuildWallSkinLoops(surfaceLoop, thickness, innerSkin, outerSkin))
			return false;

		foreach (int corner, vector innerPoint : innerSkin)
		{
			vector outerPoint = outerSkin[corner];
			innerPoint[1] = bottomY;
			outVertices.Insert(innerPoint);
			innerPoint[1] = topY;
			outVertices.Insert(innerPoint);
			outerPoint[1] = bottomY;
			outVertices.Insert(outerPoint);
			outerPoint[1] = topY;
			outVertices.Insert(outerPoint);
		}
		return true;
	}

	// The lowest and highest top and bottom vertex of a wall built by
	// BuildWallVertices; a flat top has no spread between its top vertices.
	static bool MeasureWallVertices(notnull array<vector> vertices, out float lowestTopY, out float highestTopY,
		out float lowestBottomY, out float highestBottomY)
	{
		lowestTopY = 0;
		highestTopY = 0;
		lowestBottomY = 0;
		highestBottomY = 0;
		int count = vertices.Count();
		if (count < 4 || count % 4 != 0)
			return false;

		lowestBottomY = vertices[0][1];
		highestBottomY = lowestBottomY;
		lowestTopY = vertices[1][1];
		highestTopY = lowestTopY;
		for (int index = 0; index < count; index += 4)
		{
			for (int skin = 0; skin < 2; skin++)
			{
				float bottom = vertices[index + skin * 2][1];
				float top = vertices[index + skin * 2 + 1][1];
				lowestBottomY = Math.Min(lowestBottomY, bottom);
				highestBottomY = Math.Max(highestBottomY, bottom);
				lowestTopY = Math.Min(lowestTopY, top);
				highestTopY = Math.Max(highestTopY, top);
			}
		}
		return true;
	}

	// The visible skins and physics use these same mitered corner positions.
	static bool BuildWallSkinLoops(notnull array<vector> centerLoop, float thickness,
		notnull out array<vector> innerSkin, notnull out array<vector> outerSkin, RV_LoopIndexCache sharedCache = null)
	{
		innerSkin.Clear();
		outerSkin.Clear();
		int count = centerLoop.Count();
		if (count == 2)
		{
			vector inward;
			RV_VeilGeometry.ComputeLineInwardNormal(centerLoop[0], centerLoop[1], true, inward);
			vector half = inward * (thickness * 0.5);
			innerSkin.Insert(centerLoop[0] + half);
			innerSkin.Insert(centerLoop[1] + half);
			outerSkin.Insert(centerLoop[0] - half);
			outerSkin.Insert(centerLoop[1] - half);
			return true;
		}
		RV_LoopIndexCache cache = sharedCache;
		if (!cache)
			cache = new RV_LoopIndexCache();
		if (!PreservesLoopTopologyXZ(centerLoop, centerLoop, cache))
			return false;

		float area = CalculateSignedDoubleAreaXZ(centerLoop);
		float halfThickness = thickness * 0.5;
		for (int corner = 0; corner < count; corner++)
		{
			vector cornerPoint = centerLoop[corner];
			vector previousOutward;
			vector currentOutward;
			if (!ResolveEdgeOutwardNormal(centerLoop[(corner + count - 1) % count], cornerPoint, area, previousOutward)
				|| !ResolveEdgeOutwardNormal(cornerPoint, centerLoop[(corner + 1) % count], area, currentOutward))
				return false;

			vector offset = ResolveCornerMiterOffset(previousOutward, currentOutward, halfThickness);
			innerSkin.Insert(cornerPoint - offset);
			outerSkin.Insert(cornerPoint + offset);
		}

		// Validate the actual thickness geometry, not just the centerline. Keep
		// the numerical edge tolerance here: zone clearance would reject valid
		// sub-10 cm walls.
		bool valid = PreservesLoopTopologyXZ(centerLoop, innerSkin, cache)
			&& PreservesLoopTopologyXZ(centerLoop, outerSkin, cache)
			&& DoesLoopStrictlyContainXZ(outerSkin, innerSkin, RV_EDGE_EPSILON, cache);
		for (int span = 0; valid && span < count; span++)
		{
			int next = (span + 1) % count;
			// These are the same two triangles used for each top/bottom cap.
			// Simple nested skins alone can still have folded correspondences
			// when a thickness offset has passed through a narrow feature.
			float firstCapArea = RV_LoopSegmentMath.CrossXZ(innerSkin[next] - innerSkin[span],
				outerSkin[next] - innerSkin[span]);
			float secondCapArea = RV_LoopSegmentMath.CrossXZ(outerSkin[next] - innerSkin[span],
				outerSkin[span] - innerSkin[span]);
			valid = firstCapArea * area < 0 && secondCapArea * area < 0;
		}
		if (!valid)
		{
			innerSkin.Clear();
			outerSkin.Clear();
		}
		return valid;
	}

	static bool IsWallOutsideBoundaryLoops(notnull array<vector> boundaryLoop, notnull array<vector> outerLoop,
		float thickness)
	{
		array<vector> innerSkin = {};
		array<vector> outerSkin = {};
		RV_LoopIndexCache cache = new RV_LoopIndexCache();
		return BuildWallSkinLoops(outerLoop, thickness, innerSkin, outerSkin, cache)
			&& DoesLoopStrictlyContainXZ(innerSkin, boundaryLoop, RV_CONNECTION_EPSILON, cache);
	}

	// Both loops must be simple, disjoint, and topologically nested. Checking
	// vertices alone is insufficient for a concave outer polygon because an
	// inner edge can leave and re-enter it between two contained endpoints.
	static bool DoesLoopStrictlyContainXZ(notnull array<vector> outerLoop, notnull array<vector> innerLoop,
		float minimumSeparation = RV_CONNECTION_EPSILON, RV_LoopIndexCache sharedCache = null)
	{
		if (outerLoop.Count() == 2 && innerLoop.Count() == 2)
		{
			vector inward;
			RV_VeilGeometry.ComputeLineInwardNormal(outerLoop[0], outerLoop[1], true, inward);
			return vector.DistanceXZ(outerLoop[1] - outerLoop[0], innerLoop[1] - innerLoop[0]) <= RV_CONNECTION_EPSILON
				&& vector.Dot(innerLoop[0] - outerLoop[0], inward) > minimumSeparation;
		}
		if (outerLoop.Count() < 3 || innerLoop.Count() < 3)
			return false;

		RV_LoopIndexCache cache = sharedCache;
		if (!cache)
			cache = new RV_LoopIndexCache();
		bool contains;
		if (cache.FindContainment(outerLoop, innerLoop, minimumSeparation, contains))
			return contains;

		contains = IsStrictlyContainedXZ(outerLoop, innerLoop, minimumSeparation, cache);
		cache.StoreContainment(outerLoop, innerLoop, minimumSeparation, contains);
		return contains;
	}

	protected static bool IsStrictlyContainedXZ(notnull array<vector> outerLoop, notnull array<vector> innerLoop,
		float minimumSeparation, notnull RV_LoopIndexCache cache)
	{
		RV_LoopSegmentIndex outerIndex = cache.GetIndex(outerLoop);
		if (!outerIndex || !cache.IsSimple(outerLoop) || !cache.IsSimple(innerLoop))
			return false;

		minimumSeparation = Math.Max(minimumSeparation, RV_EDGE_EPSILON);
		foreach (vector innerPoint : innerLoop)
		{
			if (!outerIndex.IsPointInside(innerPoint) || outerIndex.AnySegmentWithin(innerPoint, minimumSeparation))
				return false;
		}

		int innerCount = innerLoop.Count();
		for (int innerEdgeIndex = 0; innerEdgeIndex < innerCount; innerEdgeIndex++)
		{
			if (outerIndex.FindIntersectingSegment(innerLoop[innerEdgeIndex],
				innerLoop[(innerEdgeIndex + 1) % innerCount]) >= 0)
				return false;
		}

		return true;
	}

	// Probe volumes need paired vertices, while an offset outer loop may drop
	// collapsed corners and so carry a different point count from the inner
	// loop. Build a perimeter correspondence at every vertex from either
	// loop, preferring local projections before uniform progress, and validate
	// that the resulting connectors form a non-crossing annulus.
	static bool BuildPairedNestedLoops(notnull array<vector> innerLoop, notnull array<vector> outerLoop,
		notnull array<vector> outPairedInnerLoop, notnull array<vector> outPairedOuterLoop,
		RV_LoopIndexCache sharedCache = null, out string failureLocation = "")
	{
		failureLocation = "";
		outPairedInnerLoop.Clear();
		outPairedOuterLoop.Clear();
		RV_LoopIndexCache cache = sharedCache;
		if (!cache)
			cache = new RV_LoopIndexCache();
		if (!DoesLoopStrictlyContainXZ(outerLoop, innerLoop, RV_CONNECTION_EPSILON, cache))
			return false;
		if (innerLoop.Count() == 2 && outerLoop.Count() == 2)
		{
			outPairedInnerLoop.Copy(innerLoop);
			outPairedOuterLoop.Copy(outerLoop);
			return true;
		}

		bool reverseOuter = CalculateSignedDoubleAreaXZ(innerLoop) * CalculateSignedDoubleAreaXZ(outerLoop) < 0;
		RV_LoopArcSampler innerSampler = RV_LoopArcSampler.FromLoop(innerLoop);
		RV_LoopArcSampler outerSampler = RV_LoopArcSampler.FromLoop(outerLoop);
		if (!innerSampler || !outerSampler)
			return false;

		// Keep the one-to-one corner mapping of generated offsets while it stays a valid annulus.
		if (innerLoop.Count() == outerLoop.Count())
		{
			int indexStart = ResolveBestOuterIndexPairingStart(innerLoop, outerLoop, reverseOuter);
			for (int pointIndex = 0; pointIndex < innerLoop.Count(); pointIndex++)
			{
				outPairedInnerLoop.Insert(innerLoop[pointIndex]);
				outPairedOuterLoop.Insert(GetLoopPoint(outerLoop, indexStart, reverseOuter, pointIndex));
			}

			if (ValidatePairedNestedLoops(innerLoop, outerLoop, outPairedInnerLoop, outPairedOuterLoop, cache))
				return true;

			outPairedInnerLoop.Clear();
			outPairedOuterLoop.Clear();
		}

		if (PairByNearestOuterProgress(innerLoop, outerLoop, reverseOuter, outPairedInnerLoop, outPairedOuterLoop, cache))
			return true;

		array<float> vertexStarts = {};
		for (int vertex = 0; vertex < outerSampler.Count(); vertex++)
			vertexStarts.Insert(outerSampler.GetVertexDistance(vertex));
		float vertexStart = ResolveBestOuterStart(innerSampler, outerSampler, reverseOuter, vertexStarts);
		string failedConnector;
		if (PairFromOuterDistance(innerLoop, outerLoop, innerSampler, outerSampler, reverseOuter, vertexStart,
			outPairedInnerLoop, outPairedOuterLoop, cache, true, failedConnector))
			return true;

		// A valid correspondence may start inside an outer edge: a vertex-only phase leaves symmetric
		// shapes such as islanded in a stream of stars half an edge out of step and makes their connectors cross.
		array<float> continuousStarts = {};
		CollectContinuousOuterStarts(innerSampler, outerSampler, continuousStarts);
		float continuousStart = ResolveBestOuterStart(innerSampler, outerSampler, reverseOuter, continuousStarts);
		if (PairFromOuterDistance(innerLoop, outerLoop, innerSampler, outerSampler, reverseOuter, continuousStart,
			outPairedInnerLoop, outPairedOuterLoop, cache))
			return true;

		// Shortest sampled connectors do not guarantee a valid annulus: a tight
		// concave bend can invert sectors at the preferred phase. Try the other
		// collected phases before rejecting these otherwise nested wall paths.
		foreach (float candidateStart : continuousStarts)
		{
			if (candidateStart == vertexStart || candidateStart == continuousStart)
				continue;
			if (PairFromOuterDistance(innerLoop, outerLoop, innerSampler, outerSampler, reverseOuter, candidateStart,
				outPairedInnerLoop, outPairedOuterLoop, cache))
				return true;
		}
		failureLocation = failedConnector;
		return false;
	}

	// Collapsed offset corners change local perimeter lengths. Match nearby points
	// monotonically instead of forcing both loops through equal perimeter fractions.
	// A tight concave arc collapses onto one outer corner, so its inner vertices
	// share that nearest point: a fan. Members whose connectors face the
	// incoming edge sit just before the corner and the rest just after it, or
	// the sectors between them fold.
	protected static bool PairByNearestOuterProgress(array<vector> innerLoop, array<vector> outerLoop,
		bool reverseOuter, array<vector> pairedInner, array<vector> pairedOuter, notnull RV_LoopIndexCache cache)
	{
		array<vector> orientedOuter = {};
		for (int vertex = 0; vertex < outerLoop.Count(); vertex++)
			orientedOuter.Insert(GetLoopPoint(outerLoop, 0, reverseOuter, vertex));
		RV_LoopArcSampler inner = RV_LoopArcSampler.FromLoop(innerLoop);
		RV_LoopArcSampler outer = RV_LoopArcSampler.FromLoop(orientedOuter);
		RV_LoopSegmentIndex outerIndex = RV_LoopSegmentIndex.FromLoop(orientedOuter);
		int innerCount = innerLoop.Count();
		int outerCount = orientedOuter.Count();
		float outerLength = outer.GetLength();

		// Each inner vertex's nearest outer point and its forward outer distance.
		// The previous vertex's nearest distance plus the step between them
		// bounds the search, so the grid visits a few edges, not the whole loop.
		array<float> nearest = {}, nearestAlong = {};
		array<int> nearestEdges = {};
		array<vector> nearestPoints = {};
		array<int> candidates = {};
		float searchRadius = vector.DistanceXZ(innerLoop[0], orientedOuter[0]);
		for (int i = 0; i < innerCount; i++)
		{
			outerIndex.CollectSegmentsNearSegment(innerLoop[i], innerLoop[i], searchRadius + RV_EDGE_EPSILON, candidates);
			float bestDistance = float.MAX;
			int bestEdge = -1;
			float bestAlong;
			vector bestPoint;
			foreach (int j : candidates)
			{
				vector start = orientedOuter[j];
				vector edge = orientedOuter[(j + 1) % outerCount] - start;
				edge[1] = 0;
				float lengthSq = edge.LengthSq();
				if (lengthSq <= RV_EDGE_EPSILON * RV_EDGE_EPSILON) continue;
				float fraction = Math.Clamp(vector.DotXZ(innerLoop[i] - start, edge) / lengthSq, 0, 1);
				float distance = vector.DistanceSqXZ(innerLoop[i], start + edge * fraction);
				if (distance >= bestDistance) continue;
				bestDistance = distance;
				bestEdge = j;
				bestAlong = Math.Sqrt(lengthSq) * fraction;
				bestPoint = start + edge * fraction;
			}
			if (bestEdge < 0) return false;
			float nearestDistance = outer.GetVertexDistance(bestEdge) + bestAlong;
			if (nearestDistance >= outerLength)
				nearestDistance -= outerLength;
			nearest.Insert(nearestDistance);
			nearestAlong.Insert(bestAlong);
			nearestEdges.Insert(bestEdge);
			nearestPoints.Insert(bestPoint);
			searchRadius = Math.Sqrt(bestDistance) + vector.DistanceXZ(innerLoop[i], innerLoop[(i + 1) % innerCount]);
		}

		// Start on a vertex outside every fan, so no fan straddles the origin.
		int first = -1;
		for (int candidate = 0; candidate < innerCount && first < 0; candidate++)
		{
			if (!SharesOuterPoint(nearest[(candidate + innerCount - 1) % innerCount], nearest[candidate], outerLength)
				&& !SharesOuterPoint(nearest[candidate], nearest[(candidate + 1) % innerCount], outerLength))
				first = candidate;
		}
		if (first < 0) return false;
		float outerStart = nearest[first];
		float innerStart = inner.GetVertexDistance(first);
		// Forward outer distance from the start for each inner vertex in walking order.
		array<float> innerProgress = {}, targets = {};
		for (int step = 0; step < innerCount; step++)
		{
			int stepVertex = (first + step) % innerCount;
			float target = nearest[stepVertex] - outerStart;
			if (target < 0)
				target += outerLength;
			if (step > 0)
			{
				if (target < targets[step - 1] - RV_FAN_TOLERANCE) return false;
				target = Math.Max(target, targets[step - 1]);
			}
			targets.Insert(target);
			innerProgress.Insert(NormalizeLoopProgress((inner.GetVertexDistance(stepVertex) - innerStart) / inner.GetLength()));
		}

		float outerArea = CalculateSignedDoubleAreaXZ(orientedOuter);
		for (int fanStart = 1; fanStart < innerCount;)
		{
			int fanEnd = fanStart;
			while (fanEnd + 1 < innerCount && targets[fanEnd + 1] - targets[fanStart] <= RV_FAN_TOLERANCE)
				fanEnd++;
			int members = fanEnd - fanStart + 1;
			if (members > 1)
			{
				int head = (first + fanStart) % innerCount;
				vector corner = nearestPoints[head];
				int cornerEdge = nearestEdges[head];
				float edgeLength = outer.GetVertexDistance(cornerEdge + 1) - outer.GetVertexDistance(cornerEdge);
				vector incoming = orientedOuter[(cornerEdge + 1) % outerCount] - orientedOuter[cornerEdge];
				vector outgoing = incoming;
				float roomBefore = nearestAlong[head];
				float roomAfter = edgeLength - roomBefore;
				// At either end of its edge the shared point is an outer vertex,
				// and the fan spreads along the two edges meeting there.
				int cornerVertex = -1;
				if (roomAfter <= RV_FAN_TOLERANCE)
					cornerVertex = (cornerEdge + 1) % outerCount;
				else if (roomBefore <= RV_FAN_TOLERANCE)
					cornerVertex = cornerEdge;
				if (cornerVertex >= 0)
				{
					vector previousVertex = orientedOuter[(cornerVertex + outerCount - 1) % outerCount];
					vector nextVertex = orientedOuter[(cornerVertex + 1) % outerCount];
					incoming = orientedOuter[cornerVertex] - previousVertex;
					outgoing = nextVertex - orientedOuter[cornerVertex];
					roomBefore = vector.DistanceXZ(orientedOuter[cornerVertex], previousVertex);
					roomAfter = vector.DistanceXZ(nextVertex, orientedOuter[cornerVertex]);
				}
				// A member may sit before the corner while the incoming edge lies on
				// its connector's sector side, after it while the outgoing edge does.
				int beforeLimit = 0;
				while (beforeLimit < members && RV_LoopSegmentMath.CrossXZ(corner
					- innerLoop[(head + beforeLimit) % innerCount], incoming) * outerArea > 0)
					beforeLimit++;
				int afterStart = members;
				while (afterStart > 0 && RV_LoopSegmentMath.CrossXZ(corner
					- innerLoop[(head + afterStart - 1) % innerCount], outgoing) * outerArea > 0)
					afterStart--;
				beforeLimit = Math.Min(beforeLimit, members - 1);
				if (afterStart > beforeLimit) return false;
				int atCorner = (afterStart + beforeLimit) / 2;
				float fanTarget = targets[fanStart];
				float nextTarget = outerLength;
				if (fanEnd + 1 < innerCount)
					nextTarget = targets[fanEnd + 1];
				float spacing = RV_FAN_SPACING;
				if (atCorner > 0)
					spacing = Math.Min(spacing, Math.Min(roomBefore, fanTarget - targets[fanStart - 1]) * 0.5 / atCorner);
				int afterCount = members - 1 - atCorner;
				if (afterCount > 0)
					spacing = Math.Min(spacing, Math.Min(roomAfter, nextTarget - fanTarget) * 0.5 / afterCount);
				for (int member = 0; member < members; member++)
					targets[fanStart + member] = fanTarget + (member - atCorner) * spacing;
			}
			fanStart = fanEnd + 1;
		}

		array<float> outerProgress = {};
		foreach (float spreadTarget : targets)
			outerProgress.Insert(spreadTarget / outerLength);
		innerProgress.Insert(1);
		outerProgress.Insert(1);
		array<float> events = {};
		events.Copy(innerProgress);
		events.RemoveOrdered(events.Count() - 1);
		array<float> outerEvents = {};
		outer.CollectVertexProgressesFromDistance(outerStart, false, outerEvents);
		// Both event lists ascend, so each segment search resumes where the last stopped.
		outerEvents.Sort();
		int segment = 0;
		foreach (float outerEvent : outerEvents)
		{
			while (segment < outerProgress.Count() - 2 && outerProgress[segment + 1] < outerEvent) segment++;
			float share = (outerEvent - outerProgress[segment]) / (outerProgress[segment + 1] - outerProgress[segment]);
			events.Insert(innerProgress[segment] + share * (innerProgress[segment + 1] - innerProgress[segment]));
		}
		SortUniqueLoopProgresses(events);
		segment = 0;
		foreach (float innerEvent : events)
		{
			while (segment < innerProgress.Count() - 2 && innerProgress[segment + 1] < innerEvent) segment++;
			float share = (innerEvent - innerProgress[segment]) / (innerProgress[segment + 1] - innerProgress[segment]);
			float progress = outerProgress[segment] + share * (outerProgress[segment + 1] - outerProgress[segment]);
			pairedInner.Insert(inner.SampleFromDistance(innerStart, false, innerEvent));
			pairedOuter.Insert(outer.SampleFromDistance(outerStart, false, progress));
		}
		if (ValidatePairedNestedLoops(innerLoop, outerLoop, pairedInner, pairedOuter, cache)) return true;
		pairedInner.Clear();
		pairedOuter.Clear();
		return false;
	}

	// Two forward distances along a loop closer than the fan tolerance, either way round.
	protected static bool SharesOuterPoint(float first, float second, float loopLength)
	{
		float gap = Math.AbsFloat(first - second);
		return Math.Min(gap, loopLength - gap) <= RV_FAN_TOLERANCE;
	}

	// Pairs the loops from the inner loop's first vertex and a forward
	// perimeter distance along the outer loop; clears the output on failure.
	protected static bool PairFromOuterDistance(notnull array<vector> innerLoop, notnull array<vector> outerLoop,
		notnull RV_LoopArcSampler innerSampler, notnull RV_LoopArcSampler outerSampler, bool reverseOuter,
		float outerStart, notnull array<vector> outPairedInnerLoop, notnull array<vector> outPairedOuterLoop,
		notnull RV_LoopIndexCache cache, bool captureFailure = false, out string failedConnector = "")
	{
		array<float> progressEvents = {};
		progressEvents.Insert(0);
		innerSampler.CollectVertexProgressesFromDistance(0, false, progressEvents);
		outerSampler.CollectVertexProgressesFromDistance(outerStart, reverseOuter, progressEvents);
		SortUniqueLoopProgresses(progressEvents);

		foreach (float progress : progressEvents)
		{
			outPairedInnerLoop.Insert(innerSampler.SampleFromDistance(0, false, progress));
			outPairedOuterLoop.Insert(outerSampler.SampleFromDistance(outerStart, reverseOuter, progress));
		}

		int failedIndex;
		if (ValidatePairedNestedLoops(innerLoop, outerLoop, outPairedInnerLoop, outPairedOuterLoop, cache, failedIndex))
			return true;

		if (captureFailure && failedIndex >= 0)
			failedConnector = string.Format(" candidate_inner=%1 candidate_outer=%2",
				outPairedInnerLoop[failedIndex], outPairedOuterLoop[failedIndex]);

		outPairedInnerLoop.Clear();
		outPairedOuterLoop.Clear();
		return false;
	}

	protected static vector GetLoopPoint(notnull array<vector> loop, int startIndex, bool reverse, int step)
	{
		int index;
		if (reverse)
			index = startIndex - step;
		else
			index = startIndex + step;

		while (index < 0)
			index += loop.Count();
		index = index % loop.Count();
		return loop[index];
	}

	// The one-to-one path pairs by vertex index, so it must choose its start by
	// index pairing too. Perimeter-progress scoring lets the longer outer loop
	// pull the start a few vertices round; on a rounded outline, whose straight
	// edges carry two vertices and whose curves carry dozens, that slides whole
	// edges out of step.
	protected static int ResolveBestOuterIndexPairingStart(notnull array<vector> innerLoop,
		notnull array<vector> outerLoop, bool reverseOuter)
	{
		int count = innerLoop.Count();
		int sampleCount = Math.Max(Math.Min(count, 32), 1);
		int bestStart;
		float bestCost = float.MAX;
		for (int candidateStart = 0; candidateStart < count; candidateStart++)
		{
			float cost = 0;
			for (int sampleIndex = 0; sampleIndex < sampleCount; sampleIndex++)
			{
				int pointIndex = sampleIndex * count / sampleCount;
				cost += vector.DistanceXZ(innerLoop[pointIndex],
					GetLoopPoint(outerLoop, candidateStart, reverseOuter, pointIndex));
			}

			if (cost < bestCost)
			{
				bestCost = cost;
				bestStart = candidateStart;
			}
		}

		return bestStart;
	}

	// The candidate forward perimeter distance along the outer loop whose
	// sampled connectors are shortest; the first of equal candidates wins.
	protected static float ResolveBestOuterStart(notnull RV_LoopArcSampler innerSampler,
		notnull RV_LoopArcSampler outerSampler, bool reverseOuter, notnull array<float> startDistances)
	{
		int sampleCount = Math.Max(Math.Min(Math.Max(innerSampler.Count(), outerSampler.Count()), 32), 3);
		// The inner samples are the same for every candidate start.
		array<vector> innerSamples = {};
		for (int sampleIndex = 0; sampleIndex < sampleCount; sampleIndex++)
			innerSamples.Insert(innerSampler.SampleFromDistance(0, false, sampleIndex / (sampleCount * 1.0)));

		float bestStart = 0;
		float bestCost = float.MAX;
		foreach (float candidate : startDistances)
		{
			float cost = 0;
			for (int sampleIndex = 0; sampleIndex < sampleCount; sampleIndex++)
			{
				cost += vector.DistanceXZ(innerSamples[sampleIndex],
					outerSampler.SampleFromDistance(candidate, reverseOuter, sampleIndex / (sampleCount * 1.0)));
			}

			if (cost < bestCost)
			{
				bestCost = cost;
				bestStart = candidate;
			}
		}

		return bestStart;
	}

	// Every outer vertex, the projection of the inner start onto every outer
	// edge, and a uniform sweep, as forward perimeter distances.
	protected static void CollectContinuousOuterStarts(notnull RV_LoopArcSampler innerSampler,
		notnull RV_LoopArcSampler outerSampler, notnull array<float> outStarts)
	{
		float outerLength = outerSampler.GetLength();
		int outerCount = outerSampler.Count();
		vector innerStart = innerSampler.SampleFromDistance(0, false, 0);
		for (int edgeIndex = 0; edgeIndex < outerCount; edgeIndex++)
		{
			float edgeStartDistance = outerSampler.GetVertexDistance(edgeIndex);
			vector edgeStart = outerSampler.GetPoint(edgeIndex);
			vector edgeEnd = outerSampler.GetPoint((edgeIndex + 1) % outerCount);
			vector edgeDirection = edgeEnd - edgeStart;
			edgeDirection[1] = 0;
			float edgeLength = vector.DistanceXZ(edgeStart, edgeEnd);
			if (edgeLength <= RV_EDGE_EPSILON)
				continue;

			outStarts.Insert(NormalizeLoopProgress(edgeStartDistance / outerLength));

			vector innerOffset = innerStart - edgeStart;
			innerOffset[1] = 0;
			float projection = Math.Clamp(
				vector.Dot(innerOffset, edgeDirection) / vector.Dot(edgeDirection, edgeDirection), 0, 1);
			outStarts.Insert(NormalizeLoopProgress((edgeStartDistance + (edgeLength * projection)) / outerLength));
		}

		int candidateCount = Math.Min(Math.Max(outerCount * 8, 64), 256);
		for (int candidateIndex = 0; candidateIndex < candidateCount; candidateIndex++)
			outStarts.Insert(candidateIndex / (candidateCount * 1.0));
		SortUniqueLoopProgresses(outStarts);
		for (int startIndex = 0; startIndex < outStarts.Count(); startIndex++)
			outStarts[startIndex] = outStarts[startIndex] * outerLength;
	}

	protected static float NormalizeLoopProgress(float progress)
	{
		while (progress < 0)
			progress += 1;
		while (progress >= 1)
			progress -= 1;
		return progress;
	}

	// Sorted, clamped, and free of values closer than the correspondence
	// tolerance, so a vertex from either loop contributes one event.
	protected static void SortUniqueLoopProgresses(notnull array<float> progresses)
	{
		if (progresses.Count() < 2)
			return;

		progresses.Sort();
		array<float> unique = {};
		float lastKept = -1;
		foreach (float progress : progresses)
		{
			float clamped = Math.Clamp(progress, 0, 1);
			if (!unique.IsEmpty() && Math.AbsFloat(clamped - lastKept) <= 0.00001)
				continue;

			unique.Insert(clamped);
			lastKept = clamped;
		}
		progresses.Copy(unique);
	}

	protected static bool ValidatePairedNestedLoops(notnull array<vector> sourceInnerLoop,
		notnull array<vector> sourceOuterLoop, notnull array<vector> pairedInnerLoop,
		notnull array<vector> pairedOuterLoop, notnull RV_LoopIndexCache cache, out int failedIndex = -1)
	{
		failedIndex = -1;
		if (pairedInnerLoop.Count() < 3 || pairedInnerLoop.Count() != pairedOuterLoop.Count())
			return false;

		RV_LoopSegmentIndex sourceInnerIndex = cache.GetIndex(sourceInnerLoop);
		RV_LoopSegmentIndex sourceOuterIndex = cache.GetIndex(sourceOuterLoop);
		RV_LoopSegmentIndex connectorIndex = RV_LoopSegmentIndex.FromSegments(pairedInnerLoop, pairedOuterLoop);
		if (!sourceInnerIndex || !sourceOuterIndex || !connectorIndex)
			return false;

		float firstSectorArea = 0;
		for (int index = 0; index < pairedInnerLoop.Count(); index++)
		{
			failedIndex = index;
			vector innerPoint = pairedInnerLoop[index];
			vector outerPoint = pairedOuterLoop[index];
			if (vector.DistanceXZ(innerPoint, outerPoint) <= RV_CONNECTION_EPSILON)
				return false;

			for (int sampleIndex = 1; sampleIndex <= 3; sampleIndex++)
			{
				float fraction = sampleIndex * 0.25;
				vector connectorSample = innerPoint + ((outerPoint - innerPoint) * fraction);
				if (!sourceOuterIndex.IsPointInside(connectorSample) || sourceInnerIndex.IsPointInside(connectorSample))
					return false;
			}

			if (ConnectorCrossesLoopAwayFromEndpoint(innerPoint, outerPoint, sourceInnerIndex, innerPoint)
				|| ConnectorCrossesLoopAwayFromEndpoint(innerPoint, outerPoint, sourceOuterIndex, outerPoint))
				return false;

			if (connectorIndex.FindIntersectingSegment(innerPoint, outerPoint, index) >= 0)
				return false;

			int nextIndex = (index + 1) % pairedInnerLoop.Count();
			float firstTriangleArea = RV_LoopSegmentMath.CrossXZ(outerPoint - innerPoint,
				pairedOuterLoop[nextIndex] - innerPoint);
			float secondTriangleArea = RV_LoopSegmentMath.CrossXZ(pairedOuterLoop[nextIndex] - innerPoint,
				pairedInnerLoop[nextIndex] - innerPoint);
			if (Math.AbsFloat(firstTriangleArea) <= RV_EDGE_EPSILON
				|| Math.AbsFloat(secondTriangleArea) <= RV_EDGE_EPSILON
				|| (firstTriangleArea * secondTriangleArea) <= 0)
				return false;

			float sectorArea = firstTriangleArea + secondTriangleArea;
			if (index == 0)
				firstSectorArea = sectorArea;
			else if ((firstSectorArea * sectorArea) <= 0)
				return false;
		}

		return true;
	}

	protected static bool ConnectorCrossesLoopAwayFromEndpoint(vector connectorStart, vector connectorEnd,
		notnull RV_LoopSegmentIndex loopIndex, vector allowedEndpoint)
	{
		array<int> candidates = {};
		loopIndex.CollectSegmentsNearSegment(connectorStart, connectorEnd, RV_CONNECTION_EPSILON, candidates);
		foreach (int edgeIndex : candidates)
		{
			vector edgeStart = loopIndex.GetStart(edgeIndex);
			vector edgeEnd = loopIndex.GetEnd(edgeIndex);
			// A perimeter event from the opposite polygon usually samples the
			// interior of this source edge rather than one of its vertices.
			// Treat the complete containing edge as the connector's permitted
			// endpoint contact; every other edge intersection remains illegal.
			if (RV_LoopSegmentMath.PointSegmentDistanceXZ(allowedEndpoint, edgeStart, edgeEnd) <= RV_CONNECTION_EPSILON)
				continue;

			if (RV_LoopSegmentMath.SegmentsIntersectXZ(connectorStart, connectorEnd, edgeStart, edgeEnd))
				return true;
		}

		return false;
	}

	static float CalculateSignedDoubleAreaXZ(notnull array<vector> loop)
	{
		float area;
		for (int index = 0; index < loop.Count(); index++)
		{
			vector start = loop[index];
			vector end = loop[(index + 1) % loop.Count()];
			area += (start[0] * end[2]) - (end[0] * start[2]);
		}

		return area;
	}

	// Whether a closed loop turns toward outwardDirection at pointIndex,
	// skipping repeated points. Past such a vertex the incoming edge's own
	// line runs back across the loop.
	static bool IsLoopVertexTurningTowardXZ(notnull array<vector> loop, int pointIndex, vector outwardDirection)
	{
		int count = loop.Count();
		if (count < 3)
			return false;

		vector point = loop[pointIndex];
		vector previous = point;
		for (int back = 1; back < count && vector.DistanceXZ(previous, point) <= RV_EDGE_EPSILON; back++)
			previous = loop[(pointIndex - back + count) % count];
		vector next = point;
		for (int ahead = 1; ahead < count && vector.DistanceXZ(next, point) <= RV_EDGE_EPSILON; ahead++)
			next = loop[(pointIndex + ahead) % count];

		vector incoming = point - previous;
		vector outgoing = next - point;
		incoming[1] = 0;
		outgoing[1] = 0;
		outwardDirection[1] = 0;
		if (incoming.Length() <= RV_EDGE_EPSILON || outgoing.Length() <= RV_EDGE_EPSILON
			|| outwardDirection.Length() <= RV_EDGE_EPSILON)
			return false;

		incoming.Normalize();
		outgoing.Normalize();
		outwardDirection.Normalize();
		float turn = RV_LoopSegmentMath.CrossXZ(incoming, outgoing);
		float side = RV_LoopSegmentMath.CrossXZ(incoming, outwardDirection);
		return (turn > RV_EDGE_EPSILON && side > 0) || (turn < -RV_EDGE_EPSILON && side < 0);
	}

	static bool PreservesLoopTopologyXZ(notnull array<vector> sourceLoop, notnull array<vector> candidateLoop,
		RV_LoopIndexCache cache = null)
	{
		int failedCorner;
		return candidateLoop.Count() == sourceLoop.Count()
			&& IsSimpleLoopWoundLike(sourceLoop, candidateLoop, failedCorner, cache);
	}

	// A simple candidate loop with no zero-length edge, wound like the source.
	protected static bool IsSimpleLoopWoundLike(notnull array<vector> sourceLoop, notnull array<vector> candidateLoop,
		out int failedCorner = -1, RV_LoopIndexCache sharedCache = null)
	{
		failedCorner = -1;
		if (sourceLoop.Count() < 3 || candidateLoop.Count() < 3)
			return false;

		float sourceArea = CalculateSignedDoubleAreaXZ(sourceLoop);
		float candidateArea = CalculateSignedDoubleAreaXZ(candidateLoop);
		if (Math.AbsFloat(sourceArea) <= RV_EDGE_EPSILON || Math.AbsFloat(candidateArea) <= RV_EDGE_EPSILON
			|| (sourceArea * candidateArea) <= 0)
			return false;

		int count = candidateLoop.Count();
		for (int edgeIndex = 0; edgeIndex < count; edgeIndex++)
		{
			if (vector.DistanceXZ(candidateLoop[edgeIndex], candidateLoop[(edgeIndex + 1) % count]) <= RV_EDGE_EPSILON)
			{
				failedCorner = edgeIndex;
				return false;
			}
		}

		RV_LoopIndexCache cache = sharedCache;
		if (!cache)
			cache = new RV_LoopIndexCache();
		return cache.IsSimple(candidateLoop, failedCorner);
	}

	// Returns the horizontal normal that points away from the polygon interior.
	// The signed area makes this independent of clockwise/counter-clockwise
	// authoring for thickness, collision, and occluder placement.
	static bool ResolveEdgeOutwardNormal(vector start, vector end, float loopSignedDoubleArea, out vector outward)
	{
		outward = vector.Zero;
		vector tangent = end - start;
		tangent[1] = 0;
		if (tangent.Length() <= RV_EDGE_EPSILON || Math.AbsFloat(loopSignedDoubleArea) <= RV_EDGE_EPSILON)
			return false;

		tangent.Normalize();
		// A positive XZ shoelace area has its interior on each edge's
		// left side, so its exterior is the corresponding right normal.
		outward = Vector(tangent[2], 0, -tangent[0]);
		if (loopSignedDoubleArea < 0)
			outward = -outward;

		return true;
	}

	// Two points are one open span; three or more close the loop.
	static int CountSpans(notnull array<vector> path)
	{
		if (path.Count() == 2)
			return 1;
		return path.Count();
	}

	// An edge's spawn frame: unit tangent, outward normal and XZ length (set even
	// on failure). The tangent flips to keep the frame right-handed: native volume
	// collection can reject a mirrored transform even though a box is symmetric.
	static bool ResolveEdgeFrame(vector start, vector end, float loopSignedDoubleArea, out vector tangent,
		out vector outward, out float edgeLength)
	{
		vector flat = end - start;
		flat[1] = 0;
		edgeLength = flat.Length();
		if (!ResolveEdgeOutwardNormal(start, end, loopSignedDoubleArea, outward))
			return false;

		flat.Normalize();
		if (vector.Dot(Vector(-flat[2], 0, flat[0]), outward) < 0)
			flat = -flat;
		tangent = flat;
		return true;
	}

	// Produces the shared thickness offset at a join between two spans. The
	// normal-bisector miter keeps adjacent inside/outside skins welded at polygon
	// corners instead of opening a visible vertical crack.
	static vector ResolveCornerMiterOffset(vector previousOutward, vector nextOutward, float perpendicularDistance)
	{
		if (Math.AbsFloat(perpendicularDistance) <= RV_EDGE_EPSILON)
			return vector.Zero;

		vector miter = previousOutward + nextOutward;
		if (miter.Length() <= RV_EDGE_EPSILON)
			return nextOutward * perpendicularDistance;

		miter.Normalize();
		float projection = vector.Dot(miter, nextOutward);
		if (Math.AbsFloat(projection) <= RV_EDGE_EPSILON)
			return nextOutward * perpendicularDistance;

		float miterLength = perpendicularDistance / projection;
		float maximumLength = Math.AbsFloat(perpendicularDistance) * 4;
		if (Math.AbsFloat(miterLength) > maximumLength)
		{
			if (miterLength < 0)
				miterLength = -maximumLength;
			else
				miterLength = maximumLength;
		}

		return miter * miterLength;
	}

	protected static bool IntersectLinesXZ(vector firstStart, vector firstEnd, vector secondStart, vector secondEnd,
		out vector intersection)
	{
		intersection = vector.Zero;
		vector firstDirection = firstEnd - firstStart;
		vector secondDirection = secondEnd - secondStart;
		float denominator = RV_LoopSegmentMath.CrossXZ(firstDirection, secondDirection);
		if (Math.AbsFloat(denominator) <= RV_EDGE_EPSILON)
			return false;

		float firstDistance = RV_LoopSegmentMath.CrossXZ(secondStart - firstStart, secondDirection) / denominator;
		intersection = firstStart + (firstDirection * firstDistance);
		intersection[1] = 0;
		return true;
	}
}

class RV_CachedLoopIndex
{
	ref array<vector> Loop;
	ref RV_LoopSegmentIndex Index;
	bool Tested;
	bool Simple;
	int FailedSegment = -1;
}

class RV_CachedContainment
{
	ref array<vector> Outer;
	ref array<vector> Inner;
	float Separation;
	bool Contains;
}

// One layout's loop grids, so each loop is indexed and tested for
// self-intersection once and no containment test runs twice. Loops match by
// identity, so a loop must not change once it has been cached.
class RV_LoopIndexCache
{
	protected ref array<ref RV_CachedLoopIndex> m_aLoops = {};
	protected ref array<ref RV_CachedContainment> m_aContainments = {};
	protected ref array<vector> m_aBoundarySegments;
	protected ref array<vector> m_aBoundaryLoop;
	protected ref RV_LoopSegmentIndex m_BoundarySegmentIndex;

	// The loop every offset of the layout starts from, or null when the
	// segments do not close one.
	array<vector> GetBoundaryLoop(notnull array<vector> boundarySegments)
	{
		if (m_aBoundarySegments != boundarySegments)
		{
			m_aBoundarySegments = boundarySegments;
			m_BoundarySegmentIndex = null;
			m_aBoundaryLoop = {};
			if (!RV_BoundaryCurtainGeometry.BuildBoundaryLoop(boundarySegments, m_aBoundaryLoop))
				m_aBoundaryLoop = null;
		}
		return m_aBoundaryLoop;
	}

	// The boundary's own segments, which every offset keeps its distance from.
	RV_LoopSegmentIndex GetBoundarySegmentIndex(notnull array<vector> boundarySegments)
	{
		GetBoundaryLoop(boundarySegments);
		if (!m_BoundarySegmentIndex)
		{
			array<vector> starts = {};
			array<vector> ends = {};
			int edgeCount = boundarySegments.Count() / 2;
			for (int edge = 0; edge < edgeCount; edge++)
			{
				starts.Insert(boundarySegments[edge * 2]);
				ends.Insert(boundarySegments[(edge * 2) + 1]);
			}
			m_BoundarySegmentIndex = RV_LoopSegmentIndex.FromSegments(starts, ends);
		}
		return m_BoundarySegmentIndex;
	}

	RV_LoopSegmentIndex GetIndex(notnull array<vector> loop)
	{
		return Find(loop).Index;
	}

	// HasSelfIntersection's answer and first offending edge, found once.
	bool IsSimple(notnull array<vector> loop, out int failedSegment = -1)
	{
		RV_CachedLoopIndex cached = Find(loop);
		if (!cached.Tested)
		{
			int failed = -1;
			cached.Simple = cached.Index && !cached.Index.HasSelfIntersection(failed);
			cached.FailedSegment = failed;
			cached.Tested = true;
		}
		failedSegment = cached.FailedSegment;
		return cached.Simple;
	}

	bool FindContainment(notnull array<vector> outerLoop, notnull array<vector> innerLoop, float minimumSeparation,
		out bool contains)
	{
		foreach (RV_CachedContainment cached : m_aContainments)
		{
			if (cached.Outer == outerLoop && cached.Inner == innerLoop && cached.Separation == minimumSeparation)
			{
				contains = cached.Contains;
				return true;
			}
		}
		return false;
	}

	void StoreContainment(notnull array<vector> outerLoop, notnull array<vector> innerLoop, float minimumSeparation,
		bool contains)
	{
		RV_CachedContainment cached = new RV_CachedContainment();
		cached.Outer = outerLoop;
		cached.Inner = innerLoop;
		cached.Separation = minimumSeparation;
		cached.Contains = contains;
		m_aContainments.Insert(cached);
	}

	protected RV_CachedLoopIndex Find(notnull array<vector> loop)
	{
		foreach (RV_CachedLoopIndex cached : m_aLoops)
		{
			if (cached.Loop == loop)
				return cached;
		}
		RV_CachedLoopIndex added = new RV_CachedLoopIndex();
		added.Loop = loop;
		added.Index = RV_LoopSegmentIndex.FromLoop(loop);
		m_aLoops.Insert(added);
		return added;
	}
}
