class BB_BodyPose
{
	WorldTimestamp Stamp;
	ref array<float> Values;
}

//! Like CBM ship playback, advance on frame time and slew clock corrections.
//! One clock per world keeps connected docks and their shore bridge at the same moment.
class BB_BodyPlaybackClock
{
	WorldTimestamp Base;
	float Time;
	protected bool m_bStarted;
	protected int m_iLastTick;

	void Reset() { m_bStarted = false; }

	void Advance(WorldTimestamp newest, float timeSlice)
	{
		int tick = System.GetTickCount();
		if (!m_bStarted)
		{
			Base = newest;
			Time = -180;
			m_bStarted = true;
		}
		else
		{
			float step = timeSlice * 1000;
			// The engine caps frame time during a stall; retain the elapsed wall time.
			if (step >= 99)
				step = Math.Max(step, tick - m_iLastTick);
			float latest = newest.DiffMilliseconds(Base);
			float error = latest - Time - 180 - step;
			float rate = 0.02;
			if (Math.AbsFloat(error) > 250)
				rate = 0.1;
			step += Math.Clamp(error * step / 5000, -step * rate, step * rate);
			// Exhausted buffers hold the last received pose. Recovery never rewinds the clock.
			Time += Math.Max(0, Math.Min(step, latest - Time));
			// Preserve fractional frame time without accumulating timestamp rounding or long-session float loss.
			if (Time >= 600000)
			{
				Base = Base.PlusMilliseconds(600000);
				Time -= 600000;
			}
		}
		m_iLastTick = tick;
	}
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Precise server pose playback for long docks and bridges, avoiding native network pose rounding.")]
class BB_BodyPlaybackComponentClass : ScriptComponentClass {}

class BB_BodyPlaybackComponent : ScriptComponent
{
	//! Retain precise history through multi-second client stalls, including queued packet bursts.
	static const int MAX_POSES = 512;
	[Attribute("1", UIWidgets.CheckBox, "Interpolate precise server poses on clients. The server still owns buoyancy, contact, hinges and bolts.", category: "Playback")]
	protected bool m_bEnabled;

	[Attribute("0.033333333", UIWidgets.Slider, "Seconds between precise server position/quaternion broadcasts. Clients interpolate between them using one clock for the dock assembly.", "0.016 0.1 0.001", category: "Playback")]
	protected float m_fSendSeconds;

	protected static ref array<BB_BodyPlaybackComponent> s_aBodies = {};
	protected ref array<ref BB_BodyPose> m_aPoses = {};
	protected RplComponent m_Replication;
	protected ChimeraWorld m_World;
	protected float m_fSinceSend;
	protected bool m_bPlaying;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!m_bEnabled || SCR_Global.IsEditMode())
			return;
		m_Replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		World world = owner.GetWorld();
		m_World = ChimeraWorld.CastFrom(world);
		if (!m_Replication || !m_World || !world.FindSystem(FuelConsumptionSystem))
		{
			Print("BB_PLAYBACK missing replication or playback system on " + owner.GetName(), LogLevel.ERROR);
			return;
		}
		s_aBodies.Insert(this);
	}

	static void SendAll(World world, float timeSlice)
	{
		foreach (BB_BodyPlaybackComponent body : s_aBodies)
		{
			if (body.GetOwner().GetWorld() != world || body.m_Replication.IsProxy())
				continue;
			body.m_fSinceSend += timeSlice;
			float interval = Math.Clamp(body.m_fSendSeconds, 0.016, 0.1);
			if (body.m_fSinceSend < interval)
				continue;
			body.m_fSinceSend = Math.Min(body.m_fSinceSend - interval, interval);
			vector transform[4];
			body.GetOwner().GetWorldTransform(transform);
			float rotation[4];
			Math3D.MatrixToQuat(transform, rotation);
			array<float> pose = {};
			for (int axis = 0; axis < 3; axis++)
				pose.Insert(transform[3][axis]);
			for (int part = 0; part < 4; part++)
				pose.Insert(rotation[part]);
			body.Rpc(body.RpcDo_Pose, body.m_World.GetServerTimestamp(), pose);
		}
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Broadcast)]
	protected void RpcDo_Pose(WorldTimestamp stamp, array<float> values)
	{
		if (!m_Replication || !m_Replication.IsProxy() || !values || values.Count() != 7)
			return;
		if (m_bPlaying && !m_aPoses.IsEmpty() && stamp.Less(m_aPoses[0].Stamp))
			return;
		int index = m_aPoses.Count();
		while (index > 0 && m_aPoses[index - 1].Stamp.DiffMilliseconds(stamp) >= 0)
		{
			if (m_aPoses[index - 1].Stamp.DiffMilliseconds(stamp) == 0)
				return;
			index--;
		}
		BB_BodyPose pose = new BB_BodyPose();
		pose.Stamp = stamp;
		pose.Values = values;
		m_aPoses.InsertAt(pose, index);
		// As in CBM, discard the oldest history. Keeping an isolated old anchor would blend
		// across discarded motion, cutting through several seconds of waves after a stall.
		while (m_aPoses.Count() > MAX_POSES)
			m_aPoses.RemoveOrdered(0);
	}

	static void PlayAll(World world, float timeSlice, BB_BodyPlaybackClock clock)
	{
		bool ready;
		WorldTimestamp newest;
		foreach (BB_BodyPlaybackComponent body : s_aBodies)
		{
			if (body.GetOwner().GetWorld() != world || !body.m_Replication.IsProxy() || body.m_aPoses.Count() < 2)
				continue;
			WorldTimestamp stamp = body.m_aPoses[body.m_aPoses.Count() - 1].Stamp;
			if (!ready || stamp.DiffMilliseconds(newest) > 0)
				newest = stamp;
			ready = true;
		}
		if (!ready)
		{
			clock.Reset();
			return;
		}
		clock.Advance(newest, timeSlice);
		foreach (BB_BodyPlaybackComponent body : s_aBodies)
		{
			if (body.GetOwner().GetWorld() == world && body.m_Replication.IsProxy() && body.m_aPoses.Count() >= 2)
				body.Play(clock);
		}
	}

	protected void Play(BB_BodyPlaybackClock clock)
	{
		while (m_aPoses.Count() > 2 && clock.Time >= m_aPoses[1].Stamp.DiffMilliseconds(clock.Base))
			m_aPoses.RemoveOrdered(0);
		BB_BodyPose from = m_aPoses[0];
		BB_BodyPose to = m_aPoses[1];
		float span = to.Stamp.DiffMilliseconds(from.Stamp);
		float share = Math.Clamp((clock.Time - from.Stamp.DiffMilliseconds(clock.Base)) / span, 0, 1);
		// CBM's seven-float pose format and shortest-arc normalized quaternion blend.
		float dot;
		for (int part = 3; part < 7; part++)
			dot += from.Values[part] * to.Values[part];
		float sign = 1;
		if (dot < 0)
			sign = -1;
		float rotation[4];
		for (int part = 0; part < 4; part++)
			rotation[part] = Math.Lerp(from.Values[part + 3], to.Values[part + 3] * sign, share);
		Math3D.QuatNormalize(rotation);
		vector basis[3], transform[4];
		Math3D.QuatToMatrix(rotation, basis);
		for (int axis = 0; axis < 3; axis++)
		{
			transform[axis] = basis[axis];
			transform[3][axis] = Math.Lerp(from.Values[axis], to.Values[axis], share);
		}
		GetOwner().SetWorldTransform(transform);
		GetOwner().Update();
		m_bPlaying = true;
	}

	override void OnDelete(IEntity owner)
	{
		s_aBodies.RemoveItem(this);
		super.OnDelete(owner);
	}
}

//! Use the same phases as CBM, on a system whose CBM extensions preserve these points.
//! This works when both independently owned add-ons are loaded in an Mil Slop world.
modded class FuelConsumptionSystem
{
	protected ref BB_BodyPlaybackClock m_BBPlaybackClock = new BB_BodyPlaybackClock();

	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.FrameStart);
		outInfo.AddExecuteAfter(NwkMovementConsumerSystem, WorldSystemPoint.FrameStart);
		outInfo.AddPoint(WorldSystemPoint.PostFrame);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.FrameStart)
		{
			BB_BodyPlaybackComponent.PlayAll(GetWorld(), args.GetTimeSliceSeconds(), m_BBPlaybackClock);
			return;
		}
		if (args.GetPoint() == WorldSystemPoint.PostFrame)
		{
			BB_BodyPlaybackComponent.SendAll(GetWorld(), args.GetTimeSliceSeconds());
			return;
		}
		super.OnUpdatePoint(args);
	}
}
