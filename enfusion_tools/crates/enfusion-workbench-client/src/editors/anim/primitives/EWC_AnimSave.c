class EWC_AnimSaveRequest : JsonApiStruct
{
	string action;
	string path;

	void EWC_AnimSaveRequest()
	{
		RegV("action");
		RegV("path");
	}
}

class EWC_AnimSaveResponse : JsonApiStruct
{
	string status;
	string code;
	bool saved;
	bool bound;

	void EWC_AnimSaveResponse()
	{
		RegV("status");
		RegV("code");
		RegV("saved");
		RegV("bound");
	}
}

class EWC_AnimSave : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_AnimSaveRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_AnimSaveRequest req = EWC_AnimSaveRequest.Cast(request);
		EWC_AnimSaveResponse resp = new EWC_AnimSaveResponse();
		if (req.action != "save" && req.action != "register-bind")
		{
			resp.status = "error";
			resp.code = "unknown-action";
			return resp;
		}

		AnimEditor animEditor = Workbench.GetModule(AnimEditor);
		if (!animEditor)
		{
			resp.status = "error";
			resp.code = "module-unavailable";
			return resp;
		}

		if (req.action == "save")
		{
			resp.saved = animEditor.Save();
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
		resp.bound = animEditor.SetOpenedResource(resource);
		resp.status = "ok";
		return resp;
	}
}
