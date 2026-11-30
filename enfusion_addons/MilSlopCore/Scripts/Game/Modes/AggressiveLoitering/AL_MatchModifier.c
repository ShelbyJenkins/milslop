class AL_MatchParticipant
{
	vector m_vPosition;
	string m_sTeam;
	bool m_bHuman;
}

class AL_MatchModifier
{
	void BeginLive(float startedAt) {}
	void AccumulateScores(AL_TeamScoreComponent score, float now, float deadline, map<string, int> awards) {}
	AL_RuleCompletion EvaluateCompletion(AL_TeamScoreComponent score, float now) { return null; }
}

[ComponentEditorProps(category: "GameScripted/AggressiveLoitering/Modifiers")]
class AL_MatchModifierComponentClass : MS_MatchModifierComponentClass {}

class AL_MatchModifierComponent : MS_MatchModifierComponent
{
	AL_MatchModifier Build(out string failureReason)
	{
		failureReason = "Modifier has no runtime implementation";
		return null;
	}

	static bool BuildChildren(IEntity parent, array<ref AL_MatchModifier> modifiers, out string failureReason)
	{
		failureReason = "";
		array<MS_MatchModifierComponent> authored = {};
		Collect(parent, authored);
		foreach (MS_MatchModifierComponent candidate : authored)
		{
			AL_MatchModifierComponent authoring = AL_MatchModifierComponent.Cast(candidate);
			if (!authoring) continue;
			AL_MatchModifier modifier = authoring.Build(failureReason);
			if (!modifier)
			{
				failureReason = candidate.GetOwner().GetName() + ": " + failureReason;
				return false;
			}
			modifiers.Insert(modifier);
		}
		return true;
	}
}
