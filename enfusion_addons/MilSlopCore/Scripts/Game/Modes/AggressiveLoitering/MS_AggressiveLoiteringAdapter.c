// Core's AL mode registration and lifecycle adapter.

class MS_AggressiveLoiteringModeFactory : MS_AuthoredModeFactory
{
	static const string MODE_ID = "aggressive-loitering";
	protected AL_RuntimeConfigComponent m_Configuration;

	override bool ConfigureRuntime(MS_ScenarioCompiledAuthoring compiled, out string reason)
	{
		reason = "";
		if (GetGame() && GetGame().GetGameMode())
			m_Configuration = AL_RuntimeConfigComponent.Cast(
				GetGame().GetGameMode().FindComponent(AL_RuntimeConfigComponent));
		if (!m_Configuration)
		{
			reason = "AL runtime configuration is unavailable";
			return false;
		}
		return m_Configuration.ConfigureFromHost(compiled.m_Root, compiled.m_iMaximumPlayers, reason);
	}

	// The editor resolves durations without a running game mode.
	override int ResolveTimeLimitSeconds(MS_MatchupEntity matchup)
	{
		if (m_Configuration)
			return matchup.ResolveTimeLimitSeconds(m_Configuration.GetTimeLimitSeconds());
		return matchup.ResolveTimeLimitSeconds(AL_ServerConfig.CreateDefaults().match.timeLimitSeconds);
	}

	override int ResolveStartDelaySeconds(MS_MatchupEntity matchup)
	{
		if (m_Configuration && !m_Configuration.UsesAuthoredRules())
			return m_Configuration.GetStartDelaySeconds();
		return AL_MatchupEntity.Cast(matchup).GetStartDelaySeconds();
	}

	override void ValidateServices(MS_StartupContext context)
	{
		context.RequireComponent(AL_RuntimeConfigComponent, "AL");
		context.RequireComponent(AL_TeamScoreComponent, "AL");
		context.RequireComponent(AL_BotPopulationComponent, "AL");
		AL_BotPopulationComponent bots = FindBots(context);
		string reason;
		if (bots && !bots.ValidateBotResources(reason))
			context.Fail("AL: " + reason);
	}

	// The roster and resources AL_MatchController checks when it prepares.
	override void ValidateEntry(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry)
	{
		ValidateTeams(context, entry, "AL " + entry.m_sMatchupId);
		array<MS_MatchModifierComponent> modifiers = {};
		MS_MatchModifierComponent.Collect(entry.m_Matchup, modifiers);
		foreach (MS_MatchModifierComponent modifier : modifiers)
		{
			if (!AL_MacGuffinModifierComponent.Cast(modifier)) continue;
			MS_MacGuffinConfiguratorEntity objective = MS_MacGuffinConfiguratorEntity.Cast(modifier.GetOwner());
			if (objective) objective.ValidateStartup(context, arena.m_Arena);
		}
	}

	// Also checks the teams of another mode's matchup that the match controller hosts.
	static void ValidateTeams(MS_StartupContext context, MS_CompiledMatchupAuthoring entry, string owner)
	{
		ValidateCombatCentre(context, entry, owner);
		if (!context.m_bSeatedTeamsValid)
			return;
		string reason;
		if (!AL_TeamScorePolicy.ValidateSupportedRoster(context.m_aSeatedTeams, reason))
			context.Fail(owner + ": " + reason);
		foreach (SL_TeamDefinition team : context.m_aSeatedTeams)
		{
			if (team.displayName.IsEmpty())
				context.Fail(owner + ": team " + team.teamKey + " has no display name");
		}
		AL_BotPopulationComponent bots = FindBots(context);
		if (bots && !bots.ValidateTeamCharacterResources(context.m_aSeatedTeams, reason))
			context.Fail(owner + ": " + reason);
	}

	// AL_BotPopulationComponent resolves its bots' combat centre from the
	// matchup's marker against the selected boundary; a marker it cannot
	// place inside leaves the match without bots.
	protected static void ValidateCombatCentre(MS_StartupContext context, MS_CompiledMatchupAuthoring entry, string owner)
	{
		MS_BotConveneMarkerEntity marker = entry.m_BotConveneMarker;
		RV_ZoneShape shape = context.m_ZoneShape;
		if (!marker || !shape)
			return;
		vector position = marker.GetConvenePosition();
		if (entry.m_BotBoardVehicleMarker || MS_BotWalkAboardMarkerEntity.Cast(marker))
		{
			if (shape.SignedDistance(position) > 0)
				context.Fail(owner + ": boarding marker " + marker.GetName() + " is outside the arena boundary");
			return;
		}
		position[1] = context.m_World.GetSurfaceY(position[0], position[2]);
		vector interior;
		if (shape.SignedDistance(position) > 0 && !shape.FindNearestInterior(position, 0.25, interior))
			context.Fail(owner + ": bot convene marker " + marker.GetName() + " is outside the arena boundary with no interior point near it");
	}

	protected static AL_BotPopulationComponent FindBots(MS_StartupContext context)
	{
		if (!context.m_GameMode)
			return null;
		return AL_BotPopulationComponent.Cast(context.m_GameMode.FindComponent(AL_BotPopulationComponent));
	}

	override MS_ModeModule CreateMode(MS_MatchContext context)
	{
		return new MS_AggressiveLoiteringModeModule();
	}
}

class MS_AggressiveLoiteringModeModule : MS_EnvironmentModeModule
{
	// Set by a mode that hosts its teams here under its own rules.
	protected ref AL_Ruleset m_Rules;
	protected AL_MatchController m_MatchController;

	protected bool ResolveMatchController(out string failureReason)
	{
		failureReason = "";
		AL_TeamScoreComponent score = AL_TeamScoreComponent.Cast(GetGame().GetGameMode().FindComponent(AL_TeamScoreComponent));
		m_MatchController = null;
		if (score) m_MatchController = score.GetMatchController();
		if (!m_MatchController) failureReason = "AL match controller unavailable";
		return m_MatchController != null;
	}

	override MS_EOperationStatus BeginPrepare(MS_MatchContext context, out string failureReason)
	{
		if (super.BeginPrepare(context, failureReason) != MS_EOperationStatus.SUCCEEDED || !ResolveMatchController(failureReason))
			return MS_EOperationStatus.FAILED;
		AL_BotPopulationComponent bots = AL_BotPopulationComponent.Cast(GetGame().GetGameMode().FindComponent(AL_BotPopulationComponent));
		if (bots) bots.SetMatchOwnership(context.m_Entities, context.m_ActorsLayer);
		MS_BotIdentityConsumerComponent identity = MS_BotIdentityConsumerComponent.Cast(GetGame().GetGameMode().FindComponent(MS_BotIdentityConsumerComponent));
		if (identity) identity.SetBotProvider(bots);
		return m_MatchController.HostBeginGameplay(context, failureReason, m_Rules);
	}
	override MS_EOperationStatus PollPrepare(out string failureReason) { return m_MatchController.HostPollGameplay(failureReason); }
	override MS_EOperationStatus BeginTeardown(out string failureReason)
	{
		super.ForceTeardown();
		failureReason = "";
		if (!m_MatchController) return MS_EOperationStatus.SUCCEEDED;
		return m_MatchController.HostBeginTeardown(failureReason);
	}
	override MS_EOperationStatus PollTeardown(out string failureReason)
	{
		failureReason = "";
		if (!m_MatchController) return MS_EOperationStatus.SUCCEEDED;
		MS_EOperationStatus status = m_MatchController.HostPollTeardown(failureReason);
		if (status == MS_EOperationStatus.SUCCEEDED) DetachBotIdentity();
		return status;
	}
	override void ForceTeardown()
	{
		super.ForceTeardown();
		if (m_MatchController) m_MatchController.HostForceTeardown();
		DetachBotIdentity();
	}
	protected void DetachBotIdentity()
	{
		MS_BotIdentityConsumerComponent identity = MS_BotIdentityConsumerComponent.Cast(GetGame().GetGameMode().FindComponent(MS_BotIdentityConsumerComponent));
		if (identity) identity.SetBotProvider(null);
	}
	override MS_ModeJoinInProgressState BuildJoinInProgressState()
	{
		if (!m_MatchController) return new MS_ModeJoinInProgressState();
		return m_MatchController.BuildHostJoinInProgressState();
	}

	override MS_EOperationStatus BeginStart(out string failureReason)
	{
		if (!ResolveMatchController(failureReason))
			return MS_EOperationStatus.FAILED;
		return m_MatchController.HostBeginStart(failureReason);
	}

	override MS_EOperationStatus PollStart(out string failureReason)
	{
		if (!ResolveMatchController(failureReason))
			return MS_EOperationStatus.FAILED;
		return m_MatchController.HostPollStart(failureReason);
	}

	override MS_EOperationStatus PollMatch(
		out MS_MatchResult result,
		out string failureReason)
	{
		result = null;
		if (!ResolveMatchController(failureReason))
			return MS_EOperationStatus.FAILED;
		MS_SpectatorComponent.GetInstance().SpectateWaitingPlayers();
		return m_MatchController.HostPollMatch(result, failureReason);
	}

	override void PollResults() { MS_SpectatorComponent.GetInstance().SpectateWaitingPlayers(); }
}
