enum MS_EMatchAction
{
	VOTE,
	QUEUE,
	END_ROUND
}

modded class SCR_PlayerController
{
	[RplProp(condition: RplCondition.OwnerOnly)]
	protected int m_iMSVoteGeneration;
	[RplProp(condition: RplCondition.OwnerOnly)]
	protected string m_sMSVote;

	string MS_GetVote(int generation)
	{
		if (generation != m_iMSVoteGeneration) return "";
		return m_sMSVote;
	}

	void MS_SubmitMatch(int generation, MS_EMatchAction action, string entryId)
	{
		Rpc(MS_RpcAskMatch, generation, action, entryId);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void MS_RpcAskMatch(int generation, MS_EMatchAction action, string entryId)
	{
		if (!GetGame().GetGameMode()) return;
		MS_HostComponent host = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
		if (!host || !host.SubmitMatchChoice(this, generation, action, entryId)) return;
		if (action == MS_EMatchAction.VOTE)
		{
			m_iMSVoteGeneration = generation;
			m_sMSVote = entryId;
			Replication.BumpMe();
		}
	}
}

modded class PauseMenuUI
{
	protected static const int MS_PAGE_SIZE = 8;
	protected MS_HostComponent m_MSHost;
	protected SCR_PlayerController m_MSPlayer;
	protected int m_MSGeneration;
	protected int m_MSRevision;
	protected string m_MSSelected;
	protected string m_MSMyVote;
	protected bool m_MSAdmin;
	protected int m_MSPage;
	protected bool m_MSConfirm;
	protected SCR_ButtonTextComponent m_MSManage;
	protected Widget m_MSPanel;
	protected TextWidget m_MSSelection;
	protected TextWidget m_MSStatus;
	protected ref array<SCR_ButtonTextComponent> m_MSRows = {};
	protected SCR_ButtonTextComponent m_MSPageButton;
	protected SCR_ButtonTextComponent m_MSVote;
	protected SCR_ButtonTextComponent m_MSQueue;
	protected SCR_ButtonTextComponent m_MSEnd;
	protected SCR_ButtonTextComponent m_MSBack;

	override void OnMenuOpen()
	{
		super.OnMenuOpen();
		if (!GetGame().GetGameMode()) return;
		m_MSHost = MS_HostComponent.Cast(GetGame().GetGameMode().FindComponent(MS_HostComponent));
		m_MSPlayer = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		MS_UpdateBallot();
	}

	override void OnMenuUpdate(float tDelta)
	{
		super.OnMenuUpdate(tDelta);
		MS_UpdateBallot();
	}

	protected void MS_UpdateBallot()
	{
		if (!m_MSHost || !m_MSPlayer || !m_SettingsButton) return;
		int generation = m_MSHost.m_iBallotGeneration;
		string vote = m_MSPlayer.MS_GetVote(generation);
		bool admin = SCR_Global.IsAdmin();
		if (m_MSRevision == m_MSHost.m_iBallotRevision && vote == m_MSMyVote && admin == m_MSAdmin) return;
		m_MSRevision = m_MSHost.m_iBallotRevision;
		m_MSMyVote = vote;
		if (m_MSAdmin != admin || generation != m_MSGeneration) m_MSConfirm = false;
		m_MSAdmin = admin;
		if (!generation || MS_ChoiceCount() < 2)
		{
			m_MSConfirm = false;
			if (m_MSPanel && m_MSPanel.IsVisible()) MS_Back();
			if (m_MSManage) m_MSManage.SetVisible(false);
			return;
		}

		string title = "Vote for next match";
		if (admin) title = "Match Management";
		if (!m_MSManage)
		{
			m_MSManage = MS_AddButton(m_SettingsButton.GetRootWidget().GetParent(), title);
			m_MSManage.m_OnClicked.Insert(MS_Open);
		}
		m_MSManage.SetVisible(true);
		m_MSManage.SetText(title);
		if (generation != m_MSGeneration)
		{
			m_MSGeneration = generation;
			m_MSSelected = vote;
			if (admin && !m_MSHost.m_sAdminChoice.IsEmpty()) m_MSSelected = m_MSHost.m_sAdminChoice;
		}
		int selected = m_MSHost.m_aMatchChoices.Find(m_MSSelected);
		if (selected < 0 || selected >= MS_ChoiceCount())
		{
			m_MSSelected = "";
			m_MSConfirm = false;
		}
		if (m_MSPanel && m_MSPanel.IsVisible()) MS_Refresh();
	}

	protected SCR_ButtonTextComponent MS_AddButton(Widget parent, string label)
	{
		Widget button = GetGame().GetWorkspace().CreateWidgets("{9ECCD201BCF07E95}UI/layouts/Menus/PauseMenu/PauseMenuButton.layout", parent);
		SizeLayoutWidget size = SizeLayoutWidget.Cast(button.GetChildren());
		if (size)
		{
			if (m_MSPanel) size.SetHeightOverride(42);
			else size.SetHeightOverride(54);
		}
		SCR_ButtonTextComponent component = SCR_ButtonTextComponent.Cast(button.FindHandler(SCR_ButtonTextComponent));
		component.SetText(label);
		return component;
	}

	protected void MS_Open()
	{
		if (!m_MSPanel)
		{
			m_MSPanel = GetGame().GetWorkspace().CreateWidgets("{AAEB89A51E61210D}UI/layouts/MS_MatchManagement.layout", m_wRoot);
			if (!m_MSPanel) return;
			m_MSSelection = TextWidget.Cast(m_MSPanel.FindAnyWidget("Selection"));
			m_MSStatus = TextWidget.Cast(m_MSPanel.FindAnyWidget("Status"));
			Widget actions = m_MSPanel.FindAnyWidget("Actions");
			for (int i = 0; i <= MS_PAGE_SIZE; i++)
			{
				SCR_ButtonTextComponent row = MS_AddButton(actions, "");
				row.m_OnClicked.Insert(MS_Select);
				m_MSRows.Insert(row);
			}
			m_MSPageButton = MS_AddButton(actions, "");
			m_MSPageButton.m_OnClicked.Insert(MS_NextPage);
			m_MSVote = MS_AddButton(actions, "");
			m_MSVote.m_OnClicked.Insert(MS_Vote);
			m_MSQueue = MS_AddButton(actions, "");
			m_MSQueue.m_OnClicked.Insert(MS_Queue);
			m_MSEnd = MS_AddButton(actions, "");
			m_MSEnd.m_OnClicked.Insert(MS_End);
			m_MSBack = MS_AddButton(actions, "Back");
			m_MSBack.m_OnClicked.Insert(MS_Back);
		}
		m_MSManage.GetRootWidget().GetParent().SetVisible(false);
		m_MSPanel.SetVisible(true);
		int index = m_MSHost.m_aMatchChoices.Find(m_MSSelected);
		m_MSPage = Math.Max(0, index - 1) / MS_PAGE_SIZE;
		m_MSConfirm = false;
		MS_Refresh();
		GetGame().GetWorkspace().SetFocusedWidget(m_MSRows[index - m_MSPage * MS_PAGE_SIZE].GetRootWidget());
	}

	protected void MS_Back()
	{
		if (m_MSConfirm)
		{
			m_MSConfirm = false;
			MS_Refresh();
			GetGame().GetWorkspace().SetFocusedWidget(m_MSEnd.GetRootWidget());
			return;
		}
		m_MSPanel.SetVisible(false);
		m_MSManage.GetRootWidget().GetParent().SetVisible(true);
		GetGame().GetWorkspace().SetFocusedWidget(m_MSManage.GetRootWidget());
	}

	protected int MS_ChoiceCount()
	{
		if (m_MSAdmin) return m_MSHost.m_aMatchChoices.Count();
		return m_MSHost.m_aVoteCounts.Count();
	}

	protected void MS_NextPage()
	{
		m_MSPage++;
		if (m_MSPage * MS_PAGE_SIZE >= MS_ChoiceCount() - 1) m_MSPage = 0;
		m_MSConfirm = false;
		MS_Refresh();
	}

	protected int MS_ChoiceIndex(int row)
	{
		if (row == 0) return 0;
		return row + m_MSPage * MS_PAGE_SIZE;
	}

	protected void MS_Select(SCR_ButtonTextComponent row)
	{
		m_MSSelected = m_MSHost.m_aMatchChoices[MS_ChoiceIndex(m_MSRows.Find(row))];
		m_MSConfirm = false;
		MS_Refresh();
	}

	protected void MS_Refresh()
	{
		array<string> ids = m_MSHost.m_aMatchChoices;
		array<string> labels = m_MSHost.m_aMatchLabels;
		array<int> counts = m_MSHost.m_aVoteCounts;
		int selected = ids.Find(m_MSSelected);
		bool hasVotes;
		for (int slot = 1; slot < counts.Count(); slot++)
		{
			if (counts[slot] > 0)
			{
				hasVotes = true;
				break;
			}
		}
		TextWidget heading = TextWidget.Cast(m_MSPanel.FindAnyWidget("Heading"));
		m_MSSelection.SetText("Selected: " + labels[selected]);
		int queued = ids.Find(m_MSHost.m_sAdminChoice);
		if (queued > 0)
			m_MSStatus.SetText("Admin pick: " + labels[queued]);
		else if (!hasVotes)
			m_MSStatus.SetText("No votes yet. Server rotation will choose the next match.");
		else
			m_MSStatus.SetText("Each player gets one share. Unused shares follow server rotation.");

		if (m_MSConfirm)
		{
			heading.SetText("End this round?");
			foreach (SCR_ButtonTextComponent choice : m_MSRows) choice.SetVisible(false);
			m_MSPageButton.SetVisible(false);
			m_MSVote.SetVisible(false);
			m_MSQueue.SetVisible(selected > 0);
			m_MSQueue.SetText("End and force " + labels[selected]);
			if (hasVotes) m_MSEnd.SetText("End and use votes and rotation");
			else m_MSEnd.SetText("End and use server rotation");
			m_MSBack.SetText("Cancel");
			return;
		}

		heading.SetText(m_MSManage.GetText());
		m_MSBack.SetText("Back");
		int pages = 1 + (MS_ChoiceCount() - 2) / MS_PAGE_SIZE;
		m_MSPage = Math.Min(m_MSPage, pages - 1);
		m_MSPageButton.SetVisible(pages > 1);
		m_MSPageButton.SetText(string.Format("More matches    (page %1 of %2)", m_MSPage + 1, pages));
		foreach (int i, SCR_ButtonTextComponent row : m_MSRows)
		{
			int index = MS_ChoiceIndex(i);
			row.SetVisible(index < MS_ChoiceCount());
			if (index >= MS_ChoiceCount()) continue;
			if (index == 0)
			{
				row.SetText(string.Format("Random match   /   %1 abstaining", counts[0]));
				continue;
			}
			if (index >= counts.Count())
			{
				row.SetText("Admin only    |    " + labels[index]);
				continue;
			}
			string suffix = " votes";
			if (counts[index] == 1) suffix = " vote";
			string label = counts[index].ToString() + suffix + "    |    " + labels[index];
			if (ids[index] == m_MSMyVote) label += "   (your vote)";
			row.SetText(label);
		}

		string voteAction = "Vote for selection";
		if (m_MSSelected.IsEmpty()) voteAction = "Clear my vote";
		else if (m_MSSelected == m_MSMyVote) voteAction = "Vote recorded";
		m_MSVote.SetVisible(selected < counts.Count());
		m_MSVote.SetText(voteAction);
		m_MSVote.SetEnabled(m_MSSelected != m_MSMyVote);
		m_MSQueue.SetVisible(m_MSAdmin);
		m_MSEnd.SetVisible(m_MSAdmin);
		if (!m_MSAdmin) return;
		if (m_MSSelected.IsEmpty()) m_MSQueue.SetText("Use votes and rotation");
		else if (m_MSSelected == m_MSHost.m_sAdminChoice) m_MSQueue.SetText("Queued");
		else m_MSQueue.SetText("Queue next match");
		m_MSEnd.SetText("End round now");
	}

	protected void MS_Vote()
	{
		m_MSPlayer.MS_SubmitMatch(m_MSGeneration, MS_EMatchAction.VOTE, m_MSSelected);
	}

	protected void MS_Queue()
	{
		if (m_MSConfirm) m_MSPlayer.MS_SubmitMatch(m_MSGeneration, MS_EMatchAction.END_ROUND, m_MSSelected);
		else m_MSPlayer.MS_SubmitMatch(m_MSGeneration, MS_EMatchAction.QUEUE, m_MSSelected);
	}

	protected void MS_End()
	{
		if (m_MSConfirm)
			m_MSPlayer.MS_SubmitMatch(m_MSGeneration, MS_EMatchAction.END_ROUND, "");
		else
		{
			m_MSConfirm = true;
			MS_Refresh();
			GetGame().GetWorkspace().SetFocusedWidget(m_MSBack.GetRootWidget());
		}
	}
}
