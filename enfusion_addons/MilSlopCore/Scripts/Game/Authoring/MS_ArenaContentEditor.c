#ifdef WORKBENCH
// Editor hooks shared by Game metadata and the Workbench exporter.
class MS_ArenaContentEditor
{
	protected static IEntitySource s_ReplicationExportSource;

	// These overrides are serialized from a temporary clone that is then
	// deleted. Recreating it between writes needlessly reinitializes native
	// model-switching components with an already modified visual object.
	static bool ConfigureExportReplication(WorldEditorAPI api, IEntitySource source, int component)
	{
		s_ReplicationExportSource = source;
		bool configured = api.SetVariableValue(source, {new ContainerIdPathEntry("components", component)}, "Enabled", "1")
			&& api.SetVariableValue(source, {new ContainerIdPathEntry("components", component)}, "Rpl State Override", "Runtime");
		s_ReplicationExportSource = null;
		return configured;
	}

	static bool IsExportReplicationChange(IEntitySource source, string key)
	{
		return s_ReplicationExportSource && source == s_ReplicationExportSource
			&& (key == "Enabled" || key == "Rpl State Override");
	}
}

modded class RplComponentClass
{
	static override bool _WB_OnKeyChanged(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc,
		string key, BaseContainerList ownerContainers, IEntitySource parent)
	{
		if (MS_ArenaContentEditor.IsExportReplicationChange(entSrc, key))
			return true;
		return super._WB_OnKeyChanged(api, compSrc, entSrc, key, ownerContainers, parent);
	}
}

modded class MS_ArenaAutoContentComponentClass
{
	static override bool _WB_OnKeyChanged(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc,
		string key, BaseContainerList ownerContainers, IEntitySource parent)
	{
		// The reference is editor bookkeeping. Updating it needs no live
		// component reconstruction during the export's edit action.
		if (key == "m_rSnapshot")
			return true;
		return super._WB_OnKeyChanged(api, compSrc, entSrc, key, ownerContainers, parent);
	}

}
#endif
