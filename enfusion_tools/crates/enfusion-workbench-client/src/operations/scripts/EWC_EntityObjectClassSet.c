class EWC_EntityObjectClassSet : EWC_MemberEdit
{
	override protected string ActionName()
	{
		return "EWC: set entity object class";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_ObjectClassRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		super.Admit(api, request, response);
		if (response.status == "error")
			return;
		EWC_ObjectClassRequest req = EWC_ObjectClassRequest.Cast(request);
		if (req.className.IsEmpty() || req.index < -1)
		{
			response.Refuse("invalid-request", "A class name and an optional nonnegative index are required");
			return;
		}
		DataVarType type = m_Address.owner.GetDataVarType(m_VarIndex);
		if (req.index < 0 && type == DataVarType.OBJECT)
		{
			if (!m_Address.owner.GetObject(req.key))
				response.Refuse("property-not-found", "There is no object at this property");
		}
		else if (req.index >= 0 && type == DataVarType.OBJECT_ARRAY)
		{
			BaseContainerList items = m_Address.owner.GetObjectArray(req.key);
			if (!items || req.index >= items.Count())
				response.Refuse("invalid-request", "The class change index is outside the array");
			else if (!items.Get(req.index))
				response.Refuse("property-not-found", "There is no object at this index");
		}
		else
			response.Refuse("property-not-found", "The member is not an object at the requested address");
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_ObjectClassRequest req = EWC_ObjectClassRequest.Cast(request);
		if (!m_Address.entries)
			m_Address.entries = {};
		m_Address.entries.Insert(new ContainerIdPathEntry(req.key, req.index));
		if (!api.ChangeObjectClass(m_Address.top, m_Address.entries, req.className))
			response.Describe("mutation-failed", "World Editor rejected the requested object class");
	}
}
