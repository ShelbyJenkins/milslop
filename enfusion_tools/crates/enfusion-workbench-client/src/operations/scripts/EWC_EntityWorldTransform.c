class EWC_WorldTransformResponse : EWC_WorldEditResponse
{
	string id;
	ref array<float> position;
	ref array<float> rotation;

	void EWC_WorldTransformResponse()
	{
		RegV("id");
		RegV("position");
		RegV("rotation");
	}
}

class EWC_EntityWorldTransform : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityGetRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_EntityGetRequest req = EWC_EntityGetRequest.Cast(request);
		EWC_WorldTransformResponse resp = new EWC_WorldTransformResponse();
		WorldEditorAPI api;
		IEntitySource entity = EWC_PropertyAddress.ReadEntity(req.id, resp, api);
		if (!entity)
			return resp;
		IEntity placed = api.SourceToEntity(entity);
		if (!placed)
		{
			resp.Refuse("runtime-entity-unavailable", "The entity has no runtime transform");
			return resp;
		}
		resp.id = req.id;
		vector position = placed.GetOrigin();
		vector rotation = placed.GetAngles();
		resp.position = {position[0], position[1], position[2]};
		resp.rotation = {rotation[0], rotation[1], rotation[2]};
		resp.status = "ok";
		return resp;
	}
}
