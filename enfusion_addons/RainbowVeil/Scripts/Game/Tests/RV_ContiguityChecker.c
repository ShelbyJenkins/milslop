// Offline raster check for authored play-zone connectivity. This intentionally
// has no entity or world dependencies and is never part of the runtime tick.

class RV_ContiguousRegionReport
{
	int CellCount;
	float ApproximateArea;
	vector DeepestInteriorPoint;
	float DeepestInteriorDepth;
	bool IsBelowMinimumDepth;
}

class RV_ContiguityReport
{
	bool Succeeded;
	string Error;
	float CellSize;
	int GridWidth;
	int GridHeight;
	ref array<ref RV_ContiguousRegionReport> Regions = {};

	int GetComponentCount()
	{
		return Regions.Count();
	}
}

class RV_ContiguityChecker
{
	protected static const int RV_MAX_RASTER_CELLS = 1000000;

	static RV_ContiguityReport Check(
		RV_ZoneShape shape,
		float cellSize = 2.0,
		float minimumInteriorDepth = 0)
	{
		RV_ContiguityReport report = new RV_ContiguityReport();
		// Keep an owned local alive for the full raster pass. The shape parameter
		// is a borrowed reference; assigning a block-local snapshot to it would
		// release that snapshot before the first geometry call.
		RV_ZoneShape retainedSnapshot;
		report.CellSize = cellSize;

		if (!shape)
		{
			report.Error = "Shape is missing";
			return report;
		}

		shape.BeginQuery();
		if (!shape.IsSnapshotReadOnly())
		{
			RV_ZoneShape source = shape;
			retainedSnapshot = source.CreateSnapshot();
			if (!retainedSnapshot)
			{
				report.Error = "Shape cannot provide a snapshot";
				return report;
			}
			if (retainedSnapshot == source)
			{
				report.Error = "Shape snapshot aliases its mutable source";
				return report;
			}
			if (!retainedSnapshot.IsSnapshotReadOnly())
			{
				report.Error = "Shape snapshot is not read-only";
				return report;
			}

			shape = retainedSnapshot;
		}
		if (!shape.IsValid())
		{
			report.Error = "Shape is invalid";
			return report;
		}
		if (cellSize <= 0)
		{
			report.Error = "Cell size must be positive";
			return report;
		}

		float radius = shape.GetBoundingRadius();
		if (radius <= 0)
		{
			report.Error = "Shape has no positive bounding radius";
			return report;
		}

		int gridSize = Math.Ceil((radius * 2) / cellSize);
		gridSize = Math.Max(gridSize, 1);
		if (gridSize > 1000)
		{
			report.Error = string.Format(
				"Raster side requires %1 cells; maximum side is 1000",
				gridSize
			);
			return report;
		}

		int totalCells = gridSize * gridSize;
		if (totalCells > RV_MAX_RASTER_CELLS)
		{
			report.Error = string.Format(
				"Raster requires %1 cells; limit is %2",
				totalCells,
				RV_MAX_RASTER_CELLS
			);
			return report;
		}

		report.GridWidth = gridSize;
		report.GridHeight = gridSize;

		vector centre = shape.GetCentre();
		float minimumX = centre[0] - (gridSize * cellSize * 0.5);
		float minimumZ = centre[2] - (gridSize * cellSize * 0.5);
		array<bool> inside = {};
		array<bool> visited = {};
		inside.Resize(totalCells);
		visited.Resize(totalCells);

		for (int z = 0; z < gridSize; z++)
		{
			for (int x = 0; x < gridSize; x++)
			{
				int index = (z * gridSize) + x;
				vector sample;
				if (!shape.TryGetContiguitySample(
					minimumX + ((x + 0.5) * cellSize),
					minimumZ + ((z + 0.5) * cellSize),
					sample
				))
				{
					continue;
				}

				inside[index] = shape.SignedDistance(sample) <= 0;
			}
		}

		for (int startIndex = 0; startIndex < totalCells; startIndex++)
		{
			if (!inside[startIndex] || visited[startIndex])
				continue;

			RV_ContiguousRegionReport region = FloodRegion(
				shape,
				startIndex,
				gridSize,
				minimumX,
				minimumZ,
				cellSize,
				minimumInteriorDepth,
				inside,
				visited
			);
			report.Regions.Insert(region);
		}

		if (report.Regions.IsEmpty())
		{
			report.Error = string.Format(
				"No playable interior was rasterized at cell size %1",
				cellSize
			);
			return report;
		}

		report.Succeeded = true;
		return report;
	}

	protected static RV_ContiguousRegionReport FloodRegion(
		RV_ZoneShape shape,
		int startIndex,
		int gridSize,
		float minimumX,
		float minimumZ,
		float cellSize,
		float minimumInteriorDepth,
		notnull array<bool> inside,
		notnull array<bool> visited)
	{
		RV_ContiguousRegionReport region = new RV_ContiguousRegionReport();
		array<int> queue = {};
		queue.Insert(startIndex);
		visited[startIndex] = true;
		int queueHead;

		while (queueHead < queue.Count())
		{
			int index = queue[queueHead];
			queueHead++;
			int x = index % gridSize;
			int z = index / gridSize;
			vector sample;
			if (!shape.TryGetContiguitySample(
				minimumX + ((x + 0.5) * cellSize),
				minimumZ + ((z + 0.5) * cellSize),
				sample
			))
			{
				continue;
			}
			float interiorDepth = Math.Max(-shape.SignedDistance(sample), 0);

			region.CellCount++;
			if (region.CellCount == 1 || interiorDepth > region.DeepestInteriorDepth)
			{
				region.DeepestInteriorDepth = interiorDepth;
				region.DeepestInteriorPoint = sample;
			}

			TryEnqueue(x - 1, z, gridSize, inside, visited, queue);
			TryEnqueue(x + 1, z, gridSize, inside, visited, queue);
			TryEnqueue(x, z - 1, gridSize, inside, visited, queue);
			TryEnqueue(x, z + 1, gridSize, inside, visited, queue);
		}

		region.ApproximateArea = region.CellCount * cellSize * cellSize;
		region.IsBelowMinimumDepth = minimumInteriorDepth > 0
			&& region.DeepestInteriorDepth < minimumInteriorDepth;
		return region;
	}

	protected static void TryEnqueue(
		int x,
		int z,
		int gridSize,
		notnull array<bool> inside,
		notnull array<bool> visited,
		notnull array<int> queue)
	{
		if (x < 0 || z < 0 || x >= gridSize || z >= gridSize)
			return;

		int index = (z * gridSize) + x;
		if (!inside[index] || visited[index])
			return;

		visited[index] = true;
		queue.Insert(index);
	}
}
