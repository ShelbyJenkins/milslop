//! Puts an MS_Removal on each selected entity the parent world placed, in the active layer
[WorkbenchPluginAttribute(name: "Remove at Runtime", description: "Removes each selected entity the parent world placed once the world is running, through an MS_Removal put on it in the active layer, and hides it here. Delete that MS_Removal to keep the entity.", shortcut: "Ctrl+Shift+R", wbModules: {"WorldEditor"}, category: "Mil Slop", awesomeFontCode: 0xF1F8)]
class MS_RemovalPlugin : WorldEditorPlugin
{
	protected static const ResourceName REMOVAL = "{7A576725538FE020}Prefabs/Authoring/MS_Removal.et";

	//------------------------------------------------------------------------------------------------
	override void Run()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor)
			api = editor.GetApi();

		if (!api || !api.GetWorld())
			return;

		string refused = Mark(api);
		if (!refused.IsEmpty())
			Workbench.Dialog("Remove at Runtime", refused);
	}

	//! Marks the selection and selects what it put down; what it could not mark, and why, it returns
	//------------------------------------------------------------------------------------------------
	static string Mark(notnull WorldEditorAPI api)
	{
		int subScene = api.GetCurrentSubScene();
		string layer = api.GetActiveSubsceneLayer(subScene);

		// a selected entity stands for the whole it belongs to, as a railing does for its deck
		array<IEntitySource> picked = {};
		for (int i = 0; i < api.GetSelectedEntitiesCount(); i++)
		{
			IEntitySource src = api.GetSelectedEntity(i);
			while (src && src.GetParent())
			{
				src = src.GetParent().ToEntitySource();
			}

			if (src && !picked.Contains(src))
				picked.Insert(src);
		}

		if (picked.IsEmpty())
			return "Select what the parent world placed, such as a bridge or a wall, and run this again.";

		string refused;
		array<IEntitySource> placed = {};
		array<ref ContainerIdPathEntry> noPath = {};
		api.BeginEntityAction("Remove at Runtime");
		foreach (IEntitySource src : picked)
		{
			IEntity target = api.SourceToEntity(src);
			if (!target)
				continue;

			if (src.GetSubScene() >= subScene)
			{
				refused += api.GetEntityNiceName(src) + " is this world's own, so delete it instead.\n";
				continue;
			}

			if (MS_RemovalEntity.Removing(target))
			{
				refused += api.GetEntityNiceName(src) + " is already removed at runtime.\n";
				continue;
			}

			string identity = MS_RemovalEntity.IdentityOf(target);
			IEntitySource removal = api.CreateEntity(REMOVAL, FreeName(api, identity), api.GetSubsceneLayerId(subScene, layer), null, target.GetOrigin(), vector.Zero);
			if (!removal)
			{
				refused += api.GetEntityNiceName(src) + " could not be marked in layer " + layer + ".\n";
				continue;
			}

			api.SetVariableValue(removal, noPath, "m_sTarget", identity);
			placed.Insert(removal);
		}

		api.EndEntityAction();

		if (!placed.IsEmpty())
		{
			api.ClearEntitySelection();
			foreach (IEntitySource removal : placed)
			{
				api.AddToEntitySelection(removal);
			}

			Print(string.Format("MS_RemovalPlugin: %1 marked to be removed at runtime, in layer %2", placed.Count(), layer), LogLevel.NORMAL);
		}

		return refused;
	}

	//! Remove_ and the name of the file the target comes from, numbered where that is taken
	//------------------------------------------------------------------------------------------------
	protected static string FreeName(notnull WorldEditorAPI api, string identity)
	{
		string name = "Remove_" + FilePath.StripExtension(FilePath.StripPath(identity));
		string free = name;
		int n = 2;
		while (api.FindEntityByName(free))
		{
			free = name + "_" + n;
			n++;
		}

		return free;
	}
}
