// The server advances the live broadcast on its call queue and sends each segment
// with its end time on the replicated server clock.
modded class MOD_RadioBroadcastSystem
{
	protected WorldTimestamp m_MS_SegmentEnd;
	protected WorldTimestamp m_MS_LocalSegmentEnd;
	protected int m_MS_LocalStartMs;

	// The server clock can jump or slow down while the audio keeps playing.
	// Anchor each segment once, when the first local radio starts it.
	int MS_LocalOffsetMs(WorldTimestamp end, int serverOffsetMs, int lengthMs)
	{
		if (serverOffsetMs >= lengthMs || end.Less(m_MS_LocalSegmentEnd))
			return lengthMs;

		int now = System.GetTickCount();
		if (end.Greater(m_MS_LocalSegmentEnd))
		{
			m_MS_LocalSegmentEnd = end;
			m_MS_LocalStartMs = now - serverOffsetMs;
		}
		return now - m_MS_LocalStartMs;
	}

	// Drops the base's frame point so its OnUpdate never runs.
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		outInfo.SetAbstract(false);
	}

	override event protected void OnStopped()
	{
		GetGame().GetCallqueue().Remove(MS_AdvanceSegment);
	}

	override void RegisterRadio(MOD_RadioGenreComponent radio)
	{
		if (!Replication.IsServer() || !radio)
			return;

		IEntity owner = radio.GetOwner();
		if (!owner)
			return;

		if (m_iSegLengthMs == 0)
		{
			radio.FillBroadcastMusicList(m_aMusicGenre, m_aMusicTrack, m_aMusicDur);
			radio.FillBroadcastDjList(m_aDjGenre, m_aDjTrack, m_aDjDur);
			MS_DropTracks(radio, m_aMusicGenre, m_aMusicTrack, m_aMusicDur);
			MS_DropTracks(radio, m_aDjGenre, m_aDjTrack, m_aDjDur);
			m_iCurKind = 1;
			MS_PickSegment(true);
		}

		if (m_iSegLengthMs > 0)
		{
			m_mListeners.Set(owner.GetID(), radio);
			radio.MS_PushBroadcastSegment(m_iCurKind, m_iCurA, m_iCurB, m_MS_SegmentEnd, m_iSegLengthMs);
		}
	}

	// Drops the crashing tracks, and the Joke of the day clips and station jingle
	// named in Modest AI Radio's DJ.conf.
	protected void MS_DropTracks(MOD_RadioGenreComponent radio, array<int> genres, array<int> tracks, array<int> durations)
	{
		for (int i = durations.Count() - 1; i >= 0; i--)
		{
			string trackName = radio.GetGenreTrackName(genres[i], tracks[i]);
			if (trackName.StartsWith("Jokeoftheday") || trackName == "ModestAIRadio" || MOD_RadioGenreComponent.MS_CRASHING_TRACKS.Contains(trackName))
			{
				genres.Remove(i);
				tracks.Remove(i);
				durations.Remove(i);
			}
		}
	}

	protected void MS_AdvanceSegment()
	{
		m_iCurKind = 1 - m_iCurKind;
		MS_PickSegment();
		foreach (EntityID id, MOD_RadioGenreComponent radio : m_mListeners)
		{
			if (radio)
				radio.MS_PushBroadcastSegment(m_iCurKind, m_iCurA, m_iCurB, m_MS_SegmentEnd, m_iSegLengthMs);
		}
	}

	// Kind 0 is DJ and 1 is music; a kind without tracks yields to the other. The
	// first tune-in lands partway through its segment, like an always-on station.
	protected void MS_PickSegment(bool tuneIn = false)
	{
		if ((m_iCurKind == 0 || m_aMusicDur.IsEmpty()) && !m_aDjDur.IsEmpty())
		{
			m_iCurKind = 0;
			int di = Math.RandomInt(0, m_aDjDur.Count());
			m_iCurA = m_aDjGenre[di];
			m_iCurB = m_aDjTrack[di];
			m_iSegLengthMs = m_aDjDur[di];
		}
		else
		{
			m_iCurKind = 1;
			if (m_aMusicDur.IsEmpty())
			{
				m_iSegLengthMs = 0;
				return;
			}
			int mi = Math.RandomInt(0, m_aMusicDur.Count());
			m_iCurA = m_aMusicGenre[mi];
			m_iCurB = m_aMusicTrack[mi];
			m_iSegLengthMs = m_aMusicDur[mi];
		}

		int remaining = m_iSegLengthMs;
		// Math.RandomInt returns negative values for ranges this large.
		if (tuneIn && remaining > 2000)
			remaining -= Math.RandomFloat(0, remaining - 1000);
		m_MS_SegmentEnd = ChimeraWorld.CastFrom(GetGame().GetWorld()).GetServerTimestamp().PlusMilliseconds(remaining);
		GetGame().GetCallqueue().CallLater(MS_AdvanceSegment, remaining, false);
	}
}
