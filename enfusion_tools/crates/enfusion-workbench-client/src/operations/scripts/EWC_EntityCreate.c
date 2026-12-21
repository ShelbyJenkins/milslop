class EWC_EntityCreateRequest : EWC_WorldEditRequest
{
	string prefab;
	// "x y z"
	string position;
	string name;

	void EWC_EntityCreateRequest()
	{
		RegV("prefab");
		RegV("position");
		RegV("name");
	}
}

class EWC_EntityCreateResponse : EWC_WorldEditResponse
{
	string id;
	string entityName;
	string className;

	void EWC_EntityCreateResponse()
	{
		RegV("id");
		RegV("entityName");
		RegV("className");
	}
}

// Create one entity from a prefab in the current layer of the open World.
class EWC_EntityCreate : EWC_WorldEdit
{
	override protected string ActionName()
	{
		return "EWC: create entity";
	}

	override protected EWC_WorldEditResponse NewResponse()
	{
		return new EWC_EntityCreateResponse();
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityCreateRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityCreateRequest req = EWC_EntityCreateRequest.Cast(request);
		vector position;
		if (!ParsePosition(req.position, position))
		{
			response.Refuse("invalid-request", "position must hold three numbers");
			return;
		}
		if (!req.prefab.StartsWith("{"))
		{
			response.Refuse("invalid-request", "prefab must be a {GUID}path resource name");
			return;
		}
		ResourceName prefab = req.prefab;
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
		{
			response.Refuse("resource-load-failed", "The prefab did not load: " + req.prefab);
			return;
		}
		if (api.IsEntityLayerLockedHierarchy(api.GetCurrentSubScene(), api.GetCurrentEntityLayerId()))
			response.Refuse("layer-locked", "The current layer or a layer above it is locked");
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityCreateRequest req = EWC_EntityCreateRequest.Cast(request);
		EWC_EntityCreateResponse resp = EWC_EntityCreateResponse.Cast(response);
		vector position;
		ParsePosition(req.position, position);
		IEntitySource entity = api.CreateEntity(req.prefab, req.name, api.GetCurrentEntityLayerId(), null, position, vector.Zero);
		if (!entity)
		{
			resp.Describe("create-rejected", "World Editor created no entity");
			return;
		}
		resp.id = entity.GetID().ToString();
		resp.entityName = entity.GetName();
		resp.className = entity.GetClassName();
	}

	protected static bool ParsePosition(string text, out vector position)
	{
		array<string> parts = {};
		text.Split(" ", parts, true);
		if (parts.Count() != 3)
			return false;
		for (int axis = 0; axis < 3; axis++)
		{
			int parsed;
			float value = parts[axis].ToFloat(0.0, 0, parsed);
			if (parts[axis].IsEmpty() || parsed != parts[axis].Length())
				return false;
			position[axis] = value;
		}
		return true;
	}
}
