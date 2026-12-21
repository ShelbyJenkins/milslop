class EWC_WorldFileLayersRequest : JsonApiStruct
{
	ResourceName resourceName;

	void EWC_WorldFileLayersRequest()
	{
		RegV("resourceName");
	}
}

class EWC_WorldFileLayersResponse : EWC_WorldEditResponse
{
	string worldPath;
	string absolutePath;
	ref array<string> layers = {};

	void EWC_WorldFileLayersResponse()
	{
		RegV("worldPath");
		RegV("absolutePath");
		RegV("layers");
	}
}

// Only the last sub-scene belongs to the open file. Its parents keep their own layers.
class EWC_WorldFileLayers : EWC_WorldRead
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WorldFileLayersRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WorldFileLayersRequest req = EWC_WorldFileLayersRequest.Cast(request);
		EWC_WorldFileLayersResponse response = new EWC_WorldFileLayersResponse();
		WorldEditorAPI api = ReadApiOutsidePlay(response);
		if (!api)
			return response;
		BaseWorld world = api.GetWorld();
		int scene = world.GetNumSubScenes() - 1;
		if (scene < 0 || api.IsPrefabEditMode())
		{
			response.Refuse("no-world", "World Editor has no open World document");
			return response;
		}
		response.worldPath = world.GetSubSceneName(scene);
		if (!response.worldPath.IsEmpty())
			Workbench.GetAbsolutePath(response.worldPath, response.absolutePath, true);
		if (!req.resourceName.IsEmpty())
		{
			ResourceManager manager = Workbench.GetModule(ResourceManager);
			string requestedPath;
			MetaFile meta;
			if (manager && Workbench.GetAbsolutePath(req.resourceName.GetPath(), requestedPath, true)
				&& requestedPath == response.absolutePath)
				meta = manager.GetMetaFile(requestedPath);
			ResourceName actual;
			if (meta)
				actual = meta.GetResourceID();
			if (actual != req.resourceName)
			{
				response.Refuse("world-binding-changed", "World Editor does not hold " + req.resourceName + " at " + response.worldPath);
				return response;
			}
		}
		array<string> paths = {};
		api.GetSubsceneFolders(scene, paths);
		foreach (string path : paths)
		{
			int layer = api.GetSubsceneLayerId(scene, path);
			if (layer >= 0 && api.GetSubsceneLayerPath(scene, layer) == path)
				response.layers.Insert(path);
		}
		response.status = "ok";
		return response;
	}
}
