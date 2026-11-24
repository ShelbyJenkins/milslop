// Shortest distance from a source to every point of a closed loop's interior
// without crossing the loop: how far down a winding zone a point lies.
// Fast marching on a grid fitted to the loop. The cell grows with the zone so a
// solve stays bounded; walls closer together than a cell can leak.
class RV_ZoneWalkingDistance
{
	protected static const int MAXIMUM_GRID_CELLS = 262144;
	// An interior cell costs about 10 us of script per solve.
	protected static const int TARGET_INTERIOR_CELLS = 8192;

	protected float m_fCellSize;
	protected float m_fMinimumX;
	protected float m_fMinimumZ;
	protected int m_iColumns;
	protected int m_iRows;
	protected ref array<bool> m_aInside = {};
	protected ref array<bool> m_aKnown = {};
	protected ref array<float> m_aDistances = {};
	// Lazy min-heap of trial cells; a cell may appear more than once.
	protected ref array<int> m_aHeapCells = {};
	protected ref array<float> m_aHeapKeys = {};

	float GetCellSize() { return m_fCellSize; }

	// A cell is inside when its centre is. One empty cell pads every side, so
	// an inside cell's four neighbours are always in the grid.
	bool Configure(notnull array<vector> loop, float requestedCellSize = 0)
	{
		int pointCount = loop.Count();
		if (pointCount < 3)
			return false;

		vector firstPoint = loop[0];
		float minimumX = firstPoint[0];
		float maximumX = minimumX;
		float minimumZ = firstPoint[2];
		float maximumZ = minimumZ;
		float doubledArea;
		for (int boundsIndex = 0; boundsIndex < pointCount; boundsIndex++)
		{
			int nextBoundsIndex = (boundsIndex + 1) % pointCount;
			vector point = loop[boundsIndex];
			vector nextPoint = loop[nextBoundsIndex];
			minimumX = Math.Min(minimumX, point[0]);
			maximumX = Math.Max(maximumX, point[0]);
			minimumZ = Math.Min(minimumZ, point[2]);
			maximumZ = Math.Max(maximumZ, point[2]);
			doubledArea += (point[0] * nextPoint[2]) - (nextPoint[0] * point[2]);
		}
		float width = maximumX - minimumX;
		float depth = maximumZ - minimumZ;
		float area = Math.AbsFloat(doubledArea) * 0.5;
		if (width <= 0 || depth <= 0 || area <= 0)
			return false;

		float interiorCellSize = Math.Sqrt(area / TARGET_INTERIOR_CELLS);
		if (requestedCellSize > 0)
			interiorCellSize = Math.Min(interiorCellSize, requestedCellSize);
		m_fCellSize = Math.Max(Math.Sqrt(width * depth / MAXIMUM_GRID_CELLS), interiorCellSize);
		m_iColumns = Math.Ceil(width / m_fCellSize) + 2;
		m_iRows = Math.Ceil(depth / m_fCellSize) + 2;
		m_fMinimumX = minimumX - m_fCellSize;
		m_fMinimumZ = minimumZ - m_fCellSize;
		m_aInside.Clear();
		m_aInside.Resize(m_iColumns * m_iRows);

		int insideCount;
		array<float> crossings = {};
		for (int row = 1; row < m_iRows - 1; row++)
		{
			float rowZ = m_fMinimumZ + ((row + 0.5) * m_fCellSize);
			crossings.Clear();
			for (int edgeIndex = 0; edgeIndex < pointCount; edgeIndex++)
			{
				int nextEdgeIndex = (edgeIndex + 1) % pointCount;
				vector start = loop[edgeIndex];
				vector end = loop[nextEdgeIndex];
				if ((start[2] > rowZ) != (end[2] > rowZ))
					crossings.Insert(start[0] + ((end[0] - start[0]) * (rowZ - start[2]) / (end[2] - start[2])));
			}
			crossings.Sort();
			for (int pair = 0; pair + 1 < crossings.Count(); pair += 2)
			{
				int firstColumn = Math.Max(Math.Ceil(((crossings[pair] - m_fMinimumX) / m_fCellSize) - 0.5), 1);
				int lastColumn = Math.Min(Math.Floor(((crossings[pair + 1] - m_fMinimumX) / m_fCellSize) - 0.5), m_iColumns - 2);
				for (int column = firstColumn; column <= lastColumn; column++)
				{
					m_aInside[(row * m_iColumns) + column] = true;
					insideCount++;
				}
			}
		}

		return insideCount > 0;
	}

	// False when no inside cell lies next to the source.
	bool Solve(vector source)
	{
		int cellCount = m_iColumns * m_iRows;
		m_aKnown.Clear();
		m_aKnown.Resize(cellCount);
		m_aDistances.Clear();
		m_aDistances.Resize(cellCount);
		for (int cellIndex = 0; cellIndex < cellCount; cellIndex++)
			m_aDistances[cellIndex] = float.MAX;
		m_aHeapCells.Clear();
		m_aHeapKeys.Clear();

		int sourceColumn = Math.Floor((source[0] - m_fMinimumX) / m_fCellSize);
		int sourceRow = Math.Floor((source[2] - m_fMinimumZ) / m_fCellSize);
		for (int seedRow = sourceRow - 1; seedRow <= sourceRow + 1; seedRow++)
		{
			for (int seedColumn = sourceColumn - 1; seedColumn <= sourceColumn + 1; seedColumn++)
			{
				if (seedRow < 0 || seedRow >= m_iRows || seedColumn < 0 || seedColumn >= m_iColumns)
					continue;

				int seed = (seedRow * m_iColumns) + seedColumn;
				if (!m_aInside[seed])
					continue;

				m_aDistances[seed] = vector.DistanceXZ(source, GetCellCentre(seed));
				PushHeap(seed, m_aDistances[seed]);
			}
		}
		if (m_aHeapCells.IsEmpty())
			return false;

		while (!m_aHeapCells.IsEmpty())
		{
			int cell = PopHeap();
			if (m_aKnown[cell])
				continue;

			m_aKnown[cell] = true;
			UpdateCell(cell - 1);
			UpdateCell(cell + 1);
			UpdateCell(cell - m_iColumns);
			UpdateCell(cell + m_iColumns);
		}

		return true;
	}

	// Distance at a point on or inside the loop, reached in a straight line from
	// the nearest solved cells; negative when none lies within two cells.
	float Sample(vector position)
	{
		int column = Math.Floor((position[0] - m_fMinimumX) / m_fCellSize);
		int row = Math.Floor((position[2] - m_fMinimumZ) / m_fCellSize);
		float best = -1;
		for (int reach = 1; reach <= 2 && best < 0; reach++)
		{
			for (int sampleRow = row - reach; sampleRow <= row + reach; sampleRow++)
			{
				for (int sampleColumn = column - reach; sampleColumn <= column + reach; sampleColumn++)
				{
					if (sampleRow < 0 || sampleRow >= m_iRows || sampleColumn < 0 || sampleColumn >= m_iColumns)
						continue;

					int cell = (sampleRow * m_iColumns) + sampleColumn;
					if (!m_aKnown[cell])
						continue;

					float distance = m_aDistances[cell] + vector.DistanceXZ(position, GetCellCentre(cell));
					if (best < 0 || distance < best)
						best = distance;
				}
			}
		}

		return best;
	}

	protected vector GetCellCentre(int cell)
	{
		int column = cell % m_iColumns;
		int row = cell / m_iColumns;
		return Vector(m_fMinimumX + ((column + 0.5) * m_fCellSize), 0, m_fMinimumZ + ((row + 0.5) * m_fCellSize));
	}

	// The first-order eikonal update from the known upwind neighbours, exact for
	// a plane front at any heading.
	protected void UpdateCell(int cell)
	{
		if (!m_aInside[cell] || m_aKnown[cell])
			return;

		float alongX = Math.Min(GetKnownDistance(cell - 1), GetKnownDistance(cell + 1));
		float alongZ = Math.Min(GetKnownDistance(cell - m_iColumns), GetKnownDistance(cell + m_iColumns));
		float lower = Math.Min(alongX, alongZ);
		float upper = Math.Max(alongX, alongZ);
		float distance = lower + m_fCellSize;
		float difference = upper - lower;
		if (difference < m_fCellSize)
			distance = (lower + upper + Math.Sqrt((2 * m_fCellSize * m_fCellSize) - (difference * difference))) * 0.5;
		if (distance >= m_aDistances[cell])
			return;

		m_aDistances[cell] = distance;
		PushHeap(cell, distance);
	}

	protected float GetKnownDistance(int cell)
	{
		if (m_aKnown[cell])
			return m_aDistances[cell];

		return float.MAX;
	}

	protected void PushHeap(int cell, float key)
	{
		int index = m_aHeapCells.Insert(cell);
		m_aHeapKeys.Insert(key);
		while (index > 0)
		{
			int parent = (index - 1) / 2;
			if (m_aHeapKeys[parent] <= key)
				break;

			m_aHeapCells[index] = m_aHeapCells[parent];
			m_aHeapKeys[index] = m_aHeapKeys[parent];
			index = parent;
		}
		m_aHeapCells[index] = cell;
		m_aHeapKeys[index] = key;
	}

	protected int PopHeap()
	{
		int top = m_aHeapCells[0];
		int last = m_aHeapCells.Count() - 1;
		int movedCell = m_aHeapCells[last];
		float movedKey = m_aHeapKeys[last];
		m_aHeapCells.Remove(last);
		m_aHeapKeys.Remove(last);
		if (last == 0)
			return top;

		int index;
		while (true)
		{
			int child = (index * 2) + 1;
			if (child >= last)
				break;
			if (child + 1 < last && m_aHeapKeys[child + 1] < m_aHeapKeys[child])
				child++;
			if (m_aHeapKeys[child] >= movedKey)
				break;

			m_aHeapCells[index] = m_aHeapCells[child];
			m_aHeapKeys[index] = m_aHeapKeys[child];
			index = child;
		}
		m_aHeapCells[index] = movedCell;
		m_aHeapKeys[index] = movedKey;
		return top;
	}
}
