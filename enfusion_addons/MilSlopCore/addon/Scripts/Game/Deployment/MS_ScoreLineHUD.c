// The leading score fills the bar; one circle compares the viewer or runner-up.
class MS_ScoreLineHUD : MS_MatchHUDContent
{
	protected MS_StandingsLineComponent m_Standings;
	protected SizeLayoutWidget m_wRow;
	protected SizeLayoutWidget m_wRail;
	protected SizeLayoutWidget m_wFill;
	protected SizeLayoutWidget m_wMarker;
	protected TextWidget m_wPlace;
	protected ref MS_StandingsShape m_RailShape;
	protected ref MS_StandingsShape m_FillShape;
	protected ref MS_StandingsShape m_MarkerShape;
	protected int m_iPlayer = -1;
	protected int m_iReference = -1;
	protected int m_iMarker = -1;

	void MS_ScoreLineHUD(MS_StandingsLineComponent standings) { m_Standings = standings; }

	override bool Bind(Widget root)
	{
		m_wRow = SizeLayoutWidget.Cast(root.FindAnyWidget("ScoreLineRow"));
		m_wRail = SizeLayoutWidget.Cast(root.FindAnyWidget("ScoreLineRailSize"));
		m_wFill = SizeLayoutWidget.Cast(root.FindAnyWidget("ScoreLineFillSize"));
		m_wMarker = SizeLayoutWidget.Cast(root.FindAnyWidget("ScoreLineMarkerSize"));
		m_wPlace = TextWidget.Cast(root.FindAnyWidget("StandingsPlace"));
		CanvasWidget rail = CanvasWidget.Cast(root.FindAnyWidget("ScoreLineRail"));
		CanvasWidget fill = CanvasWidget.Cast(root.FindAnyWidget("ScoreLineFill"));
		CanvasWidget marker = CanvasWidget.Cast(root.FindAnyWidget("ScoreLineMarker"));
		if (!m_wRow || !m_wRail || !m_wFill || !m_wMarker || !m_wPlace || !rail || !fill || !marker)
			return false;
		m_RailShape = new MS_StandingsShape(rail);
		m_FillShape = new MS_StandingsShape(fill);
		m_MarkerShape = new MS_StandingsShape(marker);
		return true;
	}

	override void Refresh(int sequence)
	{
		m_iPlayer = -1;
		PlayerController controller = GetGame().GetPlayerController();
		if (controller) m_iPlayer = m_Standings.FindCompetitor(controller.GetPlayerId());
		m_iReference = m_Standings.GetLeader();
		m_iMarker = m_iPlayer;
		if (m_iPlayer >= 0 && m_Standings.GetPlace(m_iPlayer) == 1)
		{
			m_iReference = m_iPlayer;
			m_iMarker = FindChallenger();
		}
		if (m_iPlayer >= 0)
			m_wPlace.SetText(string.Format("%1/%2", m_Standings.GetPlace(m_iPlayer), m_Standings.GetCompetitorCount()));
		else
			m_wPlace.SetText("");
	}

	protected int FindChallenger()
	{
		int challenger = -1;
		for (int competitor = 0; competitor < m_Standings.GetCompetitorCount(); competitor++)
		{
			if (competitor == m_iPlayer) continue;
			if (challenger < 0 || m_Standings.GetPlace(competitor) < m_Standings.GetPlace(challenger))
				challenger = competitor;
		}
		return challenger;
	}

	override void SetGeometry(float width, float height, bool preparing)
	{
		m_wRow.SetVisible(!preparing);
		m_wPlace.SetVisible(!preparing && m_iPlayer >= 0);
		if (preparing) return;
		float diameter = m_wRail.GetHeightOverride();
		float rowWidth = m_wRow.GetWidthOverride();
		m_wRail.SetWidthOverride(rowWidth);
		m_wFill.SetWidthOverride(rowWidth);
		m_wFill.SetHeightOverride(diameter);
		m_wMarker.SetWidthOverride(diameter);
		m_wMarker.SetHeightOverride(diameter);
		m_wMarker.SetVisible(m_iMarker >= 0);
		if (m_iMarker >= 0)
		{
			float score = Math.Clamp(m_Standings.GetPosition(m_iMarker), 0, 1);
			float anchor = (diameter * 0.5 + score * (rowWidth - diameter)) / rowWidth;
			FrameSlot.SetAnchor(m_wMarker, anchor, 0.5);
		}
		bool scored = m_iReference >= 0 && m_Standings.GetPosition(m_iReference) > 0;
		m_wFill.SetVisible(scored);
		m_wRow.Update();
		m_RailShape.DrawCapsule(Color.FromRGBA(255, 255, 255, 89).PackToInt());
		if (scored)
		{
			Color color = Color.FromInt(m_Standings.GetPackedColor(m_iReference));
			color.SetA(m_wFill.GetOpacity());
			m_FillShape.DrawCapsule(color.PackToInt());
		}
		if (m_iMarker >= 0)
			m_MarkerShape.DrawCapsule(m_Standings.GetPackedColor(m_iMarker));
	}

	override void Clear()
	{
		if (m_RailShape) m_RailShape.Clear();
		if (m_FillShape) m_FillShape.Clear();
		if (m_MarkerShape) m_MarkerShape.Clear();
		m_RailShape = null;
		m_FillShape = null;
		m_MarkerShape = null;
		m_wRow = null;
		m_wRail = null;
		m_wFill = null;
		m_wMarker = null;
		m_wPlace = null;
	}
}
