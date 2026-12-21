class EWC_LayerAddressResponse : EWC_WorldEditResponse
{
	int subScene;
	int layerId;

	void EWC_LayerAddressResponse()
	{
		RegV("subScene");
		RegV("layerId");
	}
}

class EWC_LayerRead : EWC_WorldRead
{
	protected string LayerKey(int subScene, int layerId)
	{
		return string.Format("%1:%2", subScene, layerId);
	}

	protected bool CountEntities(WorldEditorAPI api, map<string, int> counts, EWC_WorldEditResponse resp)
	{
		int total = api.GetEditorEntityCount();
		for (int i = 0; i < total; i++)
		{
			IEntitySource entity = api.GetEditorEntity(i);
			if (!entity || entity.GetSubScene() < 0 || entity.GetLayerID() < 0)
			{
				resp.Refuse("entity-unavailable", "World Editor could not read an entity's layer");
				return false;
			}
			string key = LayerKey(entity.GetSubScene(), entity.GetLayerID());
			counts.Set(key, counts.Get(key) + 1);
		}
		return true;
	}
}
