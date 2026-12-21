/**
 * EWC_Ping.c - Health check handler for the managed Workbench helper
 *
 * Returns status and current editor mode (edit vs game).
 * Called via NET API TCP protocol: APIFunc = "EWC_Ping"
 */

class EWC_PingRequest : JsonApiStruct
{
	void EWC_PingRequest()
	{
		// No request parameters needed for ping
	}
}

class EWC_PingResponse : EWC_Response
{
	string mode;
	string helperAddonId;
	string helperAddonGuid;
	string helperProtocolVersion;
	string helperSourceTag;
	int runtimeGeneration;

	void EWC_PingResponse()
	{
		RegV("mode");
		RegV("helperAddonId");
		RegV("helperAddonGuid");
		RegV("helperProtocolVersion");
		RegV("helperSourceTag");
		RegV("runtimeGeneration");
	}
}

class EWC_Ping : NetApiHandler
{
	// Seeded once per compiled script module. A changed value proves that a
	// restart, relaunch, or explicit reload replaced the handlers. Zero is
	// never reported.
	static int s_RuntimeGeneration;

	void EWC_Ping()
	{
		if (s_RuntimeGeneration == 0)
		{
			s_RuntimeGeneration = System.GetTickCount();
			if (s_RuntimeGeneration == 0)
				s_RuntimeGeneration = 1;
		}
	}

	override JsonApiStruct GetRequest()
	{
		return new EWC_PingRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_PingResponse resp = new EWC_PingResponse();
		resp.runtimeGeneration = s_RuntimeGeneration;
		resp.helperAddonId = EWC_HelperBuild.ADDON_ID;
		resp.helperAddonGuid = EWC_HelperBuild.ADDON_GUID;
		resp.helperProtocolVersion = EWC_HelperBuild.PROTOCOL_VERSION;
		resp.helperSourceTag = EWC_HelperBuild.SOURCE_TAG;

		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);
		if (!worldEditor)
		{
			resp.status = "ok";
			resp.mode = "no_world_editor";
			resp.message = "Reforger Workbench helper active (no WorldEditor module)";
			return resp;
		}

		// Play is authoritative and independent of API reachability (#33).
		// This used to read `mode` off GetApi() nullness, on the third-party
		// idiom that the editor API goes away during Play. Live-disproven on
		// build 24548213: hasApi stayed 1 across every cycle of a 10/10 Play
		// round-trip run, so `mode` reported "edit" throughout a live Play
		// session and the "game" branch was unreachable. GetGame().InPlayMode()
		// is the signal EWC_WorldBinding already uses and it reported
		// correctly on every one of those cycles.
		bool inPlayMode = false;
		Game game = GetGame();
		if (game)
			inPlayMode = game.InPlayMode();

		WorldEditorAPI api = worldEditor.GetApi();
		resp.status = "ok";
		if (inPlayMode)
		{
			resp.mode = "game";
			resp.message = "Reforger Workbench helper active (game mode)";
		}
		else if (api)
		{
			resp.mode = "edit";
			resp.message = "Reforger Workbench helper active";
		}
		else
		{
			resp.mode = "no_world_editor";
			resp.message = "Reforger Workbench helper active (no open World Editor document)";
		}

		return resp;
	}
}
