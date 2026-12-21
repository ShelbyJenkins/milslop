class EWC_EntityPropertiesResponse : EWC_WorldEditResponse
{
	string id;
	bool truncated;
	ref array<ref EWC_PropertyRow> properties = {};

	void EWC_EntityPropertiesResponse()
	{
		RegV("id");
		RegV("truncated");
		RegV("properties");
	}
}

class EWC_EntityProperties : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_PropertyOwnerRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_PropertyOwnerRequest req = EWC_PropertyOwnerRequest.Cast(request);
		EWC_EntityPropertiesResponse resp = new EWC_EntityPropertiesResponse();
		EWC_PropertyAddress address = EWC_PropertyAddress.Read(req.id, req.path, resp);
		if (!address)
			return resp;
		resp.id = req.id;
		for (int i = 0; i < address.owner.GetNumVars(); i++)
		{
			string name = address.owner.GetVarName(i);
			if (name.StartsWith("EOn") || name.StartsWith("_WB_") || name == "RplLoad" || name == "RplSave"
				|| name == "Preload" || name == "OnTransformResetImpl" || name == "userScript"
				|| name == "constructor" || name == "destructor")
				continue;
			if (resp.properties.Count() == 256)
			{
				resp.truncated = true;
				break;
			}
			EWC_PropertyRow row = new EWC_PropertyRow();
			row.Read(address, i);
			resp.properties.Insert(row);
		}
		resp.status = "ok";
		return resp;
	}
}
