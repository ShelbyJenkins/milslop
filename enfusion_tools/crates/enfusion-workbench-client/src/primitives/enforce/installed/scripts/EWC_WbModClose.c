/** Closes one allowlisted standalone-editor module through Workbench. */
class EWC_WbModClose : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WbModCloseRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WbModCloseRequest req =
			EWC_WbModCloseRequest.Cast(request);
		EWC_WbModCloseResponse resp =
			new EWC_WbModCloseResponse();

		typename moduleType;
		EWC_ModTypeErr moduleTypeErr =
			EWC_ModType.Resolve(req.moduleName, moduleType);
		resp.moduleTypeErr = moduleTypeErr;
		// Resolution errors leave no safe, allowlisted editor type to close.
		if (moduleTypeErr != EWC_ModTypeErr.NONE)
			return resp;

		resp.nativeReturn = Workbench.CloseModule(moduleType);
		return resp;
	}
}

class EWC_WbModCloseRequest : JsonApiStruct
{
	string moduleName;

	void EWC_WbModCloseRequest()
	{
		RegV("moduleName");
	}
}

class EWC_WbModCloseResponse : JsonApiStruct
{
	int moduleTypeErr;
	bool nativeReturn;

	void EWC_WbModCloseResponse()
	{
		RegV("moduleTypeErr");
		RegV("nativeReturn");
	}
}
