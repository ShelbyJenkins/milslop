class EWC_ScriptOwnersRequest : JsonApiStruct
{
	ref array<string> files = {};

	void EWC_ScriptOwnersRequest()
	{
		RegV("files");
	}
}

class EWC_ScriptOwnersResponse : EWC_Response
{
	ref array<string> owners = {};

	void EWC_ScriptOwnersResponse()
	{
		RegV("owners");
	}
}

class EWC_ScriptOwners : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_ScriptOwnersRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ScriptOwnersRequest req = EWC_ScriptOwnersRequest.Cast(request);
		EWC_ScriptOwnersResponse resp = new EWC_ScriptOwnersResponse();
		array<string> loaded = {};
		GameProject.GetLoadedAddons(loaded);
		map<string, string> byFile = new map<string, string>();
		foreach (string file : req.files)
		{
			string owner;
			if (!byFile.Find(file, owner))
			{
				owner = Owner(file, loaded);
				byFile.Set(file, owner);
			}
			resp.owners.Insert(owner);
		}

		resp.status = "ok";
		return resp;
	}

	protected string Owner(string file, array<string> loaded)
	{
		string qualifier = FilePath.FileSystemNameFromFileName(file);
		string owner;
		foreach (string guid : loaded)
		{
			string id = GameProject.GetAddonID(guid);
			if (!qualifier.IsEmpty())
			{
				if (qualifier != id && qualifier != guid)
					continue;
			}
			else if (!FileIO.FileExists("$" + id + ":" + file))
				continue;

			if (!owner.IsEmpty())
				return string.Empty;
			owner = guid;
		}
		return owner;
	}
}
