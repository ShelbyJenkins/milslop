// Graphical fixture for the production Aggressive Loitering score-card layout.
// It deliberately bypasses match scoring: this component owns only synthetic
// presentation rows so two-through-six-team fit can be reviewed in one loop.

[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Cycles the Aggressive Loitering score HUD through two to six teams and the one-to-five-digit boundaries")]
class MS_ScoreHUDFitValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_ScoreHUDFitValidationComponent : SCR_BaseGameModeComponent
{
	protected static const int CREATE_RETRY_MS = 250;
	protected static const int MAX_CREATE_ATTEMPTS = 80;
	protected static const int STAGE_INTERVAL_MS = 1000;
	protected static const int FINAL_STAGE_HOLD_STEPS = 4;
	protected static const int MIN_TEAM_COUNT = 2;
	protected static const int MAX_TEAM_COUNT = 6;
	protected static const int SCORE_SLOT_COUNT = 6;
	protected static const int HUD_Z_ORDER = 700;
	protected static const int STATUS_FONT_SIZE = 24;
	protected static const float TIMER_MIN_WIDTH = 176;
	protected static const float TEAM_CELL_WIDTH = 80;
	protected static const float HORIZONTAL_CHROME = 2;
	protected static const float BORDER_GROWTH = 4;
	protected static const float CARD_HEIGHT = 51;
	protected static const float TIMER_BACKDROP_HEIGHT = 31;

	[Attribute("{A17C9F0B2D4E6F81}UI/layouts/MS_MatchHUD.layout", UIWidgets.ResourceNamePicker, "Production Aggressive Loitering score HUD layout under test.", "layout", category: "Score HUD Fit Validation")]
	protected ResourceName m_rScoreHUDLayout;

	protected IEntity m_Owner;
	protected bool m_bStopped;
	protected bool m_bCreateScheduled;
	protected int m_iCreateAttempts;
	protected int m_iTeamCount = MIN_TEAM_COUNT;
	protected int m_iStageIndex;
	protected int m_iFinalStageHoldSteps;
	protected int m_iCompletedCycles;

	protected Widget m_wHUDRoot;
	protected SizeLayoutWidget m_wMatchCardSize;
	protected SizeLayoutWidget m_wLeaderBorderSize;
	protected Widget m_wLeaderBorderUnderlay;
	protected Widget m_wLeaderBorder;
	protected Widget m_wScoreRow;
	protected SizeLayoutWidget m_wTimerBackdropSize;
	protected Widget m_wWarmupTimer;
	protected TextWidget m_wMatchTime;
	protected TextWidget m_wStatusText;
	protected ref array<Widget> m_aScoreCells = {};
	protected ref array<Widget> m_aScoreBackgrounds = {};
	protected ref array<TextWidget> m_aScoreTexts = {};
	protected ref array<int> m_aPackedColors = {};
	protected ref array<int> m_aScoreStages = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		ScheduleHUDCreate();
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		ScheduleHUDCreate();
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		Cleanup();
		super.OnGameModeEnd(data);
	}

	override void OnDelete(IEntity owner)
	{
		Cleanup();
		super.OnDelete(owner);
	}

	protected void ScheduleHUDCreate()
	{
		if (m_bStopped || m_bCreateScheduled || m_wHUDRoot || !GetGame()
			|| System.IsConsoleApp())
		{
			return;
		}

		m_bCreateScheduled = true;
		GetGame().GetCallqueue().CallLater(
			TryCreateHUD,
			CREATE_RETRY_MS,
			false
		);
	}

	protected void TryCreateHUD()
	{
		m_bCreateScheduled = false;
		if (m_bStopped || m_wHUDRoot || !m_Owner || m_Owner.IsDeleted()
			|| !GetGame())
		{
			return;
		}

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
		{
			RetryHUDCreate();
			return;
		}
		if (m_rScoreHUDLayout.IsEmpty())
		{
			Fail("layout_resource_empty");
			return;
		}

		m_wHUDRoot = workspace.CreateWidgets(m_rScoreHUDLayout);
		if (!m_wHUDRoot)
		{
			RetryHUDCreate();
			return;
		}
		m_wHUDRoot.SetOpacity(0);

		if (!ResolveRequiredWidgets())
		{
			Fail("missing_required_widget");
			return;
		}

		InitializeFixtureData();
		m_wHUDRoot.SetZOrder(HUD_Z_ORDER);
		m_wWarmupTimer.SetVisible(false);
		m_wTimerBackdropSize.SetVisible(true);
		m_wScoreRow.SetVisible(true);
		m_wLeaderBorderUnderlay.SetVisible(true);
		m_wLeaderBorder.SetVisible(true);
		m_wMatchTime.SetVisible(true);
		m_wStatusText.SetVisible(true);
		m_wStatusText.SetExactFontSize(STATUS_FONT_SIZE);
		ApplyVariant();
		GetGame().GetCallqueue().CallLater(
			AdvanceStage,
			STAGE_INTERVAL_MS,
			true
		);
	}

	protected void RetryHUDCreate()
	{
		m_iCreateAttempts++;
		if (m_iCreateAttempts >= MAX_CREATE_ATTEMPTS)
		{
			Fail("layout_creation_timeout");
			return;
		}

		ScheduleHUDCreate();
	}

	protected bool ResolveRequiredWidgets()
	{
		m_wMatchCardSize = SizeLayoutWidget.Cast(
			m_wHUDRoot.FindAnyWidget("MatchCardSize")
		);
		m_wLeaderBorderSize = SizeLayoutWidget.Cast(
			m_wHUDRoot.FindAnyWidget("LeaderBorderSize")
		);
		m_wLeaderBorderUnderlay = m_wHUDRoot.FindAnyWidget(
			"LeaderBorderUnderlay"
		);
		m_wLeaderBorder = m_wHUDRoot.FindAnyWidget("LeaderBorder");
		m_wScoreRow = m_wHUDRoot.FindAnyWidget("ScoreRow");
		m_wTimerBackdropSize = SizeLayoutWidget.Cast(
			m_wHUDRoot.FindAnyWidget("TimerBackdropSize")
		);
		m_wWarmupTimer = m_wHUDRoot.FindAnyWidget("WarmupTimer");
		m_wMatchTime = TextWidget.Cast(
			m_wHUDRoot.FindAnyWidget("MatchTime")
		);
		Widget messageRoot = GetGame().GetWorkspace().CreateWidgets(
			"{3B35DA1F99B1482E}UI/layouts/MS_ScreenText.layout", m_wHUDRoot);
		if (messageRoot)
		{
			FrameSlot.SetAnchorMin(messageRoot, 0, 0);
			FrameSlot.SetAnchorMax(messageRoot, 1, 1);
			FrameSlot.SetOffsets(messageRoot, 0, 0, 0, 0);
			m_wStatusText = TextWidget.Cast(messageRoot.FindAnyWidget("MessageText"));
		}
		if (!m_wMatchCardSize || !m_wLeaderBorderSize
			|| !m_wLeaderBorderUnderlay || !m_wLeaderBorder || !m_wScoreRow
			|| !m_wTimerBackdropSize || !m_wWarmupTimer || !m_wMatchTime
			|| !m_wStatusText)
		{
			return false;
		}

		m_aScoreCells.Clear();
		m_aScoreBackgrounds.Clear();
		m_aScoreTexts.Clear();
		for (int slot = 0; slot < SCORE_SLOT_COUNT; slot++)
		{
			Widget cell = m_wHUDRoot.FindAnyWidget(string.Format(
				"TeamScoreCell%1",
				slot
			));
			Widget background = m_wHUDRoot.FindAnyWidget(string.Format(
				"TeamScoreBackground%1",
				slot
			));
			TextWidget text = TextWidget.Cast(
				m_wHUDRoot.FindAnyWidget(string.Format("TeamScore%1", slot))
			);
			if (!cell || !background || !text)
				return false;

			m_aScoreCells.Insert(cell);
			m_aScoreBackgrounds.Insert(background);
			m_aScoreTexts.Insert(text);
		}

		return m_aScoreCells.Count() == SCORE_SLOT_COUNT;
	}

	protected void InitializeFixtureData()
	{
		m_aPackedColors.Clear();
		m_aPackedColors.Insert(Color.FromRGBA(28, 64, 107, 255).PackToInt());
		m_aPackedColors.Insert(Color.FromRGBA(158, 26, 20, 255).PackToInt());
		m_aPackedColors.Insert(Color.FromRGBA(38, 92, 43, 255).PackToInt());
		m_aPackedColors.Insert(Color.FromRGBA(92, 45, 115, 255).PackToInt());
		m_aPackedColors.Insert(Color.FromRGBA(128, 78, 15, 255).PackToInt());
		m_aPackedColors.Insert(Color.FromRGBA(12, 94, 101, 255).PackToInt());

		// Each step holds a digit boundary long enough to review. From step two
		// onward, one rotating leader receives one additional point, so adjacent
		// digit widths and every leader-outline color are exercised together.
		m_aScoreStages.Clear();
		m_aScoreStages.Insert(0);
		m_aScoreStages.Insert(9);
		m_aScoreStages.Insert(99);
		m_aScoreStages.Insert(999);
		m_aScoreStages.Insert(9999);
		m_aScoreStages.Insert(10000);
		m_aScoreStages.Insert(55555);
		m_aScoreStages.Insert(99998);
	}

	protected void ApplyVariant()
	{
		float width = Math.Max(
			TIMER_MIN_WIDTH,
			m_iTeamCount * TEAM_CELL_WIDTH + HORIZONTAL_CHROME
		);
		m_wMatchCardSize.EnableWidthOverride(true);
		m_wMatchCardSize.SetWidthOverride(width);
		m_wMatchCardSize.EnableHeightOverride(true);
		m_wMatchCardSize.SetHeightOverride(CARD_HEIGHT);
		m_wLeaderBorderSize.EnableWidthOverride(true);
		m_wLeaderBorderSize.SetWidthOverride(width + BORDER_GROWTH);
		m_wLeaderBorderSize.EnableHeightOverride(true);
		m_wLeaderBorderSize.SetHeightOverride(CARD_HEIGHT + BORDER_GROWTH);
		m_wTimerBackdropSize.EnableHeightOverride(true);
		m_wTimerBackdropSize.SetHeightOverride(TIMER_BACKDROP_HEIGHT);

		float edgeInset = MS_TeamScoreHUD.GetOuterEdgeInset();
		for (int slot = 0; slot < SCORE_SLOT_COUNT; slot++)
		{
			bool occupied = slot < m_iTeamCount;
			m_aScoreCells[slot].SetVisible(occupied);
			if (!occupied)
			{
				m_aScoreTexts[slot].SetText("");
				continue;
			}

			m_aScoreBackgrounds[slot].SetColor(
				Color.FromInt(m_aPackedColors[slot])
			);
			float leftInset = 0;
			float rightInset = 0;
			if (slot == 0)
				leftInset = edgeInset;
			if (slot == m_iTeamCount - 1)
				rightInset = edgeInset;
			AlignableSlot.SetPadding(
				m_aScoreBackgrounds[slot],
				leftInset,
				0,
				rightInset,
				edgeInset
			);
		}

		m_wMatchCardSize.Update();
		m_wLeaderBorderSize.Update();
		m_wTimerBackdropSize.Update();
		m_wMatchTime.SetText(string.Format("%1 TEAMS", m_iTeamCount));
		ApplyScoreStage();
		m_wHUDRoot.SetOpacity(1);
	}

	protected void ApplyScoreStage()
	{
		int baseScore = m_aScoreStages[m_iStageIndex];
		int leaderSlot = -1;
		if (m_iStageIndex > 0)
			leaderSlot = (m_iStageIndex - 1) % m_iTeamCount;

		int leaderScore = baseScore;
		if (leaderSlot >= 0 && leaderScore < 99999)
			leaderScore++;
		for (int slot = 0; slot < m_iTeamCount; slot++)
		{
			int score = baseScore;
			if (slot == leaderSlot)
				score = leaderScore;
			m_aScoreTexts[slot].SetText(score.ToString());
		}

		Color leaderColor = Color.FromRGBA(255, 255, 255, 255);
		if (leaderSlot >= 0)
			leaderColor = Color.FromInt(m_aPackedColors[leaderSlot]);
		m_wLeaderBorderUnderlay.SetColor(leaderColor);
		m_wLeaderBorder.SetColor(leaderColor);

		string scoreRange = baseScore.ToString();
		if (leaderSlot >= 0)
		{
			scoreRange = string.Format(
				"%1 / %2 | LEADER %3",
				baseScore,
				leaderScore,
				leaderSlot + 1
			);
		}
		else
			scoreRange = "0 | WHITE TIE";
		m_wStatusText.SetText(string.Format(
			"%1-TEAM CARD | STEP %2/%3 | %4",
			m_iTeamCount,
			m_iStageIndex + 1,
			m_aScoreStages.Count(),
			scoreRange
		));
	}

	protected void AdvanceStage()
	{
		if (m_bStopped || !m_wHUDRoot)
			return;

		if (m_iStageIndex < m_aScoreStages.Count() - 1)
		{
			m_iStageIndex++;
			m_iFinalStageHoldSteps = 0;
			ApplyScoreStage();
			return;
		}

		m_iFinalStageHoldSteps++;
		if (m_iFinalStageHoldSteps < FINAL_STAGE_HOLD_STEPS)
			return;

		m_iTeamCount++;
		if (m_iTeamCount > MAX_TEAM_COUNT)
		{
			m_iTeamCount = MIN_TEAM_COUNT;
			m_iCompletedCycles++;
			PrintFormat(
				"MS_SCORE_HUD_FIT_VALIDATION event=cycle_complete cycle=%1 result=ready_for_visual_review",
				m_iCompletedCycles
			);
		}
		m_iStageIndex = 0;
		m_iFinalStageHoldSteps = 0;
		ApplyVariant();
	}

	protected void Fail(string reason)
	{
		PrintFormat(
			"MS_SCORE_HUD_FIT_VALIDATION result=fail reason=%1 attempts=%2",
			reason,
			m_iCreateAttempts,
			level: LogLevel.ERROR
		);
		Cleanup();
	}

	protected void Cleanup()
	{
		if (m_bStopped)
			return;

		m_bStopped = true;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TryCreateHUD);
			GetGame().GetCallqueue().Remove(AdvanceStage);
		}
		m_bCreateScheduled = false;

		if (m_wHUDRoot)
		{
			m_wHUDRoot.SetOpacity(0);
			m_wHUDRoot.RemoveFromHierarchy();
		}
		m_wHUDRoot = null;
		m_wMatchCardSize = null;
		m_wLeaderBorderSize = null;
		m_wLeaderBorderUnderlay = null;
		m_wLeaderBorder = null;
		m_wScoreRow = null;
		m_wTimerBackdropSize = null;
		m_wWarmupTimer = null;
		m_wMatchTime = null;
		m_wStatusText = null;
		m_aScoreCells.Clear();
		m_aScoreBackgrounds.Clear();
		m_aScoreTexts.Clear();
		m_aPackedColors.Clear();
		m_aScoreStages.Clear();
		m_Owner = null;
	}
}
