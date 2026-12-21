class EWC_EntityPropertyClear : EWC_MemberEdit
{
	override protected string ActionName()
	{
		return "EWC: clear entity property";
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_MemberEditRequest req = EWC_MemberEditRequest.Cast(request);
		if (!api.ClearVariableValue(m_Address.top, m_Address.entries, req.key))
			response.Describe("mutation-failed", "World Editor rejected clearing the property");
	}
}
