// Keep Reforger's loading audio, cursor and enter/exit events for Mil Slop handoffs.
class MS_TransitionLoadingAnim : ArmaReforgerLoadingAnim
{
	static const int Z_ORDER = 10000;
	protected int m_iShownAtMs = -1;
	protected ImageWidget m_Image;
	protected ResourceName m_rImage;
	protected bool m_bMatchArt;

	override void Load()
	{
		m_wRoot = m_WorkspaceWidget.CreateWidgets("{65A350979CFE4203}UI/Layouts/MS_TransitionSplash.layout");
		if (!m_wRoot) return;
		m_wRoot.SetZOrder(Z_ORDER);
		m_Image = ImageWidget.Cast(m_wRoot.FindAnyWidget("LoadingScreenImage"));
		if (m_Image) m_Image.SetVisible(false);
	}

	// The native progress updater requires the vanilla loading layout's handler.
	override void Update(float timeSlice, float progress, float minDurationRatio) {}

	void SetBackdrop(bool matchArt, ResourceName image, float minimumSeconds, float opacity = 1)
	{
		if (!m_wRoot || !m_Image) return;
		// A very short warmup can end while the previous results are still displayed.
		if (matchArt && !m_bMatchArt && m_iShownAtMs != -1 && !MinimumElapsed(minimumSeconds)) return;
		if (m_bMatchArt != matchArt) m_iShownAtMs = -1;
		if (m_bMatchArt != matchArt || m_rImage != image) SetImage(matchArt, image);
		if (m_iShownAtMs == -1)
		{
			m_wRoot.SetOpacity(opacity);
			if (opacity == 1) m_iShownAtMs = System.GetTickCount();
		}
	}

	protected void SetImage(bool matchArt, ResourceName image)
	{
		m_bMatchArt = matchArt;
		m_rImage = image;
		// Slot zero is the shared match-entry artwork.
		int slot = 0;
		if (!image.IsEmpty() && m_Image.LoadImageTexture(1, image)) slot = 1;
		if (matchArt || slot == 1)
		{
			int width, height;
			m_Image.GetImageSize(slot, width, height);
			m_Image.SetSize(width, height);
			m_Image.SetImage(slot);
		}
		m_Image.SetVisible(matchArt || slot == 1);
	}

	// Native Hide restores audio and cursor at readiness. The visual alone survives to fade.
	Widget ReleaseBackdrop()
	{
		Widget backdrop = m_wRoot;
		m_wRoot = null;
		return backdrop;
	}

	bool IsShowingMatchArt() { return m_bMatchArt; }
	bool MinimumElapsed(float seconds) { return !m_Image || (m_iShownAtMs != -1 && System.GetTickCount(m_iShownAtMs) * 0.001 >= seconds); }
}

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Loading splash for joining and match handoffs")]
class MS_TransitionSplashComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_TransitionSplashComponent : SCR_BaseGameModeComponent
{
	protected ref MS_TransitionLoadingAnim m_Loading;
	protected MS_DeploymentStateComponent m_DeploymentState;
	protected RV_BoundaryCurtainComponent m_Curtain;
	protected IEntity m_LastBody;
	protected IEntity m_OutgoingBody;
	protected int m_iRevealedAtMs;
	protected Widget m_wRevealingBackdrop;
	protected int m_iRevealSequence;
	protected bool m_bNativeLoading;
	protected int m_iSequence = -1;
	protected int m_iWarmupSequence = -1;
	protected int m_iPhase = MS_EMatchPhase.MS_MATCH_PHASE_INVALID;
	protected int m_iMinimumSequence;
	protected int m_iLastCombatSequence = -1;
	protected int m_iResultsDismissedThrough = -1;
	protected ref MS_MatchHUD m_PostRoundHUD;
	protected bool m_bCombatHandoff;
	protected bool m_bLoading = true;
	protected bool m_bWaitLogged;
	protected float m_fWaitSeconds;
	protected bool m_bFailureShown;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!System.IsConsoleApp())
			SetEventMask(owner, EntityEvent.FRAME);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!System.IsConsoleApp())
			SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!GetGame() || !GetGame().InPlayMode())
			return;
		if (!m_DeploymentState)
			m_DeploymentState = MS_DeploymentStateComponent.Cast(owner.FindComponent(MS_DeploymentStateComponent));
		if (m_DeploymentState && m_DeploymentState.HasHostFailed())
		{
			ShowHostFailure();
			return;
		}
		if (!m_DeploymentState)
		{
			if (m_bLoading) ShowLoading();
			if (m_Loading) m_Loading.SetBackdrop(false, "", 0);
			return;
		}

		int sequence = m_DeploymentState.GetMatchSequence();
		int phase = m_DeploymentState.GetMatchPhase();
		float now = m_DeploymentState.GetSynchronizedTimeSeconds();
		float remaining = m_DeploymentState.GetPhaseEndsAtSeconds() - now;
		float fadeSeconds = m_DeploymentState.GetLoadingScreenFadeSeconds();
		UpdateReveal(fadeSeconds);
		bool expired = now >= 0 && remaining <= 0;
		bool warmup = phase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING;
		bool warmupEnded = warmup && (expired || m_DeploymentState.IsWarmupRetiring());
		if (warmup && now >= 0 && !warmupEnded) m_iWarmupSequence = sequence;
		bool complete = phase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE;
		bool enteringCombat = phase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING || phase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE;
		if (complete || (enteringCombat && !m_bLoading)) m_iLastCombatSequence = sequence;
		if (sequence != m_iSequence)
		{
			if (m_iSequence >= 0)
				BeginLoading();
			m_iMinimumSequence = sequence;
			m_bCombatHandoff = false;
		}
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_INVALID)
		{
			if (m_iPhase != MS_EMatchPhase.MS_MATCH_PHASE_INVALID)
				BeginLoading();
			m_iMinimumSequence = sequence + 1;
			m_bCombatHandoff = false;
		}
		else if (complete && expired)
		{
			if (m_iMinimumSequence <= sequence)
				BeginLoading();
			m_iMinimumSequence = sequence + 1;
			m_bCombatHandoff = false;
		}
		else if (!m_bCombatHandoff && m_iWarmupSequence == sequence && (warmupEnded || enteringCombat))
		{
			BeginLoading();
			m_bCombatHandoff = true;
		}
		if (complete && !expired)
		{
			// Eliminated players may have neither a body nor a surviving spectator target.
			if (m_iPhase != phase || m_iSequence != sequence)
			{
				HideLoading();
				SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.GetInstance();
				if (respawn) respawn.DestroyLoadingPlaceholder();
			}
			m_bCombatHandoff = false;
			m_bLoading = false;
		}
		m_iSequence = sequence;
		m_iPhase = phase;

		PlayerController controller = GetGame().GetPlayerController();
		IEntity body;
		if (controller)
			body = controller.GetControlledEntity();
		if (!m_bLoading)
		{
			if (now >= 0 && (warmup || complete) && remaining > 0 && remaining < fadeSeconds)
			{
				ShowLoading(true);
				SetBackdrop(warmup, sequence, 1 - remaining / fadeSeconds);
			}
			else HideLoading();
			m_LastBody = body;
			return;
		}

		ShowLoading();
		SetBackdrop(m_bCombatHandoff, sequence);
		if (IsShowingMatchArt()) DismissResultsBefore(sequence);
		m_fWaitSeconds += timeSlice;
		string waiting = "match";
		if (sequence >= m_iMinimumSequence && now >= 0 && !warmupEnded)
			waiting = GetWaitingReason(controller, body);
		if (waiting.IsEmpty() && (!m_bNativeLoading || !m_Loading.MinimumElapsed(m_DeploymentState.GetLoadingScreenMinimumSeconds())))
			waiting = "loading_screen";
		if (waiting.IsEmpty())
		{
			m_bLoading = false;
			FinishReveal();
			m_iRevealedAtMs = System.GetTickCount();
			m_iRevealSequence = sequence;
			if (fadeSeconds > 0) m_wRevealingBackdrop = m_Loading.ReleaseBackdrop();
			if (!m_wRevealingBackdrop) DismissResultsBefore(sequence);
			if (phase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING) m_iLastCombatSequence = -1;
			HideLoading();
			m_LastBody = body;
			m_OutgoingBody = null;
		}
		else if (!m_bWaitLogged && m_fWaitSeconds >= 30)
		{
			m_bWaitLogged = true;
			PrintFormat("MS_SPLASH event=waiting sequence=%1 prerequisite=%2 waitedSeconds=%3", sequence, waiting, m_fWaitSeconds, level: LogLevel.DEBUG);
		}
	}

	protected void SetBackdrop(bool matchArt, int sequence, float opacity = 1)
	{
		if (!m_Loading) return;
		ResourceName image;
		if (matchArt) image = m_DeploymentState.GetLoadingScreenImage(sequence);
		else image = m_DeploymentState.GetWarmupReturnImage(m_iLastCombatSequence);
		m_Loading.SetBackdrop(matchArt, image, m_DeploymentState.GetLoadingScreenMinimumSeconds(), opacity);
	}

	protected void UpdateReveal(float fadeSeconds)
	{
		if (!m_wRevealingBackdrop) return;
		float age = System.GetTickCount(m_iRevealedAtMs) * 0.001;
		if (age >= fadeSeconds)
		{
			FinishReveal();
			return;
		}
		float opacity = 1 - age / fadeSeconds;
		m_wRevealingBackdrop.SetOpacity(opacity);
		if (m_PostRoundHUD && m_PostRoundHUD.GetResultSequence() < m_iRevealSequence)
			m_PostRoundHUD.SetResultOpacity(opacity);
	}

	protected void FinishReveal()
	{
		if (!m_wRevealingBackdrop) return;
		m_wRevealingBackdrop.RemoveFromHierarchy();
		m_wRevealingBackdrop = null;
		DismissResultsBefore(m_iRevealSequence);
	}

	bool IsLoading() { return m_bLoading; }
	bool IsShowingMatchArt() { return m_Loading && m_Loading.IsShowingMatchArt(); }

	bool GetMatchRevealAge(int sequence, out float seconds)
	{
		seconds = -1;
		if (sequence != m_iSequence || !m_bCombatHandoff) return false;
		if (!m_bLoading) seconds = System.GetTickCount(m_iRevealedAtMs) * 0.001;
		return true;
	}

	bool CanHoldResults(int sequence)
	{
		return m_DeploymentState && !m_DeploymentState.HasHostFailed() && sequence > m_iResultsDismissedThrough;
	}

	bool HoldResults(MS_MatchHUD hud, int sequence)
	{
		if (!CanHoldResults(sequence)) return false;
		if (m_PostRoundHUD != hud)
		{
			DismissResults();
			m_PostRoundHUD = hud;
		}
		return true;
	}

	protected void DismissResultsBefore(int sequence)
	{
		if (sequence - 1 <= m_iResultsDismissedThrough) return;
		m_iResultsDismissedThrough = sequence - 1;
		if (m_PostRoundHUD && m_PostRoundHUD.GetResultSequence() < sequence) DismissResults();
	}

	protected void DismissResults()
	{
		if (!m_PostRoundHUD) return;
		m_PostRoundHUD.DismissResults();
		m_PostRoundHUD = null;
	}

	protected void ShowHostFailure()
	{
		FinishReveal();
		DismissResults();
		HideLoading();
		m_bLoading = false;
		// Let the engine finish its own initial loading screen before opening a dialog.
		if (m_bFailureShown || ArmaReforgerLoadingAnim.IsOpen()) return;
		MenuManager menus = GetGame().GetMenuManager();
		if (!menus || menus.FindMenuByPreset(ChimeraMenuPreset.ErrorDialog)) return;
		DialogUI dialog = DialogUI.Cast(menus.OpenDialog(ChimeraMenuPreset.ErrorDialog));
		if (!dialog) return;
		dialog.SetTitle("Mil Slop session stopped");
		dialog.SetMessage("This session cannot continue. Please leave and wait for the host to restart it.\n\n" + m_DeploymentState.GetHostFailureReason());
		m_bFailureShown = true;
		PrintFormat("MS_SPLASH event=host_failed reason=%1", m_DeploymentState.GetHostFailureReason());
	}

	protected void BeginLoading()
	{
		m_bLoading = true;
		m_OutgoingBody = m_LastBody;
		m_fWaitSeconds = 0;
		m_bWaitLogged = false;
	}

	protected void ShowLoading(bool preview = false)
	{
		if (m_bNativeLoading || ArmaReforgerLoadingAnim.IsOpen() || !GetGame().GetWorkspace())
			return;
		if (!m_Loading)
		{
			m_Loading = new MS_TransitionLoadingAnim(GetGame().GetWorkspace());
			if (preview) m_Loading.Load();
		}
		if (preview) return;
		m_bNativeLoading = true;
		m_Loading.Show();
		// The respawn placeholder otherwise covers both the backdrop and the intro until possession.
		SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.GetInstance();
		if (respawn) respawn.DestroyLoadingPlaceholder();
	}

	protected void HideLoading()
	{
		if (!m_Loading)
			return;
		if (m_bNativeLoading) m_Loading.Hide();
		m_bNativeLoading = false;
		if (GetGame())
			GetGame().m_OnMissionSetInvoker.Remove(m_Loading.OnMissionSet);
		m_Loading = null;
	}

	protected string GetWaitingReason(PlayerController controller, IEntity body)
	{
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		if ((m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING || m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE)
			&& spectator && spectator.HasLocalView()) return "";
		if (controller && m_DeploymentState.IsWaitingForNextMatch(controller.GetPlayerId()))
			return "next_match";
		bool warmup = m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING;
		bool combat = m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING
			|| m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE
			|| m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE;
		if (!warmup && !combat)
			return "phase";
		if (!body || body.IsDeleted() || body == m_OutgoingBody)
			return "character";
		CameraManager cameras = GetGame().GetCameraManager();
		if (!controller || !cameras)
			return "player_camera";
		CameraBase activeCamera = cameras.CurrentCamera();
		// Native debug/Game Master cameras can intentionally remain active across
		// possession. Requiring the player camera to become current would leave
		// the splash covering a ready match until that manual camera is closed.
		if (!activeCamera || (activeCamera != controller.GetPlayerCamera()
			&& !SCR_ManualCamera.Cast(activeCamera)))
			return "player_camera";
		if (!m_Curtain)
		{
			IEntity features = RV_RuntimeComponent.ResolveFeatureOwner(GetOwner());
			if (features)
				m_Curtain = RV_BoundaryCurtainComponent.Cast(features.FindComponent(RV_BoundaryCurtainComponent));
		}
		if (!m_Curtain || !m_Curtain.IsPresentationReady(m_DeploymentState.GetMatchArenaId(), m_DeploymentState.GetMatchOverrideKey(), warmup))
			return "curtain";
		return "";
	}

	override void OnGameEnd()
	{
		Stop();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		Stop();
		super.OnDelete(owner);
	}

	protected void Stop()
	{
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		FinishReveal();
		DismissResults();
		HideLoading();
		m_DeploymentState = null;
		m_Curtain = null;
		m_LastBody = null;
		m_OutgoingBody = null;
		m_iSequence = -1;
		m_iWarmupSequence = -1;
		m_iPhase = MS_EMatchPhase.MS_MATCH_PHASE_INVALID;
		m_iMinimumSequence = 0;
		m_iLastCombatSequence = -1;
		m_iResultsDismissedThrough = -1;
		m_bCombatHandoff = false;
		m_bLoading = true;
		m_bWaitLogged = false;
		m_fWaitSeconds = 0;
		m_bFailureShown = false;
	}
}
