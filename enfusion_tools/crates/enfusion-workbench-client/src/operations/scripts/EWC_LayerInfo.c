class EWC_LayerInfoRequest : JsonApiStruct
{
	int subScene = -1;
	int layerId = -1;

	void EWC_LayerInfoRequest()
	{
		RegV("subScene");
		RegV("layerId");
	}
}

class EWC_LayerInfoResponse : EWC_LayerAddressResponse
{
	string path;
	bool visible;
	bool locked;
	bool lockedHierarchy;
	bool active;
	int entityCount;

	void EWC_LayerInfoResponse()
	{
		RegV("path");
		RegV("visible");
		RegV("locked");
		RegV("lockedHierarchy");
		RegV("active");
		RegV("entityCount");
	}
}

class EWC_LayerInfo : EWC_LayerRead
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_LayerInfoRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_LayerInfoRequest req = EWC_LayerInfoRequest.Cast(request);
		EWC_LayerInfoResponse resp = new EWC_LayerInfoResponse();
		WorldEditorAPI api = ReadApi(resp);
		if (!api)
			return resp;
		int current = api.GetCurrentSubScene();
		resp.subScene = req.subScene;
		if (resp.subScene == -1)
			resp.subScene = current;
		resp.layerId = req.layerId;
		resp.path = ResolvePath(api, resp.subScene, resp.layerId, resp);
		if (resp.path.IsEmpty())
			return resp;
		map<string, int> counts = new map<string, int>();
		if (!CountEntities(api, counts, resp))
			return resp;
		resp.entityCount = counts.Get(LayerKey(resp.subScene, resp.layerId));
		resp.visible = api.IsEntityLayerVisible(resp.subScene, resp.layerId);
		resp.locked = api.IsEntityLayerLocked(resp.subScene, resp.layerId);
		resp.lockedHierarchy = api.IsEntityLayerLockedHierarchy(resp.subScene, resp.layerId);
		resp.active = resp.subScene == current && resp.layerId == api.GetCurrentEntityLayerId();
		resp.status = "ok";
		return resp;
	}

	static string ResolvePath(WorldEditorAPI api, int scene, int layer, EWC_WorldEditResponse response)
	{
		if (scene < 0 || scene >= api.GetNumSubScenes() || layer < 0)
		{
			response.Refuse("invalid-request", string.Format("Invalid layer %1 or sub-scene %2 for the open World", layer, scene));
			return "";
		}
		string path = api.GetSubsceneLayerPath(scene, layer);
		if (path.IsEmpty())
			response.Refuse("layer-not-found", string.Format("No layer %1 in sub-scene %2", layer, scene));
		return path;
	}
}
