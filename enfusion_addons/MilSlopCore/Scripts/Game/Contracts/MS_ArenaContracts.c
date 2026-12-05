// Arena definitions contain identities only. World-space
// layout resources remain owned by the scenario assembly.

[BaseContainerProps()]
class MS_ArenaDefinition : JsonApiStruct
{
	[Attribute("", UIWidgets.EditBox, "Stable arena identifier.", category: "Mil Slop/Arena")]
	string m_sArenaId;

	[Attribute("", UIWidgets.EditBox, "Stable loaded-world identifier.", category: "Mil Slop/Arena")]
	string m_sWorldId;

	[Attribute("", UIWidgets.EditBox, "Player-facing arena name.", category: "Mil Slop/Arena")]
	string m_sDisplayName;

	[Attribute("1", UIWidgets.EditBox, "Minimum supported participant count.", "0 256 1", category: "Mil Slop/Arena")]
	int m_iMinimumPlayers;

	[Attribute("128", UIWidgets.EditBox, "Maximum supported participant count.", "1 256 1", category: "Mil Slop/Arena")]
	int m_iMaximumPlayers;

	void MS_ArenaDefinition()
	{
		RegV("m_sArenaId");
		RegV("m_sWorldId");
		RegV("m_sDisplayName");
		RegV("m_iMinimumPlayers");
		RegV("m_iMaximumPlayers");
	}

	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_sArenaId.IsEmpty() || m_sWorldId.IsEmpty())
		{
			rejectionReason = "arena or world id is empty";
			return false;
		}

		if (m_iMinimumPlayers < 0 || m_iMaximumPlayers < m_iMinimumPlayers)
		{
			rejectionReason = "arena player range is invalid";
			return false;
		}

		return true;
	}

	bool SupportsPlayerCount(int playerCount)
	{
		return playerCount >= m_iMinimumPlayers
			&& playerCount <= m_iMaximumPlayers;
	}
}

// A world assembly supplies one binding per arena definition. Core activates
// the binding before mode preparation and releases it after mode teardown, so
// concrete modes never select world entities themselves.
class MS_ArenaBinding
{
	bool Activate(MS_MatchContext context, out string failureReason)
	{
		failureReason = "arena binding did not implement Activate";
		return false;
	}

	// Activate accepts the match; the host waits here before mode preparation.
	// Synchronous bindings retain their existing behavior through this default.
	MS_EOperationStatus PollActivation(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	// Core calls this only after warmup producers, possession and owned content
	// have retired. Combat placement cannot begin until it succeeds.
	MS_EOperationStatus BeginCombatConstruction(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	MS_EOperationStatus PollCombatConstruction(out string failureReason)
	{
		failureReason = "";
		return MS_EOperationStatus.SUCCEEDED;
	}

	bool Deactivate(out string failureReason)
	{
		failureReason = "";
		return true;
	}

	void ForceDeactivate()
	{
	}
}

[BaseContainerProps()]
class MS_PlaylistEntry : JsonApiStruct
{
	ResourceName m_rStartMessageLayout;
	string m_sLoadingScreenLocation;

	[Attribute("", UIWidgets.EditBox, "Stable playlist-entry identifier.", category: "Mil Slop/Playlist")]
	string m_sEntryId;

	[Attribute("", UIWidgets.EditBox, "Required loaded-world identifier.", category: "Mil Slop/Playlist")]
	string m_sWorldId;

	[Attribute("", UIWidgets.EditBox, "Arena selected by this entry.", category: "Mil Slop/Playlist")]
	string m_sArenaId;

	// The mode this entry plays, and its names for logs and results.
	ref MS_ModeFactory m_Mode;
	string m_sModeId;
	string m_sRulesetId;

	[Attribute("0", UIWidgets.EditBox, "Optional entry-level minimum players; zero uses mode and arena limits.", "0 256 1", category: "Mil Slop/Playlist")]
	int m_iMinimumPlayers;

	[Attribute("0", UIWidgets.EditBox, "Optional entry-level maximum players; zero uses mode and arena limits.", "0 256 1", category: "Mil Slop/Playlist")]
	int m_iMaximumPlayers;

	[Attribute("0", UIWidgets.EditBox, "Number of completed selections before this entry is preferred again.", "0 100 1", category: "Mil Slop/Playlist")]
	int m_iCooldownMatches;

	// Turns per shuffled cycle.
	float m_fWeight = 1;

	// Optional entry-level match environment. Each axis it leaves null or
	// inheriting defers to the world default carried by the host policy.
	[Attribute("", UIWidgets.Object, "Optional entry-level time of day and weather; inherit defers to the world default.", category: "Mil Slop/Playlist")]
	ref MS_MatchEnvironmentSpec m_Environment;

	void MS_PlaylistEntry()
	{
		RegV("m_rStartMessageLayout");
		RegV("m_sLoadingScreenLocation");
		RegV("m_sEntryId");
		RegV("m_sWorldId");
		RegV("m_sArenaId");
		RegV("m_sModeId");
		RegV("m_sRulesetId");
		RegV("m_iMinimumPlayers");
		RegV("m_iMaximumPlayers");
		RegV("m_iCooldownMatches");
		RegV("m_fWeight");
		RegV("m_Environment");
	}

	// The minimum bounds the cycles the selector deals before an entry gets a turn.
	static bool IsWeightValid(float weight)
	{
		return weight >= 0.01 && weight <= 100;
	}

	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_sEntryId.IsEmpty()
			|| m_sWorldId.IsEmpty()
			|| m_sArenaId.IsEmpty()
			|| m_sModeId.IsEmpty()
			|| m_sRulesetId.IsEmpty())
		{
			rejectionReason = "playlist entry has an empty identity";
			return false;
		}

		if (m_iMinimumPlayers < 0
			|| m_iMaximumPlayers < 0
			|| (m_iMaximumPlayers > 0 && m_iMaximumPlayers < m_iMinimumPlayers))
		{
			rejectionReason = "playlist entry player range is invalid";
			return false;
		}

		if (m_iCooldownMatches < 0)
		{
			rejectionReason = "playlist cooldown is negative";
			return false;
		}

		if (!IsWeightValid(m_fWeight))
		{
			rejectionReason = "playlist weight is outside 0.01 to 100";
			return false;
		}

		if (m_Environment && !m_Environment.IsValid(rejectionReason))
			return false;

		return true;
	}

	bool SupportsPlayerCount(int playerCount)
	{
		if (m_iMinimumPlayers > 0 && playerCount < m_iMinimumPlayers)
			return false;

		return m_iMaximumPlayers <= 0 || playerCount <= m_iMaximumPlayers;
	}
}
