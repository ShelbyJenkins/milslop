class EWC_ResourceRebuildRequest : EWC_ResourceSourceRequest
{
	string expectedRelativePath;
	string expectedAbsolutePath;
	string expectedResourceName;

	void EWC_ResourceRebuildRequest()
	{
		RegV("expectedRelativePath");
		RegV("expectedAbsolutePath");
		RegV("expectedResourceName");
	}
}

class EWC_ResourceRebuild : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ResourceRebuildRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ResourceRebuildRequest req = EWC_ResourceRebuildRequest.Cast(request);
		EWC_ResourceSourceResponse resp = new EWC_ResourceSourceResponse();
		ResourceManager manager = req.Bind(resp);
		string source;
		if (!manager || !req.ResolveSource(resp, req.expectedRelativePath, req.expectedAbsolutePath, true, source))
			return resp;
		MetaFile meta = manager.GetMetaFile(source);
		if (!meta)
		{
			resp.Fail("not-registered", "Register " + source + " with register-resource first");
			return resp;
		}
		ResourceName name = meta.GetResourceID();
		string model = FilePath.StripExtension(req.expectedRelativePath) + ".xob";
		if (!EWC_ResourceSourceRequest.MatchesResource(name, model) || name != req.expectedResourceName)
		{
			resp.Fail("registration-conflict", "The registered name for " + source + " does not match " + req.expectedResourceName);
			return resp;
		}
		manager.RebuildResourceFile(source, "PC", false);
		resp.status = "ok";
		return resp;
	}
}
