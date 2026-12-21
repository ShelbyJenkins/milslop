class EWC_EntityListRequest : JsonApiStruct
{
	int offset;
	int limit;
	string query;
	string className;
	int layerId = -1;
	int subScene = -1;

	void EWC_EntityListRequest()
	{
		RegV("offset");
		RegV("limit");
		RegV("query");
		RegV("className");
		RegV("layerId");
		RegV("subScene");
	}
}

class EWC_ListedEntity : JsonApiStruct
{
	string id;
	string name;
	string className;
	string position;
	string resourceName;
	int layerId;
	int subScene;

	void EWC_ListedEntity()
	{
		RegV("id");
		RegV("name");
		RegV("className");
		RegV("position");
		RegV("resourceName");
		RegV("layerId");
		RegV("subScene");
	}

	static EWC_ListedEntity FromSource(IEntitySource entity, vector origin)
	{
		EWC_ListedEntity row = new EWC_ListedEntity();
		row.id = entity.GetID().ToString();
		row.name = entity.GetName();
		row.className = entity.GetClassName();
		row.resourceName = entity.GetResourceName();
		row.layerId = entity.GetLayerID();
		row.subScene = entity.GetSubScene();
		row.position = origin[0].ToString() + " " + origin[1].ToString() + " " + origin[2].ToString();
		return row;
	}
}

class EWC_EntityListResponse : EWC_WorldEditResponse
{
	int totalCount;
	int returnedCount;
	int offset;
	bool hasMore;
	ref array<ref EWC_ListedEntity> entities = {};

	void EWC_EntityListResponse()
	{
		RegV("totalCount");
		RegV("returnedCount");
		RegV("offset");
		RegV("hasMore");
		RegV("entities");
	}
}

class EWC_EntityList : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityListRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_EntityListRequest req = EWC_EntityListRequest.Cast(request);
		EWC_EntityListResponse resp = new EWC_EntityListResponse();
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor)
		{
			resp.status = "error";
			resp.code = "module-unavailable";
			resp.message = "The World Editor is not open";
			return resp;
		}
		WorldEditorAPI api = editor.GetApi();
		if (!api)
		{
			resp.status = "error";
			resp.code = "api-unavailable";
			resp.message = "The World Editor has no API";
			return resp;
		}

		if (req.offset > 0)
			resp.offset = req.offset;
		int limit = req.limit;
		if (limit <= 0)
			limit = 50;
		else if (limit > 200)
			limit = 200;
		int count = api.GetEditorEntityCount();
		for (int index = 0; index < count; index++)
		{
			IEntitySource entity = api.GetEditorEntity(index);
			if (!entity)
				continue;
			if (req.layerId >= 0 && req.layerId != entity.GetLayerID())
				continue;
			if (req.subScene >= 0 && req.subScene != entity.GetSubScene())
				continue;
			string className = entity.GetClassName();
			if (!req.className.IsEmpty() && !className.Contains(req.className))
				continue;
			string name = entity.GetName();
			string resource = entity.GetResourceName();
			if (!req.query.IsEmpty() && !name.Contains(req.query) && !className.Contains(req.query) && !resource.Contains(req.query))
				continue;

			resp.totalCount++;
			if (resp.totalCount <= resp.offset || resp.entities.Count() >= limit)
				continue;
			IEntity placed = api.SourceToEntity(entity);
			vector position;
			if (placed)
				position = placed.GetOrigin();
			resp.entities.Insert(EWC_ListedEntity.FromSource(entity, position));
		}
		resp.returnedCount = resp.entities.Count();
		resp.hasMore = resp.totalCount - resp.offset > resp.returnedCount;
		resp.status = "ok";
		return resp;
	}
}
