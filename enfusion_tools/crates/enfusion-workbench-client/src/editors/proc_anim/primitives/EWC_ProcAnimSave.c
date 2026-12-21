class EWC_ProcAnimSaveRequest : JsonApiStruct
{
	string action;
	string path;

	void EWC_ProcAnimSaveRequest()
	{
		RegV("action");
		RegV("path");
	}
}

class EWC_ProcAnimSaveResponse : JsonApiStruct
{
	string status;
	string code;
	bool saved;
	bool bound;

	void EWC_ProcAnimSaveResponse()
	{
		RegV("status");
		RegV("code");
		RegV("saved");
		RegV("bound");
	}
}

class EWC_ProcAnimSave : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ProcAnimSaveRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ProcAnimSaveRequest req = EWC_ProcAnimSaveRequest.Cast(request);
		EWC_ProcAnimSaveResponse resp = new EWC_ProcAnimSaveResponse();
		if (req.action != "save" && req.action != "register-bind")
		{
			resp.status = "error";
			resp.code = "unknown-action";
			return resp;
		}

		ProcAnimEditor procAnimEditor = Workbench.GetModule(ProcAnimEditor);
		if (!procAnimEditor)
		{
			resp.status = "error";
			resp.code = "module-unavailable";
			return resp;
		}

		if (req.action == "save")
		{
			resp.saved = procAnimEditor.Save();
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
		resp.bound = procAnimEditor.SetOpenedResource(resource);
		resp.status = "ok";
		return resp;
	}
}
