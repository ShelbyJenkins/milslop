/** Closes one open allowlisted standalone editor through its module instance. */
class EWC_ModClose : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ModCloseRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ModCloseRequest req = EWC_ModCloseRequest.Cast(request);
		EWC_ModCloseResponse resp = new EWC_ModCloseResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to look up.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		WBModuleDef module = Workbench.GetModule(moduleType);
		resp.moduleAvailable = module != null;
		// Close is an instance action, so an absent editor has nothing to invoke it on.
		if (!module)
			return resp;

		resp.nativeReturn = module.Close();
		return resp;
	}
}

class EWC_ModCloseRequest : JsonApiStruct
{
	string moduleName;

	void EWC_ModCloseRequest()
	{
		RegV("moduleName");
	}
}

class EWC_ModCloseResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool moduleAvailable;
	bool nativeReturn;

	void EWC_ModCloseResponse()
	{
		RegV("moduleTypeErr");
		RegV("moduleAvailable");
		RegV("nativeReturn");
	}
}
