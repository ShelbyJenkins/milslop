/** Opens or selects one path or GGUID resource identifier in an open editor. */
class EWC_ModBind : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ModBindRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ModBindRequest req = EWC_ModBindRequest.Cast(request);
		EWC_ModBindResponse resp = new EWC_ModBindResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to look up.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		WBModuleDef module = Workbench.GetModule(moduleType);
		resp.moduleAvailable = module != null;
		// SetOpenedResource is an instance action, so an absent editor cannot bind a resource.
		if (!module)
			return resp;

		resp.nativeReturn = module.SetOpenedResource(req.resource);
		return resp;
	}
}

class EWC_ModBindRequest : JsonApiStruct
{
	string moduleName;
	string resource;

	void EWC_ModBindRequest()
	{
		RegV("moduleName");
		RegV("resource");
	}
}

class EWC_ModBindResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool moduleAvailable;
	bool nativeReturn;

	void EWC_ModBindResponse()
	{
		RegV("moduleTypeErr");
		RegV("moduleAvailable");
		RegV("nativeReturn");
	}
}
