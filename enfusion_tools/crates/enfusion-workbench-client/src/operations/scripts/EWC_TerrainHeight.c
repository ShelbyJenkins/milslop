class EWC_TerrainPoint : JsonApiStruct
{
	float x;
	float z;

	void EWC_TerrainPoint()
	{
		RegV("x");
		RegV("z");
	}
}

class EWC_TerrainHeightResponse : EWC_WorldEditResponse
{
	float height;

	void EWC_TerrainHeightResponse()
	{
		RegV("height");
	}
}

class EWC_TerrainHeight : EWC_WorldRead
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_TerrainPoint();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_TerrainPoint req = EWC_TerrainPoint.Cast(request);
		EWC_TerrainHeightResponse resp = new EWC_TerrainHeightResponse();
		WorldEditorAPI api = ReadApi(resp);
		if (!api)
			return resp;
		if (!api.TryGetTerrainSurfaceY(req.x, req.z, resp.height))
			resp.Refuse("terrain-unavailable", "No terrain surface at the requested coordinates");
		else
			resp.status = "ok";
		return resp;
	}
}
