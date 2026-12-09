// Shared Workbench-side IO for TastyWax smoke generators.
//
// Both the chromatic palette generator and the static-color smoke generator
// serialize BaseContainer shells into the addon tree with deterministic
// authored/derived resource identities. The write discipline lives here once:
// serialize into a profile-side scratch file first, compare against the
// existing output, and only write plus rebuild when the content actually
// changed, so converged generation costs one comparison pass and no writes.

class TW_SmokeGenerationIO
{
	protected static const int OUTPUT_SAVE_ATTEMPTS = 3;

	// Serializes the container and, when the content differs from the existing
	// output (or no output exists yet), writes the file and queues it for
	// registration (new file, caller must trigger a Workbench restart notice)
	// or rebuild (existing file). metaTemplatePath supplies the platform
	// configuration blocks copied into a newly written .meta.
	static bool SaveGeneratedResource(ResourceManager resourceManager,
		BaseContainer effect, string metaTemplatePath, string outputPath,
		string scratchPath, ResourceName desiredResource,
		notnull array<string> registerPaths,
		notnull array<string> rebuildPaths, out bool unchanged)
	{
		unchanged = false;
		bool metaExisted = resourceManager.GetMetaFile(outputPath) != null;
		bool material = outputPath.EndsWith(".emat");
		if (material)
			scratchPath = "$profile:tw-material-generation-scratch.emat";

		// Serialize into the scratch file first. Comparing it against the
		// existing output decides whether this file participates in the
		// rebuild batch at all: identical content means neither a write nor a
		// resource rebuild.
		if (!SaveShell(effect, scratchPath))
		{
			PrintFormat(
				"TW_SMOKE_GENERATION_IO event=effect_generation_failed stage=scratch_save path=%1",
				scratchPath,
				level: LogLevel.ERROR
			);
			return false;
		}
		bool contentUnchanged = metaExisted
			&& OutputMatchesScratch(scratchPath, outputPath, desiredResource);
		if (material)
			FileIO.DeleteFile(scratchPath);

		if (!metaExisted)
		{
			if (!WriteDeterministicMeta(resourceManager, metaTemplatePath,
				outputPath, desiredResource))
			{
				Print("TW_SMOKE_GENERATION_IO event=effect_generation_failed stage=meta_write",
					LogLevel.ERROR);
				return false;
			}
		}
		else
		{
			bool metaChanged;
			if (!EnsureDeterministicMeta(resourceManager, outputPath,
				desiredResource, metaChanged))
			{
				Print("TW_SMOKE_GENERATION_IO event=effect_generation_failed stage=meta_ensure",
					LogLevel.ERROR);
				return false;
			}
			// A corrected resource identity invalidates the built resource
			// even when the serialized shell is byte-identical.
			if (metaChanged)
				contentUnchanged = false;
		}

		if (contentUnchanged)
		{
			unchanged = true;
			return true;
		}

		// Saving through the registered identity updates the material directly.
		ResourceName registeredMaterial;
		if (material && metaExisted)
			registeredMaterial = desiredResource;
		if (!SaveOutputWithRetry(effect, outputPath, registeredMaterial))
			return false;
		if (registeredMaterial != ResourceName.Empty)
			return true;
		if (metaExisted)
			rebuildPaths.Insert(outputPath);
		else
			registerPaths.Insert(outputPath);
		return true;
	}

	// A failed native save need not mean the resource is invalid. Retry a
	// bounded number of times before returning to the caller. The chromatic
	// generator can retry this output on a later pass, so exhausted local
	// attempts are a warning; the caller reports a terminal generation error
	// only when its recovery policy has also been exhausted.
	protected static bool SaveOutputWithRetry(BaseContainer effect, string outputPath,
		ResourceName registeredMaterial)
	{
		for (int attempt = 1; attempt <= OUTPUT_SAVE_ATTEMPTS; attempt++)
		{
			if (SaveShell(effect, outputPath, registeredMaterial))
			{
				if (attempt > 1)
					PrintFormat("TW_SMOKE_GENERATION_IO event=output_save_recovered path=%1 attempt=%2",
						outputPath, attempt);
				return true;
			}
			if (attempt < OUTPUT_SAVE_ATTEMPTS)
				PrintFormat("TW_SMOKE_GENERATION_IO event=output_save_retry path=%1 attempt=%2",
					outputPath, attempt, level: LogLevel.WARNING);
		}
		PrintFormat("TW_SMOKE_GENERATION_IO event=output_save_retry_exhausted path=%1 attempts=%2",
			outputPath, OUTPUT_SAVE_ATTEMPTS, level: LogLevel.WARNING);
		return false;
	}

	// Decides whether the freshly serialized shell matches the existing
	// generated file. The direct byte comparison needs FileIO read access to
	// the addon tree, which some Workbench contexts deny to scripts; the
	// fallback round-trips the registered resource through the serializer into
	// a second profile-side scratch file, which every context can read.
	static bool OutputMatchesScratch(string scratchPath, string outputPath,
		ResourceName outputResource)
	{
		int directComparison = TryFilesEqual(scratchPath, outputPath);
		if (directComparison >= 0)
			return directComparison == 1;

		Resource existingResource = BaseContainerTools.LoadContainer(outputResource);
		if (!existingResource || !existingResource.IsValid()
			|| !existingResource.GetResource())
			return false;
		BaseContainer existing = existingResource.GetResource().ToBaseContainer();
		if (!existing)
			return false;
		string existingScratchPath = "$profile:tw-generation-scratch-existing.ptc";
		if (outputPath.EndsWith(".emat"))
			existingScratchPath = "$profile:tw-generation-scratch-existing.emat";
		bool saved = SaveShell(existing, existingScratchPath);
		if (!saved)
			return false;
		int roundTripComparison = TryFilesEqual(scratchPath, existingScratchPath);
		FileIO.DeleteFile(existingScratchPath);
		return roundTripComparison == 1;
	}

	static bool SaveShell(BaseContainer effect, string outputPath,
		ResourceName registeredMaterial = ResourceName.Empty)
	{
		// A loaded material's name would serialize as an inherited resource.
		string originalName;
		if (outputPath.EndsWith(".emat"))
		{
			originalName = effect.GetName();
			effect.SetName("");
		}

		bool saved;
		if (registeredMaterial != ResourceName.Empty)
			saved = BaseContainerTools.SaveContainer(effect, registeredMaterial);
		else
			saved = BaseContainerTools.SaveContainer(effect, ResourceName.Empty, outputPath);
		// SaveContainer assigns the output resource as the root container's
		// class-name. Callers reuse the container for the next output, so
		// retaining that transient identity would make later files inherit
		// from the first one.
		effect.SetName(originalName);
		return saved;
	}

	// Line-based comparison is sufficient for serialized containers: the
	// serializer emits no blank lines, so equal lines mean equal files.
	// Returns 1 when equal, 0 when different, -1 when either file cannot be
	// opened for reading in this context.
	static int TryFilesEqual(string leftPath, string rightPath)
	{
		FileHandle leftFile = FileIO.OpenFile(leftPath, FileMode.READ);
		if (!leftFile)
			return -1;
		FileHandle rightFile = FileIO.OpenFile(rightPath, FileMode.READ);
		if (!rightFile)
		{
			leftFile.Close();
			return -1;
		}

		bool equal = true;
		while (equal)
		{
			string leftLine;
			string rightLine;
			int leftResult = leftFile.ReadLine(leftLine);
			int rightResult = rightFile.ReadLine(rightLine);
			if (leftResult != rightResult || leftLine != rightLine)
			{
				equal = false;
				break;
			}
			if (leftResult <= 0)
				break;
		}
		leftFile.Close();
		rightFile.Close();
		if (equal)
			return 1;
		return 0;
	}

	static bool WriteDeterministicMeta(ResourceManager resourceManager,
		string templatePath, string outputPath, ResourceName desiredResource)
	{
		MetaFile templateMeta = resourceManager.GetMetaFile(templatePath);
		if (!templateMeta)
			return false;
		ResourceName originalName;
		if (!templateMeta.Get("Name", originalName)
			|| !templateMeta.Set("Name", desiredResource))
		{
			return false;
		}
		bool saved = BaseContainerTools.SaveContainer(templateMeta,
			ResourceName.Empty, outputPath + ".meta");
		templateMeta.Set("Name", originalName);
		return saved;
	}

	static bool EnsureDeterministicMeta(ResourceManager resourceManager,
		string outputPath, ResourceName desiredResource, out bool changed)
	{
		changed = false;
		MetaFile meta = resourceManager.GetMetaFile(outputPath);
		if (!meta)
			return false;
		ResourceName existingName;
		if (!meta.Get("Name", existingName))
			return false;
		if (existingName == desiredResource)
			return true;
		if (!meta.Set("Name", desiredResource))
			return false;
		meta.Save();
		changed = true;
		return true;
	}

	// Splits a serialized "{GUID}path" resource name into its path component.
	static bool GetResourcePath(ResourceName resource, out string path)
	{
		path = "";
		string serialized = resource;
		int closeBrace = serialized.IndexOf("}");
		if (closeBrace != 17 || serialized.Length() <= closeBrace + 1)
			return false;
		path = serialized.Substring(closeBrace + 1, serialized.Length() - closeBrace - 1);
		return true;
	}

	static bool ResolveAbsolute(string workbenchPath, out string absolutePath)
	{
		if (!Workbench.GetAbsolutePath(workbenchPath, absolutePath, false))
			return false;
		absolutePath.Replace("\\", "/");
		return true;
	}

	static bool EndsWith(string value, string suffix)
	{
		if (value.Length() < suffix.Length())
			return false;
		return value.Substring(value.Length() - suffix.Length(), suffix.Length()) == suffix;
	}

	static bool PathsEqual(string left, string right)
	{
		left.Replace("\\", "/");
		right.Replace("\\", "/");
		left.ToLower();
		right.ToLower();
		return left == right;
	}
}
