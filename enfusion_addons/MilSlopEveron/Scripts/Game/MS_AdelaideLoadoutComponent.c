[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Release the vehicles and crew in this ship's prefab to native simulation and retain their arena ownership.")]
class MS_AdelaideLoadoutComponentClass : ScriptComponentClass
{
}

class MS_AdelaideLoadoutComponent : ScriptComponent
{
	protected ref set<BaseContainer> m_Prefabs;
	protected ref array<IEntity> m_aMembers;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!owner.GetWorld().IsEditMode())
			// The arena builder adopts the ship after SpawnEntityPrefab returns.
			GetGame().GetCallqueue().Call(Release, owner);
	}

	//! A vehicle or character nested in a prefab; slot parts and boarding crew are not.
	static bool IsMember(IEntity entity)
	{
		if (!Vehicle.Cast(entity) && !ChimeraCharacter.Cast(entity))
			return false;

		EntityPrefabData data = entity.GetPrefabData();
		return data && data.GetPrefab() && data.GetPrefab().GetParent();
	}

	static ResourceName GetCargoVehiclePrefab(IEntity entity)
	{
		if (!Vehicle.Cast(entity)) return ResourceName.Empty;
		EntityPrefabData data = entity.GetPrefabData();
		if (!data) return ResourceName.Empty;
		BaseContainer source = data.GetPrefab();
		if (!source || !SCR_BaseContainerTools.FindComponentSource(IEntitySource.Cast(source.GetParent()), MS_AdelaideLoadoutComponent))
			return ResourceName.Empty;

		// The nested instance name is not a placeable resource.
		return SCR_BaseContainerTools.GetPrefabResourceName(source);
	}

	protected void Release(IEntity owner)
	{
		if (!owner || owner.IsDeleted()) return;
		m_aMembers = {};
		MS_PrefabOwnershipComponent ownership = MS_PrefabOwnershipComponent.Cast(owner.FindComponent(MS_PrefabOwnershipComponent));
		if (ownership && ownership.GetMembers(m_aMembers))
		{
			foreach (IEntity member : m_aMembers)
				if (member && IsMember(member) && member.GetParent() == owner) owner.RemoveChild(member, true);
			m_aMembers = null;
			return;
		}
		// Standalone authored ships have no captured arena spawn operation.
		m_Prefabs = new set<BaseContainer>();
		EntityPrefabData data = owner.GetPrefabData();
		if (data)
		{
			BaseContainer prefab = data.GetPrefab();
			while (prefab)
			{
				m_Prefabs.Insert(prefab);
				prefab = prefab.GetAncestor();
			}
		}

		vector mins, maxs;
		owner.GetWorldBounds(mins, maxs);
		owner.GetWorld().QueryEntitiesBySphere((mins + maxs) * 0.5, vector.Distance(mins, maxs) * 0.5, CollectMember);

		MS_MatchEntityRegistry registry = MS_MatchEntityRegistry.FindOwner(owner);
		foreach (IEntity member : m_aMembers)
		{
			if (member.GetParent() == owner)
				owner.RemoveChild(member, true);
			if (registry)
				registry.Adopt(member, "adelaide_loadout");
		}
		m_aMembers = null;
		m_Prefabs = null;
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(Release);
		super.OnDelete(owner);
	}

	protected bool CollectMember(IEntity entity)
	{
		if (IsMember(entity) && m_Prefabs.Contains(entity.GetPrefabData().GetPrefab().GetParent()))
			m_aMembers.Insert(entity);
		return true;
	}
}

modded class SCR_EditableVehicleComponent
{
	override void OnPostInit(IEntity owner)
	{
		// A client can stream the cargo before the ship. Register it independently before GM replicates a parent.
		if (m_ParentEntity && m_ParentEntity.GetOwner().FindComponent(MS_AdelaideLoadoutComponent) && MS_AdelaideLoadoutComponent.IsMember(owner))
			m_ParentEntity = null;

		super.OnPostInit(owner);
	}
}

modded class SCR_EditableCharacterComponent
{
	// Loadout crew stand where the deck layout puts them. As the ship's children, vanilla would seat
	// them in it, sending the move from inside their spawn before replication registers them.
	override void OnParentEntityChanged(SCR_EditableEntityComponent parentEntity, SCR_EditableEntityComponent parentEntityPrev, bool changedByUser)
	{
		if (!changedByUser && parentEntity && parentEntity.GetOwner().FindComponent(MS_AdelaideLoadoutComponent)
			&& MS_AdelaideLoadoutComponent.IsMember(GetOwner()))
			return;

		super.OnParentEntityChanged(parentEntity, parentEntityPrev, changedByUser);
	}
}

modded class SCR_DuplicateContextAction
{
	override bool CanBePerformed(SCR_EditableEntityComponent hoveredEntity, notnull set<SCR_EditableEntityComponent> selectedEntities, vector cursorWorldPosition, int flags)
	{
		if (!hoveredEntity || !super.CanBePerformed(hoveredEntity, selectedEntities, cursorWorldPosition, flags)) return false;
		ResourceName prefab = MS_AdelaideLoadoutComponent.GetCargoVehiclePrefab(hoveredEntity.GetOwner());
		return prefab.IsEmpty() || (CanBeShown(hoveredEntity, selectedEntities, cursorWorldPosition, flags) && m_PlacingManager.GetPrefabID(prefab) >= 0);
	}

	override void Perform(SCR_EditableEntityComponent hoveredEntity, notnull set<SCR_EditableEntityComponent> selectedEntities, vector cursorWorldPosition, int flags, int param = -1)
	{
		if (!hoveredEntity) return;
		ResourceName prefab = MS_AdelaideLoadoutComponent.GetCargoVehiclePrefab(hoveredEntity.GetOwner());
		if (prefab.IsEmpty())
		{
			super.Perform(hoveredEntity, selectedEntities, cursorWorldPosition, flags, param);
			return;
		}

		m_Recipients.Clear();
		if (m_PlacingManager && hoveredEntity.CanDuplicate(m_Recipients))
			m_PlacingManager.SetSelectedPrefab(prefab, false, true, m_Recipients);
	}
}

modded class SCR_InteractionHandlerComponent
{
	protected IEntity m_MS_LastSeatedVehicle;
	protected bool m_bMS_AdelaideCargo;

	override protected void HandleOverride(notnull ChimeraCharacter character)
	{
		super.HandleOverride(character);
		if (GetManualCollectionOverride() || m_aCollectedNearbyEntities.IsEmpty()) return;

		// HandleVehicle puts the hull first, including when the occupied seat belongs to a turret.
		IEntity vehicle = m_aCollectedNearbyEntities[0];
		if (!vehicle || !character.IsInVehicle()) return;
		if (vehicle != m_MS_LastSeatedVehicle)
		{
			m_MS_LastSeatedVehicle = vehicle;
			m_bMS_AdelaideCargo = !MS_AdelaideLoadoutComponent.GetCargoVehiclePrefab(vehicle).IsEmpty();
		}
		if (!m_bMS_AdelaideCargo) return;

		// The normal interaction query misses vehicles spawned inside the ship even after release.
		m_aCollectedEntities.Copy(m_aCollectedNearbyEntities);
		SetManualCollectionOverride(true);
	}
}
