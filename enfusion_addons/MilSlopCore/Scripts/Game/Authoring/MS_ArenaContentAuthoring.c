// Authored content is data. Only the match builder creates gameplay objects.
[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Runtime arena content. Group prefab placements beneath this entity; moving it moves their authored spawn transforms.", color: "80 210 160 255", style: "box")]
class MS_ArenaContentEntityClass : GenericEntityClass
{
}

class MS_ArenaContentEntity : GenericEntity
{
	[Attribute("1", UIWidgets.CheckBox, "Build this content group when its arena is selected.", category: "Mil Slop/Arena Content")]
	protected bool m_bContentEnabled;

	bool IsContentEnabled()
	{
		return m_bContentEnabled;
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "One prefab to create at this marker's world transform for each match. Place beneath an arena Content group.", color: "80 210 160 255", style: "box")]
class MS_ArenaPrefabEntityClass : GenericEntityClass
{
}

class MS_ArenaPrefabEntity : GenericEntity
{
	[Attribute("1", UIWidgets.CheckBox, "Include this placement when building the arena.", category: "Mil Slop/Arena Content")]
	protected bool m_bPlacementEnabled;

	[Attribute("", UIWidgets.ResourceNamePicker, "Gameplay prefab created at this marker. Its root must replicate; keep independent dynamic objects in separate placements.", "et", category: "Mil Slop/Arena Content")]
	protected ResourceName m_rPrefab;

	bool IsPlacementEnabled()
	{
		return m_bPlacementEnabled;
	}

	ResourceName GetSpawnPrefab()
	{
		return m_rPrefab;
	}
}

// Immutable after compilation. The full world matrix preserves nested authoring
// transforms without making the runtime object a physical child of the marker.
class MS_ArenaPrefabPlacement
{
	ResourceName m_rPrefab;
	string m_sLabel;
	EntityID m_SourceEntityId;
	vector m_aTransform[4];
	bool m_bGroupedLoad;
	ref array<ref MS_ArenaPrefabPlacement> m_aLoads;
	ref array<MS_TeamSpawnZoneEntity> m_aSpawnZones;
}

class MS_ArenaContentDefinition
{
	ref array<ref MS_ArenaPrefabPlacement> m_aPlacements = {};

	bool LinkSpawnSurfaces(MS_CompiledArenaAuthoring arena, out string reason)
	{
		foreach (MS_CompiledMatchupAuthoring matchup : arena.m_aCompiledMatchups)
		{
			foreach (MS_CompiledMatchupTeamAuthoring team : matchup.m_aTeams)
			{
				foreach (MS_TeamSpawnZoneEntity zone : team.m_aSpawnZones)
				{
					if (zone.GetSpawnVehicleName().IsEmpty()) continue;
					IEntity authored = arena.m_Arena.GetWorld().FindEntityByName(zone.GetSpawnVehicleName());
					MS_ArenaPrefabPlacement support;
					foreach (MS_ArenaPrefabPlacement placement : m_aPlacements)
					{
						if (authored && placement.m_SourceEntityId == authored.GetID())
						{
							support = placement;
							break;
						}
					}
					if (!support)
					{
						if (Vehicle.Cast(authored) && !authored.GetParent()) continue;
						reason = "spawn_ship_not_in_arena_content:" + zone.GetName() + ":" + zone.GetSpawnVehicleName();
						return false;
					}
					if (!support.m_aSpawnZones) support.m_aSpawnZones = {};
					support.m_aSpawnZones.Insert(zone);
				}
			}
		}
		return true;
	}

	// Explicit Content groups share the same discovery boundary as automatic
	// capture. Configuration subtrees cannot contribute gameplay placements.
	bool AppendAuthoredGroups(IEntity parent, out string failureReason)
	{
		IEntity child = parent.GetChildren();
		while (child)
		{
			MS_ArenaContentEntity group = MS_ArenaContentEntity.Cast(child);
			if (group)
			{
				if (!AppendGroup(group, failureReason))
					return false;
			}
			else if (MS_ArenaPrefabEntity.Cast(child))
			{
				failureReason = "arena prefab placement requires a Content group: " + child.GetName();
				return false;
			}
			else if (!MS_ArenaContentSource.IsConfigurationType(child.Type())
				&& !AppendAuthoredGroups(child, failureReason))
			{
				return false;
			}
			child = child.GetSibling();
		}
		return true;
	}

	bool AppendGroup(MS_ArenaContentEntity group, out string failureReason)
	{
		failureReason = "";
		if (!group || !group.IsContentEnabled())
			return true;
		return AppendChildren(group, failureReason);
	}

	protected bool AppendChildren(IEntity parent, out string failureReason)
	{
		IEntity child = parent.GetChildren();
		while (child)
		{
			MS_ArenaContentEntity group = MS_ArenaContentEntity.Cast(child);
			MS_ArenaPrefabEntity marker = MS_ArenaPrefabEntity.Cast(child);
			if (group)
			{
				if (!AppendGroup(group, failureReason))
					return false;
			}
			else if (marker)
			{
				if (!AppendPlacement(marker, failureReason))
					return false;
			}
			else
			{
				failureReason = string.Format("arena_content_requires_group_or_placement:%1", child.GetName());
				return false;
			}
			child = child.GetSibling();
		}
		return true;
	}

	protected bool AppendPlacement(MS_ArenaPrefabEntity marker, out string failureReason)
	{
		if (!marker.IsPlacementEnabled())
			return true;
		ResourceName prefab = marker.GetSpawnPrefab();
		Resource resource;
		if (!prefab.IsEmpty())
			resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid() || !resource.GetResource().ToEntitySource())
		{
			failureReason = string.Format("arena_content_invalid_prefab:%1:%2", marker.GetName(), prefab);
			return false;
		}
		if (!MS_PrefabOwnershipComponent.CanCapture(resource.GetResource().ToEntitySource()))
		{
			failureReason = string.Format("arena_content_prefab_ownership:%1:%2: use the area's automatic snapshot for multipart content", marker.GetName(), prefab);
			return false;
		}
		if (marker.GetChildren())
		{
			failureReason = string.Format("arena_content_placement_has_children:%1", marker.GetName());
			return false;
		}
		MS_ArenaPrefabPlacement placement = new MS_ArenaPrefabPlacement();
		placement.m_rPrefab = prefab;
		placement.m_sLabel = marker.GetName();
		marker.GetWorldTransform(placement.m_aTransform);
		m_aPlacements.Insert(placement);
		return true;
	}
}
