// Immutable travel endpoints and authored inward normal shared by all
// snapshots of one compiled wall. Translated snapshots recompute their own
// normal with float roundoff, so only this one identifies the route.
class RV_StraightWallTravel
{
	protected vector m_vStart;
	protected vector m_vDestination;
	protected vector m_vInward;
	void RV_StraightWallTravel(vector start, vector destination, vector inward)
	{
		m_vStart = start;
		m_vDestination = destination;
		m_vInward = inward;
	}
	vector GetStart() { return m_vStart; }
	vector GetDestination() { return m_vDestination; }
	vector GetInward() { return m_vInward; }
}

// One horizontal half-plane. The endpoints bound presentation and collision,
// never rule distances: there are no invisible polygon return edges.
class RV_ZoneStraightWall : RV_ZoneShape
{
	protected vector m_vStart;
	protected vector m_vEnd;
	protected vector m_vInward;
	protected bool m_bInsideIsLeft;
	protected float m_fAbsoluteTopY;
	protected ref RV_StraightWallTravel m_Travel;

	void ConfigureWall(vector start, vector end, bool insideIsLeft, float absoluteTopY = 0)
	{
		if (IsSnapshotReadOnly())
			return;
		m_vStart = start;
		m_vEnd = end;
		m_bInsideIsLeft = insideIsLeft;
		m_fAbsoluteTopY = absoluteTopY;
		m_Travel = null;
		RV_VeilGeometry.ComputeLineInwardNormal(start, end, insideIsLeft, m_vInward);
		m_iSnapshotSerial++;
	}

	override bool IsValid()
	{
		return vector.DistanceXZ(m_vStart, m_vEnd) > 0.001;
	}

	override RV_ZoneShape CreateSnapshot()
	{
		RV_ZoneStraightWall snapshot = new RV_ZoneStraightWall();
		snapshot.ConfigureWall(m_vStart, m_vEnd, m_bInsideIsLeft, m_fAbsoluteTopY);
		snapshot.m_Travel = m_Travel;
		snapshot.m_iSnapshotSerial = m_iSnapshotSerial;
		snapshot.MarkSnapshotReadOnly();
		return snapshot;
	}

	override float SignedDistance(vector position)
	{
		if (!IsValid())
			return float.MAX;
		return -vector.Dot(position - m_vStart, m_vInward);
	}

	override vector GetCentre() { return (m_vStart + m_vEnd) * 0.5; }
	override float GetBoundingRadius() { return GetBoundaryLength() * 0.5; }
	float GetAbsoluteTopY() { return m_fAbsoluteTopY; }
	RV_StraightWallTravel GetTravel() { return m_Travel; }
	void SetTravel(RV_StraightWallTravel travel)
	{
		if (!IsSnapshotReadOnly())
			m_Travel = travel;
	}

	override RV_EPlayableInteriorStatus GetPlayableInteriorStatus(float minimumClearance = 0.01)
	{
		if (IsValid())
			return RV_EPlayableInteriorStatus.PRESENT;
		return RV_EPlayableInteriorStatus.NONE;
	}

	override bool FindNearestInterior(vector position, float edgeClearance, out vector interior)
	{
		interior = position;
		if (!IsValid())
			return false;
		float deficit = SignedDistance(position) + Math.Max(edgeClearance, 0);
		if (deficit > 0)
			interior += m_vInward * deficit;
		return true;
	}

	override string GetDebugName() { return "RV_ZoneStraightWall(half-plane)"; }

	override bool HasOpenBoundary() { return true; }
	override float GetBoundaryLength() { return vector.DistanceXZ(m_vStart, m_vEnd); }

	override void GetStraightBoundarySegments(notnull array<vector> outSegments)
	{
		// Orient the open edge with the safe side on its left, independent of
		// the author's Inside Side choice. Thickness shares it.
		if (m_bInsideIsLeft)
		{
			outSegments.Insert(m_vStart);
			outSegments.Insert(m_vEnd);
		}
		else
		{
			outSegments.Insert(m_vEnd);
			outSegments.Insert(m_vStart);
		}
	}

	override void GetBoundarySamples(int count, notnull array<vector> outSamples)
	{
		if (count == 1)
		{
			outSamples.Insert((m_vStart + m_vEnd) * 0.5);
			return;
		}
		for (int index = 0; index < count; index++)
			outSamples.Insert(vector.Lerp(m_vStart, m_vEnd, index / (count - 1.0)));
	}

	override bool GetBoundaryInwardNormal(vector position, out vector inward)
	{
		inward = m_vInward;
		return IsValid();
	}
}

// Compute a conservative, fixed outer-box span for the entire authored route.
// Presentation and half-plane rules use the world-spanning line.
class RV_StraightOuterCollisionSpan
{
	static void Resolve(vector worldMin, vector worldMax, vector start, vector end,
		vector travelStart, vector travelEnd, float thickness, out float first, out float last)
	{
		first = 0;
		last = 1;
		vector tangent = end - start;
		tangent[1] = 0;
		float length = tangent.Length();
		tangent = tangent / length;
		vector normal = Vector(-tangent[2], 0, tangent[0]);
		// Preserve an apron beyond the authored world bounds and at both ends.
		float apron = 100;
		array<vector> polygon = {
			Vector(worldMin[0] - apron, 0, worldMin[2] - apron),
			Vector(worldMax[0] + apron, 0, worldMin[2] - apron),
			Vector(worldMax[0] + apron, 0, worldMax[2] + apron),
			Vector(worldMin[0] - apron, 0, worldMax[2] + apron)};
		float normalStart = vector.Dot(travelStart, normal);
		float normalEnd = vector.Dot(travelEnd, normal);
		float halfWidth = thickness * 0.5 + 1;
		array<vector> scratch = {};
		Clip(polygon, start, normal, Math.Min(normalStart, normalEnd) - halfWidth, true, scratch);
		polygon.Clear();
		Clip(scratch, start, normal, Math.Max(normalStart, normalEnd) + halfWidth, false, polygon);
		// A route wholly outside the world keeps the full span.
		if (polygon.IsEmpty())
			return;
		float minimum = float.MAX;
		float maximum = -float.MAX;
		foreach (vector point : polygon)
		{
			float along = vector.Dot(point - start, tangent);
			minimum = Math.Min(minimum, along);
			maximum = Math.Max(maximum, along);
		}
		float alongStart = vector.Dot(travelStart, tangent);
		float alongEnd = vector.Dot(travelEnd, tangent);
		minimum -= Math.Max(alongStart, alongEnd) + apron;
		maximum -= Math.Min(alongStart, alongEnd) - apron;
		first = Math.Clamp(minimum / length, 0, 1);
		last = Math.Clamp(maximum / length, 0, 1);
	}

	protected static void Clip(notnull array<vector> input, vector origin, vector normal,
		float boundary, bool keepAbove, notnull array<vector> output)
	{
		output.Clear();
		if (input.IsEmpty())
			return;
		vector previous = input[input.Count() - 1];
		float previousDistance = vector.Dot(previous - origin, normal) - boundary;
		if (!keepAbove)
			previousDistance = -previousDistance;
		foreach (vector current : input)
		{
			float distance = vector.Dot(current - origin, normal) - boundary;
			if (!keepAbove)
				distance = -distance;
			if ((distance >= 0) != (previousDistance >= 0))
				output.Insert(vector.Lerp(previous, current, previousDistance / (previousDistance - distance)));
			if (distance >= 0)
				output.Insert(current);
			previous = current;
			previousDistance = distance;
		}
	}
}
