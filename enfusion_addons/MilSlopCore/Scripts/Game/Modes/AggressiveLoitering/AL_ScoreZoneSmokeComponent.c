[ComponentEditorProps(category: "GameScripted/AggressiveLoitering/Modifiers", description: "Marks the score polygon with Tasty Wax smoke during its live match.")]
class AL_ScoreZoneSmokeComponentClass : TW_PolygonSmokeComponentClass {}

class AL_ScoreZoneSmokeComponent : TW_PolygonSmokeComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Show the smoke boundary during this matchup.", category: "Smoke")]
	protected bool m_bSmokeEnabled;

	protected static ref array<AL_ScoreZoneSmokeComponent> s_Zones = {};
	protected string m_sMatchupId;
	protected int m_iPlayingSequence;

	override protected void Initialize()
	{
		if (!m_bSmokeEnabled || System.IsConsoleApp())
			return;
		IEntity owner = GetOwner();
		AL_ScoreZoneModifierComponent zone = AL_ScoreZoneModifierComponent.Cast(owner.FindComponent(AL_ScoreZoneModifierComponent));
		if (!zone || !zone.IsEnabled())
			return;
		for (IEntity parent = owner.GetParent(); parent; parent = parent.GetParent())
		{
			MS_MatchupEntity matchup = MS_MatchupEntity.Cast(parent);
			if (!matchup)
				continue;
			m_sMatchupId = matchup.ResolveEffectiveMatchupId();
			break;
		}
		if (m_sMatchupId.IsEmpty())
			return;
		s_Zones.Insert(this);
		IEntity gameMode = GetGame().GetGameMode();
		if (gameMode)
			UpdatePlayback(AL_TeamScoreComponent.Cast(gameMode.FindComponent(AL_TeamScoreComponent)));
	}

	void ValidateAuthoring()
	{
		if (m_bSmokeEnabled)
			PrepareLayout();
	}

	static void UpdateAll(AL_TeamScoreComponent score)
	{
		foreach (AL_ScoreZoneSmokeComponent zone : s_Zones)
			zone.UpdatePlayback(score);
	}

	protected void UpdatePlayback(AL_TeamScoreComponent score)
	{
		int sequence;
		if (score && score.GetLiveMatchupId() == m_sMatchupId)
			sequence = score.GetMatchSequence();
		if (m_iPlayingSequence == sequence)
			return;
		StopPlayback();
		m_iPlayingSequence = sequence;
		if (sequence > 0)
			StartPlayback(score.GetPhaseStartedAtSeconds());
	}

#ifdef WORKBENCH
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (m_bSmokeEnabled)
			super._WB_AfterWorldUpdate(owner, timeSlice);
	}
#endif

	override void OnDelete(IEntity owner)
	{
		s_Zones.RemoveItem(this);
		super.OnDelete(owner);
	}
}
