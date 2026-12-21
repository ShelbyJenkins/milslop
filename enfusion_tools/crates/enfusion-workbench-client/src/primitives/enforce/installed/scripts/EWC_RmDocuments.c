class EWC_RmDocumentsRequest : JsonApiStruct
{
	string action;

	void EWC_RmDocumentsRequest()
	{
		RegV("action");
	}
}

class EWC_RmDocumentsResponse : EWC_Response
{
	ref array<ResourceName> resources = {};

	void EWC_RmDocumentsResponse()
	{
		RegV("resources");
	}

	void Refuse(string reason, string detail)
	{
		status = "error";
		code = reason;
		message = detail;
	}
}

// Acts on the document in the Resource Manager's selected tab, which no module API names or saves.
class EWC_RmDocuments : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_RmDocumentsRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_RmDocumentsRequest req = EWC_RmDocumentsRequest.Cast(request);
		EWC_RmDocumentsResponse resp = new EWC_RmDocumentsResponse();
		Game game = GetGame();
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager || !game || game.InPlayMode())
		{
			resp.Refuse("not-in-edit-session", "Resource Manager documents require Workbench outside Play");
			return resp;
		}

		array<string> menu = {};
		if (req.action == "locate")
		{
			menu.Insert("Edit");
			menu.Insert("Locate File in Resource Browser");
		}
		else if (req.action == "save")
		{
			menu.Insert("File");
			menu.Insert("Save");
		}
		if (menu.IsEmpty())
		{
			resp.Refuse("unknown-action", "The document helper locates or saves the selected document");
			return resp;
		}
		if (!manager.ExecuteAction(menu, true))
		{
			resp.Refuse("action-rejected", "Resource Manager refused " + menu[0] + " > " + menu[1]);
			return resp;
		}
		// Locating a document selects its file in the Resource Browser.
		if (req.action == "locate")
			manager.GetResourceBrowserSelection(resp.resources.Insert, false);
		resp.status = "ok";
		return resp;
	}
}
