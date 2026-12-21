class EWC_ObjectClassRequest : EWC_MemberEditRequest
{
	string className;
	int index = -1;

	void EWC_ObjectClassRequest()
	{
		RegV("className");
		RegV("index");
	}
}

class EWC_EntityArrayAdd : EWC_MemberEdit
{
	override protected string ActionName()
	{
		return "EWC: add entity array item";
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
		if (m_Address.owner.GetDataVarType(m_VarIndex) != DataVarType.OBJECT_ARRAY)
		{
			response.Refuse("property-not-found", "The member is not an object array");
			return;
		}
		BaseContainerList items = m_Address.owner.GetObjectArray(req.key);
		int count;
		if (items)
			count = items.Count();
		if (req.className.IsEmpty() || req.index < -1 || req.index > count)
			response.Refuse("invalid-request", "A class name and an insertion index within the array or at its end are required");
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_ObjectClassRequest req = EWC_ObjectClassRequest.Cast(request);
		if (!api.CreateObjectArrayVariableMember(m_Address.top, m_Address.entries, req.key, req.className, req.index))
			response.Describe("mutation-failed", "World Editor rejected inserting the array member");
	}
}
