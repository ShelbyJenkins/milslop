/** Returns the number of containers exposed by one open editor instance. */
class EWC_ModGetNumContainers : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ModGetNumContainersRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ModGetNumContainersRequest req =
			EWC_ModGetNumContainersRequest.Cast(request);
		EWC_ModGetNumContainersResponse resp =
			new EWC_ModGetNumContainersResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to look up.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		WBModuleDef module = Workbench.GetModule(moduleType);
		resp.moduleAvailable = module != null;
		// GetNumContainers is an instance query, so an absent editor has nothing to query.
		if (!module)
			return resp;

		resp.containerCount = module.GetNumContainers();
		return resp;
	}
}

class EWC_ModGetNumContainersRequest : JsonApiStruct
{
	string moduleName;

	void EWC_ModGetNumContainersRequest()
	{
		RegV("moduleName");
	}
}

class EWC_ModGetNumContainersResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool moduleAvailable;
	int containerCount;

	void EWC_ModGetNumContainersResponse()
	{
		RegV("moduleTypeErr");
		RegV("moduleAvailable");
		RegV("containerCount");
	}
}
