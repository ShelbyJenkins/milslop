[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Watches the playground props for rapid vertical motion, as drawn on the server and on a connected client and as simulated on the server")]
class NS_RapidMotionTrialComponentClass : ScriptComponentClass {}

// A drifting prop must rise and fall only with the water. This records every
// beach ball's and heavy sphere's drawn height each frame, and on the server its
// simulated vertical velocity, and fails on a pulse between 1 and 4 Hz, drawn
// height that strays off its smooth path, or a jump between frames. A connected
// client also compares each drawn height with the server's at the same point of
// the prop's track.
class NS_RapidMotionTrialComponent : ScriptComponent
{
	protected static const float SEARCH_RADIUS = 400;
	protected static const float WATER_MARGIN = 1;
	protected static const float RESIDUAL_HALF_WINDOW = 0.25;
	protected static const float LOWEST_HERTZ = 1;
	protected static const float HIGHEST_HERTZ = 4;
	protected static const float HERTZ_STEP = 0.1;
	// A client draws a proxy a fraction of a second behind the server; its
	// horizontal position, sent to 2 mm, finds that moment on the server's track.
	protected static const float MATCH_LOOKBACK = 1;
	protected static const float MATCH_DISTANCE = 0.01;
	protected static const float MATCHED_SHARE = 0.9;
	protected static const float STREAM_EXTRA_SECONDS = 120;

	[Attribute("20", UIWidgets.EditBox, "Seconds after the props are found before measuring, so each settles into its drift.", category: "Rapid motion")]
	protected float m_fSettleSeconds;

	[Attribute("30", UIWidgets.EditBox, "Seconds of frames measured for each prop.", category: "Rapid motion")]
	protected float m_fMeasureSeconds;

	[Attribute("5", UIWidgets.EditBox, "Largest allowed amplitude, in millimetres, of a 1-4 Hz pulse in a prop's drawn height.", category: "Rapid motion")]
	protected float m_fMaximumDrawnPulse;

	[Attribute("2.5", UIWidgets.EditBox, "Largest allowed RMS, in millimetres, of a prop's drawn height off its mean over the half second around each frame.", category: "Rapid motion")]
	protected float m_fMaximumDrawnFast;

	[Attribute("25", UIWidgets.EditBox, "Largest allowed change, in millimetres, of a prop's drawn height between two frames.", category: "Rapid motion")]
	protected float m_fMaximumDrawnStep;

	[Attribute("20", UIWidgets.EditBox, "Largest allowed amplitude, in millimetres per second, of a 1-4 Hz pulse in a prop's simulated vertical velocity on the server.", category: "Rapid motion")]
	protected float m_fMaximumVelocityPulse;

	[Attribute("40", UIWidgets.EditBox, "Largest allowed difference, in millimetres, between a client's drawn height and the server's at the same point of its track.", category: "Rapid motion")]
	protected float m_fMaximumServerGap;

	protected ref array<IEntity> m_aSubjects = {};
	protected ref array<string> m_aNames = {};
	protected ref array<RplId> m_aIds = {};
	protected ref array<ref array<float>> m_aTimes = {};
	protected ref array<ref array<float>> m_aClock = {};
	protected ref array<ref array<vector>> m_aPositions = {};
	protected ref array<ref array<float>> m_aServerClock = {};
	protected ref array<ref array<vector>> m_aServerTrack = {};
	protected ref array<ref array<float>> m_aHeights = {};
	protected ref array<ref array<float>> m_aVerticalSpeeds = {};
	protected ref array<ref array<float>> m_aDrawnSpeeds = {};
	protected ref array<vector> m_aLastDrawn = {};
	protected ref NS_TrialCamera m_Camera = new NS_TrialCamera();
	protected int m_iPhase = -1;
	protected float m_fPhaseStart;
	protected float m_fNextSearch;
	protected float m_fStreamUntil;
	protected WorldTimestamp m_ClockStart;
	protected bool m_bFinished;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		if (NS_TestSettings.Get().m_eSuite != NS_ETestSuite.RiverRapidMotion || !NS_TrialUtils.Begin(this, owner, false))
			return;
		// Recorded after the frame's physics: the pose that is drawn.
		ClearEventMask(owner, EntityEvent.FRAME);
		SetEventMask(owner, EntityEvent.POSTFRAME);
	}

	override void OnDelete(IEntity owner)
	{
		m_Camera.Release();
		super.OnDelete(owner);
	}

	override void EOnPostFrame(IEntity owner, float timeSlice)
	{
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		// The server's track outlasts its own measurement, for the client's.
		if (!Replication.IsClient() && m_iPhase >= 0 && now < m_fStreamUntil)
			StreamTrack();
		if (m_bFinished)
			return;
		if (m_iPhase < 0)
		{
			if (now < m_fNextSearch)
				return;
			m_fNextSearch = now + 0.5;
			FindSubjects(owner);
			if (m_aSubjects.Count() < 2)
				return;
			// The connected-client runner starts the client on this marker, so it
			// is up for the whole settle and measurement.
			Print(string.Format("NS_RAPID event=ready client=%1 subjects=%2", Replication.IsClient(), m_aSubjects.Count()), LogLevel.NORMAL);
			SetPhase(0, now);
			m_fStreamUntil = now + m_fSettleSeconds + m_fMeasureSeconds + STREAM_EXTRA_SECONDS;
			return;
		}
		AimCamera();
		if (m_iPhase == 0)
		{
			if (now - m_fPhaseStart < m_fSettleSeconds)
				return;
			// A client can see the first props before the rest have replicated.
			FindSubjects(owner);
			if (m_aSubjects.Count() < 2)
			{
				Fail(string.Format("too_few_subjects subjects=%1", m_aSubjects.Count()));
				return;
			}
			Print(string.Format("NS_RAPID event=measuring client=%1 subjects=%2", Replication.IsClient(), m_aSubjects.Count()), LogLevel.NORMAL);
			SetPhase(1, now);
			m_ClockStart = ServerClock();
			return;
		}
		if (!Record(now, timeSlice))
			return;
		if (now - m_fPhaseStart >= m_fMeasureSeconds)
			Judge();
	}

	protected void SetPhase(int phase, float now)
	{
		m_iPhase = phase;
		m_fPhaseStart = now;
		m_aLastDrawn.Clear();
		foreach (IEntity subject : m_aSubjects)
			m_aLastDrawn.Insert(subject.GetOrigin());
	}

	protected void FindSubjects(IEntity owner)
	{
		m_aSubjects.Clear();
		m_aNames.Clear();
		m_aIds.Clear();
		// The rig's controller sits high above its props: search from the water.
		BaseWorld world = owner.GetWorld();
		vector centre = owner.GetOrigin();
		centre[1] = Math.Max(world.GetSurfaceY(centre[0], centre[2]), world.GetOceanBaseHeight()) + 1;
		world.QueryEntitiesBySphere(centre, SEARCH_RADIUS, AddSubject);
		m_aTimes.Clear();
		m_aClock.Clear();
		m_aPositions.Clear();
		m_aServerClock.Clear();
		m_aServerTrack.Clear();
		m_aHeights.Clear();
		m_aVerticalSpeeds.Clear();
		m_aDrawnSpeeds.Clear();
		foreach (IEntity subject : m_aSubjects)
		{
			m_aTimes.Insert(new array<float>());
			m_aClock.Insert(new array<float>());
			m_aPositions.Insert(new array<vector>());
			m_aServerClock.Insert(new array<float>());
			m_aServerTrack.Insert(new array<vector>());
			m_aHeights.Insert(new array<float>());
			m_aVerticalSpeeds.Insert(new array<float>());
			m_aDrawnSpeeds.Insert(new array<float>());
		}
	}

	protected bool AddSubject(IEntity entity)
	{
		// A rig's props carry the floating-sphere component; nested rig children
		// report their own names as prefab, so the prefab name cannot be used.
		Physics body = entity.GetPhysics();
		RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!body || !body.IsDynamic() || !rpl || !entity.FindComponent(NS_FloatingSphereComponent) || !InWater(entity))
			return true;
		string name = entity.GetName();
		if (name.IsEmpty())
			name = string.Format("prop%1", m_aSubjects.Count());
		m_aSubjects.Insert(entity);
		m_aNames.Insert(name);
		m_aIds.Insert(rpl.Id());
		return true;
	}

	// A prop counts only while it floats: its origin within a metre of the water.
	protected static bool InWater(IEntity entity)
	{
		vector origin = entity.GetOrigin();
		vector surface;
		EWaterSurfaceType kind;
		if (!NS_CurrentComponent.QueryWaterSurface(entity.GetWorld(), origin, surface, kind))
			return false;
		return Math.AbsFloat(origin[1] - surface[1]) <= WATER_MARGIN;
	}

	protected bool Record(float now, float timeSlice)
	{
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			if (!subject || subject.IsDeleted() || !subject.GetPhysics())
			{
				Fail("subject_lost subject=" + m_aNames[slot]);
				return false;
			}
			vector drawn = subject.GetOrigin();
			vector moved = drawn - m_aLastDrawn[slot];
			moved[1] = 0;
			float speed = 0;
			if (timeSlice > 0)
				speed = moved.Length() / timeSlice;
			m_aLastDrawn[slot] = drawn;
			m_aTimes[slot].Insert(now);
			m_aClock[slot].Insert(ServerClock().DiffSeconds(m_ClockStart));
			m_aPositions[slot].Insert(drawn);
			m_aHeights[slot].Insert(drawn[1]);
			m_aVerticalSpeeds[slot].Insert(subject.GetPhysics().GetVelocity()[1]);
			m_aDrawnSpeeds[slot].Insert(speed);
		}
		return true;
	}

	protected void Judge()
	{
		bool valid = true;
		string worst;
		int judged;
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			array<float> times = m_aTimes[slot];
			if (times.Count() < 60)
			{
				Fail(string.Format("too_few_frames subject=%1 frames=%2", m_aNames[slot], times.Count()));
				return;
			}
			// A prop that drifted onto the bank or a dock is no longer the water's.
			if (!InWater(subject))
			{
				Print(string.Format("NS_RAPID event=subject client=%1 subject=%2 frames=%3 dry=1", Replication.IsClient(), m_aNames[slot], times.Count()), LogLevel.NORMAL);
				continue;
			}
			judged++;
			array<float> height = Residual(times, m_aHeights[slot]);
			array<float> speed = Residual(times, m_aDrawnSpeeds[slot]);
			float heightHertz;
			float heightPulse = Pulse(times, height, heightHertz) * 1000;
			float fast = Rms(height) * 1000;
			float step = LargestStep(m_aHeights[slot]) * 1000;
			string report = string.Format("NS_RAPID event=subject client=%1 subject=%2 frames=%3 drawn_fast_mm=%4 drawn_step_mm=%5 drawn_pulse_hz=%6 drawn_pulse_mm=%7", Replication.IsClient(), m_aNames[slot], times.Count(),
				fast.ToString(-1, 1), step.ToString(-1, 1), heightHertz.ToString(-1, 1), heightPulse.ToString(-1, 1));
			// A client's copy reports no velocity, so only the server judges it.
			float verticalHertz;
			float verticalPulse;
			if (!Replication.IsClient())
			{
				array<float> vertical = Residual(times, m_aVerticalSpeeds[slot]);
				verticalPulse = Pulse(times, vertical, verticalHertz) * 1000;
				report += string.Format(" velocity_fast_mms=%1 velocity_pulse_hz=%2 velocity_pulse_mms=%3", (Rms(vertical) * 1000).ToString(-1, 1), verticalHertz.ToString(-1, 1), verticalPulse.ToString(-1, 1));
			}
			Print(report + string.Format(" surge_fast_ms=%1", Rms(speed).ToString(-1, 3)), LogLevel.NORMAL);
			if (heightPulse > m_fMaximumDrawnPulse)
			{
				valid = false;
				worst = string.Format("drawn_pulse subject=%1 hz=%2 mm=%3", m_aNames[slot], heightHertz.ToString(-1, 1), heightPulse.ToString(-1, 1));
			}
			else if (fast > m_fMaximumDrawnFast)
			{
				valid = false;
				worst = string.Format("drawn_fast subject=%1 mm=%2", m_aNames[slot], fast.ToString(-1, 1));
			}
			else if (step > m_fMaximumDrawnStep)
			{
				valid = false;
				worst = string.Format("drawn_step subject=%1 mm=%2", m_aNames[slot], step.ToString(-1, 1));
			}
			else if (verticalPulse > m_fMaximumVelocityPulse)
			{
				valid = false;
				worst = string.Format("velocity_pulse subject=%1 hz=%2 mms=%3", m_aNames[slot], verticalHertz.ToString(-1, 1), verticalPulse.ToString(-1, 1));
			}
			if (!Replication.IsClient())
				continue;
			float share = 0;
			float gap = 0;
			CompareWithServer(slot, share, gap);
			Print(string.Format("NS_RAPID event=server_match client=1 subject=%1 server_samples=%2 matched_share=%3 gap_mm=%4", m_aNames[slot], m_aServerClock[slot].Count(), share.ToString(-1, 3), gap.ToString(-1, 1)), LogLevel.NORMAL);
			if (!valid)
				continue;
			if (share < MATCHED_SHARE)
			{
				valid = false;
				worst = string.Format("server_unmatched subject=%1 share=%2", m_aNames[slot], share.ToString(-1, 3));
			}
			else if (gap > m_fMaximumServerGap)
			{
				valid = false;
				worst = string.Format("server_gap subject=%1 mm=%2", m_aNames[slot], gap.ToString(-1, 1));
			}
		}
		if (valid && judged < 2)
		{
			valid = false;
			worst = string.Format("too_few_wet_subjects judged=%1", judged);
		}
		if (!valid)
		{
			Fail(worst);
			return;
		}
		m_bFinished = true;
		if (Replication.IsClient())
			Print("NS_RAPID_CLIENT event=complete", LogLevel.NORMAL);
		else
			Print("NS_RAPID event=complete client=0", LogLevel.NORMAL);
	}

	protected WorldTimestamp ServerClock()
	{
		return ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp();
	}

	protected void StreamTrack()
	{
		WorldTimestamp stamp = ServerClock();
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			if (subject && !subject.IsDeleted())
				Rpc(RpcDo_TrackSample, m_aIds[slot], stamp, subject.GetOrigin());
		}
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_TrackSample(RplId id, WorldTimestamp stamp, vector origin)
	{
		if (m_iPhase != 1 || m_bFinished)
			return;
		foreach (int slot, RplId subject : m_aIds)
		{
			if (subject != id)
				continue;
			m_aServerClock[slot].Insert(stamp.DiffSeconds(m_ClockStart));
			m_aServerTrack[slot].Insert(origin);
			return;
		}
	}

	// Finds, for each drawn frame, the point of the server's track within the
	// preceding second nearest its horizontal position, and measures the drawn
	// height minus the server's there: the share of frames matched and the
	// largest difference.
	protected void CompareWithServer(int slot, out float share, out float gap)
	{
		array<float> serverClock = m_aServerClock[slot];
		array<vector> track = m_aServerTrack[slot];
		array<float> clock = m_aClock[slot];
		array<float> differences = {};
		share = 0;
		gap = 0;
		float counted = 0;
		int first = 0;
		foreach (int index, vector drawn : m_aPositions[slot])
		{
			float time = clock[index];
			if (serverClock.IsEmpty() || time - MATCH_LOOKBACK < serverClock[0])
				continue;
			counted += 1;
			while (first < serverClock.Count() - 1 && serverClock[first] < time - MATCH_LOOKBACK)
				first++;
			float nearest = MATCH_DISTANCE;
			float height = 0;
			bool matched = false;
			for (int sample = first; sample < serverClock.Count() - 1 && serverClock[sample] <= time; sample++)
			{
				vector from = track[sample];
				vector to = track[sample + 1];
				float alongX = to[0] - from[0];
				float alongZ = to[2] - from[2];
				float lengthSq = alongX * alongX + alongZ * alongZ;
				float fraction = 0;
				if (lengthSq > 0)
					fraction = Math.Clamp(((drawn[0] - from[0]) * alongX + (drawn[2] - from[2]) * alongZ) / lengthSq, 0, 1);
				float apartX = from[0] + fraction * alongX - drawn[0];
				float apartZ = from[2] + fraction * alongZ - drawn[2];
				float distance = Math.Sqrt(apartX * apartX + apartZ * apartZ);
				if (distance >= nearest)
					continue;
				nearest = distance;
				height = from[1] + fraction * (to[1] - from[1]);
				matched = true;
			}
			if (!matched)
				continue;
			differences.Insert(drawn[1] - height);
		}
		if (counted == 0 || differences.IsEmpty())
			return;
		share = differences.Count() / counted;
		foreach (float difference : differences)
			gap = Math.Max(gap, Math.AbsFloat(difference) * 1000);
	}

	// Each sample minus the mean of the samples within a quarter second of it:
	// what is left once the water's own rise and fall is taken out.
	protected static array<float> Residual(array<float> times, array<float> series)
	{
		array<float> residual = {};
		int first = 0;
		int last = 0;
		float sum = 0;
		for (int index = 0; index < times.Count(); index++)
		{
			while (last < times.Count() && times[last] <= times[index] + RESIDUAL_HALF_WINDOW)
			{
				sum += series[last];
				last++;
			}
			while (times[first] < times[index] - RESIDUAL_HALF_WINDOW)
			{
				sum -= series[first];
				first++;
			}
			residual.Insert(series[index] - sum / (last - first));
		}
		return residual;
	}

	// Amplitude of the strongest sinusoid between 1 and 4 Hz in the residual.
	protected static float Pulse(array<float> times, array<float> residual, out float hertz)
	{
		float best = 0;
		hertz = 0;
		float start = times[0];
		for (float frequency = LOWEST_HERTZ; frequency <= HIGHEST_HERTZ + 0.001; frequency += HERTZ_STEP)
		{
			float real = 0;
			float imaginary = 0;
			foreach (int index, float value : residual)
			{
				float angle = 2 * Math.PI * frequency * (times[index] - start);
				real += value * Math.Cos(angle);
				imaginary += value * Math.Sin(angle);
			}
			float amplitude = 2 * Math.Sqrt(real * real + imaginary * imaginary) / residual.Count();
			if (amplitude > best)
			{
				best = amplitude;
				hertz = frequency;
			}
		}
		return best;
	}

	protected static float Rms(array<float> series)
	{
		float sum = 0;
		foreach (float value : series)
			sum += value * value;
		return Math.Sqrt(sum / series.Count());
	}

	protected static float LargestStep(array<float> series)
	{
		float largest = 0;
		for (int index = 1; index < series.Count(); index++)
			largest = Math.Max(largest, Math.AbsFloat(series[index] - series[index - 1]));
		return largest;
	}

	// A connected client watches the props from a few metres away; Workbench
	// Play keeps its own camera.
	protected void AimCamera()
	{
		if (!Replication.IsClient())
			return;
		if (!m_Camera.Exists() && !m_Camera.Show(GetOwner().GetWorld(), 2000))
			return;
		vector centre = vector.Zero;
		int counted = 0;
		foreach (IEntity subject : m_aSubjects)
		{
			if (!subject || subject.IsDeleted())
				continue;
			centre += subject.GetOrigin();
			counted++;
		}
		if (counted == 0)
			return;
		centre = centre / counted;
		m_Camera.Aim(centre + Vector(-6, 3, -6), centre, 50);
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		Print(string.Format("NS_RAPID event=error client=%1 reason=%2", Replication.IsClient(), reason), LogLevel.ERROR);
	}
}
