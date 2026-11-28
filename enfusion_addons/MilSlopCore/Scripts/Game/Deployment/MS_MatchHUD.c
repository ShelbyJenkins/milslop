// Shared match presentation owns widgets and their callbacks. Its source
// supplies replicated state; gameplay and warm-up keep their own lifetimes.
class MS_MatchHUD
{
	protected static const int MS_HUD_RETRY_MS = 250;
	protected static const int MS_HUD_MAX_ATTEMPTS = 80;
	protected static const int MS_HUD_CLOCK_TICK_MS = 50;
	protected static const int MS_HUD_Z_ORDER = 700;
	protected static const int MS_HUD_RESULTS_Z_ORDER = MS_TransitionLoadingAnim.Z_ORDER + 3;
	protected static const float MS_HUD_TIMER_MIN_WIDTH = 176;
	protected static const float MS_HUD_WARMUP_HEIGHT = 27;
	protected static const float MS_HUD_FULL_HEIGHT = 51;
	protected static const float MS_HUD_TIMER_HEIGHT = 25;
	protected static const float MS_HUD_TIMER_LIVE_OVERFLOW = 6;
	// MatchCardContent's padding above and below.
	protected static const float MS_HUD_CARD_VERTICAL_CHROME = 2;

	protected ref MS_MatchHUDSource m_Source;
	protected MS_TransitionSplashComponent m_Splash;
	protected ref MS_MatchHUDContent m_Content;
	protected ResourceName m_rLayout;
	protected bool m_bRunning;
	protected bool m_bSnapshotVisible;
	protected int m_iContentMetadataRevision = -1;
	protected bool m_bHUDClockScheduled;
	protected int m_iHUDStartAttempts;
	protected int m_iLastDisplayedCentisecond = -1;
	protected int m_iLastHUDGeometrySequence = -1;
	protected int m_iLastHUDGeometryPhase = -1;
	protected float m_fLastHUDGeometryScale = -1;

	protected Widget m_wHUDRoot;
	protected SizeLayoutWidget m_wMatchCardSize;
	protected SizeLayoutWidget m_wTimerBackdropSize;
	protected Widget m_wWarmupTimer;
	protected TextWidget m_wMatchTime;
	protected TextWidget m_wWarmupMatchTime;
	protected ref MS_ScreenText m_ResultMessage = new MS_ScreenText(MS_HUD_RESULTS_Z_ORDER + 1);
	protected float m_fResultTextPopStartedAtSeconds = -1;
	protected int m_iResultTextSequence = -1;
	protected float m_fResultOpacity = 1;

	void MS_MatchHUD(MS_MatchHUDSource source, ResourceName layout, MS_MatchHUDContent content = null)
	{
		m_Source = source;
		m_Content = content;
		m_rLayout = layout;
	}

	void Start()
	{
		if (m_bRunning || !m_Source || System.IsConsoleApp())
			return;
		m_bRunning = true;
		if (GetGame() && GetGame().GetGameMode())
			m_Splash = MS_TransitionSplashComponent.Cast(GetGame().GetGameMode().FindComponent(MS_TransitionSplashComponent));
		TryStartLocalHUD();
	}

	void Stop(bool holdResults = false)
	{
		m_bRunning = false;
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryStartLocalHUD);
		if (holdResults && m_bSnapshotVisible && m_iLastHUDGeometryPhase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE
			&& m_Splash && m_Splash.HoldResults(this, m_iLastHUDGeometrySequence))
		{
			GetGame().GetCallqueue().Remove(UpdateHUDClock);
			m_bHUDClockScheduled = false;
			m_ResultMessage.FinishEntrance();
		}
		else
			RemoveHUD();
		m_Source = null;
		m_Splash = null;
	}

	void DismissResults()
	{
		m_fResultOpacity = 1;
		if (!m_bRunning)
			RemoveHUD();
		else if (m_bSnapshotVisible)
		{
			m_ResultMessage.Hide();
			m_wHUDRoot.SetOpacity(0);
			m_bSnapshotVisible = false;
		}
	}

	int GetResultSequence() { return m_iLastHUDGeometrySequence; }

	void SetResultOpacity(float opacity)
	{
		m_fResultOpacity = opacity;
		if (m_bSnapshotVisible) m_wHUDRoot.SetOpacity(opacity);
		m_ResultMessage.SetLayoutOpacity(opacity);
	}

	// Mode-specific HUD pieces sit beside the card as children of its parent.
	SizeLayoutWidget GetCard() { return m_wMatchCardSize; }

	void OnSnapshotChanged()
	{
		if (!m_bRunning || !m_Source)
			return;
		m_iLastDisplayedCentisecond = -1;
		if (!m_wHUDRoot)
			TryStartLocalHUD();
		else
			RefreshHUD();
	}

	protected void TryStartLocalHUD()
	{
		if (!m_bRunning || !m_Source || !GetGame() || System.IsConsoleApp())
			return;

		// A presentation source can remain inactive for an entire match.
		// Resume on its next snapshot instead of retrying absent content metadata.
		GetGame().GetCallqueue().Remove(TryStartLocalHUD);
		if (!m_Source.IsInitialized())
		{
			m_iHUDStartAttempts = 0;
			return;
		}

		if (m_Content && !m_Content.IsReady())
		{
			ScheduleHUDStartRetry("content_metadata_unavailable");
			return;
		}

		// A listen server or joining client can receive OnGameModeStart before its
		// local controller. Keep trying at a slower rate after the normal startup
		// window; headless servers returned above without scheduling UI work.
		if (!GetGame().GetPlayerController())
		{
			ScheduleHUDStartRetry("player_controller_unavailable");
			return;
		}

		if (!GetGame().GetWorkspace())
		{
			ScheduleHUDStartRetry("workspace_unavailable");
			return;
		}

		EnsureHUD();
		if (!m_wHUDRoot)
		{
			// A missing layout gets a bounded retry window; invalid authoring
			// must not recreate widgets indefinitely. An empty layout disables HUD.
			if (!m_rLayout.IsEmpty()
				&& m_iHUDStartAttempts < MS_HUD_MAX_ATTEMPTS)
				ScheduleHUDStartRetry("layout_unavailable");
			return;
		}
		RefreshHUD();
		ScheduleHUDClock();
	}

	protected void ScheduleHUDStartRetry(string reason)
	{
		m_iHUDStartAttempts++;
		if (m_iHUDStartAttempts == MS_HUD_MAX_ATTEMPTS)
		{
			PrintFormat(
				"MS_UI event=hud_waiting reason=%1 attempts=%2",
				reason,
				m_iHUDStartAttempts,
				level: LogLevel.WARNING
			);
		}

		GetGame().GetCallqueue().Remove(TryStartLocalHUD);
		int retryDelay = MS_HUD_RETRY_MS;
		if (m_iHUDStartAttempts >= MS_HUD_MAX_ATTEMPTS)
			retryDelay = 1000;
		GetGame().GetCallqueue().CallLater(
			TryStartLocalHUD,
			retryDelay,
			false
		);
	}

	protected void EnsureHUD()
	{
		if (m_wHUDRoot || m_rLayout == "" || !GetGame())
			return;

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
			return;

		m_wHUDRoot = workspace.CreateWidgets(m_rLayout);
		if (!m_wHUDRoot)
		{
			PrintFormat(
				"MS_UI event=hud_failed layout=%1",
				m_rLayout,
				level: LogLevel.ERROR
			);
			return;
		}

		m_wMatchCardSize = SizeLayoutWidget.Cast(
			m_wHUDRoot.FindAnyWidget("MatchCardSize")
		);
		m_wTimerBackdropSize = SizeLayoutWidget.Cast(
			m_wHUDRoot.FindAnyWidget("TimerBackdropSize")
		);
		m_wWarmupTimer = m_wHUDRoot.FindAnyWidget("WarmupTimer");
		m_wMatchTime = TextWidget.Cast(m_wHUDRoot.FindAnyWidget("MatchTime"));
		m_wWarmupMatchTime = TextWidget.Cast(
			m_wHUDRoot.FindAnyWidget("WarmupMatchTime")
		);
		if ((m_Content && !m_Content.Bind(m_wHUDRoot))
			|| !m_wMatchCardSize
			|| !m_wTimerBackdropSize
			|| !m_wWarmupTimer
			|| !m_wMatchTime
			|| !m_wWarmupMatchTime)
		{
			Print("MS_UI event=hud_failed reason=missing_required_widget", LogLevel.ERROR);
			RemoveHUD();
			return;
		}

		m_wHUDRoot.SetZOrder(MS_HUD_Z_ORDER);
		m_wHUDRoot.SetOpacity(0);
	}

	protected int GetContentMetadataRevision()
	{
		if (m_Content) return m_Content.GetMetadataRevision();
		return 0;
	}

	protected void ScheduleHUDClock()
	{
		if (m_bHUDClockScheduled || !m_wHUDRoot || !GetGame())
			return;

		m_bHUDClockScheduled = true;
		GetGame().GetCallqueue().CallLater(
			UpdateHUDClock,
			MS_HUD_CLOCK_TICK_MS,
			true
		);
	}

	protected void UpdateHUDClock()
	{
		if (!m_bRunning || !m_wHUDRoot || !m_Source)
			return;
		if (!m_Source.IsInitialized())
		{
			if (m_bSnapshotVisible) RefreshHUD();
			return;
		}

		if (!m_bSnapshotVisible
			|| m_iLastHUDGeometrySequence != m_Source.GetMatchSequence()
			|| m_iLastHUDGeometryPhase != m_Source.GetMatchPhase()
			|| m_fLastHUDGeometryScale != GetGame().GetWorkspace().DPIScale(1)
			|| m_iContentMetadataRevision != GetContentMetadataRevision())
		{
			RefreshHUD();
			return;
		}

		// Visibility and the pop animation remain phase-owned on every tick;
		// caption lookup and text writes are cached by their replicated inputs.
		RefreshResultText();
		RefreshMatchTime();
	}

	protected void RefreshHUD()
	{
		if (!m_wHUDRoot || !m_Source)
			return;
		int phase = m_Source.GetMatchPhase();
		bool ready = m_Source.IsInitialized() && m_Source.GetSynchronizedTimeSeconds() >= 0
			&& (!m_Content || m_Content.IsReady());
		// Deployment and mode snapshots can reach the presenter in either order.
		bool retiring = m_iLastHUDGeometryPhase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE
			&& (!ready || phase == MS_EMatchPhase.MS_MATCH_PHASE_INVALID || phase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING);
		if (retiring && m_Splash && m_Splash.CanHoldResults(m_iLastHUDGeometrySequence)) return;
		if (!ready || retiring || (phase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE
			&& m_Splash && !m_Splash.HoldResults(this, m_Source.GetMatchSequence())))
		{
			DismissResults();
			return;
		}

		if (m_Content) m_Content.Refresh(m_Source.GetMatchSequence());
		if (phase != MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE || m_iLastHUDGeometrySequence != m_Source.GetMatchSequence())
			m_fResultOpacity = 1;
		RefreshHUDGeometryAndPhase();
		RefreshResultText();
		RefreshMatchTime();
		m_iContentMetadataRevision = GetContentMetadataRevision();
		// Canvas shapes use physical pixels, even while standings stay unchanged.
		m_fLastHUDGeometryScale = GetGame().GetWorkspace().DPIScale(1);
		m_bSnapshotVisible = true;
		m_wHUDRoot.SetOpacity(m_fResultOpacity);
	}

	protected void RefreshMatchTime()
	{
		if (!m_wMatchTime || !m_wWarmupMatchTime || !m_Source.IsInitialized())
			return;

		float now = m_Source.GetSynchronizedTimeSeconds();
		if (now < 0)
			return;

		bool negative;
		float seconds = m_Source.GetDisplayedMatchSeconds(now, negative);

		int totalCentiseconds;
		if (negative)
			totalCentiseconds = Math.Floor(seconds * 100.0);
		else
			totalCentiseconds = Math.Ceil(seconds * 100.0);

		if (totalCentiseconds == m_iLastDisplayedCentisecond)
			return;
		m_iLastDisplayedCentisecond = totalCentiseconds;

		int hours = totalCentiseconds / 360000;
		int minutes = (totalCentiseconds / 6000) % 60;
		int wholeSeconds = (totalCentiseconds / 100) % 60;
		int centiseconds = totalCentiseconds % 100;
		string prefix;
		if (negative)
			prefix = "-";

		string clockText = string.Format(
			"%1%2:%3:%4:%5",
			prefix,
			FormatTwoDigits(hours),
			FormatTwoDigits(minutes),
			FormatTwoDigits(wholeSeconds),
			FormatTwoDigits(centiseconds)
		);
		m_wMatchTime.SetText(clockText);
		m_wWarmupMatchTime.SetText(clockText);
	}

	protected void RefreshResultText()
	{
		bool complete = m_Source.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE;
		if (!complete)
		{
			m_ResultMessage.Hide();
			m_fResultTextPopStartedAtSeconds = -1;
			m_iResultTextSequence = -1;
			m_Source.ResetResultCaption();
			return;
		}

		string caption;
		if (!m_Source.TryGetResultCaption(caption))
		{
			m_ResultMessage.Hide();
			return;
		}

		if (m_iResultTextSequence != m_Source.GetMatchSequence())
		{
			m_iResultTextSequence = m_Source.GetMatchSequence();
			m_fResultTextPopStartedAtSeconds = -1;
		}

		// The clock's negative error value shares the sentinel's domain: it
		// must neither latch as a pop start time nor rewind a running pop to
		// progress zero. Without a clock the text still shows, unanimated.
		float now = m_Source.GetSynchronizedTimeSeconds();
		if (now >= 0)
		{
			if (m_fResultTextPopStartedAtSeconds < 0)
				m_fResultTextPopStartedAtSeconds = now;
		}
		float elapsed = -1;
		if (now >= 0 && m_fResultTextPopStartedAtSeconds >= 0) elapsed = now - m_fResultTextPopStartedAtSeconds;
		m_ResultMessage.Show(m_Source.GetResultLayout(), caption, elapsed, false, m_Source.GetResultLabels(), m_Source.GetResultDetail());
		if (m_fResultOpacity < 1) m_ResultMessage.SetLayoutOpacity(m_fResultOpacity);
	}

	protected void RefreshHUDGeometryAndPhase()
	{
		if (!m_wMatchCardSize)
			return;

		float width = MS_HUD_TIMER_MIN_WIDTH;
		if (m_Content) width = Math.Max(width, m_Content.GetWidth());
		int phase = m_Source.GetMatchPhase();
		bool preparing = phase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING;
		int zOrder = MS_HUD_Z_ORDER;
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE) zOrder = MS_HUD_RESULTS_Z_ORDER;
		m_wHUDRoot.SetZOrder(zOrder);
		float height = MS_HUD_FULL_HEIGHT;
		if (preparing)
			height = MS_HUD_WARMUP_HEIGHT;

		m_wMatchCardSize.EnableWidthOverride(true);
		m_wMatchCardSize.SetWidthOverride(width);
		m_wMatchCardSize.EnableHeightOverride(true);
		m_wMatchCardSize.SetHeightOverride(height);
		if (m_Content) m_Content.SetGeometry(width, height, preparing);
		m_wTimerBackdropSize.SetVisible(!preparing);
		m_wWarmupTimer.SetVisible(preparing);
		m_wMatchTime.SetVisible(!preparing);
		m_wTimerBackdropSize.EnableHeightOverride(true);
		float backdropHeight = MS_HUD_TIMER_HEIGHT;
		if (m_Content && m_Content.CoversTimerBackdropOverflow())
			backdropHeight += MS_HUD_TIMER_LIVE_OVERFLOW;
		if (m_Content && m_Content.ExtendsTimerBackdrop())
			backdropHeight = height - MS_HUD_CARD_VERTICAL_CHROME;
		m_wTimerBackdropSize.SetHeightOverride(backdropHeight);
		m_wMatchCardSize.Update();
		m_wTimerBackdropSize.Update();

		m_iLastHUDGeometrySequence = m_Source.GetMatchSequence();
		m_iLastHUDGeometryPhase = m_Source.GetMatchPhase();
	}

	protected string FormatTwoDigits(int value)
	{
		if (value < 10)
			return string.Format("0%1", value);

		return value.ToString();
	}

	protected void RemoveHUD()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(UpdateHUDClock);
		m_bHUDClockScheduled = false;
		m_bSnapshotVisible = false;
		m_iLastDisplayedCentisecond = -1;
		m_iLastHUDGeometrySequence = -1;
		m_iLastHUDGeometryPhase = -1;
		m_fLastHUDGeometryScale = -1;
		if (m_Content) m_Content.Clear();

		if (m_wHUDRoot)
		{
			m_wHUDRoot.SetOpacity(0);
			m_wHUDRoot.RemoveFromHierarchy();
		}

		m_wHUDRoot = null;
		m_wMatchCardSize = null;
		m_wTimerBackdropSize = null;
		m_wWarmupTimer = null;
		m_wMatchTime = null;
		m_wWarmupMatchTime = null;
		m_ResultMessage.Stop();
		m_fResultTextPopStartedAtSeconds = -1;
		m_iResultTextSequence = -1;
		if (m_Source) m_Source.ResetResultCaption();
	}
}
