class EWC_TerrainSampleRequest : EWC_TerrainPoint
{
	float halfExtent;
	int step;

	void EWC_TerrainSampleRequest()
	{
		RegV("halfExtent");
		RegV("step");
	}
}

class EWC_TerrainSampleResponse : EWC_WorldEditResponse
{
	ref array<float> origin;
	float spacing;
	int columns;
	int rows;
	ref array<float> heights = {};

	void EWC_TerrainSampleResponse()
	{
		RegV("origin");
		RegV("spacing");
		RegV("columns");
		RegV("rows");
		RegV("heights");
	}
}

class EWC_TerrainSample : EWC_TerrainRead
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_TerrainSampleRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_TerrainSampleRequest req = EWC_TerrainSampleRequest.Cast(request);
		EWC_TerrainSampleResponse resp = new EWC_TerrainSampleResponse();
		vector min, max;
		float cellSize;
		WorldEditorAPI api = ReadTerrain(resp, min, max, cellSize);
		if (!api)
			return resp;
		float spacing = cellSize * req.step;
		float left = req.x - req.halfExtent;
		float right = req.x + req.halfExtent;
		float nearZ = req.z - req.halfExtent;
		float farZ = req.z + req.halfExtent;
		if (left < min[0] || right > max[0] || nearZ < min[2] || farZ > max[2])
		{
			resp.Refuse("invalid-request", string.Format("Sample square must lie within X [%1, %2] and Z [%3, %4] m", min[0], max[0], min[2], max[2]));
			return resp;
		}
		int firstX = Math.Ceil((left - min[0]) / spacing);
		int firstZ = Math.Ceil((nearZ - min[2]) / spacing);
		resp.columns = Math.Floor((right - min[0]) / spacing) - firstX + 1;
		resp.rows = Math.Floor((farZ - min[2]) / spacing) - firstZ + 1;
		if (resp.columns < 1 || resp.rows < 1 || resp.columns > 4096 / resp.rows)
		{
			resp.Refuse("invalid-request", "The square must hold 1 to 4096 samples");
			return resp;
		}
		float originX = min[0] + firstX * spacing;
		float originZ = min[2] + firstZ * spacing;
		resp.origin = {originX, originZ};
		resp.spacing = spacing;
		for (int z = 0; z < resp.rows; z++)
		{
			for (int x = 0; x < resp.columns; x++)
			{
				float sampleX = originX + x * spacing;
				float sampleZ = originZ + z * spacing;
				float surface;
				if (!api.TryGetTerrainSurfaceY(sampleX, sampleZ, surface))
				{
					resp.Refuse("terrain-unavailable", string.Format("No terrain surface at X %1, Z %2", sampleX, sampleZ));
					return resp;
				}
				resp.heights.Insert(surface);
			}
		}
		resp.status = "ok";
		return resp;
	}
}
