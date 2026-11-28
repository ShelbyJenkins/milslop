// Mil Slop consumes Salt Line through subclasses owned by Core. Salt Line
// remains unaware of native factions and of Mil Slop team resources.

[ComponentEditorProps(category: "GameScripted/Mil Slop/Teams", description: "Loads the active Mil Slop faction-manager definitions into Salt Line at game-mode startup.")]
class MS_TeamSelectionComponentClass : SL_TeamSelectionComponentClass
{
}

class MS_TeamSelectionComponent : SL_TeamSelectionComponent
{
	override void OnGameModeStart()
	{
		if (!m_bIsProxy)
		{
			TeamDefinitionPreset = SL_TeamDefinitionPreset.SL_TEAM_PRESET_CUSTOM;
			Teams = {};
			string rejectionReason;
			if (!BuildMilSlopTeams(MS_FactionConfiguratorEntity.GetInstance(), Teams, rejectionReason))
			{
				Teams = {};
				Print("Mil Slop Teams: startup rejected: " + rejectionReason, LogLevel.ERROR);
			}
			else
				MaximumTeams = Teams.Count();
		}

		super.OnGameModeStart();
	}

	// The reusable Salt Line definitions of the configurator's enabled teams.
	// Startup validation builds the same list to check every playlist entry.
	static bool BuildMilSlopTeams(MS_FactionConfiguratorEntity configurator,
		notnull array<ref SL_TeamDefinition> teams, out string rejectionReason)
	{
		teams.Clear();
		array<MS_TeamEntity> milslopTeams;
		if (!configurator || !configurator.TryBuildConfiguration(milslopTeams, rejectionReason))
		{
			if (rejectionReason.IsEmpty())
				rejectionReason = "active faction manager has no Mil Slop faction configurator";
			return false;
		}
		foreach (MS_TeamEntity milslopTeam : milslopTeams)
		{
			Faction nativeFaction = configurator.GetFactionByKey(milslopTeam.GetConfiguredFactionKey());
			teams.Insert(milslopTeam.CreateSaltLineDefinition(nativeFaction));
		}
		return true;
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Teams", description: "Maps Core-owned reusable teams to their native factions through Salt Line's generic integration contract.")]
class MS_FactionIntegrationComponentClass : SL_FactionIntegrationComponentClass
{
}

class MS_FactionIntegrationComponent : SL_FactionIntegrationComponent
{
	override protected bool ReconcilePlayer(int playerId, string trigger, bool firstApplication)
	{
		MS_DeploymentStateComponent deployment = MS_DeploymentStateComponent.GetInstance();
		MS_WarmupLoadoutComponent warmup = MS_WarmupLoadoutComponent.GetInstance();
		// Neutral staging owns the body and controller until combat deployment.
		// Its MILSLOP affiliation deliberately differs from the committed team.
		if (deployment && warmup && warmup.IsEnabled()
			&& (deployment.ShouldUseWarmupDeployment() || deployment.IsWarmupRetiring()))
			return true;
		return super.ReconcilePlayer(playerId, trigger, firstApplication);
	}
}
