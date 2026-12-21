class EWC_ListedLayer : JsonApiStruct
{
	int subScene;
	int layerId;
	string path;
	int entityCount;

	void EWC_ListedLayer()
	{
		RegV("subScene");
		RegV("layerId");
		RegV("path");
		RegV("entityCount");
	}
}

class EWC_LayerListResponse : EWC_WorldEditResponse
{
	ref array<ref EWC_ListedLayer> layers = {};

	void EWC_LayerListResponse()
	{
		RegV("layers");
	}
}

class EWC_LayerList : EWC_LayerRead
{
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_LayerListResponse resp = new EWC_LayerListResponse();
		WorldEditorAPI api = ReadApi(resp);
		if (!api)
			return resp;
		map<string, int> counts = new map<string, int>();
		if (!CountEntities(api, counts, resp))
			return resp;
		for (int scene = 0; scene < api.GetNumSubScenes(); scene++)
		{
			array<string> paths = {};
			api.GetSubsceneFolders(scene, paths);
			foreach (string path : paths)
			{
				int id = api.GetSubsceneLayerId(scene, path);
				// Folder paths can resolve to the default layer's id.
				if (id < 0 || api.GetSubsceneLayerPath(scene, id) != path)
					continue;
				EWC_ListedLayer row = new EWC_ListedLayer();
				row.subScene = scene;
				row.layerId = id;
				row.path = path;
				counts.Take(LayerKey(scene, id), row.entityCount);
				resp.layers.Insert(row);
			}
		}
		if (!counts.IsEmpty())
			resp.Refuse("layer-unavailable", "An entity's layer is missing from the layer inventory");
		else
			resp.status = "ok";
		return resp;
	}
}
