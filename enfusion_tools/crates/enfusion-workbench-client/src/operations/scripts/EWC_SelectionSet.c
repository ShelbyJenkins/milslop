class EWC_SelectionSetRequest : EWC_WorldEditRequest
{
	ref array<string> ids = {};
	ref array<IEntitySource> entities = {};

	void EWC_SelectionSetRequest()
	{
		RegV("ids");
	}
}

class EWC_SelectionSet : EWC_WorldChange
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_SelectionSetRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_SelectionSetRequest req = EWC_SelectionSetRequest.Cast(request);
		set<string> seen = new set<string>();
		foreach (string id : req.ids)
		{
			if (!seen.Insert(id))
			{
				response.Refuse("invalid-request", "Entity id named twice: " + id);
				return;
			}
			IEntitySource entity = FindEntity(api, id);
			if (!entity)
			{
				response.Refuse("entity-not-found", "The open World has no entity with id " + id);
				return;
			}
			req.entities.Insert(entity);
		}
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_SelectionSetRequest req = EWC_SelectionSetRequest.Cast(request);
		api.ClearEntitySelection();
		foreach (IEntitySource entity : req.entities)
			api.AddToEntitySelection(entity);
		api.UpdateSelectionGui();
	}
}
