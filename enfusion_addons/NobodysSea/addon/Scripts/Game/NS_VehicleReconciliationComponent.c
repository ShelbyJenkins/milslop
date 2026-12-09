class NS_VehiclePhysicalSample
{
	WorldTimestamp Stamp;
	vector Position, Forward, Up, Velocity, Angular;
}

[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Experimental physical reconciliation for a locally driven buoyant vehicle. Replaces native car corrections for this vehicle's lifetime; requires NwkCarMovementComponent and RplComponent.")]
class NS_VehicleReconciliationComponentClass : ScriptComponentClass {}

class NS_VehicleReconciliationComponent : ScriptComponent
{
	[Attribute("4", UIWidgets.EditBox, "Maximum physical correction acceleration in metres per second squared.", category: "Reconciliation")]
	protected float m_fMaxAcceleration;
	[Attribute("2", UIWidgets.EditBox, "Maximum angular correction acceleration in radians per second squared.", category: "Reconciliation")]
	protected float m_fMaxAngularAcceleration;

	protected static ref array<NS_VehicleReconciliationComponent> s_aVehicles = {};
	protected ref array<ref NS_VehiclePhysicalSample> m_aHistory = {};
	protected ref NS_VehiclePhysicalSample m_Server;
	protected RplComponent m_Replication;
	protected NwkCarMovementComponent m_Movement;
	protected bool m_bOwned, m_bMatched;
	protected WorldTimestamp m_LastMatched;
	protected float m_fNextSend;
	protected vector m_PositionError, m_VelocityError, m_RotationError, m_AngularError;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		bool enabled = true;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("Enabled", enabled);
		if (!enabled || !GetGame().InPlayMode())
			return;
		m_Replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Movement = NwkCarMovementComponent.Cast(owner.FindComponent(NwkCarMovementComponent));
		if (!m_Replication || !m_Movement || m_fMaxAcceleration <= 0 || m_fMaxAngularAcceleration <= 0)
		{
			Print("NS_VehicleReconciliationComponent requires replicated car movement and positive acceleration limits", LogLevel.ERROR);
			return;
		}
		s_aVehicles.Insert(this);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void OnDelete(IEntity owner)
	{
		s_aVehicles.RemoveItem(this);
		super.OnDelete(owner);
	}

	protected NS_VehiclePhysicalSample Capture(IEntity owner, WorldTimestamp stamp)
	{
		Physics body = owner.GetPhysics();
		vector pose[4];
		body.GetDirectWorldTransform(pose);
		NS_VehiclePhysicalSample sample = new NS_VehiclePhysicalSample();
		sample.Stamp = stamp;
		sample.Position = pose[3];
		sample.Forward = pose[2];
		sample.Up = pose[1];
		sample.Velocity = body.GetVelocity();
		sample.Angular = body.GetAngularVelocity();
		return sample;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!owner.GetPhysics())
			return;
		ChimeraWorld world = ChimeraWorld.CastFrom(owner.GetWorld());
		WorldTimestamp stamp = world.GetServerTimestamp();
		if (!m_Replication.IsProxy())
		{
			float now = world.GetWorldTime() * 0.001;
			if (m_Replication.IsOwner() || now < m_fNextSend)
				return;
			m_fNextSend = now + 0.05;
			NS_VehiclePhysicalSample state = Capture(owner, stamp);
			// Floats avoid the native movement codec's position quantization.
			array<float> values = {};
			vector parts[5];
			parts[0] = state.Position;
			parts[1] = state.Forward;
			parts[2] = state.Up;
			parts[3] = state.Velocity;
			parts[4] = state.Angular;
			for (int part = 0; part < 5; part++)
				for (int axis = 0; axis < 3; axis++)
					values.Insert(parts[part][axis]);
			Rpc(ReceiveState, stamp, values);
			return;
		}
		bool isDriver = m_Replication.IsOwnerProxy();
		if (isDriver != m_bOwned)
		{
			m_bOwned = isDriver;
			m_aHistory.Clear();
			m_Server = null;
			m_bMatched = false;
		}
		if (!isDriver)
			return;
		int count = m_aHistory.Count();
		if (count > 0 && stamp.DiffMilliseconds(m_aHistory[count - 1].Stamp) < 8)
			return;
		m_aHistory.Insert(Capture(owner, stamp));
		while (m_aHistory.Count() > 2 && stamp.DiffSeconds(m_aHistory[0].Stamp) > 2)
			m_aHistory.RemoveOrdered(0);
		MatchState();
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void ReceiveState(WorldTimestamp stamp, array<float> values)
	{
		if (!m_Replication.IsOwnerProxy() || !values || values.Count() != 15)
			return;
		if (m_Server && !stamp.Greater(m_Server.Stamp))
			return;
		m_Server = new NS_VehiclePhysicalSample();
		m_Server.Stamp = stamp;
		m_Server.Position = Vector(values[0], values[1], values[2]);
		m_Server.Forward = Vector(values[3], values[4], values[5]);
		m_Server.Up = Vector(values[6], values[7], values[8]);
		m_Server.Velocity = Vector(values[9], values[10], values[11]);
		m_Server.Angular = Vector(values[12], values[13], values[14]);
	}

	protected void MatchState()
	{
		if (!m_Server || (m_bMatched && !m_Server.Stamp.Greater(m_LastMatched)))
			return;
		for (int i = m_aHistory.Count() - 2; i >= 0; i--)
		{
			NS_VehiclePhysicalSample a = m_aHistory[i], b = m_aHistory[i + 1];
			if (m_Server.Stamp.Less(a.Stamp) || m_Server.Stamp.Greater(b.Stamp))
				continue;
			float span = b.Stamp.DiffMilliseconds(a.Stamp);
			if (span <= 0)
				continue;
			float fraction = m_Server.Stamp.DiffMilliseconds(a.Stamp) / span;
			vector forward = vector.Lerp(a.Forward, b.Forward, fraction).Normalized();
			vector up = vector.Lerp(a.Up, b.Up, fraction).Normalized();
			m_PositionError = m_Server.Position - vector.Lerp(a.Position, b.Position, fraction);
			m_VelocityError = m_Server.Velocity - vector.Lerp(a.Velocity, b.Velocity, fraction);
			m_RotationError = RotationDifference(forward, up, m_Server.Forward, m_Server.Up);
			m_AngularError = m_Server.Angular - vector.Lerp(a.Angular, b.Angular, fraction);
			m_LastMatched = m_Server.Stamp;
			m_bMatched = true;
			return;
		}
	}

	protected static vector RotationDifference(vector forward, vector up, vector targetForward, vector targetUp)
	{
		vector pose[3], target[3];
		pose[2] = forward;
		pose[0] = (up * forward).Normalized();
		pose[1] = forward * pose[0];
		target[2] = targetForward;
		target[0] = (targetUp * targetForward).Normalized();
		target[1] = targetForward * target[0];
		float from[4], to[4], inverse[4], difference[4];
		Math3D.MatrixToQuat(pose, from);
		Math3D.MatrixToQuat(target, to);
		Math3D.QuatInverse(inverse, from);
		Math3D.QuatMultiply(difference, to, inverse);
		vector axis = Vector(difference[0], difference[1], difference[2]);
		// Use the shorter rotation, with a nonzero response even at a half turn.
		if (difference[3] < 0)
			axis = -axis;
		return axis * 2;
	}

	protected void Correct(float timeSlice)
	{
		if (!m_Replication.IsOwnerProxy() || !m_bMatched || timeSlice <= 0)
			return;
		IEntity owner = GetOwner();
		Physics body = owner.GetPhysics();
		if (!body || !body.IsDynamic())
			return;
		float age = ChimeraWorld.CastFrom(owner.GetWorld()).GetServerTimestamp().DiffSeconds(m_LastMatched);
		// Do not keep pushing from a stale error during a network interruption.
		if (age > 0.5 || age < -0.1)
			return;
		vector acceleration = Limit(m_PositionError * 4 + m_VelocityError * 4, m_fMaxAcceleration);
		body.ApplyImpulse(acceleration * (body.GetMass() * timeSlice));
		vector angularAcceleration = Limit(m_RotationError * 8 + m_AngularError * 4, m_fMaxAngularAcceleration);
		body.SetAngularVelocity(body.GetAngularVelocity() + angularAcceleration * timeSlice);
	}

	protected static vector Limit(vector value, float maximum)
	{
		float size = value.Length();
		if (size > maximum)
			return value * (maximum / size);
		return value;
	}

	static void StepAll(World world, float timeSlice)
	{
		foreach (NS_VehicleReconciliationComponent vehicle : s_aVehicles)
		{
			if (vehicle && vehicle.GetOwner() && vehicle.GetOwner().GetWorld() == world)
			{
				// Configure after native initialization, on both peers. Native replay was
				// observed to advance gravity without the matching water support.
				vehicle.m_Movement.SetAllowance(false, 100000, 100000, 100000, 100000);
				vehicle.Correct(timeSlice);
			}
		}
	}
}

modded class MotorExhaustSystem
{
	override static void InitInfo(WorldSystemInfo outInfo)
	{
		super.InitInfo(outInfo);
		outInfo.AddPoint(WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehicleSimulationSystem, WorldSystemPoint.SimulatePhysics);
		outInfo.AddExecuteBefore(VehiclePostSimulationSystem, WorldSystemPoint.SimulatePhysics);
	}

	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
		{
			NS_VehicleReconciliationComponent.StepAll(GetWorld(), args.GetTimeSliceSeconds());
			return;
		}
		super.OnUpdatePoint(args);
	}
}
