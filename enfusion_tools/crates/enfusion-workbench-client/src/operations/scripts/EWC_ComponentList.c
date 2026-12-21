class EWC_ComponentListResponse : EWC_WorldEditResponse
{
	string id;
	ref array<string> components = {};

	void EWC_ComponentListResponse()
	{
		RegV("id");
		RegV("components");
	}
}

class EWC_ComponentList : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityGetRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_EntityGetRequest req = EWC_EntityGetRequest.Cast(request);
		EWC_ComponentListResponse resp = new EWC_ComponentListResponse();
		WorldEditorAPI api;
		IEntitySource entity = EWC_PropertyAddress.ReadEntity(req.id, resp, api);
		if (!entity)
			return resp;
		for (int i = 0; i < entity.GetComponentCount(); i++)
		{
			IEntityComponentSource component = entity.GetComponent(i);
			if (!component || component.GetClassName().IsEmpty())
			{
				resp.Refuse("component-unavailable", "World Editor could not read a component class");
				return resp;
			}
			resp.components.Insert(component.GetClassName());
		}
		resp.id = entity.GetID().ToString();
		resp.status = "ok";
		return resp;
	}
}
