[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Shared survival timer, optional living count and unranked results.")]
class MS_SurvivalPresentationComponentClass : SCR_BaseGameModeComponentClass {}
class MS_SurvivalPresentationComponent : SCR_BaseGameModeComponent
{
	[Attribute("{A17C9F0B2D4E6F81}UI/layouts/MS_MatchHUD.layout", UIWidgets.ResourceNamePicker, "Shared survival match card. Edit the layout for clock placement and styling; StandingsPlace displays the living/starting count when the mode supplies it.", "layout", category: "Mil Slop/Survival")]
	protected ResourceName m_rLayout;
	[Attribute("{F879D5B80DF343CE}UI/layouts/MS_SurvivorResults.layout", UIWidgets.ResourceNamePicker, "Survival result caption layout, shared by Survivor and vehicle survival.", "layout", category: "Mil Slop/Survival")]
	protected ResourceName m_rResultsLayout;

	[RplProp()] protected int m_iSequence;
	[RplProp()] protected int m_iLiving = -1;
	[RplProp()] protected int m_iTotal;
	[RplProp()] protected string m_sResultCaption;
	[RplProp()] protected string m_sResultDetail;
	[RplProp()] protected ref array<int> m_aSurvivingPlayers = {};
	[RplProp()] protected int m_iRevision;
	protected MS_DeploymentStateComponent m_State;
	protected ref MS_MatchHUD m_HUD;

	void Publish(int sequence, int living = -1, int total = 0, string caption = "", array<int> survivingPlayers = null, string resultDetail = "")
	{
		if (m_iSequence == sequence && m_iLiving == living && m_iTotal == total
			&& m_sResultCaption == caption && m_sResultDetail == resultDetail && SameSurvivors(survivingPlayers)) return;
		m_iSequence = sequence;
		m_iLiving = living;
		m_iTotal = total;
		m_sResultCaption = caption;
		m_sResultDetail = resultDetail;
		m_aSurvivingPlayers.Clear();
		if (survivingPlayers) m_aSurvivingPlayers.Copy(survivingPlayers);
		m_iRevision++;
		Replication.BumpMe();
	}

	protected bool SameSurvivors(array<int> players)
	{
		int count;
		if (players) count = players.Count();
		if (m_aSurvivingPlayers.Count() != count) return false;
		for (int i = 0; i < count; i++) { if (m_aSurvivingPlayers[i] != players[i]) return false; }
		return true;
	}

	void Clear() { Publish(0); }
	bool HasPresentation() { return m_iSequence > 0 && m_State && m_State.GetMatchSequence() == m_iSequence; }
	int GetRevision() { return m_iRevision; }
	int GetLivingCount() { return m_iLiving; }
	int GetTotalCount() { return m_iTotal; }
	string GetResultDetail() { return m_sResultDetail; }
	ResourceName GetResultsLayout() { return m_rResultsLayout; }
	string GetResultCaption()
	{
		if (m_sResultCaption.IsEmpty()) return "";
		PlayerController controller = GetGame().GetPlayerController();
		if (controller && m_aSurvivingPlayers.Contains(controller.GetPlayerId()))
		{
			if (m_iLiving >= 0) return "You survived";
			return "YOU AND " + m_sResultCaption;
		}
		return m_sResultCaption;
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!System.IsConsoleApp()) GetGame().GetCallqueue().CallLater(UpdatePresentation, 100, true);
	}
	protected void UpdatePresentation()
	{
		m_State = MS_DeploymentStateComponent.GetInstance();
		if (!HasPresentation()) { RemovePresentation(true); return; }
		if (!m_HUD)
		{
			m_HUD = new MS_MatchHUD(new MS_SurvivalHUDSource(this, m_State),
				m_rLayout, new MS_SurvivalHUD(this));
			m_HUD.Start();
		}
	}
	protected void RemovePresentation(bool holdResults = false)
	{
		if (m_HUD) m_HUD.Stop(holdResults);
		m_HUD = null;
	}
	override void OnGameEnd()
	{
		GetGame().GetCallqueue().Remove(UpdatePresentation);
		RemovePresentation();
		super.OnGameEnd();
	}
	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(UpdatePresentation);
		RemovePresentation();
		super.OnDelete(owner);
	}
}

class MS_SurvivalHUDSource : MS_MatchHUDSource
{
	protected MS_SurvivalPresentationComponent m_Presentation;
	protected MS_DeploymentStateComponent m_State;
	void MS_SurvivalHUDSource(MS_SurvivalPresentationComponent presentation, MS_DeploymentStateComponent state) { m_Presentation = presentation; m_State = state; }
	override bool IsInitialized() { return m_Presentation.HasPresentation(); }
	override int GetMatchPhase() { return m_State.GetMatchPhase(); }
	override int GetMatchSequence() { return m_State.GetMatchSequence(); }
	override float GetSynchronizedTimeSeconds() { return m_State.GetSynchronizedTimeSeconds(); }
	override float GetDisplayedMatchSeconds(float now, out bool negative)
	{
		negative = false;
		if (m_State.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE) return 0;
		return Math.Max(0, m_State.GetPhaseEndsAtSeconds() - now);
	}
	override bool TryGetResultCaption(out string caption)
	{
		caption = m_Presentation.GetResultCaption();
		return !caption.IsEmpty();
	}
	override string GetResultDetail() { return m_Presentation.GetResultDetail(); }
	override ResourceName GetResultLayout() { return m_Presentation.GetResultsLayout(); }
}

class MS_SurvivalHUD : MS_MatchHUDContent
{
	protected MS_SurvivalPresentationComponent m_Presentation;
	protected TextWidget m_wCount;
	void MS_SurvivalHUD(MS_SurvivalPresentationComponent presentation) { m_Presentation = presentation; }
	override int GetMetadataRevision() { return m_Presentation.GetRevision(); }
	override bool Bind(Widget root)
	{
		m_wCount = TextWidget.Cast(root.FindAnyWidget("StandingsPlace"));
		return m_wCount != null;
	}
	override void Refresh(int sequence)
	{
		m_wCount.SetText(string.Format("%1/%2", m_Presentation.GetLivingCount(), m_Presentation.GetTotalCount()));
	}
	override void SetGeometry(float width, float height, bool preparing)
	{
		m_wCount.SetVisible(!preparing && m_Presentation.GetLivingCount() >= 0);
	}
	override void Clear() { m_wCount = null; }
}
