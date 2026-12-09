class TW_PaletteEditorDraftFiles
{
	static const ResourceName DRAFT =
		"{C66B000000000001}Configs/Authoring/TW_PaletteEditorDraft.conf";
	static const ResourceName CANONICAL =
		"{C662000000000001}Configs/TW_StaticSmokePalette.conf";
	protected static const ResourceName AMBIENT =
		"{A0801741DC4A7002}Configs/Smoke/TW_AmbientSmokePalette.conf";

	static bool Copy(ResourceName source, ResourceName target,
		out string details)
	{
		details = "";
		if (TW_StaticSmokePalette.DefinitionKey(target) == TW_StaticSmokePalette.DefinitionKey(AMBIENT))
		{
			details = "reason=fixed_ambient_palette";
			return false;
		}
		if (TW_StaticSmokePalette.DefinitionKey(source) == TW_StaticSmokePalette.DefinitionKey(target))
		{
			details = "reason=same_source_and_target";
			return false;
		}
		// A destination must already be a palette resource with its own GUID.
		// Copy only its contents, preserving that identity and its consumers.
		// Its current contents are not validated: a draft that fails
		// validation is exactly what a reset has to be able to replace.
		Resource targetResource = BaseContainerTools.LoadContainer(target);
		BaseContainer targetContainer;
		if (targetResource && targetResource.IsValid()
			&& targetResource.GetResource())
		{
			targetContainer = targetResource.GetResource().ToBaseContainer();
		}
		if (!targetContainer || !TW_StaticSmokePaletteDefinition.Cast(
			BaseContainerTools.CreateInstanceFromContainer(targetContainer)))
		{
			details = "reason=target_palette resource=" + target;
			return false;
		}
		// Release the pre-save contents before this file is saved and rebuilt.
		targetContainer = null;
		targetResource = null;
		Resource sourceResource = BaseContainerTools.LoadContainer(source);
		BaseContainer sourceContainer;
		if (sourceResource && sourceResource.IsValid()
			&& sourceResource.GetResource())
		{
			sourceContainer = sourceResource.GetResource().ToBaseContainer();
		}
		if (!sourceContainer)
		{
			details = "reason=source resource=" + source;
			return false;
		}

		TW_StaticSmokePaletteDefinition definition;
		string validationReason;
		definition = TW_StaticSmokePaletteDefinition.Cast(
			BaseContainerTools.CreateInstanceFromContainer(sourceContainer));
		if (!definition || !definition.Validate(validationReason))
		{
			details = "reason=validation_" + validationReason;
			return false;
		}

		string targetPath =
			SCR_PrefabHelper.GetResourceNameAbsolutePath(target, true);
		if (targetPath.IsEmpty())
		{
			details = "reason=target resource=" + target;
			return false;
		}
		targetPath.Replace("\\", "/");
		if (!BaseContainerTools.SaveContainer(sourceContainer,
			ResourceName.Empty, targetPath))
		{
			details = "reason=save path=" + targetPath;
			return false;
		}

		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (!resourceManager)
		{
			details = "reason=resource_manager";
			return false;
		}
		ref array<string> paths = {targetPath};
		resourceManager.RebuildResourceFiles(paths, "PC");
		TW_StaticSmokePalette.ResetCatalog(target);
		details = "target=" + target + " baseHues=" + definition.GetHueCount()
			+ " variants=" + definition.GetVariantCount()
			+ " chromatic=" + definition.GetChromaticResourceCount()
			+ " neutrals=" + definition.GetNeutralCount()
			+ " colors=" + definition.GetResourceCount();
		return true;
	}
}

class TW_PaletteEditorTargetDialog
{
	[Attribute("{C662000000000001}Configs/TW_StaticSmokePalette.conf", UIWidgets.ResourceNamePicker, "Published palette definition used by the intended consumers.", "conf")]
	ResourceName m_rPublished;

	[Attribute("{C66B000000000001}Configs/Authoring/TW_PaletteEditorDraft.conf", UIWidgets.ResourceNamePicker, "Editable draft definition. Set the color wheel's definition picker to this same resource for preview.", "conf")]
	ResourceName m_rDraft;

	void TW_PaletteEditorTargetDialog()
	{
		m_rPublished = TW_PaletteEditorDraftFiles.CANONICAL;
		m_rDraft = TW_PaletteEditorDraftFiles.DRAFT;
	}

	[ButtonAttribute("Apply", true)]
	bool Apply() { return true; }

	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }
}

[WorkbenchPluginAttribute(
	name: "Publish Palette Editor Draft",
	description: "Copies a chosen draft into its published definition and refreshes only consumers of that definition.",
	wbModules: {"ResourceManager", "WorldEditor", "ConfigEditor"},
	category: "TastyWax/Palette Editor")]
class TW_PublishPaletteEditorDraftPlugin : WorkbenchPlugin
{
	override void Run()
	{
		TW_PaletteEditorTargetDialog target = new TW_PaletteEditorTargetDialog();
		if (Workbench.ScriptDialog("Publish palette draft",
			"Replace the chosen published definition with the draft. Only consumers assigned to that definition will be refreshed.", target) != 1)
			return;
		string details;
		if (TW_PaletteEditorDraftFiles.Copy(
			target.m_rDraft, target.m_rPublished, details))
		{
			Print("TW_PALETTE_EDITOR event=published " + details);
			Workbench.Dialog("Palette draft published",
				"The selected published palette was updated.", details);
			return;
		}
		Print("TW_PALETTE_EDITOR event=publish_failed " + details,
			LogLevel.ERROR);
		Workbench.Dialog("Palette publish failed", details);
	}
}

[WorkbenchPluginAttribute(
	name: "Reset Palette Editor Draft",
	description: "Replaces a chosen draft with its published palette definition.",
	wbModules: {"ResourceManager", "WorldEditor", "ConfigEditor"},
	category: "TastyWax/Palette Editor")]
class TW_ResetPaletteEditorDraftPlugin : WorkbenchPlugin
{
	override void Run()
	{
		TW_PaletteEditorTargetDialog target = new TW_PaletteEditorTargetDialog();
		if (Workbench.ScriptDialog("Reset palette draft",
			"Replace the chosen draft with the published definition. Preview this draft using the color wheel's definition picker.", target) != 1)
			return;
		string details;
		if (TW_PaletteEditorDraftFiles.Copy(
			target.m_rPublished, target.m_rDraft, details))
		{
			Print("TW_PALETTE_EDITOR event=draft_reset " + details);
			Workbench.Dialog("Palette draft reset",
				"The selected draft now matches its published palette.", details);
			return;
		}
		Print("TW_PALETTE_EDITOR event=draft_reset_failed " + details,
			LogLevel.ERROR);
		Workbench.Dialog("Palette draft reset failed", details);
	}
}
