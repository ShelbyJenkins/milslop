// Generate one palette per (member master, color definition) pair. Composition
// members share outputs only when both resources match. Build hooks refresh
// existing outputs; explicit runs confirm creation and show the file budget.
// Stale outputs are reported within the selected pair for manual removal.

class TW_SmokePaletteRequest
{
	ResourceName Master;
	ResourceName Definition;

	void TW_SmokePaletteRequest(ResourceName master, ResourceName definitionResource)
	{
		Master = master;
		Definition = TW_StaticSmokePalette.NormalizeDefinition(definitionResource);
	}
}

class TW_SmokePaletteConfirmDialog
{
	[ButtonAttribute("Build", true)]
	bool Build()
	{
		return true;
	}

	[ButtonAttribute("Cancel")]
	bool Cancel()
	{
		return false;
	}
}

class TW_SmokePaletteScopeDialog : TW_SmokePaletteConfirmDialog
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Master PTC or consumer prefab whose palettes should be generated.", "ptc et")]
	ResourceName m_rTarget;

	[Attribute("", UIWidgets.ResourceNamePicker, "Color definition for a master PTC target. Empty uses its sole discovered definition, or the default when unused. Required when that master has several definitions. Prefab targets use their own assignment.", "conf")]
	ResourceName m_rPaletteDefinition;

	[Attribute("0", UIWidgets.CheckBox, "Refresh every discovered master/definition pair instead of the target.")]
	bool m_bAllDiscovered;
}

[WorkbenchPluginAttribute(
	name: "Generate Chromatic Smoke Palettes",
	description: "Generate the palettes for a chosen master or consumer prefab; optionally refresh all discovered members.",
	wbModules: {"ResourceManager", "WorldEditor", "ScriptEditor"},
	category: "TastyWax")]
class TW_StaticSmokePaletteGeneratorPlugin : ResourceManagerPlugin
{
	protected static const string COMPONENT_TYPE = "TW_ChromaticSmokeEmitterComponent";
	protected static const string MASTER_PROPERTY = "m_rReferenceParticleEffect";
	protected static const string PALETTE_PROPERTY = "m_rPaletteDefinition";
	protected static const string MEMBERS_PROPERTY = "m_aReferenceParticleEffects";
	protected static const string SCRATCH_EFFECT_PATH = "$profile:tw-generation-scratch.ptc";
	protected static const int PROMPT_MAX_ITEMS = 12;
	protected static bool s_bGenerating;
	protected static bool s_bRestartRequired;
	protected static ref array<ref TW_SmokePaletteRequest> s_aKnownPalettes = {};

	override void Run()
	{
		if (s_bGenerating)
			return;
		s_bGenerating = true;
		RunInteractive();
		s_bGenerating = false;
	}

	protected void RunInteractive()
	{
		TW_SmokePaletteScopeDialog scope = new TW_SmokePaletteScopeDialog();
		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		ref array<ResourceName> selection = {};
		if (resourceManager)
			resourceManager.GetResourceBrowserSelection(selection.Insert);
		if (selection.Count() == 1)
			scope.m_rTarget = selection[0];
		if (Workbench.ScriptDialog("Chromatic smoke palette target",
			"Choose a master PTC or consumer prefab. Prefabs supply their color definition; master targets can select one explicitly.", scope) != 1)
			return;

		ref array<ref TW_SmokePaletteRequest> requests = {};
		string error;
		if (!ResolveRequestedPalettes(scope.m_rTarget, scope.m_bAllDiscovered,
			scope.m_rPaletteDefinition, requests, error))
		{
			Workbench.Dialog("Chromatic smoke generation failed", "No files were written.", error);
			return;
		}

		int totalFiles;
		int newPalettes;
		string prompt = "Requested master / color-definition pairs:\n";
		foreach (int index, TW_SmokePaletteRequest request : requests)
		{
			TW_StaticSmokePaletteDefinition manifest;
			if (!LoadManifest(manifest, error, request.Definition))
			{
				Workbench.Dialog("Chromatic smoke generation failed", "No files were written.", error);
				return;
			}
			totalFiles += GetEffectCount(manifest);
			if (!OutputsAreComplete(request.Master, manifest, request.Definition))
				newPalettes++;
			if (index < PROMPT_MAX_ITEMS)
				prompt += "\n" + request.Master + "\n  " + request.Definition
					+ " (" + manifest.GetResourceCount() + " colors)\n";
		}
		if (requests.Count() > PROMPT_MAX_ITEMS)
			prompt += "\nAdditional pairs: " + (requests.Count() - PROMPT_MAX_ITEMS);
		prompt += "\nPalettes: " + requests.Count() + "; incomplete/new: " + newPalettes
			+ "; total effect files: " + totalFiles + ". Unchanged files are skipped.";
		TW_SmokePaletteConfirmDialog confirmation = new TW_SmokePaletteConfirmDialog();
		if (Workbench.ScriptDialog("Build chromatic smoke palettes", prompt, confirmation) != 1)
			return;

		s_bRestartRequired = false;
		string batchDetails;
		string cleanupReport;
		foreach (TW_SmokePaletteRequest request : requests)
		{
			string details;
			if (!GenerateForMasterInternal(request.Master, true, details, request.Definition))
			{
				Print("TW_CHROMATIC_SMOKE_GENERATOR result=fail " + details, LogLevel.ERROR);
				Workbench.Dialog("Chromatic smoke generation failed",
					"Generation stopped partway through. Run the generator again to finish.", details);
				return;
			}
			Print("TW_CHROMATIC_SMOKE_GENERATOR result=pass " + details);
			batchDetails += details + "\n";
			TW_StaticSmokePaletteDefinition manifest;
			if (LoadManifest(manifest, error, request.Definition))
			{
				ref array<ResourceName> masters = {request.Master};
				string cleanup = BuildCleanupReport(manifest, masters, request.Definition);
				if (!cleanup.IsEmpty())
					cleanupReport += "\n" + cleanup;
			}
		}
		string summary = "palettes=" + requests.Count() + " totalFiles=" + totalFiles;
		string dialogBody = "Generated palettes are up to date.";
		if (s_bRestartRequired)
			dialogBody += " Restart Workbench to register newly created resources.";
		Workbench.Dialog("Chromatic smoke palettes generated",
			dialogBody + cleanupReport, summary + "\n" + batchDetails);
	}

	protected void AddRequest(notnull array<ref TW_SmokePaletteRequest> requests,
		ResourceName master, ResourceName definitionResource)
	{
		if (master.IsEmpty())
			return;
		string definitionKey = TW_StaticSmokePalette.DefinitionKey(definitionResource);
		foreach (TW_SmokePaletteRequest request : requests)
		{
			if (request.Master == master
				&& TW_StaticSmokePalette.DefinitionKey(request.Definition) == definitionKey)
				return;
		}
		requests.Insert(new TW_SmokePaletteRequest(master, definitionResource));
	}

	protected bool ResolveRequestedPalettes(ResourceName target, bool allDiscovered,
		ResourceName definitionResource, notnull array<ref TW_SmokePaletteRequest> requests,
		out string error)
	{
		error = "";
		requests.Clear();
		if (allDiscovered)
		{
			DiscoverKnownPalettes();
			foreach (TW_SmokePaletteRequest known : s_aKnownPalettes)
				AddRequest(requests, known.Master, known.Definition);
			if (!requests.IsEmpty())
				return true;
			error = "reason=no_palettes";
			return false;
		}
		string path;
		if (!TW_SmokeGenerationIO.GetResourcePath(target, path))
		{
			error = "reason=missing_target";
			return false;
		}
		path.Replace("\\", "/");
		path.ToLower();
		if (TW_SmokeGenerationIO.EndsWith(path, ".et") && FindComponentPalettes(target, requests))
			return true;
		if (TW_SmokeGenerationIO.EndsWith(path, ".ptc") && path.IndexOf("/generated/") < 0)
		{
			if (!definitionResource.IsEmpty())
			{
				AddRequest(requests, target, definitionResource);
				return true;
			}
			CollectAffectedPalettes(target, "", requests);
			if (requests.Count() > 1)
			{
				requests.Clear();
				error = "reason=ambiguous_definition action=choose_palette_definition master=" + target;
				return false;
			}
			if (requests.IsEmpty())
				AddRequest(requests, target, "");
			return true;
		}
		error = "reason=invalid_target target=" + target;
		return false;
	}

	override void RunCommandline()
	{
		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (!resourceManager)
			return;
		string autoClose;
		string prefabPath;
		string masterPath;
		string definitionPath;
		string createNewPalettes;
		string allDiscovered;
		resourceManager.GetCmdLine("-autoclose", autoClose);
		resourceManager.GetCmdLine("-prefab", prefabPath);
		resourceManager.GetCmdLine("-master", masterPath);
		resourceManager.GetCmdLine("-palette", definitionPath);
		// -create=1 also builds palettes that do not exist yet, as the menu does
		// after its confirmation; without it the command line only refreshes.
		resourceManager.GetCmdLine("-create", createNewPalettes);
		resourceManager.GetCmdLine("-all", allDiscovered);
		ResourceName target = masterPath;
		if (!prefabPath.IsEmpty())
		{
			target = "";
			string prefabAbsolute;
			if (TW_SmokeGenerationIO.ResolveAbsolute(prefabPath, prefabAbsolute))
				target = Workbench.GetResourceName(prefabAbsolute);
		}
		ref array<ref TW_SmokePaletteRequest> requests = {};
		string error;
		if (!ResolveRequestedPalettes(target, allDiscovered == "1", definitionPath, requests, error))
		{
			Print("TW_CHROMATIC_SMOKE_GENERATOR result=fail " + error, LogLevel.ERROR);
			ExitCommandline(autoClose, 1);
			return;
		}
		int exitCode;
		if (!RefreshPalettes(requests, "commandline", createNewPalettes == "1"))
			exitCode = 1;
		ExitCommandline(autoClose, exitCode);
	}

	protected void ExitCommandline(string autoClose, int exitCode)
	{
		if (autoClose == "1")
			Workbench.Exit(exitCode);
	}

	override BuildResourceContext OnBuildResource(string absSrcFileName,
		string absDestFileName, BaseContainer metaFile,
		BaseContainer configuration, GeneratedResources generatedResources)
	{
		if (s_bGenerating)
			return null;
		string source = absSrcFileName;
		source.Replace("\\", "/");
		source.ToLower();
		ResourceName changed;
		if (!metaFile || !metaFile.Get("Name", changed) || changed.IsEmpty())
			return null;
		ref array<ref TW_SmokePaletteRequest> requests = {};
		if (TW_SmokeGenerationIO.EndsWith(source, ".et"))
			FindComponentPalettes(changed, requests);
		else if (TW_SmokeGenerationIO.EndsWith(source, ".ptc") && source.IndexOf("/generated/") < 0)
			CollectAffectedPalettes(changed, "", requests);
		else if (TW_SmokeGenerationIO.EndsWith(source, ".conf"))
		{
			// Unrelated config builds must not scan every consumer prefab.
			Resource configResource = BaseContainerTools.LoadContainer(changed);
			if (!configResource || !configResource.IsValid() || !configResource.GetResource())
				return null;
			BaseContainer container = configResource.GetResource().ToBaseContainer();
			if (!container)
				return null;
			typename configType = container.GetClassName().ToType();
			if (!configType || !configType.IsInherited(TW_StaticSmokePaletteDefinition))
				return null;
			TW_StaticSmokePalette.ResetCatalog(changed);
			CollectAffectedPalettes("", changed, requests);
		}
		if (!requests.IsEmpty())
			RefreshPalettes(requests, "resource_build");
		return null;
	}

	protected bool RefreshPalettes(notnull array<ref TW_SmokePaletteRequest> requests,
		string trigger, bool allowNewPalettes = false)
	{
		bool result = true;
		foreach (TW_SmokePaletteRequest request : requests)
		{
			string details;
			if (GenerateForMaster(request.Master, details, request.Definition, allowNewPalettes))
				Print("TW_CHROMATIC_SMOKE_GENERATOR result=pass trigger=" + trigger + " " + details);
			else
			{
				Print("TW_CHROMATIC_SMOKE_GENERATOR result=fail trigger=" + trigger + " " + details, LogLevel.ERROR);
				result = false;
			}
		}
		return result;
	}

	protected bool FindComponentPalettes(ResourceName prefab,
		notnull array<ref TW_SmokePaletteRequest> requests)
	{
		Resource prefabResource = Resource.Load(prefab);
		if (!prefabResource || !prefabResource.IsValid())
			return false;
		IEntityComponentSource component = SCR_BaseContainerTools.FindComponentSource(prefabResource, COMPONENT_TYPE);
		if (!component)
			return false;
		ResourceName definitionResource;
		component.Get(PALETTE_PROPERTY, definitionResource);
		ref array<ResourceName> masters = {};
		if (!FindComponentMasters(prefab, masters))
			return false;
		foreach (ResourceName master : masters)
			AddRequest(requests, master, definitionResource);
		return true;
	}

	protected bool FindComponentMasters(ResourceName prefab, notnull array<ResourceName> masters)
	{
		Resource prefabResource = Resource.Load(prefab);
		if (!prefabResource || !prefabResource.IsValid())
			return false;
		IEntityComponentSource component = SCR_BaseContainerTools.FindComponentSource(prefabResource, COMPONENT_TYPE);
		if (!component)
			return false;

		// Match ResolveComposition at runtime: non-empty members override the
		// legacy single reference, which may still be inherited from a parent.
		bool found = false;
		ref array<ResourceName> members = {};
		if (component.Get(MEMBERS_PROPERTY, members) && members)
		{
			foreach (ResourceName member : members)
			{
				if (member.IsEmpty())
					continue;
				found = true;
				if (masters.Find(member) < 0)
					masters.Insert(member);
			}
		}
		if (found)
			return true;
		ResourceName master;
		if (!component.Get(MASTER_PROPERTY, master) || master.IsEmpty())
			return false;
		if (masters.Find(master) < 0)
			masters.Insert(master);
		return true;
	}

	protected void DiscoverKnownPalettes()
	{
		// Rebuild the inventory: removed or overridden assignments must vanish.
		s_aKnownPalettes.Clear();
		map<int, ref array<ResourceName>> prefabGroups = SCR_PrefabHelper.GetPrefabs();
		if (!prefabGroups)
			return;
		foreach (int addonIndex, array<ResourceName> prefabs : prefabGroups)
		{
			foreach (ResourceName prefab : prefabs)
				FindComponentPalettes(prefab, s_aKnownPalettes);
		}
	}

	// An empty filter means any resource on that axis. Definition matching uses
	// GUID identity, just like generated paths and the runtime catalog cache.
	protected void CollectAffectedPalettes(ResourceName master, ResourceName definitionResource,
		notnull array<ref TW_SmokePaletteRequest> requests)
	{
		DiscoverKnownPalettes();
		foreach (TW_SmokePaletteRequest request : s_aKnownPalettes)
		{
			if (!master.IsEmpty() && request.Master != master)
				continue;
			if (!definitionResource.IsEmpty()
				&& TW_StaticSmokePalette.DefinitionKey(request.Definition) != TW_StaticSmokePalette.DefinitionKey(definitionResource))
				continue;
			AddRequest(requests, request.Master, request.Definition);
		}
	}

	// Hook and commandline entry point: refreshes an existing palette, but a
	// member without one fails the call instead of being silently built. The
	// explicit menu run, after user confirmation, and a command line run with
	// -create=1 create new palettes; the build hook only refreshes.
	protected bool GenerateForMaster(ResourceName master, out string details,
		ResourceName definitionResource = "", bool allowNewPalettes = false)
	{
		if (s_bGenerating)
		{
			details = "reason=already_generating master=" + master;
			return false;
		}
		s_bGenerating = true;
		bool result = GenerateForMasterInternal(master, allowNewPalettes, details, definitionResource);
		s_bGenerating = false;
		return result;
	}

	// Regeneration is always content-driven: every swatch shell is serialized
	// in memory and compared against the existing file, so calling this for an
	// already-converged member costs one comparison pass and rebuilds nothing.
	protected bool GenerateForMasterInternal(ResourceName master,
		bool allowNewPalettes, out string details, ResourceName definitionResource = "")
	{
		definitionResource = TW_StaticSmokePalette.NormalizeDefinition(definitionResource);

		string masterAbsolute;
		string outputAbsolute;
		string profileName;
		if (!ResolveMasterLayout(master, masterAbsolute, outputAbsolute, profileName, definitionResource))
		{
			details = "reason=master_layout master=" + master;
			return false;
		}

		TW_StaticSmokePaletteDefinition manifest;
		string manifestError;
		if (!LoadManifest(manifest, manifestError, definitionResource))
		{
			details = manifestError;
			return false;
		}
		if (!ValidateManifest(manifest))
		{
			details = "reason=palette_contract";
			return false;
		}
		int expectedCount = GetEffectCount(manifest);

		if (!allowNewPalettes && !OutputsAreComplete(master, manifest, definitionResource))
		{
			details = "reason=palette_required master=" + master;
			details = details + " action=run_workbench_plugin plugin=\"TastyWax > Generate Chromatic Smoke Palettes\"";
			return false;
		}

		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (!resourceManager)
		{
			details = "reason=resource_manager";
			return false;
		}
		// Custom palettes add a definition directory under the existing Generated root.
		int parentSlash = outputAbsolute.LastIndexOf("/");
		FileIO.MakeDirectory(outputAbsolute.Substring(0, parentSlash));
		FileIO.MakeDirectory(outputAbsolute);

		ref array<string> registerPaths = {};
		ref array<string> rebuildPaths = {};
		int generatedCount;
		int unchangedCount;
		string effectsError;
		bool generated = GenerateEffects(resourceManager, manifest, master, masterAbsolute,
			outputAbsolute, registerPaths, rebuildPaths, generatedCount,
			unchangedCount, effectsError, definitionResource);
		FileIO.DeleteFile(SCRATCH_EFFECT_PATH);
		// Finish the successful part even when a later swatch fails. Otherwise
		// a retry sees these sources as unchanged and skips their rebuilds.
		if (!rebuildPaths.IsEmpty())
			resourceManager.RebuildResourceFiles(rebuildPaths, "PC");
		if (!registerPaths.IsEmpty())
			s_bRestartRequired = true;
		string batchSummary = " definition=" + definitionResource + " resources=" + generatedCount.ToString()
			+ " registered=" + registerPaths.Count().ToString()
			+ " rebuilt=" + rebuildPaths.Count().ToString()
			+ " unchanged=" + unchangedCount.ToString();
		if (s_bRestartRequired)
			batchSummary = batchSummary + " restart_required=true";
		if (!generated)
		{
			details = effectsError + " master=" + master + batchSummary;
			return false;
		}
		if (generatedCount != expectedCount)
		{
			details = "reason=effect_count master=" + master;
			return false;
		}
		if (registerPaths.Count() + rebuildPaths.Count() + unchangedCount != expectedCount)
		{
			details = "reason=output_batch_count master=" + master;
			return false;
		}
		if (!registerPaths.IsEmpty())
		{
			details = "changed=true master=" + master + batchSummary;
			return true;
		}
		if (!OutputsAreComplete(master, manifest, definitionResource))
		{
			details = "reason=output_incomplete master=" + master;
			return false;
		}
		if (rebuildPaths.IsEmpty())
		{
			details = "changed=false master=" + master + batchSummary;
			return true;
		}
		details = "changed=true master=" + master + batchSummary;
		return true;
	}

	protected bool GenerateEffects(ResourceManager resourceManager,
		TW_StaticSmokePaletteDefinition manifest, ResourceName master,
		string masterAbsolute, string outputAbsolute,
		notnull array<string> registerPaths,
		notnull array<string> rebuildPaths, out int generatedCount,
		out int unchangedCount, out string error, ResourceName definitionResource = "")
	{
		generatedCount = 0;
		unchangedCount = 0;
		error = "";

		// Scratch file outside the addon tree: each effect is serialized here
		// first and only written over the registered output when the content
		// actually differs, so runtime-only member edits rebuild nothing. The
		// $profile: filesystem path is passed through unresolved because the
		// container serializer and FileIO both understand it directly.
		// Finish the pass before retrying failed saves. Immediate retries can
		// all hit the same temporary file lock within a single millisecond.
		ref array<int> pendingIndices = {};
		for (int index = 0; index < manifest.GetResourceCount(); index += TW_ChromaticSmokeGeneratedResources.COLORS_PER_EFFECT)
			pendingIndices.Insert(index);
		for (int pass = 1; pass <= 3; pass++)
		{
			ref array<int> failedIndices = {};
			foreach (int resourceIndex : pendingIndices)
			{
				ref array<ref Resource> colorSources = {};
				BaseContainer effect = BuildEffect(master, manifest, resourceIndex, colorSources, error);
				if (!effect)
					return false;

				ResourceName effectResource = GetEffectResource(master, manifest,
					resourceIndex, definitionResource);
				string effectPath;
				if (!TW_SmokeGenerationIO.GetResourcePath(effectResource, effectPath))
				{
					error = "reason=swatch_identity index=" + resourceIndex.ToString();
					return false;
				}
				int lastSlash = effectPath.LastIndexOf("/");
				string fileName = effectPath.Substring(lastSlash + 1,
					effectPath.Length() - lastSlash - 1);
				bool unchanged;
				if (!TW_SmokeGenerationIO.SaveGeneratedResource(resourceManager, effect,
					masterAbsolute, outputAbsolute + "/" + fileName,
					SCRATCH_EFFECT_PATH, effectResource,
					registerPaths, rebuildPaths, unchanged))
				{
					error = "reason=swatch_save index=" + resourceIndex.ToString()
						+ " output=" + outputAbsolute + "/" + fileName;
					failedIndices.Insert(resourceIndex);
					continue;
				}
				if (unchanged)
					unchangedCount++;
				generatedCount++;
			}
			if (failedIndices.IsEmpty())
			{
				if (pass > 1)
					PrintFormat("TW_CHROMATIC_SMOKE_GENERATOR event=swatch_saves_recovered master=%1 pass=%2", master, pass);
				error = "";
				return true;
			}
			PrintFormat("TW_CHROMATIC_SMOKE_GENERATOR event=swatch_save_pass_failed master=%1 pass=%2 remaining=%3",
				master, pass, failedIndices.Count(), level: LogLevel.WARNING);
			pendingIndices = failedIndices;
		}
		error = error + " failed=" + pendingIndices.Count().ToString();
		return false;
	}

	// The effect for the colors starting at firstColor. Each color is its own
	// load of the master, held in colorSources until the effect is saved, and
	// its copy of master emitter E sits at color * emitterCount + E so runtime
	// replay can map by index. Physics puffs use a multi-emitter member to
	// carry an attached emitter and a trail; fixed-position consumers refuse
	// such members at runtime.
	//
	// Every emitter is projected down to its compile-time shell: parameters
	// the capability registry marks runtime-replayable are restored from the
	// member's runtime profile instead of being serialized. Each is baked with
	// no births and already finished, so only the color the runtime replays a
	// profile onto emits and the rest never simulate.
	protected BaseContainer BuildEffect(ResourceName master,
		TW_StaticSmokePaletteDefinition manifest, int firstColor,
		notnull array<ref Resource> colorSources, out string error)
	{
		ref array<string> strippedProperties = {};
		TW_SmokeParameterRegistry.GetGeneratedStrippedProperties(strippedProperties);
		int colorEnd = Math.Min(firstColor + TW_ChromaticSmokeGeneratedResources.COLORS_PER_EFFECT,
			manifest.GetResourceCount());
		BaseContainer effect;
		BaseContainerList effectEmitters;
		for (int resourceIndex = firstColor; resourceIndex < colorEnd; resourceIndex++)
		{
			Resource colorSource = BaseContainerTools.LoadContainer(master);
			BaseContainer colorEffect;
			if (colorSource && colorSource.IsValid() && colorSource.GetResource())
				colorEffect = colorSource.GetResource().ToBaseContainer();
			if (!colorEffect)
			{
				error = "reason=master_load";
				return null;
			}
			colorSources.Insert(colorSource);
			BaseContainerList emitters = colorEffect.GetObjectArray("Emitters");
			if (!emitters || emitters.Count() < 1)
			{
				error = "reason=master_emitters";
				return null;
			}
			if (!effect)
			{
				effect = colorEffect;
				// A loaded list refuses inserts; this handle to it accepts them.
				effectEmitters = effect.SetObjectArray("Emitters");
				emitters = effectEmitters;
			}

			float hueDegrees;
			int saturation;
			int value;
			if (!manifest.GetResourceHsv(resourceIndex, hueDegrees,
				saturation, value))
			{
				error = "reason=palette_resource index=" + resourceIndex.ToString();
				return null;
			}
			int red;
			int green;
			int blue;
			TW_StaticSmokePalette.CalculateRgb255(
				hueDegrees,
				saturation,
				value,
				red,
				green,
				blue
			);
			ref array<float> colorCurve = {0.0, red / 255.0, green / 255.0, blue / 255.0, 1.0, red / 255.0, green / 255.0, blue / 255.0};
			int emitterCount = emitters.Count();
			for (int emitterIndex = 0; emitterIndex < emitterCount; emitterIndex++)
			{
				BaseContainer emitter = emitters.Get(emitterIndex);
				foreach (string strippedProperty : strippedProperties)
					emitter.ClearVariable(strippedProperty);
				emitter.SetName(emitter.GetName()
					+ TW_ChromaticSmokeGeneratedResources.EMITTER_COLOR_SUFFIX
					+ (resourceIndex - firstColor).ToString());
				if (!emitter.Set("BirthRate", 0.0) || !emitter.Set("EmittingTime", 0.0)
					|| !emitter.Set("Repeat", false) || !emitter.Set("Color", colorCurve)
					|| (emitters != effectEmitters && !effectEmitters.Insert(emitter)))
				{
					error = "reason=emitter_write index=" + resourceIndex.ToString()
						+ " emitter=" + emitterIndex.ToString();
					return null;
				}
			}
		}
		return effect;
	}

	// Report only stale indices owned by this pair, never sibling masters or definitions.
	protected string BuildCleanupReport(TW_StaticSmokePaletteDefinition manifest,
		notnull array<ResourceName> masters, ResourceName definitionResource = "")
	{
		int expectedCount = manifest.GetResourceCount();
		int staleCount;
		string staleExample = "";
		foreach (ResourceName master : masters)
		{
			string masterAbsolute;
			string outputAbsolute;
			string profileName;
			if (!ResolveMasterLayout(master, masterAbsolute, outputAbsolute, profileName, definitionResource))
				continue;
			array<string> generatedFiles =
				SCR_FileIOHelper.FindFiles(outputAbsolute, ".ptc");
			if (!generatedFiles)
				continue;
			foreach (string generatedFile : generatedFiles)
			{
				string normalized = generatedFile;
				normalized.Replace("\\", "/");
				int directoryEnd = normalized.LastIndexOf("/");
				if (directoryEnd < 0 || !TW_SmokeGenerationIO.PathsEqual(
					normalized.Substring(0, directoryEnd), outputAbsolute))
					continue;
				int swatchIndex = ParseSwatchIndex(normalized, profileName);
				if (swatchIndex < 0)
					continue;
				if (swatchIndex < expectedCount
					&& swatchIndex % TW_ChromaticSmokeGeneratedResources.COLORS_PER_EFFECT == 0)
					continue;
				staleCount++;
				if (staleExample.IsEmpty())
					staleExample = normalized;
				PrintFormat(
					"TW_CHROMATIC_SMOKE_GENERATOR event=stale_swatch file=%1",
					normalized,
					level: LogLevel.WARNING
				);
			}
		}
		if (staleCount == 0)
			return "";
		return "Stale generated swatches found: " + staleCount.ToString()
			+ " files outside the current palette (see log lines event=stale_swatch), e.g. "
			+ staleExample
			+ ". Script cannot delete addon files; remove them manually in Resource Manager.";
	}

	// Returns the first color index of a generated effect file name, or -1
	// when the file does not match <profile>_C####.ptc.
	protected int ParseSwatchIndex(string normalizedPath, string profileName)
	{
		int lastSlash = normalizedPath.LastIndexOf("/");
		string fileName = normalizedPath.Substring(lastSlash + 1,
			normalizedPath.Length() - lastSlash - 1);
		string prefix = profileName + "_C";
		if (fileName.Length() != prefix.Length() + 8)
			return -1;
		if (fileName.Substring(0, prefix.Length()) != prefix)
			return -1;
		if (fileName.Substring(fileName.Length() - 4, 4) != ".ptc")
			return -1;
		string digits = fileName.Substring(prefix.Length(), 4);
		for (int index = 0; index < digits.Length(); index++)
		{
			if ("0123456789".IndexOf(digits.Substring(index, 1)) < 0)
				return -1;
		}
		return digits.ToInt();
	}

	protected bool OutputsAreComplete(ResourceName master, TW_StaticSmokePaletteDefinition manifest, ResourceName definitionResource = "")
	{
		int expectedCount = manifest.GetResourceCount();
		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (!resourceManager)
			return false;
		string masterAbsolute;
		string outputAbsolute;
		string profileName;
		if (!ResolveMasterLayout(master, masterAbsolute, outputAbsolute, profileName, definitionResource))
			return false;
		for (int index = 0; index < expectedCount; index += TW_ChromaticSmokeGeneratedResources.COLORS_PER_EFFECT)
		{
			ResourceName effectResource = GetEffectResource(master, manifest, index, definitionResource);
			string effectPath;
			if (!TW_SmokeGenerationIO.GetResourcePath(effectResource, effectPath))
				return false;
			int lastSlash = effectPath.LastIndexOf("/");
			string fileName = effectPath.Substring(lastSlash + 1,
				effectPath.Length() - lastSlash - 1);
			MetaFile effectMeta = resourceManager.GetMetaFile(
				outputAbsolute + "/" + fileName);
			ResourceName actualEffect;
			if (!effectMeta || !effectMeta.Get("Name", actualEffect)
				|| actualEffect != effectResource)
				return false;
		}
		return true;
	}

	protected int GetEffectCount(TW_StaticSmokePaletteDefinition manifest)
	{
		int perEffect = TW_ChromaticSmokeGeneratedResources.COLORS_PER_EFFECT;
		return (manifest.GetResourceCount() + perEffect - 1) / perEffect;
	}

	protected ResourceName GetEffectResource(ResourceName master,
		TW_StaticSmokePaletteDefinition manifest, int resourceIndex, ResourceName definitionResource = "")
	{
		if (!manifest || resourceIndex < 0
			|| resourceIndex >= manifest.GetResourceCount())
		{
			return "";
		}
		return TW_ChromaticSmokeGeneratedResources.GetEffectResourceForGeneration(
			master,
			resourceIndex, definitionResource
		);
	}

	protected bool ResolveMasterLayout(ResourceName master, out string masterAbsolute, out string outputAbsolute, out string profileName, ResourceName definitionResource = "")
	{
		masterAbsolute = "";
		outputAbsolute = "";
		profileName = "";
		if (master.IsEmpty())
			return false;
		masterAbsolute = SCR_PrefabHelper.GetResourceNameAbsolutePath(master, true);
		if (masterAbsolute.IsEmpty())
			return false;
		masterAbsolute.Replace("\\", "/");
		string masterPath;
		string masterDirectory;
		string generatedDirectory;
		if (!TW_ChromaticSmokeGeneratedResources.GetLayout(master, masterPath, masterDirectory, profileName, generatedDirectory, definitionResource))
			return false;
		int lastSlash = masterAbsolute.LastIndexOf("/");
		if (lastSlash < 0)
			return false;
		outputAbsolute = masterAbsolute.Substring(0, lastSlash)
			+ generatedDirectory.Substring(masterDirectory.Length(), generatedDirectory.Length() - masterDirectory.Length());
		return true;
	}

	protected bool LoadManifest(out TW_StaticSmokePaletteDefinition manifest, out string error, ResourceName definitionResource = "")
	{
		error = "";
		definitionResource = TW_StaticSmokePalette.NormalizeDefinition(definitionResource);
		string reason;
		TW_StaticSmokePaletteDefinition loadedManifest =
			TW_StaticSmokePaletteDefinition.Load(
			definitionResource,
			reason
		);
		manifest = loadedManifest;
		if (!manifest)
		{
			error = "reason=palette_load stage=" + reason
				+ " resource=" + definitionResource;
			return false;
		}
		return true;
	}

	protected bool ValidateManifest(TW_StaticSmokePaletteDefinition manifest)
	{
		string reason;
		if (manifest && manifest.Validate(reason))
			return true;
		Print("TW_CHROMATIC_SMOKE_GENERATOR event=palette_invalid reason=" + reason,
			LogLevel.ERROR);
		return false;
	}

}
