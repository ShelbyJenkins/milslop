// Read one explicitly referenced native river. Geometry supplies its path,
// footprint and fall; gameplay speed and flow direction are authored on its
// prefab, which may let the fall vary that speed along the river.
class NS_RiverCurrentSegment
{
	vector Start;
	vector End;
	vector StartDirection;
	vector EndDirection;
	float StartWidth;
	float EndWidth;
	float StartSlopeRatio;
	float EndSlopeRatio;
	float LengthSq;
}

class NS_RiverCurrentField
{
	protected static const float CELL_SIZE = 64;
	protected static const float LEVEL_RISE = 0.01;
	protected ref map<string, ref array<ref NS_RiverCurrentSegment>> m_Cells = new map<string, ref array<ref NS_RiverCurrentSegment>>();
	protected int m_iRivers;
	protected bool m_bReady;
	protected bool m_bLevel;
	protected float m_fMaximumSlopeRatio;

	void Build(RiverEntity river)
	{
		if (river && !river.IsDeleted())
			AddRiver(river);
		m_bReady = true;
	}

	bool IsReady() { return m_bReady; }
	int RiverCount() { return m_iRivers; }
	// Both ends at the same height: no average fall to compare spans with.
	bool IsLevel() { return m_bLevel; }
	float MaximumSlopeRatio() { return m_fMaximumSlopeRatio; }
	protected string CellKey(int x, int z) { return x.ToString() + ":" + z.ToString(); }

	protected vector HorizontalDirection(vector delta)
	{
		delta[1] = 0;
		return delta.Normalized();
	}

	protected void AddRiver(RiverEntity river)
	{
		array<vector> points = {};
		array<float> widths = {};
		if (!river.GetCentralPolyline(points, widths, 0.5) || points.Count() < 2 || points.Count() != widths.Count())
			return;
		int last = points.Count() - 1;
		array<vector> directions = {};
		for (int i = 0; i <= last; i++)
		{
			vector tangent;
			if (i > 0)
				tangent += HorizontalDirection(points[i] - points[i - 1]);
			if (i < last)
				tangent += HorizontalDirection(points[i + 1] - points[i]);
			directions.Insert(tangent.Normalized());
		}
		array<float> along = {};
		along.Insert(0);
		for (int j = 1; j <= last; j++)
		{
			vector gap = points[j] - points[j - 1];
			along.Insert(along[j - 1] + Math.Sqrt(gap[0] * gap[0] + gap[2] * gap[2]));
		}
		// Each point takes the fall of the spans on either side, as a multiple
		// of the river's average fall. Reversing the flow negates both, so the
		// ratio is the same in either direction.
		vector firstPoint = points[0];
		vector lastPoint = points[last];
		float rise = lastPoint[1] - firstPoint[1];
		m_bLevel = Math.AbsFloat(rise) < LEVEL_RISE;
		array<float> slopeRatios = {};
		for (int k = 0; k <= last; k++)
		{
			float ratio = 1;
			if (!m_bLevel)
			{
				int before = Math.Max(k - 1, 0);
				int after = Math.Min(k + 1, last);
				vector low = points[before];
				vector high = points[after];
				float run = Math.Max(along[after] - along[before], 0.01);
				ratio = (high[1] - low[1]) / run * along[last] / rise;
			}
			slopeRatios.Insert(ratio);
			m_fMaximumSlopeRatio = Math.Max(m_fMaximumSlopeRatio, ratio);
		}
		for (int index = 0; index < last; index++)
		{
			vector a = points[index];
			vector b = points[index + 1];
			vector delta = b - a;
			float horizontalLength = Math.Sqrt(delta[0] * delta[0] + delta[2] * delta[2]);
			if (horizontalLength < 0.01)
				continue;
			// Split long straight spans so their bounding boxes do not fill a
			// large rectangular region of the index unnecessarily.
			int pieces = Math.Ceil(horizontalLength / CELL_SIZE);
			for (int piece = 0; piece < pieces; piece++)
			{
				float t0 = piece / (float)pieces;
				float t1 = (piece + 1) / (float)pieces;
				NS_RiverCurrentSegment segment = new NS_RiverCurrentSegment();
				segment.Start = vector.Lerp(a, b, t0);
				segment.End = vector.Lerp(a, b, t1);
				segment.StartDirection = vector.Lerp(directions[index], directions[index + 1], t0).Normalized();
				segment.EndDirection = vector.Lerp(directions[index], directions[index + 1], t1).Normalized();
				segment.StartWidth = Math.Lerp(widths[index], widths[index + 1], t0);
				segment.EndWidth = Math.Lerp(widths[index], widths[index + 1], t1);
				segment.StartSlopeRatio = Math.Lerp(slopeRatios[index], slopeRatios[index + 1], t0);
				segment.EndSlopeRatio = Math.Lerp(slopeRatios[index], slopeRatios[index + 1], t1);
				vector span = segment.End - segment.Start;
				segment.LengthSq = span[0] * span[0] + span[2] * span[2];
				IndexSegment(segment);
			}
		}
		m_iRivers++;
	}

	protected void IndexSegment(NS_RiverCurrentSegment segment)
	{
		float radius = Math.Max(segment.StartWidth, segment.EndWidth) * 0.5 + 1;
		int minX = Math.Floor((Math.Min(segment.Start[0], segment.End[0]) - radius) / CELL_SIZE);
		int maxX = Math.Floor((Math.Max(segment.Start[0], segment.End[0]) + radius) / CELL_SIZE);
		int minZ = Math.Floor((Math.Min(segment.Start[2], segment.End[2]) - radius) / CELL_SIZE);
		int maxZ = Math.Floor((Math.Max(segment.Start[2], segment.End[2]) + radius) / CELL_SIZE);
		for (int x = minX; x <= maxX; x++)
		{
			for (int z = minZ; z <= maxZ; z++)
			{
				string key = CellKey(x, z);
				array<ref NS_RiverCurrentSegment> cell = m_Cells.Get(key);
				if (!cell)
				{
					cell = new array<ref NS_RiverCurrentSegment>();
					m_Cells.Insert(key, cell);
				}
				cell.Insert(segment);
			}
		}
	}

	// The caller must first confirm WST_RIVER. Geometry alone never grants
	// eligibility to an object on a bank, in a pond, or at an ocean river mouth.
	bool GetFlow(vector surface, out vector direction, out float slopeRatio)
	{
		direction = vector.Zero;
		slopeRatio = 1;
		if (!m_bReady)
			return false;
		array<ref NS_RiverCurrentSegment> cell = m_Cells.Get(CellKey(Math.Floor(surface[0] / CELL_SIZE), Math.Floor(surface[2] / CELL_SIZE)));
		if (!cell)
			return false;
		float best = float.MAX;
		foreach (NS_RiverCurrentSegment segment : cell)
		{
			vector span = segment.End - segment.Start;
			vector fromStart = surface - segment.Start;
			float t = Math.Clamp((fromStart[0] * span[0] + fromStart[2] * span[2]) / segment.LengthSq, 0, 1);
			vector closest = vector.Lerp(segment.Start, segment.End, t);
			vector delta = surface - closest;
			float radius = Math.Lerp(segment.StartWidth, segment.EndWidth, t) * 0.5 + 1;
			float horizontalSq = delta[0] * delta[0] + delta[2] * delta[2];
			if (horizontalSq > radius * radius || Math.AbsFloat(delta[1]) > 2)
				continue;
			float score = horizontalSq + 4 * delta[1] * delta[1];
			if (score >= best)
				continue;
			vector candidate = vector.Lerp(segment.StartDirection, segment.EndDirection, t);
			if (candidate.LengthSq() < 0.001)
				continue;
			best = score;
			direction = candidate.Normalized();
			slopeRatio = Math.Lerp(segment.StartSlopeRatio, segment.EndSlopeRatio, t);
		}
		return direction.LengthSq() > 0.5;
	}
}
