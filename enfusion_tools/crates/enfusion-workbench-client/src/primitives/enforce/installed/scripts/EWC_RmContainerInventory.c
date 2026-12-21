class EWC_RmContainerInventoryRequest : JsonApiStruct
{
	int expectedRuntimeGeneration;

	void EWC_RmContainerInventoryRequest()
	{
		RegV("expectedRuntimeGeneration");
	}
}

class EWC_RmContainerObservation : JsonApiStruct
{
	bool available;
	string resourceName;

	void EWC_RmContainerObservation()
	{
		RegV("available");
		RegV("resourceName");
	}
}

class EWC_RmContainerInventoryResponse : EWC_Response
{
	int runtimeGeneration;
	bool hasGame;
	bool inPlayMode;
	bool resourceManagerAvailable;
	int containerCount;
	ref array<ref EWC_RmContainerObservation> containers = {};

	void EWC_RmContainerInventoryResponse()
	{
		RegV("runtimeGeneration");
		RegV("hasGame");
		RegV("inPlayMode");
		RegV("resourceManagerAvailable");
		RegV("containerCount");
		RegV("containers");
	}
}

// Observes only containers exposed by WBModuleDef, whose API has no dirty-state query.
class EWC_RmContainerInventory : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_RmContainerInventoryRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_RmContainerInventoryRequest req = EWC_RmContainerInventoryRequest.Cast(request);
		EWC_RmContainerInventoryResponse resp = new EWC_RmContainerInventoryResponse();
		resp.runtimeGeneration = EWC_Ping.s_RuntimeGeneration;
		if (req.expectedRuntimeGeneration == 0 || req.expectedRuntimeGeneration != resp.runtimeGeneration)
		{
			resp.status = "error";
			resp.code = "stale-generation";
			resp.message = "Container observation requires the current helper generation";
			return resp;
		}

		Game game = GetGame();
		resp.hasGame = game != null;
		resp.inPlayMode = game && game.InPlayMode();
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		resp.resourceManagerAvailable = manager != null;
		resp.status = "ok";
		if (!manager)
			return resp;

		resp.containerCount = manager.GetNumContainers();
		if (resp.containerCount < 0)
		{
			resp.status = "error";
			resp.code = "container-count-unavailable";
			resp.message = "The Resource Manager did not report a valid container count";
			return resp;
		}
		for (int index = 0; index < resp.containerCount; index++)
		{
			BaseContainer container = manager.GetContainer(index);
			EWC_RmContainerObservation entry = new EWC_RmContainerObservation();
			entry.available = container != null;
			if (container)
				entry.resourceName = container.GetResourceName();
			resp.containers.Insert(entry);
		}
		return resp;
	}
}
