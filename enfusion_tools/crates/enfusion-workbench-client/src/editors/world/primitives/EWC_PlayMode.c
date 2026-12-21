class EWC_PlayModeRequest : JsonApiStruct
{
	string action;
	bool fullScreen;
	int expectedRuntimeGeneration;
	string expectedWorldPath;
	int expectedResourceSlots;
	// The Resource Manager's selected document exposes a container.
	bool expectedResourceDocument;

	void EWC_PlayModeRequest()
	{
		RegV("action");
		RegV("fullScreen");
		RegV("expectedRuntimeGeneration");
		RegV("expectedWorldPath");
		RegV("expectedResourceSlots");
		RegV("expectedResourceDocument");
	}
}

class EWC_PlayModeResponse : EWC_Response
{
	void Refuse(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

// Both switches take effect after the reply. EWC_WorldBinding reports the result.
class EWC_PlayMode : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_PlayModeRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_PlayModeRequest req = EWC_PlayModeRequest.Cast(request);
		EWC_PlayModeResponse resp = new EWC_PlayModeResponse();
		Game game = GetGame();
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!game || !editor)
		{
			resp.Refuse("world-editor-unavailable", "Play requires an open World Editor");
			return resp;
		}

		if (req.action == "stop")
		{
			if (!game.InPlayMode())
			{
				resp.Refuse("not-playing", "Workbench is not in Play");
				return resp;
			}
			editor.SwitchToEditMode();
			resp.status = "ok";
			return resp;
		}
		if (req.action != "play-saved-session")
		{
			resp.Refuse("unknown-action", "The Play helper starts Play for a saved session or stops Play");
			return resp;
		}

		if (req.expectedRuntimeGeneration == 0 || req.expectedRuntimeGeneration != EWC_Ping.s_RuntimeGeneration)
		{
			resp.Refuse("stale-generation", "Play requires the observed helper generation");
			return resp;
		}
		if (game.InPlayMode())
		{
			resp.Refuse("already-playing", "Workbench is already in Play");
			return resp;
		}

		WorldEditorAPI api = editor.GetApi();
		if (api && (api.IsDoingEditAction() || api.UndoOrRedoIsRestoring()))
		{
			resp.Refuse("editor-busy", "World Editor is restoring or running an edit action");
			return resp;
		}
		string path;
		if (api)
			api.GetWorldPath(path);
		if (path.IsEmpty() || path != req.expectedWorldPath
			|| !api.GetWorld() || !api.IsEditMode() || api.IsPrefabEditMode())
		{
			resp.Refuse("world-binding-changed", "The verified World editor state changed before Play");
			return resp;
		}

		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager || req.expectedResourceSlots < 0 || req.expectedResourceSlots > 1
			|| manager.GetNumContainers() != req.expectedResourceSlots
			|| (req.expectedResourceSlots == 1 && (manager.GetContainer(0) != null) != req.expectedResourceDocument))
		{
			resp.Refuse("resource-manager-changed", "The verified Resource Manager state changed before Play");
			return resp;
		}

		editor.SwitchToGameMode(false, req.fullScreen);
		resp.status = "ok";
		return resp;
	}
}
