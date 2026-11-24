class CBM_DeckPosePacket
{
	WorldTimestamp Stamp;
	ref array<float> Ship;
	ref CBM_DeckPose Deck;
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Smooths client ships with precise server poses, including the captain's view.")]
class CBM_ShipPlaybackComponentClass : ScriptComponentClass
{
}

//! Native pose quantization causes visible jumps at the ends of a long hull.
//! Clients interpolate precise server poses after native network placement.
//! A bounded clock correction keeps playback aligned without turning network jitter into motion.
//! Native driver simulation supplies controls; displayed motion follows the server's collision response.
class CBM_ShipPlaybackComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Use precise server poses on clients, including the captain. Disable for native predicted motion and playback.")]
	protected bool m_bExact;

	[Attribute("0.033333333", UIWidgets.Slider, "Seconds between precise server pose broadcasts; rapid deck-relative motion temporarily uses 0.016 seconds.", "0.016 0.2 0.001")]
	protected float m_fSendSeconds;

	[Attribute("0.002", UIWidgets.Slider, "Maximum corner displacement in metres for reusing a deck-relative pose. Zero sends every body pose.", "0 0.01 0.001")]
	protected float m_fDeckPoseTolerance;

	protected ref CBM_DeckPose m_SendReference;
	protected ref CBM_DeckPose m_NextReference;
	protected float m_fSinceReference;
	protected int m_iReference;
	protected ref array<ref CBM_DeckPose> m_aReferences = {};
	protected ref array<ref CBM_DeckPosePacket> m_aPending = {};

	static const int MAX_POSES = 64;
	static const float LAG_SMOOTH_SECONDS = 2;
	//! Clock correction timescale and ordinary jitter's extra motion limit in m/s.
	static const float CLOSE_SECONDS = 5;
	static const float SLIP_SPEED = 0.002;
	static const float WARMUP_SECONDS = 5;
	//! Native frame delta is capped here; hitches use wall-clock elapsed time.
	static const float HITCH_MS = 99;
	//! Native timing alignment tolerance and required duration.
	static const float RECOVERY_ALIGN_MS = 50;
	static const float RECOVERY_ALIGN_SECONDS = 0.25;
	static const float MAX_RECOVERY_RATE = 0.1;
	//! Accept a new native lag estimate after prolonged frame-stall recovery.
	static const float RECOVERY_TIMEOUT_SECONDS = 5;
	//! Initial delay until motion can identify the native playback time.
	static const float FIRST_DELAY_MS = 180;
	//! Reject motion too slow to estimate time from quantized network positions.
	static const float MIN_MATCH_SPEED = 0.1;
	static const float MATCH_OFF_TRACK_METRES = 0.05;
	//! Keep float timestamps precise during long sessions.
	static const float REBASE_MS = 600000;

	protected static ref array<CBM_ShipPlaybackComponent> s_aShips;

	protected RplComponent m_Replication;
	protected CBM_FlightDeckComponent m_Deck;
	protected CBM_FloodingComponent m_Flooding;
	protected ChimeraWorld m_World;
	protected float m_fSinceSend;
	//! Sorted timestamps relative to m_Base; four quaternion floats per pose.
	protected WorldTimestamp m_Base;
	protected bool m_bBased;
	protected ref array<float> m_aTimes = {};
	protected ref array<vector> m_aPositions = {};
	protected ref array<float> m_aRotations = {};
	protected ref array<ref CBM_DeckPose> m_aDeckPoses = {};
	//! Playback time in ms relative to m_Base.
	protected float m_fPlayback;
	//! This frame's time input, before clock correction or clamping to available poses.
	protected float m_fClockStep;
	protected int m_iLastTick;
	protected bool m_bClockRecovering;
	protected float m_fRecoveryAlignedSeconds;
	protected float m_fRecoverySeconds;
	protected float m_fNextMoment;
	protected bool m_bAwaitingPose;
	protected bool m_bPlaying;
	protected float m_fPlayedSeconds;
	//! Difference from predicted server time, in ms.
	protected float m_fLag;
	protected bool m_bLagKnown;
	protected float m_fLagRead;
	protected bool m_bLagRead;
	protected bool m_bLagGuessed;
	//! Distinguishes new native placement from our preceding frame's pose.
	protected vector m_vWritten[4];
	protected float m_fWrittenMoment;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		m_Replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Deck = CBM_FlightDeckComponent.Cast(owner.FindComponent(CBM_FlightDeckComponent));
		m_Flooding = CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
		World world = owner.GetWorld();
		m_World = ChimeraWorld.CastFrom(world);
		if (!m_bExact) return;
		if (!m_Replication || !owner.FindComponent(NwkMovementComponent) || !HasWorldSystem(world))
		{
			Print(string.Format("CBM_PLAYBACK event=setup_missing ship=%1 replication=%2 network_movement=%3 world=%4: the ship needs an RplComponent and a NwkMovementComponent, and the world's systems config FireDamageSystem, at whose points the poses are sent and drawn", owner.GetName(), m_Replication != null, owner.FindComponent(NwkMovementComponent) != null, m_World != null), LogLevel.ERROR);
			m_bExact = false;
			return;
		}

		if (!s_aShips)
			s_aShips = {};

		s_aShips.Insert(this);
	}

	static bool HasWorldSystem(World world)
	{
		return world && ChimeraWorld.CastFrom(world) && world.FindSystem(FireDamageSystem);
	}

	static void SendAll(World world, float timeSlice)
	{
		if (!s_aShips)
			return;

		foreach (CBM_ShipPlaybackComponent ship : s_aShips)
		{
			if (ship && ship.GetOwner() && ship.GetOwner().GetWorld() == world)
				ship.Send(ship.GetOwner(), timeSlice);
		}
	}

	static void PlayAll(World world, float timeSlice)
	{
		if (!s_aShips)
			return;

		foreach (CBM_ShipPlaybackComponent ship : s_aShips)
		{
			if (ship && ship.GetOwner() && ship.GetOwner().GetWorld() == world)
				ship.Play(ship.GetOwner(), timeSlice);
		}
	}

	static void FinishOwnerPlayback(World world)
	{
		if (!s_aShips)
			return;
		foreach (CBM_ShipPlaybackComponent ship : s_aShips)
		{
			if (ship && ship.GetOwner() && ship.m_bExact && ship.m_bPlaying && !ship.IsWreckSettled() && ship.GetOwner().GetWorld() == world && ship.m_Replication.IsOwnerProxy())
				ship.WritePose(ship.GetOwner());
		}
	}

	protected void Send(IEntity owner, float timeSlice)
	{
		if (!m_bExact || IsWreckSettled() || m_Replication.Role() != RplRole.Authority)
			return;

		m_fSinceReference += timeSlice;
		m_fSinceSend += timeSlice;
		float interval = m_fSendSeconds;
		if (interval > 0.016 && m_Deck && m_Deck.NeedsFastPoses())
			interval = 0.016;
		if (m_fSinceSend < interval)
			return;

		// A hitch sends one pose, not the ones it missed.
		m_fSinceSend = Math.Min(m_fSinceSend - interval, interval);
		vector transform[4];
		owner.GetWorldTransform(transform);
		array<float> pose = {};
		PackPose(transform, pose);
		bool refresh = !m_SendReference || m_fSinceReference >= 1;
		CBM_DeckPose anchor = m_SendReference;
		if (refresh)
			anchor = null;
		CBM_DeckPose deck = new CBM_DeckPose();
		if (m_Deck)
			m_Deck.CaptureDeckPose(transform, deck, anchor, m_fDeckPoseTolerance);
		if (refresh)
		{
			m_fSinceReference = 0;
			// Announce one interval ahead, leaving time for reliable retransmission before use.
			m_SendReference = m_NextReference;
			m_NextReference = deck;
			deck.Reference = ++m_iReference;
			Rpc(RpcDo_Reference, deck.Reference, deck.Ids, deck.Places);
			if (!m_SendReference)
				m_SendReference = deck;
			deck = new CBM_DeckPose();
			if (m_Deck)
				m_Deck.CaptureDeckPose(transform, deck, m_SendReference, m_fDeckPoseTolerance);
		}
		Rpc(RpcDo_Pose, m_World.GetServerTimestamp(), pose, m_SendReference.Reference, deck.Ids, deck.Updates, deck.Places, deck.Weights);
	}

	//! Reliable references make each small pose packet independent of preceding unreliable packets.
	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_Reference(int version, array<RplId> ids, array<float> places)
	{
		if (!m_bExact || IsWreckSettled() || !m_Replication || !m_Replication.IsProxy() || !ids || !places || places.Count() != ids.Count() * 7)
			return;
		CBM_DeckPose anchor = new CBM_DeckPose();
		anchor.Reference = version;
		anchor.Ids = ids;
		anchor.Places = places;
		int slot = m_aReferences.Count();
		while (slot > 0 && m_aReferences[slot - 1].Reference > version)
			slot--;
		m_aReferences.InsertAt(anchor, slot);
		while (m_aReferences.Count() > 4)
			m_aReferences.RemoveOrdered(0);
		for (int index = m_aPending.Count() - 1; index >= 0; index--)
		{
			CBM_DeckPosePacket packet = m_aPending[index];
			if (packet.Deck.Reference != version)
				continue;
			ReceivePose(packet, anchor);
			m_aPending.RemoveOrdered(index);
		}
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Broadcast)]
	protected void RpcDo_Pose(WorldTimestamp stamp, array<float> pose, int version, array<RplId> ids, array<int> updates, array<float> places, array<float> weights)
	{
		if (!m_bExact || IsWreckSettled() || !m_Replication || !m_Replication.IsProxy() || !pose || pose.Count() != 7 || !ids || !updates || !places || places.Count() != updates.Count() * 7 || !weights || weights.Count() != ids.Count())
			return;
		CBM_DeckPosePacket packet = new CBM_DeckPosePacket();
		packet.Stamp = stamp;
		packet.Ship = pose;
		packet.Deck = new CBM_DeckPose();
		packet.Deck.Reference = version;
		packet.Deck.Ids = ids;
		packet.Deck.Updates = updates;
		packet.Deck.Places = places;
		packet.Deck.Weights = weights;
		foreach (CBM_DeckPose anchor : m_aReferences)
		{
			if (anchor.Reference != version)
				continue;
			ReceivePose(packet, anchor);
			return;
		}
		// References and poses use different channels; either can arrive first, including on late join.
		m_aPending.Insert(packet);
		while (m_aPending.Count() > MAX_POSES)
			m_aPending.RemoveOrdered(0);
	}

	protected void ReceivePose(CBM_DeckPosePacket packet, CBM_DeckPose anchor)
	{
		array<float> places = {};
		int update;
		foreach (int index, RplId id : packet.Deck.Ids)
		{
			int source = anchor.Ids.Find(id);
			array<float> values = anchor.Places;
			if (update < packet.Deck.Updates.Count() && packet.Deck.Updates[update] == index)
			{
				source = update++;
				values = packet.Deck.Places;
			}
			if (source < 0)
				return;
			for (int part = 0; part < 7; part++)
				places.Insert(values[source * 7 + part]);
		}
		if (update != packet.Deck.Updates.Count())
			return;
		WorldTimestamp stamp = packet.Stamp;
		array<float> pose = packet.Ship;
		array<RplId> ids = packet.Deck.Ids;

		if (!m_bBased)
		{
			m_Base = stamp;
			m_bBased = true;
		}

		// Poses may arrive out of order; each takes its place by time, and one already held is dropped.
		float time = stamp.DiffMilliseconds(m_Base);
		int index = m_aTimes.Count();
		while (index > 0 && m_aTimes[index - 1] >= time)
		{
			if (m_aTimes[index - 1] == time)
				return;

			index--;
		}

		m_aTimes.InsertAt(time, index);
		m_aPositions.InsertAt(Vector(pose[0], pose[1], pose[2]), index);
		CBM_DeckPose deck = new CBM_DeckPose();
		deck.Ids = ids;
		deck.Places = places;
		deck.Weights = packet.Deck.Weights;
		m_aDeckPoses.InsertAt(deck, index);
		for (int part = 6; part >= 3; part--)
			m_aRotations.InsertAt(pose[part], index * 4);
		while (m_aTimes.Count() > MAX_POSES)
		{
			m_aTimes.RemoveOrdered(0);
			m_aPositions.RemoveOrdered(0);
			m_aDeckPoses.RemoveOrdered(0);
			for (int part = 0; part < 4; part++)
			{
				m_aRotations.RemoveOrdered(0);
			}
		}
	}

	protected void Play(IEntity owner, float timeSlice)
	{
		if (!m_bExact || IsWreckSettled() || !m_Replication.IsProxy())
		{
			ResetPlayback();
			return;
		}

		if (m_aTimes.Count() < 2)
			return;

		Rebase();
		vector placed[4];
		owner.GetWorldTransform(placed);
		float now = m_World.GetServerTimestamp().DiffMilliseconds(m_Base);
		// Until the engine's moment is read, the guess follows the newest pose: the server's time as a
		// client first predicts it settles over its first seconds.
		float guess = now - m_aTimes[m_aTimes.Count() - 1] + FIRST_DELAY_MS;
		if (!m_bLagGuessed)
		{
			m_fLag = guess;
			m_bLagGuessed = true;
		}
		else if (!m_bLagKnown)
		{
			m_fLag += (guess - m_fLag) * (1 - Math.Pow(Math.E, -timeSlice / LAG_SMOOTH_SECONDS));
		}

		// The clock runs on the frame's own time, which is smooth; the server's time as the client
		// predicts it speeds up, slows down and jumps. A stall can occur after the engine samples
		// its frame delta; use elapsed time throughout recovery, including the delayed capped frame.
		float step = timeSlice * 1000;
		int tick = System.GetTickCount();
		float elapsed = tick - m_iLastTick;
		if (m_bPlaying && elapsed >= HITCH_MS)
		{
			m_bClockRecovering = true;
			m_fRecoveryAlignedSeconds = 0;
			m_fRecoverySeconds = 0;
			Print(string.Format("CBM_PLAYBACK event=frame_hitch ship=%1 elapsed_ms=%2", owner.GetName(), elapsed.ToString(-1, 1)), LogLevel.NORMAL);
		}
		if (m_bPlaying && m_bClockRecovering)
			step = elapsed;

		m_fClockStep = step;
		m_iLastTick = tick;
		m_fNextMoment = m_fPlayback + step;
		// Fresh exact poses can arrive while GetServerTimestamp still reports the pre-stall time.
		// Later the native copy also catches up in steps. Neither is permission to rewind the ship.
		// Keep the elapsed-time clock and rebase its lag on each recovering frame until the native
		// playback agrees with it again. Do not smooth these temporary readings into the old lag.
		if (m_bClockRecovering)
		{
			m_fRecoverySeconds += timeSlice;
			m_fLag = now - m_fNextMoment;
		}

		m_bLagRead = false;
		if (!m_bPlaying || !IsWritten(placed))
			ReadEngineLag(placed[3], now, timeSlice);
		else if (m_bClockRecovering)
			m_fRecoveryAlignedSeconds = 0;

		float target = now - m_fLag;
		// Loading hitches must not exhaust warmup before native timing has recovered.
		if (!m_bPlaying || (m_bClockRecovering && m_fPlayedSeconds < WARMUP_SECONDS))
			m_fPlayedSeconds = 0;

		m_fPlayedSeconds += step / 1000;
		float off = target - m_fPlayback - step;
		if (!m_bClockRecovering && Math.AbsFloat(off) <= RECOVERY_ALIGN_MS)
			m_fRecoverySeconds = 0;
		if (!m_bPlaying || m_fPlayedSeconds < WARMUP_SECONDS)
		{
			m_fPlayback = target;
		}
		else
		{
			// Only frame-stall recovery may exceed the ordinary jitter's slip limit.
			float slew = step * Math.Min(1, SLIP_SPEED / Math.Max(TrackSpeed(), 0.001));
			if (m_fRecoverySeconds > 0)
			{
				float recovery = Math.Max(0, Math.AbsFloat(off) - RECOVERY_ALIGN_MS) / (CLOSE_SECONDS * 1000);
				slew = Math.Max(slew, step * Math.Min(MAX_RECOVERY_RATE, recovery));
			}
			m_fPlayback += step + Math.Clamp(off * step / (CLOSE_SECONDS * 1000), -slew, slew);
		}

		m_bPlaying = true;
		// A server stall can consume the interpolation buffer. Do not invent future cargo motion;
		// retain the requested moment in case queued poses arrive before this frame's physics.
		m_fNextMoment = m_fPlayback;
		m_bAwaitingPose = m_fPlayback > m_aTimes[m_aTimes.Count() - 1];
		m_fPlayback = Math.Min(m_fPlayback, m_aTimes[m_aTimes.Count() - 1]);
		WritePose(owner);
	}

	//! Discard the track when playback is disabled or this machine becomes authoritative.
	protected void ResetPlayback()
	{
		if (m_bPlaying && m_Deck)
			m_Deck.ResetDeckPlayback();
		m_aTimes.Clear();
		m_aPositions.Clear();
		m_aRotations.Clear();
		m_aDeckPoses.Clear();
		m_aReferences.Clear();
		m_aPending.Clear();
		m_bBased = false;
		m_bPlaying = false;
		m_bClockRecovering = false;
		m_fRecoverySeconds = 0;
		m_fWrittenMoment = 0;
		m_bAwaitingPose = false;
		m_bLagGuessed = false;
		m_bLagKnown = false;
		m_bLagRead = false;
	}

	//! Queued RPCs can arrive after FRAME; finish the same moment before physics, without advancing twice.
	static bool FinishRecoveryAll(World world)
	{
		bool changed;
		if (!s_aShips)
			return false;

		foreach (CBM_ShipPlaybackComponent ship : s_aShips)
		{
			if (!ship || !ship.GetOwner() || ship.GetOwner().GetWorld() != world || !ship.m_bPlaying || !ship.m_bAwaitingPose)
				continue;

			// Authority may have changed while the queued replication messages were delivered.
			if (ship.IsWreckSettled() || !ship.m_Replication.IsProxy())
			{
				ship.ResetPlayback();
				continue;
			}

			if (ship.m_aTimes[ship.m_aTimes.Count() - 1] < ship.m_fNextMoment)
				continue;

			ship.m_fPlayback = ship.m_fNextMoment;
			ship.WritePose(ship.GetOwner());
			ship.m_bAwaitingPose = false;
			changed = true;
			if (ship.m_bClockRecovering)
				Print("CBM_PLAYBACK event=pose_recovered", LogLevel.NORMAL);
		}
		return changed;
	}

	protected void WritePose(IEntity owner)
	{
		vector transform[4];
		PoseAt(m_fPlayback, transform);
		float moment = Math.Clamp(m_fPlayback, m_aTimes[0], m_aTimes[m_aTimes.Count() - 1]);
		float advanced = moment - m_fWrittenMoment;
		if (m_Deck)
			m_Deck.CarryOwnerPlayback(m_vWritten, transform, advanced, m_fRecoverySeconds > 0);
		m_fWrittenMoment = moment;
		owner.SetWorldTransform(transform);
		owner.Update();
		for (int row = 0; row < 4; row++)
		{
			m_vWritten[row] = transform[row];
		}
	}

	//! Match horizontal native placement to the precise track, then smooth the inferred lag.
	protected void ReadEngineLag(vector place, float now, float timeSlice)
	{
		m_bLagRead = false;
		float bestOff = MATCH_OFF_TRACK_METRES;
		float moment;
		bool found;
		for (int index = 0; index + 1 < m_aTimes.Count(); index++)
		{
			vector from = m_aPositions[index];
			vector to = m_aPositions[index + 1];
			float span = m_aTimes[index + 1] - m_aTimes[index];
			float dx = to[0] - from[0];
			float dz = to[2] - from[2];
			float lengthSq = dx * dx + dz * dz;
			if (span <= 0 || lengthSq * 1000000 < MIN_MATCH_SPEED * MIN_MATCH_SPEED * span * span)
				continue;

			float share = Math.Clamp(((place[0] - from[0]) * dx + (place[2] - from[2]) * dz) / lengthSq, 0, 1);
			float offX = from[0] + dx * share - place[0];
			float offZ = from[2] + dz * share - place[2];
			float off = Math.Sqrt(offX * offX + offZ * offZ);
			if (off < bestOff)
			{
				bestOff = off;
				moment = m_aTimes[index] + span * share;
				found = true;
			}
		}

		if (!found)
		{
			m_fRecoveryAlignedSeconds = 0;
			return;
		}

		// The first readings, as the ship starts to move, run short of the rest, so even they only
		// draw the lag toward them.
		float lag = now - moment;
		m_fLagRead = lag;
		m_bLagRead = true;
		if (m_bClockRecovering)
		{
			if (Math.AbsFloat(moment - m_fNextMoment) > RECOVERY_ALIGN_MS)
				m_fRecoveryAlignedSeconds = 0;
			else
				m_fRecoveryAlignedSeconds += timeSlice;

			if (m_fRecoveryAlignedSeconds < RECOVERY_ALIGN_SECONDS)
			{
				if (m_fRecoverySeconds < RECOVERY_TIMEOUT_SECONDS)
					return;

				m_fLag = lag;
				Print(string.Format("CBM_PLAYBACK event=recovery_timeout ship=%1 difference_ms=%2", GetOwner().GetName(), (moment - m_fNextMoment).ToString(-1, 1)), LogLevel.NORMAL);
			}

			m_bClockRecovering = false;
			if (m_fPlayedSeconds < WARMUP_SECONDS)
				m_fLag = lag;
			Print(string.Format("CBM_PLAYBACK event=clock_recovered ship=%1 difference_ms=%2", GetOwner().GetName(), (moment - m_fNextMoment).ToString(-1, 1)), LogLevel.NORMAL);
		}

		m_bLagKnown = true;
		m_fLag += (lag - m_fLag) * (1 - Math.Pow(Math.E, -timeSlice / LAG_SMOOTH_SECONDS));
	}

	//! Interpolate available poses and hold at the ends of the track.
	protected void PoseAt(float moment, out vector transform[4])
	{
		int last = m_aTimes.Count() - 1;
		int index;
		float share;
		if (moment >= m_aTimes[last])
		{
			index = last - 1;
			share = 1;
		}
		else if (moment > m_aTimes[0])
		{
			while (index + 1 < last && m_aTimes[index + 1] <= moment)
			{
				index++;
			}

			share = (moment - m_aTimes[index]) / (m_aTimes[index + 1] - m_aTimes[index]);
		}
		if (m_Deck)
			m_Deck.PlayDeckPose(m_aDeckPoses[index], m_aDeckPoses[index + 1], share, (m_aTimes[index + 1] - m_aTimes[index]) / 1000);

		vector from = m_aPositions[index];
		vector to = m_aPositions[index + 1];
		transform[3] = from + (to - from) * share;

		float start[4];
		float end[4];
		for (int part = 0; part < 4; part++)
		{
			start[part] = m_aRotations[index * 4 + part];
			end[part] = m_aRotations[index * 4 + 4 + part];
		}
		BlendRotation(start, end, share, transform);
	}

	//! Server time of the ship pose this client shows.
	WorldTimestamp ShownMoment()
	{
		if (m_bPlaying && m_bBased)
			return m_Base.PlusMilliseconds(m_fWrittenMoment);
		return m_World.GetServerTimestamp();
	}

	//! Seven floats per pose: position and quaternion, without redundant matrix axes.
	static void PackPose(vector transform[4], array<float> poses)
	{
		float rotation[4];
		Math3D.MatrixToQuat(transform, rotation);
		for (int axis = 0; axis < 3; axis++)
			poses.Insert(transform[3][axis]);
		for (int part = 0; part < 4; part++)
			poses.Insert(rotation[part]);
	}

	static void BlendPose(array<float> start, int first, array<float> end, int last, float share, out vector transform[4])
	{
		float from[4], to[4];
		for (int part = 0; part < 4; part++)
		{
			from[part] = start[first * 7 + 3 + part];
			to[part] = end[last * 7 + 3 + part];
		}
		BlendRotation(from, to, share, transform);
		vector position;
		for (int axis = 0; axis < 3; axis++)
			position[axis] = Math.Lerp(start[first * 7 + axis], end[last * 7 + axis], share);
		transform[3] = position;
	}

	//! Normalized quaternion blending follows the shortest arc, including limited extrapolation.
	protected static void BlendRotation(float start[4], float end[4], float share, out vector transform[4])
	{
		float dot;
		for (int part = 0; part < 4; part++)
			dot += start[part] * end[part];
		float sign = 1;
		if (dot < 0)
			sign = -1;

		float rotation[4];
		for (int part = 0; part < 4; part++)
			rotation[part] = start[part] + (end[part] * sign - start[part]) * share;
		Math3D.QuatNormalize(rotation);

		vector basis[3];
		Math3D.QuatToMatrix(rotation, basis);
		for (int axis = 0; axis < 3; axis++)
		{
			transform[axis] = basis[axis];
		}
	}

	protected float TrackSpeed()
	{
		int last = m_aTimes.Count() - 1;
		int first = last - 1;
		while (first > 0 && m_aTimes[last] - m_aTimes[first] < 500)
		{
			first--;
		}

		vector from = m_aPositions[first];
		vector to = m_aPositions[last];
		float span = (m_aTimes[last] - m_aTimes[first]) / 1000;
		if (span <= 0)
			return 0;

		return Math.Sqrt((to[0] - from[0]) * (to[0] - from[0]) + (to[2] - from[2]) * (to[2] - from[2])) / span;
	}

	protected void Rebase()
	{
		float shift = m_aTimes[0];
		if (shift < REBASE_MS)
			return;

		m_Base = m_Base.PlusMilliseconds(shift);
		for (int index = 0; index < m_aTimes.Count(); index++)
		{
			m_aTimes.Set(index, m_aTimes[index] - shift);
		}

		m_fPlayback -= shift;
		m_fWrittenMoment -= shift;
	}

	protected bool IsWritten(vector transform[4])
	{
		for (int row = 0; row < 4; row++)
		{
			if (transform[row] != m_vWritten[row])
				return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Settled wrecks use native movement, including after an impact wakes them.
	protected bool IsWreckSettled()
	{
		return m_Flooding && m_Flooding.IsWreckSettled();
	}

	override void OnDelete(IEntity owner)
	{
		if (s_aShips)
			s_aShips.RemoveItem(this);

		super.OnDelete(owner);
	}
}
