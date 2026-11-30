[ComponentEditorProps(category: "GameScripted/AggressiveLoitering/Modifiers", description: "Place its MacGuffin configurator beneath the defending team in a two-team matchup, where the MacGuffin should spawn. It spawns when the round goes live, and the other team wins the round when it is captured or destroyed.")]
class AL_MacGuffinModifierComponentClass : AL_MatchModifierComponentClass {}

class AL_MacGuffinModifierComponent : AL_MatchModifierComponent
{
	override AL_MatchModifier Build(out string failureReason)
	{
		failureReason = "MacGuffin requires a MacGuffin configurator beneath a team in a two-team matchup";
		AL_MacGuffinModifier modifier = new AL_MacGuffinModifier();
		modifier.m_Configurator = MS_MacGuffinConfiguratorEntity.Cast(GetOwner());
		MS_MatchupTeamEntity team = MS_MatchupTeamEntity.Cast(GetOwner().GetParent());
		if (!modifier.m_Configurator || !team || !team.TryResolveTeamKey(modifier.m_sDefender)) return null;
		int teamCount;
		for (IEntity sibling = team.GetParent().GetChildren(); sibling; sibling = sibling.GetSibling())
		{
			MS_MatchupTeamEntity other = MS_MatchupTeamEntity.Cast(sibling);
			if (!other) continue;
			teamCount++;
			if (other != team && !other.TryResolveTeamKey(modifier.m_sAttacker)) return null;
		}
		if (teamCount != 2) return null;
		failureReason = "";
		return modifier;
	}
}

class AL_MacGuffinModifier : AL_MatchModifier
{
	MS_MacGuffinConfiguratorEntity m_Configurator;
	string m_sDefender;
	string m_sAttacker;

	override void BeginLive(float startedAt)
	{
		AL_TeamScoreComponent score = AL_TeamScoreComponent.Cast(GetGame().GetGameMode().FindComponent(AL_TeamScoreComponent));
		m_Configurator.SetDefendingFaction(m_sDefender);
		score.GetMatchController().GetMatchEntities().Adopt(m_Configurator.Start(), "macguffin");
	}

	override AL_RuleCompletion EvaluateCompletion(AL_TeamScoreComponent score, float now)
	{
		if (!m_Configurator.IsSettled()) return null;
		AL_RuleCompletion result = new AL_RuleCompletion();
		result.m_eReason = AL_EMatchCompletionReason.AL_MATCH_COMPLETION_OBJECTIVE;
		result.m_fCompletedAt = now;
		result.m_sWinner = m_sAttacker;
		PrintFormat("AL_MATCH event=macguffin_settled defender=%1 winner=%2", m_sDefender, m_sAttacker);
		return result;
	}
}
