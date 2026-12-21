// Installed only in the CLI suite's scratch helper.
class DTF_LayerFixture : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new JsonApiStruct();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api = editor.GetApi();
		int scene = api.FindEntityByName("DTF_ParentMarker").GetSubScene();
		api.SetSubsceneFolderParent(scene, "Group/Child", "Group/Inner");
		return new JsonApiStruct();
	}
}
