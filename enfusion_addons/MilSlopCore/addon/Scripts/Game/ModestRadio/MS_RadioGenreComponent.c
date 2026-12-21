// The sound manager can defer Play until the interior query completes.
class MS_RadioAudioSource : SCR_AudioSource
{
	MOD_RadioGenreComponent m_Radio;

	override bool Play()
	{
		if (!m_Radio || !m_Radio.MS_SetPlaybackOffset(this))
			return false;

		return super.Play();
	}
}

modded class MOD_RadioGenreComponent
{
	// Modest AI Radio 1.0.35 declares lengths for these tracks that crash the game
	// when one plays to its end.
	static const ref array<string> MS_CRASHING_TRACKS = {"Echoes", "New Beginnings", "demo", "Pleasejuststay", "CallerConfesions5", "Competition",
		"Jokeoftheday1", "Jokeoftheday2", "Jokeoftheday6", "Jokeoftheday11", "Jokeoftheday16", "Jokeoftheday18", "Jokeoftheday32", "Jokeoftheday33"};

	protected WorldTimestamp m_MS_TrackStart;
	protected int m_MS_TrackOffsetMs;
	protected WorldTimestamp m_MS_BroadcastEnd;
	protected bool m_MS_StepBack;

	// The base component never registers for EOnInit, so its starting station and
	// volume never applied.
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode(owner))
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		m_Owner = owner;
		m_RplComponent = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_SoundManager = SCR_SoundManagerModule.GetInstance(owner.GetWorld());

		MOD_RadioGenreComponentClass prefabData = MOD_RadioGenreComponentClass.Cast(GetComponentData(owner));
		if (!prefabData)
			return;

		m_aGenreList = prefabData.m_aGenres;
		if (!m_aGenreList)
			m_aGenreList = new array<ref MOD_RadioGenreData>();
		EnsureTrackIndices();

		if (!IsAuthority())
			return;

		m_fVolumePercent = Math.Clamp(prefabData.m_fDefaultVolumePercent, VOLUME_MIN, VOLUME_MAX);
		// Start after the radio has registered for replication.
		GetGame().GetCallqueue().CallLater(MS_PlayDefault, 250, false, prefabData.m_iDefaultGenre);
	}

	// A default genre of -2 joins the live broadcast.
	protected void MS_PlayDefault(int genre)
	{
		if (genre == -2)
			PlayBroadcast();
		else if (IsGenreValid(genre))
			PlayGenre(genre);
	}

	override void EOnActivate(IEntity owner)
	{
		if (m_bBroadcastActive && IsAuthority())
			ConnectToBroadcastSystem();
		if (m_bBroadcastActive || HasActiveGenre())
			StartDistanceCheck();
	}

	override void EOnDeactivate(IEntity owner)
	{
		super.EOnDeactivate(owner);
		MS_StopLocalAudio();
	}

	// Replaces the base cleanup, which leaves queued calls behind and replicates a
	// stop from the radio being deleted.
	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(MS_PlayDefault);
		GetGame().GetCallqueue().Remove(TrackAdvanceStep);
		StopFavouriteLoop();
		DisconnectFromBroadcastSystem();
		MS_StopLocalAudio();
		StopDistanceCheck();
	}

	override bool PlayGenreInternal(int index, int resumeOffsetMs, bool isReplicated = false)
	{
		if (!IsAuthority() || IsBroadcastPlaying() || !IsGenreValid(index))
			return false;

		MOD_RadioGenreData genre = m_aGenreList[index];
		if (!genre || genre.m_sSoundProject.IsEmpty() || !genre.m_aSoundEvents || genre.m_aSoundEvents.IsEmpty())
			return false;

		EnsureTrackIndices();
		int track = m_aTrackIndices[index];
		if (track < 0 || track >= genre.m_aSoundEvents.Count())
			track = Math.RandomInt(0, genre.m_aSoundEvents.Count());
		if (genre.m_aSoundEvents[track].IsEmpty())
			return false;

		// Steps over the crashing tracks in the direction the listener moved.
		int count = GetGenreTrackCount(index);
		int step = 1;
		if (m_MS_StepBack)
			step = count - 1;
		for (int i = 0; i < count && MS_CRASHING_TRACKS.Contains(GetGenreTrackName(index, m_iCurrentBankIndex)); i++)
			m_iCurrentBankIndex = (m_iCurrentBankIndex + step) % count;
		if (MS_CRASHING_TRACKS.Contains(GetGenreTrackName(index, m_iCurrentBankIndex)))
			return false;

		WorldTimestamp start = ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp();
		int offset = Math.Max(0, resumeOffsetMs);
		MS_RpcDoPlayGenre(index, m_iCurrentBankIndex, track, start, offset, m_fVolumePercent);
		if (GetRadioRplId().IsValid())
			Rpc(MS_RpcDoPlayGenre, index, m_iCurrentBankIndex, track, start, offset, m_fVolumePercent);
		// The base track-advance timer shortens the track by this offset.
		m_iLastStartOffsetMs = offset;
		ScheduleTrackAdvanceFromCurrent();
		return true;
	}

	override bool PreviousTrack()
	{
		m_MS_StepBack = true;
		bool played = super.PreviousTrack();
		m_MS_StepBack = false;
		return played;
	}

	override bool SetVolumePercent(float newVolume, bool restartPlayback = true)
	{
		if (!IsAuthority())
			return false;
		float volume = Math.Clamp(newVolume, VOLUME_MIN, VOLUME_MAX);
		if (Math.AbsFloat(volume - m_fVolumePercent) < 0.01)
			return false;

		MS_RpcDoSetVolume(volume, restartPlayback);
		if (GetRadioRplId().IsValid())
			Rpc(MS_RpcDoSetVolume, volume, restartPlayback);
		return true;
	}

	override void StopPlayback(bool fadeOut = true, bool resetBankIndex = true, bool fromReplication = false)
	{
		if (!fromReplication && IsAuthority() && GetRadioRplId().IsValid())
			Rpc(MS_RpcDoStopGenre, fadeOut, resetBankIndex, m_bPaused, m_iPausedGenre, m_iPausedBankIndex, m_iPausedOffsetMs);

		GetGame().GetCallqueue().Remove(TrackAdvanceStep);
		m_bTrackAdvanceScheduled = false;
		SetTurntableAnimation(false);
		m_iActiveGenre = -1;
		m_iActiveTrack = -1;
		if (resetBankIndex)
			m_iCurrentBankIndex = 0;
		// The broadcast plays through the same sound.
		if (!m_bBroadcastActive)
		{
			MS_StopLocalAudio(fadeOut);
			StopDistanceCheck();
		}
	}

	override int GetCurrentTrackElapsedMs()
	{
		if (m_bBroadcastActive)
			return GetBroadcastOffsetMs();
		if (m_bPaused)
			return m_iPausedOffsetMs;
		if (!HasActiveGenre())
			return 0;

		int elapsed = m_MS_TrackOffsetMs + Math.Max(0, ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp().DiffMilliseconds(m_MS_TrackStart));
		int dur = GetCurrentTrackDurationMs();
		if (dur > 0 && elapsed > dur)
			elapsed = dur;
		return elapsed;
	}

	override protected bool PauseCurrentTrack()
	{
		if (!HasActiveGenre())
			return false;
		m_iPausedGenre = m_iActiveGenre;
		m_iPausedBankIndex = m_iCurrentBankIndex;
		m_iPausedOffsetMs = GetCurrentTrackElapsedMs();
		// Set before the stop so that it replicates the pause.
		m_bPaused = true;
		StopPlayback(false, false);
		return true;
	}

	override void Server_HandleMenuRequest(int command, int a = 0, int b = 0, int c = 0, float f = 0.0)
	{
		if (!Replication.IsServer())
			return;

		// The server pauses at its own clock position and ignores the client's offset.
		if (command == MOD_RADIO_REQ_PAUSE_AT_OFFSET)
		{
			PauseCurrentTrack();
			return;
		}
		// Drop a stale resume; the base would replay the last pause.
		if (command == MOD_RADIO_REQ_RESUME && !m_bPaused)
			return;
		// Stopping a paused track clears the pause on every machine.
		if (command == MOD_RADIO_REQ_STOP)
		{
			m_bSuppressAutoAdvance = false;
			m_bPaused = false;
			if (IsBroadcastPlaying())
				StopBroadcast();
			else
				StopPlayback(true);
			return;
		}
		super.Server_HandleMenuRequest(command, a, b, c, f);
	}

	// Server: registering with the broadcast system pushes its current segment.
	override void PlayBroadcast()
	{
		if (Replication.IsClient())
			return;

		if (HasActiveGenre())
			StopPlayback(true);
		m_bPaused = false;
		ConnectToBroadcastSystem();
		if (!m_bBroadcastActive)
		{
			PlayGenre(0);
			return;
		}
		MS_EnableRadioBroadcast(true);
	}

	override void StopBroadcast()
	{
		if (Replication.IsClient())
			return;

		if (GetRadioRplId().IsValid())
			Rpc(MS_RpcDoStopBroadcast);
		MS_RpcDoStopBroadcast();
		MS_EnableRadioBroadcast(false);
	}

	// Server: called by MOD_RadioBroadcastSystem on every segment change and tune-in.
	void MS_PushBroadcastSegment(int kind, int index, int track, WorldTimestamp end, int lengthMs)
	{
		if (!Replication.IsServer())
			return;

		MS_RpcDoPlayBroadcastSegment(kind, index, track, end, lengthMs);
		if (GetRadioRplId().IsValid())
			Rpc(MS_RpcDoPlayBroadcastSegment, kind, index, track, end, lengthMs);
	}

	override protected int GetBroadcastOffsetMs()
	{
		int remaining = m_MS_BroadcastEnd.DiffMilliseconds(ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp());
		return Math.ClampInt(m_iBroadcastSegLengthMs - remaining, 0, m_iBroadcastSegLengthMs);
	}

	protected void MS_EnableRadioBroadcast(bool enable)
	{
		RadioBroadcastComponent broadcast = RadioBroadcastComponent.Cast(GetOwner().FindComponent(RadioBroadcastComponent));
		if (broadcast)
			broadcast.EnableRadio(enable);
	}

	protected void MS_StopLocalAudio(bool fadeOut = false)
	{
		if (m_CurrentAudio)
			m_CurrentAudio.Terminate(fadeOut);
		m_CurrentAudio = null;
	}

	protected void MS_RestartLocalAudio()
	{
		MS_StopLocalAudio();
		CheckSoundDistance();
	}

	bool MS_SetPlaybackOffset(SCR_AudioSource audio)
	{
		if (audio != m_CurrentAudio)
			return false;

		int duration = GetCurrentTrackDurationMs();
		int elapsed = GetCurrentTrackElapsedMs();
		if (m_bBroadcastActive)
		{
			MOD_RadioBroadcastSystem station = MOD_RadioBroadcastSystem.GetInstance();
			if (station)
				elapsed = station.MS_LocalOffsetMs(m_MS_BroadcastEnd, elapsed, duration);
		}
		if (duration > 0 && elapsed >= duration)
			return false;

		audio.SetSignalValue(SIGNAL_OFFSET, elapsed);
		return true;
	}

	override protected void CheckSoundDistance()
	{
		if (RplSession.Mode() == RplMode.Dedicated || (!m_bBroadcastActive && !HasActiveGenre()))
			return;
		if (m_CurrentAudio)
		{
			if (m_CurrentAudio.m_InteriorRequestCallback)
				return;
			if (m_CurrentAudio.m_AudioHandle != AudioHandle.Invalid && !AudioSystem.IsSoundPlayed(m_CurrentAudio.m_AudioHandle))
				return;
			m_CurrentAudio = null;
		}

		int genreIndex = m_iActiveGenre;
		int eventIndex = m_iActiveTrack;
		int track = m_iCurrentBankIndex;
		if (m_bBroadcastActive)
		{
			genreIndex = m_iBroadcastIndex;
			eventIndex = 0;
			track = m_iBroadcastTrack;
		}
		if (!IsGenreValid(genreIndex))
			return;
		MOD_RadioGenreData genre = m_aGenreList[genreIndex];
		if (!genre || !genre.m_aSoundEvents || eventIndex < 0 || eventIndex >= genre.m_aSoundEvents.Count())
			return;

		IEntity owner = GetOwner();
		vector transform[4];
		owner.GetWorldTransform(transform);
		string soundEvent = genre.m_aSoundEvents[eventIndex];
		float distance = AudioSystem.IsAudible(genre.m_sSoundProject, soundEvent, transform[3]);
		if (distance < 0)
			return;

		SCR_AudioSourceConfiguration config = new SCR_AudioSourceConfiguration();
		config.m_sSoundProject = genre.m_sSoundProject;
		config.m_sSoundEventName = soundEvent;
		config.m_eFlags = EAudioSourceConfigurationFlag.FinishWhenEntityDestroyed;
		MS_RadioAudioSource audio = new MS_RadioAudioSource(config, transform);
		audio.m_Radio = this;
		m_CurrentAudio = audio;
		m_CurrentAudio.m_Owner = owner;
		m_CurrentAudio.SetSignalValue(SCR_AudioSource.DISTANCE_SINAL_NAME, distance);
		m_CurrentAudio.SetSignalValue(SIGNAL_TRACK_INDEX, track);
		ApplyVolumeSignals(m_CurrentAudio);
		if (!m_SoundManager)
			m_SoundManager = SCR_SoundManagerModule.GetInstance(owner.GetWorld());
		if (m_SoundManager)
			m_SoundManager.PlayAudioSource(m_CurrentAudio);
		else if (!m_CurrentAudio.Play())
			m_CurrentAudio = null;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void MS_RpcDoPlayGenre(int genreIndex, int bankIndex, int trackIndex, WorldTimestamp start, int offset, float volume)
	{
		if (!IsGenreValid(genreIndex))
			return;
		EnsureTrackIndices();
		m_aTrackIndices[genreIndex] = trackIndex;
		m_iActiveGenre = genreIndex;
		m_iCurrentBankIndex = bankIndex;
		m_iActiveTrack = trackIndex;
		m_MS_TrackStart = start;
		m_MS_TrackOffsetMs = offset;
		m_fVolumePercent = volume;
		m_bPaused = false;
		SetTurntableAnimation(true);
		MS_RestartLocalAudio();
		StartDistanceCheck();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void MS_RpcDoStopGenre(bool fadeOut, bool resetBankIndex, bool paused, int pausedGenre, int pausedBank, int pausedOffset)
	{
		m_bPaused = paused;
		m_iPausedGenre = pausedGenre;
		m_iPausedBankIndex = pausedBank;
		m_iPausedOffsetMs = pausedOffset;
		StopPlayback(fadeOut, resetBankIndex, true);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void MS_RpcDoSetVolume(float volume, bool restartPlayback)
	{
		m_fVolumePercent = volume;
		if (restartPlayback)
			MS_RestartLocalAudio();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void MS_RpcDoPlayBroadcastSegment(int kind, int index, int track, WorldTimestamp end, int lengthMs)
	{
		m_bPaused = false;
		m_bBroadcastActive = true;
		m_iLastBroadcastType = kind;
		m_iBroadcastIndex = index;
		m_iBroadcastTrack = track;
		m_MS_BroadcastEnd = end;
		m_iBroadcastSegLengthMs = lengthMs;
		SetTurntableAnimation(true);
		MS_RestartLocalAudio();
		StartDistanceCheck();
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void MS_RpcDoStopBroadcast()
	{
		MS_StopLocalAudio();
		m_bBroadcastActive = false;
		SetTurntableAnimation(false);
		DisconnectFromBroadcastSystem();
		StopDistanceCheck();
	}

	override bool RplSave(ScriptBitWriter writer)
	{
		writer.WriteInt(m_iActiveGenre);
		writer.WriteInt(m_iCurrentBankIndex);
		writer.WriteInt(m_iActiveTrack);
		writer.WriteFloat(m_fVolumePercent);
		writer.Write(m_MS_TrackStart, 64);
		writer.WriteInt(m_MS_TrackOffsetMs);
		writer.WriteInt(m_eMode);
		writer.WriteBool(m_bPaused);
		writer.WriteInt(m_iPausedGenre);
		writer.WriteInt(m_iPausedBankIndex);
		writer.WriteInt(m_iPausedOffsetMs);
		writer.WriteBool(m_bBroadcastActive);
		writer.WriteInt(m_iLastBroadcastType);
		writer.WriteInt(m_iBroadcastIndex);
		writer.WriteInt(m_iBroadcastTrack);
		writer.Write(m_MS_BroadcastEnd, 64);
		writer.WriteInt(m_iBroadcastSegLengthMs);
		return true;
	}

	override bool RplLoad(ScriptBitReader reader)
	{
		if (!reader.ReadInt(m_iActiveGenre)
			|| !reader.ReadInt(m_iCurrentBankIndex)
			|| !reader.ReadInt(m_iActiveTrack)
			|| !reader.ReadFloat(m_fVolumePercent)
			|| !reader.Read(m_MS_TrackStart, 64)
			|| !reader.ReadInt(m_MS_TrackOffsetMs)
			|| !reader.ReadInt(m_eMode)
			|| !reader.ReadBool(m_bPaused)
			|| !reader.ReadInt(m_iPausedGenre)
			|| !reader.ReadInt(m_iPausedBankIndex)
			|| !reader.ReadInt(m_iPausedOffsetMs)
			|| !reader.ReadBool(m_bBroadcastActive)
			|| !reader.ReadInt(m_iLastBroadcastType)
			|| !reader.ReadInt(m_iBroadcastIndex)
			|| !reader.ReadInt(m_iBroadcastTrack)
			|| !reader.Read(m_MS_BroadcastEnd, 64)
			|| !reader.ReadInt(m_iBroadcastSegLengthMs))
			return false;

		MS_StopLocalAudio();
		StopDistanceCheck();
		if (IsGenreValid(m_iActiveGenre))
		{
			EnsureTrackIndices();
			m_aTrackIndices[m_iActiveGenre] = m_iActiveTrack;
		}
		if (m_bBroadcastActive || HasActiveGenre())
		{
			SetTurntableAnimation(true);
			StartDistanceCheck();
		}
		return true;
	}
}
