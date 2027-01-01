enum MS_ESurvivorWinnerScope
{
	TEAMS,
	INDIVIDUALS
}

[BaseContainerProps()]
class MS_SurvivorEvacuationSettings
{
	[Attribute("0", UIWidgets.CheckBox, "Test-only teleport from the pickup area to the safe destination. Leave disabled for normal play.")]
	bool m_bEnabled;
	[Attribute("40", UIWidgets.EditBox, "Living characters within this many metres of the bot convene marker can evacuate.", "1 200 1")]
	float m_fPickupRadius;
	[Attribute("35", UIWidgets.EditBox, "Evacuate once the approaching inner boundary is this far from the convene marker, in metres.", "1 200 1")]
	float m_fWallClearance;
	[Attribute("0 0 0", UIWidgets.EditBox, "Safe destination relative to this matchup. Height is snapped to terrain. Must remain on the safe side of the final wall.")]
	vector m_vSafePosition;
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Survivor", description: "Survival round. Winners must be alive on the safe side of the wall. Configure teams or individuals, respawns, and how many contenders end the round.")]
class MS_SurvivorMatchupEntityClass : MS_MatchupEntityClass {}
class MS_SurvivorMatchupEntity : MS_MatchupEntity
{
	[Attribute("0", UIWidgets.ComboBox, "Award teams or individual participants.", "", ParamEnumArray.FromEnum(MS_ESurvivorWinnerScope), category: "Survivor")]
	MS_ESurvivorWinnerScope m_eWinnerScope;
	[Attribute("0", UIWidgets.EditBox, "Zero waits for the round end and awards every survivor. A positive count ends early when that many contenders remain. Use 1 for last person/team standing.", "0 128 1", category: "Survivor")]
	int m_iLastContenders;
	[Attribute("1", UIWidgets.CheckBox, "Allow respawns while the team has spawn space ahead of the wall. Disable for battle royale.", category: "Survivor")]
	bool m_bAllowRespawns;
	[Attribute("3", UIWidgets.EditBox, "Respawn delay in seconds.", "0 300 1", category: "Survivor")]
	int m_iRespawnSeconds;
	[Attribute("1", UIWidgets.CheckBox, "End when the moving straight wall reaches its destination. The timer follows actual wall progress. Otherwise use the matchup time limit.", category: "Survivor")]
	bool m_bFinishWithWall;
	[Attribute("", UIWidgets.Object, "Test-only evacuation teleport. Enable explicitly to exercise evacuation and round completion without driving the boat.", category: "Survivor / Testing")]
	ref MS_SurvivorEvacuationSettings m_Evacuation;

	override MS_AuthoredModeFactory CreateModeFactory() { return new MS_SurvivorModeFactory(); }
	override string GetModeId() { return "survivor"; }
	override string GetRulesetId() { return "survival"; }
	override string GetModeDisplayName(int teamCount)
	{
		if (UsesIndividualSpawns()) return "Individual Survivor";
		return "Team Survivor";
	}
	override bool RequiresBotConvene() { return true; }
	override bool UsesIndividualSpawns() { return m_eWinnerScope == MS_ESurvivorWinnerScope.INDIVIDUALS; }
	override bool ValidateModeAuthoring(out string failureReason)
	{
		failureReason = "";
		if (m_iLastContenders < 0 || m_iLastContenders > 128
			|| m_iRespawnSeconds < 0 || m_iRespawnSeconds > 300
			|| (m_eWinnerScope != MS_ESurvivorWinnerScope.TEAMS && m_eWinnerScope != MS_ESurvivorWinnerScope.INDIVIDUALS))
			failureReason = "invalid_survivor_rules";
		if (m_Evacuation && m_Evacuation.m_bEnabled
			&& (!m_bFinishWithWall || m_Evacuation.m_fPickupRadius <= 0 || m_Evacuation.m_fWallClearance <= 0))
			failureReason = "survivor_evacuation_requires_moving_wall_and_positive_radius_clearance";
		return failureReason.IsEmpty();
	}
}

class MS_SurvivorModeFactory : MS_AuthoredModeFactory
{
	protected ref map<string, int> m_Durations = new map<string, int>();

	static ResourceName GetBotWaypointPrefab(MS_CompiledMatchupAuthoring entry)
	{
		if (entry.m_BotBoardVehicleMarker) return MS_BotVehicleBoarding.APPROACH_WAYPOINT;
		if (MS_BotWalkAboardMarkerEntity.Cast(entry.m_BotConveneMarker))
			return "{8CF32B4E2F5BD1A3}Prefabs/AI/MS_Waypoint_WalkAboard.et";
		return MS_BotActor.MOVE_WAYPOINT_PREFAB;
	}

	override MS_ModeModule CreateMode(MS_MatchContext context) { return new MS_SurvivorModeModule(); }
	override int ResolveTimeLimitSeconds(MS_MatchupEntity matchup) { return m_Durations.Get(matchup.ResolveEffectiveMatchupId()); }

	override void ValidateServices(MS_StartupContext context)
	{
		context.RequireComponent(MS_SurvivorComponent, "Survivor");
		context.RequireComponent(MS_SurvivalPresentationComponent, "Survivor");
		context.RequireComponent(RV_VeilMotionComponent, "Survivor");
		context.RequireNamedEntity(MS_SurvivorWallCamera.CAMERA_NAME, MS_SurvivorWallCamera, "Survivor");
		context.RequireResource(MS_BotActor.GROUP_PREFAB, SCR_AIGroup, "Survivor");
	}

	override void ValidateEntry(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry)
	{
		MS_SurvivorMatchupEntity matchup = MS_SurvivorMatchupEntity.Cast(entry.m_Matchup);
		string owner = "Survivor " + entry.m_sMatchupId;
		MS_SurvivorComponent gameplay;
		if (context.m_GameMode)
			gameplay = MS_SurvivorComponent.Cast(context.m_GameMode.FindComponent(MS_SurvivorComponent));
		if (!gameplay)
			return;
		if (matchup.m_eWinnerScope == MS_ESurvivorWinnerScope.INDIVIDUALS)
			context.RequireSelfHostileFaction("FFA", owner);
		else if (matchup.m_iLastContenders > 0 && matchup.m_iLastContenders >= entry.m_aTeams.Count())
			context.Fail(owner + ": last contenders must be fewer than the team count, or zero");
		string reason;
		if (!entry.m_BotConveneMarker)
			context.Fail(owner + ": requires a bot convene or boarding marker");
		else
			context.RequireResource(GetBotWaypointPrefab(entry), AIWaypoint, owner);
		if (!gameplay.ValidateBotCharacters(entry, reason))
			context.Fail(owner + ": " + reason);
		if (!MS_SurvivorComponent.ValidateEvacuation(matchup, arena.m_RainbowVeilZone.m_Veil, context.m_World, reason))
			context.Fail(owner + ": " + reason);
	}

	override bool AddMatchup(MS_ScenarioCompiledAuthoring compiled, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry, out string failureReason)
	{
		MS_SurvivorMatchupEntity matchup = MS_SurvivorMatchupEntity.Cast(entry.m_Matchup);
		failureReason = "";
		if (matchup.m_eWinnerScope == MS_ESurvivorWinnerScope.INDIVIDUALS
			&& (entry.m_aTeams.Count() != 1 || entry.m_aTeams[0].m_sTeamKey != "FFA"))
		{
			failureReason = "individual_survivor_requires_one_hostile_FFA_pool";
			return false;
		}
		// A consumed team region must never fall back to spawning elsewhere.
		foreach (MS_CompiledMatchupTeamAuthoring team : entry.m_aTeams)
		{
			if (!team.m_bRandomSpawnInArena && team.m_eSpawnCapacityBehavior == VDEP_ETeamSpawnCapacityBehavior.FALLBACK_TO_OVERALL_RANDOM)
			{
				failureReason = "survivor_spawn_zones_must_wait_for_capacity:" + team.m_sTeamKey;
				return false;
			}
		}
		int duration = matchup.ResolveTimeLimitSeconds(600);
		if (matchup.m_bFinishWithWall)
		{
			RV_CompiledVeilDescriptor veil = arena.m_RainbowVeilZone.m_Veil;
			if (!veil || !veil.IsStraightWall() || !veil.HasMotion())
			{
				failureReason = "survivor_requires_moving_straight_wall";
				return false;
			}
			RV_StraightWallSchedule schedule;
			if (!RV_StraightWallPath.ResolveSchedule(veil, veil.m_Motion, schedule, failureReason)) return false;
			duration = Math.Ceil(veil.m_Motion.m_fStartDelaySeconds + schedule.m_fDuration);
		}
		m_Durations.Set(entry.m_sMatchupId, duration);
		return true;
	}
}

class MS_SurvivorDeploymentPolicy : MS_DeploymentPolicy
{
	protected MS_SurvivorComponent m_Gameplay;
	void MS_SurvivorDeploymentPolicy(MS_SurvivorComponent gameplay) { m_Gameplay = gameplay; }
	override bool UsesIndividualSpawns() { return m_Gameplay.UsesIndividualWinners(); }
	override bool HandlePlayerEntry(int playerId, MS_EPlayerEntry entry) { return m_Gameplay.TryTakeover(playerId, entry); }
	override MS_EPlayerAdmission GetPlayerAdmission(int playerId, MS_EPlayerEntry entry)
	{
		if (m_Gameplay.CanEnter(playerId, entry))
		{
			if (entry == MS_EPlayerEntry.RESPAWN) return MS_EPlayerAdmission.RESPAWN;
			return MS_EPlayerAdmission.ENTER;
		}
		return MS_EPlayerAdmission.WAIT_FOR_NEXT_MATCH;
	}
}
