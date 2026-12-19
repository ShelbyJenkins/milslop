// Reusable six-slot team scoreboard for the existing match-card layout.
// One rendered scoreboard row. This is the read model the HUD consumes: it is
// built on whichever machine renders, carries only replicated values, and is
// ordered exactly as the rows should appear.
//
// Rows follow the supported teams participating in the current round. The
// presenter accepts up to six rows in the replicated match order. Color is packed
// because Color is managed; call GetColor at use.
class MS_ScoreboardRow
{
	string m_sTeamKey;
	string m_sDisplayName;
	int m_iScore;
	int m_iPackedColor;

	Color GetColor()
	{
		return Color.FromInt(m_iPackedColor);
	}
}

class MS_TeamScoreHUD : MS_MatchHUDContent
{
	protected static const int MS_SCORE_HUD_MAX_TEAM_SLOTS = 6;
	protected static const float MS_SCORE_HUD_TEAM_CELL_MIN_WIDTH = 80;
	protected static const float MS_SCORE_HUD_HORIZONTAL_CHROME = 2;
	protected static const float MS_SCORE_HUD_BORDER_GROWTH = 4;
	// The leader outline's stroke in pixels at a UI scale of 1.
	protected static const float MS_SCORE_HUD_OUTLINE_STROKE = 2;
	protected ref MS_TeamScoreHUDSource m_Source;
	protected Widget m_wHUDRoot;
	protected SizeLayoutWidget m_wLeaderBorderSize;
	protected Widget m_wLeaderBorderUnderlay;
	protected Widget m_wLeaderBorder;
	protected Widget m_wScoreRow;
	protected ref array<Widget> m_aScoreCells = {};
	protected ref array<Widget> m_aScoreBackgrounds = {};
	protected ref array<TextWidget> m_aScoreTexts = {};
	protected ref array<ref MS_ScoreboardRow> m_Rows = {};
	protected int m_iLastHUDOverflowSequence = -1;

	void MS_TeamScoreHUD(MS_TeamScoreHUDSource source) { m_Source = source; }

	override bool Bind(Widget root)
	{
		m_wHUDRoot = root;
		m_wLeaderBorderSize = SizeLayoutWidget.Cast(root.FindAnyWidget("LeaderBorderSize"));
		m_wLeaderBorderUnderlay = root.FindAnyWidget("LeaderBorderUnderlay");
		m_wLeaderBorder = root.FindAnyWidget("LeaderBorder");
		m_wScoreRow = root.FindAnyWidget("ScoreRow");
		return ResolveScoreSlots() && m_wLeaderBorderSize && m_wLeaderBorderUnderlay
			&& m_wLeaderBorder && m_wScoreRow;
	}

	override bool IsReady() { return m_Source.HasRequiredTeamDisplayMetadata(); }
	override int GetMetadataRevision() { return m_Source.GetTeamDisplayMetadataRevision(); }

	protected void CollectScoreSlotWidgetNames(
		notnull array<string> outCellNames,
		notnull array<string> outBackgroundNames,
		notnull array<string> outTextNames)
	{
		outCellNames.Clear();
		outBackgroundNames.Clear();
		outTextNames.Clear();
		for (int slot = 0; slot < MS_SCORE_HUD_MAX_TEAM_SLOTS; slot++)
		{
			outCellNames.Insert(string.Format("TeamScoreCell%1", slot));
			outBackgroundNames.Insert(string.Format(
				"TeamScoreBackground%1",
				slot
			));
			outTextNames.Insert(string.Format("TeamScore%1", slot));
		}
	}

	protected bool ResolveScoreSlots()
	{
		m_aScoreCells.Clear();
		m_aScoreBackgrounds.Clear();
		m_aScoreTexts.Clear();
		if (!m_wHUDRoot)
			return false;

		array<string> cellNames = {};
		array<string> backgroundNames = {};
		array<string> textNames = {};
		CollectScoreSlotWidgetNames(cellNames, backgroundNames, textNames);
		if (cellNames.Count() != backgroundNames.Count()
			|| cellNames.Count() != textNames.Count()
			|| cellNames.Count() != MS_SCORE_HUD_MAX_TEAM_SLOTS)
		{
			return false;
		}

		for (int index = 0; index < cellNames.Count(); index++)
		{
			Widget cell = m_wHUDRoot.FindAnyWidget(cellNames[index]);
			Widget background = m_wHUDRoot.FindAnyWidget(
				backgroundNames[index]
			);
			TextWidget text = TextWidget.Cast(
				m_wHUDRoot.FindAnyWidget(textNames[index])
			);
			if (!cell || !background || !text)
			{
				m_aScoreCells.Clear();
				m_aScoreBackgrounds.Clear();
				m_aScoreTexts.Clear();
				return false;
			}

			m_aScoreCells.Insert(cell);
			m_aScoreBackgrounds.Insert(background);
			m_aScoreTexts.Insert(text);
		}

		return true;
	}

	override void Refresh(int sequence)
	{
		array<ref MS_ScoreboardRow> rows = m_Rows;
		m_Source.BuildScoreboardRows(rows);
		int renderedRowCount = GetRenderedRowCount(rows);
		if (rows.Count() > renderedRowCount
			&& m_iLastHUDOverflowSequence != sequence)
		{
			m_iLastHUDOverflowSequence = sequence;
			PrintFormat(
				"MS_UI event=hud_team_overflow sequence=%1 rows=%2 capacity=%3",
				sequence,
				rows.Count(),
				m_aScoreCells.Count(),
				level: LogLevel.ERROR
			);
		}
		for (int slot = 0; slot < m_aScoreTexts.Count(); slot++)
		{
			if (slot >= renderedRowCount)
			{
				m_aScoreTexts[slot].SetText("");
				continue;
			}

			MS_ScoreboardRow row = rows[slot];
			m_aScoreTexts[slot].SetText(
				m_Source.FormatDisplayScore(row.m_iScore, row.m_sDisplayName)
			);
			m_aScoreBackgrounds[slot].SetColor(row.GetColor());
		}
		Color leaderColor = GetLeaderColor(rows, renderedRowCount);
		m_wLeaderBorderUnderlay.SetColor(leaderColor);
		m_wLeaderBorder.SetColor(leaderColor);
	}

	override float GetWidth()
	{
		int renderedRowCount = GetRenderedRowCount(m_Rows);
		int teamCount = renderedRowCount;
		// Preparing may arrive before the display snapshot on a late join. Keep
		// the replicated round count as a bounded sizing fallback only.
		if (teamCount <= 0)
		{
			teamCount = m_Source.GetRoundTeamCount();
			if (teamCount > m_aScoreCells.Count())
				teamCount = m_aScoreCells.Count();
		}
		return teamCount * MS_SCORE_HUD_TEAM_CELL_MIN_WIDTH + MS_SCORE_HUD_HORIZONTAL_CHROME;
	}

	override bool CoversTimerBackdropOverflow() { return GetRenderedRowCount(m_Rows) > 0; }

	override void SetGeometry(float width, float height, bool preparing)
	{
		int renderedRowCount = GetRenderedRowCount(m_Rows);
		m_wLeaderBorderSize.EnableWidthOverride(true);
		m_wLeaderBorderSize.SetWidthOverride(
			width + MS_SCORE_HUD_BORDER_GROWTH
		);
		m_wLeaderBorderSize.EnableHeightOverride(true);
		m_wLeaderBorderSize.SetHeightOverride(
			height + MS_SCORE_HUD_BORDER_GROWTH
		);
		// A teamless ruleset produces no rows; collapse the score row rather
		// than leaving an empty band above the clock.
		bool hasRows = renderedRowCount > 0;
		m_wScoreRow.SetVisible(!preparing && hasRows);
		m_wLeaderBorderUnderlay.SetVisible(!preparing && hasRows);
		m_wLeaderBorder.SetVisible(!preparing && hasRows);
		// A slot is shown only when a row occupies it, so surplus slots stay
		// hidden and a teamless round hides the whole set.
		float edgeInset = GetOuterEdgeInset();
		for (int slot = 0; slot < m_aScoreCells.Count(); slot++)
		{
			bool occupied = slot < renderedRowCount;
			m_aScoreCells[slot].SetVisible(!preparing && occupied);
			if (!occupied)
				continue;

			float leftInset = 0;
			float rightInset = 0;
			if (slot == 0)
				leftInset = edgeInset;
			if (slot == renderedRowCount - 1)
				rightInset = edgeInset;
			AlignableSlot.SetPadding(
				m_aScoreBackgrounds[slot],
				leftInset,
				0,
				rightInset,
				edgeInset
			);
		}
		m_wLeaderBorderSize.Update();
	}

	// The outline scales its stroke by the UI scale rounded half to even, not
	// by design units. Outer card edges meet the stroke's inner edge to the
	// pixel so their square corners stay under the outline's arcs.
	static float GetOuterEdgeInset()
	{
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		float pixelsPerUnit = workspace.DPIScale(1);
		float sliceScale = Math.Round(pixelsPerUnit);
		// Math.Round takes halves away from zero.
		if (sliceScale - pixelsPerUnit == 0.5 && Math.Mod(sliceScale, 2) == 1)
			sliceScale -= 1;
		sliceScale = Math.Max(sliceScale, 1);
		// MatchCardContent's padding is the first unit of the inset.
		return workspace.DPIUnscale(MS_SCORE_HUD_OUTLINE_STROKE * sliceScale)
			- MS_SCORE_HUD_HORIZONTAL_CHROME / 2;
	}

	protected int GetRenderedRowCount(notnull array<ref MS_ScoreboardRow> rows)
	{
		if (rows.Count() > m_aScoreCells.Count())
			return m_aScoreCells.Count();

		return rows.Count();
	}

	protected Color GetLeaderColor(
		notnull array<ref MS_ScoreboardRow> rows,
		int renderedRowCount)
	{
		int leadingSlot = -1;
		int leadingScore;
		int leadingCount;
		for (int slot = 0; slot < renderedRowCount; slot++)
		{
			int score = rows[slot].m_iScore;
			if (leadingSlot == -1 || score > leadingScore)
			{
				leadingSlot = slot;
				leadingScore = score;
				leadingCount = 1;
			}
			else if (score == leadingScore)
				leadingCount++;
		}

		if (leadingSlot == -1 || leadingCount != 1)
			return Color.FromRGBA(255, 255, 255, 255);

		return rows[leadingSlot].GetColor();
	}

	override void Clear()
	{
		m_wHUDRoot = null;
		m_wLeaderBorderSize = null;
		m_wLeaderBorderUnderlay = null;
		m_wLeaderBorder = null;
		m_wScoreRow = null;
		m_aScoreCells.Clear();
		m_aScoreBackgrounds.Clear();
		m_aScoreTexts.Clear();
		m_Rows.Clear();
		m_iLastHUDOverflowSequence = -1;
	}
}
