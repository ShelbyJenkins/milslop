class EWC_WorldRead : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new JsonApiStruct();
	}

	protected WorldEditorAPI ReadApi(EWC_WorldEditResponse resp)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor)
		{
			resp.Refuse("module-unavailable", "The World Editor module is unavailable");
			return null;
		}
		WorldEditorAPI api = editor.GetApi();
		if (!api)
		{
			resp.Refuse("api-unavailable", "The World Editor has no API");
			return null;
		}
		if (!api.GetWorld())
		{
			resp.Refuse("no-world", "No World is open in the World Editor");
			return null;
		}
		return api;
	}

	// During Play the editor no longer answers for the edited World: its colliders, terrain and selection are gone.
	protected WorldEditorAPI ReadApiOutsidePlay(EWC_WorldEditResponse resp)
	{
		WorldEditorAPI api = ReadApi(resp);
		if (!api)
			return null;
		Game game = GetGame();
		if (!game)
		{
			resp.Refuse("game-unavailable", "Workbench cannot report its Play state");
			return null;
		}
		if (game.InPlayMode())
		{
			resp.Refuse("in-play-mode", "World Editor answers this only outside Play");
			return null;
		}
		return api;
	}
}
