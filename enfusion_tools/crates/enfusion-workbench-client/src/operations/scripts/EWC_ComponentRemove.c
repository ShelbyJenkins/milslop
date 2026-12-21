class EWC_ComponentRemove : EWC_WorldEdit
{
	protected IEntityComponentSource m_Component;

	override protected string ActionName()
	{
		return "EWC: remove component";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_EntityValueRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		IEntitySource entity = AdmitEntity(api, req.id, response);
		if (!entity)
			return;
		m_Component = null;
		for (int i = 0; i < entity.GetComponentCount(); i++)
		{
			IEntityComponentSource component = entity.GetComponent(i);
			if (!component || component.GetClassName().IsEmpty())
			{
				response.Refuse("component-unavailable", "World Editor could not read a component class");
				return;
			}
			if (component.GetClassName() != req.value)
				continue;
			if (m_Component)
			{
				response.Refuse("ambiguous-component", "More than one component matches that class");
				return;
			}
			m_Component = component;
		}
		if (!m_Component)
		{
			response.Refuse("component-not-found", "The entity has no component of that class");
			return;
		}
		IEntitySource prefab = IEntitySource.Cast(entity.GetAncestor());
		if (!prefab)
			return;
		for (int i = 0; i < prefab.GetComponentCount(); i++)
		{
			IEntityComponentSource inherited = prefab.GetComponent(i);
			if (!inherited)
			{
				response.Refuse("component-unavailable", "World Editor could not read a prefab component");
				return;
			}
			if (inherited == m_Component || inherited == m_Component.GetAncestor())
			{
				response.Refuse("inherited-component", "Removing the instance override would leave the prefab component in place");
				return;
			}
		}
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_EntityValueRequest req = EWC_EntityValueRequest.Cast(request);
		if (!api.DeleteComponent(FindEntity(api, req.id), m_Component))
			response.Describe("mutation-failed", "World Editor did not delete the component");
	}
}
