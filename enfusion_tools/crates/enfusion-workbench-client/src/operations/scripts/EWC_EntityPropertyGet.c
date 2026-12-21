class EWC_EntityPropertyGetResponse : EWC_WorldEditResponse
{
	string id;
	ref EWC_PropertyRow property;

	void EWC_EntityPropertyGetResponse()
	{
		RegV("id");
	}

	//! Packing a registered object that is unset logs a warning.
	void SetProperty(EWC_PropertyRow row)
	{
		property = row;
		RegV("property");
	}
}

class EWC_EntityPropertyGet : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_PropertyRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_PropertyRequest req = EWC_PropertyRequest.Cast(request);
		EWC_EntityPropertyGetResponse resp = new EWC_EntityPropertyGetResponse();
		EWC_PropertyAddress address = EWC_PropertyAddress.Read(req.id, req.path, resp);
		if (!address)
			return resp;
		int index = address.Member(req.key, resp);
		if (index < 0)
			return resp;
		resp.id = req.id;
		resp.SetProperty(new EWC_PropertyRow());
		resp.property.Read(address, index);
		resp.status = "ok";
		return resp;
	}
}
