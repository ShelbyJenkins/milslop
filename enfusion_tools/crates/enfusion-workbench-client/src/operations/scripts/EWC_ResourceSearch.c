class EWC_ResourceSearchRequest : JsonApiStruct
{
	int offset;
	int limit;
	string root;
	ref array<string> extensions = {};
	ref array<string> terms = {};

	void EWC_ResourceSearchRequest()
	{
		RegV("offset");
		RegV("limit");
		RegV("root");
		RegV("extensions");
		RegV("terms");
	}
}

class EWC_FoundResource : JsonApiStruct
{
	string resourceName;
	string path;

	void EWC_FoundResource()
	{
		RegV("resourceName");
		RegV("path");
	}
}

class EWC_ResourceSearchResponse : EWC_Response
{
	int totalCount;
	int returnedCount;
	int offset;
	bool hasMore;
	ref array<ref EWC_FoundResource> resources = {};

	void EWC_ResourceSearchResponse()
	{
		RegV("totalCount");
		RegV("returnedCount");
		RegV("offset");
		RegV("hasMore");
		RegV("resources");
	}
}

// Pages are taken from the matches sorted by path, so an offset stays valid between calls.
class EWC_ResourceSearch : NetApiHandler
{
	protected ref array<string> m_aPaths;
	protected ref map<string, ResourceName> m_mNames;

	override JsonApiStruct GetRequest()
	{
		return new EWC_ResourceSearchRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ResourceSearchRequest req = EWC_ResourceSearchRequest.Cast(request);
		EWC_ResourceSearchResponse resp = new EWC_ResourceSearchResponse();
		if (!req.root.IsEmpty() && !IsLoadedRoot(req.root))
		{
			resp.status = "error";
			resp.code = "unknown-root";
			resp.message = "The root must start with $ and a loaded add-on ID, such as $ArmaReforger:";
			return resp;
		}

		SearchResourcesFilter filter = new SearchResourcesFilter();
		filter.rootPath = req.root;
		if (!req.extensions.IsEmpty())
			filter.fileExtensions = req.extensions;
		if (!req.terms.IsEmpty())
			filter.searchStr = req.terms;

		m_aPaths = {};
		m_mNames = new map<string, ResourceName>();
		// It also returns false when nothing matches.
		ResourceDatabase.SearchResources(filter, Collect);
		m_aPaths.Sort();

		if (req.offset > 0)
			resp.offset = req.offset;
		int limit = req.limit;
		if (limit <= 0)
			limit = 50;
		else if (limit > 200)
			limit = 200;
		resp.totalCount = m_aPaths.Count();
		for (int index = resp.offset; index < resp.totalCount && resp.resources.Count() < limit; index++)
		{
			EWC_FoundResource row = new EWC_FoundResource();
			row.path = m_aPaths[index];
			row.resourceName = m_mNames[row.path];
			resp.resources.Insert(row);
		}
		resp.returnedCount = resp.resources.Count();
		resp.hasMore = resp.totalCount - resp.offset > resp.returnedCount;
		m_aPaths = null;
		m_mNames = null;
		resp.status = "ok";
		return resp;
	}

	protected static bool IsLoadedRoot(string root)
	{
		int colon = root.IndexOf(":");
		if (!root.StartsWith("$") || colon < 2)
			return false;
		string id = root.Substring(1, colon - 1);
		array<string> addons = {};
		GameProject.GetLoadedAddons(addons);
		foreach (string addon : addons)
		{
			if (GameProject.GetAddonID(addon) == id)
				return true;
		}
		return false;
	}

	protected void Collect(ResourceName resourceName, string exactPath = "")
	{
		m_aPaths.Insert(exactPath);
		m_mNames.Set(exactPath, resourceName);
	}
}
