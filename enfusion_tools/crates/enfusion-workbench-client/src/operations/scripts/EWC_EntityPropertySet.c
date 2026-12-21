class EWC_PropertySetRequest : EWC_MemberEditRequest
{
	string value;
	string expectedValue;
	bool expectedValueSet;

	void EWC_PropertySetRequest()
	{
		RegV("value");
		RegV("expectedValue");
		RegV("expectedValueSet");
	}
}

class EWC_EntityPropertySet : EWC_MemberEdit
{
	override protected string ActionName()
	{
		return "EWC: set entity property";
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_PropertySetRequest();
	}

	override protected void Admit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		super.Admit(api, request, response);
		if (response.status == "error")
			return;
		EWC_PropertySetRequest req = EWC_PropertySetRequest.Cast(request);
		EWC_PropertyRow row = new EWC_PropertyRow();
		row.Read(m_Address, m_VarIndex);
		if (!row.readable || row.typeName == "object")
			response.Refuse("unsupported-property-type", "The property has no scalar value to verify");
		else if (req.expectedValueSet && row.value != req.expectedValue)
			response.Refuse("stale-observation", "Current property value differs from the expected value");
	}

	override protected void Edit(WorldEditorAPI api, EWC_WorldEditRequest request, EWC_WorldEditResponse response)
	{
		EWC_PropertySetRequest req = EWC_PropertySetRequest.Cast(request);
		if (!api.SetVariableValue(m_Address.top, m_Address.entries, req.key, req.value))
			response.Describe("mutation-failed", "World Editor rejected the property value");
	}
}
