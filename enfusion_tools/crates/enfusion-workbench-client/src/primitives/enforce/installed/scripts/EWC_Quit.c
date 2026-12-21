/**
 * EWC_Quit.c - Graceful quit adapter for a ready Workbench.
 *
 * The attached action uses the Resource Manager menu after verified saves.
 */

class EWC_QuitRequest : JsonApiStruct
{
	string action;
	string confirmToken;
	int expectedRuntimeGeneration;
	string expectedWorldPath;
	// The World Editor shows its untouched unnamed world.
	bool expectedUnnamedWorld;
	// The World Editor is in prefab edit mode.
	bool expectedPrefabEdit;
	int expectedResourceSlots;
	// The Resource Manager's selected document exposes a container.
	bool expectedResourceDocument;

	void EWC_QuitRequest()
	{
		RegV("action");
		RegV("confirmToken");
		RegV("expectedRuntimeGeneration");
		RegV("expectedWorldPath");
		RegV("expectedUnnamedWorld");
		RegV("expectedPrefabEdit");
		RegV("expectedResourceSlots");
		RegV("expectedResourceDocument");
	}
}

class EWC_QuitResponse : EWC_Response
{
	string confirmToken;

	void EWC_QuitResponse()
	{
		RegV("confirmToken");
	}
}

class EWC_GuardedQuitResponse : EWC_QuitResponse
{
	bool dispatchAttempted;

	void EWC_GuardedQuitResponse()
	{
		RegV("dispatchAttempted");
	}

	void Refuse(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

class EWC_Quit : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_QuitRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_QuitRequest req = EWC_QuitRequest.Cast(request);
		if (!req.action.IsEmpty())
			return GuardedQuit(req);

		EWC_QuitResponse resp = new EWC_QuitResponse();
		resp.status = "ok";
		resp.confirmToken = req.confirmToken;
		string acceptanceToken;
		if (EWC_AcceptanceState.Consume("quit-native-modal-remain-running", acceptanceToken))
		{
			Workbench.ScriptDialog(
				"Duct quit acceptance",
				"Injected native Workbench shutdown confirmation; token: " + acceptanceToken,
				new WorkbenchDialog_OKCancel()
			);
			return resp;
		}

		Workbench.Exit(0);

		return resp;
	}

	protected EWC_GuardedQuitResponse GuardedQuit(EWC_QuitRequest req)
	{
		EWC_GuardedQuitResponse resp = new EWC_GuardedQuitResponse();
		resp.confirmToken = req.confirmToken;
		if (req.action != "quit-no-documents" && req.action != "exit-saved-session")
		{
			resp.Refuse("unknown-action", "The requested guarded quit action is unavailable");
			return resp;
		}
		if (req.expectedRuntimeGeneration == 0 || req.expectedRuntimeGeneration != EWC_Ping.s_RuntimeGeneration)
		{
			resp.Refuse("stale-generation", "Closing Workbench requires the current helper generation");
			return resp;
		}
		if (req.confirmToken.IsEmpty())
		{
			resp.Refuse("invalid-confirm-token", "A close confirmation token is required");
			return resp;
		}
		if (req.action == "quit-no-documents")
		{
			resp.Refuse("native-close-unavailable", "Use the verified session close workflow");
			return resp;
		}

		Game game = GetGame();
		if (!game || game.InPlayMode())
		{
			resp.Refuse("not-in-edit-session", "Session close requires Workbench outside Play");
			return resp;
		}
		WorldEditor world = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (world)
			api = world.GetApi();
		string path;
		if (api)
			api.GetWorldPath(path);
		// Prefab edit mode has a world and no path, as the unnamed world has.
		bool prefabEdit = api && api.IsPrefabEditMode();
		if (path != req.expectedWorldPath
			|| prefabEdit != req.expectedPrefabEdit
			|| (api && (api.IsDoingEditAction() || api.UndoOrRedoIsRestoring()))
			|| (api && !prefabEdit && path.IsEmpty() && api.GetWorld() != null) != req.expectedUnnamedWorld
			|| (!path.IsEmpty() && (!api || !api.GetWorld() || !api.IsEditMode())))
		{
			resp.Refuse("world-changed", "The verified World editor state changed before close");
			return resp;
		}

		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager || req.expectedResourceSlots < 0 || req.expectedResourceSlots > 1
			|| manager.GetNumContainers() != req.expectedResourceSlots
			|| (req.expectedResourceSlots == 1 && (manager.GetContainer(0) != null) != req.expectedResourceDocument))
		{
			resp.Refuse("resource-manager-changed", "The verified Resource Manager state changed before close");
			return resp;
		}
		array<string> menu = {"File", "Exit"};
		resp.dispatchAttempted = true;
		if (!manager.ExecuteAction(menu, true))
		{
			resp.Refuse("exit-rejected", "Resource Manager refused File Exit");
			return resp;
		}
		resp.status = "ok";
		return resp;
	}
}
