/** Registers one file with ResourceManager and optionally builds its runtime resource. */
class EWC_RmRegisterResourceFile : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_RmRegisterResourceFileRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_RmRegisterResourceFileRequest req =
			EWC_RmRegisterResourceFileRequest.Cast(request);
		EWC_RmRegisterResourceFileResponse resp =
			new EWC_RmRegisterResourceFileResponse();

		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		resp.resourceManagerAvailable = resourceManager != null;
		// RegisterResourceFile is an instance action, so an absent manager cannot register a file.
		if (!resourceManager)
			return resp;

		resp.nativeReturn = resourceManager.RegisterResourceFile(
			req.path,
			req.buildRuntimeResource
		);
		return resp;
	}
}

class EWC_RmRegisterResourceFileRequest : JsonApiStruct
{
	string path;
	bool buildRuntimeResource;

	void EWC_RmRegisterResourceFileRequest()
	{
		RegV("path");
		RegV("buildRuntimeResource");
	}
}

class EWC_RmRegisterResourceFileResponse : JsonApiStruct
{
	bool resourceManagerAvailable;
	bool nativeReturn;

	void EWC_RmRegisterResourceFileResponse()
	{
		RegV("resourceManagerAvailable");
		RegV("nativeReturn");
	}
}
