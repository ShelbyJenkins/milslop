[ComponentEditorProps(category: "GameScripted/AggressiveLoitering/Modifiers", description: "Place beneath a team in a two-team matchup. That team loses when none of its ship zones has had usable spawn geometry for 30 seconds. Temporary occupants do not trigger a loss.")]
class AL_ShipSpawnLossModifierComponentClass : AL_MatchModifierComponentClass {}

class AL_ShipSpawnLossModifierComponent : AL_MatchModifierComponent
{
	override AL_MatchModifier Build(out string failureReason)
	{
		failureReason = "Ship spawn loss requires a team using authored ship zones, no random fallback, and exactly two teams";
		MS_MatchupTeamEntity team = MS_MatchupTeamEntity.Cast(GetOwner().GetParent());
		if (!team || team.GetSpawnMode() != MS_ETeamSpawnMode.AUTHORED_ZONES
			|| team.GetCapacityBehavior() != VDEP_ETeamSpawnCapacityBehavior.WAIT_FOR_CAPACITY)
			return null;
		MS_MatchupEntity matchup = MS_MatchupEntity.Cast(team.GetParent());
		if (!matchup) return null;
		int teamCount;
		for (IEntity sibling = matchup.GetChildren(); sibling; sibling = sibling.GetSibling())
			if (MS_MatchupTeamEntity.Cast(sibling)) teamCount++;
		if (teamCount != 2) return null;
		string teamKey;
		if (!team.TryResolveTeamKey(teamKey)) return null;
		array<MS_TeamSpawnZoneEntity> zones = {};
		for (IEntity child = team.GetChildren(); child; child = child.GetSibling())
		{
			MS_TeamSpawnZoneEntity zone = MS_TeamSpawnZoneEntity.Cast(child);
			if (!zone || !zone.IsEnabled()) continue;
			if (!zone.UsesVehicleSurface()) return null;
			zones.Insert(zone);
		}
		if (zones.IsEmpty()) return null;
		AL_ShipSpawnLossModifier modifier = new AL_ShipSpawnLossModifier();
		modifier.m_sTeamKey = teamKey;
		failureReason = "";
		return modifier;
	}
}

class AL_ShipSpawnLossModifier : AL_MatchModifier
{
	// A ship that capsizes and rights itself keeps its spawns.
	static const float LOSS_SECONDS = 30;
	string m_sTeamKey;
	protected float m_fNextCheck;
	protected float m_fUnusableSince;

	override void BeginLive(float startedAt)
	{
		m_fNextCheck = startedAt;
		m_fUnusableSince = -1;
	}

	override AL_RuleCompletion EvaluateCompletion(AL_TeamScoreComponent score, float now)
	{
		if (now < m_fNextCheck) return null;
		MS_VoroSpawnAdapterComponent placement = MS_VoroSpawnAdapterComponent.Cast(
			score.GetOwner().FindComponent(MS_VoroSpawnAdapterComponent));
		VDEP_ESpawnAreaAvailability availability = VDEP_ESpawnAreaAvailability.UNKNOWN;
		if (placement) availability = placement.GetTeamSurfaceAvailability(m_sTeamKey);
		m_fNextCheck = now;
		if (availability != VDEP_ESpawnAreaAvailability.UNKNOWN) m_fNextCheck += 0.5;
		if (availability != VDEP_ESpawnAreaAvailability.UNUSABLE)
		{
			m_fUnusableSince = -1;
			return null;
		}
		if (m_fUnusableSince < 0) m_fUnusableSince = now;
		if (now - m_fUnusableSince < LOSS_SECONDS) return null;
		array<string> teams = {};
		score.CollectScoredTeamKeys(teams);
		if (teams.Count() != 2 || !teams.Contains(m_sTeamKey)) return null;
		AL_RuleCompletion result = new AL_RuleCompletion();
		result.m_eReason = AL_EMatchCompletionReason.AL_MATCH_COMPLETION_OBJECTIVE;
		result.m_fCompletedAt = now;
		foreach (string team : teams)
			if (team != m_sTeamKey) result.m_sWinner = team;
		PrintFormat("AL_MATCH event=ship_spawns_lost team=%1 winner=%2", m_sTeamKey, result.m_sWinner);
		return result;
	}
}
