class EWC_EntityGetRequest : JsonApiStruct
{
	string id;

	void EWC_EntityGetRequest()
	{
		RegV("id");
	}
}

class EWC_EntityGetResponse : EWC_Response
{
	string id;
	string entityName;
	string className;
	// The prefab the entity inherits from, or empty.
	string prefab;
	// "x y z"
	string position;
	ref array<float> coords;
	ref array<float> rotation;
	string parentId;
	int subScene;
	int layerId;

	void EWC_EntityGetResponse()
	{
		RegV("id");
		RegV("entityName");
		RegV("className");
		RegV("prefab");
		RegV("position");
		RegV("coords");
		RegV("rotation");
		RegV("parentId");
		RegV("subScene");
		RegV("layerId");
	}

	void Refuse(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

// Read one entity of the open World by the id World Editor gave it.
class EWC_EntityGet : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityGetRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_EntityGetRequest req = EWC_EntityGetRequest.Cast(request);
		EWC_EntityGetResponse resp = new EWC_EntityGetResponse();
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor)
			api = editor.GetApi();
		if (!api || !api.GetWorld())
		{
			resp.Refuse("no-world", "No World is open in the World Editor");
			return resp;
		}
		IEntitySource entity = EWC_WorldEdit.FindEntity(api, req.id);
		if (!entity)
		{
			resp.Refuse("entity-not-found", "The open World has no entity with that id");
			return resp;
		}
		resp.id = entity.GetID().ToString();
		resp.subScene = entity.GetSubScene();
		resp.layerId = entity.GetLayerID();
		if (resp.subScene < 0 || resp.layerId < 0)
		{
			resp.Refuse("layer-unavailable", "World Editor has no layer address for the entity");
			return resp;
		}
		resp.entityName = entity.GetName();
		resp.className = entity.GetClassName();
		BaseContainer ancestor = entity.GetAncestor();
		if (ancestor)
			resp.prefab = string.Format("%1", ancestor.GetResourceName());
		vector position;
		IEntity placed = api.SourceToEntity(entity);
		if (placed)
		{
			position = placed.GetOrigin();
			vector coords, angles;
			if (entity.Get("coords", coords))
				resp.coords = {coords[0], coords[1], coords[2]};
			if (entity.Get("angles", angles))
				resp.rotation = {angles[0], angles[1], angles[2]};
		}
		resp.position = position[0].ToString() + " " + position[1].ToString() + " " + position[2].ToString();
		IEntitySource parent = IEntitySource.Cast(entity.GetParent());
		if (parent)
			resp.parentId = parent.GetID().ToString();
		resp.status = "ok";
		return resp;
	}
}
