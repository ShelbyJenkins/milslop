// The shared countdown has its own lifetime. Gameplay presenters are inactive
// during warm-up and cannot provide its timer or team-selection presentation.
[ComponentEditorProps(category: "GameScripted/Mil Slop")]
class MS_WarmupHUDComponentClass : SCR_BaseGameModeComponentClass {}
class MS_WarmupHUDComponent : SCR_BaseGameModeComponent
{
	[Attribute("{A17C9F0B2D4E6F81}UI/layouts/MS_MatchHUD.layout", UIWidgets.ResourceNamePicker, "Shared countdown layout.", "layout", category: "Mil Slop/Warm-up")]
	protected ResourceName m_rLayout;
	protected ref MS_MatchHUD m_HUD;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!System.IsConsoleApp()) GetGame().GetCallqueue().CallLater(UpdateCountdown, 100, true);
	}

	protected void UpdateCountdown()
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		if (!state || state.GetMatchPhase() != MS_EMatchPhase.MS_MATCH_PHASE_PREPARING)
		{
			RemoveCountdown();
			return;
		}
		if (!m_HUD)
		{
			m_HUD = new MS_MatchHUD(new MS_WarmupHUDSource(state), m_rLayout);
			m_HUD.Start();
		}
	}

	protected void RemoveCountdown()
	{
		if (m_HUD) m_HUD.Stop();
		m_HUD = null;
	}

	override void OnGameEnd()
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(UpdateCountdown);
		RemoveCountdown();
		super.OnGameEnd();
	}
	override void OnDelete(IEntity owner)
	{
		if (GetGame()) GetGame().GetCallqueue().Remove(UpdateCountdown);
		RemoveCountdown();
		super.OnDelete(owner);
	}
}

class MS_WarmupHUDSource : MS_MatchHUDSource
{
	protected MS_DeploymentStateComponent m_State;
	void MS_WarmupHUDSource(MS_DeploymentStateComponent state) { m_State = state; }
	override bool IsInitialized() { return m_State.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING; }
	override int GetMatchPhase() { return m_State.GetMatchPhase(); }
	override int GetMatchSequence() { return m_State.GetMatchSequence(); }
	override float GetSynchronizedTimeSeconds() { return m_State.GetSynchronizedTimeSeconds(); }
	override float GetDisplayedMatchSeconds(float now, out bool negative)
	{
		negative = false;
		return Math.Max(m_State.GetPhaseEndsAtSeconds() - now, 0);
	}
}
