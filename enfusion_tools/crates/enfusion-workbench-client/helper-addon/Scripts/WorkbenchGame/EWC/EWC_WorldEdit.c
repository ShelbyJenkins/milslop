/**
 * EWC_WorldChange guards changes in the open World. EWC_WorldEdit adds one undo step.
 *
 * An edit handler extends EWC_WorldEdit and fills in Admit and Edit. Its
 * request extends EWC_WorldEditRequest, and it overrides NewResponse only to
 * reply with fields of its own. An error status tells the client that nothing
 * changed. Once Edit has run the status is "ok", and code and message describe
 * what the edit left undone.
 */

class EWC_WorldEditRequest : JsonApiStruct
{
	int expectedRuntimeGeneration;
	string expectedWorldPath;

	void EWC_WorldEditRequest()
	{
		RegV("expectedRuntimeGeneration");
		RegV("expectedWorldPath");
	}
}

class EWC_WorldEditResponse : EWC_Response
{
	void Refuse(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}

	void Describe(string reason, string detail)
	{
		code = reason;
		message = detail;
	}
}

class EWC_WorldChange : NetApiHandler
{
	protected EWC_WorldEditResponse NewResponse()
	{
		return new EWC_WorldEditResponse();
	}

	// Check the request against the World. A refusal here changes nothing.
	protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
	}

	protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
	}

	protected void RunChange(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		Edit(api, request, response);
		response.status = "ok";
	}

	// The entity with the id World Editor gave it, or null.
	static IEntitySource FindEntity(WorldEditorAPI api, string id)
	{
		int count = api.GetEditorEntityCount();
		for (int index = 0; index < count; index++)
		{
			IEntitySource candidate = api.GetEditorEntity(index);
			if (candidate && candidate.GetID().ToString() == id)
				return candidate;
		}
		return null;
	}

	// The entity an edit names. Null after refusing an unknown id or a locked layer.
	protected IEntitySource AdmitEntity(WorldEditorAPI api, string id, EWC_WorldEditResponse response)
	{
		IEntitySource entity = FindEntity(api, id);
		if (!entity)
		{
			response.Refuse("entity-not-found", "The open World has no entity with that id");
			return null;
		}
		if (api.IsEntityLayerLockedHierarchy(entity.GetSubScene(), entity.GetLayerID()))
		{
			response.Refuse("layer-locked", "The entity's layer or a layer above it is locked");
			return null;
		}
		return entity;
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_WorldEditRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WorldEditRequest req = EWC_WorldEditRequest.Cast(request);
		EWC_WorldEditResponse resp = NewResponse();
		if (req.expectedRuntimeGeneration == 0 || req.expectedRuntimeGeneration != EWC_Ping.s_RuntimeGeneration)
		{
			resp.Refuse("stale-generation", "The edit requires the observed helper generation");
			return resp;
		}
		Game game = GetGame();
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!game || !editor)
		{
			resp.Refuse("world-editor-unavailable", "The edit requires an open World Editor");
			return resp;
		}
		if (game.InPlayMode())
		{
			resp.Refuse("in-play-mode", "Workbench is in Play");
			return resp;
		}
		WorldEditorAPI api = editor.GetApi();
		string path;
		if (api)
			api.GetWorldPath(path);
		if (!api || !api.GetWorld() || !api.IsEditMode() || api.IsPrefabEditMode() || path != req.expectedWorldPath)
		{
			resp.Refuse("world-binding-changed", "The verified World editor state changed before the edit");
			return resp;
		}
		if (api.IsDoingEditAction() || api.UndoOrRedoIsRestoring())
		{
			resp.Refuse("editor-busy", "World Editor is restoring or running an edit action");
			return resp;
		}
		Admit(api, req, resp);
		if (resp.status != "error")
			RunChange(api, req, resp);
		return resp;
	}
}

class EWC_WorldEdit : EWC_WorldChange
{
	protected string ActionName()
	{
		return "EWC edit";
	}

	override protected void RunChange(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		if (!api.BeginEntityAction(ActionName()))
		{
			response.Refuse("begin-rejected", "World Editor refused to begin the edit action");
			return;
		}
		super.RunChange(api, request, response);
		if (!api.EndEntityAction())
			response.Describe("end-rejected", "World Editor did not end the edit action");
	}
}
