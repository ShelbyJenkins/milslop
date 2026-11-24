[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Checks that river current speed follows the creek's fall, by sampling and by drifting props and a swimmer")]
class NS_RiverElevationTrialComponentClass : ScriptComponentClass {}

class NS_RiverElevationTrialComponent : ScriptComponent
{
	protected static const ResourceName BEACH_BALL = "{635BA10C871CEBD7}Prefabs/Props/NS_BeachBall.et";
	protected static const ResourceName HEAVY_SPHERE = "{5DE79DB943C1AB08}Prefabs/Props/NS_HeavyFloatSphere.et";
	protected static const float SPEED_ERROR = 0.002;
	protected static const float MINIMUM_COVERAGE = 0.9;
	protected static const int MINIMUM_SAMPLES = 100;
	// Each prop starts this far off the centreline, clear of the bushes and rocks along the banks.
	protected static const float PROP_SPACING = 1.5;
	protected static const float MINIMUM_PROP_DEPTH = 1.2;
	protected static const float MINIMUM_SWIM_DEPTH = 2;
	protected static const float SWIMMER_START_DEPTH = 1.2;
	protected static const float SETTLE_SECONDS = 3;
	protected static const float CLIENT_WAIT_SECONDS = 30;
	protected static const int PHASE_SAMPLE = -1;
	protected static const int PHASE_CENSUS = 0;
	protected static const int PHASE_SETTLE = 1;
	protected static const int PHASE_SPIN_UP = 2;
	protected static const int PHASE_MEASURE = 3;

	[Attribute("0.8", UIWidgets.EditBox, "River Speed in metres per second while the trial runs.", category: "River elevation")]
	protected float m_fRiverSpeed;

	[Attribute("0 0 0", UIWidgets.Coords, "A centreline point in a slow stretch, where a heavy sphere and a beach ball drift. Y is ignored.", category: "River elevation")]
	protected vector m_vSlowSite;

	[Attribute("0 0 0", UIWidgets.Coords, "A centreline point in a fast stretch, where a heavy sphere and a beach ball drift. Y is ignored.", category: "River elevation")]
	protected vector m_vFastSite;

	[Attribute("0 0 0", UIWidgets.Coords, "Where the connected player swims: a slow stretch upstream of the slow site. Y is ignored.", category: "River elevation")]
	protected vector m_vSwimmerSite;

	[Attribute("20", UIWidgets.EditBox, "Seconds of current before measuring, so every subject reaches steady drift.", category: "River elevation")]
	protected float m_fSpinUpSeconds;

	[Attribute("10", UIWidgets.EditBox, "Seconds of along-flow travel used for each subject's speed.", category: "River elevation")]
	protected float m_fMeasureSeconds;

	[Attribute("0.15", UIWidgets.EditBox, "Largest fraction by which each prop's and the swimming player's speed may differ from the current along its path.", category: "River elevation")]
	protected float m_fTolerance;

	[Attribute("1.5", UIWidgets.EditBox, "Smallest ratio of a prop's speed through the fast stretch to the same kind of prop's speed through the slow one.", category: "River elevation")]
	protected float m_fMinimumContrast;

	protected NS_RiverCurrentComponent m_River;
	protected float m_fMinimumSpeed;
	protected float m_fMaximumSpeed;
	protected ref array<vector> m_aPoints = {};
	protected ref array<float> m_aAlong = {};
	protected ref array<float> m_aPointRatios = {};
	protected ref array<vector> m_aAuthoredFlow = {};
	protected ref array<bool> m_aAuthoredSampled = {};
	protected bool m_bFinished;
	protected int m_iPhase = PHASE_SAMPLE;
	protected float m_fPhaseStart;
	protected float m_fWaitStart = -1;
	protected float m_fPlayerReadyAt = -1;
	protected float m_fMeasuredSeconds;
	protected float m_fCurrentOnAt = -1;
	protected float m_fNextTraceAt;
	protected ref array<IEntity> m_aSubjects = {};
	protected ref array<string> m_aSubjectNames = {};
	protected ref array<string> m_aSubjectKinds = {};
	protected ref array<bool> m_aSubjectFast = {};
	protected ref array<vector> m_aPrevious = {};
	protected ref array<float> m_aAlongFlow = {};
	protected ref array<float> m_aCurrentTravel = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode() && NS_TestSettings.Get().m_eSuite == NS_ETestSuite.RiverElevation)
			NS_TrialUtils.Begin(this, owner, false);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished)
			return;
		if (!m_River)
		{
			m_River = NS_RiverCurrentComponent.Cast(owner.FindComponent(NS_RiverCurrentComponent));
			if (!m_River)
			{
				Fail("controller_missing");
				return;
			}
		}
		if (!m_River.IsRiverGeometryReady())
			return;
		if (m_aPoints.IsEmpty() && !ReadCreek())
			return;
		float now = owner.GetWorld().GetWorldTime() * 0.001;
		if (Replication.IsClient())
			DriveClient(now, timeSlice);
		else
			DriveServer(owner, now, timeSlice);
	}

	protected bool ReadCreek()
	{
		RiverEntity river = m_River.GetReferencedRiver();
		array<float> widths = {};
		if (!m_River.ScalesWithElevation() || !river || !river.GetCentralPolyline(m_aPoints, widths, 0.5) || m_aPoints.Count() < 3)
		{
			Fail("elevation_fixture_or_creek_missing");
			return false;
		}
		m_fMinimumSpeed = m_River.GetMinimumRiverSpeedForTrial();
		m_fMaximumSpeed = m_River.GetMaximumRiverSpeedForTrial();
		int last = m_aPoints.Count() - 1;
		m_aAlong.Insert(0);
		for (int i = 1; i <= last; i++)
		{
			vector gap = m_aPoints[i] - m_aPoints[i - 1];
			m_aAlong.Insert(m_aAlong[i - 1] + Math.Sqrt(gap[0] * gap[0] + gap[2] * gap[2]));
		}
		vector first = m_aPoints[0];
		vector end = m_aPoints[last];
		float averageGrade = (end[1] - first[1]) / m_aAlong[last];
		for (int k = 0; k <= last; k++)
		{
			int before = Math.Max(k - 1, 0);
			int after = Math.Min(k + 1, last);
			vector low = m_aPoints[before];
			vector high = m_aPoints[after];
			float grade = (high[1] - low[1]) / Math.Max(m_aAlong[after] - m_aAlong[before], 0.01);
			m_aPointRatios.Insert(grade / averageGrade);
		}
		Print(string.Format("NS_NET event=elevation_creek client=%1 points=%2 length=%3 fall=%4", Replication.IsClient(), m_aPoints.Count(), m_aAlong[last], end[1] - first[1]), LogLevel.NORMAL);
		return true;
	}

	protected float ExpectedSpeed(int span, vector position, float riverSpeed, float minimum, float maximum)
	{
		if (riverSpeed < 0.001)
			return 0;
		vector start = m_aPoints[span];
		vector finish = m_aPoints[span + 1];
		float dx = finish[0] - start[0];
		float dz = finish[2] - start[2];
		float t = Math.Clamp(((position[0] - start[0]) * dx + (position[2] - start[2]) * dz) / (dx * dx + dz * dz), 0, 1);
		float ratio = Math.Lerp(m_aPointRatios[span], m_aPointRatios[span + 1], t);
		return Math.Clamp(riverSpeed * Math.Sqrt(Math.Max(ratio, 0)), minimum, maximum);
	}

	// The native water query can land a few decimetres along a steep span from
	// the point asked about, and the controller samples the river there.
	protected vector WaterPoint(vector position)
	{
		vector surface;
		EWaterSurfaceType surfaceType;
		NS_CurrentComponent.QueryWaterSurface(GetOwner().GetWorld(), position, surface, surfaceType);
		return surface;
	}

	protected bool CheckSpans(string pass, float riverSpeed, float minimum, float maximum, bool record, bool reversed, bool rangeEnds)
	{
		bool reverse = m_River.IsFlowReversed();
		int last = m_aPoints.Count() - 1;
		int samples;
		int atMinimum;
		int atMaximum;
		float sampledLength;
		float largestError;
		float slowest = float.MAX;
		float fastest;
		float weightedRatio;
		float worstAlignment = 1;
		float worstReversal = -1;
		int worstSpan = -1;
		if (record)
		{
			m_aAuthoredFlow.Clear();
			m_aAuthoredSampled.Clear();
		}
		for (int span = 0; span < last; span++)
		{
			vector start = m_aPoints[span];
			vector finish = m_aPoints[span + 1];
			float length = m_aAlong[span + 1] - m_aAlong[span];
			vector midpoint = vector.Lerp(start, finish, 0.5);
			vector velocity = vector.Zero;
			bool sampled = length >= 0.01 && m_River.SampleRiverVelocity(midpoint, velocity);
			if (record)
			{
				m_aAuthoredFlow.Insert(velocity);
				m_aAuthoredSampled.Insert(sampled);
			}
			if (!sampled)
				continue;
			samples++;
			sampledLength += length;
			float speed = velocity.Length();
			float sampleError = Math.AbsFloat(speed - ExpectedSpeed(span, WaterPoint(midpoint), riverSpeed, minimum, maximum));
			if (sampleError > largestError)
			{
				largestError = sampleError;
				worstSpan = span;
			}
			slowest = Math.Min(slowest, speed);
			fastest = Math.Max(fastest, speed);
			if (minimum > 0 && Math.AbsFloat(speed - minimum) < SPEED_ERROR)
				atMinimum++;
			if (Math.AbsFloat(speed - maximum) < SPEED_ERROR)
				atMaximum++;
			if (riverSpeed < 0.001)
				continue;
			weightedRatio += length * (speed / riverSpeed) * (speed / riverSpeed);
			vector tangent = finish - start;
			tangent[1] = 0;
			if (reverse)
				tangent = -tangent;
			worstAlignment = Math.Min(worstAlignment, vector.Dot(velocity.Normalized(), tangent.Normalized()));
			if (reversed && m_aAuthoredSampled[span])
			{
				vector authored = m_aAuthoredFlow[span];
				largestError = Math.Max(largestError, Math.AbsFloat(speed - authored.Length()));
				worstReversal = Math.Max(worstReversal, vector.Dot(velocity.Normalized(), authored.Normalized()));
			}
		}
		float coverage = sampledLength / m_aAlong[last];
		float meanRatio;
		if (sampledLength > 0)
			meanRatio = weightedRatio / sampledLength;
		Print(string.Format("NS_NET event=elevation_samples client=%1 pass=%2 river_speed=%3 range=%4-%5 samples=%6 coverage=%7 error=%8 mean_ratio=%9", Replication.IsClient(), pass, riverSpeed, minimum, maximum, samples, coverage.ToString(-1, 3), largestError.ToString(-1, 5), meanRatio.ToString(-1, 3)) + string.Format(" slowest=%1 fastest=%2 at_minimum=%3 at_maximum=%4 alignment=%5 reversal=%6", slowest.ToString(-1, 3), fastest.ToString(-1, 3), atMinimum, atMaximum, worstAlignment.ToString(-1, 3), worstReversal.ToString(-1, 3)), LogLevel.NORMAL);
		if (worstSpan >= 0 && largestError > SPEED_ERROR)
			PrintSpanDetail(pass, worstSpan, riverSpeed, minimum, maximum);
		bool valid = samples >= MINIMUM_SAMPLES && coverage >= MINIMUM_COVERAGE && largestError <= SPEED_ERROR;
		if (riverSpeed >= 0.001)
			valid = valid && worstAlignment >= 0.3;
		if (reversed)
			valid = valid && worstReversal <= -0.99;
		if (rangeEnds)
			valid = valid && atMinimum > 0 && atMaximum > 0;
		if (!valid)
		{
			Fail("elevation_samples_failed pass=" + pass);
			return false;
		}
		return true;
	}

	protected void PrintSpanDetail(string pass, int span, float riverSpeed, float minimum, float maximum)
	{
		vector start = m_aPoints[span];
		vector finish = m_aPoints[span + 1];
		vector midpoint = vector.Lerp(start, finish, 0.5);
		vector velocity;
		m_River.SampleRiverVelocity(midpoint, velocity);
		vector surface = WaterPoint(midpoint);
		Print(string.Format("NS_NET event=elevation_span_detail client=%1 pass=%2 span=%3 along=%4 length=%5 sampled=%6 expected=%7 start_speed=%8 end_speed=%9", Replication.IsClient(), pass, span, m_aAlong[span], m_aAlong[span + 1] - m_aAlong[span], velocity.Length(), ExpectedSpeed(span, surface, riverSpeed, minimum, maximum), PointSpeed(span, riverSpeed, minimum, maximum), PointSpeed(span + 1, riverSpeed, minimum, maximum)) + string.Format(" midpoint=%1 surface_offset=%2", midpoint, surface - midpoint), LogLevel.NORMAL);
	}

	protected float PointSpeed(int point, float riverSpeed, float minimum, float maximum)
	{
		if (riverSpeed < 0.001)
			return 0;
		return Math.Clamp(riverSpeed * Math.Sqrt(Math.Max(m_aPointRatios[point], 0)), minimum, maximum);
	}

	// The controller switches its current on and off by the creek's fastest point.
	protected bool CheckFastest(float riverSpeed)
	{
		float largestRatio;
		foreach (float ratio : m_aPointRatios)
		{
			largestRatio = Math.Max(largestRatio, ratio);
		}
		float expected = Math.Clamp(riverSpeed * Math.Sqrt(largestRatio), m_fMinimumSpeed, m_fMaximumSpeed);
		float fastest = m_River.GetFastestRiverSpeedForTrial();
		Print(string.Format("NS_NET event=elevation_fastest client=%1 fastest=%2 expected=%3", Replication.IsClient(), fastest.ToString(-1, 4), expected.ToString(-1, 4)), LogLevel.NORMAL);
		if (Math.AbsFloat(fastest - expected) <= SPEED_ERROR)
			return true;
		Fail("fastest_speed_mismatch");
		return false;
	}

	protected bool RunSamplingPasses()
	{
		bool authoredReverse = m_River.IsFlowReversed();
		if (!m_River.SetRiverSpeed(m_fRiverSpeed))
		{
			Fail("river_speed_rejected");
			return false;
		}
		if (!CheckSpans("authored", m_fRiverSpeed, m_fMinimumSpeed, m_fMaximumSpeed, true, false, false) || !CheckFastest(m_fRiverSpeed))
			return false;
		m_River.SetReverseFlow(!authoredReverse);
		bool reversedValid = CheckSpans("reversed", m_fRiverSpeed, m_fMinimumSpeed, m_fMaximumSpeed, false, true, false);
		m_River.SetReverseFlow(authoredReverse);
		if (!reversedValid)
			return false;
		float halfSpeed = 0.5 * m_fRiverSpeed;
		m_River.SetRiverSpeed(halfSpeed);
		bool halfValid = CheckSpans("half_speed", halfSpeed, m_fMinimumSpeed, m_fMaximumSpeed, false, false, false);
		m_River.SetRiverSpeed(0);
		bool offValid = halfValid && CheckSpans("off", 0, m_fMinimumSpeed, m_fMaximumSpeed, false, false, false);
		m_River.SetRiverSpeed(m_fRiverSpeed);
		if (!offValid)
			return false;
		float minimum = 0.75 * m_fRiverSpeed;
		float maximum = 1.25 * m_fRiverSpeed;
		m_River.SetElevationRangeForTrial(minimum, maximum);
		bool rangeValid = CheckSpans("narrow_range", m_fRiverSpeed, minimum, maximum, false, false, true);
		m_River.SetElevationRangeForTrial(m_fMinimumSpeed, m_fMaximumSpeed);
		return rangeValid;
	}

	protected void DriveServer(IEntity owner, float now, float timeSlice)
	{
		if (m_iPhase == PHASE_SAMPLE)
		{
			if (RunSamplingPasses())
				SetPhase(PHASE_CENSUS, now);
			return;
		}
		if (m_iPhase == PHASE_CENSUS)
		{
			// A prop spawned before the first census ends can be listed before it
			// touches water and then wait its turn among every dry body.
			if (m_River.GetCompletedCensusCount() < 1)
				return;
			vector slowAcross;
			vector fastAcross;
			if (!AcrossFlow(m_vSlowSite, "slow", slowAcross) || !AcrossFlow(m_vFastSite, "fast", fastAcross))
				return;
			m_River.SetRiverSpeed(0);
			if (!PlaceProps(owner, m_vSlowSite, slowAcross, "slow", false) || !PlaceProps(owner, m_vFastSite, fastAcross, "fast", true))
				return;
			SetPhase(PHASE_SETTLE, now);
			Print(string.Format("NS_NET event=elevation_props_placed subjects=%1", m_aSubjects.Count()), LogLevel.NORMAL);
			return;
		}
		if (m_iPhase == PHASE_SETTLE)
		{
			if (now - m_fPhaseStart < SETTLE_SECONDS || !PropsAfloat(now - m_fPhaseStart >= 4 * SETTLE_SECONDS))
				return;
			m_River.SetRiverSpeed(m_fRiverSpeed);
			SetPhase(PHASE_SPIN_UP, now);
			return;
		}
		TraceSubjects(now);
		if (m_iPhase == PHASE_SPIN_UP)
		{
			if (now - m_fPhaseStart >= m_fSpinUpSeconds)
				StartMeasurement(now);
			return;
		}
		if (!Accumulate(timeSlice))
			return;
		if (now - m_fPhaseStart >= m_fMeasureSeconds)
			JudgeProps();
	}

	protected void TraceSubjects(float now)
	{
		if (m_fCurrentOnAt < 0)
			m_fCurrentOnAt = now;
		if (now < m_fNextTraceAt)
			return;
		m_fNextTraceAt = now + 2;
		BaseWorld world = GetOwner().GetWorld();
		float elapsed = now - m_fCurrentOnAt;
		string line = string.Format("NS_NET event=elevation_trace client=%1 t=%2 impulses=%3 swimmer_updates=%4", Replication.IsClient(), elapsed.ToString(-1, 1), m_River.GetAppliedImpulseCount(), m_River.GetAppliedSwimmerUpdateCount());
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			if (!subject || !subject.GetPhysics())
				continue;
			vector position = subject.GetOrigin();
			vector velocity = vector.Zero;
			m_River.SampleRiverVelocity(position, velocity);
			float current = velocity.Length();
			float along = 0;
			if (current > 0.001)
				along = vector.Dot(subject.GetPhysics().GetVelocity(), velocity.Normalized());
			vector surface = WaterPoint(position);
			float depth = surface[1] - world.GetSurfaceY(position[0], position[2]);
			line += string.Format(" %1=%2/%3/%4", m_aSubjectNames[slot], along.ToString(-1, 3), current.ToString(-1, 3), depth.ToString(-1, 2));
		}
		Print(string.Format("%1", line), LogLevel.NORMAL);
	}

	protected void DriveClient(float now, float timeSlice)
	{
		IEntity player = SCR_PlayerController.GetLocalControlledEntity();
		if (!player)
			return;
		bool trialSpeed = Math.AbsFloat(m_River.GetRiverSpeed() - m_fRiverSpeed) <= 0.001;
		if (m_iPhase == PHASE_SAMPLE)
		{
			// The client owns its character a moment after it appears; a
			// teleport before then is dropped as a remote proxy's.
			if (m_fPlayerReadyAt < 0)
				m_fPlayerReadyAt = now;
			RplComponent replication = RplComponent.Cast(player.FindComponent(RplComponent));
			if (now - m_fPlayerReadyAt < 2 || (replication && !replication.IsOwner()))
				return;
			if (!trialSpeed)
			{
				if (m_fWaitStart < 0)
					m_fWaitStart = now;
				else if (now - m_fWaitStart > CLIENT_WAIT_SECONDS)
					Fail(string.Format("client_never_saw_river_speed speed=%1", m_River.GetRiverSpeed()));
				return;
			}
			if (!CheckSpans("client", m_fRiverSpeed, m_fMinimumSpeed, m_fMaximumSpeed, false, false, false) || !CheckFastest(m_fRiverSpeed) || !PlaceSwimmer(player))
				return;
			SetPhase(PHASE_SPIN_UP, now);
			return;
		}
		if (player != m_aSubjects[0])
		{
			Fail("player_died_or_respawned");
			return;
		}
		if (!trialSpeed)
		{
			Fail("river_speed_changed_while_swimming");
			return;
		}
		if (!NS_TrialUtils.IsSwimming(player))
		{
			if (m_iPhase == PHASE_MEASURE || now - m_fPhaseStart >= m_fSpinUpSeconds)
				Fail(string.Format("player_not_swimming position=%1", player.GetOrigin()));
			return;
		}
		TraceSubjects(now);
		if (m_iPhase == PHASE_SPIN_UP)
		{
			if (now - m_fPhaseStart >= m_fSpinUpSeconds)
				StartMeasurement(now);
			return;
		}
		if (!Accumulate(timeSlice))
			return;
		if (now - m_fPhaseStart >= m_fMeasureSeconds)
			JudgeSwimmer();
	}

	// The raised creek overlies shallower terrain water in places, so query from
	// the creek's own height, as the controller does from a floating body.
	protected bool WaterAt(vector site, float minimumDepth, string label, out vector surface)
	{
		BaseWorld world = GetOwner().GetWorld();
		vector probe = Vector(site[0], CreekHeight(site), site[2]);
		EWaterSurfaceType waterType;
		bool found = NS_CurrentComponent.QueryWaterSurface(world, probe, surface, waterType);
		float depth = surface[1] - world.GetSurfaceY(site[0], site[2]);
		if (found && waterType == EWaterSurfaceType.WST_RIVER && depth >= minimumDepth)
			return true;
		Fail(string.Format("site_not_deep_river site=%1 found=%2 type=%3 depth=%4", label, found, waterType, depth));
		return false;
	}

	protected float CreekHeight(vector site)
	{
		float nearest = float.MAX;
		float height;
		foreach (vector point : m_aPoints)
		{
			float dx = point[0] - site[0];
			float dz = point[2] - site[2];
			float distanceSq = dx * dx + dz * dz;
			if (distanceSq >= nearest)
				continue;
			nearest = distanceSq;
			height = point[1];
		}
		return height;
	}

	protected bool AcrossFlow(vector site, string label, out vector across)
	{
		vector surface;
		if (!WaterAt(site, MINIMUM_PROP_DEPTH, label, surface))
			return false;
		vector velocity;
		if (!m_River.SampleRiverVelocity(surface, velocity) || velocity.Length() < 0.001)
		{
			Fail("site_outside_current site=" + label);
			return false;
		}
		vector flow = velocity.Normalized();
		across = Vector(-flow[2], 0, flow[0]);
		return true;
	}

	protected bool PlaceProps(IEntity owner, vector site, vector across, string label, bool fast)
	{
		array<ResourceName> prefabs = {HEAVY_SPHERE, BEACH_BALL};
		array<string> names = {"heavy_sphere", "beach_ball"};
		array<float> sides = {1.0, -1.0};
		foreach (int index, ResourceName prefab : prefabs)
		{
			string name = label + "_" + names[index];
			vector surface;
			if (!WaterAt(site + across * (PROP_SPACING * sides[index]), MINIMUM_PROP_DEPTH, name, surface))
				return false;
			IEntity subject = NS_TrialUtils.SpawnPrefab(prefab, owner.GetWorld(), surface);
			if (!subject)
			{
				Fail("spawn_failed subject=" + name);
				return false;
			}
			m_aSubjects.Insert(subject);
			m_aSubjectNames.Insert(name);
			m_aSubjectKinds.Insert(names[index]);
			m_aSubjectFast.Insert(fast);
		}
		return true;
	}

	protected bool PropsAfloat(bool required)
	{
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			BuoyancyComponent buoyancy = null;
			if (subject)
				buoyancy = BuoyancyComponent.Cast(subject.FindComponent(BuoyancyComponent));
			if (buoyancy && buoyancy.IsInWater())
				continue;
			if (required)
				Fail("prop_not_afloat subject=" + m_aSubjectNames[slot]);
			return false;
		}
		return true;
	}

	protected bool PlaceSwimmer(IEntity player)
	{
		vector surface;
		if (!WaterAt(m_vSwimmerSite, MINIMUM_SWIM_DEPTH, "swimmer", surface))
			return false;
		vector start = surface - Vector(0, SWIMMER_START_DEPTH, 0);
		if (!NS_TrialUtils.Teleport(player, start))
		{
			Fail("player_not_teleportable");
			return false;
		}
		m_aSubjects.Insert(player);
		m_aSubjectNames.Insert("player");
		m_aSubjectKinds.Insert("player");
		m_aSubjectFast.Insert(false);
		Print(string.Format("NS_NET_CLIENT event=elevation_swimmer_placed position=%1", start), LogLevel.NORMAL);
		return true;
	}

	protected void StartMeasurement(float now)
	{
		m_aPrevious.Clear();
		m_aAlongFlow.Clear();
		m_aCurrentTravel.Clear();
		foreach (IEntity subject : m_aSubjects)
		{
			m_aPrevious.Insert(subject.GetOrigin());
			m_aAlongFlow.Insert(0);
			m_aCurrentTravel.Insert(0);
		}
		m_fMeasuredSeconds = 0;
		SetPhase(PHASE_MEASURE, now);
	}

	protected bool Accumulate(float timeSlice)
	{
		m_fMeasuredSeconds += timeSlice;
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			if (!subject || subject.IsDeleted())
			{
				Fail("subject_deleted subject=" + m_aSubjectNames[slot]);
				return false;
			}
			vector previous = m_aPrevious[slot];
			vector velocity = vector.Zero;
			if (!m_River.SampleRiverVelocity(previous, velocity) || velocity.Length() < 0.001)
			{
				Fail(string.Format("subject_left_current subject=%1 position=%2", m_aSubjectNames[slot], previous));
				return false;
			}
			vector position = subject.GetOrigin();
			vector travel = position - previous;
			travel[1] = 0;
			m_aAlongFlow[slot] = m_aAlongFlow[slot] + vector.Dot(travel, velocity.Normalized());
			m_aCurrentTravel[slot] = m_aCurrentTravel[slot] + velocity.Length() * timeSlice;
			m_aPrevious[slot] = position;
		}
		return true;
	}

	protected void JudgeProps()
	{
		bool valid = true;
		array<float> speeds = {};
		foreach (int slot, IEntity subject : m_aSubjects)
		{
			float deviation;
			speeds.Insert(SubjectSpeed(slot, deviation));
			if (Math.AbsFloat(deviation) > m_fTolerance)
				valid = false;
		}
		int count = m_aSubjects.Count();
		for (int fastSlot = 0; fastSlot < count; fastSlot++)
		{
			if (!m_aSubjectFast[fastSlot])
				continue;
			for (int slowSlot = 0; slowSlot < count; slowSlot++)
			{
				if (m_aSubjectFast[slowSlot] || m_aSubjectKinds[slowSlot] != m_aSubjectKinds[fastSlot])
					continue;
				float slowSpeed = speeds[slowSlot];
				float fastSpeed = speeds[fastSlot];
				float contrast;
				if (slowSpeed > 0.001)
					contrast = fastSpeed / slowSpeed;
				float currentContrast = m_aCurrentTravel[fastSlot] / Math.Max(m_aCurrentTravel[slowSlot], 0.001);
				if (contrast < m_fMinimumContrast)
					valid = false;
				Print(string.Format("NS_NET event=elevation_contrast kind=%1 slow=%2 fast=%3 contrast=%4 current_contrast=%5 river_speed=%6", m_aSubjectKinds[fastSlot], slowSpeed.ToString(-1, 4), fastSpeed.ToString(-1, 4), contrast.ToString(-1, 3), currentContrast.ToString(-1, 3), m_fRiverSpeed), LogLevel.NORMAL);
			}
		}
		DeleteSubjects();
		if (!valid)
		{
			Fail("drift_does_not_follow_elevation");
			return;
		}
		m_bFinished = true;
		// The runner starts the client on this marker.
		Print(string.Format("NS_NET event=target_ready client=0 elevation=1 speed=%1", m_River.GetRiverSpeed()), LogLevel.NORMAL);
		Print("NS_NET event=complete elevation=1", LogLevel.NORMAL);
	}

	protected void JudgeSwimmer()
	{
		float deviation;
		SubjectSpeed(0, deviation);
		if (Math.AbsFloat(deviation) > m_fTolerance)
		{
			Fail("swimmer_drift_does_not_follow_elevation");
			return;
		}
		m_bFinished = true;
		Print("NS_NET_CLIENT event=complete elevation=1", LogLevel.NORMAL);
	}

	protected float SubjectSpeed(int slot, out float deviation)
	{
		float speed = m_aAlongFlow[slot] / m_fMeasuredSeconds;
		float current = m_aCurrentTravel[slot] / m_fMeasuredSeconds;
		deviation = 1;
		if (current > 0.001)
			deviation = speed / current - 1;
		Print(string.Format("NS_NET event=elevation_drift client=%1 subject=%2 speed=%3 current=%4 deviation=%5 river_speed=%6 seconds=%7", Replication.IsClient(), m_aSubjectNames[slot], speed.ToString(-1, 4), current.ToString(-1, 4), deviation.ToString(-1, 3), m_fRiverSpeed, m_fMeasuredSeconds.ToString(-1, 2)), LogLevel.NORMAL);
		return speed;
	}

	protected void SetPhase(int phase, float now)
	{
		m_iPhase = phase;
		m_fPhaseStart = now;
	}

	protected void DeleteSubjects()
	{
		if (Replication.IsClient())
			return;
		foreach (IEntity subject : m_aSubjects)
		{
			if (subject && !subject.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(subject);
		}
		m_aSubjects.Clear();
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		DeleteSubjects();
		Print(string.Format("NS_NET event=error client=%1 elevation=1 reason=%2", Replication.IsClient(), reason), LogLevel.ERROR);
	}
}

// The trial reads the authored range and narrows it on the server for one pass.
modded class NS_RiverCurrentComponent
{
	bool ScalesWithElevation() { return m_bScaleWithElevation; }
	float GetMinimumRiverSpeedForTrial() { return m_fMinimumRiverSpeed; }
	float GetMaximumRiverSpeedForTrial() { return m_fMaximumRiverSpeed; }

	void SetElevationRangeForTrial(float minimum, float maximum)
	{
		m_fMinimumRiverSpeed = Math.Clamp(minimum, 0, 3);
		m_fMaximumRiverSpeed = Math.Clamp(maximum, 0, 3);
	}

	float GetFastestRiverSpeedForTrial()
	{
		vector fastest = GetSchedulingCurrent();
		return fastest[0];
	}
}
