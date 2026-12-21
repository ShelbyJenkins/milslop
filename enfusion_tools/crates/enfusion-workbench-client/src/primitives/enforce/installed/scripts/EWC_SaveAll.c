class EWC_SaveAllRequest : JsonApiStruct
{
	int expectedRuntimeGeneration;
	bool verifyWorldBinding;
	bool expectedHasWorldEditor;
	bool expectedHasApi;
	bool expectedHasWorld;
	string expectedWorldPath;

	void EWC_SaveAllRequest()
	{
		RegV("expectedRuntimeGeneration");
		RegV("verifyWorldBinding");
		RegV("expectedHasWorldEditor");
		RegV("expectedHasApi");
		RegV("expectedHasWorld");
		RegV("expectedWorldPath");
	}
}

class EWC_SaveAllResponse : EWC_Response
{
	bool dispatchAttempted;
	bool saveAllAccepted;
	bool worldSaveAccepted;

	void EWC_SaveAllResponse()
	{
		RegV("dispatchAttempted");
		RegV("saveAllAccepted");
		RegV("worldSaveAccepted");
	}

	void Fail(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

class EWC_SaveAllWorld
{
	WorldEditor editor;
	WorldEditorAPI api;
	bool hasWorld;
	string path;

	void EWC_SaveAllWorld()
	{
		editor = Workbench.GetModule(WorldEditor);
		if (!editor)
			return;
		api = editor.GetApi();
		if (api)
		{
			hasWorld = api.GetWorld() != null;
			api.GetWorldPath(path);
		}
	}

	bool Matches(EWC_SaveAllRequest req)
	{
		return (editor != null) == req.expectedHasWorldEditor
			&& (api != null) == req.expectedHasApi
			&& hasWorld == req.expectedHasWorld
			&& path == req.expectedWorldPath;
	}

	bool IsBusy()
	{
		return api && (api.UndoOrRedoIsRestoring() || api.IsDoingEditAction());
	}
}

class EWC_SaveAll : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_SaveAllRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_SaveAllRequest req = EWC_SaveAllRequest.Cast(request);
		EWC_SaveAllResponse resp = new EWC_SaveAllResponse();
		if (req.expectedRuntimeGeneration == 0 || req.expectedRuntimeGeneration != EWC_Ping.s_RuntimeGeneration)
		{
			resp.Fail("stale-generation", "Save All requires the current helper generation");
			return resp;
		}

		if (!req.verifyWorldBinding)
		{
			resp.Fail("world-binding-required", "Save All requires the host's exact World Editor binding");
			return resp;
		}

		Game game = GetGame();
		if (!game || game.InPlayMode())
		{
			resp.Fail("not-edit-mode", "Save All requires Workbench edit mode");
			return resp;
		}

		EWC_SaveAllWorld before = new EWC_SaveAllWorld();
		if (!before.Matches(req) || (before.editor && !before.api))
		{
			resp.Fail("world-binding-changed", "The active World Editor binding could not be confirmed");
			return resp;
		}
		if (before.editor && before.editor.IsPrefabEditMode())
		{
			resp.Fail("prefab-edit-mode", "Save All requires a separate prefab save verdict");
			return resp;
		}
		if (before.IsBusy())
		{
			resp.Fail("editor-busy", "The World Editor is editing or restoring an action");
			return resp;
		}
		if ((before.hasWorld && before.path.IsEmpty()) || (!before.hasWorld && !before.path.IsEmpty()))
		{
			resp.Fail("world-destination", "The active world requires a verified named destination");
			return resp;
		}

		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager)
		{
			resp.Fail("module-unavailable", "The Resource Manager is unavailable");
			return resp;
		}
		array<string> menu = {"File", "Save All"};
		resp.dispatchAttempted = true;
		resp.saveAllAccepted = manager.ExecuteAction(menu, true);
		if (!resp.saveAllAccepted)
		{
			resp.Fail("save-all-rejected", "The Resource Manager rejected File > Save All");
			return resp;
		}

		EWC_SaveAllWorld after = new EWC_SaveAllWorld();
		game = GetGame();
		if (!after.Matches(req) || before.editor != after.editor || before.api != after.api
			|| !game || game.InPlayMode() || after.IsBusy()
			|| (after.editor && after.editor.IsPrefabEditMode()))
		{
			resp.Fail("world-binding-changed-after-dispatch", "The World Editor changed during Save All");
			return resp;
		}
		if (after.hasWorld)
		{
			resp.worldSaveAccepted = after.editor.Save();
			if (!resp.worldSaveAccepted)
			{
				resp.Fail("world-save-rejected", "The World Editor rejected the named world save");
				return resp;
			}
		}
		resp.status = "ok";
		return resp;
	}
}
