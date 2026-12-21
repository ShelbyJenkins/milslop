class EWC_LayerActivateRequest : EWC_WorldEditRequest
{
	int subScene = -1;
	int layerId = -1;
	string path;

	void EWC_LayerActivateRequest()
	{
		RegV("subScene");
		RegV("layerId");
	}
}

class EWC_LayerActivate : EWC_WorldChange
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_LayerActivateRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_LayerActivateRequest req = EWC_LayerActivateRequest.Cast(request);
		req.path = EWC_LayerInfo.ResolvePath(api, req.subScene, req.layerId, response);
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_LayerActivateRequest req = EWC_LayerActivateRequest.Cast(request);
		api.SetActiveSubsceneLayer(req.subScene, req.path);
	}
}
