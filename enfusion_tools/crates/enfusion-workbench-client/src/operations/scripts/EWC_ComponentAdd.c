class EWC_ComponentAdd : EWC_WorldEdit
{
	override protected string ActionName()
	{
		return "EWC: add component";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityValueRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		AdmitEntity(api, EWC_EntityValueRequest.Cast(request).id, response);
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		if (!api.CreateComponent(FindEntity(api, req.id), req.value))
			response.Describe("mutation-failed", "World Editor did not create the component");
	}
}
