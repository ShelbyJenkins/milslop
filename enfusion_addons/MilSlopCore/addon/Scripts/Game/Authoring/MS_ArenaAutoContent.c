// The snapshot contains shared spawn resources, not runtime entity state.
class MS_ArenaContentSnapshot
{
	ref array<string> m_aKeys;
	ref array<ResourceName> m_aPrefabs;
	// World positions of unnamed copies, empty for other placements; no
	// entries at all when an area has no copies.
	ref array<string> m_aPositions;
	// How far a copy may stand from a saved position and still be found there.
	static const float COPY_TOLERANCE = 0.02;

	protected static Resource Open(ResourceName name)
	{
		Resource resource = Resource.Load(name);
		if (!resource || !resource.IsValid() || resource.GetResource().GetResourceName() != name)
			return null;
		IEntitySource source = resource.GetResource().ToEntitySource();
		if (!source || source.GetClassName() != "MS_ArenaContentSnapshotEntity")
			return null;
		return resource;
	}

	static string LoadCurtainGeometry(ResourceName name)
	{
		Resource resource = Open(name);
		array<string> data;
		if (!resource || !resource.GetResource().ToEntitySource().Get("m_aCurtainGeometry", data)
			|| !data || data.Count() != 2 || data[0] != data[1].Hash().ToString())
			return "";
		return data[1];
	}

	static MS_ArenaContentSnapshot Load(ResourceName name)
	{
		Resource resource = Open(name);
		if (!resource) return null;
		IEntitySource source = resource.GetResource().ToEntitySource();
		MS_ArenaContentSnapshot snapshot = new MS_ArenaContentSnapshot();
		if (!source.Get("m_aKeys", snapshot.m_aKeys) || !source.Get("m_aPrefabs", snapshot.m_aPrefabs))
			return null;
		source.Get("m_aPositions", snapshot.m_aPositions);
		if (!snapshot.m_aPositions)
			snapshot.m_aPositions = new array<string>();
		return snapshot;
	}

	// Keys do not depend on sibling order (see ChildIdentities), so placements
	// pair by key when Workbench reorders a saved or reloaded world. Copies of
	// one prefab are numbered in sibling order, which moving a copy to another
	// parent and back, or replacing one, changes: when a copy sits where a
	// different copy was saved, those copies pair by position instead. A
	// placement that matches nothing fails instead of taking another's content.
	bool ResolvePrefabs(array<ref MS_ArenaContentSourceEntry> entries, array<ResourceName> prefabs)
	{
		prefabs.Clear();
		if (!m_aKeys || !m_aPrefabs || m_aKeys.Count() != entries.Count() || m_aPrefabs.Count() != entries.Count())
		{
			int savedKeys = -1, savedPrefabs = -1;
			if (m_aKeys) savedKeys = m_aKeys.Count();
			if (m_aPrefabs) savedPrefabs = m_aPrefabs.Count();
			PrintFormat("MS_ARENA_SNAPSHOT event=pairing_failed reason=receipt_arrays current=%1 savedKeys=%2 savedPrefabs=%3", entries.Count(), savedKeys, savedPrefabs);
			return false;
		}
		array<string> keys = {};
		array<int> pairs = {};
		foreach (MS_ArenaContentSourceEntry entry : entries)
		{
			keys.Insert(entry.m_sKey);
			pairs.Insert(-1);
		}
		map<string, ref array<int>> currentGroups = GroupCopies(keys);
		map<string, ref array<int>> savedGroups = GroupCopies(m_aKeys);
		// Taking each saved placement once also rejects a key that repeats.
		set<int> taken = new set<int>();
		for (int group; group < currentGroups.Count(); group++)
		{
			array<int> copies = currentGroups.GetElement(group);
			array<int> saved = null;
			savedGroups.Find(currentGroups.GetKey(group), saved);
			bool byPosition = saved && Displaced(entries, copies, saved);
			foreach (int copy : copies)
			{
				int match = m_aKeys.Find(keys[copy]);
				if (byPosition)
					match = NearestCopy(entries[copy], saved, taken);
				if (match < 0 || !taken.Insert(match))
				{
					string reason = "unmatched_placement";
					if (byPosition)
						reason = "unmatched_copy";
					PrintFormat("MS_ARENA_SNAPSHOT event=pairing_failed reason=%1 current=%2 position=%3", reason, keys[copy],
						entries[copy].m_vCopyPosition);
					prefabs.Clear();
					return false;
				}
				pairs[copy] = match;
			}
		}
		foreach (int pair : pairs)
			prefabs.Insert(m_aPrefabs[pair]);
		return true;
	}

	// Derive receipt positions from authored data, including on a cold rebuild.
	static void CopyPositions(array<ref MS_ArenaContentSourceEntry> entries,
		notnull array<string> positions)
	{
		positions.Clear();
		array<string> keys = {};
		foreach (MS_ArenaContentSourceEntry entry : entries)
			keys.Insert(entry.m_sKey);
		map<string, ref array<int>> groups = GroupCopies(keys);
		bool copies;
		foreach (int index, string key : keys)
		{
			string position = "";
			if (groups.Get(CopyGroup(key)).Count() > 1)
			{
				vector current = entries[index].m_vCopyPosition;
				float x = current[0], y = current[1], z = current[2];
				position = x.ToString(-1, 3) + " " + y.ToString(-1, 3) + " " + z.ToString(-1, 3);
				copies = true;
			}
			positions.Insert(position);
		}
		if (!copies)
			positions.Clear();
	}

	// The identity part of a key without the numbers ChildIdentities gives
	// repeated siblings: every copy of one prefab beneath one parent shares it.
	static string CopyGroup(string key)
	{
		int end = key.IndexOf("|");
		if (end < 0)
			end = key.Length();
		string group;
		int start;
		for (int i; i < end; i++)
		{
			if (key.Get(i) != "#")
				continue;
			group += key.Substring(start, i - start);
			start = i + 1;
			while (start < end && "0123456789".Contains(key.Get(start)))
				start++;
			i = start - 1;
		}
		return group + key.Substring(start, end - start);
	}

	protected static map<string, ref array<int>> GroupCopies(array<string> keys)
	{
		map<string, ref array<int>> groups = new map<string, ref array<int>>();
		foreach (int index, string key : keys)
		{
			string group = CopyGroup(key);
			if (!groups.Contains(group))
				groups.Insert(group, new array<int>());
			groups.Get(group).Insert(index);
		}
		return groups;
	}

	// True when a copy sits where a different copy was saved.
	protected bool Displaced(array<ref MS_ArenaContentSourceEntry> entries, array<int> copies, array<int> saved)
	{
		foreach (int copy : copies)
		{
			foreach (int index : saved)
			{
				vector position;
				if (m_aKeys[index] != entries[copy].m_sKey && SavedPosition(index, position)
					&& vector.Distance(entries[copy].m_vCopyPosition, position) <= COPY_TOLERANCE)
					return true;
			}
		}
		return false;
	}

	// The nearest saved copy within the tolerance that is still free and has
	// the same map-added descendants.
	protected int NearestCopy(MS_ArenaContentSourceEntry entry, array<int> saved, set<int> taken)
	{
		int nearest = -1;
		float best = COPY_TOLERANCE;
		foreach (int index : saved)
		{
			vector position;
			if (taken.Contains(index) || !SavedPosition(index, position)
				|| KeyStructure(m_aKeys[index]) != KeyStructure(entry.m_sKey))
				continue;
			float distance = vector.Distance(entry.m_vCopyPosition, position);
			if (distance <= best)
			{
				best = distance;
				nearest = index;
			}
		}
		return nearest;
	}

	protected bool SavedPosition(int index, out vector position)
	{
		if (index < 0 || !m_aPositions || m_aPositions.Count() != m_aKeys.Count() || m_aPositions[index].IsEmpty())
			return false;
		position = m_aPositions[index].ToVector();
		return true;
	}

	protected static string KeyStructure(string key)
	{
		int separator = key.IndexOf("|");
		return key.Substring(separator + 1, key.Length() - separator - 1);
	}
}

class MS_ArenaContentSnapshotEntityClass : GenericEntityClass {}
// Serialized through World Editor's native prefab exporter; never spawned.
class MS_ArenaContentSnapshotEntity : GenericEntity
{
	[Attribute()]
	ref array<string> m_aKeys;
	[Attribute("", UIWidgets.ResourceNamePicker, "", "et")]
	ref array<ResourceName> m_aPrefabs;
	[Attribute()]
	ref array<string> m_aPositions;
	[Attribute()]
	ref array<string> m_aCurtainGeometry;
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Rebuild authored arena and warm-up props, including scenery. Only the selected area's content is built; warm-up content is removed before combat construction.")]
class MS_ArenaAutoContentComponentClass : ScriptComponentClass {}

class MS_ArenaAutoContentComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Manage all authored props beneath this area, including decorative scenery.", category: "Mil Slop/Arena Content")]
	protected bool m_bEnabled;
	[Attribute("", UIWidgets.ResourceNamePicker, "Generated by the arena snapshot baker. Save the world after Workbench updates this reference.", "et", category: "Mil Slop/Arena Content")]
	protected ResourceName m_rSnapshot;
	[Attribute("", UIWidgets.EditBox, "Generated cache directory: $Project:Prefabs/Generated/Project/... . Refresh creates it when missing.", category: "Mil Slop/Arena Content")]
	protected string m_sOutputDirectory;

	bool IsEnabled() { return m_bEnabled; }
	ResourceName GetSnapshot()
	{
#ifdef WORKBENCH
		// Snapshot edits deliberately skip live component reconstruction during
		// baking. Validation must still see that current, unsaved reference.
		if (GetOwner() && GetOwner().GetWorld().IsEditMode())
		{
			BaseContainer source = GetComponentSource(GetOwner());
			ResourceName snapshot;
			if (source && source.Get("m_rSnapshot", snapshot)) return snapshot;
		}
#endif
		return m_rSnapshot;
	}

#ifdef WORKBENCH
	ref ScriptInvoker m_EditorRefreshRemoved;
	static BaseWorld s_WaitingForWorldUpdate;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (s_WaitingForWorldUpdate && owner.GetWorld() == s_WaitingForWorldUpdate)
			s_WaitingForWorldUpdate = null;
	}

	void ~MS_ArenaAutoContentComponent()
	{
		if (m_EditorRefreshRemoved)
			m_EditorRefreshRemoved.Invoke();
	}
#endif
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "An arena's authored props. Place it inside the arena and put props beneath it.", color: "80 210 160 255", style: "box")]
class MS_ArenaPropsEntityClass : GenericEntityClass {}

// Its class name is part of its props' snapshot keys.
class MS_ArenaPropsEntity : GenericEntity {}

class MS_ArenaContentSourceEntry
{
	int m_iCarrier = -1;
	EntityID m_SourceId;
	// Child indices from the area. They hold only until Workbench reorders the world.
	string m_sPath;
	// Identity without property values: where the source sits, what it is,
	// which prefab it instantiates and which map-added children it carries.
	string m_sKey;
	vector m_aTransform[4];
	// Where receipts place this entry among copies of its prefab (see CopyPosition).
	vector m_vCopyPosition;
	// Only used during the synchronous Workbench bake. Runtime retains IDs and
	// matrices, never a pointer to the world's temporary source containers.
	IEntitySource m_Source;
}

// Shared discovery rules for the editor snapshot and the startup compiler.
class MS_ArenaContentSource
{
	ref array<ref MS_ArenaContentSourceEntry> m_aEntries = {};
	// Native prefab children can detach during initialization. Keep their source IDs.
	protected ref set<EntityID> m_OriginalIds = new set<EntityID>();
	protected bool m_bOriginalsRemoved;
	protected bool m_bRetirementStarted;
	protected bool m_bSpawnGroupsPrepared;

	// Entity constructors retain source discovery before the native source
	// containers expire. The editor and runtime use the same owner-specific rules.
	static MS_ArenaContentSource CaptureEnabled(IEntitySource source, BaseWorld world)
	{
		if (!source || !world || world.IsEditMode())
			return null;
		// Base-world play retires props even when this area's snapshot capture
		// is disabled. Keep detached prefab parts in the same deletion receipt.
		if (MS_WorldRootEntity.IsBaseWorldOnlyRequested())
			return Capture(source, world);
		for (int i; i < source.GetComponentCount(); i++)
		{
			IEntityComponentSource component = source.GetComponent(i);
			bool enabled;
			if (component.GetClassName() == "MS_ArenaAutoContentComponent"
				&& component.Get("m_bEnabled", enabled) && enabled)
			{
				return Capture(source, world);
			}
		}
		return null;
	}

	static bool AppendCaptured(MS_ArenaContentSource captured, IEntity owner,
		MS_ArenaContentDefinition definition, out string reason)
	{
		reason = "";
		MS_ArenaAutoContentComponent settings =
			MS_ArenaAutoContentComponent.Cast(owner.FindComponent(MS_ArenaAutoContentComponent));
		if (!settings || !settings.IsEnabled())
			return true;
#ifdef WORKBENCH
		// Edit mode has no constructor capture. Read the current, possibly
		// unsaved hierarchy through the same discovery and snapshot checks.
		MS_ArenaContentSource editorCapture = CaptureInEditor(owner);
		if (editorCapture)
			return editorCapture.AppendTo(settings, definition, reason);
#endif
		if (!captured)
		{
			reason = "arena_content_source_not_captured:" + owner.GetName();
			return false;
		}
		return captured.AppendTo(settings, definition, reason);
	}

#ifdef WORKBENCH
	static MS_ArenaContentSource CaptureInEditor(IEntity owner)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor) api = editor.GetApi();
		if (!api || api.IsGameMode() || api.GetWorld() != owner.GetWorld())
			return null;
		IEntitySource source = api.EntityToSource(owner);
		if (!source)
			return null;
		return Capture(source, owner.GetWorld());
	}
#endif

	static MS_ArenaContentSource Capture(IEntitySource arena, BaseWorld world, bool keepSources = false)
	{
		MS_ArenaContentSource result = new MS_ArenaContentSource();
		result.VisitChildren(arena, "", "", world, keepSources);
		return result;
	}

	protected void VisitChildren(IEntitySource parent, string path, string identity, BaseWorld world, bool keepSources, bool includeScenery = true)
	{
		array<string> identities = {};
		ChildIdentities(parent, identities);
		for (int i; i < parent.GetNumChildren(); i++)
			Visit(parent.GetChild(i), path + "/" + i.ToString(), identity + "/" + identities[i], world, keepSources, includeScenery);
	}

	protected void Visit(IEntitySource source, string path, string identity, BaseWorld world, bool keepSources, bool includeScenery = true)
	{
		if (!source)
			return;
		if (IsConfiguration(source))
			return;
		if (!IsGameplayAssembly(source) && !(includeScenery && IsSceneryAssembly(source)))
		{
			VisitChildren(source, path, identity, world, keepSources, includeScenery);
			return;
		}
		// Below a placement, only characters and dynamic bodies move on their own. Anything
		// else built as its own root, such as a crate or an anchor, stays behind when its carrier moves.
		if (!includeScenery && !MovesAlone(source))
		{
			VisitAddedChildren(source, path, identity, world, keepSources);
			return;
		}
		MS_ArenaContentSourceEntry entry = new MS_ArenaContentSourceEntry();
		entry.m_SourceId = source.GetID();
		entry.m_sPath = path;
		entry.m_sKey = BuildKey(source, identity);
		GetWorldMatrix(world, source, entry.m_aTransform);
		entry.m_vCopyPosition = CopyPosition(source);
		if (keepSources)
			entry.m_Source = source;
		m_aEntries.Insert(entry);
		CaptureOriginals(source);
		// Native prefab children remain one assembly. Additional gameplay
		// children authored in the map become independent placements.
		VisitAddedChildren(source, path, identity, world, keepSources);
	}

	protected void CaptureOriginals(IEntitySource source)
	{
		m_OriginalIds.Insert(source.GetID());
		for (int i; i < source.GetNumChildren(); i++)
			CaptureOriginals(source.GetChild(i));
	}

	protected static void GetWorldMatrix(BaseWorld world, IEntitySource source, out vector matrix[4])
	{
		GenericEntity.GetMatrixFromSource(world, source, true, matrix);
		IEntitySource parent = source.GetParent();
		if (!parent)
			return;
		vector parentMatrix[4], composed[4];
		GetWorldMatrix(world, parent, parentMatrix);
		Math3D.MatrixMultiply4(parentMatrix, matrix, composed);
		for (int axis; axis < 4; axis++)
			matrix[axis] = composed[axis];
	}

	// A world save keeps three decimals of coords, angles and scale, while a prop
	// moved since the last load holds more. Composing the transforms at saved
	// precision gives a refresh before the save and a fresh load the same position,
	// so both name the same receipt. Terrain-relative height is left out: copy
	// positions are only compared with each other.
	static vector CopyPosition(IEntitySource source)
	{
		vector matrix[4];
		SavedMatrix(source, matrix);
		return matrix[3];
	}

	protected static void SavedMatrix(IEntitySource source, out vector matrix[4])
	{
		vector coords, angles;
		float scale = 1;
		source.Get("coords", coords);
		source.Get("angles", angles);
		source.Get("scale", scale);
		// Source angles are pitch, yaw, roll.
		Math3D.AnglesToMatrix(Vector(Saved(angles[1]), Saved(angles[0]), Saved(angles[2])), matrix);
		Math3D.MatrixScale(matrix, Saved(scale));
		matrix[3] = Vector(Saved(coords[0]), Saved(coords[1]), Saved(coords[2]));
		IEntitySource parent = source.GetParent();
		if (!parent)
			return;
		vector parentMatrix[4], local[4];
		Math3D.MatrixCopy(matrix, local);
		SavedMatrix(parent, parentMatrix);
		Math3D.MatrixMultiply4(parentMatrix, local, matrix);
	}

	protected static float Saved(float value)
	{
		return value.ToString(-1, 3).ToFloat();
	}

	protected void VisitAddedChildren(IEntitySource parent, string path, string identity, BaseWorld world, bool keepSources)
	{
		array<string> identities = {};
		ChildIdentities(parent, identities);
		for (int i; i < parent.GetNumChildren(); i++)
		{
			IEntitySource child = parent.GetChild(i);
			string childPath = path + "/" + i.ToString();
			string childIdentity = identity + "/" + identities[i];
			if (IsNativeChild(child))
				VisitAddedChildren(child, childPath, childIdentity, world, keepSources);
			else
				// Decorative children already travel with the captured assembly.
				// Only independent gameplay objects need their own placement.
				Visit(child, childPath, childIdentity, world, keepSources, false);
		}
	}

	static bool IsNativeChild(IEntitySource source)
	{
		BaseContainer ancestor = source.GetAncestor();
		return ancestor && ancestor.GetParent();
	}

	static bool MovesAlone(IEntitySource source)
	{
		typename type = source.GetClassName().ToType();
		if (type && type.IsInherited(ChimeraCharacter))
			return true;
		for (int i; i < source.GetComponentCount(); i++)
		{
			IEntityComponentSource component = source.GetComponent(i);
			if (component.GetClassName() != "RigidBody")
				continue;
			bool isStatic;
			component.Get("Static", isStatic);
			return !isStatic;
		}
		return false;
	}

	static bool IsConfiguration(IEntitySource source)
	{
		return IsConfigurationType(source.GetClassName().ToType());
	}

	static bool IsConfigurationType(typename type)
	{
		// World assemblies own this vocabulary; gameplay prefabs are not
		// discovered inside markers, mode configuration, or nested arenas.
		array<string> names = {"MS_MatchupEntity", "MS_RiverCurrentOverrideEntity", "MS_ArenaEntity", "MS_SpawnAreaStraightEntity",
			"RV_ZoneSettingsEntity", "RV_StraightWallPathEntity", "RV_StraightWallPointEntity", "RV_LineVeilEntity", "RV_PathBayEntity",
			"MS_ArenaContentEntity", "MS_ArenaPrefabEntity", "MS_WarmUpAreasGroupEntity",
			"MS_WarmUpAreaDefEntity", "MS_WarmUpAreaTeamGeoMarkerEntity"};
		foreach (string name : names)
		{
			typename configuration = name.ToType();
			if (type && configuration && type.IsInherited(configuration))
				return true;
		}
		return false;
	}

	static bool IsGameplayAssembly(IEntitySource source)
	{
		typename type = source.GetClassName().ToType();
		if (type && (type.IsInherited(Vehicle)
			|| type.IsInherited(SCR_DestructibleBuildingEntity)))
			return true;
		for (int i; i < source.GetComponentCount(); i++)
		{
			string componentName = source.GetComponent(i).GetClassName();
			typename component = componentName.ToType();
			if (componentName == "RplComponent" || componentName.EndsWith("DestructionMultiPhaseComponent")
				|| componentName.EndsWith("DestructibleBuildingComponent")
				|| (component && (component.IsInherited(InventoryItemComponent) || component.IsInherited(DamageManagerComponent))))
				return true;
		}
		// A prefab may have gameplay children such as doors while its visible
		// root has no replication component. The baker gives that root one.
		for (int j; j < source.GetNumChildren(); j++)
		{
			IEntitySource child = source.GetChild(j);
			if (!IsConfiguration(child) && IsNativeChild(child) && IsGameplayAssembly(child))
				return true;
		}
		return false;
	}

	// Empty organizational entities remain in the authoring hierarchy. Visible
	// prefab assemblies and directly authored components are area content even
	// when they have no damage, inventory, or replication components yet.
	protected static bool IsSceneryAssembly(IEntitySource source)
	{
		if (source.GetAncestor())
			return true;
		for (int i; i < source.GetComponentCount(); i++)
		{
			if (source.GetComponent(i).GetClassName() != "Hierarchy")
				return true;
		}
		return false;
	}

	// The key changes when a prop is placed, deleted, renamed, replaced by
	// another prefab, reparented, or gains or loses a map-added descendant. It
	// does not read property values, so an edit to a captured prop's instance
	// settings is exported only by an explicit refresh. The identity is the
	// path of ChildIdentities from the area down to the prop.
	static string BuildKey(IEntitySource source, string identity)
	{
		return identity + "|" + Structure(source);
	}

	// Workbench groups siblings by prefab when it saves a world and lists
	// overridden prefab members first when it loads one, so a child's index is
	// not its identity. A prefab member is identified by its index in its
	// prefab. Any other child is identified by its name, class and prefab,
	// numbered in sibling order when that repeats. Saving keeps the order of
	// copies of one prefab, so the numbers survive it; the receipt's copy
	// positions cover the edits that renumber copies (see ResolvePrefabs).
	protected static void ChildIdentities(IEntitySource parent, notnull array<string> identities)
	{
		map<string, int> seen = new map<string, int>();
		for (int i; i < parent.GetNumChildren(); i++)
		{
			IEntitySource child = parent.GetChild(i);
			if (IsNativeChild(child))
			{
				identities.Insert("~" + MemberIndex(child).ToString());
				continue;
			}
			string identity = child.GetClassName() + ":" + AncestorName(child);
			if (!child.GetName().IsEmpty())
				identity = child.GetName() + "@" + identity;
			int earlier = 0;
			seen.Find(identity, earlier);
			seen.Set(identity, earlier + 1);
			if (earlier > 0)
				identity += "#" + earlier.ToString();
			identities.Insert(identity);
		}
	}

	static int MemberIndex(IEntitySource member)
	{
		BaseContainer ancestor = member.GetAncestor();
		BaseContainer prefab = ancestor.GetParent();
		for (int i; i < prefab.GetNumChildren(); i++)
		{
			if (prefab.GetChild(i) == ancestor)
				return i;
		}
		return -1;
	}

	static string AncestorName(BaseContainer source)
	{
		BaseContainer ancestor = source.GetAncestor();
		if (!ancestor)
			return "";
		return ancestor.GetResourceName();
	}

	// Map-added descendants, including those placed beneath a prefab's native
	// children, are part of the clone the baker exports. Native children follow
	// their prefab and appear only to hold such descendants. Sorting keeps the
	// description independent of sibling order.
	protected static string Structure(IEntitySource parent)
	{
		array<string> identities = {};
		ChildIdentities(parent, identities);
		array<string> children = {};
		for (int i; i < parent.GetNumChildren(); i++)
		{
			IEntitySource child = parent.GetChild(i);
			string descendants = Structure(child);
			if (!IsNativeChild(child) || !descendants.IsEmpty())
				children.Insert("{" + identities[i] + descendants + "}");
		}
		children.Sort();
		string structure;
		foreach (string description : children)
			structure += description;
		return structure;
	}

	protected void PrepareSpawnGroups(BaseWorld world)
	{
	}

	protected void EnsureSpawnGroups(BaseWorld world)
	{
		if (m_bSpawnGroupsPrepared) return;
		PrepareSpawnGroups(world);
		m_bSpawnGroupsPrepared = true;
	}

	bool AppendTo(MS_ArenaAutoContentComponent settings, MS_ArenaContentDefinition definition, out string reason)
	{
		reason = "";
		if (m_aEntries.IsEmpty())
			return true;
		MS_ArenaContentSnapshot snapshot = MS_ArenaContentSnapshot.Load(settings.GetSnapshot());
		array<ResourceName> prefabs = {};
		if (!snapshot || !snapshot.ResolvePrefabs(m_aEntries, prefabs))
		{
			reason = "arena_content_snapshot_stale:" + settings.GetOwner().GetName()
				+ ": select this area in Workbench, run Refresh Arena Snapshot and save authored changes before Play";
			return false;
		}
		EnsureSpawnGroups(settings.GetOwner().GetWorld());
		int first = definition.m_aPlacements.Count();
		for (int i; i < m_aEntries.Count(); i++)
		{
			IEntity original = settings.GetOwner().GetWorld().FindEntityByID(m_aEntries[i].m_SourceId);
			if (!m_bOriginalsRemoved && !original)
			{
				reason = "arena_content_original_missing:" + m_aEntries[i].m_sPath;
				return false;
			}
			Resource prefab = Resource.Load(prefabs[i]);
			if (!prefab || !prefab.IsValid() || !prefab.GetResource().ToEntitySource())
			{
				reason = "arena_content_snapshot_prefab_missing:" + prefabs[i];
				return false;
			}
			if (prefab.GetResource().GetResourceName() != prefabs[i])
			{
				reason = "arena_content_snapshot_resource_identity:" + prefabs[i];
				return false;
			}
			if (!MS_PrefabOwnershipComponent.IsComplete(prefab.GetResource().ToEntitySource()))
			{
				reason = "arena_content_snapshot_ownership:" + prefabs[i]
					+ ": refresh this area's snapshot to capture every prefab member";
				return false;
			}
			MS_ArenaPrefabPlacement placement = new MS_ArenaPrefabPlacement();
			placement.m_rPrefab = prefabs[i];
			placement.m_sLabel = m_aEntries[i].m_sPath;
			placement.m_SourceEntityId = m_aEntries[i].m_SourceId;
			for (int axis; axis < 4; axis++)
				placement.m_aTransform[axis] = m_aEntries[i].m_aTransform[axis];
			definition.m_aPlacements.Insert(placement);
		}
		for (int index; index < m_aEntries.Count(); index++)
		{
			int carrier = m_aEntries[index].m_iCarrier;
			if (carrier < 0) continue;
			MS_ArenaPrefabPlacement load = definition.m_aPlacements[first + index];
			MS_ArenaPrefabPlacement support = definition.m_aPlacements[first + carrier];
			if (!support.m_aLoads) support.m_aLoads = {};
			support.m_aLoads.Insert(load);
			load.m_bGroupedLoad = true;
		}
		return true;
	}

	// An attached child can belong to its parent's replication node without its own RplComponent.
	void RemoveOriginals(BaseWorld world, bool localOnly)
	{
		if (m_bOriginalsRemoved)
			return;
		EnsureSpawnGroups(world);
		int removed;
		foreach (EntityID id : m_OriginalIds)
		{
			IEntity entity = world.FindEntityByID(id);
			if (!entity || entity.IsDeleted())
				continue;
			if ((localOnly && entity.FindComponent(BaseRplComponent)) || HasCapturedAncestor(entity))
				continue;
			SCR_EntityHelper.DeleteEntityAndChildren(entity);
			removed++;
		}
		int remaining = CountRemainingOriginals(world);
		m_bOriginalsRemoved = remaining == 0;
		if (!m_bRetirementStarted || removed > 0)
			PrintFormat("MS_ARENA_ORIGINALS event=retired localOnly=%1 removed=%2 selected=%3 originals=%4 remaining=%5",
				localOnly, removed, m_aEntries.Count(), m_OriginalIds.Count(), remaining, level: LogLevel.DEBUG);
		m_bRetirementStarted = true;
	}

	protected bool HasCapturedAncestor(IEntity entity)
	{
		for (IEntity parent = entity.GetParent(); parent; parent = parent.GetParent())
		{
			if (m_OriginalIds.Contains(parent.GetID()))
				return true;
		}
		return false;
	}

	int CountRemainingOriginals(BaseWorld world)
	{
		int count;
		foreach (EntityID id : m_OriginalIds)
		{
			IEntity entity = world.FindEntityByID(id);
			if (entity && !entity.IsDeleted())
				count++;
		}
		return count;
	}
}
