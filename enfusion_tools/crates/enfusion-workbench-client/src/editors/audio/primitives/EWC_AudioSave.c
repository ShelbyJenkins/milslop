class EWC_AudioSaveRequest : JsonApiStruct
{
	string action;
	string path;

	void EWC_AudioSaveRequest()
	{
		RegV("action");
		RegV("path");
	}
}

class EWC_AudioSaveResponse : JsonApiStruct
{
	string status;
	string code;
	bool saved;
	bool bound;

	void EWC_AudioSaveResponse()
	{
		RegV("status");
		RegV("code");
		RegV("saved");
		RegV("bound");
	}
}

class EWC_AudioSave : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_AudioSaveRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_AudioSaveRequest req = EWC_AudioSaveRequest.Cast(request);
		EWC_AudioSaveResponse resp = new EWC_AudioSaveResponse();
		if (req.action != "save" && req.action != "register-bind")
		{
			resp.status = "error";
			resp.code = "unknown-action";
			return resp;
		}

		AudioEditor audioEditor = Workbench.GetModule(AudioEditor);
		if (!audioEditor)
		{
			resp.status = "error";
			resp.code = "module-unavailable";
			return resp;
		}

		if (req.action == "save")
		{
			resp.saved = audioEditor.Save();
			resp.status = "ok";
			return resp;
		}

		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (!resourceManager)
		{
			resp.status = "error";
			resp.code = "resource-manager-unavailable";
			return resp;
		}
		if (!resourceManager.RegisterResourceFile(req.path, true))
		{
			resp.status = "error";
			resp.code = "register-rejected";
			return resp;
		}
		MetaFile metaFile = resourceManager.GetMetaFile(req.path);
		if (!metaFile)
		{
			resp.status = "error";
			resp.code = "resource-id-unavailable";
			return resp;
		}
		ResourceName resource = metaFile.GetResourceID();
		resp.bound = audioEditor.SetOpenedResource(resource);
		resp.status = "ok";
		return resp;
	}
}
