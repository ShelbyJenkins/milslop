// Snapshot members report their actual instances before native initialization
// can separate them from the prefab root. Adoption waits for spawn to finish.
class MS_MatchPrefabSpawn
{
	protected static MS_MatchPrefabSpawn s_Current;
	protected MS_MatchPrefabSpawn m_Previous;
	protected ref MS_MatchEntityRegistry m_Registry;
	protected ref array<IEntity> m_Entities = {};
	protected string m_sLabel;

	void MS_MatchPrefabSpawn(MS_MatchEntityRegistry registry, string label)
	{
		m_Registry = registry;
		m_sLabel = label;
		m_Previous = s_Current;
		s_Current = this;
	}

	static void Record(IEntity entity)
	{
		if (s_Current)
			s_Current.m_Entities.Insert(entity);
	}

	bool Finish(IEntity root)
	{
		s_Current = m_Previous;
		if (root)
		{
			MS_PrefabOwnershipComponent ownership = MS_PrefabOwnershipComponent.Cast(root.FindComponent(MS_PrefabOwnershipComponent));
			if (ownership) ownership.SetMembers(m_Entities);
		}
		bool accepted = m_Registry.Adopt(root, m_sLabel);
		foreach (IEntity entity : m_Entities)
			m_Registry.Adopt(entity, m_sLabel);
		return accepted;
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Retain this generated prefab member's match ownership through native detachment.")]
class MS_PrefabOwnershipComponentClass : ScriptComponentClass
{
}

class MS_PrefabOwnershipComponent : ScriptComponent
{
	protected ref array<IEntity> m_Members;

	void MS_PrefabOwnershipComponent(IEntityComponentSource src, IEntity ent, IEntity parent)
	{
		MS_MatchPrefabSpawn.Record(ent);
	}

	void SetMembers(array<IEntity> members)
	{
		m_Members = members;
	}

	bool GetMembers(array<IEntity> members)
	{
		if (!m_Members) return false;
		members.Copy(m_Members);
		return true;
	}

	static bool CanCapture(IEntitySource source)
	{
		// A single source entity is returned directly. Multipart prefabs must
		// also report members that native initialization can detach.
		return source && (source.GetNumChildren() == 0 || IsComplete(source));
	}

	static bool IsComplete(IEntitySource source)
	{
		if (!source) return false;
		bool present;
		for (int component; component < source.GetComponentCount(); component++)
			if (source.GetComponent(component).GetClassName() == "MS_PrefabOwnershipComponent") present = true;
		if (!present) return false;
		for (int child; child < source.GetNumChildren(); child++)
			if (!IsComplete(source.GetChild(child))) return false;
		return true;
	}
}
