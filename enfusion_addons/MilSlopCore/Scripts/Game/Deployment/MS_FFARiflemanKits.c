class MS_FFARiflemanKits
{
	static const ResourceName PREFAB = "{AFA1000000000003}Prefabs/Characters/MS_FFA_Rifleman.et";

	protected ref map<string, ResourceName> m_Assigned = new map<string, ResourceName>();

	void Clear() { m_Assigned.Clear(); }

	ResourceName Resolve(string participantId)
	{
		ResourceName kit;
		if (!m_Assigned.Find(participantId, kit))
		{
			kit = SCR_EditableEntityComponentClass.GetRandomVariant(PREFAB);
			m_Assigned.Set(participantId, kit);
		}
		return kit;
	}

	static ResourceName PlayerCharacter(int playerId, SCR_BasePlayerLoadout loadout)
	{
		SCR_FactionPlayerLoadout faction = SCR_FactionPlayerLoadout.Cast(loadout);
		if (!faction || faction.GetFactionKey() != "FFA" || faction.GetDefaultLoadoutResource() != PREFAB)
			return loadout.GetLoadoutResource();
		string identity = MS_DisconnectStandIns.GetIdentity(playerId);
		if (identity.IsEmpty()) return "";
		return MS_DeploymentStateComponent.GetInstance().m_RiflemanKits.Resolve("player:" + identity);
	}

	void CopyAssignment(string fromId, string toId)
	{
		ResourceName kit;
		if (m_Assigned.Find(fromId, kit)) m_Assigned.Set(toId, kit);
	}

	bool CanTakeOver(string identity, string botKey)
	{
		ResourceName playerKit, botKit;
		return !m_Assigned.Find("player:" + identity, playerKit)
			|| !m_Assigned.Find("bot:" + botKey, botKit) || playerKit == botKit;
	}

	void OnIdentityChanged(int playerId, int generation, int revision, string previousId,
		string currentId, SL_ConnectorIdentityScope previousScope, SL_ConnectorIdentityScope currentScope)
	{
		if (previousId.IsEmpty() || currentId.IsEmpty()) return;
		string previous = "player:" + previousId;
		string current = "player:" + currentId;
		if (m_Assigned.Contains(current))
			CopyAssignment(current, previous);
		else
			CopyAssignment(previous, current);
	}
}
