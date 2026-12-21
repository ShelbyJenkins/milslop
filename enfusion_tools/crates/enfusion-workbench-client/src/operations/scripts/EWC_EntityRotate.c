class EWC_EntityRotate : EWC_WorldEdit
{
	override protected string ActionName()
	{
		return "EWC: rotate entity";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityValueRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		req.AdmitTransform(api, AdmitEntity(api, req.id, response), response);
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		if (!api.SetVariableValue(FindEntity(api, req.id), null, "angles", req.value))
			response.Describe("mutation-failed", "World Editor rejected the angles property");
	}
}
