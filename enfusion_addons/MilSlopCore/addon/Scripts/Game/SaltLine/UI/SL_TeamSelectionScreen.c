enum SL_TeamSelectionScreenState
{
	SL_TEAM_SELECTION_IDLE = 0,
	SL_TEAM_SELECTION_REQUEST_PENDING = 1,
	SL_TEAM_SELECTION_ACCEPTED = 2,
	SL_TEAM_SELECTION_CLOSED = 3
}

class SL_TeamSelectionScreen : SCR_ConfigurableDialogUi
{
	protected static const ResourceName SL_DIALOG_PRESETS = "{C4D27A8F10B356E9}Configs/UI/SL_TeamSelectionDialogPresets.conf";
	protected static const string SL_DIALOG_TAG = "saltline_team_selection";
	protected static const ResourceName SL_SCREEN_LAYOUT = "{A5F8194C6E7D42B1}UI/Layouts/SL_TeamSelectionScreen.layout";
	protected static const ResourceName SL_TEAM_OPTION_LAYOUT = "{B6CA2A6D943C4F70}UI/Layouts/SL_TeamSelectionOption.layout";

	protected static ref SL_TeamSelectionScreen s_Instance;
	protected static int s_iNextRequestId = 1;

	protected Widget m_wTeamList;
	protected TextWidget m_wStatus;
	protected ButtonWidget m_wAutoAssignButton;
	protected ref map<string, Widget> m_mTeamRows = new map<string, Widget>();
	protected ref map<int, string> m_mButtonTeamKeys = new map<int, string>();
	protected int m_eState = SL_TeamSelectionScreenState.SL_TEAM_SELECTION_IDLE;
	protected int m_iPendingRequestId;
	protected string m_sPendingTeamKey;
	protected string m_sRejectedFullTeamKey;
	protected int m_iRejectedFullDisplayRevision;
	protected string m_sStatusMessage = "Select a team.";
	protected bool m_bNeedsFocusRestore = true;
	protected bool m_bInitializationSucceeded;
	protected bool m_bAuthorizedClose;
	protected bool m_bReopenQueued;

	static bool Open()
	{
		if (s_Instance && s_Instance.m_wRoot)
			return true;

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine || !saltLine.IsTeamDisplayStateReady())
		{
			Print("SaltLine Faction UI: cannot open selection screen because the replicated display model is unavailable", LogLevel.ERROR);
			return false;
		}

		if (!s_Instance)
			s_Instance = new SL_TeamSelectionScreen();

		if (s_Instance.OpenProxy())
			return true;

		s_Instance = null;
		return false;
	}

	static bool IsOpen()
	{
		return s_Instance && s_Instance.m_wRoot;
	}

	static void OnDisplayStateChanged()
	{
		if (s_Instance)
			s_Instance.Refresh();
	}

	static void OnAssignmentResult(
		int requestId,
		bool accepted,
		string requestedTeamKey,
		string assignedTeamKey,
		int decisionReason,
		int displayRevision)
	{
		if (s_Instance)
		{
			s_Instance.HandleAssignmentResult(
				requestId,
				accepted,
				requestedTeamKey,
				assignedTeamKey,
				decisionReason,
				displayRevision
			);
		}
	}

	protected bool OpenProxy()
	{
		m_bInitializationSucceeded = false;
		m_bAuthorizedClose = false;
		SCR_ConfigurableDialogUi dialog = SCR_ConfigurableDialogUi.CreateFromPreset(
			SL_DIALOG_PRESETS,
			SL_DIALOG_TAG,
			this
		);
		if (dialog == this && m_bInitializationSucceeded)
			return true;

		if (dialog)
		{
			m_bAuthorizedClose = true;
			dialog.Close();
		}
		return false;
	}

	override protected void OnMenuOpen(SCR_ConfigurableDialogUiPreset preset)
	{
		m_bReopenQueued = false;
		m_bInitializationSucceeded = InitializeScreen();
	}

	protected bool InitializeScreen()
	{
		if (!m_wRoot)
			return false;

		m_wRoot.SetZOrder(950);
		m_wTeamList = m_wRoot.FindAnyWidget("TeamList");
		m_wStatus = TextWidget.Cast(m_wRoot.FindAnyWidget("StatusText"));
		m_wAutoAssignButton = ButtonWidget.Cast(m_wRoot.FindAnyWidget("AutoAssignButton"));
		if (!m_wTeamList || !m_wAutoAssignButton)
		{
			Print("SaltLine Faction UI: selection layout is missing a required widget", LogLevel.ERROR);
			return false;
		}

		m_wAutoAssignButton.SetUserID(0);
		m_wAutoAssignButton.AddHandler(this);
		Refresh();

		SL_FactionIntegrationComponent integration = SL_FactionIntegrationComponent.GetInstance();
		int timeoutMs = 15000;
		if (integration)
			timeoutMs = integration.GetSelectionScreenTimeoutMs();
		if (System.IsCLIParam("slTeamSelectionVisualStates"))
			timeoutMs = Math.Max(timeoutMs, 300000);
		else if (System.IsCLIParam("slShowTeamSelectionUI"))
			timeoutMs = Math.Max(timeoutMs, 60000);
		GetGame().GetCallqueue().CallLater(OnTimeout, timeoutMs, false);
		return true;
	}

	protected void Refresh()
	{
		if (!m_wRoot || !m_wTeamList)
			return;

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine)
			return;

		int displayRevision = saltLine.GetTeamDisplayRevision();
		if (!m_sRejectedFullTeamKey.IsEmpty()
			&& displayRevision >= m_iRejectedFullDisplayRevision)
		{
			m_sRejectedFullTeamKey = SL_TeamKey.UNASSIGNED;
			m_iRejectedFullDisplayRevision = 0;
		}

		array<ref SL_TeamDisplayInfo> teams = saltLine.GetTeamDisplayInfo();
		m_mButtonTeamKeys.Clear();
		array<string> removedTeamKeys = {};
		foreach (string existingTeamKey, Widget existingRow : m_mTeamRows)
		{
			if (!FindDisplayTeam(teams, existingTeamKey))
				removedTeamKeys.Insert(existingTeamKey);
		}
		foreach (string removedTeamKey : removedTeamKeys)
		{
			Widget removedRow = m_mTeamRows.Get(removedTeamKey);
			if (removedRow)
				removedRow.RemoveFromHierarchy();
			m_mTeamRows.Remove(removedTeamKey);
		}

		Widget firstFocusable;
		bool hasAvailableTeam;
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		int buttonId = 1;
		foreach (SL_TeamDisplayInfo team : teams)
		{
			if (!team)
				continue;

			Widget row;
			if (!m_mTeamRows.Find(team.teamKey, row) || !row)
			{
				row = workspace.CreateWidgets(SL_TEAM_OPTION_LAYOUT, m_wTeamList);
				ButtonWidget newButton = ButtonWidget.Cast(row);
				if (!row || !newButton)
					continue;

				newButton.AddHandler(this);
				m_mTeamRows.Set(team.teamKey, row);
			}
			ButtonWidget teamButton = ButtonWidget.Cast(row);
			teamButton.SetUserID(buttonId);
			m_mButtonTeamKeys.Set(buttonId, team.teamKey);
			buttonId++;

			bool locallyHeldFull = team.teamKey == m_sRejectedFullTeamKey
				&& displayRevision < m_iRejectedFullDisplayRevision;
			bool available = team.selectable && !locallyHeldFull;
			if (available)
				hasAvailableTeam = true;
			UpdateTeamRow(row, team, available);
			ButtonWidget button = ButtonWidget.Cast(row);
			button.SetEnabled(
				m_eState == SL_TeamSelectionScreenState.SL_TEAM_SELECTION_IDLE
				&& available
			);
			if (!firstFocusable && button.IsEnabled())
				firstFocusable = button;
		}

		bool idleAndOpen = m_eState == SL_TeamSelectionScreenState.SL_TEAM_SELECTION_IDLE
			&& saltLine.IsTeamDisplaySelectionWindowOpen();
		bool autoAssignAvailable = idleAndOpen && hasAvailableTeam;
		m_wAutoAssignButton.SetEnabled(autoAssignAvailable);
		ApplyButtonHover(m_wAutoAssignButton, false);
		if (autoAssignAvailable)
			m_wAutoAssignButton.SetOpacity(1.0);
		else
			m_wAutoAssignButton.SetOpacity(0.35);
		UpdateStatus(teams, hasAvailableTeam, saltLine.IsTeamDisplaySelectionWindowOpen());

		if (!firstFocusable && m_wAutoAssignButton.IsEnabled())
			firstFocusable = m_wAutoAssignButton;
		if (m_bNeedsFocusRestore && workspace && firstFocusable)
		{
			workspace.SetFocusedWidget(firstFocusable);
			m_bNeedsFocusRestore = false;
		}
	}

	protected SL_TeamDisplayInfo FindDisplayTeam(
		array<ref SL_TeamDisplayInfo> teams,
		string teamKey)
	{
		foreach (SL_TeamDisplayInfo team : teams)
		{
			if (team && team.teamKey == teamKey)
				return team;
		}
		return null;
	}

	protected void UpdateTeamRow(Widget row, SL_TeamDisplayInfo team, bool available)
	{
		ButtonWidget button = ButtonWidget.Cast(row);
		TextWidget name = TextWidget.Cast(row.FindAnyWidget("TeamName"));
		TextWidget tagline = TextWidget.Cast(row.FindAnyWidget("TeamTagline"));
		TextWidget humanCount = TextWidget.Cast(row.FindAnyWidget("HumanCount"));
		TextWidget botCount = TextWidget.Cast(row.FindAnyWidget("BotCount"));
		TextWidget totalCount = TextWidget.Cast(row.FindAnyWidget("TotalCount"));
		TextWidget maxCount = TextWidget.Cast(row.FindAnyWidget("MaxCount"));
		TextWidget availability = TextWidget.Cast(row.FindAnyWidget("AvailabilityText"));
		Widget unavailableOverlay = row.FindAnyWidget("UnavailableOverlay");
		Widget colorSwatch = row.FindAnyWidget("ColorSwatch");
		ApplyTeamLogo(row, team);

		if (name)
			name.SetText(team.displayName);
		if (tagline)
		{
			tagline.SetText(team.tagline);
			tagline.SetVisible(!team.tagline.IsEmpty());
		}
		if (humanCount)
			humanCount.SetText(string.Format("HUMANS %1", team.humanPlayerCount));
		if (botCount)
			botCount.SetText(string.Format("BOTS %1", team.botPlayerCount));
		if (totalCount)
			totalCount.SetText(string.Format("TOTAL %1", team.totalPlayerCount));
		if (maxCount)
			maxCount.SetText(string.Format("MAX %1", team.maxPlayerCount));
		if (colorSwatch)
			colorSwatch.SetColor(team.GetColor());

		int reason = team.unavailableReason;
		if (!available && reason == SL_TeamAvailabilityReason.SL_TEAM_AVAILABLE)
			reason = SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_FULL;
		if (availability)
		{
			availability.SetText(GetAvailabilityText(reason));
			availability.SetVisible(!available);
		}
		if (unavailableOverlay)
			unavailableOverlay.SetVisible(!available);
		if (button)
		{
			ApplyButtonHover(button, false);
			if (available)
				button.SetOpacity(1.0);
			else
				button.SetOpacity(0.72);
		}
	}

	protected void ApplyButtonHover(ButtonWidget button, bool hovered)
	{
		if (!button)
			return;

		bool autoAssign = button == m_wAutoAssignButton;
		if (hovered && button.IsEnabled())
		{
			button.SetColor(Color.FromRGBA(29, 42, 51, 255));
			Widget hoveredBorder = button.FindAnyWidget("OptionBorder");
			if (hoveredBorder)
				hoveredBorder.SetColor(Color.FromRGBA(189, 133, 49, 255));
			return;
		}

		if (autoAssign)
			button.SetColor(Color.FromRGBA(33, 46, 56, 255));
		else
			button.SetColor(Color.FromRGBA(15, 22, 27, 255));

		Widget border = button.FindAnyWidget("OptionBorder");
		if (border)
			border.SetColor(Color.FromRGBA(56, 69, 77, 255));
	}

	protected string GetAvailabilityText(int reason)
	{
		switch (reason)
		{
			case SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_FULL:
				return "FULL";
			case SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_SELECTION_CLOSED:
				return "SELECTION CLOSED";
			case SL_TeamAvailabilityReason.SL_TEAM_UNAVAILABLE_DISABLED:
				return "UNAVAILABLE";
		}
		return "";
	}

	protected void UpdateStatus(
		array<ref SL_TeamDisplayInfo> teams,
		bool hasAvailableTeam,
		bool selectionWindowOpen)
	{
		if (!m_wStatus)
			return;

		if (m_eState == SL_TeamSelectionScreenState.SL_TEAM_SELECTION_REQUEST_PENDING)
		{
			if (m_sPendingTeamKey == SL_TeamKey.UNASSIGNED)
				m_wStatus.SetText("Finding an available team...");
			else
			{
				SL_TeamDisplayInfo pendingTeam = FindDisplayTeam(teams, m_sPendingTeamKey);
				string pendingName = string.Format("Team %1", m_sPendingTeamKey);
				if (pendingTeam)
					pendingName = pendingTeam.displayName;
				m_wStatus.SetText(string.Format("Joining %1...", pendingName));
			}
			return;
		}

		if (!selectionWindowOpen)
		{
			m_wStatus.SetText("Team selection is closed.");
			return;
		}

		if (!hasAvailableTeam)
		{
			m_wStatus.SetText("All teams are full. Waiting for a slot.");
			return;
		}

		m_wStatus.SetText(m_sStatusMessage);
	}

	protected void ApplyTeamLogo(Widget row, SL_TeamDisplayInfo team)
	{
		Widget logoContainer = row.FindAnyWidget("TeamLogo");
		Widget logoBackground = row.FindAnyWidget("TeamLogoBackground");
		ImageWidget logoImage = ImageWidget.Cast(row.FindAnyWidget("TeamLogoImage"));
		if (!logoContainer || !team)
			return;

		if (logoBackground)
			logoBackground.SetColor(team.GetColor());

		bool imageLoaded;
		ResourceName imageResource = team.GetPreferredLogoResource();
		if (logoImage && !imageResource.IsEmpty())
		{
			imageLoaded = logoImage.LoadImageTexture(0, imageResource);
			if (imageLoaded)
				logoImage.SetImage(0);
			else
				PrintFormat("SaltLine Faction UI: failed to load team logo teamKey=%1 resource=%2", team.teamKey, imageResource, level: LogLevel.WARNING);
		}
		if (logoImage)
			logoImage.SetVisible(imageLoaded);
		logoContainer.SetVisible(true);
	}

	override bool OnClick(Widget w, int x, int y, int button)
	{
		if (!w || !w.IsEnabled()
			|| m_eState != SL_TeamSelectionScreenState.SL_TEAM_SELECTION_IDLE)
		{
			return false;
		}

		int buttonId = w.GetUserID();
		if (buttonId == 0)
		{
			SubmitAssignment(SL_TeamKey.UNASSIGNED);
			return true;
		}

		string teamKey;
		if (!m_mButtonTeamKeys.Find(buttonId, teamKey))
			return false;

		SubmitAssignment(teamKey);
		return true;
	}

	override bool OnMouseEnter(Widget w, int x, int y)
	{
		ButtonWidget button = ButtonWidget.Cast(w);
		if (!button || !button.IsEnabled())
			return false;

		ApplyButtonHover(button, true);
		return true;
	}

	override bool OnMouseLeave(Widget w, Widget enterW, int x, int y)
	{
		ButtonWidget button = ButtonWidget.Cast(w);
		if (!button)
			return false;

		ApplyButtonHover(button, false);
		return true;
	}

	protected void SubmitAssignment(string teamKey)
	{
		PlayerController playerController = GetGame().GetPlayerController();
		SCR_PlayerFactionAffiliationComponent affiliation;
		if (playerController)
		{
			affiliation = SCR_PlayerFactionAffiliationComponent.Cast(
				playerController.FindComponent(SCR_PlayerFactionAffiliationComponent)
			);
		}
		if (!affiliation)
		{
			m_sStatusMessage = "Unable to join that team. Choose another team.";
			Refresh();
			Print("SaltLine Faction UI: local player affiliation component is unavailable", LogLevel.ERROR);
			return;
		}

		int requestId = s_iNextRequestId;
		s_iNextRequestId++;
		if (s_iNextRequestId <= 0)
			s_iNextRequestId = 1;
		m_iPendingRequestId = requestId;
		m_sPendingTeamKey = teamKey;
		m_eState = SL_TeamSelectionScreenState.SL_TEAM_SELECTION_REQUEST_PENDING;
		m_sStatusMessage = "";
		Refresh();
		affiliation.SL_RequestTeamAssignment(teamKey, requestId);
	}

	protected void HandleAssignmentResult(
		int requestId,
		bool accepted,
		string requestedTeamKey,
		string assignedTeamKey,
		int decisionReason,
		int displayRevision)
	{
		if (m_eState != SL_TeamSelectionScreenState.SL_TEAM_SELECTION_REQUEST_PENDING
			|| requestId != m_iPendingRequestId
			|| requestedTeamKey != m_sPendingTeamKey)
		{
			return;
		}

		if (accepted && !assignedTeamKey.IsEmpty())
		{
			m_eState = SL_TeamSelectionScreenState.SL_TEAM_SELECTION_ACCEPTED;
			Destroy();
			return;
		}

		if (decisionReason == SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_FULL
			&& !requestedTeamKey.IsEmpty())
		{
			m_sRejectedFullTeamKey = requestedTeamKey;
			m_iRejectedFullDisplayRevision = displayRevision;
		}

		m_iPendingRequestId = 0;
		m_sPendingTeamKey = SL_TeamKey.UNASSIGNED;
		m_eState = SL_TeamSelectionScreenState.SL_TEAM_SELECTION_IDLE;
		m_sStatusMessage = GetDecisionStatus(decisionReason, requestedTeamKey);
		m_bNeedsFocusRestore = true;
		Refresh();
	}

	protected string GetDecisionStatus(int decisionReason, string requestedTeamKey)
	{
		if (decisionReason == SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_SELECTION_CLOSED)
			return "Team selection is closed.";

		if (decisionReason == SL_TeamAssignmentDecision.SL_TEAM_ASSIGNMENT_REJECTED_FULL)
		{
			SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
			SL_TeamDisplayInfo team;
			if (saltLine)
				team = FindDisplayTeam(saltLine.GetTeamDisplayInfo(), requestedTeamKey);
			string teamName = string.Format("Team %1", requestedTeamKey);
			if (team)
				teamName = team.displayName;
			return string.Format("%1 is now full. Choose another team.", teamName);
		}

		return "Unable to join that team. Choose another team.";
	}

	protected void OnTimeout()
	{
		if (!m_wRoot
			|| m_eState != SL_TeamSelectionScreenState.SL_TEAM_SELECTION_IDLE)
		{
			return;
		}

		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!HasAvailableTeam(saltLine))
		{
			Refresh();
			return;
		}

		SubmitAssignment(SL_TeamKey.UNASSIGNED);
	}

	protected bool HasAvailableTeam(SL_TeamSelectionComponent saltLine)
	{
		if (!saltLine || !saltLine.IsTeamDisplaySelectionWindowOpen())
			return false;

		foreach (SL_TeamDisplayInfo team : saltLine.GetTeamDisplayInfo())
		{
			if (team && team.selectable)
				return true;
		}

		return false;
	}

	protected void Destroy()
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(OnTimeout);

		m_bAuthorizedClose = true;
		if (m_ProxyMenu)
		{
			Close();
			return;
		}

		CleanupClosedMenu();
		m_eState = SL_TeamSelectionScreenState.SL_TEAM_SELECTION_CLOSED;
		if (s_Instance == this)
			s_Instance = null;
	}

	override void OnMenuClose()
	{
		bool mustReopen = !m_bAuthorizedClose
			&& m_eState != SL_TeamSelectionScreenState.SL_TEAM_SELECTION_ACCEPTED;
		if (mustReopen
			&& m_eState == SL_TeamSelectionScreenState.SL_TEAM_SELECTION_IDLE)
		{
			SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
			if (HasAvailableTeam(saltLine))
			{
				SubmitAssignment(SL_TeamKey.UNASSIGNED);
			}
		}

		CleanupClosedMenu();
		if (mustReopen && GetGame())
		{
			if (!m_bReopenQueued)
			{
				m_bReopenQueued = true;
				GetGame().GetCallqueue().CallLater(ReopenAfterUnexpectedClose, 0, false);
			}
			return;
		}

		m_eState = SL_TeamSelectionScreenState.SL_TEAM_SELECTION_CLOSED;
		if (s_Instance == this)
			s_Instance = null;
	}

	protected void ReopenAfterUnexpectedClose()
	{
		m_bReopenQueued = false;
		if (s_Instance != this
			|| m_eState == SL_TeamSelectionScreenState.SL_TEAM_SELECTION_ACCEPTED
			|| m_wRoot)
		{
			return;
		}

		if (!OpenProxy())
		{
			Print("SaltLine Faction UI: failed to restore the authoritative selector after a close request", LogLevel.ERROR);
			m_eState = SL_TeamSelectionScreenState.SL_TEAM_SELECTION_CLOSED;
			if (s_Instance == this)
				s_Instance = null;
		}
	}

	protected void CleanupClosedMenu()
	{
		m_wRoot = null;
		m_ProxyMenu = null;
		m_wTeamList = null;
		m_wStatus = null;
		m_wAutoAssignButton = null;
		m_mTeamRows.Clear();
		m_bInitializationSucceeded = false;
	}
}
