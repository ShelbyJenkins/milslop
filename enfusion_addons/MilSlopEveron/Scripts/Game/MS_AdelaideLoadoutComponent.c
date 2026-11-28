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
