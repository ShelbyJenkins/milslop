class EWC_LayerActive : EWC_LayerRead
{
	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_LayerAddressResponse resp = new EWC_LayerAddressResponse();
		WorldEditorAPI api = ReadApi(resp);
		if (!api)
			return resp;
		resp.subScene = api.GetCurrentSubScene();
		resp.layerId = api.GetCurrentEntityLayerId();
		if (resp.subScene < 0 || resp.subScene >= api.GetNumSubScenes() || resp.layerId < 0 || api.GetSubsceneLayerPath(resp.subScene, resp.layerId).IsEmpty())
		{
			resp.Refuse("no-active-layer", "World Editor has no active layer in the current sub-scene");
			return resp;
		}
		resp.status = "ok";
		return resp;
	}
}
