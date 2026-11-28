// Optional team-score presentation, independent of the shared clock and messages.
class MS_TeamScoreHUDSource
{
	bool HasRequiredTeamDisplayMetadata() { return false; }
	int GetTeamDisplayMetadataRevision() { return 0; }
	int GetRoundTeamCount() { return 0; }
	void BuildScoreboardRows(notnull array<ref MS_ScoreboardRow> rows) { rows.Clear(); }
	string FormatDisplayScore(float score, string teamName) { return Math.Round(score).ToString(); }
}
