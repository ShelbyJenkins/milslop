class MS_FFARiflemanKits
{
	static const ResourceName PREFAB = "{AFA1000000000003}Prefabs/Characters/MS_FFA_Rifleman.et";

	protected ref map<string, ResourceName> m_Assigned = new map<string, ResourceName>();
	protected ref map<string, string> m_Authenticated = new map<string, string>();

	void ResetMatch()
	{
		m_Assigned.Clear();
		if (m_Authenticated.IsEmpty()) return;
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		set<string> connected = new set<string>();
		foreach (int playerId : players)
			connected.Insert(OwnerKey("player:" + MS_DisconnectStandIns.GetIdentity(playerId)));
		map<string, string> aliases = new map<string, string>();
		foreach (string local, string authenticated : m_Authenticated)
			if (connected.Contains(authenticated)) aliases.Set(local, authenticated);
		m_Authenticated = aliases;
	}

	protected string OwnerKey(string participantId)
	{
		string authenticated;
		if (m_Authenticated.Find(participantId, authenticated)) return authenticated;
		return participantId;
	}

	ResourceName Resolve(string participantId)
	{
		participantId = OwnerKey(participantId);
		ResourceName kit;
		if (!m_Assigned.Find(participantId, kit))
		{
			kit = SCR_EditableEntityComponentClass.GetRandomVariant(PREFAB);
			m_Assigned.Set(participantId, kit);
		}
		return kit;
	}

	static ResourceName PlayerCharacter(int playerId, notnull SCR_BasePlayerLoadout loadout)
	{
		SCR_FactionPlayerLoadout faction = SCR_FactionPlayerLoadout.Cast(loadout);
		if (loadout.Type() != SCR_FactionPlayerLoadout || faction.GetFactionKey() != "FFA" || faction.GetDefaultLoadoutResource() != PREFAB)
			return loadout.GetLoadoutResource();
		string identity = MS_DisconnectStandIns.GetIdentity(playerId);
		if (identity.IsEmpty()) return "";
		return MS_DeploymentStateComponent.GetInstance().m_RiflemanKits.Resolve("player:" + identity);
	}

	void RememberTakeover(string identity, IEntity actor)
	{
		string player = OwnerKey("player:" + identity);
		if (m_Assigned.Contains(player) || !actor || !actor.GetPrefabData()) return;
		ResourceName prefab = actor.GetPrefabData().GetPrefabName();
		if (IsRiflemanPrefab(prefab)) m_Assigned.Set(player, prefab);
	}

	protected static bool IsRiflemanPrefab(ResourceName prefab)
	{
		if (prefab == PREFAB) return true;
		IEntityComponentSource editable = SCR_EditableEntityComponentClass.GetEditableEntitySource(Resource.Load(PREFAB));
		SCR_EditableEntityVariantData data;
		if (!editable || !editable.Get("m_VariantData", data) || !data) return false;
		array<SCR_EditableEntityVariant> variants = {};
		data.GetVariants(variants);
		foreach (SCR_EditableEntityVariant variant : variants)
			if (variant.m_sVariantPrefab == prefab) return true;
		return false;
	}

	bool CanTakeOver(string identity, IEntity actor)
	{
		ResourceName playerKit;
		return !m_Assigned.Find(OwnerKey("player:" + identity), playerKit)
			|| (actor && actor.GetPrefabData() && actor.GetPrefabData().GetPrefabName() == playerKit);
	}

	void OnIdentityChanged(int playerId, int generation, int revision, string previousId,
		string currentId, SL_ConnectorIdentityScope previousScope, SL_ConnectorIdentityScope currentScope)
	{
		if (previousId.IsEmpty() || currentId.IsEmpty()) return;
		string previous = "player:" + previousId;
		string current = "player:" + currentId;
		ResourceName provisional;
		if (!m_Assigned.Contains(current) && m_Assigned.Find(previous, provisional))
			m_Assigned.Set(current, provisional);
		m_Assigned.Remove(previous);
		// The audit can finish before the first kit is issued.
		m_Authenticated.Set(previous, current);
	}
}
