class EWC_EntityValueRequest : EWC_WorldEditRequest
{
	string id;
	string value;

	void EWC_EntityValueRequest()
	{
		RegV("id");
		RegV("value");
	}

	void AdmitTransform(WorldEditorAPI api, IEntitySource entity, EWC_WorldEditResponse response)
	{
		if (!entity)
			return;
		if (!api.SourceToEntity(entity))
			response.Refuse("runtime-entity-unavailable", "The entity has no runtime transform");
	}
}
