class EWC_BehaviorSaveRequest : JsonApiStruct
{
	string action;
	string path;

	void EWC_BehaviorSaveRequest()
	{
		RegV("action");
		RegV("path");
	}
}

class EWC_BehaviorSaveResponse : JsonApiStruct
{
	string status;
	string code;
	bool saved;
	bool bound;
	string resourcePath;

	void EWC_BehaviorSaveResponse()
	{
		RegV("status");
		RegV("code");
		RegV("saved");
		RegV("bound");
		RegV("resourcePath");
	}
}

class EWC_BehaviorSave : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_BehaviorSaveRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_BehaviorSaveRequest req = EWC_BehaviorSaveRequest.Cast(request);
		EWC_BehaviorSaveResponse resp = new EWC_BehaviorSaveResponse();
		if (req.action != "save" && req.action != "register")
		{
			resp.status = "error";
			resp.code = "unknown-action";
			return resp;
		}

		BehaviorEditor behaviorEditor = Workbench.GetModule(BehaviorEditor);
		if (!behaviorEditor)
		{
			resp.status = "error";
			resp.code = "module-unavailable";
			return resp;
		}

		if (req.action == "save")
		{
			resp.saved = behaviorEditor.Save();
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
		resp.resourcePath = resource.GetPath();
		resp.status = "ok";
		return resp;
	}
}
