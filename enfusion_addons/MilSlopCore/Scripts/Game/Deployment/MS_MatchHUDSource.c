// Shared clock and result presentation. Modes supply wording, not winner identities.
class MS_MatchHUDSource
{
	bool IsInitialized() { return false; }
	int GetMatchPhase() { return MS_EMatchPhase.MS_MATCH_PHASE_INVALID; }
	int GetMatchSequence() { return 0; }
	float GetSynchronizedTimeSeconds() { return -1; }
	float GetDisplayedMatchSeconds(float now, out bool negative) { negative = false; return 0; }
	bool TryGetResultCaption(out string caption) { caption = ""; return false; }
	string GetResultLabels() { return ""; }
	string GetResultDetail() { return ""; }
	ResourceName GetResultLayout() { return MS_ScreenText.DEFAULT_LAYOUT; }
	void ResetResultCaption() {}
	string GetMatchPhaseName(int phase) { return typename.EnumToString(MS_EMatchPhase, phase); }
}
