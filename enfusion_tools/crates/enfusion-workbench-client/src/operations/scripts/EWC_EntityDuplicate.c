class EWC_EntityDuplicateRequest : EWC_WorldEditRequest
{
	string id;
	string name;
	IEntitySource source;

	void EWC_EntityDuplicateRequest()
	{
		RegV("id");
		RegV("name");
	}
}

class EWC_EntityDuplicateResponse : EWC_WorldEditResponse
{
	string id;

	void EWC_EntityDuplicateResponse()
	{
		RegV("id");
	}
}

class EWC_EntityDuplicate : EWC_WorldEdit
{
	override protected string ActionName()
	{
		return "EWC: duplicate entity";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityDuplicateRequest();
	}

	override protected EWC_WorldEditResponse NewResponse()
	{
		return new EWC_EntityDuplicateResponse();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityDuplicateRequest req = EWC_EntityDuplicateRequest.Cast(request);
		// The clone goes to the active layer and the source stays as it is, so only that layer's lock matters.
		req.source = FindEntity(api, req.id);
		if (!req.source)
			response.Refuse("entity-not-found", "The open World has no entity with that id");
		else if (api.IsEntityLayerLockedHierarchy(api.GetCurrentSubScene(), api.GetCurrentEntityLayerId()))
			response.Refuse("layer-locked", "The clone goes to the active layer, and that layer or a layer above it is locked");
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityDuplicateRequest req = EWC_EntityDuplicateRequest.Cast(request);
		IEntitySource parent = IEntitySource.Cast(req.source.GetParent());
		IEntitySource clone = api.CreateClonedEntity(req.source, req.name, parent, true);
		if (!clone)
		{
			response.Describe("clone-rejected", "World Editor could not clone entity " + req.id);
			return;
		}
		EWC_EntityDuplicateResponse.Cast(response).id = clone.GetID().ToString();
		// World Editor omits a child attached across layers from both saved files.
		if (parent && (parent.GetSubScene() != clone.GetSubScene() || parent.GetLayerID() != clone.GetLayerID()))
		{
			if (!api.RemoveEntityFromParent(clone))
				response.Describe("detach-rejected", "World Editor could not detach the clone from its parent in another layer");
		}
	}
}
