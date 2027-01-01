[EntityEditorProps(category: "GameScripted/AggressiveLoitering/Authoring", description: "Timed team deathmatch for two to six teams. Place scoring modifiers, such as a scoring zone, beneath it.")]
class AL_MatchupEntityClass : MS_MatchupEntityClass {}
class AL_MatchupEntity : MS_MatchupEntity
{
	[Attribute("5", UIWidgets.EditBox, "Seconds after combat player spawns are confirmed before the live match timer and scoring begin. Damage remains enabled.", "0 60 1", category: "Team Deathmatch")]
	protected int m_iMatchStartDelayAfterSpawnSeconds;

	[Attribute("25", UIWidgets.EditBox, "Bonus awarded for a valid enemy elimination.", "0 1000 1", category: "Team Deathmatch")]
	protected int m_iEliminationBonus;

	[Attribute("0", UIWidgets.EditBox, "Delay after an ordinary live-match death before a replacement body is created, in seconds. No custom countdown is shown.", "0 300 1", category: "Team Deathmatch")]
	protected int m_iRespawnDelaySeconds;

	[Attribute("10000", UIWidgets.EditBox, "Delay before a dead or disconnected bot slot is refilled, in milliseconds.", "0 60000 100", category: "Team Deathmatch/Bots")]
	protected int m_iRefillDelayMs;

	[Attribute("20", UIWidgets.EditBox, "Search-and-destroy waypoint completion radius.", "5 100 5", category: "Team Deathmatch/Bots")]
	protected float m_fWaypointRadius;

	[Attribute("10", UIWidgets.EditBox, "Maximum combat-waypoint spread around this matchup's bot-convene marker.", "0 50 1", category: "Team Deathmatch/Bots")]
	protected float m_fCombatWaypointSpread;

	override MS_AuthoredModeFactory CreateModeFactory() { return new MS_AggressiveLoiteringModeFactory(); }
	override string GetModeId() { return MS_AggressiveLoiteringModeFactory.MODE_ID; }
	override string GetRulesetId() { return "timed-team-deathmatch"; }
	override string GetModeDisplayName(int teamCount)
	{
		for (IEntity child = GetChildren(); child; child = child.GetSibling())
		{
			if (child.FindComponent(AL_ScoreZoneModifierComponent))
				return "King of the Hill";
		}
		return "Team Deathmatch";
	}
	override int GetMinimumTeams() { return 2; }
	override int GetMaximumTeams() { return 6; }
	int GetStartDelaySeconds() { return m_iMatchStartDelayAfterSpawnSeconds; }

	// Writes this matchup's rules over the server's team match configuration.
	void ApplyRules(AL_ServerConfig config)
	{
		config.match.startDelaySeconds = m_iMatchStartDelayAfterSpawnSeconds;
		config.match.eliminationBonus = m_iEliminationBonus;
		config.match.respawnDelaySeconds = m_iRespawnDelaySeconds;
		config.bots.refillDelayMs = m_iRefillDelayMs;
		config.bots.waypointRadius = m_fWaypointRadius;
		config.bots.combatWaypointSpread = m_fCombatWaypointSpread;
	}

	override bool ValidateModeAuthoring(out string failureReason)
	{
		AL_ServerConfig config = AL_ServerConfig.CreateDefaults();
		ApplyRules(config);
		if (!AL_RuntimeConfigComponent.ValidateConfiguration(config, failureReason))
			return false;
		array<ref AL_MatchModifier> modifiers = {};
		return AL_MatchModifierComponent.BuildChildren(this, modifiers, failureReason);
	}
}
