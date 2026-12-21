/** Executes one menu action on an open allowlisted standalone editor. */
class EWC_ModExecuteAction : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ModExecuteActionRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ModExecuteActionRequest req =
			EWC_ModExecuteActionRequest.Cast(request);
		EWC_ModExecuteActionResponse resp =
			new EWC_ModExecuteActionResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to look up.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		WBModuleDef module = Workbench.GetModule(moduleType);
		resp.moduleAvailable = module != null;
		// ExecuteAction is an instance action, so an absent editor has nothing to invoke it on.
		if (!module)
			return resp;

		resp.nativeReturn = module.ExecuteAction(req.menuPath, req.keepFocus);
		return resp;
	}
}

class EWC_ModExecuteActionRequest : JsonApiStruct
{
	string moduleName;
	ref array<string> menuPath = new array<string>();
	bool keepFocus;

	void EWC_ModExecuteActionRequest()
	{
		RegV("moduleName");
		RegV("menuPath");
		RegV("keepFocus");
	}
}

class EWC_ModExecuteActionResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool moduleAvailable;
	bool nativeReturn;

	void EWC_ModExecuteActionResponse()
	{
		RegV("moduleTypeErr");
		RegV("moduleAvailable");
		RegV("nativeReturn");
	}
}
