class EWC_ResourcePathRequest : JsonApiStruct
{
	ref array<string> resources = {};

	void EWC_ResourcePathRequest()
	{
		RegV("resources");
	}
}

class EWC_ResourcePathResponse : EWC_Response
{
	ref array<string> paths = {};

	void EWC_ResourcePathResponse()
	{
		RegV("paths");
	}
}

// Names the file on disk behind each resource. A packed resource has none.
class EWC_ResourcePath : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ResourcePathRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ResourcePathRequest req = EWC_ResourcePathRequest.Cast(request);
		EWC_ResourcePathResponse resp = new EWC_ResourcePathResponse();
		foreach (string resource : req.resources)
		{
			ResourceName name = resource;
			string path;
			if (!Workbench.GetAbsolutePath(name.GetPath(), path, true))
				path = string.Empty;
			resp.paths.Insert(path);
		}
		resp.status = "ok";
		return resp;
	}
}
