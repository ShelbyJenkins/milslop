[ComponentEditorProps(category: "GameScripted/AggressiveLoitering/Modifiers", description: "Marks the score polygon with Tasty Wax smoke during its live match.")]
class AL_ScoreZoneSmokeComponentClass : TW_PolygonSmokeBaseComponentClass {}

class AL_ScoreZoneSmokeComponent : TW_PolygonSmokeBaseComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Show the smoke boundary during this matchup.", category: "Smoke")]
	protected bool m_bSmokeEnabled;

	[Attribute("0", UIWidgets.EditBox, "Horizontal distance in metres from the capture zone boundary. Positive places smoke outside, negative inside, and zero on the boundary.", category: "Smoke")]
	protected float m_fCaptureZoneOffset;

	[Attribute("0", UIWidgets.EditBox, "Height in metres above the terrain at each smoke source. Negative values lower the source.", category: "Smoke")]
	protected float m_fVerticalOffset;

	protected static ref array<AL_ScoreZoneSmokeComponent> s_Zones = {};
	protected string m_sMatchupId;
	protected int m_iPlayingSequence;

	override protected string ApplyPlacementOffsets(notnull array<vector> outline, out vector sourceOffset)
	{
		if (!(Math.AbsFloat(m_fCaptureZoneOffset) < float.MAX && Math.AbsFloat(m_fVerticalOffset) < float.MAX))
			return "Capture Zone Offset and Vertical Offset must be finite.";
		sourceOffset = Vector(0, m_fVerticalOffset, 0);
		if (m_fCaptureZoneOffset == 0)
			return "";

		RV_ZonePolygon zone = new RV_ZonePolygon();
		zone.Configure(outline);
		array<vector> segments = {};
		zone.GetStraightBoundarySegments(segments);
		int fallbackCorners;
		if (!RV_BoundaryCurtainGeometry.BuildSignedOffsetLoop(zone, segments, m_fCaptureZoneOffset, outline, fallbackCorners))
			return "Capture Zone Offset does not fit this polygon.";
		return "";
	}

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
