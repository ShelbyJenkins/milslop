class EWC_WorldLayersRequest : JsonApiStruct
{
}

class EWC_WorldLayersResponse : EWC_Response
{
	string worldPath;
	ref array<string> layers = {};

	void EWC_WorldLayersResponse()
	{
		RegV("worldPath");
		RegV("layers");
	}
}

// The layer and folder paths the World Editor holds for the open World.
class EWC_WorldLayers : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WorldLayersRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WorldLayersResponse resp = new EWC_WorldLayersResponse();
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor)
			api = editor.GetApi();
		if (!api || !api.GetWorld() || api.IsPrefabEditMode())
		{
			resp.status = "error";
			resp.code = "no-world";
			resp.message = "World Editor has no open World";
			return resp;
		}

		api.GetWorldPath(resp.worldPath);
		api.GetSubsceneFolders(0, resp.layers);
		resp.status = "ok";
		return resp;
	}
}
