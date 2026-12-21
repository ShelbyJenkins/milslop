class EWC_ParticleSaveRequest : JsonApiStruct
{
	string action;
	string path;

	void EWC_ParticleSaveRequest()
	{
		RegV("action");
		RegV("path");
	}
}

class EWC_ParticleSaveResponse : JsonApiStruct
{
	string status;
	string code;
	string message;
	bool saved;
	bool bound;

	void EWC_ParticleSaveResponse()
	{
		RegV("status");
		RegV("code");
		RegV("message");
		RegV("saved");
		RegV("bound");
	}
}

class EWC_ParticleSave : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ParticleSaveRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ParticleSaveRequest req = EWC_ParticleSaveRequest.Cast(request);
		EWC_ParticleSaveResponse resp = new EWC_ParticleSaveResponse();

		if (req.action != "save" && req.action != "bind" && req.action != "open-bind" && req.action != "register-bind")
		{
			resp.status = "error";
			resp.code = "unknown-action";
			resp.message = "valid actions: save, bind, open-bind, register-bind";
			return resp;
		}

		ParticleEditor particleEditor = Workbench.GetModule(ParticleEditor);
		if (req.action == "open-bind" && !particleEditor)
		{
			if (!Workbench.OpenModule(ParticleEditor))
			{
				resp.status = "error";
				resp.code = "module-unavailable";
				resp.message = "Workbench.OpenModule(ParticleEditor) failed";
				return resp;
			}
			particleEditor = Workbench.GetModule(ParticleEditor);
		}

		if (!particleEditor)
		{
			resp.status = "error";
			resp.code = "module-unavailable";
			resp.message = "Particle Editor is not open";
			return resp;
		}

		if (req.action == "save")
		{
			resp.saved = particleEditor.Save();
			resp.status = "ok";
			resp.message = "Particle Editor Save dispatched";
			return resp;
		}

		if (req.action == "register-bind")
		{
			ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
			if (!resourceManager)
			{
				resp.status = "error";
				resp.code = "resource-manager-unavailable";
				resp.message = "ResourceManager module not available";
				return resp;
			}
			if (!resourceManager.RegisterResourceFile(req.path, true))
			{
				resp.status = "error";
				resp.code = "register-rejected";
				resp.message = "RegisterResourceFile returned false for: " + req.path;
				return resp;
			}
			MetaFile metaFile = resourceManager.GetMetaFile(req.path);
			if (!metaFile)
			{
				resp.status = "error";
				resp.code = "resource-id-unavailable";
				resp.message = "GetMetaFile returned null for: " + req.path;
				return resp;
			}
			ResourceName resource = metaFile.GetResourceID();
			if (!particleEditor.SetOpenedResource(resource))
			{
				resp.status = "error";
				resp.code = "bind-rejected";
				resp.message = "ParticleEditor.SetOpenedResource returned false for: " + resource;
				return resp;
			}

			resp.bound = true;
			resp.status = "ok";
			resp.message = "Particle Editor registered and bound to: " + req.path;
			return resp;
		}

		if (req.path.IsEmpty())
		{
			resp.status = "error";
			resp.code = "path-required";
			resp.message = "bind requires a resource path";
			return resp;
		}
		if (!particleEditor.SetOpenedResource(req.path))
		{
			resp.status = "error";
			resp.code = "bind-rejected";
			resp.message = "ParticleEditor.SetOpenedResource returned false for: " + req.path;
			return resp;
		}

		resp.bound = true;
		resp.status = "ok";
		resp.message = "Particle Editor bound to: " + req.path;
		return resp;
	}
}
