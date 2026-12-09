#ifdef WORKBENCH
// Generated snapshots are rebuildable. Saved authoring and current editor
// references retain resources; obsolete snapshots and Undo history do not.
// Areas swept together share one scan of saved files and editor entities.
class MS_ArenaSnapshotCleanup
{
	protected IEntitySource m_Area;
	protected ref MS_ArenaSnapshotLog m_Log;
	protected ref array<string> m_aCandidates = {};
	protected ref array<ResourceName> m_aIdentities = {};
	protected ref set<string> m_CandidatePaths = new set<string>();
	protected ref set<string> m_ReceiptPaths = new set<string>();
	protected string m_sRoot;

	static bool Run(WorldEditorAPI api, IEntitySource arena, string outputDirectory, out string reason)
	{
		if (MS_ArenaSnapshotBatch.IsRunning())
		{
			reason = "a snapshot refresh is already running";
			return false;
		}
		array<IEntitySource> areas = {arena};
		array<string> outputDirectories = {outputDirectory};
		string failedArea;
		return RunAll(api, areas, outputDirectories, reason, failedArea);
	}

	// Sweeps the areas in order and stops at the first failure. Listing or
	// scanning failures stop before any file is deleted.
	static bool RunAll(WorldEditorAPI api, array<IEntitySource> areas, array<string> outputDirectories, out string reason, out string failedArea)
	{
		reason = "";
		failedArea = "";
		if (MS_ArenaSnapshotRefresh.IsPending() || !api || api.IsGameMode() || api.IsPrefabEditMode()
			|| api.IsDoingEditAction() || api.UndoOrRedoIsRestoring())
		{
			reason = "cleanup requires an idle World Editor with no pending snapshot refresh";
			return false;
		}
		array<ref MS_ArenaSnapshotCleanup> sweeps = {};
		foreach (IEntitySource area : areas)
		{
			MS_ArenaSnapshotCleanup sweep = new MS_ArenaSnapshotCleanup();
			sweep.m_Area = area;
			sweep.m_Log = new MS_ArenaSnapshotLog("sweep", api, area);
			sweeps.Insert(sweep);
		}
		int failed = -1;
		for (int collected; failed < 0 && collected < sweeps.Count(); collected++)
		{
			if (!sweeps[collected].m_Area || !sweeps[collected].Collect(outputDirectories[collected], reason))
				failed = collected;
		}
		map<string, ref array<string>> rootFiles = new map<string, ref array<string>>();
		map<string, ref map<string, string>> fileReferences = new map<string, ref map<string, string>>();
		map<string, string> editorReferences = new map<string, string>();
		int entities;
		if (failed < 0 && !Scan(api, sweeps, rootFiles, fileReferences, editorReferences, entities, reason))
			failed = 0;
		int swept;
		while (failed < 0 && swept < sweeps.Count())
		{
			if (sweeps[swept].Remove(rootFiles, fileReferences, editorReferences, entities, reason))
				swept++;
			else
				failed = swept;
		}
		for (int finished; finished < sweeps.Count(); finished++)
		{
			if (finished < swept)
				sweeps[finished].m_Log.Finish(true, "");
			else
				sweeps[finished].m_Log.Finish(false, reason);
		}
		if (failed >= 0 && sweeps[failed].m_Area)
			failedArea = sweeps[failed].m_Area.GetName();
		return failed < 0;
	}

	protected bool Collect(string outputDirectory, out string reason)
	{
		string directory;
		if (!MS_ArenaContentBaker.ResolveOutput(m_Area, outputDirectory, directory, reason))
			return false;
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		array<string> found = {};
		if (!manager || !FileIO.FindFiles(found.Insert, directory, ".et"))
		{
			reason = "could not list generated resources: " + directory + "; restart Workbench without -noThrow and allow script filesystem access";
			return false;
		}
		string area = m_Area.GetName();
		foreach (string file : found)
		{
			string name = MS_ArenaContentBaker.BaseName(file);
			bool receipt = name == area + "_Content.et"
				|| (name.StartsWith(area + "_Content.") && name.Length() == area.Length() + 28
					&& MS_ArenaContentBaker.IsReceiptFile(name));
			if ((!receipt && !MS_ArenaContentBaker.IsPlacementFile(name, area))
				|| PathKey(file) != PathKey(directory + "/" + name))
				continue;
			MetaFile meta = manager.GetMetaFile(file);
			if (!meta)
			{
				reason = "cannot identify generated resource; wait for registration before cleanup: " + file;
				return false;
			}
			ResourceName identity = meta.GetResourceID();
			if (identity.Length() < 19 || !identity.StartsWith("{") || identity.Get(17) != "}")
			{
				reason = "generated resource has no qualified identity: " + file;
				return false;
			}
			string relative = identity.Substring(18, identity.Length() - 18);
			if (!PathKey(file).EndsWith("/" + PathKey(relative)))
			{
				reason = "generated resource identity does not match its file: " + file;
				return false;
			}
			// The Workbench game-project API identifies the base game. The
			// resource's registered path identifies its actual owning add-on.
			string ownerRoot = file.Substring(0, file.Length() - relative.Length() - 1);
			if (!m_sRoot.IsEmpty() && PathKey(m_sRoot) != PathKey(ownerRoot))
			{
				reason = "generated resources have inconsistent add-on roots";
				return false;
			}
			m_sRoot = ownerRoot;
			m_aCandidates.Insert(file);
			m_aIdentities.Insert(identity);
			m_CandidatePaths.Insert(PathKey(file));
			if (receipt)
				m_ReceiptPaths.Insert(PathKey(file));
		}
		m_Log.Write(string.Format("event=sweep_candidates directory=%1 found=%2 candidates=%3 receipts=%4", directory, found.Count(), m_aCandidates.Count(), m_ReceiptPaths.Count()));
		return true;
	}

	// The references of every saved file in the areas' owning add-ons, and the
	// editor's references to any area's candidates.
	protected static bool Scan(WorldEditorAPI api, array<ref MS_ArenaSnapshotCleanup> sweeps, map<string, ref array<string>> rootFiles,
		map<string, ref map<string, string>> fileReferences, map<string, string> editorReferences, out int entities, out string reason)
	{
		set<string> candidateGuids = new set<string>();
		array<string> extensions = {".ent", ".layer", ".et", ".conf"};
		foreach (MS_ArenaSnapshotCleanup sweep : sweeps)
		{
			foreach (ResourceName candidate : sweep.m_aIdentities)
				candidateGuids.Insert(candidate.Substring(0, 18));
			if (sweep.m_aCandidates.IsEmpty() || rootFiles.Contains(PathKey(sweep.m_sRoot)))
				continue;
			array<string> saved = {};
			foreach (string extension : extensions)
			{
				if (!FileIO.FindFiles(saved.Insert, sweep.m_sRoot, extension))
				{
					reason = "could not scan saved project references for " + extension;
					return false;
				}
			}
			rootFiles.Set(PathKey(sweep.m_sRoot), saved);
			foreach (string file : saved)
			{
				if (fileReferences.Contains(PathKey(file)))
					continue;
				map<string, string> references = new map<string, string>();
				if (!ReadReferences(file, references, reason))
					return false;
				fileReferences.Set(PathKey(file), references);
			}
		}
		if (candidateGuids.IsEmpty())
			return true;
		// A terrain world holds over a million editor entities, so skip every
		// prefab that is not a candidate before building any text.
		entities = api.GetEditorEntityCount();
		for (int i; i < entities; i++)
		{
			IEntitySource source = api.GetEditorEntity(i);
			if (!source)
				continue;
			ResourceName snapshot;
			if (MS_ArenaContentBaker.GetSnapshotReference(source, snapshot))
				AddReference(snapshot, editorReferences, "editor_snapshot:" + source.GetID().ToString() + ":" + source.GetName());
			BaseContainer ancestor = source.GetAncestor();
			if (!ancestor)
				continue;
			string prefab = ancestor.GetResourceName();
			if (prefab.Length() >= 18 && candidateGuids.Contains(prefab.Substring(0, 18)))
				AddReference(prefab, editorReferences, "editor_prefab:" + source.GetID().ToString() + ":" + source.GetName());
		}
		return true;
	}

	protected bool Remove(map<string, ref array<string>> rootFiles, map<string, ref map<string, string>> fileReferences,
		map<string, string> editorReferences, int entities, out string reason)
	{
		if (m_aCandidates.IsEmpty())
			return true;
		map<string, string> references = new map<string, string>();
		array<string> saved = rootFiles.Get(PathKey(m_sRoot));
		// Candidates are not roots. Reading every old receipt as a root would
		// retain its prefabs forever, even after all worlds stopped using it.
		foreach (string savedFile : saved)
		{
			if (m_CandidatePaths.Contains(PathKey(savedFile)))
				continue;
			foreach (string fileKey, string fileOrigin : fileReferences.Get(PathKey(savedFile)))
			{
				if (!references.Contains(fileKey))
					references.Set(fileKey, fileOrigin);
			}
		}
		foreach (string editorKey, string editorOrigin : editorReferences)
		{
			if (!references.Contains(editorKey))
				references.Set(editorKey, editorOrigin);
		}
		set<string> keep = new set<string>();
		bool expanded = true;
		while (expanded)
		{
			expanded = false;
			foreach (int i, string file : m_aCandidates)
			{
				if (keep.Contains(file) || !IsReferenced(m_aIdentities[i], references))
					continue;
				string origin;
				if (!references.Find(m_aIdentities[i].Substring(0, 18), origin))
					references.Find(PathKey(m_aIdentities[i].Substring(18, m_aIdentities[i].Length() - 18)), origin);
				m_Log.Write(string.Format("event=keep file=%1 resource=%2 referencedBy=%3", file, m_aIdentities[i], origin));
				if (!ReadReferences(file, references, reason))
					return false;
				keep.Insert(file);
				expanded = true;
			}
		}
		// Finish the reference scan before any deletion. Remove obsolete
		// receipts first so a partial failure cannot leave one pointing at a
		// prefab that this cleanup has already removed.
		int removed, receiptsRemoved;
		for (int pass; pass < 2; pass++)
		{
			foreach (string file : m_aCandidates)
			{
				bool receipt = m_ReceiptPaths.Contains(PathKey(file));
				if (keep.Contains(file) || (pass == 0) != receipt)
					continue;
				m_Log.Write(string.Format("event=delete_begin file=%1 receipt=%2 reason=unreferenced", file, receipt));
				bool deleted = FileIO.DeleteFile(file);
				bool metaDeleted = !FileIO.FileExists(file + ".meta");
				if (deleted && !metaDeleted)
					metaDeleted = FileIO.DeleteFile(file + ".meta");
				m_Log.Write(string.Format("event=delete_result file=%1 fileDeleted=%2 metadataRemovedOrAbsent=%3", file, deleted, metaDeleted));
				if (!deleted || !metaDeleted)
				{
					reason = "could not delete " + file;
					return false;
				}
				removed++;
				if (receipt)
					receiptsRemoved++;
			}
		}
		m_Log.Write(string.Format("event=swept arena=%1 scannedFiles=%2 editorEntities=%3 removed=%4 receiptsRemoved=%5 kept=%6", m_Area.GetName(), saved.Count(), entities, removed, receiptsRemoved, keep.Count()), true);
		return true;
	}

	protected static string PathKey(string path)
	{
		path.Replace("\\", "/");
		path.ToLower();
		return path;
	}

	protected static void AddReference(string value, map<string, string> references, string origin)
	{
		if (value.Length() >= 18 && value.StartsWith("{") && value.Get(17) == "}"
			&& MS_ArenaContentBaker.IsHexDigest(value.Substring(1, 16)))
		{
			string guid = value.Substring(0, 18);
			if (!references.Contains(guid)) references.Set(guid, origin);
			value = value.Substring(18, value.Length() - 18);
		}
		if (value.EndsWith(".et") && !references.Contains(PathKey(value)))
			references.Set(PathKey(value), origin);
	}

	protected static bool IsReferenced(ResourceName identity, map<string, string> references)
	{
		if (identity.Length() < 18)
			return true;
		return references.Contains(identity.Substring(0, 18))
			|| references.Contains(PathKey(identity.Substring(18, identity.Length() - 18)));
	}

	protected static bool ReadReferences(string file, map<string, string> references, out string reason)
	{
		FileHandle handle = FileIO.OpenFile(file, FileMode.READ);
		if (!handle)
		{
			reason = "could not read saved references; no files removed: " + file;
			return false;
		}
		int length = handle.GetLength();
		string text;
		int read = handle.Read(text, length);
		handle.Close();
		if (read != length)
		{
			reason = "could not read all saved references; no files removed: " + file;
			return false;
		}
		array<string> tokens = {};
		text.Split("\"", tokens, false);
		foreach (string token : tokens)
			AddReference(token, references, "file:" + file);
		return true;
	}
}
#endif
