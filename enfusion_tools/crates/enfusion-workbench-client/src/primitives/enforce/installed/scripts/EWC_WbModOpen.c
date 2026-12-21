/** Opens one allowlisted standalone-editor module. */
class EWC_WbModOpen : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WbModOpenRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WbModOpenRequest req = EWC_WbModOpenRequest.Cast(request);
		EWC_WbModOpenResponse resp = new EWC_WbModOpenResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to open.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		resp.nativeReturn = Workbench.OpenModule(moduleType);
		return resp;
	}
}

class EWC_WbModOpenRequest : JsonApiStruct
{
	string moduleName;

	void EWC_WbModOpenRequest()
	{
		RegV("moduleName");
	}
}

class EWC_WbModOpenResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool nativeReturn;

	void EWC_WbModOpenResponse()
	{
		RegV("moduleTypeErr");
		RegV("nativeReturn");
	}
}
