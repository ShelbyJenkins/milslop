#ifdef WORKBENCH
// Helpers for temporary export clones and the receipt's array properties.
class MS_ArenaPrefabSynchronizer
{
	// World clones receive unique editor names. Capture the authored names so
	// the export clone can carry them into the generated prefab.
	static bool CaptureNames(IEntitySource authored, IEntitySource clone, map<IEntitySource, string> names)
	{
		if (authored.GetNumChildren() != clone.GetNumChildren())
			return false;
		names.Set(clone, authored.GetName());
		for (int i; i < authored.GetNumChildren(); i++)
			if (!CaptureNames(authored.GetChild(i), clone.GetChild(i), names))
				return false;
		return true;
	}

	// Serialize authored names only while the clone is stable. Restore its
	// unique editor names before any further edit or deletion can rebuild it.
	static bool CreateTemplate(WorldEditorAPI api, IEntitySource clone, map<IEntitySource, string> names,
		string file, out string reason)
	{
		map<IEntitySource, string> editorNames = new map<IEntitySource, string>();
		if (!CaptureNames(clone, clone, editorNames))
			return Fail(reason, "could not capture the export clone's editor names");
		bool valid = ApplyNames(clone, names, reason);
		if (valid && !api.CreateEntityTemplate(clone, file))
			valid = Fail(reason, "could not serialize the export clone");
		string restoreReason;
		if (!ApplyNames(clone, editorNames, restoreReason))
			return Fail(reason, restoreReason);
		return valid;
	}

	protected static bool ApplyNames(IEntitySource clone, map<IEntitySource, string> names, out string reason)
	{
		for (int i; i < clone.GetNumChildren(); i++)
		{
			IEntitySource child = clone.GetChild(i);
			string name;
			if (!names.Find(child, name))
				return Fail(reason, "authored child name was not captured");
			if (child.GetName() != name)
			{
				child.SetName(name);
				if (child.GetName() != name)
					return Fail(reason, "could not restore child name " + name);
			}
			if (!ApplyNames(child, names, reason))
				return false;
		}
		return true;
	}

	protected static bool Fail(out string reason, string detail)
	{
		reason = detail;
		return false;
	}

	protected static BaseContainer Resolve(IEntitySource root, array<ref ContainerIdPathEntry> path)
	{
		BaseContainer container = root;
		if (!path)
			return root;
		foreach (ContainerIdPathEntry entry : path)
		{
			if (!container)
				return null;
			if (entry.PropertyName == "components" && container.ToEntitySource())
				container = container.ToEntitySource().GetComponent(entry.Index);
			else if (entry.Index < 0)
				container = container.GetObject(entry.PropertyName);
			else
			{
				BaseContainerList objects = container.GetObjectArray(entry.PropertyName);
				if (!objects || entry.Index >= objects.Count())
					return null;
				container = objects.Get(entry.Index);
			}
		}
		return container;
	}

	static bool SameStrings(array<string> a, array<string> b)
	{
		if (a.Count() != b.Count())
			return false;
		for (int i; i < a.Count(); i++)
			if (a[i] != b[i])
				return false;
		return true;
	}

	static bool WriteStrings(WorldEditorAPI api, IEntitySource root, array<ref ContainerIdPathEntry> path,
		string key, array<string> values)
	{
		string value;
		if (ArrayValue(values, value))
		{
			if (!api.SetVariableValue(root, path, key, value))
				return false;
		}
		else
		{
			// The editor's text setter splits commas and drops empty entries.
			// Register the edit through its API, then retain the typed value on
			// this same source so SaveEntityTemplate preserves every array item.
			if (!api.SetVariableValue(root, path, key, "") || !Resolve(root, path).Set(key, values))
				return false;
		}
		array<string> actual = {};
		return Resolve(root, path).Get(key, actual) && SameStrings(values, actual);
	}

	static array<string> ResourceStrings(array<ResourceName> resources)
	{
		array<string> strings = {};
		foreach (ResourceName resource : resources)
			strings.Insert(resource);
		return strings;
	}

	static bool WriteResources(WorldEditorAPI api, IEntitySource root, array<ref ContainerIdPathEntry> path,
		string key, array<ResourceName> values)
	{
		array<string> strings = ResourceStrings(values);
		string value;
		if (ArrayValue(strings, value))
		{
			if (!api.SetVariableValue(root, path, key, value))
				return false;
		}
		else if (!api.SetVariableValue(root, path, key, "") || !Resolve(root, path).Set(key, values))
			return false;
		array<ResourceName> actual = {};
		return Resolve(root, path).Get(key, actual) && SameStrings(strings, ResourceStrings(actual));
	}

	protected static bool ArrayValue(array<string> values, out string value)
	{
		value = "";
		foreach (int i, string item : values)
		{
			if (item.IsEmpty() || item.Contains(",") || item.StartsWith(" ") || item.EndsWith(" ") || item.Contains("\t") || item.Contains("\n") || item.Contains("\r"))
				return false;
			if (i > 0)
				value += ",";
			value += item;
		}
		return true;
	}
}
#endif
