#ifdef WORKBENCH
class NS_SeaMaterialSource
{
	static bool Read(ResourceName material, string className, out string text)
	{
		text = "";
		Resource resource = Resource.Load(material);
		BaseResourceObject object;
		if (resource && resource.IsValid()) object = resource.GetResource();
		if (!object || !NS_OceanMaterialBinding.SameResource(material, object.GetResourceName())) return false;
		array<string> candidates = {object.GetResourceName().GetPath(), material.GetPath(), material};
		BaseContainer data = object.ToBaseContainer();
		array<string> addons = {};
		if (data) data.GetSourceAddons(addons);
		foreach (string addon : addons)
		{
			string addonID = GameProject.GetAddonID(addon);
			if (addonID.IsEmpty()) addonID = addon;
			if (!addonID.IsEmpty() && !material.GetPath().StartsWith("$")) candidates.Insert("$" + addonID + ":" + material.GetPath());
		}
		foreach (string candidate : candidates)
		{
			string absolute;
			if (!Workbench.GetAbsolutePath(candidate, absolute, true)
				|| !NS_OceanMaterialBinding.SameResource(material, Workbench.GetResourceName(absolute))) continue;
			FileHandle file = FileIO.OpenFile(absolute, FileMode.READ);
			if (!file) file = FileIO.OpenFile(candidate, FileMode.READ);
			if (!file) continue;
			string line;
			while (file.ReadLine(line) >= 0)
			{
				if (text.Length() + line.Length() >= 8192) { file.Close(); return false; }
				text += line + "\n";
			}
			file.Close();
			text = text.Trim();
			if (!text.StartsWith(className) || !text.EndsWith("}")) return false;
			int depth;
			for (int i = 0; i < text.Length(); i++)
			{
				string character = text.Substring(i, 1);
				if (character == "{") depth++;
				else if (character == "}") depth--;
				if (depth < 0 || (depth == 0 && i < text.Length() - 1 && character == "}")) return false;
			}
			return depth == 0;
		}
		return false;
	}
}
#endif
