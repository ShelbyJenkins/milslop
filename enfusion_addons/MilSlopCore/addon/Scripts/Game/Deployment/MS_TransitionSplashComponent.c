enum MS_ESplashBackdrop
{
	POST_MATCH,
	SERVER_JOIN,
	MATCH_START
}

// Keep Reforger's loading audio, cursor and enter/exit events for Mil Slop handoffs.
class MS_TransitionLoadingAnim : ArmaReforgerLoadingAnim
{
	static const int Z_ORDER = 10000;
	protected static const ResourceName DEFAULT_IMAGE = "{C58FCC06AF13075B}UI/Textures/MissionLoadingScreens/placeholder_1.edds";
	protected int m_iShownAtMs = -1;
	protected ImageWidget m_Image;
	protected ResourceName m_rImage;
	protected MS_ESplashBackdrop m_eBackdrop;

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

	void SetBackdrop(MS_ESplashBackdrop backdrop, ResourceName image, float minimumSeconds, float opacity = 1)
	{
		if (!m_wRoot || !m_Image) return;
		if (backdrop == MS_ESplashBackdrop.SERVER_JOIN && image.IsEmpty())
			image = InitialJoinImage();
		if (m_eBackdrop != backdrop || m_rImage != image)
		{
			// A short warmup can end before the previous results have finished.
			if (backdrop == MS_ESplashBackdrop.MATCH_START && m_eBackdrop == MS_ESplashBackdrop.POST_MATCH
				&& m_iShownAtMs != -1 && !MinimumElapsed(minimumSeconds)) return;
			m_iShownAtMs = -1;
			SetImage(backdrop, image);
		}
		if (m_iShownAtMs == -1)
		{
			m_wRoot.SetOpacity(opacity);
			if (opacity == 1) m_iShownAtMs = System.GetTickCount();
		}
	}

	// Direct world launches have no mission header while replication catches up.
	protected ResourceName InitialJoinImage()
	{
		if (m_eBackdrop == MS_ESplashBackdrop.SERVER_JOIN) return m_rImage;
		array<MS_WorldRootEntity> roots = {};
		if (MS_WorldRootEntity.CollectRegisteredRoots(GetGame().GetWorld(), roots) != 1) return "";
		array<ResourceName> images = roots[0].GetServerJoinImages();
		if (!images || images.IsEmpty()) return "";
		return images[0];
	}

	protected void SetImage(MS_ESplashBackdrop backdrop, ResourceName image)
	{
		m_eBackdrop = backdrop;
		m_rImage = image;
		bool visible = !image.IsEmpty() && m_Image.LoadImageTexture(0, image);
		if (!visible && backdrop != MS_ESplashBackdrop.POST_MATCH)
			visible = m_Image.LoadImageTexture(0, DEFAULT_IMAGE);
		m_Image.SetVisible(visible);
		if (!visible) return;
		int width, height;
		m_Image.GetImageSize(0, width, height);
		m_Image.SetSize(width, height);
		m_Image.SetImage(0);
	}

	// Native Hide restores audio and cursor at readiness. The visual alone survives to fade.
	Widget ReleaseBackdrop()
	{
		Widget backdrop = m_wRoot;
		m_wRoot = null;
		return backdrop;
	}

	bool IsShowingMatchArt() { return m_eBackdrop == MS_ESplashBackdrop.MATCH_START; }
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
	protected int m_iHandoffSequence = -1;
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
			SetBackdrop(false);
			return;
		}

		int sequence = m_DeploymentState.GetMatchSequence();
		int phase = m_DeploymentState.GetMatchPhase();
		// A client connecting during results is still waiting for its first round.
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE && m_bLoading && !m_bCombatHandoff && IsServerJoin())
		{
			DismissResultsBefore(sequence + 1);
			phase = MS_EMatchPhase.MS_MATCH_PHASE_INVALID;
		}
		float now = m_DeploymentState.GetSynchronizedTimeSeconds();
		float remaining = m_DeploymentState.GetPhaseEndsAtSeconds() - now;
		float fadeSeconds = m_DeploymentState.GetLoadingScreenFadeSeconds();
		UpdateReveal(fadeSeconds);
		bool expired = now >= 0 && remaining <= 0;
		bool warmup = phase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING;
		bool warmupEnded = warmup && (expired || m_DeploymentState.IsWarmupRetiring());
		// A zero-length warmup can pass entirely between two replication updates.
		if ((warmup && now >= 0 && !warmupEnded) || (m_iLastCombatSequence >= 0 && sequence > m_iLastCombatSequence))
			m_iHandoffSequence = sequence;
		bool complete = phase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE;
		bool enteringCombat = phase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING || phase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE;
		if (complete) m_iLastCombatSequence = sequence;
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
		else if (!m_bCombatHandoff && m_iHandoffSequence == sequence && (warmupEnded || enteringCombat))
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
				SetBackdrop(warmup, 1 - remaining / fadeSeconds);
			}
			else HideLoading();
			m_LastBody = body;
			return;
		}

		ShowLoading();
		SetBackdrop(m_bCombatHandoff);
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
			if (warmup) m_iLastCombatSequence = -1;
			else m_iLastCombatSequence = sequence;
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

	protected bool IsServerJoin() { return m_iLastCombatSequence < 0 && !Replication.IsServer(); }

	protected void SetBackdrop(bool matchArt, float opacity = 1)
	{
		if (!m_Loading) return;
		MS_ESplashBackdrop backdrop;
		ResourceName image;
		if (matchArt && m_DeploymentState)
		{
			backdrop = MS_ESplashBackdrop.MATCH_START;
			image = m_DeploymentState.GetMatchStartImage(m_iSequence);
		}
		else if (!IsServerJoin())
		{
			backdrop = MS_ESplashBackdrop.POST_MATCH;
			if (m_DeploymentState) image = m_DeploymentState.GetPostMatchImage(m_iLastCombatSequence);
		}
		else
		{
			backdrop = MS_ESplashBackdrop.SERVER_JOIN;
			if (m_DeploymentState) image = m_DeploymentState.GetServerJoinImage();
		}
		float minimumSeconds;
		if (m_DeploymentState) minimumSeconds = m_DeploymentState.GetLoadingScreenMinimumSeconds();
		m_Loading.SetBackdrop(backdrop, image, minimumSeconds, opacity);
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
		m_iHandoffSequence = -1;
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
