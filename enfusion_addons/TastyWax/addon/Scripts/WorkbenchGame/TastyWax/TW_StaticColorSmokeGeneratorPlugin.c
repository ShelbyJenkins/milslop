// Bake fixed-color effects from TW_StaticColorSmokeManifest configs.
// Palette manifests expand one source template into all catalog colors,
// several colors to an effect file.

[WorkbenchPluginAttribute(
	name: "Generate Static Color Smokes",
	description: "Bake every static-color smoke request declared by the project's TW_StaticColorSmokeManifest configs.",
	wbModules: {"ResourceManager", "WorldEditor", "ScriptEditor"},
	category: "TastyWax")]
class TW_StaticColorSmokeGeneratorPlugin : ResourceManagerPlugin
{
	protected static const string DISCOVERY_TOKEN = "StaticColorSmoke";
	protected static const string SCRATCH_EFFECT_PATH = "$profile:tw-static-color-scratch.ptc";
	protected static bool s_bGenerating;
	protected ref array<ResourceName> m_aDiscoveredManifests = {};
	protected bool m_bRestartRequired;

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
		DiscoverManifests();
		if (m_aDiscoveredManifests.IsEmpty())
		{
			Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass reason=no_manifests");
			Workbench.Dialog("Static color smokes",
				"No " + DISCOVERY_TOKEN + " manifest config was discovered.", "");
			return;
		}

		m_bRestartRequired = false;
		int requestTotal;
		string batchDetails = "";
		foreach (ResourceName manifest : m_aDiscoveredManifests)
		{
			string details;
			int requestCount;
			if (!GenerateForManifest(manifest, requestCount, details))
			{
				Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=fail " + details,
					LogLevel.ERROR);
				Workbench.Dialog("Static color smoke generation failed",
					"Generation stopped partway through. Successfully saved effects were queued for rebuild. Run the generator again to finish.",
					details);
				return;
			}
			Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass " + details);
			batchDetails = batchDetails + details + "\n";
			requestTotal = requestTotal + requestCount;
		}

		string summary = "manifests=" + m_aDiscoveredManifests.Count().ToString()
			+ " requests=" + requestTotal.ToString();
		Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass " + summary);
		string dialogBody = "Every discovered static-color smoke manifest was processed.";
		if (m_bRestartRequired)
			dialogBody = "New resources were created. Restart Workbench once so Resource Manager registers their final deterministic identities.";
		Workbench.Dialog("Static color smokes generated", dialogBody,
			summary + "\n" + batchDetails);
	}

	override void RunCommandline()
	{
		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (!resourceManager)
			return;
		string autoClose;
		resourceManager.GetCmdLine("-autoclose", autoClose);

		s_bGenerating = true;
		m_bRestartRequired = false;
		string manifestArgument;
		resourceManager.GetCmdLine("-manifest", manifestArgument);
		if (!manifestArgument.IsEmpty())
		{
			ResourceName manifest = manifestArgument;
			string details;
			int requestCount;
			bool result = GenerateForManifest(manifest, requestCount, details);
			s_bGenerating = false;
			if (result)
				Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass " + details);
			else
				Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=fail " + details,
					LogLevel.ERROR);
			ExitCommandline(autoClose, BoolToExitCode(result));
			return;
		}

		DiscoverManifests();
		if (m_aDiscoveredManifests.IsEmpty())
		{
			s_bGenerating = false;
			Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass reason=no_manifests");
			ExitCommandline(autoClose, 0);
			return;
		}
		foreach (ResourceName discovered : m_aDiscoveredManifests)
		{
			string manifestDetails;
			int manifestRequests;
			if (!GenerateForManifest(discovered, manifestRequests, manifestDetails))
			{
				s_bGenerating = false;
				Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=fail " + manifestDetails,
					LogLevel.ERROR);
				ExitCommandline(autoClose, 1);
				return;
			}
			Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass " + manifestDetails);
		}
		s_bGenerating = false;
		Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass manifests="
			+ m_aDiscoveredManifests.Count().ToString());
		ExitCommandline(autoClose, 0);
	}

	protected int BoolToExitCode(bool result)
	{
		if (result)
			return 0;
		return 1;
	}

	protected void ExitCommandline(string autoClose, int exitCode)
	{
		if (autoClose == "1")
			Workbench.Exit(exitCode);
	}

	// A saved manifest regenerates its own outputs. Source master edits are
	// picked up by the explicit menu run; keeping the build hook scoped to
	// manifest files keeps every unrelated resource build free of manifest
	// discovery work.
	override BuildResourceContext OnBuildResource(string absSrcFileName,
		string absDestFileName, BaseContainer metaFile,
		BaseContainer configuration, GeneratedResources generatedResources)
	{
		if (s_bGenerating)
			return null;

		string source = absSrcFileName;
		source.Replace("\\", "/");
		if (!TW_SmokeGenerationIO.EndsWith(source, ".conf")
			|| source.IndexOf(DISCOVERY_TOKEN) < 0)
			return null;

		// A commandline plugin run generates explicitly and cannot write into
		// the addon tree anyway; running generation from inside the startup
		// resource import deadlocks the CLI Workbench.
		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (resourceManager)
		{
			string commandlinePlugin;
			resourceManager.GetCmdLine("-plugin", commandlinePlugin);
			if (!commandlinePlugin.IsEmpty())
				return null;
		}
		ResourceName manifest;
		if (!metaFile || !metaFile.Get("Name", manifest) || manifest.IsEmpty())
			return null;

		s_bGenerating = true;
		string details;
		int requestCount;
		bool result = GenerateForManifest(manifest, requestCount, details);
		s_bGenerating = false;
		if (result)
			Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=pass trigger=manifest_build " + details);
		else
			Print("TW_STATIC_COLOR_SMOKE_GENERATOR result=fail trigger=manifest_build " + details,
				LogLevel.ERROR);
		return null;
	}

	protected void DiscoverManifests()
	{
		m_aDiscoveredManifests.Clear();
		SearchResourcesFilter filter = new SearchResourcesFilter();
		filter.fileExtensions = {"conf"};
		ResourceDatabase.SearchResources(filter, OnResourceFound);
	}

	// Cheap name filter first, typed load second: only files carrying the
	// discovery token in their name are ever loaded for the class check.
	protected void OnResourceFound(ResourceName resName, string filePath = "")
	{
		string serialized = resName;
		if (serialized.IndexOf(DISCOVERY_TOKEN) < 0)
			return;
		if (m_aDiscoveredManifests.Find(resName) >= 0)
			return;
		string reason;
		TW_StaticColorSmokeManifest manifest =
			TW_StaticColorSmokeManifest.Load(resName, reason);
		// container_class means "some other config type matched the name
		// filter" — not an error. Every other load failure is reported when
		// the manifest generates.
		if (!manifest && reason == "container_class")
			return;
		m_aDiscoveredManifests.Insert(resName);
	}

	protected bool GenerateForManifest(ResourceName manifestResource,
		out int requestCount, out string details)
	{
		requestCount = 0;

		string reason;
		TW_StaticColorSmokeManifest manifest =
			TW_StaticColorSmokeManifest.Load(manifestResource, reason);
		if (!manifest)
		{
			details = "reason=manifest_load stage=" + reason
				+ " manifest=" + manifestResource;
			return false;
		}
		requestCount = manifest.GetRequestCount();

		string outputAbsolute;
		if (!ResolveOutputDirectory(manifestResource, manifest, outputAbsolute))
		{
			details = "reason=output_directory manifest=" + manifestResource;
			return false;
		}

		ResourceManager resourceManager = Workbench.GetModule(ResourceManager);
		if (!resourceManager)
		{
			details = "reason=resource_manager";
			return false;
		}
		MakeDirectoryDeep(outputAbsolute);

		ref array<string> registerPaths = {};
		ref array<string> rebuildPaths = {};
		int outputCount;
		int unchangedCount;
		for (int index = 0; index < requestCount; index += manifest.GetColorsPerOutput())
		{
			outputCount++;
			string requestError;
			bool unchanged;
			if (!GenerateRequest(resourceManager, manifest, index,
				outputAbsolute, registerPaths, rebuildPaths, unchanged,
				requestError))
			{
				FileIO.DeleteFile(SCRATCH_EFFECT_PATH);
				// A retry skips identical sources, so submit the successful
				// part of this batch before reporting the failed request.
				if (!rebuildPaths.IsEmpty())
					resourceManager.RebuildResourceFiles(rebuildPaths, "PC");
				if (!registerPaths.IsEmpty())
					m_bRestartRequired = true;
				details = requestError + " manifest=" + manifestResource
					+ " registered=" + registerPaths.Count().ToString()
					+ " rebuilt=" + rebuildPaths.Count().ToString()
					+ " unchanged=" + unchangedCount.ToString();
				if (m_bRestartRequired)
					details = details + " restart_required=true";
				return false;
			}
			if (unchanged)
				unchangedCount++;
		}
		FileIO.DeleteFile(SCRATCH_EFFECT_PATH);

		if (!rebuildPaths.IsEmpty())
			resourceManager.RebuildResourceFiles(rebuildPaths, "PC");
		if (!registerPaths.IsEmpty())
			m_bRestartRequired = true;

		string changedToken = "true";
		if (unchangedCount == outputCount)
			changedToken = "false";
		details = "changed=" + changedToken + " manifest=" + manifestResource
			+ " requests=" + requestCount.ToString()
			+ " registered=" + registerPaths.Count().ToString()
			+ " rebuilt=" + rebuildPaths.Count().ToString()
			+ " unchanged=" + unchangedCount.ToString();
		if (!registerPaths.IsEmpty())
			details = details + " restart_required=true";
		return true;
	}

	protected bool GenerateRequest(ResourceManager resourceManager,
		TW_StaticColorSmokeManifest manifest, int index, string outputAbsolute,
		notnull array<string> registerPaths, notnull array<string> rebuildPaths,
		out bool unchanged, out string error)
	{
		unchanged = false;
		error = "";
		TW_StaticColorSmokeRequest request = manifest.GetRequest(index);
		if (!request)
		{
			error = "reason=request_null index=" + index.ToString();
			return false;
		}
		string requestToken = " request=" + request.GetOutputName();

		// Each color's copy of the source stays loaded until the output saves.
		ref array<ref Resource> colorSources = {};
		BaseContainer effect = BuildColor(request, colorSources, error);
		if (!effect)
			return false;
		if (manifest.GetColorsPerOutput() > 1)
		{
			// A loaded list refuses inserts; this handle to it accepts them.
			BaseContainerList effectEmitters = effect.SetObjectArray("Emitters");
			int colorEnd = Math.Min(index + manifest.GetColorsPerOutput(), manifest.GetRequestCount());
			for (int color = index; color < colorEnd; color++)
			{
				BaseContainerList emitters = effectEmitters;
				if (color > index)
				{
					BaseContainer colorEffect = BuildColor(manifest.GetRequest(color), colorSources, error);
					if (!colorEffect)
						return false;
					emitters = colorEffect.GetObjectArray("Emitters");
				}
				int emitterCount = emitters.Count();
				for (int emitterIndex = 0; emitterIndex < emitterCount; emitterIndex++)
				{
					BaseContainer emitter = emitters.Get(emitterIndex);
					emitter.SetName(emitter.GetName()
						+ TW_ChromaticSmokeGeneratedResources.EMITTER_COLOR_SUFFIX + (color - index).ToString());
					if (color > index && !effectEmitters.Insert(emitter))
					{
						error = "reason=emitter_write color=" + color.ToString() + requestToken;
						return false;
					}
				}
			}
		}

		ResourceName source = request.GetSourceEffect();
		ResourceName outputResource = manifest.GetOutputResource(index);
		string outputRelative;
		if (!TW_SmokeGenerationIO.GetResourcePath(outputResource, outputRelative))
		{
			error = "reason=output_identity" + requestToken;
			return false;
		}
		string outputPath = outputAbsolute + "/" + request.GetOutputName() + "."
			+ request.GetOutputExtension();

		// The source master's meta supplies the platform configuration
		// blocks for a newly written output meta.
		string sourceAbsolute = SCR_PrefabHelper.GetResourceNameAbsolutePath(source, true);
		if (sourceAbsolute.IsEmpty())
		{
			error = "reason=source_meta" + requestToken;
			return false;
		}
		sourceAbsolute.Replace("\\", "/");

		if (!TW_SmokeGenerationIO.SaveGeneratedResource(resourceManager, effect,
			sourceAbsolute, outputPath, SCRATCH_EFFECT_PATH, outputResource,
			registerPaths, rebuildPaths, unchanged))
		{
			error = "reason=output_save output=" + outputPath + requestToken;
			return false;
		}
		return true;
	}

	// A copy of the request's source with its color, light and settings baked.
	protected BaseContainer BuildColor(notnull TW_StaticColorSmokeRequest request,
		notnull array<ref Resource> colorSources, out string error)
	{
		string requestToken = " request=" + request.GetOutputName();
		Resource sourceResource = BaseContainerTools.LoadContainer(request.GetSourceEffect());
		BaseContainer effect;
		if (sourceResource && sourceResource.IsValid()
			&& sourceResource.GetResource())
			effect = sourceResource.GetResource().ToBaseContainer();
		if (!effect)
		{
			error = "reason=source_load" + requestToken;
			return null;
		}
		colorSources.Insert(sourceResource);
		float red = request.GetRed() / 255.0;
		float green = request.GetGreen() / 255.0;
		float blue = request.GetBlue() / 255.0;
		BaseContainer target = effect;
		if (request.GetOutputExtension() == "emat")
		{
			// Material colors are linear; the requested RGB is sRGB.
			Color linear = new Color(red, green, blue, 0);
			linear.SRGBToLinear();
			if (!effect.Set("Color", linear) || !effect.Set("Emissive", linear))
			{
				error = "reason=color_write" + requestToken;
				return null;
			}
		}
		else
		{
			BaseContainerList emitters = effect.GetObjectArray("Emitters");
			int emitterCount;
			if (emitters)
				emitterCount = emitters.Count();
			bool tintAll = request.GetColorEmitter() == "*";
			if (tintAll && request.GetSettingCount() > 0)
			{
				error = "reason=all_emitters_with_setting_overrides" + requestToken;
				return null;
			}
			if (!tintAll)
				target = FindEmitter(emitters, request.GetColorEmitter());
			if (emitterCount == 0 || !target)
			{
				error = "reason=source_emitters emitters=" + emitterCount.ToString()
					+ requestToken;
				return null;
			}

			// The baked color is a flat lifecycle curve at the requested RGB.
			ref array<float> colorCurve = {0.0, red, green, blue, 1.0, red, green, blue};
			int tintCount = 1;
			if (tintAll)
				tintCount = emitterCount;
			for (int i = 0; i < tintCount; i++)
			{
				BaseContainer emitter = target;
				if (tintAll)
					emitter = emitters.Get(i);
				if (!emitter.Set("Color", colorCurve))
				{
					error = "reason=color_write" + requestToken;
					return null;
				}
			}
			if (!request.GetLightEmitter().IsEmpty())
			{
				BaseContainer light = FindEmitter(emitters, request.GetLightEmitter());
				ref array<float> lightColor = {0.0, red, green, blue};
				if (!light || !light.Set("LightColorMast", lightColor))
				{
					error = "reason=light_color_write" + requestToken;
					return null;
				}
			}
		}

		for (int settingIndex = 0; settingIndex < request.GetSettingCount(); settingIndex++)
		{
			TW_StaticColorSmokeSetting setting = request.GetSetting(settingIndex);
			if (!setting || !setting.Apply(target))
			{
				string propertyName = "null";
				if (setting)
					propertyName = setting.GetProperty();
				error = "reason=setting_write property=" + propertyName
					+ requestToken;
				return null;
			}
		}

		return effect;
	}


	protected BaseContainer FindEmitter(BaseContainerList emitters, string name)
	{
		if (!emitters)
			return null;
		if (name.IsEmpty())
		{
			if (emitters.Count() == 1)
				return emitters.Get(0);
			return null;
		}
		for (int index = 0; index < emitters.Count(); index++)
		{
			if (emitters.Get(index).GetName() == name)
				return emitters.Get(index);
		}
		return null;
	}

	// The manifest's absolute path minus its addon-relative path yields the
	// addon root the output directory is anchored to.
	protected bool ResolveOutputDirectory(ResourceName manifestResource,
		TW_StaticColorSmokeManifest manifest, out string outputAbsolute)
	{
		outputAbsolute = "";
		string manifestRelative;
		if (!TW_SmokeGenerationIO.GetResourcePath(manifestResource, manifestRelative))
			return false;
		string manifestAbsolute =
			SCR_PrefabHelper.GetResourceNameAbsolutePath(manifestResource, true);
		if (manifestAbsolute.IsEmpty())
			return false;
		manifestAbsolute.Replace("\\", "/");
		if (manifestAbsolute.Length() <= manifestRelative.Length())
			return false;
		int rootLength = manifestAbsolute.Length() - manifestRelative.Length();
		string suffix = manifestAbsolute.Substring(rootLength,
			manifestRelative.Length());
		if (!TW_SmokeGenerationIO.PathsEqual(suffix, manifestRelative))
			return false;
		outputAbsolute = manifestAbsolute.Substring(0, rootLength)
			+ manifest.GetOutputDirectory();
		return true;
	}

	// FileIO.MakeDirectory creates a single level; output directories may be
	// nested below directories that do not exist yet.
	protected void MakeDirectoryDeep(string absolutePath)
	{
		string normalized = absolutePath;
		normalized.Replace("\\", "/");
		int searchFrom = 0;
		while (true)
		{
			int slash = normalized.IndexOfFrom(searchFrom, "/");
			if (slash < 0)
				break;
			if (slash > 0)
			{
				string prefix = normalized.Substring(0, slash);
				// Skip the drive/root prefix; create everything below it.
				if (prefix.Length() > 2)
					FileIO.MakeDirectory(prefix);
			}
			searchFrom = slash + 1;
		}
		FileIO.MakeDirectory(normalized);
	}
}
