// Optional strict policy for consumers whose logical teams replace vanilla
// playable groups. It is deliberately limited to groups registered with
// SCR_GroupsManagerComponent; consumer-owned SCR_AIGroup actors remain usable.
class SL_PlayerGroupPolicy
{
	static bool IsDisabled()
	{
		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		return integration && integration.IsPlayerGroupManagementDisabled();
	}

	static bool IsLockedPlayableGroup(SCR_AIGroup group)
	{
		if (!group || !IsDisabled())
			return false;

		SCR_GroupsManagerComponent groupsManager = SCR_GroupsManagerComponent.GetInstance();
		if (!groupsManager || group.GetGroupID() < 0)
			return false;

		return groupsManager.FindGroup(group.GetGroupID()) == group;
	}
}

// The manager is the authoritative membership boundary. Returning the prior
// group ID from a rejected move keeps the controller and group registry in
// agreement, while a rejected first join remains unassigned (-1).
modded class SCR_GroupsManagerComponent
{
	override bool IsGroupMenuAllowed()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.IsGroupMenuAllowed();
	}

	override bool GetNewGroupsAllowed()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.GetNewGroupsAllowed();
	}

	override bool CanCreateNewGroup(notnull Faction newGroupFaction)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.CanCreateNewGroup(newGroupFaction);
	}

	override bool CanPlayersChangeAttributes()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.CanPlayersChangeAttributes();
	}

	override void SetNewGroupsAllowed(bool isAllowed)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
		{
			super.SetNewGroupsAllowed(false);
			return;
		}

		super.SetNewGroupsAllowed(isAllowed);
	}

	override void SetCanPlayersChangeAttributes(bool isAllowed)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
		{
			super.SetCanPlayersChangeAttributes(false);
			return;
		}

		super.SetCanPlayersChangeAttributes(isAllowed);
	}

	override int MovePlayerToGroup(int playerID, int previousGroupID, int newGroupID)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return previousGroupID;

		return super.MovePlayerToGroup(playerID, previousGroupID, newGroupID);
	}

	override int AddPlayerToGroup(int groupID, int playerID)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return -1;

		return super.AddPlayerToGroup(groupID, playerID);
	}

	override SCR_AIGroup CreateNewPlayableGroup(Faction faction, SCR_EGroupRole groupRole = SCR_EGroupRole.NONE)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return null;

		return super.CreateNewPlayableGroup(faction, groupRole);
	}

	override void SetGroupLeader(int groupID, int playerID)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.SetGroupLeader(groupID, playerID);
	}

	override void SetPrivateGroup(int groupID, bool isPrivate)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.SetPrivateGroup(groupID, isPrivate);
	}
}

// Capability checks keep every stock entry point disabled even if another UI
// reaches the controller without consulting the group-menu flag.
modded class SCR_PlayerControllerGroupComponent
{
	override bool CanPlayerJoinGroup(int playerID, notnull SCR_AIGroup group)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.CanPlayerJoinGroup(playerID, group);
	}

	override bool CanPlayerRemoveGroup(int playerID, notnull SCR_AIGroup group)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.CanPlayerRemoveGroup(playerID, group);
	}

	override bool IsPlayerLeaderOwnGroup()
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.IsPlayerLeaderOwnGroup();
	}

	override bool CanInvitePlayer(int playerID)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return false;

		return super.CanInvitePlayer(playerID);
	}

	override void InviteThisPlayer(int groupID, int fromPlayerID)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.InviteThisPlayer(groupID, fromPlayerID);
	}

	override void RequestGroupLeaderVote(int playerID)
	{
		if (SL_PlayerGroupPolicy.IsDisabled())
			return;

		super.RequestGroupLeaderVote(playerID);
	}
}

// Vanilla player RPCs ultimately call these server-owned setters. Guarding
// registered playable groups here also covers direct or future UI paths while
// leaving unregistered AI groups (including one-group-per-bot consumers) alone.
modded class SCR_AIGroup
{
	override void SetRallyPoint(notnull SCR_MilitaryBaseComponent base, bool force = false)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetRallyPoint(base, force);
	}

	override void AddDeniedRequester(int playerID)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.AddDeniedRequester(playerID);
	}

	override void AddRequester(int playerID)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.AddRequester(playerID);
	}

	override void SetPrivate(bool isPrivate)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetPrivate(isPrivate);
	}

	override void SetPrivacyChangeable(bool IsPrivacyChangeable)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetPrivacyChangeable(IsPrivacyChangeable);
	}

	override void SetGroupFlag(int flagIndex, bool isFromImageset)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetGroupFlag(flagIndex, isFromImageset);
	}

	override void SetCustomGroupFlag(ResourceName flag)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetCustomGroupFlag(flag);
	}

	override void SetCustomName(string name, int authorID)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetCustomName(name, authorID);
	}

	override void SetCustomDescription(string desc, int authorID)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetCustomDescription(desc, authorID);
	}

	override void SetMaxGroupMembers(int value)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetMaxGroupMembers(value);
	}

	override void SetMaxMembers(int maxMembers)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetMaxMembers(maxMembers);
	}

	override void SetGroupLeader(int playerID)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetGroupLeader(playerID);
	}

	override void AddPlayer(int playerID)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.AddPlayer(playerID);
	}

	override void SetRadioFrequency(int frequency)
	{
		if (SL_PlayerGroupPolicy.IsLockedPlayableGroup(this))
			return;

		super.SetRadioFrequency(frequency);
	}
}
