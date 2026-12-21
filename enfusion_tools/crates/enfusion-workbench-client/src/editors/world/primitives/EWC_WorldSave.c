class EWC_WorldSaveRequest : JsonApiStruct
{
	string action;
	string path;
	int expectedRuntimeGeneration;
	string expectedWorldPath;
	string expectedResourceName;

	void EWC_WorldSaveRequest()
	{
		RegV("action");
		RegV("path");
		RegV("expectedRuntimeGeneration");
		RegV("expectedWorldPath");
		RegV("expectedResourceName");
	}
}

class EWC_WorldSaveResponse : JsonApiStruct
{
	string status;
	string code;
	bool saved;
	bool bound;

	void EWC_WorldSaveResponse()
	{
		RegV("status");
		RegV("code");
		RegV("saved");
		RegV("bound");
	}
}

class EWC_BoundWorldSaveResponse : EWC_Response
{
	bool dispatchAttempted;
	bool saveAccepted;

	void EWC_BoundWorldSaveResponse()
	{
		RegV("dispatchAttempted");
		RegV("saveAccepted");
	}

	void Fail(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

class EWC_WorldSave : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WorldSaveRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WorldSaveRequest req = EWC_WorldSaveRequest.Cast(request);
		if (req.action == "save-bound")
			return SaveBound(req);

		EWC_WorldSaveResponse resp = new EWC_WorldSaveResponse();
		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			resp.status = "error";
			resp.code = "module-unavailable";
			return resp;
		}

		if (req.action == "save")
		{
			resp.saved = worldEditor.Save();
			resp.status = "ok";
			return resp;
		}

		if (req.action == "save-unbound")
		{
			BaseContainer root = worldEditor.GetContainer(0);
			resp.saved = BaseContainerTools.SaveContainer(root, "", req.path);
			resp.status = "ok";
			return resp;
		}

		if (req.action == "register-bind")
		{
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
			if (!worldEditor.SetOpenedResource(resource))
			{
				resp.status = "error";
				resp.code = "bind-rejected";
				return resp;
			}

			resp.bound = true;
			resp.status = "ok";
			return resp;
		}

		resp.status = "error";
		resp.code = "unknown-action";
		return resp;
	}

	protected EWC_BoundWorldSaveResponse SaveBound(EWC_WorldSaveRequest req)
	{
		EWC_BoundWorldSaveResponse resp = new EWC_BoundWorldSaveResponse();
		if (req.expectedRuntimeGeneration == 0 || req.expectedRuntimeGeneration != EWC_Ping.s_RuntimeGeneration)
		{
			resp.Fail("stale-generation", "Saving a named world requires the current helper generation");
			return resp;
		}
		if (req.expectedWorldPath.IsEmpty() || req.expectedResourceName.IsEmpty())
		{
			resp.Fail("world-identity-required", "Saving requires the exact named World binding and registered resource");
			return resp;
		}
		Game game = GetGame();
		if (!game || game.InPlayMode())
		{
			resp.Fail("not-edit-mode", "Saving a named world requires Workbench edit mode");
			return resp;
		}
		EWC_SaveAllWorld before = new EWC_SaveAllWorld();
		if (!before.editor || !before.api || !before.hasWorld || before.path != req.expectedWorldPath)
		{
			resp.Fail("world-binding-changed", "The active World Editor binding could not be confirmed");
			return resp;
		}
		if (before.editor.IsPrefabEditMode())
		{
			resp.Fail("prefab-edit-mode", "Saving a prefab requires a separate action");
			return resp;
		}
		if (before.IsBusy())
		{
			resp.Fail("editor-busy", "The World Editor is editing or restoring an action");
			return resp;
		}

		string absolutePath;
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager || !Workbench.GetAbsolutePath(before.path, absolutePath, true))
		{
			resp.Fail("world-resource-unavailable", "The active world could not be resolved to a registered file");
			return resp;
		}
		MetaFile meta = manager.GetMetaFile(absolutePath);
		if (!meta)
		{
			resp.Fail("world-resource-unavailable", "The active world has no resource metadata");
			return resp;
		}
		string resourceName = meta.GetResourceID();
		resourceName.Replace("\\", "/");
		if (resourceName != req.expectedResourceName)
		{
			resp.Fail("world-resource-changed", "The active world's registered resource differs from the expected identity");
			return resp;
		}

		resp.dispatchAttempted = true;
		resp.saveAccepted = before.editor.Save();
		if (!resp.saveAccepted)
		{
			resp.Fail("world-save-rejected", "The World Editor rejected the named world save");
			return resp;
		}
		EWC_SaveAllWorld after = new EWC_SaveAllWorld();
		if (after.editor != before.editor || after.api != before.api || !after.hasWorld || after.path != before.path)
		{
			resp.Fail("world-binding-changed-after-dispatch", "The World Editor binding changed during save");
			return resp;
		}
		resp.status = "ok";
		return resp;
	}
}
