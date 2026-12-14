#ifdef WORKBENCH
class MS_ArenaContentBaker
{
	// FileIO only accepts engine filesystem paths, while native template export
	// uses absolute paths. Ask Workbench about existence before creating a file;
	// treating an existing template as missing rewrites its registered identity.
	static bool FileExists(string path)
	{
		string absolute;
		return Workbench.GetAbsolutePath(path, absolute, true);
	}

	static bool ResolveOutput(IEntitySource arena, string outputDirectory, out string directory, out string reason)
	{
		directory = "";
		int colon = outputDirectory.IndexOf(":");
		if (!arena || arena.GetName().IsEmpty() || !SCR_FileIOHelper.IsValidFileName(arena.GetName())
			|| !outputDirectory.StartsWith("$") || colon < 2 || outputDirectory.Contains("..") || outputDirectory.Contains("\\"))
		{
			reason = "content snapshot needs a named area and an add-on cache directory: $Project:Prefabs/Generated/Project/...";
			return false;
		}
		string project = outputDirectory.Substring(1, colon - 1);
		string cache = "$" + project + ":Prefabs/Generated/" + project;
		string projectRoot;
		if ((outputDirectory != cache && !outputDirectory.StartsWith(cache + "/"))
			|| !Workbench.GetAbsolutePath("$" + project + ":", projectRoot, true)
			|| !Workbench.GetAbsolutePath(outputDirectory, directory, false))
		{
			reason = "snapshot output must belong to the loaded add-on's generated cache: " + cache;
			return false;
		}
		if (!FileExists(outputDirectory) && !FileIO.MakeDirectory(outputDirectory))
		{
			reason = "could not create snapshot cache directory: " + outputDirectory;
			return false;
		}
		return true;
	}

	static bool ResolvePrefabs(ResourceManager manager, array<string> files, array<ResourceName> prefabs, out string reason)
	{
		prefabs.Clear();
		map<string, ResourceName> resolved = new map<string, ResourceName>();
		foreach (string file : files)
		{
			ResourceName identity;
			if (resolved.Find(file, identity))
			{
				prefabs.Insert(identity);
				continue;
			}
			MetaFile meta = manager.GetMetaFile(file);
			if (!meta || !FileExists(file))
			{
				reason = "exported prefab is missing or unregistered: " + file;
				return false;
			}
			identity = meta.GetResourceID();
			Resource resource = Resource.Load(identity);
			if (!resource || !resource.IsValid() || !resource.GetResource().ToEntitySource()
				|| resource.GetResource().GetResourceName() != identity)
			{
				reason = "exported prefab could not be loaded under its registered identity: " + identity;
				return false;
			}
			if (!MS_PrefabOwnershipComponent.IsComplete(resource.GetResource().ToEntitySource()))
			{
				reason = "exported prefab has unowned members; check inherited child IDs: " + identity;
				return false;
			}
			resolved.Insert(file, identity);
			prefabs.Insert(identity);
		}
		return true;
	}

	// The receipt is immutable too. A failure can strand a new file, but cannot
	// invalidate either the saved world's receipt or the editor's current one.
	// Without write, a receipt that does not exist yet comes back empty.
	static bool PrepareReceipt(WorldEditorAPI api, IEntitySource arena, string outputDirectory,
		array<string> keys, array<string> files, array<string> positions, out string receiptFile, out string reason, bool write = true)
	{
		string directory;
		if (!ResolveOutput(arena, outputDirectory, directory, reason))
			return false;
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		array<ResourceName> prefabs = {};
		if (!manager || keys.Count() != files.Count() || (!positions.IsEmpty() && positions.Count() != keys.Count()))
		{
			reason = "receipt preparation requires the Resource Manager and one prefab per placement";
			return false;
		}
		// Saving can reorder siblings. A cache-free build must choose the same receipt.
		array<string> orderedKeys = {};
		orderedKeys.Copy(keys);
		orderedKeys.Sort();
		array<string> orderedFiles = {};
		array<string> orderedPositions = {};
		foreach (string orderedKey : orderedKeys)
		{
			int sourceIndex = keys.Find(orderedKey);
			if (orderedFiles.Count() > 0 && orderedKeys[orderedFiles.Count() - 1] == orderedKey)
			{
				reason = "snapshot contains duplicate placement keys: " + orderedKey;
				return false;
			}
			orderedFiles.Insert(files[sourceIndex]);
			if (!positions.IsEmpty()) orderedPositions.Insert(positions[sourceIndex]);
		}
		keys = orderedKeys;
		positions = orderedPositions;
		if (!ResolvePrefabs(manager, orderedFiles, prefabs, reason))
			return false;
		string content = "arena-receipt-v1\n";
		array<string> geometry = {};
		MS_ArenaEntityClosed zone = MS_ArenaEntityClosed.Cast(api.SourceToEntity(arena));
		if (zone)
		{
			RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(zone.FindComponent(RV_ZoneConfigurationComponent));
			string data;
			if (!configuration || !RV_CurtainLayoutResolver.BakeGeometry(configuration, data, reason))
			{
				reason = "could not bake curtain geometry for " + arena.GetName() + ": " + reason;
				return false;
			}
			geometry.Insert(data.Hash().ToString());
			geometry.Insert(data);
			content += "curtain:" + data;
		}
		foreach (int i, string key : keys)
		{
			string prefab = prefabs[i];
			content += key.Length().ToString() + ":" + key + prefab.Length().ToString() + ":" + prefab;
			if (!positions.IsEmpty())
				content += positions[i].Length().ToString() + ":" + positions[i];
		}
		receiptFile = directory + "/" + arena.GetName() + "_Content." + MS_ArenaSnapshotHasher.HashText(content) + ".et";
		if (FileExists(receiptFile))
		{
			if (manager.GetMetaFile(receiptFile))
				return true;
			reason = "snapshot receipt has no registered metadata: " + receiptFile;
			return false;
		}
		if (!write)
		{
			receiptFile = "";
			return true;
		}
		if (!api.BeginEntityAction("Prepare arena snapshot receipt"))
		{
			reason = "could not begin receipt preparation";
			return false;
		}
		MS_ArenaSnapshotWorkspaceLayer layer = new MS_ArenaSnapshotWorkspaceLayer(api);
		IEntitySource receipt = api.CreateEntity("{DAF40CEBC80B4A4E}Prefabs/Authoring/MS_ArenaContentSnapshot.et", "", layer.m_iLayer, null, vector.Zero, vector.Zero);
		bool valid = receipt && MS_ArenaPrefabSynchronizer.WriteStrings(api, receipt, null, "m_aKeys", keys)
			&& MS_ArenaPrefabSynchronizer.WriteResources(api, receipt, null, "m_aPrefabs", prefabs)
			&& (positions.IsEmpty() || MS_ArenaPrefabSynchronizer.WriteStrings(api, receipt, null, "m_aPositions", positions))
			&& (geometry.IsEmpty() || MS_ArenaPrefabSynchronizer.WriteStrings(api, receipt, null, "m_aCurtainGeometry", geometry))
			&& api.CreateEntityTemplate(receipt, receiptFile);
		if (receipt && !api.DeleteEntity(receipt))
			valid = false;
		api.EndEntityAction();
		if (!valid)
			reason = "could not prepare the new snapshot receipt; previous snapshot retained: " + receiptFile;
		return valid;
	}

	protected static bool SameReceipt(MS_ArenaContentSnapshot snapshot, array<string> keys,
		array<ResourceName> prefabs, array<string> positions)
	{
		if (!snapshot || !snapshot.m_aKeys || !snapshot.m_aPrefabs || snapshot.m_aKeys.Count() != keys.Count()
			|| snapshot.m_aPrefabs.Count() != prefabs.Count() || snapshot.m_aPositions.Count() != positions.Count())
			return false;
		foreach (int i, string key : keys)
		{
			int saved = snapshot.m_aKeys.Find(key);
			if (saved < 0 || snapshot.m_aPrefabs[saved] != prefabs[i]
				|| (!positions.IsEmpty() && snapshot.m_aPositions[saved] != positions[i]))
				return false;
		}
		return true;
	}

	// Publication changes just one world property after the complete registered
	// receipt has been checked. No resource referenced by the world is edited.
	static bool Publish(WorldEditorAPI api, IEntitySource arena, ResourceName currentSnapshot, string receiptFile,
		array<string> keys, array<string> files, array<string> positions, int created, out string reason)
	{
		reason = "";
		if (!api || api.IsGameMode() || api.IsPrefabEditMode() || api.IsDoingEditAction() || api.UndoOrRedoIsRestoring())
		{
			reason = "refresh requires an idle World Editor in world edit mode";
			return false;
		}
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		MetaFile meta;
		if (manager)
			meta = manager.GetMetaFile(receiptFile);
		if (!meta || !FileExists(receiptFile))
		{
			reason = "snapshot receipt is missing or unregistered: " + receiptFile;
			return false;
		}
		ResourceName identity = meta.GetResourceID();
		Resource receiptResource = Resource.Load(identity);
		if (!receiptResource || !receiptResource.IsValid() || receiptResource.GetResource().GetResourceName() != identity)
		{
			reason = "new snapshot receipt could not be loaded under its registered identity: " + identity;
			return false;
		}
		MS_ArenaContentSnapshot snapshot = MS_ArenaContentSnapshot.Load(identity);
		array<ResourceName> prefabs = {};
		if (!ResolvePrefabs(manager, files, prefabs, reason))
			return false;
		if (!SameReceipt(snapshot, keys, prefabs, positions)
			|| (MS_ArenaEntityClosed.Cast(api.SourceToEntity(arena)) && MS_ArenaContentSnapshot.LoadCurtainGeometry(identity).IsEmpty()))
		{
			reason = "new snapshot receipt does not match the captured content; previous snapshot retained: " + identity;
			return false;
		}
		ResourceName actual;
		if (!GetSnapshotReference(arena, actual) || actual != currentSnapshot)
		{
			reason = "area's snapshot reference changed during preparation; refresh again";
			return false;
		}
		bool changed = identity != currentSnapshot;
		// Cache preparation rebuilds what the saved world names; another receipt means that reference is stale.
		if (changed && MS_ArenaSnapshotBatch.KeepsReferences())
		{
			reason = "saved snapshot reference is stale or not reproducible; refresh " + arena.GetName()
				+ " in Workbench, save and commit: " + currentSnapshot + " now gives " + identity;
			return false;
		}
		if (changed)
		{
			if (arena.GetSubScene() != api.GetCurrentSubScene())
			{
				reason = "open the world that owns this area to save its changed snapshot: " + arena.GetName();
				return false;
			}
			// Workbench can write the reference while the area's layer stays locked.
			if (!MS_ArenaSnapshotBatch.RefreshesAllAreas() && api.IsEntityLayerLockedHierarchy(arena.GetSubScene(), arena.GetLayerID()))
			{
				reason = "unlock the area's layer so its snapshot reference can be written";
				return false;
			}
			if (!api.BeginEntityAction("Refresh arena snapshot"))
			{
				reason = "could not begin the snapshot edit action";
				return false;
			}
			bool valid = SetSnapshotReference(api, arena, identity) && GetSnapshotReference(arena, actual) && actual == identity;
			if (!valid)
			{
				// Defensive recovery for a setter that changed a value before
				// reporting failure. Both receipt versions remain intact.
				SetSnapshotReference(api, arena, currentSnapshot);
				reason = "could not assign the arena's snapshot reference; previous receipt retained";
			}
			api.EndEntityAction();
			if (!valid)
				return false;
		}
		array<string> distinct = {};
		foreach (string file : files)
			if (!distinct.Contains(file))
				distinct.Insert(file);
		PrintFormat("MS_ARENA_SNAPSHOT event=complete arena=%1 placements=%2 resource=%3 changed=%4 receiptChanged=%5 prefabs=%6",
			arena.GetName(), prefabs.Count(), identity, created, changed, distinct.Count());
		return true;
	}

	static bool GetSnapshotReference(IEntitySource arena, out ResourceName value)
	{
		for (int component; component < arena.GetComponentCount(); component++)
		{
			IEntityComponentSource settings = arena.GetComponent(component);
			if (settings.GetClassName() == "MS_ArenaAutoContentComponent")
				return settings.Get("m_rSnapshot", value);
		}
		return false;
	}

	protected static bool SetSnapshotReference(WorldEditorAPI api, IEntitySource arena, ResourceName value)
	{
		for (int component; component < arena.GetComponentCount(); component++)
		{
			if (arena.GetComponent(component).GetClassName() == "MS_ArenaAutoContentComponent")
				return api.SetVariableValue(arena, {new ContainerIdPathEntry("components", component)}, "m_rSnapshot", value);
		}
		return false;
	}

	static bool IsHexDigest(string value)
	{
		if (value.Length() != 16)
			return false;
		for (int i; i < value.Length(); i++)
			if ("0123456789ABCDEF".IndexOf(value.Get(i)) < 0)
				return false;
		return true;
	}

	static bool IsPlacementFile(string name, string area)
	{
		string prefix = area + "_";
		return name.StartsWith(prefix) && name.EndsWith(".et") && name.Length() == prefix.Length() + 19
			&& IsHexDigest(name.Substring(prefix.Length(), 16));
	}

	static bool IsReceiptFile(string name)
	{
		if (name.EndsWith("_Content.et"))
			return true;
		int marker = name.LastIndexOf("_Content.");
		return marker > 0 && name.EndsWith(".et") && name.Length() == marker + 28
			&& IsHexDigest(name.Substring(marker + 9, 16));
	}

	static string BaseName(string path)
	{
		int slash = path.LastIndexOf("/");
		int backslash = path.LastIndexOf("\\");
		if (backslash > slash)
			slash = backslash;
		if (slash < 0)
			return path;
		return path.Substring(slash + 1, path.Length() - slash - 1);
	}

	// A throwaway clone with the authored hierarchy minus independently captured
	// children, an identity root transform and runtime replication. Capture the
	// authored child names separately for serialization. Both the hash and the
	// generated prefab come from clones made this way.
	static IEntitySource CreatePlacementClone(WorldEditorAPI api, MS_ArenaContentSource source, int i,
		IEntitySource scratch, map<IEntitySource, string> names, out string reason)
	{
		MS_ArenaContentSourceEntry entry = source.m_aEntries[i];
		IEntitySource clone = api.CreateClonedEntity(entry.m_Source, "", scratch, true);
		if (!clone)
		{
			reason = "could not clone authored placement " + entry.m_sPath;
			return null;
		}
		bool valid = MS_ArenaPrefabSynchronizer.CaptureNames(entry.m_Source, clone, names);
		if (!valid)
			reason = "cloned hierarchy differs from authored placement " + entry.m_sPath;
		// Resolve every child before deleting any. Native deletion can reorder
		// the clone's remaining children, making later positional paths stale.
		array<EntityID> separate = {};
		for (int child = source.m_aEntries.Count() - 1; child > i && valid; child--)
		{
			string path = source.m_aEntries[child].m_sPath;
			if (!path.StartsWith(entry.m_sPath + "/"))
				continue;
			IEntitySource toRemove = FindRelative(clone, path.Substring(entry.m_sPath.Length(), path.Length() - entry.m_sPath.Length()));
			if (!toRemove)
			{
				reason = "could not separate authored child " + path;
				valid = false;
			}
			else
				separate.Insert(toRemove.GetID());
		}
		foreach (EntityID childId : separate)
		{
			if (!valid)
				break;
			IEntitySource childSource = api.FindEntityByID(childId);
			if (!childSource || !api.DeleteEntity(childSource))
			{
				reason = "could not remove an independently captured child from " + entry.m_sPath;
				valid = false;
			}
		}
		if (valid)
		{
			MS_ArenaSceneryConverter scenery = new MS_ArenaSceneryConverter();
			IEntitySource converted = scenery.Convert(api, clone, names, reason);
			valid = converted != null;
			if (valid) clone = converted;
		}
		if (valid)
			valid = PrepareOwnership(api, clone, reason);
		if (valid)
			valid = PrepareRoot(api, clone, reason);
		if (valid)
			return clone;
		api.DeleteEntity(clone);
		return null;
	}

	protected static IEntitySource FindRelative(IEntitySource source, string path)
	{
		array<string> indices = {};
		path.Split("/", indices, true);
		foreach (string index : indices)
		{
			int child = index.ToInt();
			if (!source || child < 0 || child >= source.GetNumChildren())
				return null;
			source = source.GetChild(child);
		}
		return source;
	}

	protected static bool PrepareRoot(WorldEditorAPI api, IEntitySource source, out string reason)
	{
		if (!api.SetVariableValue(source, null, "coords", "0 0 0")
			|| !api.SetVariableValue(source, null, "angles", "0 0 0")
			|| !api.SetVariableValue(source, null, "scale", "1"))
		{
			reason = "could not normalize the snapshot root transform";
			return false;
		}
		// A parentless composition re-orients its members to terrain on every
		// machine. Keep the authored layout the World Editor shows.
		for (int slot; slot < source.GetComponentCount(); slot++)
		{
			bool orient;
			IEntityComponentSource composition = source.GetComponent(slot);
			if (composition.GetClassName() != "SCR_SlotCompositionComponent" || !composition.Get("m_bOrientChildrenToTerrain", orient) || !orient)
				continue;
			if (!api.SetVariableValue(source, {new ContainerIdPathEntry("components", slot)}, "m_bOrientChildrenToTerrain", "0"))
			{
				reason = "could not keep the authored composition layout";
				return false;
			}
		}
		IEntityComponentSource replication;
		for (int i; i < source.GetComponentCount(); i++)
			if (source.GetComponent(i).GetClassName() == "RplComponent")
				replication = source.GetComponent(i);
		if (!replication)
			replication = api.CreateComponent(source, "RplComponent");
		for (int component; replication && component < source.GetComponentCount(); component++)
		{
			if (source.GetComponent(component) == replication)
			{
				if (MS_ArenaContentEditor.ConfigureExportReplication(api, source, component))
					return true;
			}
		}
		reason = "could not configure root replication";
		return false;
	}

	protected static bool PrepareOwnership(WorldEditorAPI api, IEntitySource source, out string reason)
	{
		// Native members may never join the root's physical hierarchy at all.
		// Instrument the source tree, preserving inherited member/container IDs.
		bool present;
		for (int component; component < source.GetComponentCount(); component++)
			if (source.GetComponent(component).GetClassName() == "MS_PrefabOwnershipComponent") present = true;
		if (!present && !api.CreateComponent(source, "MS_PrefabOwnershipComponent"))
		{
			reason = "could not retain ownership of prefab member " + source.GetClassName();
			return false;
		}
		for (int child; child < source.GetNumChildren(); child++)
			if (!PrepareOwnership(api, source.GetChild(child), reason)) return false;
		return true;
	}
}

class MS_ArenaContentPluginSelection
{
	// The selected entity or one of its ancestors with an automatic content component.
	static IEntitySource FindArea(WorldEditorAPI api, out ResourceName snapshot, out string directory)
	{
		snapshot = "";
		directory = "";
		for (int i; api && i < api.GetSelectedEntitiesCount(); i++)
		{
			// Layer children without a Hierarchy component, such as props groups, have no entity parent.
			IEntitySource source = api.GetSelectedEntity(i);
			while (source)
			{
				if (IsArea(source, snapshot, directory))
					return source;
				source = source.GetParent();
			}
		}
		return null;
	}

	// The area with this name, regardless of whether its content is enabled.
	static IEntitySource FindNamedArea(WorldEditorAPI api, string name, out ResourceName snapshot, out string directory)
	{
		IEntitySource source = api.FindEntityByName(name);
		if (source && IsArea(source, snapshot, directory))
			return source;
		return null;
	}

	// Include warm-up areas nested beneath the world assembly.
	static void FindAllAreas(WorldEditorAPI api, array<string> names)
	{
		names.Clear();
		ResourceName snapshot;
		string directory;
		for (int i; i < api.GetEditorEntityCount(); i++)
		{
			IEntitySource source = api.GetEditorEntity(i);
			if (source && IsArea(source, snapshot, directory))
				names.Insert(source.GetName());
		}
	}

	protected static bool IsArea(IEntitySource source, out ResourceName snapshot, out string directory)
	{
		for (int component; component < source.GetComponentCount(); component++)
		{
			IEntityComponentSource settings = source.GetComponent(component);
			if (settings.GetClassName() != "MS_ArenaAutoContentComponent")
				continue;
			settings.Get("m_rSnapshot", snapshot);
			settings.Get("m_sOutputDirectory", directory);
			return true;
		}
		return false;
	}
}

// Run on a Workbench script thread. Editing from an after-world-update callback
// can invalidate the engine's list of entities it is still visiting.
class MS_ArenaSnapshotBatch
{
	protected static ref MS_ArenaSnapshotBatch s_Running;
	protected WorldEditorAPI m_API;
	protected BaseWorld m_World;
	protected string m_sWorldPath;
	protected ref array<string> m_aAreas = {};
	protected int m_iNext;
	protected bool m_bAllAreas;
	protected bool m_bSweep;
	protected bool m_bKeepReferences;
	protected bool m_bDone;
	protected bool m_bRetried;
	protected string m_sActiveArea;
	protected string m_sFailure;

	static bool IsRunning()
	{
		return s_Running && !s_Running.m_bDone;
	}

	static bool KeepsReferences()
	{
		return IsRunning() && s_Running.m_bKeepReferences;
	}

	static bool RefreshesAllAreas()
	{
		return IsRunning() && s_Running.m_bAllAreas;
	}

	static string GetFailure()
	{
		if (s_Running)
			return s_Running.m_sFailure;
		return "";
	}

	static bool VerifySaved(WorldEditorAPI api, array<string> areas, out string reason, MS_ArenaSnapshotApiResponse response = null)
	{
		string world;
		api.GetWorldPath(world);
		map<int, string> worlds = new map<int, string>();
		worlds.Set(api.GetCurrentSubScene(), world);
		map<string, string> savedLayers = new map<string, string>();
		foreach (string name : areas)
		{
			ResourceName snapshot;
			string directory;
			IEntitySource area = MS_ArenaContentPluginSelection.FindNamedArea(api, name, snapshot, directory);
			if (!area || snapshot.IsEmpty())
			{
				reason = "area or snapshot missing after save: " + name;
				return false;
			}
			// Inherited areas are saved in their owning subscene, not the open world's layers.
			for (int scene = api.GetCurrentSubScene(); scene > area.GetSubScene(); scene--)
			{
				if (worlds.Contains(scene - 1)) continue;
				array<string> tokens = {};
				MS_ArenaSnapshotHasher.ReadText(worlds.Get(scene)).Split("\"", tokens, false);
				for (int token; token + 1 < tokens.Count(); token += 2)
				{
					if (!tokens[token].Trim().EndsWith("Parent")) continue;
					ResourceName parent = tokens[token + 1];
					worlds.Set(scene - 1, parent.GetPath());
				}
			}
			string absolute;
			if (!Workbench.GetAbsolutePath(worlds.Get(area.GetSubScene()), absolute, true) || !absolute.EndsWith(".ent"))
			{
				reason = "cannot locate the saved world for area: " + name;
				return false;
			}
			string layer = absolute.Substring(0, absolute.Length() - 4) + "_Layers/"
				+ api.GetSubsceneLayerPath(area.GetSubScene(), area.GetLayerID()) + ".layer";
			if (!savedLayers.Contains(layer)) savedLayers.Set(layer, MS_ArenaSnapshotHasher.ReadText(layer));
			// A managed editor can resolve a layer that FileIO cannot read. Only the
			// refresh client can check it on disk. A sweep must verify before deletion.
			if (response && savedLayers.Get(layer).IsEmpty())
			{
				response.areas.Insert(name);
				response.layers.Insert(layer);
				continue;
			}
			if (!savedLayers.Get(layer).Contains("m_rSnapshot \"" + snapshot + "\""))
			{
				reason = "snapshot assignment was not written to the saved world: " + name;
				return false;
			}
		}
		return true;
	}

	static bool VerifyLastSaved(WorldEditorAPI api, out string reason, MS_ArenaSnapshotApiResponse response)
	{
		string world;
		api.GetWorldPath(world);
		if (s_Running && s_Running.m_World == api.GetWorld() && s_Running.m_sWorldPath == world)
			return VerifySaved(api, s_Running.m_aAreas, reason, response);
		return true;
	}

	static bool Start(WorldEditorAPI api, array<string> areas, bool sweep, out string reason, bool keepReferences = false, bool allAreas = false)
	{
		if (!api || !api.GetWorld() || api.IsGameMode() || api.IsPrefabEditMode() || api.IsDoingEditAction() || api.UndoOrRedoIsRestoring())
		{
			reason = "snapshot refresh requires an idle World Editor in world edit mode";
			return false;
		}
		if (IsRunning() || MS_ArenaSnapshotRefresh.IsPending())
		{
			reason = "a snapshot refresh is already running";
			return false;
		}
		if (areas.IsEmpty())
		{
			reason = "no arena or warm-up area with an automatic content component";
			return false;
		}
		set<string> names = new set<string>();
		foreach (string name : areas)
		{
			string key = name;
			key.ToLower();
			if (name.IsEmpty() || !SCR_FileIOHelper.IsValidFileName(name) || !names.Insert(key))
			{
				reason = "snapshot areas need unique, nonempty file-safe names: " + name;
				return false;
			}
		}
		MS_ArenaSnapshotBatch batch = new MS_ArenaSnapshotBatch();
		batch.m_API = api;
		batch.m_World = api.GetWorld();
		api.GetWorldPath(batch.m_sWorldPath);
		batch.m_aAreas.Copy(areas);
		batch.m_bAllAreas = allAreas;
		batch.m_bSweep = sweep;
		batch.m_bKeepReferences = keepReferences;
		s_Running = batch;
		thread batch.Run();
		return true;
	}

	protected bool IsCurrentWorld()
	{
		if (!m_API || !m_World || m_API.GetWorld() != m_World || m_API.IsGameMode() || m_API.IsPrefabEditMode())
			return false;
		string worldPath;
		m_API.GetWorldPath(worldPath);
		return worldPath == m_sWorldPath;
	}

	protected void WaitForWorldUpdate()
	{
		int idleSince, busySince;
		while (!m_bDone && m_API && m_World && m_API.GetWorld() == m_World)
		{
			if (m_API.IsDoingEditAction() || m_API.UndoOrRedoIsRestoring())
			{
				idleSince = 0;
				if (!busySince) busySince = System.GetTickCount();
			}
			else if (!idleSince)
			{
				// Native edit actions can pump world updates before returning.
				MS_ArenaAutoContentComponent.s_WaitingForWorldUpdate = m_World;
				idleSince = System.GetTickCount();
				if (busySince) MS_ArenaSnapshotRefresh.ExcludeEditTime(System.GetTickCount(busySince));
				busySince = 0;
			}
			else if (!MS_ArenaAutoContentComponent.s_WaitingForWorldUpdate || System.GetTickCount(idleSince) > 15000)
				return;
			Sleep(10);
		}
	}

	protected void Run()
	{
		while (!m_bDone)
		{
			WaitForWorldUpdate();
			if (m_bDone) return;
			if (!IsCurrentWorld())
				Fail("refresh", m_sActiveArea, "the world changed during snapshot preparation");
			else if (MS_ArenaAutoContentComponent.s_WaitingForWorldUpdate)
				Fail("refresh", m_sActiveArea, "World Editor stopped updating during snapshot preparation");
			else
				Advance();
		}
	}

	static void Cancel(string reason)
	{
		if (!IsRunning())
			return;
		s_Running.Stop(reason);
		Print("MS_ARENA_SNAPSHOT event=batch_cancelled reason=" + reason, LogLevel.WARNING);
	}

	protected void Stop(string reason)
	{
		m_bDone = true;
		m_sFailure = reason;
		MS_ArenaAutoContentComponent.s_WaitingForWorldUpdate = null;
		MS_ArenaSnapshotRefresh.Cancel(reason);
	}

	protected void Fail(string phase, string area, string reason)
	{
		Stop("phase=" + phase + " arena=" + area + " reason=" + reason);
		Print("MS_ARENA_SNAPSHOT event=batch_failed " + m_sFailure, LogLevel.ERROR);
	}

	protected void Advance()
	{
		if (MS_ArenaSnapshotRefresh.StepPending())
			return;
		ResourceName snapshot;
		string directory, reason;
		if (!m_sActiveArea.IsEmpty())
		{
			IEntitySource active = MS_ArenaContentPluginSelection.FindNamedArea(m_API, m_sActiveArea, snapshot, directory);
			if (!active)
			{
				Fail("refresh", m_sActiveArea, "the area was removed during snapshot preparation");
				return;
			}
			reason = MS_ArenaSnapshotRefresh.GetLastFailure();
			if (!reason.IsEmpty())
			{
				MS_ArenaSnapshotRefresh interrupted = MS_ArenaSnapshotRefresh.GetInterrupted();
				if (!m_bRetried && interrupted)
				{
					m_bRetried = true;
					PrintFormat("MS_ARENA_SNAPSHOT event=retry arena=%1 reason=area_reconstructed", m_sActiveArea);
					if (MS_ArenaSnapshotRefresh.Start(m_API, active, snapshot, directory, reason, interrupted))
						return;
				}
				Fail("refresh", m_sActiveArea, reason);
				return;
			}
		}
		m_bRetried = false;
		m_sActiveArea = "";
		if (m_iNext < m_aAreas.Count())
		{
			string name = m_aAreas[m_iNext++];
			IEntitySource area = MS_ArenaContentPluginSelection.FindNamedArea(m_API, name, snapshot, directory);
			if (!area)
				reason = "no area with an automatic content component has this name";
			else if (MS_ArenaSnapshotRefresh.Start(m_API, area, snapshot, directory, reason))
			{
				m_sActiveArea = name;
				return;
			}
			Fail("refresh", name, reason);
			return;
		}
		if (m_bSweep)
		{
			WorldEditor editor = Workbench.GetModule(WorldEditor);
			bool saved = editor && editor.Save();
			if (m_bDone) return;
			if (!saved || !IsCurrentWorld())
			{
				Fail("save", "", "could not confirm the refreshed world was saved; no area was swept");
				return;
			}
			// Save can report success even when a layer could not be written.
			if (!VerifySaved(m_API, m_aAreas, reason))
			{
				Fail("save", "", reason + "; no area was swept");
				return;
			}
			array<IEntitySource> sweptAreas = {};
			array<string> directories = {};
			foreach (string swept : m_aAreas)
			{
				IEntitySource sweptArea = MS_ArenaContentPluginSelection.FindNamedArea(m_API, swept, snapshot, directory);
				if (!sweptArea)
				{
					Fail("sweep", swept, "snapshots refreshed and world saved; no area with an automatic content component has this name");
					return;
				}
				sweptAreas.Insert(sweptArea);
				directories.Insert(directory);
			}
			string failedArea;
			if (!MS_ArenaSnapshotCleanup.RunAll(m_API, sweptAreas, directories, reason, failedArea))
			{
				Fail("sweep", failedArea, "snapshots refreshed and world saved; " + reason);
				return;
			}
		}
		m_bDone = true;
		PrintFormat("MS_ARENA_SNAPSHOT event=batch_complete areas=%1 sweep=%2", m_aAreas.Count(), m_bSweep);
	}
}

class MS_ArenaSnapshotApiRequest : JsonApiStruct
{
	string action;
	string arena;
	bool sweep;
	bool keepReferences;

	void MS_ArenaSnapshotApiRequest()
	{
		RegV("action");
		RegV("arena");
		RegV("sweep");
		RegV("keepReferences");
	}
}

class MS_ArenaSnapshotApiResponse : JsonApiStruct
{
	string status;
	string snapshot;
	string world;
	bool pending;
	ref array<string> areas = {};
	ref array<string> layers = {};

	void MS_ArenaSnapshotApiResponse()
	{
		RegV("status");
		RegV("snapshot");
		RegV("world");
		RegV("pending");
		RegV("areas");
		RegV("layers");
	}
}

// Net API access to Refresh Arena Snapshot for scripts, which cannot select entities.
// "areas" lists every area with an automatic content component. "refresh" refreshes the named area, or every area when
// none is named, sweeping as the Refresh and Sweep plugins do; with "keepReferences" it fails rather
// than change a saved reference. "status" reports whether a refresh
// is running and the named area's snapshot, and "save" saves the world.
class MS_ArenaSnapshotApi : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new MS_ArenaSnapshotApiRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		MS_ArenaSnapshotApiRequest input = MS_ArenaSnapshotApiRequest.Cast(request);
		MS_ArenaSnapshotApiResponse output = new MS_ArenaSnapshotApiResponse();
		output.status = "ok";
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor)
		{
			output.status = "no_world_editor";
			return output;
		}
		WorldEditorAPI api = editor.GetApi();
		if (!api || api.IsGameMode())
		{
			output.status = "requires_world_edit_mode";
			return output;
		}
		api.GetWorldPath(output.world);
		string directory, reason;
		ResourceName snapshot;
		if (input.action == "save")
		{
			if (MS_ArenaSnapshotBatch.IsRunning() || MS_ArenaSnapshotRefresh.IsPending())
				output.status = "snapshot_refresh_pending";
			else if (!editor.Save())
				output.status = "not_saved";
			else if (!MS_ArenaSnapshotBatch.VerifyLastSaved(api, reason, output))
				output.status = "not_saved: " + reason;
			else if (!output.layers.IsEmpty())
				output.status = "verify_on_disk";
		}
		else if (input.action == "areas")
			MS_ArenaContentPluginSelection.FindAllAreas(api, output.areas);
		else if (input.action == "validate")
		{
			if (MS_ArenaSnapshotBatch.IsRunning() || MS_ArenaSnapshotRefresh.IsPending())
				output.status = "snapshot_refresh_pending";
			else
			{
				MS_ArenaContentPluginSelection.FindAllAreas(api, output.areas);
				foreach (string name : output.areas)
				{
					IEntitySource area = MS_ArenaContentPluginSelection.FindNamedArea(api, name, snapshot, directory);
					IEntity entity;
					if (area) entity = api.SourceToEntity(area);
					if (!entity)
					{
						output.status = "failed: area unavailable: " + name;
						break;
					}
					MS_ArenaAutoContentComponent settings = MS_ArenaAutoContentComponent.Cast(entity.FindComponent(MS_ArenaAutoContentComponent));
					MS_ArenaContentSource content = MS_ArenaContentSource.Capture(area, api.GetWorld(), true);
					MS_ArenaContentDefinition definition = new MS_ArenaContentDefinition();
					MS_ArenaContentSnapshot receipt = MS_ArenaContentSnapshot.Load(snapshot);
					array<ResourceName> prefabs = {};
					if (!receipt || !receipt.ResolvePrefabs(content.m_aEntries, prefabs))
					{
						output.status = "failed: invalid snapshot receipt: " + name;
						break;
					}
					if (!settings || !content.AppendTo(settings, definition, reason))
					{
						output.status = "failed: " + reason;
						break;
					}
				}
			}
		}
		else if (input.action == "refresh")
		{
			if (input.arena.IsEmpty())
				MS_ArenaContentPluginSelection.FindAllAreas(api, output.areas);
			else
				output.areas.Insert(input.arena);
			if (!MS_ArenaSnapshotBatch.Start(api, output.areas, input.sweep, reason, input.keepReferences, input.arena.IsEmpty()))
				output.status = "failed: " + reason;
		}
		else if (input.action != "status")
			output.status = "invalid_action";
		else if (!MS_ArenaSnapshotBatch.GetFailure().IsEmpty())
			output.status = "failed: " + MS_ArenaSnapshotBatch.GetFailure();
		if (!input.arena.IsEmpty() && MS_ArenaContentPluginSelection.FindNamedArea(api, input.arena, snapshot, directory))
			output.snapshot = snapshot;
		output.pending = MS_ArenaSnapshotBatch.IsRunning() || MS_ArenaSnapshotRefresh.IsPending();
		return output;
	}
}

// Starts a refresh plugin's batch: the selected area, or every area in the world.
class MS_ArenaSnapshotPluginRun
{
	static void Start(bool allAreas, bool sweep)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor)
			return;
		WorldEditorAPI api = editor.GetApi();
		array<string> areas = {};
		if (allAreas)
			MS_ArenaContentPluginSelection.FindAllAreas(api, areas);
		else
		{
			ResourceName snapshot;
			string directory;
			IEntitySource area = MS_ArenaContentPluginSelection.FindArea(api, snapshot, directory);
			if (!area)
			{
				string refusal = "Select an arena or warm-up area with an automatic content component, or one of its props, to refresh its snapshot.";
				Print(refusal, LogLevel.WARNING);
				Workbench.Dialog("Cannot refresh arena snapshot", refusal);
				return;
			}
			areas.Insert(area.GetName());
		}
		string reason;
		if (!MS_ArenaSnapshotBatch.Start(api, areas, sweep, reason, allAreas: allAreas))
			Print("MS_ARENA_SNAPSHOT event=failed reason=" + reason, LogLevel.ERROR);
	}
}

[WorkbenchPluginAttribute(name: "Refresh Arena Snapshot", description: "Refresh all captured props, structure and instance settings for the selected arena or warm-up area. Edit, refresh, save the world, then Play.", wbModules: {"WorldEditor"}, category: "Mil Slop")]
class MS_ArenaContentBakerPlugin : WorldEditorPlugin
{
	override void OnGameModeStarted(string worldName, string gameMode, bool playFromCameraPos, vector cameraPosition, vector cameraAngles)
	{
		MS_ArenaSnapshotBatch.Cancel("Snapshot refresh cancelled when entering Play; refresh again in edit mode.");
	}

	override void Run()
	{
		MS_ArenaSnapshotPluginRun.Start(false, false);
	}
}

[WorkbenchPluginAttribute(name: "Refresh and Sweep Arena Snapshot", description: "Refresh the selected arena or warm-up area, save the world, then remove the area's unreferenced snapshot files.", wbModules: {"WorldEditor"}, category: "Mil Slop")]
class MS_ArenaSnapshotRefreshSweepPlugin : WorldEditorPlugin
{
	override void Run()
	{
		MS_ArenaSnapshotPluginRun.Start(false, true);
	}
}

[WorkbenchPluginAttribute(name: "Refresh All Arena Snapshots", description: "Refresh every arena and warm-up area with automatic content, including disabled areas and areas on locked layers. Save the world before Play.", wbModules: {"WorldEditor"}, category: "Mil Slop")]
class MS_ArenaSnapshotRefreshAllPlugin : WorldEditorPlugin
{
	override void Run()
	{
		MS_ArenaSnapshotPluginRun.Start(true, false);
	}
}

[WorkbenchPluginAttribute(name: "Refresh and Sweep All Arena Snapshots", description: "Refresh every arena and warm-up area with automatic content, including disabled areas and areas on locked layers. Save the world, then remove each area's unreferenced snapshot files.", wbModules: {"WorldEditor"}, category: "Mil Slop")]
class MS_ArenaSnapshotRefreshSweepAllPlugin : WorldEditorPlugin
{
	override void Run()
	{
		MS_ArenaSnapshotPluginRun.Start(true, true);
	}
}

[WorkbenchPluginAttribute(name: "Remove Unreferenced Arena Snapshot Files", description: "Remove obsolete snapshots and unused generated prefabs for the selected area. Preserve saved project and current editor references. After Undo, refresh before Play.", wbModules: {"WorldEditor"}, category: "Mil Slop")]
class MS_ArenaSnapshotSweepPlugin : WorldEditorPlugin
{
	override void Run()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor)
			return;
		WorldEditorAPI api = editor.GetApi();
		ResourceName snapshot;
		string directory, reason;
		IEntitySource area = MS_ArenaContentPluginSelection.FindArea(api, snapshot, directory);
		if (!area)
		{
			string refusal = "Select an arena or warm-up area with an automatic content component, or one of its props, to sweep its snapshot directory.";
			Print(refusal, LogLevel.WARNING);
			Workbench.Dialog("Cannot sweep arena snapshot", refusal);
			return;
		}
		if (!MS_ArenaSnapshotCleanup.Run(api, area, directory, reason))
			Print("MS_ARENA_SNAPSHOT event=sweep_failed arena=" + area.GetName() + " reason=" + reason, LogLevel.ERROR);
	}
}
#endif
