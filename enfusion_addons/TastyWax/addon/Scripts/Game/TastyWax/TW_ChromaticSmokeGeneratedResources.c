// Default identities stay stable. Custom definitions namespace each master
// palette by definition GUID, for shared generation and runtime lookup.

class TW_ChromaticSmokeGeneratedResources
{
	// Colors per generated effect. Each color owns a copy of the master's
	// emitters, in palette order. The effect is named after its first color.
	static const int COLORS_PER_EFFECT = 8;
	// A generated emitter is named <master emitter><suffix><color position>.
	static const string EMITTER_COLOR_SUFFIX = "_c";

	// First emitter of a color inside its generated effect.
	static int GetEmitterOffset(int resourceIndex, int masterEmitterCount)
	{
		return (resourceIndex % COLORS_PER_EFFECT) * masterEmitterCount;
	}

	// The master emitter a generated emitter is a copy of.
	static string GetMasterEmitterName(string generatedEmitterName)
	{
		int suffix = generatedEmitterName.LastIndexOf(EMITTER_COLOR_SUFFIX);
		if (suffix < 0)
			return generatedEmitterName;
		return generatedEmitterName.Substring(0, suffix);
	}

	// Colors held by the generated effect that contains this color.
	static int GetEffectColorCount(int resourceIndex, int paletteColorCount)
	{
		int firstColor = resourceIndex - resourceIndex % COLORS_PER_EFFECT;
		return Math.Min(COLORS_PER_EFFECT, paletteColorCount - firstColor);
	}

	static bool GetLayout(
		ResourceName master,
		out string masterPath,
		out string masterDirectory,
		out string profileName,
		out string generatedDirectory,
		ResourceName definitionResource = "")
	{
		masterPath = "";
		masterDirectory = "";
		profileName = "";
		generatedDirectory = "";
		string serialized = master;
		int closeBrace = serialized.IndexOf("}");
		if (closeBrace != 17 || serialized.Length() <= closeBrace + 1)
			return false;

		masterPath = serialized.Substring(
			closeBrace + 1,
			serialized.Length() - closeBrace - 1
		);
		int lastSlash = masterPath.LastIndexOf("/");
		if (lastSlash < 0 || lastSlash >= masterPath.Length() - 1)
			return false;

		masterDirectory = masterPath.Substring(0, lastSlash);
		profileName = masterPath.Substring(
			lastSlash + 1,
			masterPath.Length() - lastSlash - 1
		);
		if (profileName.Length() > 4
			&& profileName.Substring(profileName.Length() - 4, 4) == ".ptc")
		{
			profileName = profileName.Substring(0, profileName.Length() - 4);
		}
		if (profileName.Length() > 7
			&& profileName.Substring(profileName.Length() - 7, 7) == "_Master")
		{
			profileName = profileName.Substring(0, profileName.Length() - 7);
		}
		if (profileName.IsEmpty())
			return false;

		generatedDirectory = masterDirectory + "/Generated";
		if (!TW_StaticSmokePalette.IsDefaultDefinition(definitionResource))
		{
			string definitionGuid;
			if (!GetGuid(definitionResource, definitionGuid))
				return false;
			generatedDirectory += "/Palette_" + definitionGuid;
		}
		return true;
	}

	static ResourceName GetEffectResource(ResourceName master, int resourceIndex, ResourceName definitionResource = "")
	{
		return GetEffectResourceFromCatalog(master, resourceIndex,
			TW_StaticSmokePalette.GetCatalog(definitionResource));
	}

	// Components retain a catalog snapshot for their lifetime. Bounds and
	// identity must come from that same snapshot even if Workbench resets its cache.
	static ResourceName GetEffectResourceFromCatalog(ResourceName master, int resourceIndex,
		notnull TW_StaticSmokePaletteCatalog catalog)
	{
		if (!catalog.IsValidIndex(resourceIndex))
			return "";
		return GetEffectResourceForGeneration(master, resourceIndex, catalog.GetDefinitionResource());
	}

	// Workbench generation already owns a validated palette manifest, so this
	// path deliberately does not touch the runtime SCR_ConfigHelper cache.
	static ResourceName GetEffectResourceForGeneration(ResourceName master,
		int resourceIndex, ResourceName definitionResource = "")
	{
		if (resourceIndex < 0)
			return "";
		resourceIndex -= resourceIndex % COLORS_PER_EFFECT;

		string masterPath;
		string masterDirectory;
		string profileName;
		string generatedDirectory;
		if (!GetLayout(
			master,
			masterPath,
			masterDirectory,
			profileName,
			generatedDirectory, definitionResource))
		{
			return "";
		}

		string masterGuid;
		if (!GetGuid(master, masterGuid))
			return "";
		string indexToken = resourceIndex.ToString();
		while (indexToken.Length() < 4)
			indexToken = "0" + indexToken;
		string identity = "indexed-effect|" + resourceIndex.ToString();
		if (!TW_StaticSmokePalette.IsDefaultDefinition(definitionResource))
			identity = "palette|" + TW_StaticSmokePalette.DefinitionKey(definitionResource) + "|" + identity;
		string effectGuid = DeriveGuid(masterGuid, identity);
		return "{" + effectGuid + "}"
			+ generatedDirectory + "/" + profileName + "_C"
			+ indexToken + ".ptc";
	}

	protected static bool GetGuid(ResourceName resource, out string guid)
	{
		string serialized = resource;
		if (serialized.Length() < 18
			|| serialized.Substring(0, 1) != "{"
			|| serialized.Substring(17, 1) != "}")
		{
			guid = "";
			return false;
		}
		guid = serialized.Substring(1, 16);
		guid.ToUpper();
		for (int index = 0; index < guid.Length(); index++)
		{
			if ("0123456789ABCDEF".IndexOf(guid.Substring(index, 1)) < 0)
				return false;
		}
		return true;
	}

	// XORing a master GUID with the resource index is not a namespace: masters
	// whose GUIDs differ in those low bits merely permute the same generated
	// GUID set. Hash the complete (master, kind, index) identity into both halves
	// instead. Two independent salts provide the full 64-bit resource ID.
	protected static string DeriveGuid(string masterGuid, string identity)
	{
		string source = masterGuid + "|" + identity;
		return Hex8((source + "|A5").Hash())
			+ Hex8((source + "|5A").Hash());
	}

	protected static string Hex8(int value)
	{
		string digits = "0123456789ABCDEF";
		string result;
		for (int index = 0; index < 8; index++)
		{
			result = digits.Substring(value & 15, 1) + result;
			value = value >> 4;
		}
		return result;
	}
}
