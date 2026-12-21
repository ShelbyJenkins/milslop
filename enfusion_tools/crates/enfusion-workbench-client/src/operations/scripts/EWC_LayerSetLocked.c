class EWC_LayerSetLockedRequest : EWC_WorldEditRequest
{
	int subScene;
	int layerId;
	bool locked;

	void EWC_LayerSetLockedRequest()
	{
		RegV("subScene");
		RegV("layerId");
		RegV("locked");
	}
}

class EWC_LayerSetLocked : EWC_WorldChange
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_LayerSetLockedRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_LayerSetLockedRequest req = EWC_LayerSetLockedRequest.Cast(request);
		EWC_LayerInfo.ResolvePath(api, req.subScene, req.layerId, response);
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_LayerSetLockedRequest req = EWC_LayerSetLockedRequest.Cast(request);
		if (req.locked)
			api.LockEntityLayer(req.subScene, req.layerId);
		else
			api.UnlockEntityLayer(req.subScene, req.layerId);
	}
}
