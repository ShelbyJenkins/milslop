class EWC_ArrayItemsRequest : EWC_PropertyRequest
{
	int offset;

	void EWC_ArrayItemsRequest()
	{
		RegV("offset");
	}
}

class EWC_ArrayItem : JsonApiStruct
{
	int index;
	string className;

	void EWC_ArrayItem(int at, BaseContainer item)
	{
		index = at;
		RegV("index");
		if (item)
		{
			className = item.GetClassName();
			RegV("className");
		}
	}
}

class EWC_ArrayItemsResponse : EWC_WorldEditResponse
{
	string id;
	int total;
	ref array<ref EWC_ArrayItem> items = {};

	void EWC_ArrayItemsResponse()
	{
		RegV("id");
		RegV("total");
		RegV("items");
	}
}

class EWC_EntityArrayItems : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ArrayItemsRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ArrayItemsRequest req = EWC_ArrayItemsRequest.Cast(request);
		EWC_ArrayItemsResponse resp = new EWC_ArrayItemsResponse();
		EWC_PropertyAddress address = EWC_PropertyAddress.Read(req.id, req.path, resp);
		if (!address)
			return resp;
		if (req.key.IsEmpty() || req.offset < 0)
		{
			resp.Refuse("invalid-request", "An array key and a nonnegative offset are required");
			return resp;
		}

		int member = address.owner.GetVarIndex(req.key);
		if (member < 0 || address.owner.GetDataVarType(member) != DataVarType.OBJECT_ARRAY)
		{
			resp.Refuse("property-not-found", "The member is not an object array");
			return resp;
		}
		resp.id = req.id;
		BaseContainerList items = address.owner.GetObjectArray(req.key);
		if (items)
		{
			resp.total = items.Count();
			for (int i = req.offset; i < resp.total && resp.items.Count() < 256; i++)
				resp.items.Insert(new EWC_ArrayItem(i, items.Get(i)));
		}
		resp.status = "ok";
		return resp;
	}
}
