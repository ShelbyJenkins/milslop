// One cave probe box in XZ, before the shared wall top and floor give it height.
class RV_CaveProbeBox
{
	vector Centre;
	vector Tangent;
	vector Outward;
	// X is the width along Tangent, Z the depth along Outward; Y is unset.
	vector Size;
}

// Places cave probe boxes over the band between the paired walls. An open wall
// gets one long box. Long, parallel edges in a closed loop also get one box;
// the interval still bounds the size of the intervening bends. Every box
// covers its outer wall stretch beyond the native fade and may reach a few
// metres into the play area at its inner face. Where a bend would push that
// face farther inward, the stretch is halved to follow the bend more closely.
class RV_CaveProbeLayout
{
	static const int MAX_BOXES = 2048;
	static const float MAX_FACE_LIFT = 1;
	// More halvings stack near-copies on a skewed bend without narrowing its lit sliver.
	static const int MAX_SPLITS = 2;

	// False when the loops or a box frame are degenerate, or the layout needs
	// more than MAX_BOXES boxes.
	static bool Build(notnull array<vector> innerLoop, notnull array<vector> outerLoop, float interval,
		float positionOffset, float boxLerp, notnull array<ref RV_CaveProbeBox> outBoxes)
	{
		int pointCount = innerLoop.Count();
		if (pointCount < 3 || outerLoop.Count() != pointCount)
			return BuildOrdered(innerLoop, outerLoop, interval, positionOffset, boxLerp, outBoxes);
		int start = FindCornerStart(innerLoop, outerLoop);
		if (start == 0)
			return BuildOrdered(innerLoop, outerLoop, interval, positionOffset, boxLerp, outBoxes);
		array<vector> orderedInner = {};
		array<vector> orderedOuter = {};
		for (int point = 0; point < pointCount; point++)
		{
			int source = (start + point) % pointCount;
			orderedInner.Insert(innerLoop[source]);
			orderedOuter.Insert(outerLoop[source]);
		}
		return BuildOrdered(orderedInner, orderedOuter, interval, positionOffset, boxLerp, outBoxes);
	}

	// Start at a corner so one authored vertex in the middle of a straight
	// cannot split that straight into probes at the loop seam.
	protected static int FindCornerStart(notnull array<vector> innerLoop, notnull array<vector> outerLoop)
	{
		int count = innerLoop.Count();
		for (int point = 0; point < count; point++)
		{
			int previous = (point + count - 1) % count;
			int next = (point + 1) % count;
			vector innerBefore, innerAfter, outerBefore, outerAfter;
			if (!FlatDirection(innerLoop[previous], innerLoop[point], innerBefore)
				|| !FlatDirection(innerLoop[point], innerLoop[next], innerAfter)
				|| !FlatDirection(outerLoop[previous], outerLoop[point], outerBefore)
				|| !FlatDirection(outerLoop[point], outerLoop[next], outerAfter))
				continue;
			if (vector.Dot(innerBefore, innerAfter) < 0.999 || vector.Dot(outerBefore, outerAfter) < 0.999)
				return point;
		}
		return 0;
	}

	protected static bool BuildOrdered(notnull array<vector> innerLoop, notnull array<vector> outerLoop, float interval,
		float positionOffset, float boxLerp, notnull array<ref RV_CaveProbeBox> outBoxes)
	{
		outBoxes.Clear();
		int pointCount = outerLoop.Count();
		if (pointCount < 2 || innerLoop.Count() != pointCount)
			return false;
		int edgeCount = RV_BoundaryCurtainGeometry.CountSpans(outerLoop);
		array<float> pairedDistances = {};
		float pairedLength = 0;
		for (int point = 0; point < edgeCount; point++)
		{
			pairedDistances.Insert(pairedLength);
			int following = (point + 1) % pointCount;
			pairedLength += Math.Max(
				vector.DistanceXZ(outerLoop[point], outerLoop[following]),
				vector.DistanceXZ(innerLoop[point], innerLoop[following]));
		}
		pairedDistances.Insert(pairedLength);
		if (pairedLength <= 0.001)
			return false;
		// An open span has no play area to cut into.
		RV_LoopSegmentIndex innerIndex;
		if (pointCount >= 3)
			innerIndex = RV_LoopSegmentIndex.FromLoop(innerLoop);
		if (pointCount == 2)
		{
			if (!BuildStretch(innerLoop, outerLoop, pairedDistances, edgeCount, innerIndex,
				0, pairedLength, 0, positionOffset, boxLerp, outBoxes))
				return false;
		}
		else
		{
			float runStart = 0;
			float spacing = Math.Max(interval, 1.0);
			int edge = 0;
			while (edge < edgeCount)
			{
				int straightEnd = FindStraightRunEnd(innerLoop, outerLoop, edge, edgeCount);
				float straightLength = pairedDistances[straightEnd + 1] - pairedDistances[edge];
				if (straightLength < 2 * spacing)
				{
					edge = Math.Max(edge + 1, straightEnd + 1);
					continue;
				}
				if (!BuildIntervalRun(innerLoop, outerLoop, pairedDistances, edgeCount, innerIndex, runStart,
					pairedDistances[edge], spacing, 1, positionOffset, boxLerp, outBoxes))
					return false;
				if (!BuildStretch(innerLoop, outerLoop, pairedDistances, edgeCount, innerIndex, pairedDistances[edge],
					pairedDistances[straightEnd + 1], 0, positionOffset, boxLerp, outBoxes))
					return false;
				runStart = pairedDistances[straightEnd + 1];
				edge = straightEnd + 1;
			}
			if (!BuildIntervalRun(innerLoop, outerLoop, pairedDistances, edgeCount, innerIndex, runStart, pairedLength,
				spacing, 3 - outBoxes.Count(), positionOffset, boxLerp, outBoxes))
				return false;
		}
		return !outBoxes.IsEmpty();
	}

	// Join collinear subdivisions, but stop when either wall drifts more than
	// one metre from its starting line. Bends keep interval-sized boxes.
	protected static int FindStraightRunEnd(notnull array<vector> innerLoop, notnull array<vector> outerLoop, int edge,
		int edgeCount)
	{
		int next = (edge + 1) % innerLoop.Count();
		vector innerDirection, outerDirection;
		if (!FlatDirection(innerLoop[edge], innerLoop[next], innerDirection)
			|| !FlatDirection(outerLoop[edge], outerLoop[next], outerDirection))
			return edge - 1;
		if (vector.Dot(innerDirection, outerDirection) < 0.999)
			return edge - 1;
		vector innerNormal = Vector(-innerDirection[2], 0, innerDirection[0]);
		if (Math.AbsFloat(vector.Dot(outerLoop[next] - outerLoop[edge], innerNormal)) > MAX_FACE_LIFT)
			return edge - 1;
		vector outerNormal = Vector(-outerDirection[2], 0, outerDirection[0]);
		int end = edge;
		while (end + 1 < edgeCount)
		{
			int nextEnd = (end + 2) % innerLoop.Count();
			vector nextInner, nextOuter;
			if (!FlatDirection(innerLoop[end + 1], innerLoop[nextEnd], nextInner)
				|| !FlatDirection(outerLoop[end + 1], outerLoop[nextEnd], nextOuter))
				break;
			if (vector.Dot(innerDirection, nextInner) < 0.999
				|| vector.Dot(outerDirection, nextOuter) < 0.999
				|| Math.AbsFloat(vector.Dot(innerLoop[nextEnd] - innerLoop[edge], innerNormal)) > MAX_FACE_LIFT
				|| Math.AbsFloat(vector.Dot(outerLoop[nextEnd] - outerLoop[edge], outerNormal)) > MAX_FACE_LIFT)
				break;
			end++;
		}
		return end;
	}

	protected static bool BuildIntervalRun(notnull array<vector> innerLoop, notnull array<vector> outerLoop,
		notnull array<float> pairedDistances, int edgeCount, RV_LoopSegmentIndex innerIndex, float runStart,
		float runEnd, float interval, int minimumParts, float positionOffset, float boxLerp,
		notnull array<ref RV_CaveProbeBox> outBoxes)
	{
		float runLength = runEnd - runStart;
		if (runLength <= 0.001)
			return true;
		int parts = Math.Max(minimumParts, Math.Ceil(runLength / interval));
		float spacing = runLength / parts;
		for (int part = 0; part < parts; part++)
		{
			if (!BuildStretch(innerLoop, outerLoop, pairedDistances, edgeCount, innerIndex, runStart + part * spacing,
				runStart + (part + 1) * spacing, 0, positionOffset, boxLerp, outBoxes))
				return false;
		}
		return true;
	}

	protected static bool BuildStretch(notnull array<vector> innerLoop, notnull array<vector> outerLoop,
		notnull array<float> pairedDistances, int edgeCount, RV_LoopSegmentIndex innerIndex, float stretchStart,
		float stretchEnd, int splits, float positionOffset, float boxLerp, notnull array<ref RV_CaveProbeBox> outBoxes)
	{
		float middle = (stretchStart + stretchEnd) * 0.5;
		int edge = FindPairedEdge(pairedDistances, edgeCount, middle);
		int next = (edge + 1) % outerLoop.Count();
		float progress = ResolvePairedEdgeProgress(pairedDistances, edge, middle);
		vector anchor = EdgePoint(outerLoop, edge, progress);
		vector innerPoint = EdgePoint(innerLoop, edge, progress);
		vector tangent;
		if (!FlatDirection(innerLoop[edge], innerLoop[next], tangent)
			&& !FlatDirection(outerLoop[edge], outerLoop[next], tangent))
			return false;
		vector outward = Vector(-tangent[2], 0, tangent[0]);
		vector delta = anchor - innerPoint;
		if (vector.Dot(outward, delta) < 0)
		{
			tangent = -tangent;
			outward = -outward;
		}
		float gap = vector.Dot(outward, delta);
		if (gap <= 0.001)
			return false;

		// Sideways reach, measured along the tangent from the anchor.
		float nearReach = float.MAX;
		float farReach = -float.MAX;
		int startEdge = FindPairedEdge(pairedDistances, edgeCount, stretchStart);
		int endEdge = FindPairedEdge(pairedDistances, edgeCount, stretchEnd);
		float startProgress = ResolvePairedEdgeProgress(pairedDistances, startEdge, stretchStart);
		float endProgress = ResolvePairedEdgeProgress(pairedDistances, endEdge, stretchEnd);
		array<vector> outerPoints = {};
		array<vector> innerPoints = {};
		outerPoints.Insert(EdgePoint(outerLoop, startEdge, startProgress));
		innerPoints.Insert(EdgePoint(innerLoop, startEdge, startProgress));
		outerPoints.Insert(EdgePoint(outerLoop, endEdge, endProgress));
		innerPoints.Insert(EdgePoint(innerLoop, endEdge, endProgress));
		for (int vertex = startEdge + 1; vertex <= endEdge; vertex++)
		{
			outerPoints.Insert(outerLoop[vertex]);
			innerPoints.Insert(innerLoop[vertex]);
		}
		float innerFace = float.MAX;
		float outerFace = -float.MAX;
		foreach (vector outerPoint : outerPoints)
		{
			float along = vector.Dot(outerPoint - anchor, tangent);
			nearReach = Math.Min(nearReach, along);
			farReach = Math.Max(farReach, along);
			outerFace = Math.Max(outerFace, vector.Dot(outerPoint - anchor, outward));
		}
		foreach (vector innerVertex : innerPoints)
		{
			float along = vector.Dot(innerVertex - anchor, tangent);
			nearReach = Math.Min(nearReach, along);
			farReach = Math.Max(farReach, along);
			innerFace = Math.Min(innerFace, vector.Dot(innerVertex - anchor, outward));
		}
		nearReach -= boxLerp;
		farReach += boxLerp;
		innerFace -= boxLerp;
		// An inward position offset must not pull the outer wall into the fade.
		outerFace += boxLerp + Math.Max(-positionOffset, 0);
		if (innerIndex)
		{
			float clearFace = ResolveInnerFaceClearance(innerIndex, anchor, tangent, outward, nearReach, farReach,
				innerFace, outerFace, boxLerp);
			if (clearFace - innerFace > MAX_FACE_LIFT && splits < MAX_SPLITS)
			{
				return BuildStretch(innerLoop, outerLoop, pairedDistances, edgeCount, innerIndex,
					stretchStart, middle, splits + 1, positionOffset, boxLerp, outBoxes)
					&& BuildStretch(innerLoop, outerLoop, pairedDistances, edgeCount, innerIndex,
					middle, stretchEnd, splits + 1, positionOffset, boxLerp, outBoxes);
			}
			innerFace = clearFace;
		}
		// Nothing of this box would be left outside the play area.
		if (outerFace - innerFace < 0.5)
			return true;

		RV_CaveProbeBox box = new RV_CaveProbeBox();
		box.Tangent = tangent;
		box.Outward = outward;
		box.Centre = anchor + tangent * ((nearReach + farReach) * 0.5)
			+ outward * ((innerFace + outerFace) * 0.5 + positionOffset);
		box.Size = Vector(farReach - nearReach, 0, outerFace - innerFace);
		if (outBoxes.Count() >= MAX_BOXES)
		{
			Print("RV_CURTAIN event=probe_failed reason=interval_count_limit", LogLevel.ERROR);
			return false;
		}
		outBoxes.Insert(box);
		return true;
	}

	// The lowest inner face, measured along Outward from the anchor, that keeps
	// any inner edge crossing this box within the short native fade.
	protected static float ResolveInnerFaceClearance(notnull RV_LoopSegmentIndex innerIndex, vector anchor,
		vector tangent, vector outward, float nearReach, float farReach, float innerFace, float outerFace, float boxLerp)
	{
		vector nearInner = anchor + tangent * nearReach + outward * innerFace;
		vector farInner = anchor + tangent * farReach + outward * innerFace;
		vector nearOuter = anchor + tangent * nearReach + outward * outerFace;
		vector farOuter = anchor + tangent * farReach + outward * outerFace;
		float minX = Math.Min(Math.Min(nearInner[0], farInner[0]), Math.Min(nearOuter[0], farOuter[0]));
		float maxX = Math.Max(Math.Max(nearInner[0], farInner[0]), Math.Max(nearOuter[0], farOuter[0]));
		float minZ = Math.Min(Math.Min(nearInner[2], farInner[2]), Math.Min(nearOuter[2], farOuter[2]));
		float maxZ = Math.Max(Math.Max(nearInner[2], farInner[2]), Math.Max(nearOuter[2], farOuter[2]));
		array<int> segments = {};
		innerIndex.CollectSegmentsInBox(minX, maxX, minZ, maxZ, segments);

		// A wall entering only through the short side overhang may be the next
		// inner edge at a concave corner. Raising the face for that edge would
		// remove the outer corner's probe entirely. Let the side strip blend
		// instead; it reaches only a few metres into the play area.
		float sideInset = Math.Min(2 * boxLerp, (farReach - nearReach) * 0.25);
		float coreNear = nearReach + sideInset;
		float coreFar = farReach - sideInset;
		float face = innerFace;
		foreach (int segment : segments)
		{
			vector start = innerIndex.GetStart(segment) - anchor;
			vector end = innerIndex.GetEnd(segment) - anchor;
			float startAlong = vector.Dot(start, tangent);
			float endAlong = vector.Dot(end, tangent);
			if (Math.Max(startAlong, endAlong) < coreNear || Math.Min(startAlong, endAlong) > coreFar)
				continue;
			float startAcross = vector.Dot(start, outward);
			float endAcross = vector.Dot(end, outward);
			float highest = -float.MAX;
			float lowest = float.MAX;
			if (startAlong >= coreNear && startAlong <= coreFar)
			{
				highest = Math.Max(highest, startAcross);
				lowest = Math.Min(lowest, startAcross);
			}
			if (endAlong >= coreNear && endAlong <= coreFar)
			{
				highest = Math.Max(highest, endAcross);
				lowest = Math.Min(lowest, endAcross);
			}
			float alongSpan = endAlong - startAlong;
			if (Math.AbsFloat(alongSpan) > 0.000001)
			{
				float nearCut = (coreNear - startAlong) / alongSpan;
				if (nearCut >= 0 && nearCut <= 1)
				{
					float nearAcross = startAcross + (endAcross - startAcross) * nearCut;
					highest = Math.Max(highest, nearAcross);
					lowest = Math.Min(lowest, nearAcross);
				}
				float farCut = (coreFar - startAlong) / alongSpan;
				if (farCut >= 0 && farCut <= 1)
				{
					float farAcross = startAcross + (endAcross - startAcross) * farCut;
					highest = Math.Max(highest, farAcross);
					lowest = Math.Min(lowest, farAcross);
				}
			}
			if (highest <= face || lowest >= outerFace)
				continue;
			face = Math.Max(face, Math.Min(highest - boxLerp, outerFace));
		}
		return face;
	}

	// The unit XZ direction from one point to another; false when they nearly coincide.
	protected static bool FlatDirection(vector start, vector end, out vector direction)
	{
		vector flat = end - start;
		flat[1] = 0;
		if (flat.Length() <= 0.001)
			return false;
		flat.Normalize();
		direction = flat;
		return true;
	}

	protected static vector EdgePoint(notnull array<vector> loop, int edge, float progress)
	{
		int next = (edge + 1) % loop.Count();
		return loop[edge] + (loop[next] - loop[edge]) * progress;
	}

	// The paired edge holding a distance, where each edge counts the longer of
	// its inner and outer sides.
	protected static int FindPairedEdge(notnull array<float> pairedDistances, int edgeCount, float distance)
	{
		int low = 0;
		int high = edgeCount - 1;
		while (low < high)
		{
			int middle = (low + high + 1) / 2;
			if (pairedDistances[middle] <= distance)
				low = middle;
			else
				high = middle - 1;
		}
		return low;
	}

	// Progress (0..1) along a paired edge for a distance measured the same way.
	protected static float ResolvePairedEdgeProgress(notnull array<float> pairedDistances, int edge, float distance)
	{
		float weight = pairedDistances[edge + 1] - pairedDistances[edge];
		if (weight <= 0.000001)
			return 0;
		return Math.Clamp((distance - pairedDistances[edge]) / weight, 0, 1);
	}
}
