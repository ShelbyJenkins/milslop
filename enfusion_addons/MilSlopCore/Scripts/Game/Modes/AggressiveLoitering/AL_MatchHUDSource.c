// AL supplies its state to the shared presenter; it owns no widget rendering.
class AL_MatchHUDSource : MS_MatchHUDSource
{
	protected AL_TeamScoreComponent m_Score;
	protected static const int AL_RESULT_RETRY_MS = 250;
	protected string m_sMissingResultMetadataTeam;
	protected int m_iResultTextSequence = -1;
	protected int m_iResultTextMetadataRevision = -1;
	protected string m_sResultTextWinningTeam;
	protected bool m_bResultTextDraw;
	protected bool m_bResultTextReady;
	protected string m_sResultTextCaption;
	protected float m_fResultMetadataRetryAtMs;

	void AL_MatchHUDSource(AL_TeamScoreComponent score) { m_Score = score; }
	override bool IsInitialized() { return m_Score.IsInitialized(); }
	override int GetMatchPhase() { return m_Score.GetMatchPhase(); }
	override int GetMatchSequence() { return m_Score.GetMatchSequence(); }
	override float GetSynchronizedTimeSeconds() { return m_Score.GetSynchronizedTimeSeconds(); }
	override float GetDisplayedMatchSeconds(float now, out bool negative) { return m_Score.GetDisplayedMatchSeconds(now, negative); }
	override string GetResultDetail() { return m_Score.GetResultDetail(); }
	override string GetMatchPhaseName(int phase) { return m_Score.GetMatchPhaseName(phase); }

	override bool TryGetResultCaption(out string caption)
	{
		caption = "";
		int sequence = m_Score.GetMatchSequence();
		int metadataRevision = m_Score.GetTeamDisplayMetadataRevision();
		string winningTeam = m_Score.GetWinningTeam();
		bool draw = m_Score.IsMatchDraw();
		if (sequence != m_iResultTextSequence
			|| metadataRevision != m_iResultTextMetadataRevision
			|| winningTeam != m_sResultTextWinningTeam
			|| draw != m_bResultTextDraw)
		{
			m_iResultTextSequence = sequence;
			m_iResultTextMetadataRevision = metadataRevision;
			m_sResultTextWinningTeam = winningTeam;
			m_bResultTextDraw = draw;
			m_bResultTextReady = false;
			m_fResultMetadataRetryAtMs = 0;
		}
		if (m_bResultTextReady)
		{
			caption = m_sResultTextCaption;
			return true;
		}

		// A partially received display snapshot may become ready without another
		// metadata revision. Retry unresolved captions on the startup interval;
		// successful captions need only the cheap revision check above.
		float nowMs = System.GetTickCount();
		if (nowMs < m_fResultMetadataRetryAtMs)
			return false;

		caption = "DRAW";
		if (!draw)
		{
			string winnerName = m_Score.GetTeamDisplayName(winningTeam);
			if (winnerName.IsEmpty())
			{
				m_fResultMetadataRetryAtMs = nowMs + AL_RESULT_RETRY_MS;
				if (m_sMissingResultMetadataTeam != winningTeam)
				{
					m_sMissingResultMetadataTeam = winningTeam;
					PrintFormat(
						"AL_UI event=result_waiting reason=winner_display_metadata_unavailable teamKey=%1",
						winningTeam,
						level: LogLevel.ERROR
					);
				}
				return false;
			}
			caption = string.Format("%1 WINS", winnerName);
		}
		m_sResultTextCaption = caption;
		m_sMissingResultMetadataTeam = "";
		m_bResultTextReady = true;
		return true;
	}

	override void ResetResultCaption()
	{
		m_iResultTextSequence = -1;
		m_iResultTextMetadataRevision = -1;
		m_sResultTextWinningTeam = "";
		m_bResultTextDraw = false;
		m_bResultTextReady = false;
		m_sResultTextCaption = "";
		m_sMissingResultMetadataTeam = "";
		m_fResultMetadataRetryAtMs = 0;
	}
}

class AL_TeamScoreHUDSource : MS_TeamScoreHUDSource
{
	protected AL_TeamScoreComponent m_Score;
	void AL_TeamScoreHUDSource(AL_TeamScoreComponent score) { m_Score = score; }
	override bool HasRequiredTeamDisplayMetadata() { return m_Score.HasRequiredTeamDisplayMetadata(); }
	override int GetTeamDisplayMetadataRevision() { return m_Score.GetTeamDisplayMetadataRevision(); }
	override int GetRoundTeamCount() { return m_Score.GetRoundTeamCount(); }
	override void BuildScoreboardRows(notnull array<ref MS_ScoreboardRow> rows) { m_Score.BuildScoreboardRows(rows); }
	override string FormatDisplayScore(float score, string teamName) { return m_Score.FormatDisplayScore(score, teamName); }
}
