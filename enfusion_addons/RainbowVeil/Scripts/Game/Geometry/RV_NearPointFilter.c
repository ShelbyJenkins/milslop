// Accepted XZ points bucketed in cells one minimum distance wide, so a nearby
// point can only sit in the nine cells around a candidate and a check reads
// those rather than every accepted point.
class RV_NearPointFilter
{
	protected float m_fCellSize;
	protected float m_fDistanceSq;
	protected ref map<int, ref map<int, ref array<vector>>> m_mColumns = new map<int, ref map<int, ref array<vector>>>();

	void RV_NearPointFilter(float distance)
	{
		m_fCellSize = Math.Max(distance, 0.001);
		m_fDistanceSq = distance * distance;
	}

	// True when an accepted point lies within the distance, as a scan of every
	// accepted point would find.
	bool HasNear(vector position)
	{
		int column = Math.Floor(position[0] / m_fCellSize);
		int row = Math.Floor(position[2] / m_fCellSize);
		for (int columnOffset = -1; columnOffset <= 1; columnOffset++)
		{
			map<int, ref array<vector>> rows = m_mColumns.Get(column + columnOffset);
			if (!rows)
				continue;

			for (int rowOffset = -1; rowOffset <= 1; rowOffset++)
			{
				array<vector> cell = rows.Get(row + rowOffset);
				if (!cell)
					continue;

				foreach (vector accepted : cell)
				{
					if (vector.DistanceSqXZ(position, accepted) <= m_fDistanceSq)
						return true;
				}
			}
		}
		return false;
	}

	void Insert(vector position)
	{
		int column = Math.Floor(position[0] / m_fCellSize);
		int row = Math.Floor(position[2] / m_fCellSize);
		map<int, ref array<vector>> rows = m_mColumns.Get(column);
		if (!rows)
		{
			rows = new map<int, ref array<vector>>();
			m_mColumns.Set(column, rows);
		}
		array<vector> cell = rows.Get(row);
		if (!cell)
		{
			cell = {};
			rows.Set(row, cell);
		}
		cell.Insert(position);
	}
}
