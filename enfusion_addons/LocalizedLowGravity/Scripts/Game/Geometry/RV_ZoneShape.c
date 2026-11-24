enum RV_EPlayableInteriorStatus
{
	NONE,
	PRESENT,
	UNKNOWN
}

class RV_ZoneShape
{
	protected static const float RV_RECOVERY_EPSILON = 0.05;
	protected static const int RV_RECOVERY_ITERATIONS = 64;
	protected int m_iSnapshotSerial;
	protected bool m_bSnapshotReadOnly;

	void BeginQuery() {}

	// Mutable sources increment this whenever query-visible state changes;
	// detached snapshots retain the captured value.
	int GetSnapshotSerial() { return m_iSnapshotSerial; }

	// Detached read-only copy; the null default fails closed.
	RV_ZoneShape CreateSnapshot() { return null; }

	bool IsSnapshotReadOnly() { return m_bSnapshotReadOnly; }

	RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		if (!IsValid())
			return RV_EPlayableInteriorStatus.NONE;

		return RV_EPlayableInteriorStatus.UNKNOWN;
	}

	// Negative inside, positive outside, and zero on the boundary.
	float SignedDistance(vector position) { return float.MAX; }

	bool Contains(vector position) { return SignedDistance(position) <= 0; }
	float DistanceToEdge(vector position) { return -SignedDistance(position); }
	vector GetCentre() { return vector.Zero; }
	float GetBoundingRadius() { return 0; }

	// Horizontal boundary length in metres. Compositions return the sum of
	// their operand boundaries, an upper bound across removed seams.
	float GetBoundaryLength() { return 0; }

	void GetBoundarySamples(int count, notnull array<vector> outSamples) {}

	// True only when boundary samples form one ordered, closed loop. Boolean
	// compositions return false: their filtered samples keep no loop topology.
	bool HasOrderedBoundaryLoop() { return false; }

	// An ordered finite line has endpoints and must never be closed by a
	// presentation consumer.
	bool HasOpenBoundary() { return false; }

	void GetBoundaryMarkerPositions(float spacing, notnull array<vector> outPositions)
	{
		if (!IsValid() || spacing <= 0)
			return;

		if (!HasOpenBoundary())
		{
			array<vector> segments = {};
			GetStraightBoundarySegments(segments);
			for (int i = 0; i + 1 < segments.Count(); i += 2)
				InsertFittedSegmentMarkerPositions(segments[i], segments[i + 1], spacing, outPositions);

			if (!segments.IsEmpty())
				return;
		}

		float boundaryLength = GetBoundaryLength();
		if (boundaryLength <= 0)
			return;

		int count = Math.Ceil(boundaryLength / spacing);
		count = Math.Max(count, 1);
		GetBoundarySamples(count, outPositions);
	}

	void GetStraightBoundaryEdgeLengths(notnull array<float> outEdgeLengths) {}

	// Straight-edged shapes return start/end pairs in edge order. Presentation
	// places two smoke anchors at every vertex, one for each incident edge.
	void GetStraightBoundarySegments(notnull array<vector> outSegments) {}

	// Zero means no single constant-radius boundary. Circles override it so
	// presentation can diagnose curvature without a concrete shape cast.
	float GetConstantBoundaryRadius() { return 0; }

	// Fit whole marker cells to one segment: anchors stay off ambiguous
	// vertices, short edges still get one, and no gap exceeds spacing.
	protected void InsertFittedSegmentMarkerPositions(vector segmentStart, vector segmentEnd, float spacing,
		notnull array<vector> outPositions)
	{
		if (spacing <= 0)
			return;

		float segmentLength = vector.DistanceXZ(segmentStart, segmentEnd);
		if (segmentLength <= 0.0001)
			return;

		int count = Math.Max(Math.Ceil(segmentLength / spacing), 1);
		for (int markerIndex = 0; markerIndex < count; markerIndex++)
		{
			float fraction = (markerIndex + 0.5) / count;
			outPositions.Insert(segmentStart + ((segmentEnd - segmentStart) * fraction));
		}
	}

	// The negative signed-distance gradient points into the zone, so straight
	// edges share one normal and curves rotate smoothly between samples.
	bool GetBoundaryInwardNormal(vector position, out vector inward)
	{
		if (!IsValid())
			return false;

		vector outward = HorizontalDistanceGradient(position, GradientEpsilon());
		if (outward.Length() <= 0.000001)
			return false;

		outward.Normalize();
		inward = -outward;
		return true;
	}

	bool IsValid() { return false; }
	string GetDebugName() { return "RV_ZoneShape(unconfigured)"; }

	bool FindNearestInterior(vector position, float edgeClearance, out vector interior)
	{
		if (!IsValid())
			return false;

		float targetDistance = -Math.Max(edgeClearance, 0);
		vector candidate = position;
		float initialDistance = SignedDistance(candidate);
		if (initialDistance <= targetDistance + RV_RECOVERY_EPSILON)
		{
			interior = candidate;
			return true;
		}

		if (initialDistance == float.MAX)
			return false;

		float gradientEpsilon = GradientEpsilon();
		float initialDeficit = Math.Max(initialDistance - targetDistance, 0);
		float distanceAwareStep = initialDeficit / (RV_RECOVERY_ITERATIONS * 0.5);
		float maximumStep = Math.Max(Math.Max(GetBoundingRadius() * 0.25, 1.0), distanceAwareStep);
		// The Y term is zero for shapes that ignore altitude.
		vector offsetY = Vector(0, gradientEpsilon, 0);
		for (int iteration = 0; iteration < RV_RECOVERY_ITERATIONS; iteration++)
		{
			float distance = SignedDistance(candidate);
			if (distance <= targetDistance + RV_RECOVERY_EPSILON)
			{
				interior = candidate;
				return true;
			}

			vector gradient = HorizontalDistanceGradient(candidate, gradientEpsilon);
			gradient[1] = SignedDistance(candidate + offsetY) - SignedDistance(candidate - offsetY);
			float gradientLength = gradient.Length();
			if (gradientLength <= 0.000001)
			{
				array<vector> boundarySamples = {};
				GetBoundarySamples(32, boundarySamples);
				float nearestBoundaryDistance = -1;
				vector nearestBoundary;
				foreach (vector boundarySample : boundarySamples)
				{
					float sampleDistance = vector.Distance(candidate, boundarySample);
					if (nearestBoundaryDistance >= 0 && sampleDistance >= nearestBoundaryDistance)
						continue;

					nearestBoundaryDistance = sampleDistance;
					nearestBoundary = boundarySample;
				}

				if (nearestBoundaryDistance >= 0)
				{
					candidate = nearestBoundary;
					continue;
				}

				gradient = candidate - GetCentre();
				gradientLength = gradient.Length();
				if (gradientLength <= 0.000001)
					return false;
			}

			float step = Math.Min(Math.Max(distance - targetDistance, RV_RECOVERY_EPSILON), maximumStep);
			candidate -= (gradient / gradientLength) * step;
		}

		if (SignedDistance(candidate) > targetDistance + RV_RECOVERY_EPSILON)
			return false;

		interior = candidate;
		return true;
	}

	protected float GradientEpsilon() { return Math.Max(Math.Min(GetBoundingRadius() * 0.001, 0.25), 0.01); }

	protected vector HorizontalDistanceGradient(vector position, float epsilon)
	{
		vector offsetX = Vector(epsilon, 0, 0);
		vector offsetZ = Vector(0, 0, epsilon);
		float deltaX = SignedDistance(position + offsetX) - SignedDistance(position - offsetX);
		float deltaZ = SignedDistance(position + offsetZ) - SignedDistance(position - offsetZ);
		return Vector(deltaX, 0, deltaZ);
	}

	protected void MarkSnapshotReadOnly() { m_bSnapshotReadOnly = true; }
}
