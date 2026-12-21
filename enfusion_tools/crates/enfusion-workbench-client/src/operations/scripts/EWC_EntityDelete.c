class EWC_EntityDeleteRequest : EWC_WorldEditRequest
{
	string id;

	void EWC_EntityDeleteRequest()
	{
		RegV("id");
	}
}

// Delete one entity of the open World by the id World Editor gave it.
class EWC_EntityDelete : EWC_WorldEdit
{
	override protected string ActionName()
	{
		return "EWC: delete entity";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityDeleteRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		AdmitEntity(api, EWC_EntityDeleteRequest.Cast(request).id, response);
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		IEntitySource entity = FindEntity(api, EWC_EntityDeleteRequest.Cast(request).id);
		if (!api.DeleteEntity(entity))
			response.Describe("delete-rejected", "World Editor deleted no entity");
	}
}
