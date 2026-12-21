/** Saves the document currently owned by one open allowlisted standalone editor. */
class EWC_ModSave : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ModSaveRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ModSaveRequest req = EWC_ModSaveRequest.Cast(request);
		EWC_ModSaveResponse resp = new EWC_ModSaveResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to look up.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		WBModuleDef module = Workbench.GetModule(moduleType);
		resp.moduleAvailable = module != null;
		// Save is an instance action, so an absent editor has nothing to invoke it on.
		if (!module)
			return resp;

		resp.nativeReturn = module.Save();
		return resp;
	}
}

class EWC_ModSaveRequest : JsonApiStruct
{
	string moduleName;

	void EWC_ModSaveRequest()
	{
		RegV("moduleName");
	}
}

class EWC_ModSaveResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool moduleAvailable;
	bool nativeReturn;

	void EWC_ModSaveResponse()
	{
		RegV("moduleTypeErr");
		RegV("moduleAvailable");
		RegV("nativeReturn");
	}
}
