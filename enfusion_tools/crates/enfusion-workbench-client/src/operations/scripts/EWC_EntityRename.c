class EWC_EntityRename : EWC_WorldEdit
{
	override protected string ActionName()
	{
		return "EWC: rename entity";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityValueRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		if (AdmitEntity(api, req.id, response) && req.value.IsEmpty())
			response.Refuse("invalid-request", "The new name is empty");
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		if (!api.RenameEntity(FindEntity(api, req.id), req.value))
			response.Describe("mutation-failed", "World Editor rejected the rename");
	}
}
