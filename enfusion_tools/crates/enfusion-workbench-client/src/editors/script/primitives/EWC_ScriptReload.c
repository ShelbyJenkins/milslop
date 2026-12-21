class EWC_ScriptReloadRequest : JsonApiStruct
{
	string action;
	int expectedRuntimeGeneration;
	string expectedWorldPath;
	// The World Editor shows its untouched unnamed world.
	bool expectedUnnamedWorld;
	// The World Editor is in prefab edit mode.
	bool expectedPrefabEdit;
	int expectedResourceSlots;
	// The Resource Manager's selected document exposes a container.
	bool expectedResourceDocument;

	void EWC_ScriptReloadRequest()
	{
		RegV("action");
		RegV("expectedRuntimeGeneration");
		RegV("expectedWorldPath");
		RegV("expectedUnnamedWorld");
		RegV("expectedPrefabEdit");
		RegV("expectedResourceSlots");
		RegV("expectedResourceDocument");
	}
}

class EWC_ScriptReloadResponse : EWC_Response
{
	int runtimeGeneration;

	void EWC_ScriptReloadResponse()
	{
		RegV("runtimeGeneration");
	}

	void Refuse(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

class EWC_ScriptReload : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ScriptReloadRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ScriptReloadRequest req = EWC_ScriptReloadRequest.Cast(request);
		EWC_ScriptReloadResponse resp = new EWC_ScriptReloadResponse();
		if (req.action != "verify-saved-session")
		{
			resp.Refuse("unknown-action", "The reload helper verifies the saved session");
			return resp;
		}

		resp.runtimeGeneration = EWC_Ping.s_RuntimeGeneration;
		if (req.expectedRuntimeGeneration == 0 || req.expectedRuntimeGeneration != resp.runtimeGeneration)
		{
			resp.Refuse("stale-generation", "Script reload requires the observed helper generation");
			return resp;
		}

		Game game = GetGame();
		if (!game || game.InPlayMode())
		{
			resp.Refuse("not-in-edit-session", "Script reload requires Workbench outside Play");
			return resp;
		}

		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor)
			api = editor.GetApi();
		if (api && (api.IsDoingEditAction() || api.UndoOrRedoIsRestoring()))
		{
			resp.Refuse("editor-busy", "World Editor is restoring or running an edit action");
			return resp;
		}

		string path;
		if (api)
			api.GetWorldPath(path);
		// Prefab edit mode has a world and no path, as the unnamed world has.
		bool prefabEdit = api && api.IsPrefabEditMode();
		if (path != req.expectedWorldPath
			|| prefabEdit != req.expectedPrefabEdit
			|| (api && !prefabEdit && path.IsEmpty() && api.GetWorld() != null) != req.expectedUnnamedWorld
			|| (!path.IsEmpty() && (!api || !api.GetWorld() || !api.IsEditMode())))
		{
			resp.Refuse("world-binding-changed", "The verified World editor state changed before reload");
			return resp;
		}

		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager || req.expectedResourceSlots < 0 || req.expectedResourceSlots > 1
			|| manager.GetNumContainers() != req.expectedResourceSlots
			|| (req.expectedResourceSlots == 1 && (manager.GetContainer(0) != null) != req.expectedResourceDocument))
		{
			resp.Refuse("resource-manager-changed", "The verified Resource Manager state changed before reload");
			return resp;
		}

		resp.status = "ok";
		return resp;
	}
}
