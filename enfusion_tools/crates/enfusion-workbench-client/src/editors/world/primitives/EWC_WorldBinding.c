/**
 * EWC_WorldBinding.c - Cheap current-binding query handler
 *
 * The lifecycle primitives (save-as-required detection, pre/post Save
 * As binding checks, quit preflight) need a dedicated, cheap read.
 *
 * Every field is best-effort and observational: this handler never errors
 * merely because a module is absent - absence is itself the answer.
 * Called via NET API TCP protocol: APIFunc = "EWC_WorldBinding"
 */

class EWC_WorldBindingRequest : JsonApiStruct
{
	void EWC_WorldBindingRequest()
	{
		// No request parameters
	}
}

class EWC_WorldBindingResponse : JsonApiStruct
{
	string status;
	string editorWorldPath;
	string gameWorldFile;
	bool isPrefabEditMode;
	bool hasWorldEditor;
	bool hasApi;
	bool hasWorld;
	bool hasGame;
	bool inPlayMode;
	int worldEntities;
	int editorEntities;

	void EWC_WorldBindingResponse()
	{
		RegV("status");
		RegV("editorWorldPath");
		RegV("gameWorldFile");
		RegV("isPrefabEditMode");
		RegV("hasWorldEditor");
		RegV("hasApi");
		RegV("hasWorld");
		RegV("hasGame");
		RegV("inPlayMode");
		RegV("worldEntities");
		RegV("editorEntities");
	}
}

class EWC_WorldBinding : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WorldBindingRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WorldBindingResponse resp = new EWC_WorldBindingResponse();
		resp.status = "ok";

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		resp.hasWorldEditor = worldEditor != null;
		if (worldEditor)
		{
			resp.isPrefabEditMode = worldEditor.IsPrefabEditMode();
			WorldEditorAPI api = worldEditor.GetApi();
			resp.hasApi = api != null;
			if (api)
			{
				BaseWorld world = api.GetWorld();
				resp.hasWorld = world != null;
				api.GetWorldPath(resp.editorWorldPath);
				resp.editorEntities = api.GetEditorEntityCount();
				if (world)
				{
					int subScenes = world.GetNumSubScenes();
					for (int i = 0; i < subScenes; i++)
						resp.worldEntities += world.GetNumEntities(i);
				}
			}
		}

		Game game = GetGame();
		resp.hasGame = game != null;
		if (game)
		{
			resp.gameWorldFile = game.GetWorldFile();
			resp.inPlayMode = game.InPlayMode();
		}

		return resp;
	}
}
