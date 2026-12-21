class EWC_TerrainBoundsResponse : EWC_WorldEditResponse
{
	ref array<float> min;
	ref array<float> max;
	ref array<int> resolution;
	float cellSize;

	void EWC_TerrainBoundsResponse()
	{
		RegV("min");
		RegV("max");
		RegV("resolution");
		RegV("cellSize");
	}
}

class EWC_TerrainRead : EWC_WorldRead
{
	protected WorldEditorAPI ReadTerrain(EWC_WorldEditResponse resp, out vector min, out vector max, out float cellSize)
	{
		WorldEditorAPI api = ReadApi(resp);
		if (!api)
			return null;
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor.GetTerrainBounds(min, max))
		{
			resp.Refuse("terrain-unavailable", "World Editor has no terrain bounds");
			return null;
		}
		cellSize = api.GetTerrainUnitScale();
		if (cellSize <= 0)
		{
			resp.Refuse("terrain-unavailable", "World Editor reported no heightmap cell size");
			return null;
		}
		return api;
	}
}

class EWC_TerrainBounds : EWC_TerrainRead
{
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_TerrainBoundsResponse resp = new EWC_TerrainBoundsResponse();
		vector min, max;
		WorldEditorAPI api = ReadTerrain(resp, min, max, resp.cellSize);
		if (!api)
			return resp;
		int width = api.GetTerrainResolutionX();
		int depth = api.GetTerrainResolutionY();
		if (width < 1 || depth < 1)
		{
			resp.Refuse("terrain-unavailable", "World Editor reported no heightmap resolution");
			return resp;
		}
		resp.min = {min[0], min[1], min[2]};
		resp.max = {max[0], max[1], max[2]};
		resp.resolution = {width, depth};
		resp.status = "ok";
		return resp;
	}
}
