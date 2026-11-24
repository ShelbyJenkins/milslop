// Copied into a temporary addon's WorkbenchGame scripts by the Python runner.
// Never included in the shipped TastyWax script modules.
[WorkbenchPluginAttribute(name: "Validate smoke palette generation", wbModules: {"ResourceManager"})]
class TW_SmokePaletteGenerationValidationPlugin : TW_StaticSmokePaletteGeneratorPlugin
{
	protected static const ResourceName RAINBOW = "{D9B4A1E62C73F850}Particles/RainbowVeil/RV_TWSmokeProfile_Master.ptc";
	protected static const ResourceName M18_NEAR = "{C640000000000205}Particles/Smoke/Grenades/M18/TW_Smoke_M18_Near.ptc";
	protected static const ResourceName M18_MAIN = "{C640000000000211}Particles/Smoke/Grenades/M18/TW_Smoke_M18_Main.ptc";
	protected static const ResourceName M18_FAR = "{C640000000000212}Particles/Smoke/Grenades/M18/TW_Smoke_M18_Far.ptc";
	protected static const ResourceName SMALL = "{DE95000000000011}Configs/PaletteValidation/Small.conf";
	protected static const ResourceName LARGE = "{DE95000000000012}Configs/PaletteValidation/Large.conf";
	protected static const ResourceName DRAFT = "{DE95000000000013}Configs/PaletteValidation/Draft.conf";
	protected bool m_bFailed;

	override void RunCommandline()
	{
		string phase;
		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		resourceManager.GetCmdLine("-validationPhase", phase);
		if (phase == "shrink" || phase == "grow" || phase == "publish")
		{
			CheckEditedDefinition(phase);
			Finish();
			return;
		}
		CheckTarget(RAINBOW, RAINBOW);
		CheckTarget("{DE95000000000001}Prefabs/PaletteValidation/Composition.et", RAINBOW);
		CheckTarget("{DE95000000000002}Prefabs/PaletteValidation/EmptyComposition.et", M18_MAIN);

		ref array<ref TW_SmokePaletteRequest> requests = {};
		string error;
		Check(ResolveRequestedPalettes("{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et", false, "", requests, error)
			&& requests.Count() == 2 && requests[0].Master == M18_MAIN && requests[1].Master == M18_FAR,
			"m18_prefab_selects_main_and_far_palettes");
		ref array<ref TW_SmokePaletteRequest> rdgRequests = {};
		Check(ResolveRequestedPalettes("{C643000000000004}Prefabs/Weapons/TW_Smoke_RDG2_ColorSelectable.et", false, "", rdgRequests, error)
			&& rdgRequests.Count() == 2 && rdgRequests[0].Master == M18_MAIN && rdgRequests[1].Master == M18_FAR,
			"rdg2_selects_main_and_far_palettes");
		if (requests.Count() == 2 && rdgRequests.Count() == 2)
		{
			foreach (int slot, TW_SmokePaletteRequest rdgRequest : rdgRequests)
				Check(rdgRequest.Master == requests[slot].Master && rdgRequest.Definition == requests[slot].Definition,
					"grenades_share_palette_pair_" + slot);
		}
		Check(!ResolveRequestedPalettes("", false, "", requests, error) && requests.IsEmpty(), "empty_target_is_not_global");
		ResourceName swatch = TW_ChromaticSmokeGeneratedResources.GetEffectResourceForGeneration(RAINBOW, 0);
		Check(!ResolveRequestedPalettes(swatch, false, "", requests, error) && requests.IsEmpty(), "swatch_is_not_a_master");
		Check(!ResolveRequestedPalettes(RAINBOW, false, "", requests, error)
			&& error.IndexOf("ambiguous_definition") >= 0 && requests.IsEmpty(), "ambiguous_master_requires_definition");
		Check(ResolveRequestedPalettes(RAINBOW, false, SMALL, requests, error)
			&& requests.Count() == 1 && requests[0].Definition == SMALL, "explicit_master_definition");
		Check(ResolveRequestedPalettes("{DE95000000000003}Prefabs/PaletteValidation/Small.et", false, "", requests, error)
			&& requests.Count() == 1 && requests[0].Definition == SMALL, "prefab_supplies_definition");

		// Explicit discovery must forget references removed earlier in a session.
		ResourceName stale = "{DE950000000000FF}Particles/Removed_Master.ptc";
		AddRequest(s_aKnownPalettes, stale, "");
		Check(ResolveRequestedPalettes("", true, "", requests, error), "explicit_global_scope");
		bool foundStale;
		int nearCount;
		int mainCount;
		int farCount;
		foreach (TW_SmokePaletteRequest request : requests)
		{
			foundStale = foundStale || request.Master == stale;
			if (request.Master == M18_NEAR)
				nearCount++;
			if (request.Master == M18_MAIN)
				mainCount++;
			if (request.Master == M18_FAR)
				farCount++;
		}
		Check(!foundStale, "global_scope_forgets_removed_references");
		Check(nearCount == 0 && mainCount == 1 && farCount == 1, "grenades_discover_only_main_and_far_palettes");
		requests.Clear();
		CollectAffectedPalettes(RAINBOW, "", requests);
		Check(requests.Count() == 3, "master_build_affects_three_unique_pairs");
		requests.Clear();
		CollectAffectedPalettes("", SMALL, requests);
		Check(requests.Count() == 1 && requests[0].Master == RAINBOW, "definition_build_is_scoped_and_deduplicated");
		CheckCatalogs();
		CheckConsumerIntegration();
		TW_PaletteEditorTargetDialog dialog = new TW_PaletteEditorTargetDialog();
		Check(dialog.m_rPublished == TW_PaletteEditorDraftFiles.CANONICAL
			&& dialog.m_rDraft == TW_PaletteEditorDraftFiles.DRAFT, "editor_defaults_preserve_existing_workflow");

		// These are real native serialization passes, not mocked comparisons.
		// Near remains generated although the grenades compose only Main and Far.
		CheckGeneration(M18_NEAR, "rebuilt=0 unchanged=713");
		CheckGeneration(M18_MAIN, "rebuilt=0 unchanged=713");
		CheckGeneration(M18_FAR, "rebuilt=0 unchanged=713");
		// The runner damages exactly one Rainbow Veil swatch before launching.
		CheckGeneration(RAINBOW, "rebuilt=1 unchanged=712");
		CheckGeneration(RAINBOW, "rebuilt=0 unchanged=713");
		CheckNewPalette(SMALL, 7);
		CheckNewPalette(LARGE, 51);
		Finish();
	}

	protected void Finish()
	{
		if (m_bFailed)
		{
			Print("TW_PALETTE_VALIDATION result=fail", LogLevel.ERROR);
			Workbench.Exit(1);
			return;
		}
		Print("TW_PALETTE_VALIDATION result=pass");
		Workbench.Exit(0);
	}

	// Optional Rainbow Veil checks are supplied by the runner when its external
	// dependency is available. They never ship in the production addon.
	protected void CheckConsumerIntegration() {}

	protected void CheckTarget(ResourceName target, ResourceName expected)
	{
		ref array<ref TW_SmokePaletteRequest> requests = {};
		string error;
		bool resolved = ResolveRequestedPalettes(target, false, TW_StaticSmokePalette.DEFINITION_RESOURCE, requests, error);
		Check(resolved && requests.Count() == 1 && requests[0].Master == expected, "target=" + target + " " + error);
	}

	protected void CheckCatalogs()
	{
		TW_StaticSmokePaletteCatalog small = TW_StaticSmokePalette.GetCatalog(SMALL);
		TW_StaticSmokePaletteCatalog large = TW_StaticSmokePalette.GetCatalog(LARGE);
		Check(small.GetResourceCount() == 7 && large.GetResourceCount() == 51
			&& TW_StaticSmokePalette.GetResourceCount() == 713, "independent_catalog_counts");
		Check(small.GetSaturationCount() == 1 && large.GetSaturationCount() == 2
			&& large.GetColorsPerHue() == 4, "independent_saturation_and_value_counts");
		Check(small == TW_StaticSmokePalette.GetCatalog(SMALL) && small != large, "cache_shared_only_within_definition");
		CheckRoundTrips(small);
		CheckRoundTrips(large);
		TW_StaticSmokeSelection selection = large.SelectClosest(0, 0, 0);
		TW_StaticSmokeHueRing ring = large.SelectHueRing(1, 0.5, 24);
		Check(selection && selection.IsValid() && selection.GetResourceIndex() == 50
			&& !small.IsValidIndex(selection.GetResourceIndex()), "selection_validates_in_own_catalog");
		Check(ring && ring.IsValid() && ring.GetHueCount() == 12
			&& ring.GetCatalog() == large && ring.GetName() == "S100_V50_H12", "ring_retains_own_catalog");
		TW_StaticSmokePalette.ResetCatalog(LARGE);
		Check(selection.IsValid() && ring.IsValid() && ring.GetName() == "S100_V50_H12"
			&& TW_StaticSmokePalette.GetCatalog(SMALL) == small
			&& TW_StaticSmokePalette.GetCatalog(LARGE) != large, "reset_preserves_snapshots_and_other_definitions");
		ResourceName legacy = TW_ChromaticSmokeGeneratedResources.GetEffectResource(RAINBOW, 0);
		Check(legacy == TW_ChromaticSmokeGeneratedResources.GetEffectResource(RAINBOW, 0, TW_StaticSmokePalette.DEFINITION_RESOURCE), "default_identity_compatibility");
		ResourceName first = TW_ChromaticSmokeGeneratedResources.GetEffectResource(RAINBOW, 0, SMALL);
		ResourceName second = TW_ChromaticSmokeGeneratedResources.GetEffectResource(RAINBOW, 0, LARGE);
		string firstText = first;
		string secondText = second;
		string legacyText = legacy;
		Check(firstText.Substring(0, 18) != secondText.Substring(0, 18)
			&& firstText.Substring(0, 18) != legacyText.Substring(0, 18)
			&& firstText.IndexOf("/Palette_DE95000000000011/") >= 0
			&& secondText.IndexOf("/Palette_DE95000000000012/") >= 0, "custom_paths_and_guids_do_not_collide");
		Check(TW_ChromaticSmokeGeneratedResources.GetEffectResource(RAINBOW, 7, SMALL).IsEmpty()
			&& !TW_ChromaticSmokeGeneratedResources.GetEffectResource(RAINBOW, 7, LARGE).IsEmpty(), "lookup_uses_profile_bounds");
	}

	protected void CheckRoundTrips(TW_StaticSmokePaletteCatalog catalog)
	{
		bool passed = true;
		for (int index = 0; index < catalog.GetResourceCount(); index++)
		{
			int red;
			int green;
			int blue;
			catalog.GetRGB255(index, red, green, blue);
			TW_StaticSmokeSelection selection = catalog.SelectClosest(red, green, blue);
			if (!selection || !selection.IsValid() || selection.GetResourceIndex() != index
				|| selection.GetCatalog() != catalog)
				passed = false;
		}
		Check(passed, "exact_color_round_trips definition=" + catalog.GetDefinitionResource());
	}

	protected void CheckNewPalette(ResourceName definitionResource, int count)
	{
		string details;
		Check(!GenerateForMaster(RAINBOW, details, definitionResource)
			&& details.IndexOf("palette_required") >= 0, "hook_cannot_create_unconfirmed_palette");
		s_bGenerating = true;
		bool generated = GenerateForMasterInternal(RAINBOW, true, details, definitionResource);
		s_bGenerating = false;
		Print("TW_PALETTE_VALIDATION generation " + details);
		Check(generated && details.IndexOf("registered=" + count) >= 0, "create_custom_palette definition=" + definitionResource);
	}

	protected void CheckEditedDefinition(string phase)
	{
		TW_StaticSmokePaletteDefinition manifest;
		string error;
		Check(LoadManifest(manifest, error, SMALL), "edited_manifest_load");
		if (!manifest)
			return;
		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		string absolute = SCR_PrefabHelper.GetResourceNameAbsolutePath(SMALL, true);
		if (phase == "shrink")
		{
			ref array<string> paths = {absolute};
			resourceManager.RebuildResourceFiles(paths, "PC");
			// Commandline startup runs before the normal editor plugin lifecycle.
			// Invoke the production callback with native metadata explicitly.
			OnBuildResource(absolute, "", resourceManager.GetMetaFile(absolute), null, null);
			Check(manifest.GetResourceCount() == 4, "shrunken_palette_count");
			CheckGenerationForDefinition(SMALL, "rebuilt=0 unchanged=4");
			ref array<ResourceName> masters = {RAINBOW};
			string cleanup = BuildCleanupReport(manifest, masters, SMALL);
			Check(cleanup.IndexOf("3 files") >= 0, "shrink_reports_only_own_three_stale_swatches");
			Check(LoadManifest(manifest, error, LARGE), "large_manifest_load");
			Check(BuildCleanupReport(manifest, masters, LARGE).IsEmpty(), "cleanup_leaves_other_definition_alone");
		}
		else if (phase == "grow")
		{
			Check(manifest.GetResourceCount() == 10, "grown_palette_count");
			string details;
			Check(!GenerateForMaster(RAINBOW, details, SMALL)
				&& details.IndexOf("palette_required") >= 0, "growth_needs_explicit_generation");
			s_bGenerating = true;
			bool generated = GenerateForMasterInternal(RAINBOW, true, details, SMALL);
			s_bGenerating = false;
			Check(generated && details.IndexOf("registered=3") >= 0, "growth_registers_only_new_indices");
		}
		else
		{
			TW_StaticSmokePaletteCatalog before = TW_StaticSmokePalette.GetCatalog(SMALL);
			Check(before.GetResourceCount() == 10, "publish_starts_with_old_catalog");
			string details;
			Check(TW_PaletteEditorDraftFiles.Copy(DRAFT, SMALL, details), "publish_chosen_draft " + details);
			OnBuildResource(absolute, "", resourceManager.GetMetaFile(absolute), null, null);
			Check(TW_StaticSmokePalette.GetResourceCount(SMALL) == 7
				&& TW_StaticSmokePalette.GetSaturationPercent(0, SMALL) == 80
				&& before.GetResourceCount() == 10, "publish_invalidates_only_target_catalog");
			CheckGenerationForDefinition(SMALL, "rebuilt=0 unchanged=7");
			Check(TW_PaletteEditorDraftFiles.Copy(SMALL, DRAFT, details), "reset_chosen_draft " + details);
			Check(!TW_PaletteEditorDraftFiles.Copy(SMALL, SMALL, details), "editor_rejects_same_source_and_target");
		}
		CheckGenerationForDefinition(LARGE, "rebuilt=0 unchanged=51");
	}

	protected void CheckGenerationForDefinition(ResourceName definitionResource, string expectedCounts)
	{
		string details;
		bool generated = GenerateForMaster(RAINBOW, details, definitionResource);
		Print("TW_PALETTE_VALIDATION generation " + details);
		Check(generated && details.IndexOf(expectedCounts) >= 0, "generation=" + definitionResource + " expected=" + expectedCounts);
	}

	protected void CheckGeneration(ResourceName master, string expectedCounts)
	{
		string details;
		bool generated = GenerateForMaster(master, details);
		Print("TW_PALETTE_VALIDATION generation " + details);
		Check(generated && details.IndexOf(expectedCounts) >= 0, "generation=" + master + " expected=" + expectedCounts);
	}

	protected void Check(bool passed, string label)
	{
		if (passed)
		{
			Print("TW_PALETTE_VALIDATION check=pass " + label);
			return;
		}
		m_bFailed = true;
		Print("TW_PALETTE_VALIDATION check=fail " + label, LogLevel.ERROR);
	}
}
