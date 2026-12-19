#ifdef WORKBENCH
// Content identity for generated snapshot prefabs. The native template creator
// writes an export clone as the same delta text a layer holds: class, ancestor,
// directly set instance values, map-added children. Converted native scenery
// also materializes its inherited settings. Other prefab inheritance stays
// outside the hash. The hash names
// the generated file, so identical props share one prefab and an edited prop
// becomes a new file instead of an in-place rewrite.
class MS_ArenaSnapshotHasher
{
	// The native exporter registers its output. Never replace or delete that
	// resource while an editor may track it. Each export gets an immutable
	// scratch file in this run's logs, outside the shared profile and add-ons.
	// Keep its metadata with it for the lifetime of those logs.
	static const string DIRECTORY = "$logs:ms_arena_snapshots";
	// Clone roots carry these names in the combined template.
	static const string MARKER = "MS_SnapshotClone_";

	// One template holds every clone of a pass: the editor works on each newly
	// registered file for about a tenth of a second, so a template per clone
	// stalled it for seconds after every pass. Each clone's text is then cut
	// back out as its own template would hold it.
	static bool Serialize(WorldEditorAPI api, IEntitySource workspace, array<IEntitySource> clones,
		array<ref map<IEntitySource, string>> names, array<string> texts, out string reason, MS_ArenaSnapshotLog log = null, string phase = "")
	{
		texts.Clear();
		string absolute;
		if (!FileIO.FileExists(DIRECTORY) && !FileIO.MakeDirectory(DIRECTORY))
		{
			reason = "could not create snapshot scratch directory: " + DIRECTORY;
			return false;
		}
		string file = DIRECTORY + "/" + Workbench.GenerateGloballyUniqueID64() + ".et";
		if (!Workbench.GetAbsolutePath(file, absolute, false))
		{
			reason = "could not resolve snapshot scratch path: " + file;
			return false;
		}
		if (FileIO.FileExists(file) || FileIO.FileExists(file + ".meta"))
		{
			reason = "snapshot scratch identity already exists: " + absolute;
			return false;
		}
		map<IEntitySource, string> combined = new map<IEntitySource, string>();
		foreach (int index, IEntitySource clone : clones)
		{
			foreach (IEntitySource member, string name : names[index])
				combined.Set(member, name);
			combined.Set(clone, MARKER + index.ToString());
		}
		if (log) log.Write(string.Format("event=raw_export phase=%1 placements=%2 file=%3", phase, clones.Count(), absolute));
		if (!MS_ArenaPrefabSynchronizer.CreateTemplate(api, workspace, combined, absolute, reason))
			return false;
		string text = ReadText(file);
		if (text.IsEmpty())
		{
			reason = "serialized export clones are empty: " + absolute;
			return false;
		}
		return Split(text, clones.Count(), texts, reason);
	}

	// A clone's block under the header of a lone template: its own header
	// without the marker, or the header of the $grp group it was placed in.
	protected static bool Split(string text, int count, array<string> texts, out string reason)
	{
		array<string> lines = {};
		text.Split("\n", lines, false);
		for (int i; i < count; i++)
			texts.Insert("");
		string group;
		for (int i; i < lines.Count(); i++)
		{
			string line = lines[i].Trim();
			if (line.StartsWith("$grp "))
			{
				group = line.Substring(5, line.Length() - 5);
				continue;
			}
			int marker = line.IndexOf(MARKER);
			if (marker < 0 || !line.EndsWith("{"))
				continue;
			int digits = marker + MARKER.Length();
			int end = digits;
			while (end < line.Length() && "0123456789".Contains(line.Get(end)))
				end++;
			int index = line.Substring(digits, end - digits).ToInt();
			string block = group;
			if (marker > 0)
				block = line.Substring(0, marker - 1) + line.Substring(end, line.Length() - end);
			int depth = 1;
			while (depth > 0 && i + 1 < lines.Count())
			{
				i++;
				string inner = lines[i].Trim();
				if (inner.EndsWith("{"))
					depth++;
				else if (inner == "}")
					depth--;
				block += "\n" + inner;
			}
			if (depth != 0 || end == digits || index >= count || !texts[index].IsEmpty())
			{
				reason = "could not separate the serialized export clones";
				return false;
			}
			texts[index] = block;
		}
		foreach (string separated : texts)
		{
			if (separated.IsEmpty())
			{
				reason = "serialized export clones are incomplete";
				return false;
			}
		}
		return true;
	}

	static string HashOf(string text, bool addedReplication, out string normalized)
	{
		// Grouped child order is canonicalized before assigning content identity.
		normalized = Normalize(text, addedReplication);
		return HashText("arena-placement-v3\n" + normalized);
	}

	// Container declarations remain significant even without properties:
	// default components, added children and empty array overrides have behavior.
	// Entity IDs, the live root transform, synthesized root replication IDs and fresh
	// container IDs inside fully materialized scenery are excluded.
	static string Normalize(string text, bool addedReplication)
	{
		text.Replace("\r", "");
		array<string> raw = {};
		text.Split("\n", raw, false);
		array<string> lines = {};
		int depth;
		int sceneryDepth = -1;
		foreach (string rawLine : raw)
		{
			string line = rawLine.Trim();
			if (line.IsEmpty() || line.StartsWith("ID \""))
				continue;
			if (line == "}")
			{
				depth--;
				if (depth == sceneryDepth) sceneryDepth = -1;
				lines.Insert(line);
				continue;
			}
			bool opens = line.EndsWith("{");
			if (opens && line.Contains(MS_ArenaSceneryConverter.PREFAB)) sceneryDepth = depth;
			// Converted scenery owns fully resolved blocks. Their new native
			// container IDs vary between clones; their values define identity.
			bool rootReplication = opens && depth == 2 && line.StartsWith("RplComponent \"{");
			if (opens && sceneryDepth >= 0 && !rootReplication)
			{
				int idStart = line.IndexOf("\"{");
				if (idStart >= 0 && line.Length() >= idStart + 20 && line.Substring(idStart + 18, 2) == "}\"")
					line = line.Substring(0, idStart) + line.Substring(idStart + 20, line.Length() - idStart - 20);
			}
			if (!opens && depth == 1 && (line.StartsWith("coords ") || line.StartsWith("angles ") || line.StartsWith("scale ")))
				continue;
			// An inherited override must match its prefab component ID.
			// Only a component created on the export clone has a disposable ID.
			if (rootReplication && addedReplication)
				line = "RplComponent {";
			if (opens && line.StartsWith("MS_PrefabOwnershipComponent \"{"))
				line = "MS_PrefabOwnershipComponent {";
			lines.Insert(line);
			if (opens)
				depth++;
		}
		int cursor;
		return CanonicalBlock(lines, cursor, false);
	}

	// Native export can reorder entities within a $grp between clones. Sort
	// complete child blocks only in those groups; property, component and array
	// order elsewhere stays significant, as do names, transforms and duplicates.
	protected static string CanonicalBlock(array<string> lines, inout int cursor, bool sortChildren)
	{
		array<string> entries = {};
		while (cursor < lines.Count())
		{
			string line = lines[cursor++];
			if (line == "}") break;
			if (line.EndsWith("{"))
			{
				string body = CanonicalBlock(lines, cursor, line.StartsWith("$grp "));
				line += "\n";
				if (!body.IsEmpty()) line += body + "\n";
				line += "}";
			}
			entries.Insert(line);
		}
		if (sortChildren) entries.Sort();
		string result;
		foreach (int index, string entry : entries)
		{
			if (index > 0) result += "\n";
			result += entry;
		}
		return result;
	}

	// Log the normalized text used for identity, including both sides of every
	// differing line. Entity IDs and the root transform have already been removed.
	static void LogDifference(string comparison, string placement, string file, string before, string after)
	{
		array<string> beforeLines = {}, afterLines = {};
		before.Split("\n", beforeLines, false);
		after.Split("\n", afterLines, false);
		PrintFormat("MS_ARENA_SNAPSHOT event=content_diff comparison=%1 placement=%2 file=%3 beforeLines=%4 afterLines=%5",
			comparison, placement, file, beforeLines.Count(), afterLines.Count());
		int count = Math.Max(beforeLines.Count(), afterLines.Count());
		for (int i; i < count; i++)
		{
			string oldLine = "<absent>";
			string newLine = "<absent>";
			if (i < beforeLines.Count()) oldLine = beforeLines[i];
			if (i < afterLines.Count()) newLine = afterLines[i];
			if (oldLine == newLine) continue;
			PrintFormat("MS_ARENA_SNAPSHOT event=content_diff_line line=%1 before=%2", i + 1, oldLine);
			PrintFormat("MS_ARENA_SNAPSHOT event=content_diff_line line=%1 after=%2", i + 1, newLine);
		}
	}

	// A compact lookup key. Callers also compare content before reusing a file;
	// equality of these script hashes alone does not establish content equality.
	static string HashText(string normalized)
	{
		return Hex(normalized.Hash()) + Hex(("ms|" + normalized).Hash());
	}

	static string Hex(int value)
	{
		string digits = "0123456789ABCDEF";
		string result;
		for (int shift = 28; shift >= 0; shift -= 4)
			result += digits.Get((value >> shift) & 0xF);
		return result;
	}

	// Saved text, or empty when the file is absent.
	// Generated file names are absolute for native export. FileIO reads need
	// the owning add-on's exact filesystem path, supplied by its registered meta.
	static string ReadGeneratedText(string path)
	{
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		MetaFile meta = manager.GetMetaFile(path);
		if (!meta)
			return "";
		return ReadText(FilePath.Concat(meta.GetSourceFilePath(), FilePath.StripPath(path)));
	}

	static string ReadText(string path)
	{
		FileHandle handle = FileIO.OpenFile(path, FileMode.READ);
		int separator = path.IndexOf(":");
		if (!handle && path.StartsWith("$") && separator > 0)
			handle = FileIO.OpenFile(path.Substring(separator + 1, path.Length() - separator - 1), FileMode.READ);
		if (!handle)
			return "";
		string text;
		handle.Read(text, handle.GetLength());
		handle.Close();
		text.Replace("\r\n", "\n");
		return text;
	}
}
#endif
