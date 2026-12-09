// Subdivide the already-mitered skins, never the source outline used by layout
// and occluders. Stations and heights are calculated once so separate chunks
// consume identical world-space positions at their shared boundaries.
class RV_CurtainWallMeshLayout
{
	// Engineering defaults, not published Enfusion limits. Faces are at most
	// 64 m along either skin and vertically; several faces share one host.
	static const float MAX_FACE_SIZE = 64;
	static const float MAX_CHUNK_LENGTH = 512;
	static const int MAX_CHUNK_ROWS = 8;
	ref array<vector> InnerSkin = {};
	ref array<vector> OuterSkin = {};
	ref array<float> PerimeterU = {};
	ref array<float> Heights = {};
	bool ReverseWinding;
	bool OpenPath;

	void Build(notnull array<vector> corners, notnull array<vector> sourceLoop, float topY, float bottomY)
	{
		InnerSkin.Clear();
		OuterSkin.Clear();
		PerimeterU.Clear();
		Heights.Clear();
		OpenPath = sourceLoop.Count() == 2;
		ReverseWinding = RV_BoundaryCurtainGeometry.CalculateSignedDoubleAreaXZ(sourceLoop) < 0;
		float perimeter = 0;
		int spanCount = RV_BoundaryCurtainGeometry.CountSpans(sourceLoop);
		for (int span = 0; span < spanCount; span++)
		{
			int next = (span + 1) % sourceLoop.Count();
			vector innerStart = corners[span * 4];
			vector outerStart = corners[span * 4 + 2];
			vector innerEnd = corners[next * 4];
			vector outerEnd = corners[next * 4 + 2];
			float skinLength = Math.Max(vector.DistanceXZ(innerStart, innerEnd),
				vector.DistanceXZ(outerStart, outerEnd));
			int steps = Math.Max(1, Math.Ceil(skinLength / MAX_FACE_SIZE));
			float centreLength = vector.DistanceXZ(sourceLoop[span], sourceLoop[next]);
			for (int step = 0; step < steps; step++)
			{
				float fraction = step / (steps * 1.0);
				InnerSkin.Insert(innerStart + (innerEnd - innerStart) * fraction);
				OuterSkin.Insert(outerStart + (outerEnd - outerStart) * fraction);
				PerimeterU.Insert(perimeter + centreLength * fraction);
			}
			perimeter += centreLength;
		}
		// Reuse the first station exactly at the closing seam.
		int seam = spanCount % sourceLoop.Count();
		InnerSkin.Insert(corners[seam * 4]);
		OuterSkin.Insert(corners[seam * 4 + 2]);
		PerimeterU.Insert(perimeter);
		int rows = Math.Max(1, Math.Ceil((topY - bottomY) / MAX_FACE_SIZE));
		for (int row = 0; row < rows; row++)
			Heights.Insert(bottomY + (topY - bottomY) * (row / (rows * 1.0)));
		Heights.Insert(topY);
	}

	vector SpanDirection(int span)
	{
		vector direction = InnerSkin[span + 1] + OuterSkin[span + 1]
			- InnerSkin[span] - OuterSkin[span];
		direction[1] = 0;
		direction.Normalize();
		return direction;
	}

	// A horizontal strip uses the same stations and chunk bounds as walls.
	// Paired loops keep concave corners and the closing seam connected.
	bool BuildRoof(notnull array<vector> innerLoop, notnull array<vector> outerLoop, float topY)
	{
		InnerSkin.Clear();
		OuterSkin.Clear();
		PerimeterU.Clear();
		Heights.Clear();
		int pointCount = innerLoop.Count();
		if (pointCount < 2 || outerLoop.Count() != pointCount)
			return false;
		OpenPath = pointCount == 2;
		int spanCount = RV_BoundaryCurtainGeometry.CountSpans(innerLoop);
		for (int span = 0; span < spanCount; span++)
		{
			int next = (span + 1) % pointCount;
			float length = Math.Max(vector.DistanceXZ(innerLoop[span], innerLoop[next]),
				vector.DistanceXZ(outerLoop[span], outerLoop[next]));
			int steps = Math.Max(1, Math.Ceil(length / MAX_FACE_SIZE));
			for (int step = 0; step < steps; step++)
			{
				float fraction = step / (steps * 1.0);
				vector inner = vector.Lerp(innerLoop[span], innerLoop[next], fraction);
				vector outer = vector.Lerp(outerLoop[span], outerLoop[next], fraction);
				inner[1] = topY;
				outer[1] = topY;
				InnerSkin.Insert(inner);
				OuterSkin.Insert(outer);
			}
		}
		int seam = spanCount % pointCount;
		vector lastInner = innerLoop[seam];
		vector lastOuter = outerLoop[seam];
		lastInner[1] = topY;
		lastOuter[1] = topY;
		InnerSkin.Insert(lastInner);
		OuterSkin.Insert(lastOuter);
		Heights.Insert(topY);
		return true;
	}

	void SplitTextureRepeats(float repeatDistance)
	{
		for (int span = 0; span < PerimeterU.Count() - 1; span++)
		{
			float boundary = (Math.Floor(PerimeterU[span] / repeatDistance) + 1) * repeatDistance;
			if (boundary >= PerimeterU[span + 1])
				continue;
			float fraction = (boundary - PerimeterU[span]) / (PerimeterU[span + 1] - PerimeterU[span]);
			InnerSkin.InsertAt(vector.Lerp(InnerSkin[span], InnerSkin[span + 1], fraction), span + 1);
			OuterSkin.InsertAt(vector.Lerp(OuterSkin[span], OuterSkin[span + 1], fraction), span + 1);
			PerimeterU.InsertAt(boundary, span + 1);
		}
	}

	int FindChunkEnd(int firstSpan, int maxSpans, bool straightOnly = false, float textureRepeatDistance = 0)
	{
		float length = 0;
		int end = firstSpan;
		vector firstDirection;
		if (straightOnly)
			firstDirection = SpanDirection(firstSpan);
		while (end < InnerSkin.Count() - 1 && end - firstSpan < maxSpans)
		{
			if (textureRepeatDistance > 0 && PerimeterU[end + 1]
				> (Math.Floor(PerimeterU[firstSpan] / textureRepeatDistance) + 1) * textureRepeatDistance)
				break;
			// An object-space water frame can follow one straight run, but
			// cannot turn around a corner inside the same mesh host.
			if (straightOnly && end > firstSpan
				&& vector.Dot(firstDirection, SpanDirection(end)) < 0.999999)
				break;
			float spanLength = Math.Max(vector.DistanceXZ(InnerSkin[end], InnerSkin[end + 1]),
				vector.DistanceXZ(OuterSkin[end], OuterSkin[end + 1]));
			if (end > firstSpan && length + spanLength > MAX_CHUNK_LENGTH)
				break;
			length += spanLength;
			end++;
		}
		return end;
	}

	vector ResolveChunkOrigin(int firstSpan, int endSpan, int firstRow, int endRow)
	{
		vector minimum = InnerSkin[firstSpan];
		vector maximum = minimum;
		for (int station = firstSpan; station <= endSpan; station++)
		{
			vector inner = InnerSkin[station];
			vector outer = OuterSkin[station];
			minimum[0] = Math.Min(minimum[0], Math.Min(inner[0], outer[0]));
			minimum[2] = Math.Min(minimum[2], Math.Min(inner[2], outer[2]));
			maximum[0] = Math.Max(maximum[0], Math.Max(inner[0], outer[0]));
			maximum[2] = Math.Max(maximum[2], Math.Max(inner[2], outer[2]));
		}
		minimum[1] = Heights[firstRow];
		maximum[1] = Heights[endRow];
		return (minimum + maximum) * 0.5;
	}
}
