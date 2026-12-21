class EWC_SelectionGetRequest : JsonApiStruct
{
	int offset;
	int limit;

	void EWC_SelectionGetRequest()
	{
		RegV("offset");
		RegV("limit");
	}
}

class EWC_SelectionGet : EWC_WorldRead
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_SelectionGetRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_SelectionGetRequest req = EWC_SelectionGetRequest.Cast(request);
		EWC_EntityListResponse resp = new EWC_EntityListResponse();
		WorldEditorAPI api = ReadApiOutsidePlay(resp);
		if (!api)
			return resp;
		resp.offset = req.offset;
		resp.totalCount = api.GetSelectedEntitiesCount();
		for (int i = req.offset; i < resp.totalCount && resp.entities.Count() < req.limit; i++)
		{
			IEntitySource entity = api.GetSelectedEntity(i);
			IEntity placed;
			if (entity)
				placed = api.SourceToEntity(entity);
			if (!placed)
			{
				resp.Refuse("entity-unavailable", string.Format("Cannot read the entity and its position at selection index %1", i));
				return resp;
			}
			resp.entities.Insert(EWC_ListedEntity.FromSource(entity, placed.GetOrigin()));
		}
		resp.returnedCount = resp.entities.Count();
		resp.hasMore = resp.totalCount - req.offset > resp.returnedCount;
		resp.status = "ok";
		return resp;
	}
}
