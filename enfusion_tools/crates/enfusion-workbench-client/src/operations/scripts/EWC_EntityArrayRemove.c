class EWC_ArrayRemoveRequest : EWC_MemberEditRequest
{
	int index = -1;

	void EWC_ArrayRemoveRequest()
	{
		RegV("index");
	}
}

class EWC_EntityArrayRemove : EWC_MemberEdit
{
	override protected string ActionName()
	{
		return "EWC: remove entity array item";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_ArrayRemoveRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		super.Admit(api, request, response);
		if (response.status == "error")
			return;
		EWC_ArrayRemoveRequest req = EWC_ArrayRemoveRequest.Cast(request);
		if (m_Address.nested)
		{
			response.Refuse("unsupported-path", "Removing an item requires the entity or a direct component");
			return;
		}
		if (m_Address.owner.GetDataVarType(m_VarIndex) != DataVarType.OBJECT_ARRAY)
		{
			response.Refuse("property-not-found", "The member is not an object array");
			return;
		}
		BaseContainerList items = m_Address.owner.GetObjectArray(req.key);
		if (!items || req.index < 0 || req.index >= items.Count())
		{
			response.Refuse("invalid-request", "The removal index is outside the array");
			return;
		}
		// World Editor can crash when asked to remove a wholly inherited array member.
		if (m_Address.inheritedOwner || !m_Address.owner.IsVariableSetDirectly(req.key))
		{
			BaseContainer ancestor = m_Address.owner.GetAncestor();
			BaseContainerList inherited;
			if (ancestor)
				inherited = ancestor.GetObjectArray(req.key);
			if (m_Address.inheritedOwner || (inherited && inherited.Count() == items.Count()))
				response.Refuse("inherited-array", "All items are inherited from the prefab");
		}
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_ArrayRemoveRequest req = EWC_ArrayRemoveRequest.Cast(request);
		if (!api.RemoveObjectArrayVariableMember(m_Address.top, m_Address.entries, req.key, req.index))
			response.Describe("mutation-failed", "World Editor rejected removing the array member");
	}
}
