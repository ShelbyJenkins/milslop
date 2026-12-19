#ifdef WORKBENCH
// Temporary entities must be deletable in the same edit action that creates them.
class MS_ArenaSnapshotWorkspaceLayer
{
	int m_iLayer;
	protected WorldEditorAPI m_API;
	protected int m_iScene;
	protected string m_sPreviousLayer;
	protected bool m_bRelock;

	void MS_ArenaSnapshotWorkspaceLayer(WorldEditorAPI api)
	{
		m_iLayer = api.GetCurrentEntityLayerId();
		m_iScene = api.GetCurrentSubScene();
		if (!MS_ArenaSnapshotBatch.RefreshesAllAreas() || !api.IsEntityLayerLockedHierarchy(m_iScene, m_iLayer))
			return;

		m_API = api;
		int defaultLayer = api.GetSubsceneLayerId(m_iScene, "default");
		m_bRelock = api.IsEntityLayerLocked(m_iScene, defaultLayer);
		if (m_bRelock)
			api.UnlockEntityLayer(m_iScene, defaultLayer);
		// Native clones use the active layer even with a parent on another layer.
		// The default layer has no parent folder lock to release.
		if (m_iLayer != defaultLayer)
		{
			m_sPreviousLayer = api.GetActiveSubsceneLayer(m_iScene);
			api.SetActiveSubsceneLayer(m_iScene, "default");
			m_iLayer = defaultLayer;
		}
	}

	void ~MS_ArenaSnapshotWorkspaceLayer()
	{
		if (!m_sPreviousLayer.IsEmpty())
			m_API.SetActiveSubsceneLayer(m_iScene, m_sPreviousLayer);
		if (m_bRelock)
			m_API.LockEntityLayer(m_iScene, m_iLayer);
	}
}

// Generate missing snapshot resources and publish an immutable receipt. Existing
// generated files are never rewritten. New resources need editor updates to
// register; defer receipt creation too, since writing it in the hashing frame
// detached authored prefab members. An existing receipt can publish immediately.
class MS_ArenaSnapshotRefresh
{
	protected static ref MS_ArenaSnapshotRefresh s_Pending;
	protected static ref MS_ArenaSnapshotRefresh s_Interrupted;
	protected static string s_LastFailure;
	protected WorldEditorAPI m_API;
	protected BaseWorld m_World;
	protected EntityID m_SourceId;
	protected string m_sAreaName;
	protected string m_sWorldPath;
	protected string m_sOutputDirectory;
	protected string m_sPrefix;
	protected string m_sReceiptFile;
	protected string m_sCurtain;
	protected ResourceName m_Snapshot;
	protected ref MS_ArenaSnapshotLog m_Log;
	protected ref array<string> m_Keys = {};
	protected ref array<string> m_Positions = {};
	protected ref array<string> m_EntryFiles = {};
	protected ref array<string> m_EntryContents = {};
	protected ref array<string> m_WaitFiles = {};
	protected int m_iCreated;
	protected MS_ArenaAutoContentComponent m_Owner;
	protected int m_iStarted;
	protected bool m_bFinishing;

	static bool IsPending()
	{
		return s_Pending != null;
	}

	static void ExcludeEditTime(int milliseconds)
	{
		if (s_Pending) s_Pending.m_iStarted += milliseconds;
	}

	static bool StepPending()
	{
		if (!s_Pending)
			return false;
		s_Pending.ResumePending();
		return true;
	}

	static string GetLastFailure()
	{
		return s_LastFailure;
	}

	static MS_ArenaSnapshotRefresh GetInterrupted()
	{
		return s_Interrupted;
	}

	static void Cancel(string reason)
	{
		s_Interrupted = null;
		if (!s_Pending)
			return;
		MS_ArenaSnapshotRefresh job = s_Pending;
		job.Finish(reason);
	}

	// True means accepted; the completion event is emitted by Publish.
	static bool Start(WorldEditorAPI api, IEntitySource arena, ResourceName snapshot, string outputDirectory, out string reason,
		MS_ArenaSnapshotRefresh interrupted = null)
	{
		MS_ArenaSnapshotLog log = new MS_ArenaSnapshotLog("refresh", api, arena);
		bool accepted = StartLogged(api, arena, snapshot, outputDirectory, reason, log, interrupted);
		if (!accepted) log.Finish(false, reason);
		return accepted;
	}

	protected static bool StartLogged(WorldEditorAPI api, IEntitySource arena, ResourceName snapshot, string outputDirectory,
		out string reason, MS_ArenaSnapshotLog log, MS_ArenaSnapshotRefresh interrupted)
	{
		reason = "";
		log.Write("event=previous_receipt resource=" + snapshot);
		if (s_Pending || !api || !arena || api.IsGameMode() || api.IsPrefabEditMode()
			|| api.IsDoingEditAction() || api.UndoOrRedoIsRestoring())
		{
			reason = "refresh requires an idle World Editor with no pending snapshot refresh";
			return false;
		}
		string directory;
		s_LastFailure = "";
		s_Interrupted = null;
		if (!MS_ArenaContentBaker.ResolveOutput(arena, outputDirectory, directory, reason))
			return false;
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!manager)
		{
			reason = "Resource Manager is unavailable";
			return false;
		}
		string prefix = directory + "/" + arena.GetName();
		if (!MS_ArenaSnapshotBatch.RefreshesAllAreas() && (api.IsEntityLayerLockedHierarchy(arena.GetSubScene(), arena.GetLayerID())
			|| api.IsEntityLayerLockedHierarchy(api.GetCurrentSubScene(), api.GetCurrentEntityLayerId())))
		{
			reason = "unlock the active layer and the area's layer";
			return false;
		}
		MS_ArenaSnapshotRefresh job = new MS_ArenaSnapshotRefresh();
		job.m_API = api;
		job.m_Log = log;
		job.m_World = api.GetWorld();
		job.m_SourceId = arena.GetID();
		job.m_sAreaName = arena.GetName();
		IEntity arenaEntity = api.SourceToEntity(arena);
		if (arenaEntity)
			job.m_Owner = MS_ArenaAutoContentComponent.Cast(arenaEntity.FindComponent(MS_ArenaAutoContentComponent));
		if (!job.m_Owner)
		{
			reason = "area has no automatic content component";
			return false;
		}
		api.GetWorldPath(job.m_sWorldPath);
		job.m_sOutputDirectory = outputDirectory;
		job.m_sPrefix = prefix;
		job.m_Snapshot = snapshot;
		if (interrupted && (interrupted.m_World != job.m_World || interrupted.m_sWorldPath != job.m_sWorldPath
			|| interrupted.m_SourceId != job.m_SourceId || interrupted.m_sAreaName != job.m_sAreaName
			|| interrupted.m_Snapshot != snapshot || interrupted.m_sOutputDirectory != outputDirectory))
		{
			reason = "snapshot preparation cancelled because its world, area or output settings changed";
			return false;
		}
		MS_ArenaContentSnapshot previous;
		if (IsAvailable(snapshot)) previous = MS_ArenaContentSnapshot.Load(snapshot);
		MS_ArenaContentSource captured = MS_ArenaContentSource.Capture(arena, api.GetWorld(), true);
		if (!job.CaptureCurtain(arena, job.m_sCurtain, reason)
			|| !HashEntries(api, captured, prefix, job.m_EntryFiles, job.m_EntryContents, reason, log, "prepare"))
			return false;
		ReportMovedParts(arena, captured, job.m_EntryFiles, previous);
		foreach (MS_ArenaContentSourceEntry entry : captured.m_aEntries)
			job.m_Keys.Insert(entry.m_sKey);
		MS_ArenaContentSnapshot.CopyPositions(captured.m_aEntries, job.m_Positions);
		if (interrupted && !interrupted.MatchesCapture(captured, job.m_EntryFiles, job.m_EntryContents,
			job.m_Positions, job.m_sCurtain, reason))
			return false;
		// Content whose file exists is reused as it is. Only missing files are
		// created, from fresh clones, because the hashed clone carries a
		// temporary resource identity.
		array<string> create = {};
		set<string> checked = new set<string>();
		foreach (string file : job.m_EntryFiles)
		{
			if (!checked.Insert(file))
				continue;
			string failure = RegistrationFailure(manager, file);
			log.Write(string.Format("event=resource_decision file=%1 registration=%2", file, failure));
			if (failure.IsEmpty())
				continue;
			if (MS_ArenaContentBaker.FileExists(file))
			{
				if (!manager.RegisterResourceFile(file, false))
				{
					reason = "snapshot resource registration request failed: " + file + ": " + failure;
					return false;
				}
				job.m_WaitFiles.Insert(file);
			}
			else
				create.Insert(file);
		}
		if (!create.IsEmpty())
		{
			if (!api.BeginEntityAction("Prepare arena snapshot resources"))
			{
				reason = "could not begin snapshot preparation";
				return false;
			}
			MS_ArenaSnapshotWorkspaceLayer layer = new MS_ArenaSnapshotWorkspaceLayer(api);
			IEntitySource workspace = api.CreateEntity("GenericEntity", "", layer.m_iLayer, null, vector.Zero, vector.Zero);
			bool valid = workspace != null;
			for (int i; valid && i < job.m_EntryFiles.Count(); i++)
			{
				string file = job.m_EntryFiles[i];
				if (!create.Contains(file))
					continue;
				create.RemoveItem(file);
				map<IEntitySource, string> names = new map<IEntitySource, string>();
				bool addedReplication;
				IEntitySource clone = MS_ArenaContentBaker.CreatePlacementClone(api, captured, i, workspace, names, addedReplication, reason);
				valid = clone && MS_ArenaPrefabSynchronizer.CreateTemplate(api, clone, names, file, reason);
				if (clone && !api.DeleteEntity(clone))
					valid = false;
				if (!valid)
				{
					if (reason.IsEmpty())
						reason = "could not create snapshot prefab " + file;
					break;
				}
				job.m_WaitFiles.Insert(file);
				job.m_iCreated++;
				log.Write("event=created file=" + file);
			}
			if (workspace && !api.DeleteEntity(workspace))
				valid = false;
			api.EndEntityAction();
			if (!valid)
			{
				if (reason.IsEmpty())
					reason = "could not prepare new snapshot resources";
				return false;
			}
		}
		if (job.m_WaitFiles.IsEmpty() && job.PublishNow(arena, snapshot, outputDirectory))
			return true;
		s_Pending = job;
		job.m_iStarted = System.GetTickCount();
		job.m_Owner.m_EditorRefreshRemoved = new ScriptInvoker();
		job.m_Owner.m_EditorRefreshRemoved.Insert(job.Removed);
		PrintFormat("MS_ARENA_SNAPSHOT event=preparing arena=%1 resources=%2 created=%3", arena.GetName(), job.m_WaitFiles.Count(), job.m_iCreated);
		return true;
	}

	protected bool CaptureCurtain(IEntitySource arena, out string data, out string reason)
	{
		MS_ArenaEntityClosed zone = MS_ArenaEntityClosed.Cast(m_API.SourceToEntity(arena));
		if (!zone) return true;
		RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(zone.FindComponent(RV_ZoneConfigurationComponent));
		if (configuration && RV_CurtainLayoutResolver.BakeGeometry(configuration, data, reason))
			return true;
		reason = "could not bake curtain geometry for " + m_sAreaName + ": " + reason;
		return false;
	}

	// When every file already exists, publish in the hashing step, where no
	// edit can land between hashing and publishing.
	protected bool PublishNow(IEntitySource arena, ResourceName snapshot, string outputDirectory)
	{
		string receiptFile, reason;
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (!MS_ArenaContentBaker.PrepareReceipt(m_API, arena, outputDirectory, m_Keys, m_EntryFiles,
			m_Positions, m_sCurtain, receiptFile, reason, false)
			|| receiptFile.IsEmpty() || !RegistrationFailure(manager, receiptFile).IsEmpty())
			return false;
		MS_ArenaContentBaker.Publish(m_API, arena, snapshot, receiptFile, m_Keys, m_EntryFiles,
			m_Positions, m_sCurtain, m_iCreated, reason);
		Finish(reason);
		return true;
	}

	// Inherited containers are shared; even an empty local override is distinct.
	// Components are the "components" object array. Only the root fields
	// normalized by export may differ.
	protected static bool IsUnmodifiedPrefab(IEntitySource source, IEntitySource prefab, bool root = true)
	{
		if (!source || !prefab || source.GetAncestor() != prefab || source.GetClassName() != prefab.GetClassName()
			|| (!root && source.GetName() != prefab.GetName()) || source.GetNumChildren() != prefab.GetNumChildren())
			return false;
		for (int variable; variable < source.GetNumVars(); variable++)
		{
			string key = source.GetVarName(variable);
			if (root && (key == "coords" || key == "angles" || key == "scale")) continue;
			if (source.IsVariableSetDirectly(key)) return false;
			if (source.GetDataVarType(variable) == DataVarType.OBJECT
				&& source.GetObject(key) != prefab.GetObject(key)) return false;
			if (source.GetDataVarType(variable) != DataVarType.OBJECT_ARRAY) continue;
			BaseContainerList objects = source.GetObjectArray(key);
			BaseContainerList inherited = prefab.GetObjectArray(key);
			int count, inheritedCount;
			if (objects) count = objects.Count();
			if (inherited) inheritedCount = inherited.Count();
			if (count != inheritedCount) return false;
			for (int item; item < count; item++)
				if (objects.Get(item) != inherited.Get(item)) return false;
		}
		for (int child; child < source.GetNumChildren(); child++)
			if (!IsUnmodifiedPrefab(source.GetChild(child), prefab.GetChild(child), false)) return false;
		return true;
	}

	// Return one content-derived file per placement, exporting equivalent
	// unmodified prefabs once per pass. Temporary clones share one edit action.
	protected static bool HashEntries(WorldEditorAPI api, MS_ArenaContentSource captured,
		string prefix, array<string> files, array<string> serialized, out string reason, MS_ArenaSnapshotLog log, string phase)
	{
		files.Clear();
		serialized.Clear();
		map<string, string> contents = new map<string, string>();
		if (!api.BeginEntityAction("Hash arena snapshot content"))
		{
			reason = "could not begin snapshot hashing";
			return false;
		}
		MS_ArenaSnapshotWorkspaceLayer layer = new MS_ArenaSnapshotWorkspaceLayer(api);
		IEntitySource workspace = api.CreateEntity("GenericEntity", "", layer.m_iLayer, null, vector.Zero, vector.Zero);
		bool valid = workspace != null;
		array<IEntitySource> clones = {};
		array<ref map<IEntitySource, string>> names = {};
		map<IEntitySource, int> unmodified = new map<IEntitySource, int>();
		array<int> representatives = {}, cloneEntries = {};
		array<bool> addedRoots = {};
		for (int c; valid && c < captured.m_aEntries.Count(); c++)
		{
			IEntitySource source = captured.m_aEntries[c].m_Source;
			IEntitySource prefab;
			BaseContainer ancestor = source.GetAncestor();
			if (ancestor && !ancestor.GetParent()) prefab = ancestor.ToEntitySource();
			if (prefab && !IsUnmodifiedPrefab(source, prefab)) prefab = null;
			int representative;
			if (prefab && unmodified.Find(prefab, representative))
			{
				representatives.Insert(representative);
				continue;
			}
			representatives.Insert(clones.Count());
			if (prefab) unmodified.Insert(prefab, clones.Count());
			map<IEntitySource, string> cloneNames = new map<IEntitySource, string>();
			bool addedReplication;
			IEntitySource clone = MS_ArenaContentBaker.CreatePlacementClone(api, captured, c, workspace, cloneNames, addedReplication, reason);
			valid = clone != null;
			if (valid)
			{
				clones.Insert(clone);
				names.Insert(cloneNames);
				cloneEntries.Insert(c);
				addedRoots.Insert(addedReplication);
			}
		}
		array<string> texts = {};
		if (valid)
			valid = MS_ArenaSnapshotHasher.Serialize(api, workspace, clones, names, texts, reason, log, phase);
		foreach (int d, IEntitySource done : clones)
		{
			if (!api.DeleteEntity(done) && valid)
			{
				valid = false;
				reason = "could not remove the temporary placement " + captured.m_aEntries[cloneEntries[d]].m_sPath;
			}
		}
		array<string> preparedFiles = {};
		for (int i; valid && i < texts.Count(); i++)
		{
			string normalized;
			string file = prefix + "_" + MS_ArenaSnapshotHasher.HashOf(texts[i], addedRoots[i], normalized) + ".et";
			string previous;
			// A hash is a lookup key, not proof of equality. Reject a collision
			// between new placements or an externally modified generated file.
			bool compared = contents.Find(file, previous);
			bool mismatch = compared && previous != normalized;
			string comparison = "same_pass";
			if (!compared && MS_ArenaContentBaker.FileExists(file))
			{
				previous = MS_ArenaSnapshotHasher.Normalize(MS_ArenaSnapshotHasher.ReadGeneratedText(file), addedRoots[i]);
				mismatch = previous != normalized;
				comparison = "saved_prefab";
			}
			if (mismatch)
			{
				MS_ArenaSnapshotHasher.LogDifference(comparison, captured.m_aEntries[cloneEntries[i]].m_sPath, file, previous, normalized);
				valid = false;
				reason = "generated prefab content differs from its hash; previous snapshot retained: " + file;
			}
			else
			{
				contents.Set(file, normalized);
				preparedFiles.Insert(file);
				texts[i] = normalized;
			}
		}
		if (valid)
		{
			foreach (int prepared : representatives)
			{
				files.Insert(preparedFiles[prepared]);
				serialized.Insert(texts[prepared]);
			}
		}
		if (workspace && !api.DeleteEntity(workspace))
		{
			valid = false;
			reason = "could not remove the arena snapshot workspace";
		}
		api.EndEntityAction();
		if (!valid && reason.IsEmpty())
			reason = "could not hash the arena's placements";
		return valid;
	}

	// ResourceName.GetPath resolves the GUID and logs an error when an old cache is missing.
	protected static bool IsAvailable(string identity)
	{
		int separator = identity.IndexOf("}") + 1;
		string path;
		return separator > 0 && separator < identity.Length()
			&& Workbench.GetAbsolutePath(identity.Substring(separator, identity.Length() - separator), path, true)
			&& Workbench.GetResourceName(path) == identity;
	}

	// Warn when an editor move or snap wrote transform overrides onto inherited parts.
	protected static void ReportMovedParts(IEntitySource arena, MS_ArenaContentSource captured, array<string> files, MS_ArenaContentSnapshot previous)
	{
		if (!previous || !previous.m_aKeys || !previous.m_aPrefabs)
			return;
		int moved;
		foreach (int i, MS_ArenaContentSourceEntry entry : captured.m_aEntries)
		{
			int saved = previous.m_aKeys.Find(entry.m_sKey);
			if (saved < 0 || saved >= previous.m_aPrefabs.Count())
				continue;
			ResourceName prefab = previous.m_aPrefabs[saved];
			if (prefab.EndsWith("/" + MS_ArenaContentBaker.BaseName(files[i])) || !IsAvailable(prefab))
				continue;
			Resource resource = Resource.Load(prefab);
			if (!resource || !resource.IsValid() || !resource.GetResource().ToEntitySource())
				continue;
			string placement = entry.m_Source.GetName();
			if (placement.IsEmpty())
				placement = FilePath.StripPath(MS_ArenaContentSource.AncestorName(entry.m_Source)) + " at " + entry.m_aTransform[3].ToString(false);
			moved += ReportMovedChildren(arena.GetName(), placement, entry.m_Source, resource.GetResource().ToEntitySource());
		}
		if (moved > 0)
			PrintFormat("MS_ARENA_SNAPSHOT event=parts_moved arena=%1 parts=%2: prop parts moved since the last snapshot; if that was not intended, undo the move or use Restore to Prefab Value on their Coords and Angles, then refresh",
				arena.GetName(), moved, level: LogLevel.WARNING);
	}

	// Pairs each prefab member with the same member of the saved placement and
	// reports a change of 1 cm or 0.5 degrees in its transform.
	protected static int ReportMovedChildren(string arena, string placement, IEntitySource current, IEntitySource saved)
	{
		int moved;
		for (int i; i < current.GetNumChildren(); i++)
		{
			IEntitySource part = current.GetChild(i);
			if (!MS_ArenaContentSource.IsNativeChild(part))
				continue;
			int member = MS_ArenaContentSource.MemberIndex(part);
			IEntitySource before;
			for (int j; !before && j < saved.GetNumChildren(); j++)
			{
				IEntitySource candidate = saved.GetChild(j);
				if (MS_ArenaContentSource.IsNativeChild(candidate) && MS_ArenaContentSource.MemberIndex(candidate) == member)
					before = candidate;
			}
			if (!before)
				continue;
			vector coords, savedCoords, angles, savedAngles;
			part.Get("coords", coords);
			before.Get("coords", savedCoords);
			part.Get("angles", angles);
			before.Get("angles", savedAngles);
			float distance = vector.Distance(coords, savedCoords);
			float turn;
			for (int axis; axis < 3; axis++)
				turn = Math.Max(turn, Math.AbsFloat(Math.Repeat(angles[axis] - savedAngles[axis] + 180, 360) - 180));
			if (distance >= 0.01 || turn >= 0.5)
			{
				// Parts are named in their prefab, not in the world.
				string name = part.GetAncestor().GetName();
				if (name.IsEmpty())
					name = part.GetClassName() + " #" + member.ToString();
				PrintFormat("MS_ARENA_SNAPSHOT event=part_moved arena=%1 placement=%2 part=%3 moved=%4m turned=%5deg from=%6 to=%7",
					arena, placement, name, distance.ToString(-1, 3), turn.ToString(-1, 1), savedCoords.ToString(false), coords.ToString(false), level: LogLevel.WARNING);
				moved++;
			}
			moved += ReportMovedChildren(arena, placement, part, before);
		}
		return moved;
	}

	protected static string RegistrationFailure(ResourceManager manager, string file)
	{
		if (!MS_ArenaContentBaker.FileExists(file))
			return "resource file missing";
		MetaFile meta = manager.GetMetaFile(file);
		if (!meta)
			return "metadata unavailable in Resource Manager";
		ResourceName identity = meta.GetResourceID();
		if (identity.IsEmpty())
			return "metadata resource identity is empty";
		ResourceName registered = Workbench.GetResourceName(file);
		if (registered != identity)
			return string.Format("resource identity mismatch: metadata='%1' registered='%2'", identity, registered);
		return "";
	}

	protected void ResumePending()
	{
		ResourceName snapshot;
		string directory, reason;
		IEntitySource arena = MS_ArenaContentPluginSelection.FindNamedArea(m_API, m_sAreaName, snapshot, directory);
		if (!arena)
			reason = "snapshot refresh cancelled because the area was removed";
		else if (!m_Owner || m_API.SourceToEntity(arena) != m_Owner.GetOwner() || arena.GetID() != m_SourceId
			|| snapshot != m_Snapshot || directory != m_sOutputDirectory)
			reason = "snapshot preparation cancelled because its area or output settings changed";
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		if (reason.IsEmpty() && !manager)
			reason = "Resource Manager is unavailable";
		if (reason.IsEmpty())
		{
			foreach (string file : m_WaitFiles)
			{
				string failure = RegistrationFailure(manager, file);
				if (failure.IsEmpty())
					continue;
				if (System.GetTickCount(m_iStarted) <= 15000)
					return;
				m_Log.Write(string.Format("event=registration_blocked file=%1 reason=%2", file, failure), true);
				if (reason.IsEmpty())
					reason = "snapshot resource registration timed out: " + file + ": " + failure;
			}
		}
		if (reason.IsEmpty())
		{
			if (m_sReceiptFile.IsEmpty())
			{
				if (!MS_ArenaContentBaker.PrepareReceipt(m_API, arena, m_sOutputDirectory, m_Keys, m_EntryFiles,
					m_Positions, m_sCurtain, m_sReceiptFile, reason))
				{
					Finish(reason);
					return;
				}
				m_WaitFiles.Clear();
				m_WaitFiles.Insert(m_sReceiptFile);
				m_iStarted = System.GetTickCount();
				return;
			}
			// Edits during the wait would pair a placement with stale content.
			MS_ArenaContentSource current = MS_ArenaContentSource.Capture(arena, m_World, true);
			array<string> files = {};
			array<string> serialized = {};
			array<string> positions = {};
			MS_ArenaContentSnapshot.CopyPositions(current.m_aEntries, positions);
			string curtain;
			if (!HashEntries(m_API, current, m_sPrefix, files, serialized, reason, m_Log, "verify"))
				reason = "could not verify the arena's placements after registration: " + reason;
			else if (CaptureCurtain(arena, curtain, reason))
				MatchesCapture(current, files, serialized, positions, curtain, reason);
		}
		if (reason.IsEmpty())
		{
			m_Log.Write(string.Format("event=publish previous=%1 next=%2", m_Snapshot, m_sReceiptFile));
			MS_ArenaContentBaker.Publish(m_API, arena, m_Snapshot, m_sReceiptFile, m_Keys, m_EntryFiles,
				m_Positions, m_sCurtain, m_iCreated, reason);
		}
		Finish(reason);
	}

	protected bool MatchesCapture(MS_ArenaContentSource current, array<string> files, array<string> contents,
		array<string> positions, string curtain, out string reason)
	{
		reason = "arena content, copy positions or curtain changed during preparation; refresh again";
		if (curtain != m_sCurtain || current.m_aEntries.Count() != m_Keys.Count() || positions.Count() != m_Positions.Count())
			return false;
		foreach (int i, MS_ArenaContentSourceEntry entry : current.m_aEntries)
		{
			int before = m_Keys.Find(entry.m_sKey);
			if (before < 0 || (!positions.IsEmpty() && positions[i] != m_Positions[before]))
				return false;
			if (files[i] != m_EntryFiles[before] || contents[i] != m_EntryContents[before])
			{
				MS_ArenaSnapshotHasher.LogDifference("verification_pass", entry.m_sPath,
					m_EntryFiles[before], m_EntryContents[before], contents[i]);
				return false;
			}
		}
		reason = "";
		return true;
	}

	protected void Removed()
	{
		if (m_bFinishing)
			return;
		m_bFinishing = true;
		s_Interrupted = this;
		s_Pending = null;
		s_LastFailure = "snapshot preparation cancelled because its area was removed or reloaded";
		m_Log.Finish(false, s_LastFailure);
	}

	protected void Finish(string reason)
	{
		s_Interrupted = null;
		m_Log.Finish(reason.IsEmpty(), reason);
		s_LastFailure = reason;
		m_bFinishing = true;
		if (m_Owner)
			m_Owner.m_EditorRefreshRemoved = null;
		s_Pending = null;
	}
}
#endif
