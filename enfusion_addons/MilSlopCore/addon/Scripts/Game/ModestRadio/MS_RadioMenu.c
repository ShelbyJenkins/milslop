// The menu shows the radio's replicated pause, so every client sees the same paused
// track, and volume changes keep the track at its server-clock position.
modded class MOD_RadioMenu
{
	override protected void UpdateNowPlaying(float tDelta)
	{
		if (m_Radio)
		{
			m_bMenuPaused = m_Radio.IsPaused();
			if (m_bMenuPaused)
			{
				m_iPlayGenre = m_Radio.GetNowPlayingGenre();
				m_iPlayTrack = m_Radio.GetActiveTrackIndex();
				m_iPauseOffsetMs = m_Radio.GetCurrentTrackElapsedMs();
			}
		}
		super.UpdateNowPlaying(tDelta);
	}

	override protected void AdjustVolume(int delta)
	{
		if (m_fVolumeCache < 0)
			m_fVolumeCache = m_Radio.GetVolumePercent();
		m_fVolumeCache = Math.Clamp(m_fVolumeCache + delta, 0, 100);
		UpdateVolumeLabel(m_fVolumeCache);
		m_Radio.AskSetVolume(m_fVolumeCache);
	}
}
