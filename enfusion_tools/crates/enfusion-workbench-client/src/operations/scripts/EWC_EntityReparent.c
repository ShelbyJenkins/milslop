class EWC_EntityReparent : EWC_WorldEdit
{
	override protected string ActionName()
	{
		return "EWC: reparent entity";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityValueRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		IEntitySource child = AdmitEntity(api, req.id, response);
		if (!child)
			return;
		if (req.value.IsEmpty())
		{
			response.Refuse("invalid-request", "The parent id is empty");
			return;
		}
		IEntitySource parent = AdmitEntity(api, req.value, response);
		if (!parent)
		{
			if (response.code == "entity-not-found")
				response.Refuse("parent-not-found", "The open World has no entity with that parent id");
			return;
		}
		for (BaseContainer ancestor = parent; ancestor; ancestor = ancestor.GetParent())
		{
			if (ancestor == child)
			{
				response.Refuse("invalid-request", "Reparenting would create a cycle");
				return;
			}
		}
		if (child.GetSubScene() != parent.GetSubScene())
			response.Refuse("invalid-request", "The entity and parent are in different sub-scenes");
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		if (!api.ParentEntity(FindEntity(api, req.value), FindEntity(api, req.id), false))
			response.Describe("mutation-failed", "World Editor rejected the parent change");
	}
}
