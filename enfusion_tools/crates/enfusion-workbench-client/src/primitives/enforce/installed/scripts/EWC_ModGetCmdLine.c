/** Looks up one command-line argument on an open editor instance. */
class EWC_ModGetCmdLine : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ModGetCmdLineRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ModGetCmdLineRequest req =
			EWC_ModGetCmdLineRequest.Cast(request);
		EWC_ModGetCmdLineResponse resp =
			new EWC_ModGetCmdLineResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to look up.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		WBModuleDef module = Workbench.GetModule(moduleType);
		resp.moduleAvailable = module != null;
		// GetCmdLine is an instance query, so an absent editor has nothing to query.
		if (!module)
			return resp;

		resp.nativeReturn = module.GetCmdLine(req.name, resp.value);
		return resp;
	}
}

class EWC_ModGetCmdLineRequest : JsonApiStruct
{
	string moduleName;
	string name;

	void EWC_ModGetCmdLineRequest()
	{
		RegV("moduleName");
		RegV("name");
	}
}

class EWC_ModGetCmdLineResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool moduleAvailable;
	bool nativeReturn;
	string value;

	void EWC_ModGetCmdLineResponse()
	{
		RegV("moduleTypeErr");
		RegV("moduleAvailable");
		RegV("nativeReturn");
		RegV("value");
	}
}
